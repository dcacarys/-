/*
 * DataMonitor - OneNET IoT 鏁版嵁鐩戞帶
 *
 * 姣?60 绉掕嚜鍔?HTTP GET 鏌ヨ璁惧鏈€鏂板睘鎬э紝浠ュ崱鐗囧舰寮忓睍绀恒€? * 鏀寔绂荤嚎鑷姩閲嶈瘯锛圵iFi 鏈氨缁椂姣?5 绉掓鏌ヤ竴娆★級銆? *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "DataMonitor.hpp"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"
#include "freertos/task.h"
#include "esp_partition.h"
#include "mbedtls/base64.h"
#include "mbedtls/md.h"

#include "http_utils.h"
#include "wifi_manager.h"
#include "cjk_font.h"
#include "E27_EVK.h"

using namespace std;

static const char *TAG = "DataMonitor";

LV_IMG_DECLARE(img_app_data_monitor);

#define USER_ID     "421372"
#define PRODUCT_ID  "CC3Z1xRJv3"
#define AUTHOR_KEY  "MWQ4ZmQ2NWJlOGQ0NDA3YTg4YzJmNmQ3ZTA5ZTM1MGM="

#define QUERY_URL_MAX 192
#define DESIRED_URL_HTTP  "http://iot-api.heclouds.com/thingmodel/set-device-desired-property"

#define C_BG        lv_color_hex(0x121218)
#define C_BAR       lv_color_hex(0x1A1A28)
#define C_CARD      lv_color_hex(0x1E1E2C)
#define C_DIM       lv_color_hex(0x888888)
#define C_ACCENT    lv_color_hex(0x2195F6)
#define C_OK        lv_color_hex(0x4CAF50)
#define C_ERR       lv_color_hex(0xF44336)

#define HTTP_RESP_CAP     4096
#define HTTP_STACK        12288
#define RETRY_INTERVAL_MS 5000

static const char *DEVICE_NAMES[DataMonitor::DEVICE_COUNT] = {
    "test_1",
    "test_2",
};

typedef struct {
    const char *title;
    const char *desc;
    const char *device;
    const char *property;
    const char *value;
} CommandDef;

static const CommandDef COMMANDS[6] = {
    { "test_1", "Door Open\nNFC=DDDD", "test_1", "NFC", "DDDD" },
    { "GPIO12", "Relay ON\nData=GPIO12-1", "test_2", "Data", "GPIO12-1" },
    { "GPIO12", "Relay OFF\nData=GPIO12-0", "test_2", "Data", "GPIO12-0" },
    { "GPIO15", "Relay ON\nData=GPIO15-1", "test_2", "Data", "GPIO15-1" },
    { "GPIO15", "Relay OFF\nData=GPIO15-0", "test_2", "Data", "GPIO15-0" },
    { "test_2", "Refresh Data\nRead latest", "test_2", "Data", "Refresh" },
};

typedef struct {
    DataMonitor *app;
    char device[16];
    char property[16];
    char value[48];
} CommandRequest;

static void init_dev_data(DataMonitor::DevData *d)
{
    if (!d) return;
    memset(d, 0, sizeof(*d));
    strlcpy(d->temp, "--", sizeof(d->temp));
    strlcpy(d->humi, "--", sizeof(d->humi));
    strlcpy(d->data, "--", sizeof(d->data));
    strlcpy(d->nfc, "--", sizeof(d->nfc));
    strlcpy(d->finger, "--", sizeof(d->finger));
    strlcpy(d->voice, "--", sizeof(d->voice));
    strlcpy(d->upd_time, "--", sizeof(d->upd_time));
}

static void make_query_url(char *buf, size_t size, const char *scheme, const char *device_name)
{
    snprintf(buf, size,
             "%s://iot-api.heclouds.com/thingmodel/query-device-property?"
             "product_id=%s&device_name=%s",
             scheme, PRODUCT_ID, device_name);
}

DataMonitor::DataMonitor()
    : ESP_Brookesia_PhoneApp("Data Monitor", &img_app_data_monitor, true)
    , _status_color(C_DIM)
    , _lock(NULL)
    , _fetching(false)
    , _posting(false)
    , _last_post_tick(0)
    , _ui_timer(NULL)
    , _fetch_timer(NULL)
    , _retry_timer(NULL)
    , _show_memory(false)
    , _show_command(false)
    , _top_bar(NULL)
    , _title_label(NULL)
    , _content_area(NULL)
    , _time_lbl(NULL)
    , _status_lbl(NULL)
    , _mem_btn(NULL)
    , _mode_btn(NULL)
    , _cmd_btn(NULL)
    , _mode(MODE_WIFI)
    , _cw(0)
    , _ch(0)
    , _card_w(0)
    , _card_h(0)
    , _top_bar_h(0)
{
    for (int i = 0; i < DEVICE_COUNT; i++) {
        init_dev_data(&_data[i]);
    }
    strlcpy(_status, "\xe5\x87\x86\xe5\xa4\x87\xe4\xb8\xad...", sizeof(_status)); /* 准备中... */
    memset(_card_vals, 0, sizeof(_card_vals));
    memset(_card_titles, 0, sizeof(_card_titles));
    memset(_card_objects, 0, sizeof(_card_objects));
}

DataMonitor::~DataMonitor()
{
    if (_lock) {
        vSemaphoreDelete(_lock);
        _lock = NULL;
    }
}

bool DataMonitor::init(void)
{
    if (!_lock) {
        _lock = xSemaphoreCreateMutex();
    }
    _show_memory = false;
    _show_command = false;
    _fetching = false;
    _posting = false;
    _last_post_tick = 0;
    _mode = MODE_WIFI;
    return true;
}

bool DataMonitor::run(void)
{
    buildUi();
    _ui_timer   = lv_timer_create(uiTimerCb, 500, this);
    _fetch_timer = NULL;

    /* 濡傛灉 WiFi 杩樻湭杩炴帴锛屽惎鍔ㄩ噸璇曞畾鏃跺櫒 */
    if (wifi_manager_get_state() != WIFI_MANAGER_CONNECTED)
        _retry_timer = lv_timer_create(retryTimerCb, RETRY_INTERVAL_MS, this);
    else
        doFetch();

    return true;
}

bool DataMonitor::pause(void)
{
    if (_ui_timer)   { lv_timer_del(_ui_timer);   _ui_timer = NULL; }
    if (_fetch_timer) { lv_timer_del(_fetch_timer); _fetch_timer = NULL; }
    if (_retry_timer) { lv_timer_del(_retry_timer); _retry_timer = NULL; }
    return true;
}

bool DataMonitor::back(void)
{
    return notifyCoreClosed();
}

bool DataMonitor::close(void)
{
    if (_ui_timer)   { lv_timer_del(_ui_timer);   _ui_timer = NULL; }
    if (_fetch_timer) { lv_timer_del(_fetch_timer); _fetch_timer = NULL; }
    if (_retry_timer) { lv_timer_del(_retry_timer); _retry_timer = NULL; }
    for (int i = 0; i < 6; i++) {
        _card_vals[i] = NULL;
        _card_titles[i] = NULL;
        _card_objects[i] = NULL;
    }
    _title_label = NULL;
    _mem_btn = NULL;
    _mode_btn = NULL;
    _cmd_btn = NULL;
    return true;
}

/* 鈹€鈹€ 鏁版嵁鍐?(绾跨▼瀹夊叏) 鈹€鈹€ */

void DataMonitor::setStatus(const char *text, lv_color_t color)
{
    if (_lock) xSemaphoreTake(_lock, portMAX_DELAY);
    strlcpy(_status, text, sizeof(_status));
    _status_color = color;
    if (_lock) xSemaphoreGive(_lock);
}

/* 鈹€鈹€ UI 甯冨眬 鈹€鈹€ */

void DataMonitor::buildUi(void)
{
    lv_area_t area = getVisualArea();
    _cw = area.x2 - area.x1;
    _ch = area.y2 - area.y1;
    _top_bar_h = 50;

    /* 璁＄畻鍗＄墖灏哄: 3鍒?琛?*/
    const int gap = 10;
    _card_w = (_cw - gap * 4) / 3;
    _card_h = (_ch - _top_bar_h - gap * 4 - 44) / 2;  /* 搴曢儴鐣欑姸鎬佽 */

    /* 鈹€鈹€ 椤堕儴鏍?鈹€鈹€ */
    _top_bar = lv_obj_create(lv_scr_act());
    lv_obj_set_size(_top_bar, _cw, _top_bar_h);
    lv_obj_align(_top_bar, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(_top_bar, C_BAR, 0);
    lv_obj_set_style_border_width(_top_bar, 0, 0);
    lv_obj_set_style_radius(_top_bar, 0, 0);
    lv_obj_clear_flag(_top_bar, LV_OBJ_FLAG_SCROLLABLE);

    /* 杩斿洖鎸夐挳 */
    lv_obj_t *bb = lv_btn_create(_top_bar);
    lv_obj_set_size(bb, 62, 34);
    lv_obj_align(bb, LV_ALIGN_LEFT_MID, 6, 0);
    lv_obj_set_style_bg_color(bb, lv_color_hex(0x333344), 0);
    lv_obj_set_style_radius(bb, 6, 0);
    lv_obj_add_event_cb(bb, backBtnCb, LV_EVENT_CLICKED, this);
    lv_obj_t *bbl = lv_label_create(bb);
    lv_label_set_text(bbl, LV_SYMBOL_LEFT "\xe8\xbf\x94\xe5\x9b\x9e"); /* 鈫愯繑鍥?*/
    lv_obj_set_style_text_font(bbl, cjk_font_get(), 0);
    lv_obj_center(bbl);

    _cmd_btn = lv_btn_create(_top_bar);
    lv_obj_set_size(_cmd_btn, 62, 34);
    lv_obj_align(_cmd_btn, LV_ALIGN_LEFT_MID, 74, 0);
    lv_obj_set_style_bg_color(_cmd_btn, lv_color_hex(0x673AB7), 0);
    lv_obj_set_style_radius(_cmd_btn, 6, 0);
    lv_obj_add_event_cb(_cmd_btn, cmdBtnCb, LV_EVENT_CLICKED, this);
    lv_obj_t *cmd_lbl = lv_label_create(_cmd_btn);
    lv_label_set_text(cmd_lbl, "Cmd");
    lv_obj_set_style_text_color(cmd_lbl, lv_color_white(), 0);
    lv_obj_set_style_text_font(cmd_lbl, cjk_font_get(), 0);
    lv_obj_center(cmd_lbl);

    /* 鏍囬 */
    _title_label = lv_label_create(_top_bar);
    lv_label_set_text(_title_label, "\xe7\x89\xa9\xe8\x81\x94\xe7\xbd\x91\xe6\x95\xb0\xe6\x8d\xae\xe7\x9b\x91\xe6\x8e\xa7");
    lv_obj_set_style_text_color(_title_label, lv_color_white(), 0);
    lv_obj_set_style_text_font(_title_label, cjk_font_get(), 0);
    lv_obj_center(_title_label);

    /* 鍐呭瓨淇℃伅鍒囨崲鎸夐挳 */
    _mem_btn = lv_btn_create(_top_bar);
    lv_obj_set_size(_mem_btn, 62, 34);
    lv_obj_align(_mem_btn, LV_ALIGN_RIGHT_MID, -80, 0);
    lv_obj_set_style_bg_color(_mem_btn, lv_color_hex(0x4CAF50), 0);
    lv_obj_set_style_radius(_mem_btn, 6, 0);
    lv_obj_add_event_cb(_mem_btn, memBtnCb, LV_EVENT_CLICKED, this);
    lv_obj_t *mem_lbl = lv_label_create(_mem_btn);
    lv_label_set_text(mem_lbl, "\xe5\x86\x85\xe5\xad\x98"); /* 鍐呭瓨 */
    lv_obj_set_style_text_color(mem_lbl, lv_color_white(), 0);
    lv_obj_set_style_text_font(mem_lbl, cjk_font_get(), 0);
    lv_obj_center(mem_lbl);

    /* 模式切换按钮 */
    _mode_btn = lv_btn_create(_top_bar);
    lv_obj_set_size(_mode_btn, 62, 34);
    lv_obj_align(_mode_btn, LV_ALIGN_RIGHT_MID, -152, 0);
    lv_obj_set_style_bg_color(_mode_btn, modeColor(), 0);
    lv_obj_set_style_radius(_mode_btn, 6, 0);
    lv_obj_add_event_cb(_mode_btn, modeBtnCb, LV_EVENT_CLICKED, this);
    lv_obj_t *mode_btn_lbl = lv_label_create(_mode_btn);
    lv_label_set_text(mode_btn_lbl, modeLabel());
    lv_obj_set_style_text_color(mode_btn_lbl, lv_color_white(), 0);
    lv_obj_set_style_text_font(mode_btn_lbl, cjk_font_get(), 0);
    lv_obj_center(mode_btn_lbl);

    /* 鍒锋柊鎸夐挳 */
    lv_obj_t *rb = lv_btn_create(_top_bar);
    lv_obj_set_size(rb, 72, 34);
    lv_obj_align(rb, LV_ALIGN_RIGHT_MID, -6, 0);
    lv_obj_set_style_bg_color(rb, C_ACCENT, 0);
    lv_obj_set_style_radius(rb, 6, 0);
    lv_obj_add_event_cb(rb, refreshBtnCb, LV_EVENT_CLICKED, this);
    lv_obj_t *rbl = lv_label_create(rb);
    lv_label_set_text(rbl, LV_SYMBOL_REFRESH "\xe5\x88\xb7\xe6\x96\xb0"); /* 鈫诲埛鏂?*/
    lv_obj_set_style_text_color(rbl, lv_color_white(), 0);
    lv_obj_set_style_text_font(rbl, cjk_font_get(), 0);
    lv_obj_center(rbl);

    /* 鈹€鈹€ 6 寮犳暟鎹崱鐗?鈹€鈹€ */
    const char *titles[] = {
        "\xe6\xb8\xa9\xe5\xba\xa6",   /* 娓╁害 */
        "\xe6\xb9\xbf\xe5\xba\xa6",   /* 婀垮害 */
        "Data",
        "NFC",
        "\xe6\x8c\x87\xe7\xba\xb9",   /* 鎸囩汗 */
        "VoiceText"
    };
    const char *units[] = {"\xc2\xb0""C", "%", "", "", "", ""}; /* 掳C, % */

    for (int i = 0; i < 6; i++) {
        int col = i % 3;
        int row = i / 3;
        int x = gap + col * (_card_w + gap);
        int y = _top_bar_h + gap + row * (_card_h + gap);

        lv_obj_t *card = lv_obj_create(lv_scr_act());
        lv_obj_set_size(card, _card_w, _card_h);
        lv_obj_set_pos(card, x, y);
        lv_obj_set_style_bg_color(card, C_CARD, 0);
        lv_obj_set_style_radius(card, 8, 0);
        lv_obj_set_style_border_width(card, 0, 0);
        lv_obj_set_style_pad_all(card, 8, 0);
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(card, cardBtnCb, LV_EVENT_CLICKED, this);

        _card_objects[i] = card;

        /* 鏍囬 */
        lv_obj_t *tl = lv_label_create(card);
        lv_label_set_text(tl, titles[i]);
        lv_obj_set_style_text_color(tl, C_DIM, 0);
        lv_obj_set_style_text_font(tl, cjk_font_get(), 0);
        lv_obj_align(tl, LV_ALIGN_TOP_LEFT, 4, 4);
        _card_titles[i] = tl;

        /* 鏁板€?*/
        lv_obj_t *vl = lv_label_create(card);
        lv_label_set_text(vl, "--");
        lv_obj_set_style_text_color(vl, lv_color_white(), 0);
        lv_obj_set_style_text_font(vl, cjk_font_get(), 0);
        lv_label_set_long_mode(vl, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(vl, _card_w - 16);
        lv_obj_align(vl, LV_ALIGN_CENTER, 0, 2);
        _card_vals[i] = vl;

        /* 鍗曚綅 */
        if (units[i][0]) {
            lv_obj_t *un = lv_label_create(card);
            lv_label_set_text(un, units[i]);
            lv_obj_set_style_text_color(un, C_DIM, 0);
            lv_obj_set_style_text_font(un, cjk_font_get(), 0);
            lv_obj_align(un, LV_ALIGN_BOTTOM_RIGHT, -4, -4);
        }
    }

    /* 鈹€鈹€ 鐘舵€佹爮 鈹€鈹€ */
    _status_lbl = lv_label_create(lv_scr_act());
    lv_label_set_text(_status_lbl, _status);
    lv_obj_set_style_text_color(_status_lbl, _status_color, 0);
    lv_obj_set_style_text_font(_status_lbl, cjk_font_get(), 0);
    lv_obj_set_pos(_status_lbl, 16, _ch - 42);

    _time_lbl = lv_label_create(lv_scr_act());
    lv_label_set_text(_time_lbl, "HTTP: --");
    lv_obj_set_style_text_color(_time_lbl, C_DIM, 0);
    lv_obj_set_style_text_font(_time_lbl, cjk_font_get(), 0);
    lv_obj_align(_time_lbl, LV_ALIGN_BOTTOM_MID, 0, -4);
}

/* 鈹€鈹€ UI 鍒锋柊 鈹€鈹€ */

void DataMonitor::refreshCardLabels(void)
{
    const char *vals[6][DEVICE_COUNT] = {
        { _data[0].temp,   _data[1].temp },
        { _data[0].humi,   _data[1].humi },
        { _data[0].data,   _data[1].data },
        { _data[0].nfc,    _data[1].nfc },
        { _data[0].finger, _data[1].finger },
        { _data[0].voice,  _data[1].voice },
    };
    for (int i = 0; i < 6; i++) {
        if (_card_vals[i]) {
            char b[96];
            snprintf(b, sizeof(b), "%s: %s\n%s: %s",
                     DEVICE_NAMES[0], vals[i][0],
                     DEVICE_NAMES[1], vals[i][1]);
            lv_label_set_text(_card_vals[i], b);
        }
    }
}

void DataMonitor::refreshCommandLabels(void)
{
    for (int i = 0; i < 6; i++) {
        if (_card_titles[i]) lv_label_set_text(_card_titles[i], COMMANDS[i].title);
        if (_card_vals[i]) lv_label_set_text(_card_vals[i], COMMANDS[i].desc);
        if (_card_objects[i]) {
            lv_obj_set_style_bg_color(_card_objects[i],
                                      i == 0 ? lv_color_hex(0x243B2F) : lv_color_hex(0x2A2638),
                                      0);
        }
    }
}

/* 鈹€鈹€ 鍐呭瓨淇℃伅瑙嗗浘 鈹€鈹€ */

static void format_mem(char *buf, size_t sz, size_t free_bytes, size_t total_bytes)
{
    if (total_bytes == 0) {
        strlcpy(buf, "--", sz);
        return;
    }
    size_t used = total_bytes - free_bytes;
    if (total_bytes >= 1024 * 1024)
        snprintf(buf, sz, "%u/%u MB", (unsigned)(used / 1048576), (unsigned)(total_bytes / 1048576));
    else
        snprintf(buf, sz, "%u/%u KB", (unsigned)(used / 1024), (unsigned)(total_bytes / 1024));
}

void DataMonitor::switchToIotView(void)
{
    _show_memory = false;
    _show_command = false;
    if (_cmd_btn) {
        lv_obj_set_style_bg_color(_cmd_btn, lv_color_hex(0x673AB7), 0);
        lv_obj_t *lbl = lv_obj_get_child(_cmd_btn, 0);
        if (lbl) lv_label_set_text(lbl, "Cmd");
    }
    if (_mem_btn) {
        lv_obj_set_style_bg_color(_mem_btn, lv_color_hex(0x4CAF50), 0);
        lv_obj_t *lbl = lv_obj_get_child(_mem_btn, 0);
        if (lbl) lv_label_set_text(lbl, "\xe5\x86\x85\xe5\xad\x98"); /* 鍐呭瓨 */
    }
    if (_title_label)
        lv_label_set_text(_title_label, "\xe7\x89\xa9\xe8\x81\x94\xe7\xbd\x91\xe6\x95\xb0\xe6\x8d\xae\xe7\x9b\x91\xe6\x8e\xa7");
    if (_time_lbl) {
        const char *mode_tag = (_mode == MODE_E27_4G) ? "4G" : "WiFi";
        char b[32];
        snprintf(b, sizeof(b), "HTTP(%s): --", mode_tag);
        lv_label_set_text(_time_lbl, b);
    }
    if (_status_lbl)
        lv_label_set_text(_status_lbl, _status);

    const char *titles[] = {
        "\xe6\xb8\xa9\xe5\xba\xa6",       /* 娓╁害   */
        "\xe6\xb9\xbf\xe5\xba\xa6",       /* 婀垮害   */
        "Data",
        "NFC",
        "\xe6\x8c\x87\xe7\xba\xb9",       /* 鎸囩汗   */
        "VoiceText"
    };
    for (int i = 0; i < 6; i++) {
        if (_card_titles[i]) lv_label_set_text(_card_titles[i], titles[i]);
        if (_card_objects[i]) lv_obj_set_style_bg_color(_card_objects[i], C_CARD, 0);
    }
    refreshCardLabels();
}

void DataMonitor::switchToCommandView(void)
{
    _show_memory = false;
    _show_command = true;
    if (_cmd_btn) {
        lv_obj_set_style_bg_color(_cmd_btn, C_ACCENT, 0);
        lv_obj_t *lbl = lv_obj_get_child(_cmd_btn, 0);
        if (lbl) lv_label_set_text(lbl, "Data");
    }
    if (_mem_btn) {
        lv_obj_set_style_bg_color(_mem_btn, lv_color_hex(0x4CAF50), 0);
        lv_obj_t *lbl = lv_obj_get_child(_mem_btn, 0);
        if (lbl) lv_label_set_text(lbl, "\xe5\x86\x85\xe5\xad\x98");
    }
    if (_title_label) lv_label_set_text(_title_label, "Command Upload");
    if (_time_lbl) lv_label_set_text(_time_lbl, "POST desired property");
    if (_status_lbl) lv_label_set_text(_status_lbl, _status);
    refreshCommandLabels();
}

void DataMonitor::switchToMemView(void)
{
    _show_memory = true;
    _show_command = false;
    if (_cmd_btn) {
        lv_obj_set_style_bg_color(_cmd_btn, lv_color_hex(0x673AB7), 0);
        lv_obj_t *lbl = lv_obj_get_child(_cmd_btn, 0);
        if (lbl) lv_label_set_text(lbl, "Cmd");
    }
    if (_mem_btn) {
        lv_obj_set_style_bg_color(_mem_btn, lv_color_hex(0xFF9800), 0);
        lv_obj_t *lbl = lv_obj_get_child(_mem_btn, 0);
        if (lbl) lv_label_set_text(lbl, "IoT");  /* 鐐规鍒囧洖鐗╄仈缃戞暟鎹?*/
    }
    if (_title_label)
        lv_label_set_text(_title_label, "\xe7\xb3\xbb\xe7\xbb\x9f\xe5\x86\x85\xe5\xad\x98\xe4\xbf\xa1\xe6\x81\xaf"); /* 绯荤粺鍐呭瓨淇℃伅 */
    if (_time_lbl)
        lv_label_set_text(_time_lbl, "\xe5\xae\x9e\xe6\x97\xb6\xe5\x86\x85\xe5\xad\x98\xe7\x9b\x91\xe6\x8e\xa7");
    if (_status_lbl)
        lv_label_set_text(_status_lbl, "");

    const char *mem_titles[] = {
        "\xe5\x86\x85\xe9\x83\xa8 RAM",     /* 鍐呴儴 RAM    */
        "PSRAM",                            /* 澶栭儴 PSRAM  */
        "Flash",                            /* Flash 鎬诲閲?*/
        "\xe5\x86\x85\xe9\x83\xa8 \xe5\x8f\xaf\xe7\x94\xa8", /* 鍐呴儴 鍙敤 */
        "PSRAM \xe5\x8f\xaf\xe7\x94\xa8",    /* PSRAM 鍙敤  */
        "DMA \xe5\x8f\xaf\xe7\x94\xa8",     /* DMA 鍙敤    */
    };
    for (int i = 0; i < 6; i++) {
        if (_card_titles[i]) lv_label_set_text(_card_titles[i], mem_titles[i]);
    }
    refreshMemLabels();
}

void DataMonitor::refreshMemLabels(void)
{
    char buf[32];

    /* 鍐呴儴 RAM */
    format_mem(buf, sizeof(buf),
        heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
        heap_caps_get_total_size(MALLOC_CAP_INTERNAL));
    if (_card_vals[0]) lv_label_set_text(_card_vals[0], buf);

    /* PSRAM */
    format_mem(buf, sizeof(buf),
        heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
        heap_caps_get_total_size(MALLOC_CAP_SPIRAM));
    if (_card_vals[1]) lv_label_set_text(_card_vals[1], buf);

    /* Flash 鎬诲閲?(閫氳繃 partition table 璁＄畻) */
    const esp_partition_t *factory = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, NULL);
    uint32_t flash_size = factory ? factory->size : 0;
    /* 鍔犱笂 NVS + phy_init 绛夊垎鍖哄亸绉讳及绠楁€婚噺 */
    if (flash_size > 0 && factory->address > 0x10000)
        flash_size += (uint32_t)factory->address;
    snprintf(buf, sizeof(buf), "~%lu MB", (unsigned long)(flash_size / 1048576));
    if (_card_vals[2]) lv_label_set_text(_card_vals[2], buf);

    /* 鍐呴儴鍙敤 */
    snprintf(buf, sizeof(buf), "%u KB",
        (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
    if (_card_vals[3]) lv_label_set_text(_card_vals[3], buf);

    /* PSRAM 鍙敤 */
    snprintf(buf, sizeof(buf), "%u KB",
        (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
    if (_card_vals[4]) lv_label_set_text(_card_vals[4], buf);

    /* DMA 鍙敤 */
    snprintf(buf, sizeof(buf), "%u KB",
        (unsigned)(heap_caps_get_free_size(MALLOC_CAP_DMA) / 1024));
    if (_card_vals[5]) lv_label_set_text(_card_vals[5], buf);
}

void DataMonitor::uiTimerCb(lv_timer_t *t)
{
    DataMonitor *app = (DataMonitor *)t->user_data;
    if (!app) return;

    if (app->_show_command) {
        if (app->_status_lbl) {
            lv_label_set_text(app->_status_lbl, app->_status);
            lv_obj_set_style_text_color(app->_status_lbl, app->_status_color, 0);
        }
        return;
    }

    if (app->_show_memory) {
        app->refreshMemLabels();
        return;
    }

    if (app->_lock) xSemaphoreTake(app->_lock, portMAX_DELAY);
    app->refreshCardLabels();
    if (app->_time_lbl) {
        char b[48];
        const char *mode_tag = (app->_mode == MODE_E27_4G) ? "4G" : "WiFi";
        snprintf(b, sizeof(b), "HTTP(%s): %s/%s", mode_tag,
                 app->_data[0].upd_time, app->_data[1].upd_time);
        lv_label_set_text(app->_time_lbl, b);
    }
    if (app->_status_lbl) {
        lv_label_set_text(app->_status_lbl, app->_status);
        lv_obj_set_style_text_color(app->_status_lbl, app->_status_color, 0);
    }
    if (app->_lock) xSemaphoreGive(app->_lock);
}

void DataMonitor::fetchTimerCb(lv_timer_t *t)
{
    DataMonitor *app = (DataMonitor *)t->user_data;
    if (app) app->doFetch();
}

void DataMonitor::retryTimerCb(lv_timer_t *t)
{
    DataMonitor *app = (DataMonitor *)t->user_data;
    if (!app || !app->_retry_timer) return;
    if (wifi_manager_get_state() == WIFI_MANAGER_CONNECTED) {
        lv_timer_del(app->_retry_timer);
        app->_retry_timer = NULL;
        app->doFetch();
    }
}

/* 鈹€鈹€ 鎸夐挳鍥炶皟 鈹€鈹€ */

void DataMonitor::backBtnCb(lv_event_t *e)
{
    DataMonitor *app = (DataMonitor *)lv_event_get_user_data(e);
    if (app) app->notifyCoreClosed();
}

void DataMonitor::refreshBtnCb(lv_event_t *e)
{
    DataMonitor *app = (DataMonitor *)lv_event_get_user_data(e);
    if (!app) return;
    if (app->_show_memory) {
        app->refreshMemLabels();
    } else {
        app->doFetch();
    }
}

void DataMonitor::memBtnCb(lv_event_t *e)
{
    DataMonitor *app = (DataMonitor *)lv_event_get_user_data(e);
    if (!app) return;
    if (app->_show_memory)
        app->switchToIotView();
    else
        app->switchToMemView();
}

void DataMonitor::cmdBtnCb(lv_event_t *e)
{
    DataMonitor *app = (DataMonitor *)lv_event_get_user_data(e);
    if (!app) return;
    if (app->_show_command)
        app->switchToIotView();
    else
        app->switchToCommandView();
}

void DataMonitor::cardBtnCb(lv_event_t *e)
{
    DataMonitor *app = (DataMonitor *)lv_event_get_user_data(e);
    if (!app || !app->_show_command) return;
    lv_obj_t *target = (lv_obj_t *)lv_event_get_target(e);
    for (int i = 0; i < 6; i++) {
        if (target == app->_card_objects[i]) {
            app->doPostCommand(i);
            return;
        }
    }
}

/* ── 模式切换 ── */

const char *DataMonitor::modeLabel(void)
{
    return (_mode == MODE_E27_4G) ? "4G" : "WiFi";
}

lv_color_t DataMonitor::modeColor(void)
{
    return (_mode == MODE_E27_4G) ? C_OK : C_ACCENT;
}

void DataMonitor::switchMode(DataMode new_mode)
{
    if (_mode == new_mode) return;
    _mode = new_mode;

    /* 更新按钮外观 */
    if (_mode_btn) {
        lv_obj_set_style_bg_color(_mode_btn, modeColor(), 0);
        lv_obj_t *lbl = lv_obj_get_child(_mode_btn, 0);
        if (lbl) lv_label_set_text(lbl, modeLabel());
    }

    /* 停止当前请求并重新拉取 */
    _fetching = false;
    setStatus("\xe6\xad\xa3\xe5\x9c\xa8\xe5\x88\x87\xe6\x8d\xa2...", C_ACCENT); /* 正在切换... */
    doFetch();
}

void DataMonitor::modeBtnCb(lv_event_t *e)
{
    DataMonitor *app = (DataMonitor *)lv_event_get_user_data(e);
    if (!app) return;
    app->switchMode((app->_mode == MODE_WIFI) ? MODE_E27_4G : MODE_WIFI);
}

/* 鈹€鈹€ OneNET Token 鈹€鈹€ */

static char *onenet_make_token(void)
{
    unsigned char key[128] = {0};
    size_t key_len = 0;
    mbedtls_base64_decode(key, sizeof(key), &key_len,
                          (const unsigned char *)AUTHOR_KEY, strlen(AUTHOR_KEY));
    if (key_len == 0) {
        key_len = strlen(AUTHOR_KEY);
        if (key_len > sizeof(key)) key_len = sizeof(key);
        memcpy(key, AUTHOR_KEY, key_len);
    }

    char res_buf[64];
    snprintf(res_buf, sizeof(res_buf), "userid/%s", USER_ID);
    ESP_LOGI(TAG, "OneNET auth resource=%s", res_buf);

    char sign_input[160];
    snprintf(sign_input, sizeof(sign_input),
             "2000000000\nsha1\n%s\n2022-05-01", res_buf);

    char *sig_b64 = http_hmac_sha1_b64(key, key_len, sign_input);
    char *sig_enc = sig_b64 ? http_url_encode(sig_b64) : NULL;
    char *res_enc = http_url_encode(res_buf);

    char *token = NULL;
    if (sig_enc && res_enc) {
        token = (char *)malloc(768);
        if (token) {
            snprintf(token, 768,
                     "version=2022-05-01&res=%s&et=2000000000"
                     "&method=sha1&sign=%s", res_enc, sig_enc);
        }
    }

    free(sig_b64);
    free(sig_enc);
    free(res_enc);
    return token;
}

static const char *json_string_or_dash(cJSON *obj, const char *name)
{
    cJSON *item = obj ? cJSON_GetObjectItem(obj, name) : NULL;
    return cJSON_IsString(item) ? item->valuestring : "-";
}

static void log_body_preview(const char *prefix, const char *body, size_t len)
{
    if (!body || len == 0) {
        ESP_LOGW(TAG, "%s: <empty>", prefix);
        return;
    }

    const size_t preview_len = (len > 512) ? 512 : len;
    char preview[513];
    memcpy(preview, body, preview_len);
    preview[preview_len] = '\0';
    ESP_LOGW(TAG, "%s (%u bytes, preview %u): %s",
             prefix, (unsigned)len, (unsigned)preview_len, preview);
}

/* 鈹€鈹€ HTTP 鑾峰彇 鈹€鈹€ */

void DataMonitor::doFetch(void)
{
    if (_fetching) return;

    /* ── MODE_E27_4G: 使用 E27 4G 模组 ── */
    if (_mode == MODE_E27_4G) {
        _fetching = true;
        setStatus("4G \xe6\xad\xa3\xe5\x9c\xa8\xe8\xaf\xbb\xe5\x8f\x96...", C_ACCENT); /* 4G 正在读取... */

        BaseType_t ret = xTaskCreate(e27HttpTask, "e27_http",
                                     HTTP_STACK + 2048, this, 5, NULL);
        if (ret != pdPASS) {
            ESP_LOGE(TAG, "Failed to create E27 HTTP task");
            setStatus("4G HTTP \xe9\x94\x99\xe8\xaf\xaf", C_ERR); /* 4G HTTP 错误 */
            _fetching = false;
        }
        return;
    }

    /* ── MODE_WIFI: 使用 WiFi ── */
    if (wifi_manager_get_state() != WIFI_MANAGER_CONNECTED) {
        setStatus("WiFi \xe6\x9c\xaa\xe8\xbf\x9e\xe6\x8e\xa5", C_ERR); /* WiFi 未连接 */
        if (!_retry_timer)
            _retry_timer = lv_timer_create(retryTimerCb, RETRY_INTERVAL_MS, this);
        return;
    }

    _fetching = true;
    setStatus("WiFi \xe6\xad\xa3\xe5\x9c\xa8\xe8\xaf\xbb\xe5\x8f\x96...", C_ACCENT); /* WiFi 正在读取... */

    BaseType_t ret = xTaskCreate(httpTask, "iot_http",
                                 HTTP_STACK, this, 5, NULL);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "Failed to create HTTP task");
        setStatus("WiFi HTTP \xe9\x94\x99\xe8\xaf\xaf", C_ERR); /* WiFi HTTP 错误 */
        _fetching = false;
    }
}

void DataMonitor::doPostCommand(int cmd_index)
{
    if (cmd_index < 0 || cmd_index >= 6) return;
    if (_posting || _fetching) {
        setStatus("Busy, please wait", C_DIM);
        return;
    }
    uint32_t now = xTaskGetTickCount();
    if (_last_post_tick && (now - _last_post_tick) < pdMS_TO_TICKS(1500)) {
        setStatus("Wait before next command", C_DIM);
        return;
    }
    if (_mode == MODE_E27_4G) {
        setStatus("4G POST auth not supported", C_ERR);
        return;
    }
    if (wifi_manager_get_state() != WIFI_MANAGER_CONNECTED) {
        setStatus("WiFi not connected", C_ERR);
        if (!_retry_timer)
            _retry_timer = lv_timer_create(retryTimerCb, RETRY_INTERVAL_MS, this);
        return;
    }

    CommandRequest *req = (CommandRequest *)calloc(1, sizeof(CommandRequest));
    if (!req) {
        setStatus("No memory for command", C_ERR);
        return;
    }

    const CommandDef *cmd = &COMMANDS[cmd_index];
    req->app = this;
    strlcpy(req->device, cmd->device, sizeof(req->device));
    strlcpy(req->property, cmd->property, sizeof(req->property));
    strlcpy(req->value, cmd->value, sizeof(req->value));

    _posting = true;
    _last_post_tick = now;
    setStatus("Uploading command...", C_ACCENT);

    BaseType_t ret = xTaskCreate(postCommandTask, "iot_post",
                                 HTTP_STACK, req, 5, NULL);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "Failed to create POST command task");
        setStatus("Upload task error", C_ERR);
        _posting = false;
        free(req);
    }
}

void DataMonitor::postCommandTask(void *arg)
{
    CommandRequest *req = (CommandRequest *)arg;
    DataMonitor *app = req ? req->app : NULL;
    if (!req || !app) {
        free(req);
        vTaskDelete(NULL);
        return;
    }

    char *token = onenet_make_token();
    if (!token) {
        app->setStatus("Token error", C_ERR);
        app->_posting = false;
        free(req);
        vTaskDelete(NULL);
        return;
    }

    char body_json[192];
    snprintf(body_json, sizeof(body_json),
             "{\"product_id\":\"%s\",\"device_name\":\"%s\","
             "\"params\":{\"%s\":\"%s\"}}",
             PRODUCT_ID, req->device, req->property, req->value);

    char *body = (char *)calloc(1, HTTP_RESP_CAP);
    http_buf_t resp = { .buf = body, .len = 0, .cap = HTTP_RESP_CAP };

    const char *headers[] = { NULL, NULL, NULL };
    char auth_hdr[800];
    snprintf(auth_hdr, sizeof(auth_hdr), "authorization: %s", token);
    headers[0] = auth_hdr;

    ESP_LOGI(TAG, "OneNET POST desired device=%s property=%s value=%s body=%s",
             req->device, req->property, req->value, body_json);

    esp_err_t err = http_post_json_buffered(DESIRED_URL_HTTP, headers, body_json, &resp, 20000);
    int api_code = -1;
    const char *msg = "-";
    if (err == ESP_OK && body && resp.len > 0) {
        cJSON *json = cJSON_Parse(body);
        cJSON *code = json ? cJSON_GetObjectItem(json, "code") : NULL;
        api_code = cJSON_IsNumber(code) ? code->valueint : -1;
        msg = json_string_or_dash(json, "msg");
        ESP_LOGI(TAG, "OneNET POST JSON code=%d msg=%s resp_len=%u",
                 api_code, msg, (unsigned)resp.len);
        if (api_code == 0) {
            app->setStatus("Command uploaded", C_OK);
        } else {
            app->setStatus("Command rejected", C_ERR);
            log_body_preview("OneNET POST error body", body, resp.len);
        }
        if (json) cJSON_Delete(json);
    } else {
        ESP_LOGW(TAG, "POST request failed: err=%s(%d), resp_len=%u",
                 esp_err_to_name(err), err, (unsigned)resp.len);
        log_body_preview("POST error body", body, resp.len);
        app->setStatus("Upload failed", C_ERR);
    }

    free(body);
    free(token);
    app->_posting = false;
    free(req);
    vTaskDelete(NULL);
}

void DataMonitor::httpTask(void *arg)
{
    DataMonitor *app = (DataMonitor *)arg;
    if (!app) { vTaskDelete(NULL); return; }

    /* 1. 生成 token */
    char *token = onenet_make_token();
    if (!token) {
        app->setStatus("WiFi \xe5\xb9\xb3\xe5\x8f\xb0\xe8\xbf\x94\xe5\x9b\x9e\xe9\x94\x99\xe8\xaf\xaf", C_ERR);
        app->_fetching = false;
        vTaskDelete(NULL);
        return;
    }

    /* 2. HTTP GET */
    char *body = (char *)calloc(1, HTTP_RESP_CAP);
    http_buf_t resp = { .buf = body, .len = 0, .cap = HTTP_RESP_CAP };

    const char *headers[] = { NULL, NULL, NULL };
    char auth_hdr[800];
    snprintf(auth_hdr, sizeof(auth_hdr), "authorization: %s", token);
    headers[0] = auth_hdr;

    ESP_LOGI(TAG, "OneNET WiFi state=%d ssid=%s rssi=%d",
             wifi_manager_get_state(),
             wifi_manager_get_ssid(),
             (int)wifi_manager_get_rssi());

    bool all_ok = true;
    ESP_LOGI(TAG, "OneNET WiFi HTTP-only fetch to avoid TLS/SDIO reset");
    for (int dev = 0; dev < DEVICE_COUNT; dev++) {
        char req_url[QUERY_URL_MAX];
        make_query_url(req_url, sizeof(req_url), "http", DEVICE_NAMES[dev]);
        resp.len = 0;
        if (body) body[0] = '\0';

        esp_err_t err = http_get_buffered(req_url, headers, &resp, 20000);
        ESP_LOGI(TAG, "OneNET HTTP device=%s err=%s(%d), resp_len=%u, url=%s",
                 DEVICE_NAMES[dev], esp_err_to_name(err), err, (unsigned)resp.len, req_url);

        if (err == ESP_OK && body && resp.len > 0) {
            cJSON *json = cJSON_Parse(body);
            cJSON *code = json ? cJSON_GetObjectItem(json, "code") : NULL;
            int api_code = cJSON_IsNumber(code) ? code->valueint : -1;
            const char *msg = json_string_or_dash(json, "msg");
            const char *request_id = json_string_or_dash(json, "request_id");
            const char *data_id = json_string_or_dash(json, "data_id");

            ESP_LOGI(TAG, "OneNET JSON device=%s code=%d msg=%s request_id=%s data_id=%s",
                     DEVICE_NAMES[dev], api_code, msg, request_id, data_id);

            if (api_code == 0) {
                cJSON *dat = cJSON_GetObjectItem(json, "data");
                DevData d;
                if (app->_lock) xSemaphoreTake(app->_lock, portMAX_DELAY);
                memcpy(&d, &app->_data[dev], sizeof(d));
                if (app->_lock) xSemaphoreGive(app->_lock);

                if (cJSON_IsArray(dat)) {
                    int n = cJSON_GetArraySize(dat);
                    for (int i = 0; i < n; i++) {
                        cJSON *it = cJSON_GetArrayItem(dat, i);
                        cJSON *idn = cJSON_GetObjectItem(it, "identifier");
                        cJSON *val = cJSON_GetObjectItem(it, "value");
                        if (!cJSON_IsString(idn) || !val) continue;

                        char v[24] = {0};
                        if (cJSON_IsString(val))
                            strlcpy(v, val->valuestring, sizeof(v));
                        else if (cJSON_IsNumber(val))
                            snprintf(v, sizeof(v), "%.1f", val->valuedouble);
                        else if (cJSON_IsBool(val))
                            strlcpy(v, cJSON_IsTrue(val) ? "true" : "false", sizeof(v));

                        const char *key = idn->valuestring;
                        if      (!strcmp(key, "temp"))      strlcpy(d.temp,   v, sizeof(d.temp));
                        else if (!strcmp(key, "Humi"))      strlcpy(d.humi,   v, sizeof(d.humi));
                        else if (!strcmp(key, "Data"))      strlcpy(d.data,   v, sizeof(d.data));
                        else if (!strcmp(key, "NFC"))       strlcpy(d.nfc,    v, sizeof(d.nfc));
                        else if (!strcmp(key, "Finger"))    strlcpy(d.finger, v, sizeof(d.finger));
                        else if (!strcmp(key, "VoiceText")) strlcpy(d.voice,  v, sizeof(d.voice));
                    }
                }
                strlcpy(d.upd_time, "\xe5\xb7\xb2\xe6\x9b\xb4\xe6\x96\xb0", sizeof(d.upd_time)); /* 已更新 */

                if (app->_lock) xSemaphoreTake(app->_lock, portMAX_DELAY);
                memcpy(&app->_data[dev], &d, sizeof(d));
                if (app->_lock) xSemaphoreGive(app->_lock);
            } else {
                all_ok = false;
                ESP_LOGW(TAG, "OneNET device=%s code=%d msg=%s request_id=%s",
                         DEVICE_NAMES[dev], api_code, msg, request_id);
                log_body_preview("OneNET error body", body, resp.len);
            }
            if (json) cJSON_Delete(json);
        } else {
            all_ok = false;
            ESP_LOGW(TAG, "HTTP request failed device=%s: err=%s(%d), resp_len=%u",
                     DEVICE_NAMES[dev], esp_err_to_name(err), err, (unsigned)resp.len);
            log_body_preview("HTTP error body", body, resp.len);
        }
    }

    app->setStatus(all_ok
        ? "WiFi \xe4\xb8\xa4\xe5\x8f\xb0\xe8\xae\xbe\xe5\xa4\x87\xe8\xaf\xbb\xe5\x8f\x96\xe6\x88\x90\xe5\x8a\x9f"
        : "WiFi \xe9\x83\xa8\xe5\x88\x86\xe8\xae\xbe\xe5\xa4\x87\xe8\xaf\xbb\xe5\x8f\x96\xe5\xa4\xb1\xe8\xb4\xa5",
        all_ok ? C_OK : C_ERR);

    free(body);
    free(token);
    app->_fetching = false;
    vTaskDelete(NULL);
}

/* ── E27 4G HTTP 任务 ── */

#define E27_HTTP_BUF_CAP    8192

void DataMonitor::e27HttpTask(void *arg)
{
    DataMonitor *app = (DataMonitor *)arg;
    if (!app) { vTaskDelete(NULL); return; }

    esp_err_t init_ret = e27_evk_is_ready(2000);
    if (init_ret != ESP_OK) {
        ESP_LOGW(TAG, "E27 not ready (%s), initializing...", esp_err_to_name(init_ret));
        app->setStatus("4G \xe6\xad\xa3\xe5\x9c\xa8\xe5\x88\x9d\xe5\xa7\x8b\xe5\x8c\x96...", C_ACCENT); /* 4G 正在初始化... */
        init_ret = e27_evk_init();
        if (init_ret != ESP_OK) {
            ESP_LOGW(TAG, "E27 init failed: %s(%d)", esp_err_to_name(init_ret), init_ret);
            app->setStatus("4G \xe5\x88\x9d\xe5\xa7\x8b\xe5\x8c\x96\xe5\xa4\xb1\xe8\xb4\xa5", C_ERR); /* 4G 初始化失败 */
            app->_fetching = false;
            vTaskDelete(NULL);
            return;
        }
    }

    /* 1. 生成 OneNET token */
    char *token = onenet_make_token();
    if (!token) {
        app->setStatus("4G \xe5\xb9\xb3\xe5\x8f\xb0\xe8\xbf\x94\xe5\x9b\x9e\xe9\x94\x99\xe8\xaf\xaf", C_ERR); /* 4G 平台返回错误 */
        app->_fetching = false;
        vTaskDelete(NULL);
        return;
    }

    /* 2. 通过 E27 4G 模组发送 HTTP GET （先用 HTTP，固件可能不支持 SSL）*/
    char *body = (char *)calloc(1, E27_HTTP_BUF_CAP);
    if (!body) {
        ESP_LOGE(TAG, "E27 HTTP: OOM for body buffer");
        app->setStatus("4G \xe5\x86\x85\xe5\xad\x98\xe4\xb8\x8d\xe8\xb6\xb3", C_ERR); /* 4G 内存不足 */
        free(token);
        app->_fetching = false;
        vTaskDelete(NULL);
        return;
    }

    e27_http_resp_t resp = { .buf = body, .len = 0, .cap = E27_HTTP_BUF_CAP };
    bool all_ok = true;
    for (int dev = 0; dev < DEVICE_COUNT; dev++) {
        char req_url_http[QUERY_URL_MAX];
        char req_url_https[QUERY_URL_MAX];
        make_query_url(req_url_http, sizeof(req_url_http), "http", DEVICE_NAMES[dev]);
        make_query_url(req_url_https, sizeof(req_url_https), "https", DEVICE_NAMES[dev]);

        resp.len = 0;
        if (resp.buf) resp.buf[0] = '\0';
        ESP_LOGI(TAG, "E27 HTTP: device=%s url=%s", DEVICE_NAMES[dev], req_url_http);
        esp_err_t err = e27_evk_http_get(req_url_http, token, &resp, 120);

        if (err != ESP_OK) {
            ESP_LOGW(TAG, "E27 HTTP device=%s attempt failed, trying HTTPS...", DEVICE_NAMES[dev]);
            resp.len = 0;
            if (resp.buf) resp.buf[0] = '\0';
            err = e27_evk_http_get(req_url_https, token, &resp, 120);
        }

        ESP_LOGI(TAG, "E27 HTTP device=%s err=%s(%d), resp_len=%d",
                 DEVICE_NAMES[dev], esp_err_to_name(err), err, resp.len);

        if (err == ESP_OK && body && resp.len > 0) {
            cJSON *json = cJSON_Parse(body);
            cJSON *code = json ? cJSON_GetObjectItem(json, "code") : NULL;
            int api_code = cJSON_IsNumber(code) ? code->valueint : -1;
            const char *msg = json_string_or_dash(json, "msg");
            const char *request_id = json_string_or_dash(json, "request_id");
            const char *data_id = json_string_or_dash(json, "data_id");

            ESP_LOGI(TAG, "OneNET(E27) JSON device=%s code=%d msg=%s request_id=%s data_id=%s",
                     DEVICE_NAMES[dev], api_code, msg, request_id, data_id);

            if (api_code == 0) {
                cJSON *dat = cJSON_GetObjectItem(json, "data");
                DevData d;
                if (app->_lock) xSemaphoreTake(app->_lock, portMAX_DELAY);
                memcpy(&d, &app->_data[dev], sizeof(d));
                if (app->_lock) xSemaphoreGive(app->_lock);

                if (cJSON_IsArray(dat)) {
                    int n = cJSON_GetArraySize(dat);
                    for (int i = 0; i < n; i++) {
                        cJSON *it = cJSON_GetArrayItem(dat, i);
                        cJSON *idn = cJSON_GetObjectItem(it, "identifier");
                        cJSON *val = cJSON_GetObjectItem(it, "value");
                        if (!cJSON_IsString(idn) || !val) continue;

                        char v[24] = {0};
                        if (cJSON_IsString(val))
                            strlcpy(v, val->valuestring, sizeof(v));
                        else if (cJSON_IsNumber(val))
                            snprintf(v, sizeof(v), "%.1f", val->valuedouble);
                        else if (cJSON_IsBool(val))
                            strlcpy(v, cJSON_IsTrue(val) ? "true" : "false", sizeof(v));

                        const char *key = idn->valuestring;
                        if      (!strcmp(key, "temp"))      strlcpy(d.temp,   v, sizeof(d.temp));
                        else if (!strcmp(key, "Humi"))      strlcpy(d.humi,   v, sizeof(d.humi));
                        else if (!strcmp(key, "Data"))      strlcpy(d.data,   v, sizeof(d.data));
                        else if (!strcmp(key, "NFC"))       strlcpy(d.nfc,    v, sizeof(d.nfc));
                        else if (!strcmp(key, "Finger"))    strlcpy(d.finger, v, sizeof(d.finger));
                        else if (!strcmp(key, "VoiceText")) strlcpy(d.voice,  v, sizeof(d.voice));
                    }
                }

                strlcpy(d.upd_time, "4G \xe5\xb7\xb2\xe6\x9b\xb4\xe6\x96\xb0", sizeof(d.upd_time)); /* 4G 已更新 */

                if (app->_lock) xSemaphoreTake(app->_lock, portMAX_DELAY);
                memcpy(&app->_data[dev], &d, sizeof(d));
                if (app->_lock) xSemaphoreGive(app->_lock);
            } else {
                all_ok = false;
                ESP_LOGW(TAG, "OneNET(E27) device=%s code=%d msg=%s request_id=%s",
                         DEVICE_NAMES[dev], api_code, msg, request_id);
                log_body_preview("OneNET(E27) error body", body, resp.len);
            }
            if (json) cJSON_Delete(json);
        } else {
            all_ok = false;
            ESP_LOGW(TAG, "E27 HTTP request failed device=%s: err=%s(%d), resp_len=%d",
                     DEVICE_NAMES[dev], esp_err_to_name(err), err, resp.len);
            log_body_preview("E27 HTTP error body", body, resp.len);
        }
    }

    app->setStatus(all_ok
        ? "4G \xe4\xb8\xa4\xe5\x8f\xb0\xe8\xae\xbe\xe5\xa4\x87\xe8\xaf\xbb\xe5\x8f\x96\xe6\x88\x90\xe5\x8a\x9f"
        : "4G \xe9\x83\xa8\xe5\x88\x86\xe8\xae\xbe\xe5\xa4\x87\xe8\xaf\xbb\xe5\x8f\x96\xe5\xa4\xb1\xe8\xb4\xa5",
        all_ok ? C_OK : C_ERR);

    free(body);
    free(token);
    app->_fetching = false;
    vTaskDelete(NULL);
}
