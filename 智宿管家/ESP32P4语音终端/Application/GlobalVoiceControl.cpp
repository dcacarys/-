#include "GlobalVoiceControl.hpp"

#include "SpeechCommandConfig.hpp"
#include "VoiceCommandRouter.hpp"
#include "VoiceFeedback.hpp"
#include "VoiceStatusBar.hpp"
#include "XiaozhiAgent.hpp"
#include "XiaozhiCloudAgent.hpp"

#include "esp_log.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "GlobalVoice";

GlobalVoiceControl &GlobalVoiceControl::instance()
{
    static GlobalVoiceControl inst;
    return inst;
}

GlobalVoiceControl::GlobalVoiceControl()
    : _lock(xSemaphoreCreateMutex())
    , _ready(false)
    , _enabled(false)
    , _paused_for_cloud(false)
    , _paused_for_tts(false)
    , _status_dirty(true)
{
    snprintf(_status, sizeof(_status), "Voice recognition off");
}

GlobalVoiceControl::~GlobalVoiceControl()
{
    deinit();
    if (_lock) {
        vSemaphoreDelete(_lock);
        _lock = nullptr;
    }
}

esp_err_t GlobalVoiceControl::init()
{
    if (_ready) {
        return ESP_OK;
    }

    _sr.setCommandPhrases(makeVoiceRecorderCommandPhrases());
    _sr.setAudioCallback([](const int16_t *pcm, size_t bytes) {
        XiaozhiCloudAgent::instance().sendPcm(pcm, bytes);
    });
    esp_err_t ret = _sr.init([this](SrEvent event, const std::string &text, float vad_level) {
        onSpeechEvent(event, text, vad_level);
    });
    if (ret != ESP_OK) {
        char msg[96];
        snprintf(msg, sizeof(msg), "Voice init failed: %s", esp_err_to_name(ret));
        setStatus(msg);
        ESP_LOGW(TAG, "%s", msg);
        return ret;
    }

    _ready = true;
    setStatus("Voice recognition ready");
    VoiceStatusBar::instance().setIdle();
    ESP_LOGI(TAG, "Speech recognition ready");
    return ESP_OK;
}

esp_err_t GlobalVoiceControl::setEnabled(bool enabled)
{
    if (enabled == _enabled) {
        return ESP_OK;
    }

    if (enabled) {
        esp_err_t ret = init();
        if (ret != ESP_OK) {
            return ret;
        }
        setStatus("Listening for wake word...");
        ret = _sr.start();
        if (ret != ESP_OK) {
            char msg[96];
            snprintf(msg, sizeof(msg), "Voice start failed: %s", esp_err_to_name(ret));
            setStatus(msg);
            ESP_LOGW(TAG, "%s", msg);
            return ret;
        }
        _enabled = true;
        VoiceStatusBar::instance().setListening();
        return ESP_OK;
    }

    _sr.stop();
    _enabled = false;
    _paused_for_tts = false;
    setStatus("Voice recognition off");
    VoiceStatusBar::instance().setIdle();
    return ESP_OK;
}

esp_err_t GlobalVoiceControl::toggle()
{
    return setEnabled(!_enabled);
}

void GlobalVoiceControl::deinit()
{
    if (_enabled) {
        _sr.stop();
        _enabled = false;
    }
    _paused_for_tts = false;
    if (_ready) {
        _sr.deinit();
        _ready = false;
    }
    setStatus("Voice recognition off");
}

void GlobalVoiceControl::pauseForCloud()
{
    if (!_ready || !_enabled || _paused_for_cloud) {
        return;
    }

    ESP_LOGI(TAG, "pause SR tasks for cloud connect");
    esp_err_t ret = _sr.stop();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "pauseForCloud: SR stop failed: %s", esp_err_to_name(ret));
        return;
    }
    _paused_for_cloud = true;
    setStatus("Connecting Xiaozhi...");
}

void GlobalVoiceControl::resumeAfterCloud()
{
    if (!_ready || !_enabled || !_paused_for_cloud) {
        return;
    }

    ESP_LOGI(TAG, "start cloud audio stream after cloud connect");
    esp_err_t ret = _sr.startCloudStream();
    if (ret != ESP_OK) {
        char msg[96];
        snprintf(msg, sizeof(msg), "Cloud audio failed: %s", esp_err_to_name(ret));
        setStatus(msg);
        ESP_LOGW(TAG, "%s", msg);
        XiaozhiCloudAgent::instance().stopSession();
    } else {
        setStatus("Xiaozhi listening...");
        VoiceStatusBar::instance().setExecuting("小智正在听");
    }
    _paused_for_cloud = false;
}

void GlobalVoiceControl::pauseCloudStreamForTts()
{
    if (!_ready || !_enabled || _paused_for_tts) {
        return;
    }

    ESP_LOGI(TAG, "pause cloud audio stream for TTS");
    esp_err_t ret = _sr.stop();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "pauseCloudStreamForTts: SR stop failed: %s", esp_err_to_name(ret));
        return;
    }
    _paused_for_tts = true;
    setStatus("Xiaozhi speaking...");
}

void GlobalVoiceControl::resumeCloudStreamAfterTts()
{
    if (!_ready || !_enabled || !_paused_for_tts) {
        return;
    }

    ESP_LOGI(TAG, "resume cloud audio stream after TTS");
    vTaskDelay(pdMS_TO_TICKS(500));
    esp_err_t ret = _sr.startCloudStream();
    if (ret != ESP_OK) {
        char msg[96];
        snprintf(msg, sizeof(msg), "Cloud listening resume failed: %s", esp_err_to_name(ret));
        setStatus(msg);
        ESP_LOGW(TAG, "%s", msg);
    } else {
        setStatus("Xiaozhi listening...");
        VoiceStatusBar::instance().setExecuting("灏忔櫤姝ｅ湪鍚?");
    }
    _paused_for_tts = false;
}

void GlobalVoiceControl::resumeLocalWakeAfterCloudSession()
{
    if (!_ready || !_enabled) {
        return;
    }

    ESP_LOGI(TAG, "resume local wake listening after cloud session");
    _sr.stop();
    _paused_for_cloud = false;
    _paused_for_tts = false;

    vTaskDelay(pdMS_TO_TICKS(500));
    esp_err_t ret = _sr.start();
    if (ret != ESP_OK) {
        char msg[96];
        snprintf(msg, sizeof(msg), "Wake listening resume failed: %s", esp_err_to_name(ret));
        setStatus(msg);
        ESP_LOGW(TAG, "%s", msg);
        return;
    }

    setStatus("Listening for wake word...");
    VoiceStatusBar::instance().setListening();
}

void GlobalVoiceControl::copyStatus(char *buf, size_t len) const
{
    if (!buf || len == 0) {
        return;
    }

    if (_lock) {
        xSemaphoreTake(_lock, portMAX_DELAY);
    }
    snprintf(buf, len, "%s", _status);
    if (_lock) {
        xSemaphoreGive(_lock);
    }
}

bool GlobalVoiceControl::consumeStatus(char *buf, size_t len)
{
    if (!buf || len == 0) {
        return false;
    }

    bool dirty = false;
    if (_lock) {
        xSemaphoreTake(_lock, portMAX_DELAY);
    }
    dirty = _status_dirty;
    snprintf(buf, len, "%s", _status);
    _status_dirty = false;
    if (_lock) {
        xSemaphoreGive(_lock);
    }
    return dirty;
}

void GlobalVoiceControl::setStatus(const char *text)
{
    if (!text) {
        text = "";
    }
    if (_lock) {
        xSemaphoreTake(_lock, portMAX_DELAY);
    }
    snprintf(_status, sizeof(_status), "%s", text);
    _status_dirty = true;
    if (_lock) {
        xSemaphoreGive(_lock);
    }
}

void GlobalVoiceControl::onSpeechEvent(SrEvent event, const std::string &text, float vad_level)
{
    (void)vad_level;

    char msg[160];
    switch (event) {
    case SR_EVT_WAKEUP:
        setStatus("Xiaozhi wake word detected");
        XiaozhiAgent::instance().onWakeWord();
        break;
    case SR_EVT_COMMAND:
        VoiceStatusBar::instance().setExecuting("执行中");
        if (XiaozhiAgent::instance().onCommandId(_sr.getLastCommandId(), msg, sizeof(msg))) {
            setStatus(msg);
            break;
        }
        VoiceStatusBar::instance().showError("未识别");
        VoiceFeedback::instance().playUnrecognized();
        snprintf(msg, sizeof(msg), "Command: %s", text.empty() ? "recognized" : text.c_str());
        setStatus(msg);
        break;
    case SR_EVT_TIMEOUT:
        setStatus("Listening for wake word...");
        XiaozhiAgent::instance().onTimeout();
        break;
    case SR_EVT_VAD_ON:
        setStatus("Speech detected...");
        VoiceStatusBar::instance().setRecognizing();
        break;
    case SR_EVT_VAD_OFF:
        if (_enabled) {
            setStatus("Listening...");
            VoiceStatusBar::instance().setListening();
        }
        break;
    case SR_EVT_ERROR:
        setStatus(text.empty() ? "Voice recognition error" : text.c_str());
        XiaozhiAgent::instance().onError(text.empty() ? "语音识别错误" : text.c_str());
        break;
    default:
        break;
    }
}
