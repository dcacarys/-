#include "max98357.h"
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <SPIFFS.h>
#include "Audio.h"
#include "driver/i2s.h"
#include "esp_heap_caps.h"
#include <math.h>



static const char *MINIMAX_API_KEY = MINIMAX_API_KEY_PIO;
static const char *MINIMAX_ENDPOINTS[] = {
    "https://api.minimaxi.com/v1/t2a_v2",
    "https://api-bj.minimaxi.com/v1/t2a_v2"
};
static const size_t MINIMAX_ENDPOINT_COUNT = sizeof(MINIMAX_ENDPOINTS) / sizeof(MINIMAX_ENDPOINTS[0]);

static Audio audio;
static int s_bclk = -1;
static int s_lrc  = -1;
static int s_dout = -1;

static String g_voice_id = "male-qn-qingse";
static int    g_speed = 1;
static int    g_vol = 1;
static int    g_pitch = 0;
static const char *g_model = "speech-2.8-hd";

static void printMem(const char *tag) {
    Serial.printf("[MEM][%s] free=%u, largest=%u, internal=%u, psram=%u\n",
                  tag,
                  heap_caps_get_free_size(MALLOC_CAP_8BIT),
                  heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                  heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

static void configureSecureClient(WiFiClientSecure &client) {
    client.setInsecure();
    client.setTimeout(15);
    client.setHandshakeTimeout(15);
}

static String urlEncode(const String &value) {
    const char *hex = "0123456789ABCDEF";
    String encoded;
    encoded.reserve(value.length() * 3);
    for (size_t i = 0; i < value.length(); ++i) {
        uint8_t c = (uint8_t)value[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            encoded += (char)c;
        } else if (c == ' ') {
            encoded += '+';
        } else {
            encoded += '%';
            encoded += hex[(c >> 4) & 0x0F];
            encoded += hex[c & 0x0F];
        }
    }
    return encoded;
}

static bool waitForPlayback(uint32_t startTimeoutMs = 2000, uint32_t maxPlayMs = 20000) {
    uint32_t start = millis();
    bool started = false;
    while (millis() - start < startTimeoutMs) {
        audio.loop();
        if (audio.isRunning()) {
            started = true;
            break;
        }
        delay(1);
    }
    if (!started) return false;

    uint32_t playStart = millis();
    while (audio.isRunning() && millis() - playStart < maxPlayMs) {
        audio.loop();
        delay(1);
    }
    return true;
}

// 启动提示音参数（与 main 解耦）
static const int   START_SAMPLE_RATE = 44100;
static const float START_TONE_FREQ   = 1000.0f;
static float       g_start_phase     = 0.0f;

static void fillStartSine(int16_t *buf, size_t samples) {
    const float two_pi = 6.2831853f;
    const float step   = two_pi * START_TONE_FREQ / START_SAMPLE_RATE;
    const int16_t amp  = 16000;
    for (size_t i = 0; i < samples; ++i) {
        buf[i] = (int16_t)(sinf(g_start_phase) * amp);
        g_start_phase += step;
        if (g_start_phase > two_pi) g_start_phase -= two_pi;
    }
}

// 下载 URL 到 SPIFFS，再播放的兜底方案
static bool downloadToFS(const String &url, const char *path, size_t maxBytes = 600000) {
    WiFiClientSecure client;
    configureSecureClient(client);
    HTTPClient http;
    http.setTimeout(15000);
    Serial.print("[Minimax] download to FS: "); Serial.println(url);
    if (!http.begin(client, url)) {
        Serial.println("[Minimax] http.begin failed");
        return false;
    }
    int code = http.GET();
    Serial.print("[Minimax] GET status: "); Serial.println(code);
    if (code != 200) {
        http.end();
        return false;
    }
    if (!SPIFFS.begin(true)) {
        Serial.println("[FS] mount failed");
        http.end();
        return false;
    }
    if (SPIFFS.exists(path)) SPIFFS.remove(path);
    File f = SPIFFS.open(path, FILE_WRITE);
    if (!f) {
        Serial.println("[FS] open failed");
        http.end();
        return false;
    }
    WiFiClient *stream = http.getStreamPtr();
    uint8_t buf[1024];
    size_t saved = 0;
    while (http.connected()) {
        size_t avail = stream->available();
        if (avail) {
            int rd = stream->readBytes(buf, (avail > sizeof(buf)) ? sizeof(buf) : avail);
            if (rd > 0) {
                f.write(buf, rd);
                saved += rd;
                if (saved > maxBytes) {
                    Serial.println("[FS] abort, file too large");
                    break;
                }
            }
        } else {
            delay(1);
        }
        if (maxBytes && saved >= maxBytes) break;
        if (!stream->connected()) break;
    }
    f.close();
    http.end();
    Serial.print("[FS] saved bytes: "); Serial.println((int)saved);
    return saved > 0;
}

bool max98357Begin(int bclkPin, int lrcPin, int doutPin, int volume) {
    if (!SPIFFS.begin(true)) {
        Serial.println("[FS] SPIFFS mount failed");
    }
    s_bclk = bclkPin;
    s_lrc  = lrcPin;
    s_dout = doutPin;
    audio.setPinout(bclkPin, lrcPin, doutPin);
    audio.setVolume(volume);
    return true;
}

void max98357SetVoice(const String &voiceId) {
    g_voice_id = voiceId;
}

static bool trySpeakUrl(const String &url) {
    Serial.print("TTS URL: ");
    Serial.println(url);
    return audio.connecttohost(url.c_str());
}

static bool downloadPlainHttpToFS(const String &url, const char *path, size_t maxBytes = 600000) {
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(20000);
    Serial.print("[TTS Proxy] download to FS: ");
    Serial.println(url);

    if (!http.begin(client, url)) {
        Serial.println("[TTS Proxy] http.begin failed");
        return false;
    }

    int code = http.GET();
    Serial.print("[TTS Proxy] GET status: ");
    Serial.println(code);
    if (code != HTTP_CODE_OK) {
        String respErr = http.getString();
        if (respErr.length() > 0) {
            Serial.print("[TTS Proxy] resp: ");
            Serial.println(respErr);
        }
        http.end();
        return false;
    }

    if (!SPIFFS.begin(true)) {
        Serial.println("[FS] mount failed");
        http.end();
        return false;
    }
    if (SPIFFS.exists(path)) SPIFFS.remove(path);

    File f = SPIFFS.open(path, FILE_WRITE);
    if (!f) {
        Serial.println("[FS] open failed");
        http.end();
        return false;
    }

    WiFiClient *stream = http.getStreamPtr();
    uint8_t buf[1024];
    size_t saved = 0;
    uint32_t lastDataMs = millis();
    while (http.connected()) {
        int avail = stream->available();
        if (avail > 0) {
            int rd = stream->readBytes(buf, (avail > (int)sizeof(buf)) ? sizeof(buf) : avail);
            if (rd > 0) {
                f.write(buf, rd);
                saved += rd;
                lastDataMs = millis();
                if (maxBytes && saved >= maxBytes) break;
            }
        } else {
            if (millis() - lastDataMs > 3000) break;
            delay(1);
        }
    }

    f.close();
    http.end();
    Serial.print("[TTS Proxy] saved bytes: ");
    Serial.println((int)saved);
    return saved > 128;
}

static bool trySpeakViaProxy(const String &text) {
    const char *base = TTS_PROXY_BASE_URL;
    if (!base || strlen(base) == 0) return false;

    String url = String(base);
    url += "?text=";
    url += urlEncode(text);
    url += "&voice=";
    url += urlEncode(g_voice_id);

    Serial.print("[TTS Proxy] URL: ");
    Serial.println(url);
    printMem("before proxy http");
    if (!downloadPlainHttpToFS(url, "/proxy_tts.mp3")) {
        printMem("proxy download failed");
        return false;
    }
    if (!audio.connecttoFS(SPIFFS, "/proxy_tts.mp3")) {
        Serial.println("[TTS Proxy] connecttoFS failed");
        printMem("proxy connecttoFS failed");
        return false;
    }
    bool ok = waitForPlayback(3000, 20000);
    printMem("after proxy http");
    return ok;
}

static String minimaxRequest(const String &text) {
    if (!(MINIMAX_API_KEY && strlen(MINIMAX_API_KEY) > 0)) {
        Serial.println("[Minimax] API key missing");
        return String();
    }

    WiFiClientSecure client;
    configureSecureClient(client);

    for (size_t i = 0; i < MINIMAX_ENDPOINT_COUNT; ++i) {
        const char *endpoint = MINIMAX_ENDPOINTS[i];
        HTTPClient http;
        http.setTimeout(15000);
        printMem("before https");
        Serial.print("[Minimax] try endpoint: "); Serial.println(endpoint);
        if (!http.begin(client, endpoint)) {
            Serial.println("[Minimax] begin() failed");
            printMem("https begin failed");
            continue;
        }

        http.addHeader("Content-Type", "application/json");
        http.addHeader("Accept", "application/json");
        http.addHeader("User-Agent", "curl/8.7.1");
        String token = String("Bearer ") + MINIMAX_API_KEY;
        http.addHeader("Authorization", token);

        String payload;
        DynamicJsonDocument v2(4096);
        v2["model"] = g_model;
        v2["text"] = text;
        v2["stream"] = false;
        v2["output_format"] = "url";
        JsonObject voice = v2.createNestedObject("voice_setting");
        voice["voice_id"] = g_voice_id;
        voice["speed"] = g_speed;
        voice["vol"] = g_vol;
        voice["pitch"] = g_pitch;
        JsonObject audio_setting = v2.createNestedObject("audio_setting");
        audio_setting["sample_rate"] = 32000;
        audio_setting["bitrate"] = 128000;
        audio_setting["format"] = "mp3";
        audio_setting["channel"] = 1;
        v2["subtitle_enable"] = false;
        v2["continuous_sound"] = false;
        serializeJson(v2, payload);

        int code = http.POST(payload);
        Serial.print("[Minimax] status: "); Serial.println(code);
        printMem("after https post");
        if (code != 200) {
            String respErr = http.getString();
            Serial.print("[Minimax] resp: "); Serial.println(respErr);
            http.end();
            continue;
        }

        String resp = http.getString();
        http.end();
        DynamicJsonDocument respDoc(8192);
        DeserializationError err = deserializeJson(respDoc, resp);
        if (err) {
            Serial.print("[Minimax] JSON parse error: "); Serial.println(err.c_str());
            continue;
        }

        int status_code = respDoc["base_resp"]["status_code"] | -1;
        const char *status_msg = respDoc["base_resp"]["status_msg"] | "";
        if (status_code != 0) {
            Serial.print("[Minimax] base_resp error: "); Serial.println(status_msg);
            continue;
        }

        const char *audioVal = respDoc["data"]["audio"] | "";
        if (audioVal && strlen(audioVal) > 0) {
            String a = String(audioVal);
            if (a.startsWith("http://") || a.startsWith("https://")) {
                return a;
            }
        }
        Serial.println("[Minimax] data.audio missing or not url");
    }
    return String();
}

bool max98357Speak(const String &text) {
    const char *proxy = TTS_PROXY_BASE_URL;
    if (proxy && strlen(proxy) > 0) {
        return trySpeakViaProxy(text);
    }

    String url = minimaxRequest(text);
    if (url.length() == 0) return false;
    bool ok = trySpeakUrl(url);
    if (ok) {
        if (waitForPlayback()) {
            return true;
        }
        Serial.println("[Minimax] stream did not start, fallback to FS");
    }

    // 兜底：下载到 SPIFFS 再播放
    if (downloadToFS(url, "/tts.mp3")) {
        bool okFS = audio.connecttoFS(SPIFFS, "/tts.mp3");
        if (!okFS) {
            Serial.println("[Minimax] connecttoFS failed");
            return false;
        }
        return waitForPlayback();
    }
    return false;
}

void max98357Loop() {
    audio.loop();
}

// 播放启动提示音（使用 I2S_NUM_1，避免与 Audio 的 I2S_NUM_0 冲突）
void max98357PlayStartupTone(uint32_t duration_ms) {
    i2s_config_t config = {};
    config.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
    config.sample_rate = START_SAMPLE_RATE;
    config.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    config.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
    config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    config.intr_alloc_flags = 0;
    config.dma_buf_count = 8;
    config.dma_buf_len = 256;
    config.use_apll = false;
    config.tx_desc_auto_clear = true;
    config.fixed_mclk = 0;

    i2s_pin_config_t pins = {};
    pins.bck_io_num = s_bclk;
    pins.ws_io_num = s_lrc;
    pins.data_out_num = s_dout;
    pins.data_in_num = I2S_PIN_NO_CHANGE;

    i2s_driver_install(I2S_NUM_1, &config, 0, nullptr);
    i2s_set_pin(I2S_NUM_1, &pins);
    i2s_set_clk(I2S_NUM_1, START_SAMPLE_RATE, I2S_BITS_PER_SAMPLE_16BIT, I2S_CHANNEL_MONO);

    int16_t buffer[256];
    uint32_t start = millis();
    while (millis() - start < duration_ms) {
        fillStartSine(buffer, 256);
        size_t written = 0;
        i2s_write(I2S_NUM_1, buffer, sizeof(buffer), &written, portMAX_DELAY);
    }

    i2s_zero_dma_buffer(I2S_NUM_1);
    i2s_driver_uninstall(I2S_NUM_1);
}
