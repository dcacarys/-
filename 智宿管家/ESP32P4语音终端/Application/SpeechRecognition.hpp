/*
 * SpeechRecognition — ESP-SR wrapper for wake word + command recognition
 *
 * Manages the ESP-SR audio front-end (AFE), WakeNet (wake word detection),
 * and MultiNet (speech command recognition) pipeline.
 *
 * Audio flow:
 *   I2S mic (stereo) → extract left channel (mono) → AFE feed
 *   AFE fetch → WakeNet → (if woken) → MultiNet → command callback
 *
 * Two FreeRTOS tasks:
 *   - feed task: reads I2S, converts to mono, feeds AFE
 *   - detect task: fetches AFE results, manages state machine, fires callbacks
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <stdint.h>
#include <string>
#include <vector>
#include <functional>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Event bits for the SR event group */
#define SR_EVENT_WAKEUP    (1 << 0)  /* Wake word detected */
#define SR_EVENT_COMMAND   (1 << 1)  /* Command recognized */
#define SR_EVENT_VAD_SPCH  (1 << 2)  /* Speech detected by VAD */
#define SR_EVENT_TIMEOUT   (1 << 3)  /* Command listening timeout */
#define SR_EVENT_RUNNING   (1 << 4)  /* SR tasks are running */
#define SR_EVENT_ERROR     (1 << 5)  /* SR error occurred */
#define SR_EVENT_DETECT_READY (1 << 6)  /* Detect task finished model setup */

#ifdef __cplusplus
}
#endif

/** Event codes passed to the user callback */
enum SrEvent {
    SR_EVT_WAKEUP   = 0,  /* wake word detected */
    SR_EVT_COMMAND  = 1,  /* command recognized, text contains the command string */
    SR_EVT_TIMEOUT  = 2,  /* command listening window expired */
    SR_EVT_VAD_ON   = 3,  /* VAD transitioned to speech */
    SR_EVT_VAD_OFF  = 4,  /* VAD transitioned to silence */
    SR_EVT_ERROR    = 5,  /* error occurred */
};

/**
 * User callback type.
 * @param event  One of SrEvent values
 * @param text   Recognized command text (only valid for SR_EVT_COMMAND), or ""
 * @param vad_level  Current RMS audio level (0.0 – 1.0)
 */
typedef std::function<void(SrEvent event, const std::string& text, float vad_level)> sr_callback_t;
typedef std::function<void(const int16_t *pcm, size_t bytes)> sr_audio_callback_t;

struct SrCommandPhrase {
    int command_id;
    std::string phrase;
    std::string label;
};

/**
 * SpeechRecognition
 *
 * Usage:
 *   SpeechRecognition sr;
 *   sr.init([](SrEvent ev, const std::string& txt, float vad) { ... });
 *   sr.setCommands({"命令一", "命令二", "命令三"});
 *   sr.start();
 *   // ... app runs ...
 *   sr.stop();
 *   sr.deinit();
 */
class SpeechRecognition {
public:
    SpeechRecognition();
    ~SpeechRecognition();

    /* ── lifecycle ── */
    esp_err_t init(sr_callback_t callback);
    esp_err_t start();
    esp_err_t startCloudStream();
    esp_err_t stop();
    esp_err_t deinit();
    bool      isRunning() const { return _running; }
    bool      isInitialized() const { return _initialized; }

    /* ── command management (dynamic) ── */
    esp_err_t setCommands(const std::vector<std::string>& commands);
    esp_err_t setCommandPhrases(const std::vector<SrCommandPhrase>& commands);
    esp_err_t addCommand(const std::string& command);
    esp_err_t clearCommands();
    size_t    commandCount() const { return _commands.size() + _command_phrases.size(); }
    esp_err_t recognizeWavFile(const char *path, std::string *out_text, int *out_command_id = nullptr);
    void      setAudioCallback(sr_audio_callback_t callback);

    /* ── runtime info ── */
    float       getVadLevel()    const { return _vad_level; }
    std::string getLastCommand() const { return _last_command; }
    int         getLastCommandId() const { return _last_command_id; }

private:
    bool      _initialized;
    bool      _running;
    bool      _cloud_stream_mode;
    float     _vad_level;
    std::string _last_command;
    int         _last_command_id;

    /* registered commands (index → text) */
    std::vector<std::string> _commands;
    std::vector<SrCommandPhrase> _command_phrases;

    /* FreeRTOS */
    TaskHandle_t       _feed_task;
    TaskHandle_t       _detect_task;
    EventGroupHandle_t _event_group;

    /* ESP-SR opaque handles (actual types included only in the .cpp) */
    void *_afe_data;      /* esp_afe_sr_data_t * */
    void *_afe_iface;     /* esp_afe_sr_iface_t * */
    void *_multinet;      /* multi_net_iface_t * */
    bool  _mn_commands_allocated;
    void *_model_list;    /* srmodel_list_t * */

    /* user callback */
    sr_callback_t _callback;
    sr_audio_callback_t _audio_callback;

    /* ── internal ── */
    esp_err_t initModels();
    esp_err_t initAFE();
    void      destroyAFE();
    void      processWakeup(int wakeup_state, int model_index, int word_index);
    void      processDetect(int command_id);

    static void feedTask(void *arg);
    static void detectTask(void *arg);
};
