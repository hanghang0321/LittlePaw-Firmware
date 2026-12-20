#include "link.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "board_audio.h"
#include "indicator.h"
#include "playout.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_websocket_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

enum { START = 1, PCM = 2, END = 3, TURN_ERROR = 4, HEADER = 5 };
enum { RX_DEPTH = 32 };

typedef struct {
    uint32_t session;
    uint16_t size;
    uint8_t data[HEADER + 1024];
} upload_t;

typedef struct {
    uint32_t turn;
    uint16_t count;
    uint8_t kind;
    int16_t samples[320];
} playback_t;

static const char *TAG = "voice_link";
static esp_websocket_client_handle_t client;
static QueueHandle_t txq, rxq;
static atomic_uint session, current_turn, last_played;
static atomic_uint queued_samples, final_turn, request_ended;
static atomic_bool has_played;
static atomic_bool connected;
static uint32_t capture_session;

bool link_connected(void)
{
    return atomic_load(&connected);
}

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

bool link_playing(void)
{
    // Include the DMA tail, acoustic decay and AFE latency in the stricter gate.
    return atomic_load(&has_played) && now_ms() - atomic_load(&last_played) < 300;
}

static bool enqueue(uint8_t kind, const int16_t *pcm, size_t count)
{
    if (!link_connected() || capture_session != atomic_load(&session)) {
        return false;
    }
    upload_t packet = {.session = capture_session, .size = HEADER + count * sizeof(int16_t)};
    uint32_t turn = atomic_load(&current_turn);
    packet.data[0] = kind;
    memcpy(packet.data + 1, &turn, sizeof(turn)); // ESP32-S3 is little endian
    if (count) {
        memcpy(packet.data + HEADER, pcm, count * sizeof(int16_t));
    }
    if (xQueueSend(txq, &packet, 0) != pdTRUE) {
        // Do not recognize a discontinuous recording. The next START will
        // replace the incomplete utterance on the server.
        ESP_LOGW(TAG, "uplink congested, discarding turn");
        indicator_set(REPLY_FAILED);
        xQueueReset(txq);
        return false;
    }
    return true;
}

bool link_begin(bool interrupted)
{
    atomic_fetch_add(&current_turn, 1); // invalidate in-flight audio before clearing the queue
    xQueueReset(rxq);
    xQueueReset(txq);
    capture_session = atomic_load(&session);
    indicator_set(interrupted ? INTERRUPTED : LISTENING);
    return enqueue(START, NULL, 0);
}

bool link_audio(const int16_t *data, size_t samples)
{
    while (samples) {
        size_t count = samples > 512 ? 512 : samples;
        if (!enqueue(PCM, data, count)) {
            return false;
        }
        data += count;
        samples -= count;
    }
    return true;
}

bool link_end(void)
{
    atomic_store(&request_ended, now_ms());
    indicator_set(THINKING);
    return enqueue(END, NULL, 0);
}

static void sender(void *unused)
{
    upload_t packet;
    uint32_t sending = 0;
    for (;;) {
        xQueueReceive(txq, &packet, portMAX_DELAY);
        uint32_t turn;
        memcpy(&turn, packet.data + 1, sizeof(turn));
        if (!link_connected() || packet.session != atomic_load(&session) || turn != atomic_load(&current_turn)) {
            continue;
        }
        if (packet.data[0] == START) {
            sending = turn;
        }
        if (turn == sending &&
            esp_websocket_client_send_bin(client, (const char *)packet.data, packet.size,
                                          pdMS_TO_TICKS(500)) != packet.size) {
            sending = 0;
            if (turn == atomic_load(&current_turn) && packet.session == atomic_load(&session)) {
                indicator_set(REPLY_FAILED);
            }
            ESP_LOGW(TAG, "upload interrupted");
        }
    }
}

static bool valid_turn(uint32_t turn)
{
    return turn == atomic_load(&current_turn) && link_connected();
}

static void player(void *unused)
{
    playback_t p;
    uint32_t turn = 0;
    playout_t sink = {0};
    for (;;) {
        xQueueReceive(rxq, &p, portMAX_DELAY);
        if (!valid_turn(p.turn)) {
            continue;
        }
        if (turn != p.turn) {
            turn = p.turn;
            sink = (playout_t){0};
        }
        if (p.kind != PCM) {
            // END/abort is ordered behind the final PCM. A new START still
            // supersedes the queue, even in the last few milliseconds.
            if (sink.samples) {
                uint32_t age = now_ms() - sink.last_write;
                if (age < PLAYOUT_DMA_MS) {
                    vTaskDelay(pdMS_TO_TICKS(PLAYOUT_DMA_MS - age));
                }
            }
            if (valid_turn(turn)) {
                indicator_set(p.kind == END ? READY : REPLY_FAILED);
                ESP_LOGI(TAG, "sink turn=%u audio_ms=%u startup=%u stalls=%u lost_ms=%u worst=%u quiet_ms=%u",
                         (unsigned)turn, (unsigned)(sink.samples / PLAYOUT_PER_MS), (unsigned)sink.startup_ms,
                         (unsigned)sink.stalls, (unsigned)sink.stalled_ms, (unsigned)sink.worst_stall,
                         (unsigned)(sink.longest_soft / PLAYOUT_PER_MS));
            }
            continue;
        }
        uint32_t started = now_ms();
        if (playout_cold(&sink, started)) {
            // Wait outside the WebSocket callback. Polling here (only while
            // priming) cannot steal the next turn's first packet on cancel.
            while (valid_turn(turn)) {
                uint32_t total = atomic_load(&queued_samples);
                bool flush = atomic_load(&final_turn) == turn || uxQueueMessagesWaiting(rxq) >= RX_DEPTH - 2;
                if (playout_ready(sink.samples != 0, total > sink.samples ? total - sink.samples : 0,
                                  now_ms() - started, flush)) {
                    break;
                }
                vTaskDelay(pdMS_TO_TICKS(4));
            }
            if (!valid_turn(turn)) {
                continue;
            }
            uint32_t now = now_ms();
            playout_resume(&sink, now, now - started);
            if (!sink.samples) {
                indicator_set(PLAYING);
                ESP_LOGI(TAG, "play turn=%u first_ms=%u buffered_ms=%u", (unsigned)turn,
                         (unsigned)(now - atomic_load(&request_ended)),
                         (unsigned)(atomic_load(&queued_samples) / PLAYOUT_PER_MS));
            }
        }
        if (valid_turn(turn)) {
            atomic_store(&last_played, now_ms());
            atomic_store(&has_played, true);
            ESP_ERROR_CHECK(board_audio_write(p.samples, p.count));
            uint32_t now = now_ms();
            atomic_store(&last_played, now);
            playout_written(&sink, p.samples, p.count, now);
        }
    }
}

// One WebSocket event task owns the receive counters. Publish a monotonic
// sample count per turn instead of racing the player with a queue reset.
static void receive_packet(playback_t *p)
{
    static uint32_t turn, first, previous, worst_gap, received, drops, frames;
    uint32_t now = now_ms();
    if (turn != p->turn) {
        turn = p->turn;
        first = previous = now;
        worst_gap = received = drops = frames = 0;
        atomic_store(&queued_samples, 0);
        atomic_store(&final_turn, 0);
    }
    if (p->kind == PCM) {
        uint32_t gap = now - previous;
        if (gap > worst_gap) {
            worst_gap = gap;
        }
        if (gap >= 220) {
            ESP_LOGI(TAG, "netgap turn=%u at_ms=%u gap_ms=%u queue=%u", (unsigned)turn,
                     (unsigned)(received / PLAYOUT_PER_MS), (unsigned)gap, (unsigned)uxQueueMessagesWaiting(rxq));
        }
        previous = now;
        if (xQueueSend(rxq, p, pdMS_TO_TICKS(45)) == pdTRUE) {
            received += p->count;
            frames++;
            atomic_store(&queued_samples, received);
        } else {
            drops++;
            ESP_LOGW(TAG, "playback queue full");
        }
        return;
    }
    atomic_store(&final_turn, turn);
    if (xQueueSend(rxq, p, pdMS_TO_TICKS(100)) != pdTRUE && valid_turn(turn)) {
        indicator_set(REPLY_FAILED);
        ESP_LOGW(TAG, "playback queue full on finish");
    }
    wifi_ap_record_t ap;
    int rssi = esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.rssi : 0;
    ESP_LOGI(TAG, "play2 turn=%u status=%s frames=%u span_ms=%u maxgap=%u tail=%u drops=%u rssi=%d",
             (unsigned)turn, p->kind == END ? "end" : "abort", (unsigned)frames,
             (unsigned)(previous - first), (unsigned)worst_gap, (unsigned)(now - previous), (unsigned)drops, rssi);
}

static void on_event(void *arg, esp_event_base_t base, int32_t event, void *arg_data)
{
    const esp_websocket_event_data_t *d = arg_data;
    if (event == WEBSOCKET_EVENT_CONNECTED) {
        atomic_fetch_add(&session, 1);
        atomic_store(&connected, true);
        indicator_set(READY);
        ESP_LOGI(TAG, "gateway connected, ready to talk");
    } else if (event == WEBSOCKET_EVENT_DISCONNECTED || event == WEBSOCKET_EVENT_CLOSED) {
        atomic_store(&connected, false);
        indicator_set(OFFLINE);
        atomic_fetch_add(&current_turn, 1);
        xQueueReset(rxq);
        xQueueReset(txq);
        ESP_LOGW(TAG, "disconnected, retrying");
    } else if (event == WEBSOCKET_EVENT_DATA && d->op_code == 2) {
        // TCP may split even a short, unfragmented WebSocket message.
        static uint8_t frame[HEADER + 640];
        if (!d->fin || d->payload_len < HEADER || d->payload_len > sizeof(frame) ||
            d->payload_offset < 0 || d->data_len < 0 || d->payload_offset > d->payload_len - d->data_len) {
            return;
        }
        memcpy(frame + d->payload_offset, d->data_ptr, d->data_len);
        if (d->payload_offset + d->data_len != d->payload_len) {
            return;
        }
        playback_t p = {.kind = frame[0]};
        memcpy(&p.turn, frame + 1, sizeof(p.turn));
        if (!p.turn || !valid_turn(p.turn)) {
            return;
        }
        size_t len = d->payload_len - HEADER;
        if (frame[0] == PCM && len && len % 2 == 0) {
            p.count = len / 2;
            memcpy(p.samples, frame + HEADER, len);
            receive_packet(&p);
        } else if ((frame[0] == TURN_ERROR || frame[0] == END) && !len) {
            if (frame[0] == TURN_ERROR) {
                ESP_LOGW(TAG, "gateway could not complete the reply");
            }
            receive_packet(&p);
        }
    }
}

void link_start(const device_config_t *cfg)
{
    static StaticQueue_t tx, rx;
    txq = xQueueCreateStatic(36, sizeof(upload_t), heap_caps_malloc(36 * sizeof(upload_t), MALLOC_CAP_SPIRAM), &tx);
    rxq = xQueueCreateStatic(RX_DEPTH, sizeof(playback_t),
                            heap_caps_malloc(RX_DEPTH * sizeof(playback_t), MALLOC_CAP_SPIRAM), &rx);
    ESP_ERROR_CHECK(txq && rxq ? ESP_OK : ESP_ERR_NO_MEM);

    static char headers[256];
    snprintf(headers, sizeof(headers), "Authorization: Bearer %s\r\nX-Device-ID: %s\r\n",
             cfg->token, cfg->device_id);
    esp_websocket_client_config_t ws = {
        .uri = cfg->url,
        .headers = headers,
        .subprotocol = "picoclaw.pcm.v1",
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = 2048,
        .task_stack = 8192,
        .network_timeout_ms = 5000,
        .reconnect_timeout_ms = 3000,
        .ping_interval_sec = 10,
        .pingpong_timeout_sec = 15,
        .enable_close_reconnect = true,
    };
    client = esp_websocket_client_init(&ws);
    ESP_ERROR_CHECK(client ? ESP_OK : ESP_FAIL);
    ESP_ERROR_CHECK(esp_websocket_register_events(client, WEBSOCKET_EVENT_ANY, on_event, NULL));
    ESP_ERROR_CHECK(xTaskCreatePinnedToCore(player, "speaker", 4096, NULL, 17, NULL, 0) == pdPASS
                        ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(xTaskCreatePinnedToCore(sender, "upload", 6144, NULL, 6, NULL, 0) == pdPASS
                        ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(esp_websocket_client_start(client));
}
