/*
 * AppGPIO — GPIO Control Application implementation
 *
 * UI layout (scrollable list, one row per GPIO pin):
 *   [GPIO N]  [Direction]  [State]  [Function]  [▲High] [▼Low] [Hi-Z] [ⓘ]
 *
 * Reserved pins are greyed out; only the info button remains active.
 * Tapping ⓘ opens a detail overlay with full pin properties.
 *
 * Legend bar is placed at the top, below the title bar.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "AppGPIO.hpp"

#include <stdio.h>
#include <string.h>
#include "esp_log.h"

static const char *TAG = "AppGPIO";

/* ── icon ── */
LV_IMG_DECLARE(img_app_gpio);

/* ── colour palette ── */
#define C_BG        lv_color_hex(0x121218)
#define C_BAR       lv_color_hex(0x1A1A28)
#define C_CARD      lv_color_hex(0x1E1E2C)
#define C_CARD_ALT  lv_color_hex(0x222232)
#define C_ACCENT    lv_color_hex(0x2195F6)
#define C_HIGH      lv_color_hex(0x4CAF50)
#define C_LOW       lv_color_hex(0x607D8B)
#define C_HIZ       lv_color_hex(0xFF9800)
#define C_GREY      lv_color_hex(0x666666)
#define C_DIM       lv_color_hex(0x888888)
#define C_WHITE     lv_color_hex(0xFFFFFF)
#define C_TEXT      lv_color_hex(0xCCCCDD)
#define C_BTN_BG    lv_color_hex(0x2A2A3A)
#define C_OVERLAY   lv_color_hex(0x000000)

/* ── layout constants ── */
static constexpr int ROW_HEIGHT = 56;
static constexpr int TOP_BAR_H  = 50;
static constexpr int LEGEND_H   = 28;  /* thin legend bar */


/* ── constructor / destructor ── */

AppGPIO::AppGPIO()
    : ESP_Brookesia_PhoneApp("GPIO", &img_app_gpio, true)
    , _top_bar(nullptr)
    , _title_label(nullptr)
    , _list(nullptr)
    , _detail_panel(nullptr)
    , _detail_label(nullptr)
    , _detail_pin(0xFF)
    , _refresh_timer(nullptr)
    , _running(false)
    , _paused(false)
    , _display_w(0)
    , _display_h(0)
    , _list_h(0)
{
    memset(_row_containers,  0, sizeof(_row_containers));
    memset(_row_pin_labels,  0, sizeof(_row_pin_labels));
    memset(_row_dir_labels,  0, sizeof(_row_dir_labels));
    memset(_row_state_labels,0, sizeof(_row_state_labels));
    memset(_row_func_labels, 0, sizeof(_row_func_labels));
    memset(_row_high_btns,   0, sizeof(_row_high_btns));
    memset(_row_low_btns,    0, sizeof(_row_low_btns));
    memset(_row_hiz_btns,    0, sizeof(_row_hiz_btns));
    memset(_row_info_btns,   0, sizeof(_row_info_btns));
}

AppGPIO::~AppGPIO() {}

/* ── lifecycle ── */

bool AppGPIO::init(void)
{
    gpio_util_init();
    return true;
}

bool AppGPIO::pause(void)
{
    _paused = true;
    if (_refresh_timer) {
        lv_timer_del(_refresh_timer);
        _refresh_timer = nullptr;
    }
    return true;
}

bool AppGPIO::resume(void)
{
    _paused = false;
    if (_running && !_refresh_timer) {
        _refresh_timer = lv_timer_create(refreshTimerCb, 500, this);
    }
    return true;
}

bool AppGPIO::back(void)
{
    hideDetail();
    return notifyCoreClosed();
}

bool AppGPIO::close(void)
{
    _running = false;
    if (_refresh_timer) {
        lv_timer_del(_refresh_timer);
        _refresh_timer = nullptr;
    }
    hideDetail();
    return true;
}

/* ── refresh single row ── */

void AppGPIO::refreshRow(uint8_t pin)
{
    if (pin > GPIO_UTIL_MAX_PIN) return;

    gpio_util_pin_info_t info;
    gpio_util_get_pin_info(pin, &info);

    if (_row_dir_labels[pin])
        lv_label_set_text(_row_dir_labels[pin],
                          gpio_util_dir_to_str(info.direction));

    if (_row_state_labels[pin]) {
        lv_label_set_text(_row_state_labels[pin],
                          gpio_util_state_to_str(info.state));
        lv_color_t sc = C_DIM;
        switch (info.state) {
        case GPIO_PIN_STATE_HIGH:  sc = C_HIGH; break;
        case GPIO_PIN_STATE_LOW:   sc = C_LOW;  break;
        case GPIO_PIN_STATE_HIGHZ: sc = C_HIZ;  break;
        default: break;
        }
        lv_obj_set_style_text_color(_row_state_labels[pin], sc, 0);
    }

    /* update button styles based on current state */
    if (_row_high_btns[pin]) {
        lv_obj_set_style_bg_color(_row_high_btns[pin],
            (info.state == GPIO_PIN_STATE_HIGH) ? C_HIGH : C_BTN_BG, 0);
    }
    if (_row_low_btns[pin]) {
        lv_obj_set_style_bg_color(_row_low_btns[pin],
            (info.state == GPIO_PIN_STATE_LOW) ? C_LOW : C_BTN_BG, 0);
    }
    if (_row_hiz_btns[pin]) {
        lv_obj_set_style_bg_color(_row_hiz_btns[pin],
            (info.state == GPIO_PIN_STATE_HIGHZ) ? C_HIZ : C_BTN_BG, 0);
    }

    /* reserved pin special handling */
    if (info.is_reserved && _row_func_labels[pin])
        lv_label_set_text(_row_func_labels[pin], info.function);
}

/* ── refresh all rows ── */

void AppGPIO::refreshAllRows(void)
{
    for (int i = GPIO_UTIL_MIN_PIN; i <= GPIO_UTIL_MAX_PIN; i++) {
        if (_row_containers[i]) refreshRow((uint8_t)i);
    }
}

/* ── detail panel ── */

void AppGPIO::showDetail(uint8_t pin)
{
    hideDetail();
    _detail_pin = pin;

    gpio_util_pin_info_t info;
    gpio_util_get_pin_info(pin, &info);

    /* overlay background */
    _detail_panel = lv_obj_create(lv_scr_act());
    lv_obj_set_size(_detail_panel, _display_w, _display_h);
    lv_obj_set_pos(_detail_panel, 0, 0);
    lv_obj_set_style_bg_color(_detail_panel, C_OVERLAY, 0);
    lv_obj_set_style_bg_opa(_detail_panel, 180, 0);
    lv_obj_set_style_border_width(_detail_panel, 0, 0);
    lv_obj_set_style_radius(_detail_panel, 0, 0);
    lv_obj_add_event_cb(_detail_panel, detailCloseCb, LV_EVENT_CLICKED, this);

    /* detail card */
    lv_obj_t *card = lv_obj_create(_detail_panel);
    lv_obj_set_size(card, 380, 320);
    lv_obj_center(card);
    lv_obj_set_style_bg_color(card, C_CARD, 0);
    lv_obj_set_style_bg_opa(card, 255, 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, C_ACCENT, 0);
    lv_obj_set_style_shadow_width(card, 20, 0);
    lv_obj_set_style_shadow_opa(card, 80, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    /* title */
    lv_obj_t *title = lv_label_create(card);
    char buf[48];
    snprintf(buf, sizeof(buf), "GPIO %u  %s",
             pin, info.is_reserved ? "(Reserved)" : "");
    lv_label_set_text(title, buf);
    lv_obj_set_style_text_color(title, C_WHITE, 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_16, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 16);

    /* detail text */
    char detail[512];
    snprintf(detail, sizeof(detail),
             "Direction:     %s\n"
             "State:         %s\n"
             "Function:      %s\n"
             "Pull Mode:     %s\n"
             "Drive Strength: %d\n"
             "Pin Number:    %u\n"
             "Status:        %s",
             gpio_util_dir_to_str(info.direction),
             gpio_util_state_to_str(info.state),
             info.function,
             gpio_util_pull_to_str(info.pull_mode),
             info.drive_strength,
             info.pin_num,
             info.is_reserved ? "In Use (cannot modify)" : "Free (can configure)");

    _detail_label = lv_label_create(card);
    lv_label_set_text(_detail_label, detail);
    lv_obj_set_style_text_color(_detail_label, C_TEXT, 0);
    lv_obj_set_style_text_font(_detail_label, &lv_font_montserrat_14, 0);
    lv_obj_set_width(_detail_label, 340);
    lv_obj_align(_detail_label, LV_ALIGN_TOP_MID, 0, 52);

    /* close button */
    lv_obj_t *close_btn = lv_btn_create(card);
    lv_obj_set_size(close_btn, 100, 36);
    lv_obj_align(close_btn, LV_ALIGN_BOTTOM_MID, 0, -20);
    lv_obj_set_style_bg_color(close_btn, C_ACCENT, 0);
    lv_obj_set_style_radius(close_btn, 8, 0);
    lv_obj_add_event_cb(close_btn, detailCloseCb, LV_EVENT_CLICKED, this);
    lv_obj_t *close_lbl = lv_label_create(close_btn);
    lv_label_set_text(close_lbl, "Close");
    lv_obj_set_style_text_color(close_lbl, C_WHITE, 0);
    lv_obj_center(close_lbl);
}

void AppGPIO::hideDetail(void)
{
    if (_detail_panel) {
        lv_obj_del(_detail_panel);
        _detail_panel = nullptr;
    }
    _detail_label = nullptr;
    _detail_pin   = 0xFF;
}

/* ── build single pin row ── */
/* Layout: GPIO(74) | Dir(74) | State(60) | Function(flex) | ▲(50) ▼(50) Z(50) ⓘ(44)
 * Reserved pins: show only ⓘ button */

void AppGPIO::buildPinRow(uint8_t pin, int y_offset)
{
    gpio_util_pin_info_t info;
    gpio_util_get_pin_info(pin, &info);

    const int row_w = _display_w - 24;  /* 12px margin each side */
    const int x0    = 12;
    const int rh    = ROW_HEIGHT - 4;   /* 4px gap between rows */

    /* container */
    lv_obj_t *row = lv_obj_create(_list);
    lv_obj_set_size(row, row_w, rh);
    lv_obj_set_pos(row, x0, y_offset);
    lv_obj_set_style_bg_color(row, (pin % 2) ? C_CARD_ALT : C_CARD, 0);
    lv_obj_set_style_radius(row, 6, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    _row_containers[pin] = row;

    const int gpio_w = 74, dir_w = 74, state_w = 60;
    const int btn_w = 50, info_w = 44, gap = 4;
    int cx = 8;

    /* ── GPIO label ── */
    lv_obj_t *pl = lv_label_create(row);
    {
        char buf[16];
        snprintf(buf, sizeof(buf), "GPIO %u", pin);
        lv_label_set_text(pl, buf);
        lv_obj_set_style_text_color(pl, info.is_reserved ? C_GREY : C_WHITE, 0);
        lv_obj_set_style_text_font(pl, &lv_font_montserrat_14, 0);
        lv_obj_set_pos(pl, cx, 16);
        _row_pin_labels[pin] = pl;
    }
    cx += gpio_w + gap;

    /* ── direction label ── */
    lv_obj_t *dl = lv_label_create(row);
    {
        lv_label_set_text(dl, gpio_util_dir_to_str(info.direction));
        lv_obj_set_style_text_color(dl, info.is_reserved ? C_GREY : C_TEXT, 0);
        lv_obj_set_style_text_font(dl, &lv_font_montserrat_14, 0);
        lv_obj_set_pos(dl, cx, 16);
        _row_dir_labels[pin] = dl;
    }
    cx += dir_w + gap;

    /* ── state label ── */
    lv_obj_t *sl = lv_label_create(row);
    {
        lv_label_set_text(sl, gpio_util_state_to_str(info.state));
        lv_color_t sc = C_DIM;
        switch (info.state) {
        case GPIO_PIN_STATE_HIGH:  sc = C_HIGH; break;
        case GPIO_PIN_STATE_LOW:   sc = C_LOW;  break;
        case GPIO_PIN_STATE_HIGHZ: sc = C_HIZ;  break;
        default: break;
        }
        lv_obj_set_style_text_color(sl, sc, 0);
        lv_obj_set_style_text_font(sl, &lv_font_montserrat_14, 0);
        lv_obj_set_pos(sl, cx, 16);
        _row_state_labels[pin] = sl;
    }
    cx += state_w + gap;

    /* ── function label (flexible width) ── */
    lv_obj_t *fl = lv_label_create(row);
    {
        lv_label_set_text(fl, info.function);
        lv_obj_set_style_text_color(fl, info.is_reserved ? C_GREY : C_DIM, 0);
        lv_obj_set_style_text_font(fl, &lv_font_montserrat_14, 0);
        lv_obj_set_pos(fl, cx, 16);
        _row_func_labels[pin] = fl;
    }

    /* ── action buttons (right-aligned) ── */

    if (info.is_reserved) {
        /* Reserved pins: only ⓘ button */
        _row_high_btns[pin] = nullptr;
        _row_low_btns[pin]  = nullptr;
        _row_hiz_btns[pin]  = nullptr;

        int bx = row_w - info_w - 4;
        lv_obj_t *ibtn = lv_btn_create(row);
        lv_obj_set_size(ibtn, info_w, 30);
        lv_obj_set_pos(ibtn, bx, 11);
        lv_obj_set_style_bg_color(ibtn, C_ACCENT, 0);
        lv_obj_set_style_radius(ibtn, 5, 0);
        lv_obj_set_style_border_width(ibtn, 0, 0);
        lv_obj_add_event_cb(ibtn, pinInfoCb, LV_EVENT_CLICKED, this);
        lv_obj_set_user_data(ibtn, (void *)(uintptr_t)pin);
        {
            lv_obj_t *lbl = lv_label_create(ibtn);
            lv_label_set_text(lbl, LV_SYMBOL_SETTINGS);
            lv_obj_set_style_text_color(lbl, C_WHITE, 0);
            lv_obj_center(lbl);
        }
        _row_info_btns[pin] = ibtn;
        return;
    }

    /* Free pins: ▲ ▼ Z ⓘ buttons */
    int bx = row_w - (3 * btn_w + info_w + 4 * gap) - 4;

    /* High button */
    lv_obj_t *hbtn = lv_btn_create(row);
    lv_obj_set_size(hbtn, btn_w, 30);
    lv_obj_set_pos(hbtn, bx, 11);
    lv_obj_set_style_bg_color(hbtn,
        (info.state == GPIO_PIN_STATE_HIGH) ? C_HIGH : C_BTN_BG, 0);
    lv_obj_set_style_radius(hbtn, 5, 0);
    lv_obj_set_style_border_width(hbtn, 0, 0);
    lv_obj_add_event_cb(hbtn, pinHighCb, LV_EVENT_CLICKED, this);
    lv_obj_set_user_data(hbtn, (void *)(uintptr_t)pin);
    {
        lv_obj_t *lbl = lv_label_create(hbtn);
        lv_label_set_text(lbl, LV_SYMBOL_UP);
        lv_obj_set_style_text_color(lbl, C_WHITE, 0);
        lv_obj_center(lbl);
    }
    _row_high_btns[pin] = hbtn;
    bx += btn_w + gap;

    /* Low button */
    lv_obj_t *lbtn = lv_btn_create(row);
    lv_obj_set_size(lbtn, btn_w, 30);
    lv_obj_set_pos(lbtn, bx, 11);
    lv_obj_set_style_bg_color(lbtn,
        (info.state == GPIO_PIN_STATE_LOW) ? C_LOW : C_BTN_BG, 0);
    lv_obj_set_style_radius(lbtn, 5, 0);
    lv_obj_set_style_border_width(lbtn, 0, 0);
    lv_obj_add_event_cb(lbtn, pinLowCb, LV_EVENT_CLICKED, this);
    lv_obj_set_user_data(lbtn, (void *)(uintptr_t)pin);
    {
        lv_obj_t *lbl = lv_label_create(lbtn);
        lv_label_set_text(lbl, LV_SYMBOL_DOWN);
        lv_obj_set_style_text_color(lbl, C_WHITE, 0);
        lv_obj_center(lbl);
    }
    _row_low_btns[pin] = lbtn;
    bx += btn_w + gap;

    /* Hi-Z button */
    lv_obj_t *zbtn = lv_btn_create(row);
    lv_obj_set_size(zbtn, btn_w, 30);
    lv_obj_set_pos(zbtn, bx, 11);
    lv_obj_set_style_bg_color(zbtn,
        (info.state == GPIO_PIN_STATE_HIGHZ) ? C_HIZ : C_BTN_BG, 0);
    lv_obj_set_style_radius(zbtn, 5, 0);
    lv_obj_set_style_border_width(zbtn, 0, 0);
    lv_obj_add_event_cb(zbtn, pinHiZCb, LV_EVENT_CLICKED, this);
    lv_obj_set_user_data(zbtn, (void *)(uintptr_t)pin);
    {
        lv_obj_t *lbl = lv_label_create(zbtn);
        lv_label_set_text(lbl, "Z");
        lv_obj_set_style_text_color(lbl, C_WHITE, 0);
        lv_obj_center(lbl);
    }
    _row_hiz_btns[pin] = zbtn;
    bx += btn_w + gap;

    /* Info button */
    lv_obj_t *ibtn = lv_btn_create(row);
    lv_obj_set_size(ibtn, info_w, 30);
    lv_obj_set_pos(ibtn, bx, 11);
    lv_obj_set_style_bg_color(ibtn, C_ACCENT, 0);
    lv_obj_set_style_radius(ibtn, 5, 0);
    lv_obj_set_style_border_width(ibtn, 0, 0);
    lv_obj_add_event_cb(ibtn, pinInfoCb, LV_EVENT_CLICKED, this);
    lv_obj_set_user_data(ibtn, (void *)(uintptr_t)pin);
    {
        lv_obj_t *lbl = lv_label_create(ibtn);
        lv_label_set_text(lbl, LV_SYMBOL_SETTINGS);
        lv_obj_set_style_text_color(lbl, C_WHITE, 0);
        lv_obj_center(lbl);
    }
    _row_info_btns[pin] = ibtn;
}

/* ── build full UI ── */

void AppGPIO::buildUi(void)
{
    lv_area_t area = getVisualArea();
    _display_w = area.x2 - area.x1;
    _display_h = area.y2 - area.y1;

    /* ── top bar ── */
    _top_bar = lv_obj_create(lv_scr_act());
    lv_obj_set_size(_top_bar, _display_w, TOP_BAR_H);
    lv_obj_align(_top_bar, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(_top_bar, C_BAR, 0);
    lv_obj_set_style_border_width(_top_bar, 0, 0);
    lv_obj_set_style_radius(_top_bar, 0, 0);
    lv_obj_clear_flag(_top_bar, LV_OBJ_FLAG_SCROLLABLE);

    /* back button */
    lv_obj_t *bb = lv_btn_create(_top_bar);
    lv_obj_set_size(bb, 62, 34);
    lv_obj_align(bb, LV_ALIGN_LEFT_MID, 6, 0);
    lv_obj_set_style_bg_color(bb, lv_color_hex(0x333344), 0);
    lv_obj_set_style_radius(bb, 6, 0);
    lv_obj_add_event_cb(bb, backBtnCb, LV_EVENT_CLICKED, this);
    lv_obj_t *bbl = lv_label_create(bb);
    lv_label_set_text(bbl, LV_SYMBOL_LEFT " Back");
    lv_obj_set_style_text_font(bbl, &lv_font_montserrat_14, 0);
    lv_obj_center(bbl);

    /* title */
    _title_label = lv_label_create(_top_bar);
    lv_label_set_text(_title_label, "GPIO Control");
    lv_obj_set_style_text_color(_title_label, C_WHITE, 0);
    lv_obj_set_style_text_font(_title_label, &lv_font_montserrat_18, 0);
    lv_obj_center(_title_label);

    /* ── legend bar (below top bar) ── */
    lv_obj_t *legend = lv_obj_create(lv_scr_act());
    lv_obj_set_size(legend, _display_w, LEGEND_H);
    lv_obj_set_pos(legend, 0, TOP_BAR_H);
    lv_obj_set_style_bg_color(legend, C_BAR, 0);
    lv_obj_set_style_border_width(legend, 0, 0);
    lv_obj_set_style_radius(legend, 0, 0);
    lv_obj_clear_flag(legend, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *leg = lv_label_create(legend);
    lv_label_set_text(leg,
        LV_SYMBOL_UP " High   " LV_SYMBOL_DOWN " Low   Z Hi-Z   "
        LV_SYMBOL_SETTINGS " Info   Grey Reserved");
    lv_obj_set_style_text_color(leg, C_DIM, 0);
    lv_obj_set_style_text_font(leg, &lv_font_montserrat_12, 0);
    lv_obj_center(leg);

    /* ── scrollable list area (below legend to bottom of screen) ── */
    int list_offset_y = TOP_BAR_H + LEGEND_H;
    _list_h = _display_h - list_offset_y;
    _list = lv_obj_create(lv_scr_act());
    lv_obj_set_size(_list, _display_w, _list_h);
    lv_obj_set_pos(_list, 0, list_offset_y);
    lv_obj_set_style_bg_color(_list, C_BG, 0);
    lv_obj_set_style_border_width(_list, 0, 0);
    lv_obj_set_style_radius(_list, 0, 0);
    lv_obj_set_style_pad_all(_list, 0, 0);
    lv_obj_set_scroll_dir(_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(_list, LV_SCROLLBAR_MODE_AUTO);

    /* ── build pin rows ── */
    int total_rows = GPIO_UTIL_MAX_PIN - GPIO_UTIL_MIN_PIN + 1;
    lv_obj_set_content_height(_list, total_rows * ROW_HEIGHT + 8);

    for (int i = GPIO_UTIL_MIN_PIN; i <= GPIO_UTIL_MAX_PIN; i++) {
        int y_off = (i - GPIO_UTIL_MIN_PIN) * ROW_HEIGHT + 4;
        buildPinRow((uint8_t)i, y_off);
    }
}

/* ── run ── */

bool AppGPIO::run(void)
{
    _running = true;
    _paused  = false;

    buildUi();
    _refresh_timer = lv_timer_create(refreshTimerCb, 500, this);

    ESP_LOGI(TAG, "GPIO app started");
    return true;
}

/* ── static callbacks ── */

void AppGPIO::backBtnCb(lv_event_t *e)
{
    AppGPIO *app = (AppGPIO *)lv_event_get_user_data(e);
    if (!app) return;
    app->hideDetail();
    app->notifyCoreClosed();
}

void AppGPIO::refreshTimerCb(lv_timer_t *t)
{
    AppGPIO *app = (AppGPIO *)t->user_data;
    if (!app || app->_paused) return;
    app->refreshAllRows();
}

void AppGPIO::pinHighCb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    lv_obj_t *btn = lv_event_get_target(e);
    uint8_t pin = (uint8_t)(uintptr_t)lv_obj_get_user_data(btn);

    AppGPIO *app = (AppGPIO *)lv_event_get_user_data(e);
    if (!app) return;

    if (gpio_util_is_reserved(pin)) return;

    gpio_util_pin_info_t info;
    gpio_util_get_pin_info(pin, &info);
    if (info.direction != GPIO_PIN_DIR_OUTPUT)
        gpio_util_set_direction(pin, GPIO_PIN_DIR_OUTPUT);

    gpio_util_set_level(pin, 1);
    app->refreshRow(pin);
    ESP_LOGI(TAG, "GPIO %u -> HIGH", pin);
}

void AppGPIO::pinLowCb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    lv_obj_t *btn = lv_event_get_target(e);
    uint8_t pin = (uint8_t)(uintptr_t)lv_obj_get_user_data(btn);

    AppGPIO *app = (AppGPIO *)lv_event_get_user_data(e);
    if (!app) return;

    if (gpio_util_is_reserved(pin)) return;

    gpio_util_pin_info_t info;
    gpio_util_get_pin_info(pin, &info);
    if (info.direction != GPIO_PIN_DIR_OUTPUT)
        gpio_util_set_direction(pin, GPIO_PIN_DIR_OUTPUT);

    gpio_util_set_level(pin, 0);
    app->refreshRow(pin);
    ESP_LOGI(TAG, "GPIO %u -> LOW", pin);
}

void AppGPIO::pinHiZCb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    lv_obj_t *btn = lv_event_get_target(e);
    uint8_t pin = (uint8_t)(uintptr_t)lv_obj_get_user_data(btn);

    AppGPIO *app = (AppGPIO *)lv_event_get_user_data(e);
    if (!app) return;

    if (gpio_util_is_reserved(pin)) return;

    gpio_util_set_highz(pin);
    app->refreshRow(pin);
    ESP_LOGI(TAG, "GPIO %u -> Hi-Z", pin);
}

void AppGPIO::pinInfoCb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    lv_obj_t *btn = lv_event_get_target(e);
    uint8_t pin = (uint8_t)(uintptr_t)lv_obj_get_user_data(btn);

    AppGPIO *app = (AppGPIO *)lv_event_get_user_data(e);
    if (!app) return;

    app->showDetail(pin);
}

void AppGPIO::detailCloseCb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;

    AppGPIO *app = (AppGPIO *)lv_event_get_user_data(e);
    if (!app) return;

    app->hideDetail();
}
