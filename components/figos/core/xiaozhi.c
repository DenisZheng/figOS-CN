// figOS-CN 修改：小智协议、编解码和音频队列由系统持有。
#include "fig_xiaozhi.h"
#include "fig_perm.h"
#include "figos.h"
#include "audio.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include "esp_audio_dec.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_xiaozhi_chat.h"
#include "esp_xiaozhi_info.h"
#include "esp_opus_enc.h"
#include "esp_opus_dec.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

// esp_audio_codec 建议编码栈约 40 KiB、解码栈约 20 KiB，另留调用方余量。
#define ENCODE_STACK (48 * 1024)
#define DECODE_STACK (32 * 1024)
#define MIC_BLOCKS 16
#define RX_BLOCKS 8
#define AUDIO_PACKET_MAX 2048
#define AUDIO_PCM_MAX (48 * 120 * 2 * 2)
#define MIC_SAMPLES (FIG_MIC_RATE / 50)

typedef struct { int16_t pcm[MIC_SAMPLES]; } mic_block_t;
typedef struct { int rate, duration, channels; } format_t;
typedef struct {
    unsigned turn;
    format_t format;
    int len;
    uint8_t data[AUDIO_PACKET_MAX];
} rx_block_t;
typedef enum { CMD_OPEN, CMD_LISTEN, CMD_FRAME, CMD_STOP, CMD_INTERRUPT, CMD_CLOSE } action_t;
typedef struct { action_t action; unsigned turn; mic_block_t *block; } command_t;

typedef struct {
    mic_block_t mic[MIC_BLOCKS];
    rx_block_t rx[RX_BLOCKS];
    int16_t input[16 * 120], resampled[48 * 120 * 2];
    uint8_t opus[4096], pcm[AUDIO_PCM_MAX];
    int16_t mono[16 * 120];
} buffers_t;

static buffers_t *buf;
static QueueHandle_t commands, micFree, rxFree, rxQueue, encoded;
static TaskHandle_t txTask;
static atomic_uint sentFrames;
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static fig_xiaozhi_snapshot_t view;
static const struct fig_app *owner;
static bool recording;
static atomic_uint turn, accepting, listenReady;
static format_t format;
static esp_xiaozhi_chat_handle_t chat;
static bool connected;
static void *encoder;
static size_t used;

static bool update(unsigned id, fig_xiaozhi_state_t state, const char *detail)
{
    portENTER_CRITICAL(&mux);
    bool current = id && id == turn;
    if (current) {
        view.state = state;
        view.activation_code[0] = view.error[0] = 0;
        if (state == FIG_XIAOZHI_ACTIVATING) snprintf(view.activation_code, sizeof view.activation_code, "%s", detail);
        if (state == FIG_XIAOZHI_ERROR) {
            snprintf(view.error, sizeof view.error, "%s", detail);
            accepting = listenReady = 0;
        }
    }
    portEXIT_CRITICAL(&mux);
    return current;
}

static void fail(unsigned id, const char *reason)
{
    if (update(id, FIG_XIAOZHI_ERROR, reason)) {
        audio_play_cancel();
        ESP_LOGW("xiaozhi", "%s", reason);
    }
}

static fig_xiaozhi_state_t state_get(void)
{
    portENTER_CRITICAL(&mux);
    fig_xiaozhi_state_t state = view.state;
    portEXIT_CRITICAL(&mux);
    return state;
}

// 音频帧和停止命令走同一条队列，最后一帧一定排在停止之前。
static void enqueue(action_t action, mic_block_t *block)
{
    command_t cmd = { action, turn, block };
    if (xQueueSend(commands, &cmd, 0) != pdTRUE) {
        if (block) xQueueSend(micFree, &block, 0);
        fail(cmd.turn, "Voice queue full");
    }
}

static void mic_frame(const int16_t *pcm, size_t samples, void *ctx)
{
    (void)ctx;
    if (!accepting || accepting != turn || samples != MIC_SAMPLES) return;
    mic_block_t *block;
    if (xQueueReceive(micFree, &block, 0) != pdTRUE) { fail(turn, "Microphone overrun"); return; }
    memcpy(block->pcm, pcm, sizeof block->pcm);
    enqueue(CMD_FRAME, block);
}

static void audio_received(const uint8_t *data, int len, void *ctx)
{
    (void)ctx;
    unsigned id = accepting;
    if (!id || id != turn || !data || len <= 0 || len > AUDIO_PACKET_MAX) return;
    rx_block_t *block;
    if (xQueueReceive(rxFree, &block, 0) != pdTRUE) return;
    block->turn = id;
    block->len = len;
    block->format = format;
    memcpy(block->data, data, len);
    if (xQueueSend(rxQueue, &block, 0) != pdTRUE) xQueueSend(rxFree, &block, 0);
}

static atomic_uint ended;

static void event_received(esp_xiaozhi_chat_event_t event, void *data, void *ctx)
{
    (void)ctx;
    unsigned id = accepting;
    if (!id || id != turn) return;
    if (event == ESP_XIAOZHI_CHAT_EVENT_CHAT_ERROR) {
        const esp_xiaozhi_chat_error_info_t *error = data;
        const char *source = error && error->source ? error->source : "";
        if (!strcmp(source, "udp_probe_timeout")) fail(id, "UDP probe timeout");
        else if (!strcmp(source, "receive_timeout")) fail(id, "Receive timeout");
        else if (!strcmp(source, "transport")) fail(id, "Transport error");
        else fail(id, "Network error");
    } else if (event == ESP_XIAOZHI_CHAT_EVENT_CHAT_TTS_STATE && data) {
        const esp_xiaozhi_chat_tts_state_t *tts = data;
        if (tts->state == ESP_XIAOZHI_CHAT_TTS_STATE_START) {
            ended = 0;
            update(id, FIG_XIAOZHI_SPEAKING, NULL);
        } else if (tts->state == ESP_XIAOZHI_CHAT_TTS_STATE_STOP) {
            fig_xiaozhi_state_t state = state_get();
            if (state != FIG_XIAOZHI_SPEAKING && state != FIG_XIAOZHI_THINKING) return;
            ended = id;
            rx_block_t *wake = NULL;
            xQueueSend(rxQueue, &wake, 0);
        }
    }
}

static bool bootstrap(unsigned id)
{
    const esp_xiaozhi_chat_bootstrap_config_t endpoint = { .url = CONFIG_XIAOZHI_OTA_URL };
    while (turn == id && !chat) {
        esp_xiaozhi_chat_info_t info = {0};
        esp_err_t ret = esp_xiaozhi_chat_get_info_with_config(&info, &endpoint);
        if (ret != ESP_OK || turn != id) {
            esp_xiaozhi_chat_free_info(&info);
            fail(id, "Network error");
            return false;
        }
        if (info.has_activation_code || info.has_activation_challenge) {
            if (info.has_activation_code) update(id, FIG_XIAOZHI_ACTIVATING, info.activation_code);
            ret = info.has_activation_challenge ? esp_xiaozhi_chat_activate(&info, &endpoint) : ESP_ERR_TIMEOUT;
            esp_xiaozhi_chat_free_info(&info);
            if (ret != ESP_OK && ret != ESP_ERR_TIMEOUT) {
                fail(id, "Activation failed");
                return false;
            }
            command_t next;
            if (xQueuePeek(commands, &next, pdMS_TO_TICKS(3000)) == pdTRUE) return false;
            continue;
        }
        esp_xiaozhi_chat_config_t config = ESP_XIAOZHI_CHAT_DEFAULT_CONFIG();
        config.audio_type = ESP_XIAOZHI_CHAT_AUDIO_TYPE_OPUS;
        config.audio_callback = audio_received;
        config.event_callback = event_received;
        config.has_mqtt_config = info.has_mqtt_config;
        config.has_websocket_config = info.has_websocket_config;
        ret = (info.has_mqtt_config || info.has_websocket_config) ?
              esp_xiaozhi_chat_init(&config, &chat) : ESP_ERR_INVALID_RESPONSE;
        esp_xiaozhi_chat_free_info(&info);
        if (ret != ESP_OK) { fail(id, "Chat setup failed"); return false; }
    }
    return turn == id;
}

typedef struct {
    int ms;
    esp_opus_enc_frame_duration_t enc;
    esp_opus_dec_frame_duration_t dec;
} opus_duration_t;

static opus_duration_t opus_duration(int ms)
{
    static const opus_duration_t durations[] = {
        { 10, ESP_OPUS_ENC_FRAME_DURATION_10_MS, ESP_OPUS_DEC_FRAME_DURATION_10_MS },
        { 20, ESP_OPUS_ENC_FRAME_DURATION_20_MS, ESP_OPUS_DEC_FRAME_DURATION_20_MS },
        { 40, ESP_OPUS_ENC_FRAME_DURATION_40_MS, ESP_OPUS_DEC_FRAME_DURATION_40_MS },
        { 60, ESP_OPUS_ENC_FRAME_DURATION_60_MS, ESP_OPUS_DEC_FRAME_DURATION_60_MS },
        { 80, ESP_OPUS_ENC_FRAME_DURATION_80_MS, ESP_OPUS_DEC_FRAME_DURATION_80_MS },
        { 100, ESP_OPUS_ENC_FRAME_DURATION_100_MS, ESP_OPUS_DEC_FRAME_DURATION_100_MS },
        { 120, ESP_OPUS_ENC_FRAME_DURATION_120_MS, ESP_OPUS_DEC_FRAME_DURATION_120_MS },
    };
    for (size_t i = 0; i < sizeof durations / sizeof durations[0]; i++)
        if (durations[i].ms == ms) return durations[i];
    return (opus_duration_t){ 0, ESP_OPUS_ENC_FRAME_DURATION_ARG, ESP_OPUS_DEC_FRAME_DURATION_INVALID };
}

static bool open_encoder(void **encoder, int rate, int duration, int channels)
{
    esp_opus_enc_frame_duration_t frame = opus_duration(duration).enc;
    if (frame == ESP_OPUS_ENC_FRAME_DURATION_ARG ||
            (rate != 8000 && rate != 12000 && rate != 16000 && rate != 24000 && rate != 48000) ||
            (channels != 1 && channels != 2)) return false;
    esp_opus_enc_config_t config = ESP_OPUS_ENC_CONFIG_DEFAULT();
    config.sample_rate = rate;
    config.channel = channels == 1 ? ESP_AUDIO_MONO : ESP_AUDIO_DUAL;
    config.bits_per_sample = ESP_AUDIO_BIT16;
    config.bitrate = rate > 16000 ? 48000 : 24000;
    config.frame_duration = frame;
    config.application_mode = ESP_OPUS_ENC_APPLICATION_VOIP;
    config.complexity = 0;
    config.enable_fec = true;
    config.enable_dtx = rate <= 16000;
    return esp_opus_enc_open(&config, sizeof config, encoder) == ESP_AUDIO_ERR_OK;
}

static size_t encode_mic_frame(void)
{
    const int16_t *input = buf->input;
    int16_t *resampled = buf->resampled;
    int rate = format.rate, duration = format.duration, channels = format.channels;
    size_t input_samples = FIG_MIC_RATE * duration / 1000;
    size_t output_samples = (size_t)rate * (size_t)duration / 1000;
    for (size_t i = 0; i < output_samples; i++) {
        float source = (float)i * FIG_MIC_RATE / rate;
        size_t lo = (size_t)source;
        if (lo >= input_samples) lo = input_samples - 1;
        size_t hi = lo + 1 < input_samples ? lo + 1 : lo;
        float frac = (float)(source - lo);
        int16_t sample = (int16_t)((float)input[lo] * (1.0f - frac) + (float)input[hi] * frac);
        resampled[i * channels] = sample;
        if (channels == 2) resampled[i * 2 + 1] = sample;
    }
    esp_audio_enc_in_frame_t in = {
        .buffer = (uint8_t *)resampled,
        .len = output_samples * (size_t)channels * sizeof(int16_t),
    };
    esp_audio_enc_out_frame_t out = { .buffer = buf->opus, .len = sizeof buf->opus };
    return esp_opus_enc_process(encoder, &in, &out) == ESP_AUDIO_ERR_OK ? out.encoded_bytes : 0;
}

static void audio_tx_task(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        size_t bytes = encode_mic_frame();
        xQueueSend(encoded, &bytes, portMAX_DELAY);
    }
}

static bool send_samples(const int16_t *pcm, size_t count)
{
    size_t frame = FIG_MIC_RATE * format.duration / 1000;
    while (count) {
        size_t n = frame - used < count ? frame - used : count;
        if (pcm) {
            memcpy(buf->input + used, pcm, n * sizeof *pcm);
            pcm += n;
        } else memset(buf->input + used, 0, n * sizeof *buf->input);
        used += n;
        count -= n;
        if (used == frame) {
            used = 0;
            // 只有协议任务等待编码结果，取回前不复用输入缓冲，也不关闭编码器。
            unsigned id = accepting;
            xTaskNotifyGive(txTask);
            size_t bytes;
            if (xQueueReceive(encoded, &bytes, portMAX_DELAY) != pdTRUE || !bytes) return false;
            if (!id || id != turn || accepting != id) return true;
            if (esp_xiaozhi_chat_send_audio_data(chat, (const char *)buf->opus, bytes) != ESP_OK) return false;
            sentFrames++;
        }
    }
    return true;
}

static bool close_chat(void)
{
    if (encoder) { esp_opus_enc_close(encoder); encoder = NULL; }
    used = 0;
    if (!chat) return true;
    // stop 不一定清除 SDK 的连接事件位。销毁旧实例，防止重连时提前通过握手等待。
    if (esp_xiaozhi_chat_deinit(chat) != ESP_OK) return false;
    chat = 0;
    connected = false;
    return true;
}

static bool begin_turn(unsigned id, bool interrupt)
{
    // TTS 回调不带轮次。打断时先等旧实例的回调全部退出，再让新会话接收音频。
    if (connected && (interrupt || !esp_xiaozhi_chat_is_audio_channel_opened(chat))) {
        if (!close_chat()) return false;
    }
    if (!bootstrap(id)) return false;
    if (!connected) {
        if (esp_xiaozhi_chat_start(chat) != ESP_OK) return false;
        connected = true;
    }
    if (!esp_xiaozhi_chat_is_audio_channel_opened(chat)) {
        esp_xiaozhi_chat_audio_t offer = { .format = "opus", .sample_rate = FIG_MIC_RATE, .channels = 1, .frame_duration = 60 };
        if (esp_xiaozhi_chat_open_audio_channel(chat, &offer, NULL, 0) != ESP_OK) return false;
    }
    if (id != turn) return false;
    esp_xiaozhi_chat_audio_t audio = {0};
    if (esp_xiaozhi_chat_get_audio_params(chat, &audio) != ESP_OK || !audio.format || strcmp(audio.format, "opus")) return false;
    used = 0;
    if (encoder) { esp_opus_enc_close(encoder); encoder = NULL; }
    if (!open_encoder(&encoder, audio.sample_rate, audio.frame_duration, audio.channels)) return false;
    format = (format_t){ audio.sample_rate, audio.frame_duration, audio.channels };
    sentFrames = 0;
    accepting = id;
    if (esp_xiaozhi_chat_send_start_listening(chat, ESP_XIAOZHI_CHAT_LISTENING_MODE_AUTO) != ESP_OK) return false;
    if (id == turn && accepting == id) listenReady = id;
    return true;
}

static void service_task(void *arg)
{
    (void)arg;
    for (;;) {
        command_t cmd;
        // 服务端 goodbye 不触发 TTS stop；仅在本轮尚未结束时检查通道，空闲时无限等待。
        unsigned active = accepting;
        if (xQueueReceive(commands, &cmd, active ? pdMS_TO_TICKS(500) : portMAX_DELAY) != pdTRUE) {
            if (active && active == turn && active == accepting && ended != active &&
                !esp_xiaozhi_chat_is_audio_channel_opened(chat)) fail(active, "Channel closed");
            continue;
        }
        unsigned id = cmd.turn;
        if (cmd.action == CMD_CLOSE) {
            if (!close_chat()) fail(id, "Disconnect failed");
        } else if (id == turn) {
            switch (cmd.action) {
            case CMD_OPEN:
                if (bootstrap(id)) update(id, FIG_XIAOZHI_READY, NULL);
                break;
            case CMD_INTERRUPT:
            case CMD_LISTEN:
                if (state_get() == FIG_XIAOZHI_ERROR) break;
                if (!begin_turn(id, cmd.action == CMD_INTERRUPT)) {
                    if (state_get() != FIG_XIAOZHI_ERROR) fail(id, "Connection failed");
                    if (!close_chat()) fail(id, "Disconnect failed");
                }
                break;
            case CMD_FRAME:
                if (accepting == id && state_get() != FIG_XIAOZHI_SPEAKING &&
                    !send_samples(cmd.block->pcm, MIC_SAMPLES)) fail(id, "Audio upload failed");
                break;
            case CMD_STOP:
                if (accepting == id && state_get() == FIG_XIAOZHI_THINKING &&
                    ((used && !send_samples(NULL, FIG_MIC_RATE * format.duration / 1000 - used)) ||
                     esp_xiaozhi_chat_send_stop_listening(chat) != ESP_OK)) fail(id, "Stop listening failed");
                break;
            default: break;
            }
        }
        if (cmd.block) xQueueSend(micFree, &cmd.block, 0);
    }
}

static void play_packet(void *decoder, rx_block_t *block)
{
    esp_audio_dec_in_raw_t in = { .buffer = block->data, .len = block->len };
    esp_audio_dec_out_frame_t out = { .buffer = buf->pcm, .len = sizeof buf->pcm };
    esp_audio_dec_info_t info = {0};
    if (esp_opus_dec_decode(decoder, &in, &out, &info) != ESP_AUDIO_ERR_OK || !out.decoded_size) {
        fail(block->turn, "Audio decode failed");
        return;
    }
    int16_t *pcm = (int16_t *)buf->pcm;
    int channels = block->format.channels, rate = block->format.rate;
    size_t frames = out.decoded_size / (sizeof *pcm * channels);
    if (channels == 2) for (size_t i = 0; i < frames; i++)
        pcm[i] = (int16_t)(((int32_t)pcm[2*i] + pcm[2*i+1]) / 2);
    size_t n = frames * FIG_MIC_RATE / rate;
    if (n > sizeof buf->mono / sizeof *buf->mono) { fail(block->turn, "Audio frame too long"); return; }
    for (size_t i = 0; i < n; i++) {
        float at = (float)i * rate / FIG_MIC_RATE;
        size_t lo = (size_t)at, hi = lo + 1 < frames ? lo + 1 : lo;
        float frac = at - lo;
        buf->mono[i] = (int16_t)(pcm[lo] * (1 - frac) + pcm[hi] * frac);
    }
    uint32_t generation = audio_play_generation();
    if (block->turn == turn && accepting == block->turn) audio_play(buf->mono, n, generation);
}

static void audio_rx_task(void *arg)
{
    (void)arg;
    void *decoder = NULL;
    unsigned decoded = 0, played = 0;
    for (;;) {
        rx_block_t *block;
        if (xQueueReceive(rxQueue, &block, portMAX_DELAY) != pdTRUE) continue;
        if (block && block->turn == turn && block->turn == accepting) {
            if (decoded != block->turn) {
                if (decoder) esp_opus_dec_close(decoder);
                decoder = NULL;
                esp_opus_dec_cfg_t cfg = {
                    .sample_rate = block->format.rate,
                    .channel = block->format.channels == 2 ? ESP_AUDIO_DUAL : ESP_AUDIO_MONO,
                    .frame_duration = opus_duration(block->format.duration).dec,
                };
                if (esp_opus_dec_open(&cfg, sizeof cfg, &decoder) != ESP_AUDIO_ERR_OK)
                    fail(block->turn, "Audio decoder unavailable");
                else { decoded = block->turn; played = 0; }
            }
            if (decoder) { play_packet(decoder, block); played++; }
        }
        if (block) xQueueSend(rxFree, &block, 0);
        unsigned id = ended;
        if (id && id == turn && id == accepting && !uxQueueMessagesWaiting(rxQueue)) {
            audio_play_end();
            ESP_LOGI("xiaozhi", "turn complete: tx=%u rx=%u stack free tx=%u rx=%u", sentFrames,
                     decoded == id ? played : 0, (unsigned)uxTaskGetStackHighWaterMark(txTask),
                     (unsigned)uxTaskGetStackHighWaterMark(NULL));
            update(id, FIG_XIAOZHI_READY, NULL);
            atomic_compare_exchange_strong(&accepting, &id, 0);
        }
    }
}

static bool init_service(void)
{
    buf = heap_caps_calloc(1, sizeof *buf, MALLOC_CAP_SPIRAM);
    commands = xQueueCreate(MIC_BLOCKS + 8, sizeof(command_t));
    micFree = xQueueCreate(MIC_BLOCKS, sizeof(mic_block_t *));
    rxFree = xQueueCreate(RX_BLOCKS, sizeof(rx_block_t *));
    rxQueue = xQueueCreate(RX_BLOCKS + 1, sizeof(rx_block_t *));
    encoded = xQueueCreate(1, sizeof(size_t));
    if (buf && commands && micFree && rxFree && rxQueue && encoded) {
        for (int i = 0; i < MIC_BLOCKS; i++) {
            mic_block_t *p = &buf->mic[i];
            xQueueSend(micFree, &p, 0);
        }
        for (int i = 0; i < RX_BLOCKS; i++) {
            rx_block_t *p = &buf->rx[i];
            xQueueSend(rxFree, &p, 0);
        }
        TaskHandle_t rx;
        if (xTaskCreatePinnedToCoreWithCaps(audio_rx_task, "xz_rx", DECODE_STACK, NULL, 5, &rx, 0, MALLOC_CAP_SPIRAM) == pdPASS) {
            if (xTaskCreatePinnedToCoreWithCaps(audio_tx_task, "xz_tx", ENCODE_STACK, NULL, 5, &txTask, 0, MALLOC_CAP_SPIRAM) == pdPASS) {
                // 激活时官方组件会写 NVS，关闭 Flash 缓存期间栈必须在内部 RAM。
                if (xTaskCreatePinnedToCore(service_task, "xiaozhi", 8192, NULL, 4, NULL, 0) == pdPASS) return true;
                vTaskDeleteWithCaps(txTask);
            }
            vTaskDeleteWithCaps(rx);
        }
    }
    if (encoded) vQueueDelete(encoded);
    if (commands) vQueueDelete(commands);
    if (micFree) vQueueDelete(micFree);
    if (rxFree) vQueueDelete(rxFree);
    if (rxQueue) vQueueDelete(rxQueue);
    heap_caps_free(buf);
    buf = NULL;
    return false;
}

static void new_turn(void)
{
    ++turn;
    accepting = listenReady = 0;
    audio_play_cancel();
    update(turn, FIG_XIAOZHI_CONNECTING, NULL);
}

void fig_xiaozhi_start(const struct fig_app *app)
{
    if (!app) return;
    owner = app;
    new_turn();
    if (!buf && !init_service()) { fail(turn, "Voice memory error"); return; }
    enqueue(CMD_OPEN, NULL);
}

void fig_xiaozhi_leave(const struct fig_app *app)
{
    if (!app || app != owner) return;
    owner = NULL;
    if (recording) fig_mic_stop_stream(app);
    recording = false;
    new_turn();
    if (buf) enqueue(CMD_CLOSE, NULL);
}

void fig_xiaozhi_listen(const struct fig_app *app)
{
    if (!app || app != owner || recording || fig_permission(app, FIG_PERM_MIC) != FIG_PERM_ALLOWED) return;
    bool retry = state_get() == FIG_XIAOZHI_ERROR;
    if (!buf && !init_service()) { fail(turn, "Voice memory error"); return; }
    new_turn();
    if (retry) enqueue(CMD_CLOSE, NULL);
    enqueue(CMD_LISTEN, NULL);
}

void fig_xiaozhi_stop_listening(const struct fig_app *app)
{
    if (!app || app != owner || !recording) return;
    fig_mic_stop_stream(app);
    recording = false;
    portENTER_CRITICAL(&mux);
    bool stop = view.state == FIG_XIAOZHI_LISTENING;
    if (stop) view.state = FIG_XIAOZHI_THINKING;
    portEXIT_CRITICAL(&mux);
    if (stop) enqueue(CMD_STOP, NULL);
}

void fig_xiaozhi_interrupt(const struct fig_app *app)
{
    if (!app || app != owner || !buf) return;
    if (recording) fig_mic_stop_stream(app);
    recording = false;
    new_turn();
    enqueue(CMD_INTERRUPT, NULL);
}

void fig_xiaozhi_step(const struct fig_app *app)
{
    if (!app || app != owner) return;
    if (fig_app_foreground() != app || fig_locked()) { fig_xiaozhi_leave(app); return; }
    fig_xiaozhi_state_t state = state_get();
    if (recording && (state != FIG_XIAOZHI_LISTENING || !fig_mic_live() || fig_mic_seconds() >= 15.0f))
        fig_xiaozhi_stop_listening(app);
    unsigned id = atomic_exchange(&listenReady, 0);
    if (id && id == turn && accepting == id && state == FIG_XIAOZHI_CONNECTING) {
        recording = fig_mic_start_stream(app, mic_frame, NULL);
        if (recording) update(id, FIG_XIAOZHI_LISTENING, NULL);
        else { fail(id, "Microphone unavailable"); enqueue(CMD_CLOSE, NULL); }
    }
}

void fig_xiaozhi_snapshot(const struct fig_app *app, fig_xiaozhi_snapshot_t *out)
{
    if (!out) return;
    portENTER_CRITICAL(&mux);
    *out = view;
    portEXIT_CRITICAL(&mux);
    if (!app || app != owner) *out = (fig_xiaozhi_snapshot_t){ .state = FIG_XIAOZHI_CONNECTING };
    out->microphone_live = app && app == owner && recording && fig_mic_live();
}
