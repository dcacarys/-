#include "VoiceFeedback.hpp"

#include "audio_player.h"
#include "bsp_board_extra.h"
#include "esp_err.h"
#include "esp_log.h"

#include <string.h>

static const char *TAG = "VoiceFeedback";
#define VOICE_DIR "/spiffs/voice"

VoiceFeedback &VoiceFeedback::instance()
{
    static VoiceFeedback feedback;
    return feedback;
}

VoiceFeedback::VoiceFeedback()
    : _ready(false)
{
}

void VoiceFeedback::init()
{
    if (_ready) {
        return;
    }

    esp_err_t ret = bsp_extra_player_init();
    if (ret == ESP_OK || ret == ESP_ERR_INVALID_STATE) {
        _ready = true;
    } else {
        ESP_LOGW(TAG, "player init failed: %s", esp_err_to_name(ret));
    }
}

void VoiceFeedback::playOpened(const char *app_name)
{
    if (!app_name) {
        return;
    }

    if (strcmp(app_name, "memory") == 0) {
        playFile(VOICE_DIR "/open_memory.wav");
    } else if (strcmp(app_name, "tf") == 0) {
        playFile(VOICE_DIR "/open_tf.wav");
    } else if (strcmp(app_name, "gpio") == 0) {
        playFile(VOICE_DIR "/open_gpio.wav");
    } else if (strcmp(app_name, "data") == 0) {
        playFile(VOICE_DIR "/open_data.wav");
    } else if (strcmp(app_name, "setting") == 0) {
        playFile(VOICE_DIR "/open_setting.wav");
    } else if (strcmp(app_name, "voice") == 0) {
        playFile(VOICE_DIR "/open_voice.wav");
    } else if (strcmp(app_name, "e27") == 0) {
        playFile(VOICE_DIR "/open_e27.wav");
    } else {
        playFile(VOICE_DIR "/opened.wav");
    }
}

void VoiceFeedback::playClosed()
{
    playFile(VOICE_DIR "/closed.wav");
}

void VoiceFeedback::playUnrecognized()
{
    playFile(VOICE_DIR "/unrecognized.wav");
}

void VoiceFeedback::playError(const char *reason)
{
    (void)reason;
    playFile(VOICE_DIR "/error.wav");
}

void VoiceFeedback::playFile(const char *path)
{
    ESP_LOGI(TAG, "local wav feedback disabled, cloud TTS will reply: %s", path ? path : "(null)");
}
