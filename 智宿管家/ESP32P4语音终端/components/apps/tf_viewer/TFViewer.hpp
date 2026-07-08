/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <string>
#include <vector>
#include "lvgl.h"
#include "esp_brookesia.hpp"

class TFViewer : public ESP_Brookesia_PhoneApp {
public:
    struct FileEntry {
        std::string name;
        bool is_dir;
        size_t size;
    };

    TFViewer();
    ~TFViewer();

    bool run(void) override;
    bool back(void) override;
    bool close(void) override;
    bool init(void) override;
    bool pause(void) override;
    bool resume(void) override;

private:
    enum Screen {
        SCREEN_BROWSER,
        SCREEN_TEXT,
        SCREEN_MUSIC
    };

    Screen _screen;
    std::string _current_path;          // e.g., "/sdcard" or "/sdcard/Music"
    std::vector<FileEntry> _files;      // Current directory listing
    std::vector<std::string> _mp3_list; // .mp3 files in current dir
    int _current_mp3_index;
    bool _is_playing;
    bool _auto_next;
    lv_timer_t *_monitor_timer;

    // Top-level containers
    lv_obj_t *_top_bar;
    lv_obj_t *_top_title;
    lv_obj_t *_content_area;

    // Browser screen widgets
    lv_obj_t *_browser_list;

    // Text viewer widgets
    lv_obj_t *_text_area;
    char     *_text_buffer;
    bool      _text_alloc_in_psram;

    // Music player widgets
    lv_obj_t *_music_title_label;
    lv_obj_t *_music_play_btn;
    lv_obj_t *_music_prev_btn;
    lv_obj_t *_music_next_btn;
    lv_obj_t *_music_vol_slider;
    lv_obj_t *_music_vol_label;

    // ---- Helpers ----

    // ---- Helpers ----
    void createTopBar(const char *title, bool show_back, bool show_home);
    void clearContent();
    void showBrowser();
    void showTextViewer(const char *filename, const char *full_path);
    void showMusicPlayer(const char *filename, const char *full_path);
    void refreshFileList();
    void playMp3ByIndex(int index);
    bool hasParentDir();
    std::string getParentPath();
    void setLabelTextUtf8(lv_obj_t *label, const char *raw_str);
    std::string toDisplayName(const char *raw_str);

    // ---- Static callbacks ----
    static void browserItemClicked(lv_event_t *e);
    static void backBtnClicked(lv_event_t *e);
    static void homeBtnClicked(lv_event_t *e);
    static void musicPlayBtnClicked(lv_event_t *e);
    static void musicPrevBtnClicked(lv_event_t *e);
    static void musicNextBtnClicked(lv_event_t *e);
    static void musicVolChanged(lv_event_t *e);
    static void audioEventCallback(audio_player_cb_ctx_t *ctx);
    static void monitorTimerCb(lv_timer_t *timer);
};
