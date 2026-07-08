#pragma once

#include "SpeechRecognition.hpp"

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include <stddef.h>

class GlobalVoiceControl {
public:
    static GlobalVoiceControl &instance();

    esp_err_t init();
    esp_err_t setEnabled(bool enabled);
    esp_err_t toggle();
    void deinit();
    void pauseForCloud();
    void resumeAfterCloud();
    void pauseCloudStreamForTts();
    void resumeCloudStreamAfterTts();
    void resumeLocalWakeAfterCloudSession();

    bool isReady() const { return _ready; }
    bool isEnabled() const { return _enabled; }
    float vadLevel() const { return _sr.getVadLevel(); }

    void copyStatus(char *buf, size_t len) const;
    bool consumeStatus(char *buf, size_t len);

private:
    GlobalVoiceControl();
    ~GlobalVoiceControl();

    void setStatus(const char *text);
    void onSpeechEvent(SrEvent event, const std::string &text, float vad_level);

    SpeechRecognition _sr;
    SemaphoreHandle_t _lock;
    bool _ready;
    bool _enabled;
    bool _paused_for_cloud;
    bool _paused_for_tts;
    bool _status_dirty;
    char _status[160];
};
