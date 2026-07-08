/*
 * AppVoiceRecorder — Voice Recording Application (Brookesia Phone App)
 *
 * Features:
 *   - Voice toggle button (on/off) for future voice recognition
 *   - Tap to start recording from I2S microphone
 *   - Saves recordings as WAV files to TF card ( /sdcard/Recordings/ )
 *   - Browse and play back recordings using the on-board codec
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "lvgl.h"
#include "esp_brookesia.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "audio_player.h"
#include "SpeechRecognition.hpp"

#include <string>
#include <vector>

class AppVoiceRecorder : public ESP_Brookesia_PhoneApp
{
public:
    struct RecordingEntry {
        std::string name;
        std::string path;
        size_t      size;
    };

    AppVoiceRecorder();
    ~AppVoiceRecorder();

    bool run(void) override;
    bool back(void) override;
    bool close(void) override;
    bool init(void) override;
    bool pause(void) override;
    bool resume(void) override;

private:
    enum Screen { SCREEN_MAIN, SCREEN_RECORDING, SCREEN_PLAYBACK };

    /* ── state ── */
    Screen _screen;
    bool   _running;
    bool   _sr_enabled;       /* voice recognition toggle */
    bool   _sr_ready;
    bool   _recognizing;
    bool   _sr_result_pending;

    /* recording */
    bool      _recording;
    int       _record_seconds;
    float     _vad_level;
    FILE     *_rec_file;
    uint32_t  _rec_data_bytes;
    char      _rec_path[256];
    TaskHandle_t _rec_task_handle;
    TaskHandle_t _sr_file_task_handle;
    SpeechRecognition _sr;
    char _sr_file_path[256];
    char _sr_result_text[160];

    /* playback */
    bool _playing;
    int  _current_playback_index;

    /* file list */
    std::vector<RecordingEntry> _recordings;

    /* ── UI elements ── */
    lv_obj_t *_top_bar, *_title_label, *_content_area;
    int       _display_w, _display_h;
    lv_obj_t *_vad_bar, *_vad_label;
    lv_obj_t *_record_btn, *_record_btn_label, *_rec_list;
    lv_obj_t *_rec_timer_label, *_rec_level_bar, *_stop_btn;
    lv_obj_t *_playback_title, *_play_btn, *_play_btn_label, *_pb_stop_btn, *_delete_btn;
    lv_obj_t *_sr_toggle_btn, *_sr_toggle_label, *_sr_result_label;
    lv_timer_t *_ui_timer;

    /* ── helpers ── */
    void buildMainUI(void);
    void buildRecordingUI(void);
    void buildPlaybackUI(const char *filename);
    void clearUI(void);
    void refreshRecordingList(void);
    void createRecordingsDir(void);
    void startRecording(void);
    void stopRecording(void);
    void openRecording(int index);
    void startPlayback(int index);
    void stopPlayback(void);
    void recognizeRecording(int index);
    void deleteRecording(int index);
    void setSrResult(const char *text);

    /* ── static callbacks ── */
    static void backBtnCb(lv_event_t *e);
    static void recordBtnCb(lv_event_t *e);
    static void stopBtnCb(lv_event_t *e);
    static void listItemCb(lv_event_t *e);
    static void playBtnCb(lv_event_t *e);
    static void pbStopBtnCb(lv_event_t *e);
    static void deleteBtnCb(lv_event_t *e);
    static void srToggleCb(lv_event_t *e);
    static void recognizeBtnCb(lv_event_t *e);
    static void uiTimerCb(lv_timer_t *t);
    static void audioEventCb(audio_player_cb_ctx_t *ctx);
    static void recordingTask(void *arg);
    static void srFileTask(void *arg);
};
