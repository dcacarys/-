/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * TF Card Viewer — browse files, view .txt, play .mp3
 * Supports GBK-encoded Chinese filenames (auto-detect + convert to UTF-8)
 */

#include <algorithm>
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "bsp/esp-bsp.h"
#include "bsp_board_extra.h"
#include "audio_player.h"
#include "TF.h"
#include "gbk_utf8.h"
#include "cjk_font.h"
#include "TFViewer.hpp"

using namespace std;

static const char *TAG = "TFViewer";

/* The icon is declared as extern — defined in the generated assets file */
LV_IMG_DECLARE(img_app_tf_viewer);

#define MAX_TEXT_SIZE     (64 * 1024)
#define DISPLAY_BUF_SIZE   512

/* ──────────── helpers ──────────── */

static const char *file_icon(const TFViewer::FileEntry &e)
{
    if (e.is_dir) return LV_SYMBOL_DIRECTORY " ";
    const char *n = e.name.c_str();
    const char *ext = strrchr(n, '.');
    if (ext) {
        if (strcasecmp(ext, ".mp3") == 0 || strcasecmp(ext, ".wav") == 0)
            return LV_SYMBOL_AUDIO " ";
        if (strcasecmp(ext, ".txt") == 0)
            return LV_SYMBOL_FILE " ";
    }
    return LV_SYMBOL_FILE " ";
}

static bool is_mp3_file(const char *name)
{
    const char *ext = strrchr(name, '.');
    if (!ext) return false;
    return (strcasecmp(ext, ".mp3") == 0);
}

/* ──────────── GBK → UTF-8 display helpers ──────────── */

/**
 * Convert a raw filename (possibly GBK) to a display-safe UTF-8 string.
 * - If the raw bytes are valid UTF-8 already, return as-is.
 * - If GBK detected, convert via gbk_to_utf8().
 */
string TFViewer::toDisplayName(const char *raw_str)
{
    if (!raw_str || !*raw_str) return string();

    /* Quick check: if it has bytes >= 0x81 it's likely GBK */
    if (!gbk_has_cjk(raw_str))
        return string(raw_str);  /* pure ASCII — no conversion needed */

    char utf8_buf[DISPLAY_BUF_SIZE];
    size_t n = gbk_to_utf8(raw_str, utf8_buf, sizeof(utf8_buf));
    if (n > 0)
        return string(utf8_buf, n);

    /* Conversion failed — return raw (may show mojibake but won't crash) */
    return string(raw_str);
}

/**
 * Set LVGL label text, auto-detecting GBK and converting to UTF-8.
 */
void TFViewer::setLabelTextUtf8(lv_obj_t *label, const char *raw_str)
{
    if (!label || !raw_str) return;

    if (!gbk_has_cjk(raw_str)) {
        lv_label_set_text(label, raw_str);
        return;
    }

    char utf8_buf[DISPLAY_BUF_SIZE];
    size_t n = gbk_to_utf8(raw_str, utf8_buf, sizeof(utf8_buf));
    if (n > 0)
        lv_label_set_text(label, utf8_buf);
    else
        lv_label_set_text(label, raw_str); /* fallback */
}

/* ──────────── constructor / destructor ──────────── */

TFViewer::TFViewer()
    : ESP_Brookesia_PhoneApp("TF Viewer", &img_app_tf_viewer, true)
    , _screen(SCREEN_BROWSER)
    , _current_path(TF_MOUNT_POINT)
    , _current_mp3_index(0)
    , _is_playing(false)
    , _auto_next(false)
    , _monitor_timer(nullptr)
    , _top_bar(nullptr)
    , _top_title(nullptr)
    , _content_area(nullptr)
    , _browser_list(nullptr)
    , _text_area(nullptr)
    , _text_buffer(nullptr)
    , _text_alloc_in_psram(false)
    , _music_title_label(nullptr)
    , _music_play_btn(nullptr)
    , _music_prev_btn(nullptr)
    , _music_next_btn(nullptr)
    , _music_vol_slider(nullptr)
    , _music_vol_label(nullptr)
{
}

TFViewer::~TFViewer()
{
}

/* ──────────── app lifecycle ──────────── */

bool TFViewer::init(void)
{
    /* Do not mount TF here. init() runs while the launcher installs apps; if
     * no card is inserted, returning false makes phone->installApp() fail and
     * the system cannot enter the launcher. Mount on demand in run() instead.
     */
    return true;
}

bool TFViewer::run(void)
{
    _screen = SCREEN_BROWSER;
    _current_path = TF_MOUNT_POINT;

    if (TF_Init() != ESP_OK) {
        ESP_LOGW(TAG, "TF card not mounted");
    } else if (bsp_extra_player_init() == ESP_OK) {
        bsp_extra_player_register_callback(audioEventCallback, this);
    } else {
        ESP_LOGW(TAG, "Audio player init failed");
    }

    showBrowser();
    return true;
}

bool TFViewer::pause(void)
{
    if (_monitor_timer) {
        lv_timer_del(_monitor_timer);
        _monitor_timer = nullptr;
    }
    audio_player_stop();
    _is_playing = false;
    return true;
}

bool TFViewer::resume(void)
{
    return true;
}

bool TFViewer::back(void)
{
    switch (_screen) {
    case SCREEN_TEXT:
    case SCREEN_MUSIC:
        _auto_next = false;
        audio_player_stop();
        _is_playing = false;
        clearContent();
        showBrowser();
        return true;

    case SCREEN_BROWSER:
    default:
        if (hasParentDir()) {
            _current_path = getParentPath();
            clearContent();
            showBrowser();
            return true;
        }
        return notifyCoreClosed();
    }
}

bool TFViewer::close(void)
{
    if (_monitor_timer) {
        lv_timer_del(_monitor_timer);
        _monitor_timer = nullptr;
    }
    _auto_next = false;
    audio_player_stop();
    _is_playing = false;

    if (_text_buffer) {
        if (_text_alloc_in_psram)
            heap_caps_free(_text_buffer);
        else
            free(_text_buffer);
        _text_buffer = nullptr;
        _text_alloc_in_psram = false;
    }

    /* FreeType font is not destroyed here — it stays loaded for the
     * lifetime of the app (destroyed only when device reboots).
     * lv_freetype_destroy() would free all FT faces, but we may
     * re-enter the app. */

    return true;
}

/* ──────────── top bar ──────────── */

void TFViewer::createTopBar(const char *title, bool show_back, bool show_home)
{
    lv_area_t area = getVisualArea();
    int w = area.x2 - area.x1;

    _top_bar = lv_obj_create(lv_scr_act());
    lv_obj_set_size(_top_bar, w, 50);
    lv_obj_align(_top_bar, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(_top_bar, lv_color_make(0x20, 0x20, 0x30), 0);
    lv_obj_set_style_border_width(_top_bar, 0, 0);
    lv_obj_set_style_radius(_top_bar, 0, 0);
    lv_obj_set_style_pad_all(_top_bar, 0, 0);
    lv_obj_clear_flag(_top_bar, LV_OBJ_FLAG_SCROLLABLE);

    /* Back button */
    if (show_back) {
        lv_obj_t *back_btn = lv_btn_create(_top_bar);
        lv_obj_set_size(back_btn, 44, 44);
        lv_obj_align(back_btn, LV_ALIGN_LEFT_MID, 4, 0);
        lv_obj_set_style_bg_color(back_btn, lv_color_make(0x40, 0x40, 0x50), 0);
        lv_obj_add_event_cb(back_btn, backBtnClicked, LV_EVENT_CLICKED, this);
        lv_obj_t *back_label = lv_label_create(back_btn);
        lv_label_set_text(back_label, LV_SYMBOL_LEFT);
        lv_obj_center(back_label);
    }

    /* Home button */
    if (show_home) {
        lv_obj_t *home_btn = lv_btn_create(_top_bar);
        lv_obj_set_size(home_btn, 44, 44);
        lv_obj_align(home_btn, LV_ALIGN_RIGHT_MID, -4, 0);
        lv_obj_set_style_bg_color(home_btn, lv_color_make(0x40, 0x40, 0x50), 0);
        lv_obj_add_event_cb(home_btn, homeBtnClicked, LV_EVENT_CLICKED, this);
        lv_obj_t *home_label = lv_label_create(home_btn);
        lv_label_set_text(home_label, LV_SYMBOL_HOME);
        lv_obj_center(home_label);
    }

    /* Title — displayed as GBK→UTF-8 if needed */
    _top_title = lv_label_create(_top_bar);
    setLabelTextUtf8(_top_title, title);
    lv_obj_set_style_text_color(_top_title, lv_color_white(), 0);
    lv_obj_set_style_text_font(_top_title, cjk_font_get(), 0);
    lv_obj_center(_top_title);

    /* Content area */
    int h = area.y2 - area.y1;
    _content_area = lv_obj_create(lv_scr_act());
    lv_obj_set_size(_content_area, w, h - 50);
    lv_obj_align(_content_area, LV_ALIGN_TOP_MID, 0, 50);
    lv_obj_set_style_bg_color(_content_area, lv_color_make(0x18, 0x18, 0x22), 0);
    lv_obj_set_style_border_width(_content_area, 0, 0);
    lv_obj_set_style_radius(_content_area, 0, 0);
    lv_obj_set_style_pad_all(_content_area, 0, 0);
    lv_obj_clear_flag(_content_area, LV_OBJ_FLAG_SCROLLABLE);
}

void TFViewer::clearContent()
{
    if (_monitor_timer) {
        lv_timer_del(_monitor_timer);
        _monitor_timer = nullptr;
    }
    if (_top_bar) {
        lv_obj_del(_top_bar);
        _top_bar = nullptr;
        _top_title = nullptr;
    }
    if (_content_area) {
        lv_obj_del(_content_area);
        _content_area = nullptr;
    }
    _browser_list = nullptr;
    _text_area = nullptr;
    _music_title_label = nullptr;
    _music_play_btn = nullptr;
    _music_prev_btn = nullptr;
    _music_next_btn = nullptr;
    _music_vol_slider = nullptr;
    _music_vol_label = nullptr;

    if (_text_buffer) {
        if (_text_alloc_in_psram)
            heap_caps_free(_text_buffer);
        else
            free(_text_buffer);
        _text_buffer = nullptr;
        _text_alloc_in_psram = false;
    }
}

/* ──────────── screen 1: file browser ──────────── */

void TFViewer::showBrowser()
{
    _screen = SCREEN_BROWSER;

    /* Title bar: show directory name in Chinese if at root */
    const char *display_name = _current_path.c_str();
    if (strncmp(display_name, TF_MOUNT_POINT, strlen(TF_MOUNT_POINT)) == 0) {
        display_name += strlen(TF_MOUNT_POINT);
        if (*display_name == '\0')
            display_name = "TF\xe5\x8d\xa1";  /* "TF卡" UTF-8 — will fallback to "TF Card" if no CJK font */
    }

    bool is_root = (strcmp(_current_path.c_str(), TF_MOUNT_POINT) == 0);
    createTopBar(display_name, true, !is_root);

    lv_area_t content_area = getVisualArea();
    int cw = content_area.x2 - content_area.x1;
    int ch = content_area.y2 - content_area.y1 - 50;

    refreshFileList();

    _browser_list = lv_obj_create(_content_area);
    lv_obj_set_size(_browser_list, cw, ch);
    lv_obj_set_pos(_browser_list, 0, 0);
    lv_obj_set_style_bg_color(_browser_list, lv_color_make(0x18, 0x18, 0x22), 0);
    lv_obj_set_style_border_width(_browser_list, 0, 0);
    lv_obj_set_style_radius(_browser_list, 0, 0);
    lv_obj_set_style_pad_all(_browser_list, 4, 0);
    lv_obj_set_flex_flow(_browser_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(_browser_list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);

    if (_files.empty()) {
        lv_obj_t *empty_label = lv_label_create(_browser_list);
        setLabelTextUtf8(empty_label,
            "\xe6\xb2\xa1\xe6\x9c\x89\xe6\x96\x87\xe4\xbb\xb6\n"
            "\xe8\xaf\xb7\xe6\x8f\x92\xe5\x85\xa5TF\xe5\x8d\xa1");
        /* "没有文件\n请插入TF卡" */
        lv_obj_set_style_text_color(empty_label, lv_color_make(0x88, 0x88, 0x88), 0);
        lv_obj_set_style_text_font(empty_label, cjk_font_get(), 0);
        lv_obj_set_style_text_align(empty_label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_pad_top(empty_label, ch / 3, 0);
        lv_obj_center(empty_label);
        return;
    }

    for (size_t i = 0; i < _files.size(); i++) {
        lv_obj_t *row = lv_btn_create(_browser_list);
        lv_obj_set_size(row, cw - 8, 44);
        lv_obj_set_style_bg_color(row, lv_color_make(0x25, 0x25, 0x35), 0);
        lv_obj_set_style_bg_color(row, lv_color_make(0x35, 0x35, 0x50), LV_STATE_PRESSED);
        lv_obj_set_style_border_width(row, 0, 0);
        lv_obj_set_style_radius(row, 4, 0);
        lv_obj_set_style_pad_left(row, 8, 0);
        lv_obj_add_event_cb(row, browserItemClicked, LV_EVENT_CLICKED, this);
        lv_obj_set_user_data(row, (void *)(uintptr_t)i);

        lv_obj_t *label = lv_label_create(row);
        string display = string(file_icon(_files[i])) + toDisplayName(_files[i].name.c_str());
        if (!_files[i].is_dir && _files[i].size > 0) {
            char size_buf[32];
            if (_files[i].size < 1024)
                snprintf(size_buf, sizeof(size_buf), "  (%u B)", (unsigned)_files[i].size);
            else if (_files[i].size < 1024 * 1024)
                snprintf(size_buf, sizeof(size_buf), "  (%u KB)", (unsigned)(_files[i].size / 1024));
            else
                snprintf(size_buf, sizeof(size_buf), "  (%.1f MB)", (double)_files[i].size / (1024 * 1024));
            display += size_buf;
        }
        lv_label_set_text(label, display.c_str());
        lv_obj_set_style_text_color(label, lv_color_white(), 0);
        lv_obj_set_style_text_font(label, cjk_font_get(), 0);
        lv_obj_center(label);
    }
}

static void list_dir_cb(const char *name, bool is_dir, size_t size, void *user_ctx)
{
    auto *vec = (vector<TFViewer::FileEntry> *)user_ctx;
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
        return;
    vec->push_back({string(name), is_dir, size});
}

void TFViewer::refreshFileList()
{
    _files.clear();
    _mp3_list.clear();

    TF_ListDir(_current_path.c_str(), list_dir_cb, &_files);

    /* Use std::sort (NOT qsort — strings are non-trivial types) */
    std::sort(_files.begin(), _files.end(),
        [](const FileEntry &a, const FileEntry &b) {
            if (a.is_dir != b.is_dir)
                return a.is_dir;
            return strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
        });

    for (auto &f : _files) {
        if (!f.is_dir && is_mp3_file(f.name.c_str()))
            _mp3_list.push_back(f.name);
    }
}

/* ──────────── screen 2: text viewer ──────────── */

void TFViewer::showTextViewer(const char *filename, const char *full_path)
{
    _screen = SCREEN_TEXT;
    clearContent();
    /* Display converted filename in title bar */
    createTopBar(toDisplayName(filename).c_str(), true, true);

    lv_area_t area = getVisualArea();
    int cw = area.x2 - area.x1;
    int ch = area.y2 - area.y1 - 50;

    _text_buffer = (char *)heap_caps_malloc(MAX_TEXT_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (_text_buffer) {
        _text_alloc_in_psram = true;
    } else {
        _text_buffer = (char *)malloc(MAX_TEXT_SIZE);
        _text_alloc_in_psram = false;
    }
    if (!_text_buffer) {
        ESP_LOGE(TAG, "Failed to allocate text buffer");
        return;
    }

    /* Use raw path for file I/O */
    esp_err_t ret = TF_ReadTextFile(full_path, _text_buffer, MAX_TEXT_SIZE);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to read text file: %s", full_path);
        lv_obj_t *err_label = lv_label_create(_content_area);
        lv_label_set_text(err_label, "\xe8\xaf\xbb\xe5\x8f\x96\xe6\x96\x87\xe4\xbb\xb6\xe5\xa4\xb1\xe8\xb4\xa5");
        /* "读取文件失败" */
        lv_obj_set_style_text_color(err_label, lv_color_make(0xff, 0x44, 0x44), 0);
        lv_obj_center(err_label);
        return;
    }

    _text_area = lv_textarea_create(_content_area);
    lv_obj_set_size(_text_area, cw - 16, ch - 16);
    lv_obj_set_pos(_text_area, 8, 8);
    lv_obj_set_style_bg_color(_text_area, lv_color_make(0x10, 0x10, 0x18), 0);
    lv_obj_set_style_text_color(_text_area, lv_color_make(0xcc, 0xcc, 0xcc), 0);
    lv_obj_set_style_text_font(_text_area, &lv_font_montserrat_14, 0);
    lv_obj_set_style_border_width(_text_area, 0, 0);
    lv_obj_set_style_radius(_text_area, 4, 0);
    lv_obj_set_style_pad_all(_text_area, 8, 0);
    lv_textarea_set_text(_text_area, _text_buffer);
    lv_textarea_set_cursor_pos(_text_area, 0);
    lv_obj_add_flag(_text_area, LV_OBJ_FLAG_SCROLLABLE);
    lv_textarea_set_cursor_click_pos(_text_area, false);
    lv_obj_clear_flag(_text_area, LV_OBJ_FLAG_CLICK_FOCUSABLE);

    ESP_LOGI(TAG, "Text viewer: %s (%d bytes)", filename, (int)strlen(_text_buffer));
}

/* ──────────── screen 3: music player ──────────── */

void TFViewer::showMusicPlayer(const char *filename, const char *full_path)
{
    _screen = SCREEN_MUSIC;
    clearContent();
    createTopBar("\xe9\x9f\xb3\xe4\xb9\x90\xe6\x92\xad\xe6\x94\xbe", true, true);
    /* "音乐播放" */

    lv_area_t area = getVisualArea();
    int cw = area.x2 - area.x1;

    _current_mp3_index = 0;
    for (size_t i = 0; i < _mp3_list.size(); i++) {
        if (_mp3_list[i] == filename) {
            _current_mp3_index = (int)i;
            break;
        }
    }

    /* Song title — converted from GBK */
    _music_title_label = lv_label_create(_content_area);
    setLabelTextUtf8(_music_title_label, filename);
    lv_obj_set_style_text_color(_music_title_label, lv_color_white(), 0);
    lv_obj_set_style_text_font(_music_title_label, cjk_font_get(), 0);
    lv_label_set_long_mode(_music_title_label, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_width(_music_title_label, cw - 32);
    lv_obj_align(_music_title_label, LV_ALIGN_TOP_MID, 0, 30);

    /* Controls */
    lv_obj_t *btn_row = lv_obj_create(_content_area);
    lv_obj_set_size(btn_row, cw - 32, 80);
    lv_obj_align(btn_row, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(btn_row, lv_color_make(0x18, 0x18, 0x22), 0);
    lv_obj_set_style_border_width(btn_row, 0, 0);
    lv_obj_set_style_pad_all(btn_row, 0, 0);
    lv_obj_set_flex_flow(btn_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btn_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    _music_prev_btn = lv_btn_create(btn_row);
    lv_obj_set_size(_music_prev_btn, 64, 64);
    lv_obj_set_style_radius(_music_prev_btn, 32, 0);
    lv_obj_add_event_cb(_music_prev_btn, musicPrevBtnClicked, LV_EVENT_CLICKED, this);
    lv_obj_t *prev_label = lv_label_create(_music_prev_btn);
    lv_label_set_text(prev_label, LV_SYMBOL_PREV);
    lv_obj_center(prev_label);

    _music_play_btn = lv_btn_create(btn_row);
    lv_obj_set_size(_music_play_btn, 80, 80);
    lv_obj_set_style_radius(_music_play_btn, 40, 0);
    lv_obj_add_event_cb(_music_play_btn, musicPlayBtnClicked, LV_EVENT_CLICKED, this);
    lv_obj_t *play_label = lv_label_create(_music_play_btn);
    lv_label_set_text(play_label, LV_SYMBOL_PLAY);
    lv_obj_center(play_label);

    _music_next_btn = lv_btn_create(btn_row);
    lv_obj_set_size(_music_next_btn, 64, 64);
    lv_obj_set_style_radius(_music_next_btn, 32, 0);
    lv_obj_add_event_cb(_music_next_btn, musicNextBtnClicked, LV_EVENT_CLICKED, this);
    lv_obj_t *next_label = lv_label_create(_music_next_btn);
    lv_label_set_text(next_label, LV_SYMBOL_NEXT);
    lv_obj_center(next_label);

    /* Volume */
    lv_obj_t *vol_row = lv_obj_create(_content_area);
    lv_obj_set_size(vol_row, cw - 32, 50);
    lv_obj_align(vol_row, LV_ALIGN_BOTTOM_MID, 0, -40);
    lv_obj_set_style_bg_color(vol_row, lv_color_make(0x18, 0x18, 0x22), 0);
    lv_obj_set_style_border_width(vol_row, 0, 0);
    lv_obj_set_style_pad_all(vol_row, 0, 0);
    lv_obj_set_flex_flow(vol_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(vol_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    _music_vol_label = lv_label_create(vol_row);
    lv_label_set_text(_music_vol_label, LV_SYMBOL_VOLUME_MID);
    lv_obj_set_style_text_font(_music_vol_label, &lv_font_montserrat_18, 0);

    _music_vol_slider = lv_slider_create(vol_row);
    lv_obj_set_size(_music_vol_slider, cw - 100, 10);
    lv_slider_set_range(_music_vol_slider, 0, 100);
    lv_slider_set_value(_music_vol_slider, bsp_extra_codec_volume_get(), LV_ANIM_OFF);
    lv_obj_add_event_cb(_music_vol_slider, musicVolChanged, LV_EVENT_VALUE_CHANGED, this);

    _monitor_timer = lv_timer_create(monitorTimerCb, 500, this);

    /* Use raw path for file I/O */
    playMp3ByIndex(_current_mp3_index);
}

void TFViewer::playMp3ByIndex(int index)
{
    if (index < 0 || index >= (int)_mp3_list.size())
        return;

    _current_mp3_index = index;

    /* Use raw (GBK) name for file path — FAT FS needs original bytes */
    string full_path = _current_path + "/" + _mp3_list[index];

    audio_player_stop();

    esp_err_t ret = bsp_extra_player_play_file(full_path.c_str());
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to play: %s", full_path.c_str());
        return;
    }

    _is_playing = true;
    _auto_next = false;

    /* Display converted name */
    if (_music_title_label)
        setLabelTextUtf8(_music_title_label, _mp3_list[index].c_str());

    if (_music_play_btn) {
        lv_obj_t *child = lv_obj_get_child(_music_play_btn, 0);
        if (child) lv_label_set_text(child, LV_SYMBOL_PAUSE);
    }

    ESP_LOGI(TAG, "Now playing: %s", _mp3_list[index].c_str());
}

/* ──────────── navigation helpers ──────────── */

bool TFViewer::hasParentDir()
{
    return _current_path != TF_MOUNT_POINT;
}

string TFViewer::getParentPath()
{
    if (!hasParentDir()) return TF_MOUNT_POINT;
    size_t pos = _current_path.rfind('/');
    if (pos == string::npos || pos == 0)
        return TF_MOUNT_POINT;
    return _current_path.substr(0, pos);
}

/* ──────────── static callbacks ──────────── */

void TFViewer::backBtnClicked(lv_event_t *e)
{
    TFViewer *app = (TFViewer *)lv_event_get_user_data(e);
    app->back();
}

void TFViewer::homeBtnClicked(lv_event_t *e)
{
    TFViewer *app = (TFViewer *)lv_event_get_user_data(e);
    app->notifyCoreClosed();
}

void TFViewer::browserItemClicked(lv_event_t *e)
{
    lv_obj_t *row = lv_event_get_target(e);
    size_t index = (size_t)(uintptr_t)lv_obj_get_user_data(row);
    TFViewer *app = (TFViewer *)lv_event_get_user_data(e);

    if (index >= app->_files.size()) return;

    auto &entry = app->_files[index];

    if (entry.is_dir) {
        /* Use raw name for path */
        app->_current_path = app->_current_path + "/" + entry.name;
        app->clearContent();
        app->showBrowser();
    } else {
        /* Build full path with raw bytes for file I/O */
        string full_path = app->_current_path + "/" + entry.name;
        const char *ext = strrchr(entry.name.c_str(), '.');

        if (ext && strcasecmp(ext, ".txt") == 0) {
            app->showTextViewer(entry.name.c_str(), full_path.c_str());
        } else if (ext && (strcasecmp(ext, ".mp3") == 0)) {
            app->showMusicPlayer(entry.name.c_str(), full_path.c_str());
        } else {
            app->showTextViewer(entry.name.c_str(), full_path.c_str());
        }
    }
}

void TFViewer::musicPlayBtnClicked(lv_event_t *e)
{
    TFViewer *app = (TFViewer *)lv_event_get_user_data(e);

    if (app->_is_playing) {
        audio_player_pause();
        app->_is_playing = false;
        if (app->_music_play_btn) {
            lv_obj_t *child = lv_obj_get_child(app->_music_play_btn, 0);
            if (child) lv_label_set_text(child, LV_SYMBOL_PLAY);
        }
    } else {
        audio_player_state_t state = audio_player_get_state();
        if (state == AUDIO_PLAYER_STATE_PAUSE) {
            audio_player_resume();
        } else {
            app->playMp3ByIndex(app->_current_mp3_index);
        }
        app->_is_playing = true;
        if (app->_music_play_btn) {
            lv_obj_t *child = lv_obj_get_child(app->_music_play_btn, 0);
            if (child) lv_label_set_text(child, LV_SYMBOL_PAUSE);
        }
    }
}

void TFViewer::musicPrevBtnClicked(lv_event_t *e)
{
    TFViewer *app = (TFViewer *)lv_event_get_user_data(e);
    if (app->_mp3_list.empty()) return;
    int new_index = app->_current_mp3_index - 1;
    if (new_index < 0) new_index = (int)app->_mp3_list.size() - 1;
    app->playMp3ByIndex(new_index);
}

void TFViewer::musicNextBtnClicked(lv_event_t *e)
{
    TFViewer *app = (TFViewer *)lv_event_get_user_data(e);
    if (app->_mp3_list.empty()) return;
    int new_index = app->_current_mp3_index + 1;
    if (new_index >= (int)app->_mp3_list.size()) new_index = 0;
    app->playMp3ByIndex(new_index);
}

void TFViewer::musicVolChanged(lv_event_t *e)
{
    lv_obj_t *slider = lv_event_get_target(e);
    TFViewer *app = (TFViewer *)lv_event_get_user_data(e);
    int vol = (int)lv_slider_get_value(slider);
    int vol_set = 0;
    bsp_extra_codec_volume_set(vol, &vol_set);
    if (app->_music_vol_label) {
        if (vol == 0)
            lv_label_set_text(app->_music_vol_label, LV_SYMBOL_MUTE);
        else if (vol < 50)
            lv_label_set_text(app->_music_vol_label, LV_SYMBOL_VOLUME_MID);
        else
            lv_label_set_text(app->_music_vol_label, LV_SYMBOL_VOLUME_MAX);
    }
}

void TFViewer::audioEventCallback(audio_player_cb_ctx_t *ctx)
{
    TFViewer *app = (TFViewer *)ctx->user_ctx;
    if (!app) return;
    switch (ctx->audio_event) {
    case AUDIO_PLAYER_CALLBACK_EVENT_IDLE:
        ESP_LOGI(TAG, "Audio player idle");
        app->_is_playing = false;
        app->_auto_next = true;
        break;
    case AUDIO_PLAYER_CALLBACK_EVENT_PLAYING:
        ESP_LOGI(TAG, "Audio player playing");
        app->_is_playing = true;
        app->_auto_next = false;
        break;
    case AUDIO_PLAYER_CALLBACK_EVENT_PAUSE:
        ESP_LOGI(TAG, "Audio player paused");
        app->_is_playing = false;
        app->_auto_next = false;
        break;
    default:
        break;
    }
}

void TFViewer::monitorTimerCb(lv_timer_t *timer)
{
    TFViewer *app = (TFViewer *)timer->user_data;
    if (!app || app->_screen != SCREEN_MUSIC) return;

    if (app->_auto_next && !app->_mp3_list.empty()) {
        app->_auto_next = false;
        int next_idx = app->_current_mp3_index + 1;
        if (next_idx >= (int)app->_mp3_list.size()) next_idx = 0;
        app->playMp3ByIndex(next_idx);
    }

    audio_player_state_t state = audio_player_get_state();
    if (app->_music_play_btn) {
        lv_obj_t *child = lv_obj_get_child(app->_music_play_btn, 0);
        if (child) {
            if (state == AUDIO_PLAYER_STATE_PLAYING) {
                lv_label_set_text(child, LV_SYMBOL_PAUSE);
                app->_is_playing = true;
            } else {
                lv_label_set_text(child, LV_SYMBOL_PLAY);
                app->_is_playing = false;
            }
        }
    }
}
