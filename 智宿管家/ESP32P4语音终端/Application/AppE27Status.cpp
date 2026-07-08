/*
 * AppE27Status 鈥?E27 4G 妯＄粍鐘舵€佺洃鎺?(瀹炵幇)
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "AppE27Status.hpp"
#include "E27_EVK.h"

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_log.h"

extern "C" esp_err_t esp_lv_adapter_lock(int32_t timeout_ms);
extern "C" void esp_lv_adapter_unlock(void);

static const char *TAG = "E27App";

LV_IMG_DECLARE(img_app_e27_status);

/* ---- 棰滆壊 ---- */
#define C_BG        lv_color_hex(0x121218)
#define C_BAR       lv_color_hex(0x1A1A28)
#define C_CARD      lv_color_hex(0x1E1E2C)
#define C_WHITE     lv_color_hex(0xFFFFFF)
#define C_DIM       lv_color_hex(0x888888)
#define C_ACCENT    lv_color_hex(0x2195F6)
#define C_OK        lv_color_hex(0x4CAF50)
#define C_WARN      lv_color_hex(0xFF9800)
#define C_ERR       lv_color_hex(0xF44336)

#define TOP_BAR_H   50
#define PAD         16
#define CARD_H      54
#define GAP         8
#define LABEL_W     140  /* 鏍囩鍒楀搴?*/

/* ---- 鏋勯€?/ 鏋愭瀯 ---- */

AppE27Status::AppE27Status()
    : ESP_Brookesia_PhoneApp("E27 Status", &img_app_e27_status, true)
    , _top_bar(nullptr), _title_label(nullptr)
    , _lbl_imei(nullptr), _lbl_iccid(nullptr), _lbl_sim(nullptr)
    , _lbl_signal(nullptr), _lbl_network(nullptr), _lbl_ip(nullptr)
    , _lbl_version(nullptr), _lbl_e27_status(nullptr)
    , _status_color(C_WARN)
    , _init_timer(nullptr), _refresh_timer(nullptr)
    , _e27_initialized(false), _e27_init_done(false), _e27_init_ok(false)
    , _e27_init_busy(false)
    , _refresh_busy(false)
    , _running(false)
{}

AppE27Status::~AppE27Status() {}

/* ---- 鐢熷懡鍛ㄦ湡 ---- */

bool AppE27Status::init(void)
{
    return true;
}
bool AppE27Status::pause(void)
{
    if (_init_timer) { lv_timer_del(_init_timer); _init_timer = nullptr; }
    if (_refresh_timer) { lv_timer_del(_refresh_timer); _refresh_timer = nullptr; }
    return true;
}

bool AppE27Status::back(void) { return notifyCoreClosed(); }

bool AppE27Status::close(void)
{
    _running = false;
    if (_init_timer) { lv_timer_del(_init_timer); _init_timer = nullptr; }
    if (_refresh_timer) { lv_timer_del(_refresh_timer); _refresh_timer = nullptr; }
    return true;
}

void AppE27Status::startInitTask(void)
{
    if (_e27_init_busy || _e27_init_done) {
        return;
    }

    _e27_init_done = false;
    _e27_init_ok = false;
    _e27_init_busy = true;
    if (xTaskCreate(initTask, "e27_init", 4096, this, 5, NULL) != pdPASS) {
        _e27_init_busy = false;
        _e27_init_done = true;
        _e27_init_ok = false;
        ESP_LOGW(TAG, "Failed to create E27 init task");
    }
}

void AppE27Status::startRefreshTask(void)
{
    if (!_running || _refresh_busy || !_e27_init_done || !_e27_init_ok) {
        return;
    }

    _refresh_busy = true;
    if (xTaskCreate(refreshTask, "e27_refresh", 4096, this, 5, NULL) != pdPASS) {
        _refresh_busy = false;
        ESP_LOGW(TAG, "Failed to create E27 refresh task");
    }
}

/* ---- 杈呭姪: 鍒涘缓涓€寮犱俊鎭崱鐗?---- */

static void make_card(lv_obj_t *parent, int y, int cw,
                      const char *label, lv_obj_t **val_out)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_size(card, cw, CARD_H);
    lv_obj_set_pos(card, PAD, y);
    lv_obj_set_style_bg_color(card, C_CARD, 0);
    lv_obj_set_style_radius(card, 8, 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, 10, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    /* 鏍囩 */
    lv_obj_t *lbl = lv_label_create(card);
    lv_label_set_text(lbl, label);
    lv_obj_set_style_text_color(lbl, C_DIM, 0);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_14, 0);
    lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 4, 0);

    /* 鍊?*/
    lv_obj_t *val = lv_label_create(card);
    lv_label_set_text(val, "--");
    lv_obj_set_style_text_color(val, C_WHITE, 0);
    lv_obj_set_style_text_font(val, &lv_font_montserrat_16, 0);
    lv_obj_align(val, LV_ALIGN_RIGHT_MID, -4, 0);

    *val_out = val;
}

/* ---- UI 鏋勫缓 ---- */

void AppE27Status::buildUi(void)
{
    lv_area_t a = getVisualArea();
    int cw = a.x2 - a.x1;
    int ch = a.y2 - a.y1;

    /* 椤堕儴鏍?*/
    _top_bar = lv_obj_create(lv_scr_act());
    lv_obj_set_size(_top_bar, cw, TOP_BAR_H);
    lv_obj_align(_top_bar, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(_top_bar, C_BAR, 0);
    lv_obj_set_style_border_width(_top_bar, 0, 0);
    lv_obj_set_style_radius(_top_bar, 0, 0);
    lv_obj_clear_flag(_top_bar, LV_OBJ_FLAG_SCROLLABLE);

    /* 杩斿洖閿?*/
    lv_obj_t *bb = lv_btn_create(_top_bar);
    lv_obj_set_size(bb, 62, 34);
    lv_obj_align(bb, LV_ALIGN_LEFT_MID, 6, 0);
    lv_obj_set_style_bg_color(bb, lv_color_hex(0x333344), 0);
    lv_obj_set_style_radius(bb, 6, 0);
    lv_obj_add_event_cb(bb, backBtnCb, LV_EVENT_CLICKED, this);
    lv_obj_t *bbl = lv_label_create(bb);
    lv_label_set_text(bbl, LV_SYMBOL_LEFT " Back");
    lv_obj_center(bbl);

    /* 鏍囬 */
    _title_label = lv_label_create(_top_bar);
    lv_label_set_text(_title_label, "E27 4G Status");
    lv_obj_set_style_text_color(_title_label, C_WHITE, 0);
    lv_obj_set_style_text_font(_title_label, &lv_font_montserrat_18, 0);
    lv_obj_center(_title_label);

    /* 鍒锋柊閿?*/
    lv_obj_t *rb = lv_btn_create(_top_bar);
    lv_obj_set_size(rb, 72, 34);
    lv_obj_align(rb, LV_ALIGN_RIGHT_MID, -6, 0);
    lv_obj_set_style_bg_color(rb, C_ACCENT, 0);
    lv_obj_set_style_radius(rb, 6, 0);
    lv_obj_add_event_cb(rb, refreshBtnCb, LV_EVENT_CLICKED, this);
    lv_obj_t *rbl = lv_label_create(rb);
    lv_label_set_text(rbl, LV_SYMBOL_REFRESH " Refresh");
    lv_obj_center(rbl);

    /* 鈹€鈹€ 淇℃伅鍗＄墖鍖?鈹€鈹€ */
    int card_w = cw - PAD * 2;
    int y = TOP_BAR_H + 10;

    make_card(lv_scr_act(), y, card_w, "IMEI",       &_lbl_imei);     y += CARD_H + GAP;
    make_card(lv_scr_act(), y, card_w, "ICCID",      &_lbl_iccid);    y += CARD_H + GAP;
    make_card(lv_scr_act(), y, card_w, "SIM",        &_lbl_sim);      y += CARD_H + GAP;
    make_card(lv_scr_act(), y, card_w, "Signal",     &_lbl_signal);   y += CARD_H + GAP;
    make_card(lv_scr_act(), y, card_w, "Network",    &_lbl_network);  y += CARD_H + GAP;
    make_card(lv_scr_act(), y, card_w, "IP Address", &_lbl_ip);       y += CARD_H + GAP;
    make_card(lv_scr_act(), y, card_w, "Firmware",   &_lbl_version);

    /* 搴曢儴鏁翠綋鐘舵€?*/
    _lbl_e27_status = lv_label_create(lv_scr_act());
    lv_label_set_text(_lbl_e27_status, "Module: initializing...");
    lv_obj_set_style_text_color(_lbl_e27_status, _status_color, 0);
    lv_obj_set_style_text_font(_lbl_e27_status, &lv_font_montserrat_14, 0);
    lv_obj_align(_lbl_e27_status, LV_ALIGN_BOTTOM_MID, 0, -8);

    _init_timer = lv_timer_create(initTimerCb, 100, this);
    _refresh_timer = lv_timer_create(timerCb, 1000, this);
}

/* ---- 鏁版嵁鍒锋柊 ---- */

void AppE27Status::refreshAll(void)
{
    char buf[256];
    char imei[32] = "--";
    char iccid[32] = "--";
    char sim[32] = "Check SIM";
    char signal[64] = "--";
    char network[64] = "--";
    char ip_text[64] = "Not activated";
    char version[64] = "--";
    lv_color_t sim_color = C_ERR;
    lv_color_t signal_color = C_WARN;
    lv_color_t network_color = C_WARN;
    lv_color_t ip_color = C_WARN;
    bool online = false;

    if (e27_evk_is_ready(1000) != ESP_OK) {
        if (_running && esp_lv_adapter_lock(-1) == ESP_OK) {
            lv_label_set_text(_lbl_e27_status, "Module: OFFLINE");
            lv_obj_set_style_text_color(_lbl_e27_status, C_ERR, 0);
            esp_lv_adapter_unlock();
        }
        return;
    }
    online = true;

    if (e27_evk_at_send("AT+GSN", buf, sizeof(buf), E27_AT_TIMEOUT_MS) == ESP_OK) {
        char *p = strstr(buf, "\r\n");
        if (p) {
            p += 2;
            char *e = strstr(p, "\r\n");
            if (e) *e = '\0';
        } else { p = buf; }
        snprintf(imei, sizeof(imei), "%s", p);
    }

    if (e27_evk_at_send("AT+QCCID", buf, sizeof(buf), E27_AT_TIMEOUT_MS) == ESP_OK) {
        char *p = strstr(buf, "+QCCID: ");
        if (p) {
            p += 8;
            char *e = strpbrk(p, "\r\n");
            if (e) *e = '\0';
            snprintf(iccid, sizeof(iccid), "%s", p);
        }
    }

    if (e27_evk_at_send("AT+CPIN?", buf, sizeof(buf), E27_AT_TIMEOUT_MS) == ESP_OK) {
        if (strstr(buf, "READY")) {
            snprintf(sim, sizeof(sim), "Ready");
            sim_color = C_OK;
        } else {
            snprintf(sim, sizeof(sim), "Not Ready");
        }
    }

    if (e27_evk_at_send("AT+CSQ", buf, sizeof(buf), E27_AT_TIMEOUT_MS) == ESP_OK) {
        int rssi = 99, ber = 99;
        char *p = strstr(buf, "+CSQ:");
        if (p) sscanf(p, "+CSQ: %d,%d", &rssi, &ber);
        snprintf(signal, sizeof(signal), "RSSI=%d  BER=%d  (%d dBm)",
                 rssi, ber, (rssi < 99) ? (-113 + rssi * 2) : 0);
        signal_color = (rssi >= 10) ? C_OK : C_WARN;
    }

    if (e27_evk_at_send("AT+CREG?", buf, sizeof(buf), E27_AT_TIMEOUT_MS) == ESP_OK) {
        int n = 0, stat = 0;
        char *p = strstr(buf, "+CREG:");
        if (p) sscanf(p, "+CREG: %d,%d", &n, &stat);
        const char *st_str[] = {"Not Reg", "Reg Home", "Searching", "Denied", "Unknown", "Reg Roaming"};
        snprintf(network, sizeof(network), "%s (stat=%d)",
                 (stat <= 5) ? st_str[stat] : "Unknown", stat);
        network_color = (stat == 1 || stat == 5) ? C_OK : C_WARN;
    }

    if (e27_evk_at_send("AT+QIACT?", buf, sizeof(buf), E27_AT_TIMEOUT_MS) == ESP_OK) {
        char *p = strstr(buf, "+QIACT:");
        if (p) {
            int cid, st; char ip[48] = {0};
            if (sscanf(p, "+QIACT: %d,%d,\"%47[^\"]\"", &cid, &st, ip) >= 3 && st == 1) {
                snprintf(ip_text, sizeof(ip_text), "%s  (PDP %d)", ip, cid);
                ip_color = C_OK;
            }
        }
    }

    if (e27_evk_at_send("AT+GMR", buf, sizeof(buf), E27_AT_TIMEOUT_MS) == ESP_OK) {
        char *p = strstr(buf, "\r\n");
        if (p) {
            p += 2;
            char *e = strstr(p, "\r\n");
            if (e) *e = '\0';
            snprintf(version, sizeof(version), "%s", p);
        }
    }

    if (_running && esp_lv_adapter_lock(-1) == ESP_OK) {
        lv_label_set_text(_lbl_imei, imei);
        lv_label_set_text(_lbl_iccid, iccid);
        lv_label_set_text(_lbl_sim, sim);
        lv_obj_set_style_text_color(_lbl_sim, sim_color, 0);
        lv_label_set_text(_lbl_signal, signal);
        lv_obj_set_style_text_color(_lbl_signal, signal_color, 0);
        lv_label_set_text(_lbl_network, network);
        lv_obj_set_style_text_color(_lbl_network, network_color, 0);
        lv_label_set_text(_lbl_ip, ip_text);
        lv_obj_set_style_text_color(_lbl_ip, ip_color, 0);
        lv_label_set_text(_lbl_version, version);
        lv_label_set_text(_lbl_e27_status, online ? "Module: ONLINE" : "Module: OFFLINE");
        lv_obj_set_style_text_color(_lbl_e27_status, online ? C_OK : C_ERR, 0);
        esp_lv_adapter_unlock();
    }
}

/* ---- 回调 ---- */
void AppE27Status::backBtnCb(lv_event_t *e)
{
    AppE27Status *app = (AppE27Status *)lv_event_get_user_data(e);
    if (app) app->notifyCoreClosed();
}

void AppE27Status::refreshBtnCb(lv_event_t *e)
{
    AppE27Status *app = (AppE27Status *)lv_event_get_user_data(e);
    if (!app) return;
    if (!app->_e27_init_done || !app->_e27_init_ok) {
        lv_label_set_text(app->_lbl_e27_status, "Module: initializing...");
        lv_obj_set_style_text_color(app->_lbl_e27_status, C_ACCENT, 0);
        return;
    }
    lv_label_set_text(app->_lbl_e27_status, "Module: refreshing...");
    lv_obj_set_style_text_color(app->_lbl_e27_status, C_ACCENT, 0);
    app->startRefreshTask();
}

void AppE27Status::initTimerCb(lv_timer_t *t)
{
    AppE27Status *app = (AppE27Status *)t->user_data;
    if (!app || !app->_running) return;

    if (!app->_e27_initialized && !app->_e27_init_busy && !app->_e27_init_done) {
        app->_e27_initialized = true;
        app->startInitTask();
        return;
    }

    lv_label_set_text(app->_lbl_e27_status, "Module: initializing...");
    lv_obj_set_style_text_color(app->_lbl_e27_status, C_ACCENT, 0);

    if (!app->_e27_init_done) {
        return;
    }

    app->_init_timer = nullptr;
    lv_timer_del(t);

    if (!app->_e27_init_ok) {
        lv_label_set_text(app->_lbl_e27_status, "Module: init failed");
        lv_obj_set_style_text_color(app->_lbl_e27_status, C_ERR, 0);
        return;
    }

    app->startRefreshTask();
    if (app->_refresh_timer) {
        lv_timer_set_period(app->_refresh_timer, 5000);
    }
}

void AppE27Status::initTask(void *arg)
{
    AppE27Status *app = (AppE27Status *)arg;
    esp_err_t ret = e27_evk_init();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "E27 init failed: %s", esp_err_to_name(ret));
    }

    app->_e27_init_ok = (ret == ESP_OK);
    app->_e27_init_busy = false;
    app->_e27_init_done = true;
    vTaskDelete(NULL);
}

void AppE27Status::refreshTask(void *arg)
{
    AppE27Status *app = (AppE27Status *)arg;
    if (app && app->_running) {
        app->refreshAll();
    }
    if (app) {
        app->_refresh_busy = false;
    }
    vTaskDelete(NULL);
}

void AppE27Status::timerCb(lv_timer_t *t)
{
    AppE27Status *app = (AppE27Status *)t->user_data;
    if (!app || !app->_running) return;

    if (!app->_e27_init_done) {
        return;
    }

    if (!app->_e27_init_ok) {
        lv_label_set_text(app->_lbl_e27_status, "Module: init failed");
        lv_obj_set_style_text_color(app->_lbl_e27_status, C_ERR, 0);
        return;
    }

    app->startRefreshTask();
    lv_timer_set_period(t, 5000);
}

/* ---- run ---- */

bool AppE27Status::run(void)
{
    _running = true;
    buildUi();
    ESP_LOGI(TAG, "E27 Status app started");
    return true;
}
