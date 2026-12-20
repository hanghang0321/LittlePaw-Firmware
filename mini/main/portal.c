#include "portal.h"
#include "mini_power.h"
#include <stdatomic.h>
#include "indicator.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_random.h"
#include "lp_pair.h"
#include "mbedtls/platform_util.h"
#include <fcntl.h>
#include <unistd.h>
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "nvs.h"
#include "sdkconfig.h"

#define AP_IP "192.168.4.1"
#define AP_URL "http://" AP_IP "/"
#define CONFIG_KEY "pair_v1"


static const char *TAG = "portal";
extern const char index_html[] asm("_binary_index_html_start");
static nvs_handle_t store;
static EventGroupHandle_t events;
// IDLE -> COMMIT -> IDLE after AP handoff, or IDLE -> EXIT when stopping.
enum { GATE_IDLE, GATE_COMMIT, GATE_EXIT };
static atomic_int gate;

bool mini_portal_claim(void)
{
    int expected=GATE_IDLE;
    return atomic_compare_exchange_strong(&gate,&expected,GATE_EXIT);
}

bool mini_request_setup(void)
{
    if (nvs_set_u8(store,"setup",1)==ESP_OK && nvs_commit(store)==ESP_OK) return true;
    ESP_LOGE(TAG,"Setup request not saved. Sleeping without erasing settings.");
    return false;
}
enum { ONLINE = BIT0, FAILED = BIT1, SAVED = BIT2, AP_STOPPED = BIT3 };

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        xEventGroupClearBits(events, FAILED);
        xEventGroupSetBits(events, ONLINE);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STOP) {
        xEventGroupSetBits(events, AP_STOPPED);
    } else {
        xEventGroupClearBits(events, ONLINE);
        xEventGroupSetBits(events, FAILED);
    }
}

static esp_err_t set_station(const device_config_t *cfg)
{
    wifi_config_t wifi = {0};
    memcpy(wifi.sta.ssid, cfg->ssid, strlen(cfg->ssid));
    memcpy(wifi.sta.password, cfg->password, strlen(cfg->password));
    wifi.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    wifi.sta.threshold.authmode = cfg->password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    return esp_wifi_set_config(WIFI_IF_STA, &wifi);
}

// This task also runs before the first successful connection, so a changed
// router password never leaves the user stuck waiting for the network.
static void monitor(void *arg)
{
    unsigned offline = 0;
    for (;;) {
        if (mini_exiting()) vTaskSuspend(NULL);
        EventBits_t bits = xEventGroupGetBits(events);
        if (bits & ONLINE) {
            offline = 0;
        } else {
            // Retry failed associations after 3 s. Allow DHCP up to 25 s.
            if (offline == 0 || ((bits & FAILED) && offline >= 30) || offline >= 250) {
                if (offline != 0 || (bits & FAILED)) {
                    indicator_set(OFFLINE);
                }
                if (offline >= 250) {
                    esp_wifi_disconnect();
                }
                xEventGroupClearBits(events, FAILED);
                if (esp_wifi_connect() != ESP_OK) {
                    xEventGroupSetBits(events, FAILED);
                }
                offline = 0;
            }
            ++offline;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

static bool valid_config(const device_config_t *c)
{
    if (!lp_identity_valid(c->device_id) || !c->ssid[0] || c->ssid[sizeof(c->ssid) - 1] || c->password[sizeof(c->password) - 1] ||
        c->url[sizeof(c->url) - 1] || c->token[sizeof(c->token) - 1] ||
        (c->password[0] && strlen(c->password) < 8) || strlen(c->token) < 32) {
        return false;
    }
    for (const unsigned char *p = (const unsigned char *)c->token; *p; ++p) {
        if (*p < 33 || *p > 126) {
            return false;
        }
    }
    // Reject credentials, queries and fragments: this URL is shown during setup.
    struct http_parser_url u = {0};
    const int allowed = (1 << UF_SCHEMA) | (1 << UF_HOST) | (1 << UF_PORT) | (1 << UF_PATH);
    return (!strncmp(c->url, "ws://", 5) || !strncmp(c->url, "wss://", 6)) &&
           http_parser_parse_url(c->url, strlen(c->url), 0, &u) == 0 &&
           !(u.field_set & ~allowed) && u.field_data[UF_HOST].len &&
           (!(u.field_set & (1 << UF_PORT)) || u.port) &&
           !strcmp(c->url + u.field_data[UF_PATH].off, "/voice/ws");
}

// IDF httpd listens on all interfaces. Reject connections to the station's
// address before parsing any requests, including IPv4-mapped IPv6 sockets.
static esp_err_t ap_only(httpd_handle_t server, int fd)
{
    struct sockaddr_storage addr;
    socklen_t len = sizeof(addr);
    if (getsockname(fd, (struct sockaddr *)&addr, &len) != 0) {
        return ESP_FAIL;
    }
    uint32_t ap = inet_addr(AP_IP);
    if (addr.ss_family == AF_INET) {
        return ((struct sockaddr_in *)&addr)->sin_addr.s_addr == ap ? ESP_OK : ESP_FAIL;
    }
#if CONFIG_LWIP_IPV6
    if (addr.ss_family == AF_INET6) {
        const struct in6_addr *ip = &((struct sockaddr_in6 *)&addr)->sin6_addr;
        if (IN6_IS_ADDR_V4MAPPED(ip) && !memcmp(ip->s6_addr + 12, &ap, 4)) {
            return ESP_OK;
        }
    }
#endif
    return ESP_FAIL;
}

static bool portal_host(httpd_req_t *req)
{
    char host[24];
    return httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) == ESP_OK &&
           (!strcmp(host, AP_IP) || !strcmp(host, AP_IP ":80"));
}

static esp_err_t send_json(httpd_req_t *req, const char *status, const char *body)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, body);
}

static esp_err_t scan(httpd_req_t *req)
{
    device_config_t *cfg = req->user_ctx;
    uint16_t count = 20;
    wifi_ap_record_t *aps = calloc(count, sizeof(*aps));
    cJSON *root = cJSON_CreateObject();
    cJSON *networks = cJSON_AddArrayToObject(root, "networks");
    if (!aps || !networks || esp_wifi_scan_start(NULL, true) != ESP_OK ||
        esp_wifi_scan_get_ap_records(&count, aps) != ESP_OK) {
        esp_wifi_clear_ap_list();
        count = 0; // Still allow manual input.
    }
    for (int i = 0; i < count; ++i) {
        const char *name = (const char *)aps[i].ssid;
        bool duplicate = false;
        for (int j = 0; j < i; ++j) {
            if (!strcmp(name, (const char *)aps[j].ssid)) {
                duplicate = true;
                break;
            }
        }
        if (!name[0] || duplicate) {
            continue;
        }
        cJSON *ap = cJSON_CreateObject();
        cJSON_AddStringToObject(ap, "ssid", name);
        cJSON_AddNumberToObject(ap, "rssi", aps[i].rssi);
        cJSON_AddBoolToObject(ap, "secure", aps[i].authmode != WIFI_AUTH_OPEN);
        cJSON_AddItemToArray(networks, ap);
    }
    free(aps);
    cJSON_AddStringToObject(root, "url", cfg->url);
    char *body = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!body) {
        return httpd_resp_send_500(req);
    }
    esp_err_t err = send_json(req, "200 OK", body);
    cJSON_free(body);
    return err;
}

static esp_err_t get(httpd_req_t *req)
{
    if (portal_host(req)) {
        if (!strcmp(req->uri, "/")) {
            httpd_resp_set_type(req, "text/html; charset=utf-8");
            httpd_resp_set_hdr(req, "Cache-Control", "no-store");
            httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
            return httpd_resp_sendstr(req, index_html);
        }
        if (!strcmp(req->uri, "/api/scan") && !(xEventGroupGetBits(events) & SAVED)) {
            return scan(req);
        }
    }
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", AP_URL);
    return httpd_resp_sendstr(req, "Open " AP_URL);
}

static bool field(cJSON *obj, const char *key, char *out, size_t size)
{
    const char *value = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(obj, key));
    return value && strlcpy(out, value, size) < size;
}

static bool read_config(httpd_req_t *req, device_config_t *next)
{
    char body[1025];
    if (!req->content_len || req->content_len >= sizeof(body)) {
        return false;
    }
    size_t pos = 0;
    while (pos < req->content_len) {
        int n = httpd_req_recv(req, body + pos, req->content_len - pos);
        if (n <= 0) {
            return false;
        }
        pos += n;
    }
    body[pos] = 0;
    if (strlen(body) != pos || strstr(body, "\\u0000")) {
        return false;
    }
    cJSON *json = cJSON_ParseWithOpts(body, NULL, true);
    bool ok = field(json, "ssid", next->ssid, sizeof(next->ssid)) &&
              field(json, "password", next->password, sizeof(next->password)) &&
              field(json, "url", next->url, sizeof(next->url)) &&
              field(json, "token", next->token, sizeof(next->token));
    cJSON_Delete(json);
    mbedtls_platform_zeroize(body, sizeof(body));
    const device_config_t *prev = req->user_ctx;
    if (!next->token[0] && !strcmp(next->url, prev->url)) {
        memcpy(next->token, prev->token, sizeof(next->token));
    }
    memcpy(next->device_id, prev->device_id, sizeof(next->device_id));
    return ok && valid_config(next);
}

static esp_err_t configure(httpd_req_t *req)
{
    // The fixed Host prevents DNS rebinding. A cross-origin page cannot set
    // this custom header because the portal does not grant CORS preflights.
    char marker[4];
    if (!portal_host(req) ||
        httpd_req_get_hdr_value_str(req, "X-Pico-Setup", marker, sizeof(marker)) != ESP_OK ||
        strcmp(marker, "1")) {
        return send_json(req, "403 Forbidden", "{\"error\":\"请从配网页面提交\"}");
    }
    if (xEventGroupGetBits(events) & SAVED) {
        return send_json(req, "409 Conflict", "{\"error\":\"已完成配网\"}");
    }
    device_config_t next = {0};
    if (!read_config(req, &next)) {
        return send_json(req, "400 Bad Request", "{\"error\":\"请检查 Wi-Fi、服务地址和令牌格式\"}");
    }
    xEventGroupClearBits(events, ONLINE | FAILED);
    wifi_ap_record_t associated;
    if (set_station(&next) != ESP_OK || esp_wifi_connect() != ESP_OK ||
        !(xEventGroupWaitBits(events, ONLINE | FAILED, pdFALSE, pdFALSE, pdMS_TO_TICKS(18000)) & ONLINE) ||
        esp_wifi_sta_get_ap_info(&associated) != ESP_OK || strcmp((const char *)associated.ssid, next.ssid)) {
        esp_wifi_disconnect();
        return send_json(req, "400 Bad Request", "{\"error\":\"无法连接 Wi-Fi，请检查 2.4 GHz 网络和密码后重试\"}");
    }
    int expected=GATE_IDLE;
    if (!atomic_compare_exchange_strong(&gate,&expected,GATE_COMMIT)) return ESP_FAIL;
    if (nvs_set_blob(store, CONFIG_KEY, &next, sizeof(next)) != ESP_OK || nvs_commit(store) != ESP_OK) {
        atomic_store(&gate,GATE_IDLE);
        esp_wifi_disconnect();
        return send_json(req, "503 Service Unavailable", "{\"error\":\"保存配置失败，请重试\"}");
    }
    *(device_config_t *)req->user_ctx = next;
    xEventGroupSetBits(events, SAVED);
    return send_json(req, "200 OK", "{\"ok\":true}");
}

// Answer one uncompressed DNS question. Return NODATA for AAAA, and omit any
// extra EDNS records instead of echoing or interpreting client-supplied data.
static size_t dns_reply(uint8_t *p, size_t n)
{
    if (n < 17 || (p[2] & 0xf8) || p[4] || p[5] != 1) {
        return 0;
    }
    size_t end = 12;
    while (end < n && p[end]) {
        if (p[end] > 63) {
            return 0;
        }
        end += 1 + p[end];
    }
    if (end + 5 > n) {
        return 0;
    }
    bool ipv4 = !memcmp(p + end + 1, "\0\1\0\1", 4);
    end += 5;
    p[2] = 0x84 | (p[2] & 1);
    p[3] = 0;
    memset(p + 6, 0, 6);
    if (ipv4) {
        const uint8_t answer[] = {0xc0, 12, 0, 1, 0, 1, 0, 0, 0, 1, 0, 4, 192, 168, 4, 1};
        p[7] = 1;
        memcpy(p + end, answer, sizeof(answer));
        end += sizeof(answer);
    }
    return end;
}

// USB requests are serviced only while this device is in setup mode.
// Do not print the pairing code on startup, in logs or on the network.
static void read_pair_request(lp_reader_t *input, const wifi_config_t *wifi)
{
    char buf[64];
    ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
    for (ssize_t i = 0; i < n; ++i) {
        if (lp_receive(input, buf[i])) {
            if (!(xEventGroupGetBits(events) & SAVED)) {
                printf("\nLPSETUP %s %s\n", (const char *)wifi->ap.ssid, (const char *)wifi->ap.password);
                fflush(stdout);
            }
            break;
        }
    }
}

static void captive_dns(const wifi_config_t *wifi)
{
    lp_reader_t reader = {0};
    const int flags = fcntl(STDIN_FILENO, F_GETFL, 0);
    const bool usb_ok = flags >= 0 && fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK) == 0;
    if (!usb_ok) ESP_LOGW(TAG, "USB setup console unavailable.");
    int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    const struct sockaddr_in local = {
        .sin_family = AF_INET, .sin_addr.s_addr = inet_addr(AP_IP), .sin_port = htons(53),
    };
    const struct timeval timeout = {.tv_usec = 250000};
    if (fd < 0 || bind(fd, (const struct sockaddr *)&local, sizeof(local)) ||
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout))) {
        ESP_LOGW(TAG, "Captive DNS unavailable. Open " AP_URL);
        if (fd >= 0) close(fd);
        fd = -1;
    }
    while (!(xEventGroupGetBits(events) & SAVED)) {
        if (usb_ok) read_pair_request(&reader, wifi);
        if (fd < 0) {
            vTaskDelay(pdMS_TO_TICKS(125));
            continue;
        }
        uint8_t packet[512 + 16];
        struct sockaddr_in peer;
        socklen_t len = sizeof(peer);
        int n = recvfrom(fd, packet, 512, 0, (struct sockaddr *)&peer, &len);
        size_t out = n > 0 ? dns_reply(packet, n) : 0;
        if (out) {
            sendto(fd, packet, out, 0, (struct sockaddr *)&peer, len);
        }
    }
    if (usb_ok) (void)fcntl(STDIN_FILENO, F_SETFL, flags);
    if (fd >= 0) {
        close(fd);
    }
}

static esp_err_t setup(device_config_t *cfg)
{
    // Enable the radio as an entropy source without connecting to an AP.
    // WIFI_STORAGE_RAM was selected before this call. Generate a new setup
    // code on every entrance, but keep the random device ID across Wi-Fi changes.
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "seed mode");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "seed radio");
    uint8_t random_bytes[LP_CODE_LEN + 12];
    esp_fill_random(random_bytes, sizeof(random_bytes));
    ESP_RETURN_ON_ERROR(esp_wifi_stop(), TAG, "stop seed radio");
    if (!lp_identity_valid(cfg->device_id)) lp_identity(cfg->device_id, random_bytes + LP_CODE_LEN);
    // IDF's default AP and CONFIG_LWIP_DHCPS_ADD_DNS advertise 192.168.4.1
    // as both gateway and DNS server to the phone.
    esp_netif_t *ap = esp_netif_create_default_wifi_ap();
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_AP_STOP, wifi_event, NULL),
                        TAG, "AP stop event");
    wifi_config_t wifi = {.ap = {
        .authmode = WIFI_AUTH_WPA2_PSK, .max_connection = 1,
    }};
    lp_code(random_bytes, (char *)wifi.ap.password);
    mbedtls_platform_zeroize(random_bytes, sizeof(random_bytes));
    snprintf((char *)wifi.ap.ssid, sizeof(wifi.ap.ssid), "LittlePaw-Mini-%.6s", cfg->device_id + 3);
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_APSTA), TAG, "AP+STA");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_AP, &wifi), TAG, "AP configuration");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "AP start");

    httpd_handle_t server;
    httpd_config_t http = HTTPD_DEFAULT_CONFIG();
    http.stack_size = 8192;
    http.max_req_hdr_len = 4096;
    http.max_open_sockets = 4;
    http.lru_purge_enable = true;
    http.uri_match_fn = httpd_uri_match_wildcard;
    http.open_fn = ap_only;
    const httpd_uri_t page = {.uri = "/*", .method = HTTP_GET, .handler = get, .user_ctx = cfg};
    const httpd_uri_t save = {.uri = "/api/config", .method = HTTP_POST, .handler = configure, .user_ctx = cfg};
    ESP_RETURN_ON_ERROR(httpd_start(&server, &http), TAG, "HTTP server");
    ESP_RETURN_ON_ERROR(httpd_register_uri_handler(server, &save), TAG, "POST setup");
    ESP_RETURN_ON_ERROR(httpd_register_uri_handler(server, &page), TAG, "GET setup");
    ESP_LOGI(TAG, "LittlePaw Mini: open the local USB pairing tool.");
    indicator_set(SETUP_AP);
    captive_dns(&wifi);
    mbedtls_platform_zeroize(wifi.ap.password, sizeof(wifi.ap.password));
    vTaskDelay(pdMS_TO_TICKS(3000));
    ESP_RETURN_ON_ERROR(httpd_stop(server), TAG, "stop HTTP");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "stop AP");
    // Don't tear the interface down under the default AP stop handler.
    if (xEventGroupWaitBits(events, AP_STOPPED, pdFALSE, pdTRUE, pdMS_TO_TICKS(1000)) & AP_STOPPED) {
        esp_netif_destroy_default_wifi(ap);
    }
    esp_event_handler_unregister(WIFI_EVENT, WIFI_EVENT_AP_STOP, wifi_event);
    return ESP_OK;
}

esp_err_t portal_connect(device_config_t *cfg)
{
    ESP_RETURN_ON_ERROR(nvs_open("lp_mini", NVS_READWRITE, &store), TAG, "NVS");
    size_t size = sizeof(*cfg);
    bool saved = nvs_get_blob(store, CONFIG_KEY, cfg, &size) == ESP_OK && size == sizeof(*cfg) && valid_config(cfg);
    if (!saved) {
        memset(cfg, 0, sizeof(*cfg));
    }
    uint8_t force = 0;
    if (nvs_get_u8(store, "setup", &force) == ESP_OK && force) {
        ESP_RETURN_ON_ERROR(nvs_erase_key(store, "setup"), TAG, "setup request");
        ESP_RETURN_ON_ERROR(nvs_commit(store), TAG, "setup commit");
    }
    events = xEventGroupCreate();
    ESP_RETURN_ON_FALSE(events, ESP_ERR_NO_MEM, TAG, "Wi-Fi events");
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init), TAG, "Wi-Fi init");
    esp_log_level_set("wifi", ESP_LOG_WARN);
    esp_log_level_set("esp_netif_handlers", ESP_LOG_WARN);
    // Only our validated, single-blob configuration is persisted.
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "Wi-Fi storage");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, wifi_event, NULL),
                        TAG, "Wi-Fi events");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, NULL),
                        TAG, "IP events");
    ESP_RETURN_ON_ERROR(mini_power_monitor(), TAG, "Mini supervisor");
    if (!saved || force) {
        ESP_RETURN_ON_ERROR(setup(cfg), TAG, "setup");
        atomic_store(&gate,GATE_IDLE);
    } else {
        ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "STA");
        ESP_RETURN_ON_ERROR(set_station(cfg), TAG, "STA configuration");
        ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "STA start");
    }
    ESP_RETURN_ON_FALSE(xTaskCreate(monitor, "wifi_monitor", 4096, NULL, 4, NULL) == pdPASS,
                        ESP_ERR_NO_MEM, TAG, "Wi-Fi monitor");
    xEventGroupWaitBits(events, ONLINE, pdFALSE, pdTRUE, portMAX_DELAY);
    ESP_LOGI(TAG, "Station online.");
    return ESP_OK;
}
