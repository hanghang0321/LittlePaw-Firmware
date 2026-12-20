#include "voice.h"

#include <math.h>
#include <string.h>

#include "esp_afe_sr_models.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/queue.h"
#include "board_audio.h"
#include "endpoint.h"
#include "link.h"

static const char *TAG = "speech";
static const esp_afe_sr_iface_t *afe;
static esp_afe_sr_data_t *instance;
static QueueHandle_t free_blocks, captured;
static size_t frames_per_block;

#if CONFIG_PICO_METER
static void meter(const int16_t *mmr, size_t frames)
{
    static float energy[3];
    static unsigned count, clips;
    for (size_t i = 0; i < frames * 3; ++i) {
        float v = mmr[i];
        energy[i % 3] += v * v;
        clips += fabsf(v) >= 32760;
    }
    count += frames;
    if (count >= 16000) {
        int db[3];
        for (int i = 0; i < 3; ++i) {
            db[i] = (int)(10 * log10f((energy[i] + 1) / count / (32768.0f * 32768)));
            energy[i] = 0;
        }
        ESP_LOGI(TAG, "mic1=%d mic2=%d ref=%d dBFS clips=%u", db[0], db[1], db[2], clips);
        count = clips = 0;
    }
}
#endif

static void capture(void *unused)
{
    // The dual-mic AFE may compute for longer than the entire RX DMA queue.
    // Keep draining I2S even during AEC, without extending the speaker's DMA tail.
    int16_t *mmr;
    for (;;) {
        if (xQueueReceive(free_blocks, &mmr, 0) != pdTRUE) {
            // Prefer current audio if processing ever falls behind in real time.
            xQueueReceive(captured, &mmr, portMAX_DELAY);
            ESP_LOGW(TAG, "microphone backlog, dropping oldest block");
        }
        ESP_ERROR_CHECK(board_audio_read(mmr, frames_per_block));
        xQueueSend(captured, &mmr, portMAX_DELAY);
    }
}

static void process(void *unused)
{
    int16_t *mmr;
    for (;;) {
        xQueueReceive(captured, &mmr, portMAX_DELAY);
#if CONFIG_PICO_METER
        meter(mmr, frames_per_block);
#endif
        if (afe->feed(instance, mmr) <= 0) {
            ESP_LOGW(TAG, "AFE overrun");
        }
        xQueueSend(free_blocks, &mmr, portMAX_DELAY);
    }
}

// Keep a prefix through the additional barge-in confirmation interval. When
// VADNet supplies its own cache it replaces overlapping history, exactly once.
enum { PREFIX = 16000 * 384 / 1000 };
static int16_t *history;
static size_t used;

static void remember(const int16_t *pcm, size_t count)
{
    if (count >= PREFIX) {
        pcm += count - PREFIX;
        count = PREFIX;
        used = 0;
    } else if (used + count > PREFIX) {
        size_t drop = used + count - PREFIX;
        used -= drop;
        memmove(history, history + drop, used * sizeof(int16_t));
    }
    memcpy(history + used, pcm, count * sizeof(int16_t));
    used += count;
}

static void detect(void *unused)
{
    endpoint_t gate = {0};
    bool was_speech = false;
#if CONFIG_PICO_METER
    unsigned interval = 0;
    float peak = -100;
#endif
    for (;;) {
        afe_fetch_result_t *r = afe->fetch(instance);
        if (!r || r->ret_value == ESP_FAIL || !r->data || r->data_size <= 0 || !link_connected()) {
            gate = (endpoint_t){0};
            used = 0;
            was_speech = false;
            continue;
        }
        size_t n = r->data_size / sizeof(int16_t);
        bool speech = r->vad_state == VAD_SPEECH;
        bool far = link_playing();
#if CONFIG_PICO_METER
        peak = fmaxf(peak, r->data_volume);
        interval += n;
        if (interval >= 16000) {
            ESP_LOGI(TAG, "clean peak frame=%d dBFS noise=%d vad=%d far=%d",
                     (int)peak, (int)gate.noise_db, speech, far);
            interval = 0;
            peak = -100;
        }
#endif
        if (!gate.active && speech && !was_speech && r->vad_cache && r->vad_cache_size > 0) {
            used = 0;
            remember(r->vad_cache, r->vad_cache_size / sizeof(int16_t));
        }
        was_speech = speech;
        endpoint_event_t event = endpoint_step(&gate, n, speech, r->data_volume, far);
        if (event == QUIET) {
            remember(r->data, n);
            continue;
        }
        bool ok = true;
        if (event == BEGIN_TURN) {
            ok = link_begin(far) && link_audio(history, used);
            used = 0;
            ESP_LOGI(TAG, "speech start%s level=%d dBFS", far ? " (barge-in)" : "", (int)r->data_volume);
        }
        ok = ok && link_audio(r->data, n);
        if (event == END_TURN) {
            ok = ok && link_end();
            ESP_LOGI(TAG, "speech end");
        }
        if (!ok) {
            gate = (endpoint_t){.wait_quiet = true};
        }
    }
}

void voice_start(void)
{
    srmodel_list_t *models = esp_srmodel_init("model");
    ESP_ERROR_CHECK(models ? ESP_OK : ESP_ERR_NOT_FOUND);
    afe_config_t *cfg = afe_config_init("MMR", models, AFE_TYPE_FD, AFE_MODE_HIGH_PERF);
    ESP_ERROR_CHECK(cfg ? ESP_OK : ESP_ERR_NO_MEM);
    cfg->aec_init = true;
    cfg->aec_mode = AEC_MODE_FD_HIGH_PERF;
    cfg->aec_filter_length = 4;
    cfg->aec_nlp_level = AEC_NLP_LEVEL_AGGR;
    cfg->se_init = true;
    cfg->ns_init = false; // AFE uses dual-mic BSS instead of single-mic NS
    cfg->wakenet_init = false;
    cfg->agc_init = false; // do not amplify echo tails before the gate
    cfg->vad_init = true;
    cfg->vad_model_name = esp_srmodel_filter(models, ESP_VADN_PREFIX, NULL);
    cfg->vad_mode = VAD_MODE_1;
    cfg->vad_min_speech_ms = 64;
    cfg->vad_min_noise_ms = 96;
    cfg->vad_delay_ms = 224;
    cfg->vad_energy_threshold = CONFIG_PICO_VAD_DB;
    cfg->vad_mute_playback = false;
    cfg->afe_perferred_core = 1;
    cfg->afe_perferred_priority = 12;
    cfg->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;
    cfg = afe_config_check(cfg);
    // A missing model partition must not silently downgrade detection.
    ESP_ERROR_CHECK(cfg && cfg->aec_init && cfg->se_init && cfg->vad_init && cfg->vad_model_name &&
                    cfg->pcm_config.mic_num == 2 && cfg->pcm_config.ref_num == 1 ? ESP_OK : ESP_ERR_INVALID_STATE);
    afe = esp_afe_handle_from_config(cfg);
    ESP_ERROR_CHECK(afe ? ESP_OK : ESP_ERR_NOT_SUPPORTED);
    instance = afe->create_from_config(cfg);
    afe_config_free(cfg);
    ESP_ERROR_CHECK(instance && afe->get_feed_channel_num(instance) == 3 &&
                    afe->get_vadnet_threshold(instance) > 0 ? ESP_OK : ESP_FAIL);
    afe->print_pipeline(instance);
    history = heap_caps_malloc(PREFIX * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    frames_per_block = afe->get_feed_chunksize(instance);
    ESP_LOGI(TAG, "AFE feed=%u fetch=%d samples", (unsigned)frames_per_block, afe->get_fetch_chunksize(instance));
    free_blocks = xQueueCreate(3, sizeof(int16_t *));
    captured = xQueueCreate(3, sizeof(int16_t *));
    ESP_ERROR_CHECK(history && free_blocks && captured ? ESP_OK : ESP_ERR_NO_MEM);
    for (int i = 0; i < 3; i++) {
        int16_t *mmr = heap_caps_aligned_alloc(16, frames_per_block * 3 * sizeof(int16_t), MALLOC_CAP_SPIRAM);
        ESP_ERROR_CHECK(mmr ? ESP_OK : ESP_ERR_NO_MEM);
        xQueueSend(free_blocks, &mmr, 0);
    }
    ESP_ERROR_CHECK(xTaskCreatePinnedToCore(capture, "mic", 4096, NULL, 16, NULL, 1) == pdPASS
                        ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(xTaskCreatePinnedToCore(process, "afe_in", 8192, NULL, 13, NULL, 1) == pdPASS
                        ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(xTaskCreatePinnedToCore(detect, "vad", 8192, NULL, 10, NULL, 0) == pdPASS
                        ? ESP_OK : ESP_ERR_NO_MEM);
}
