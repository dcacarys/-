/*
 * AppGPIO — GPIO Control Application (Brookesia Phone App)
 *
 * Provides an interactive UI for GPIO pin management:
 *   - View all GPIO pins with direction, state, and function
 *   - Set output pins to High / Low / Hi-Z
 *   - Reserved (in-use) pins are greyed out
 *   - Tap a pin row info button to see detailed properties
 *
 * Legend is shown at the top, below the title bar.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "lvgl.h"
#include "esp_brookesia.hpp"

#include "GPIO.h"

class AppGPIO : public ESP_Brookesia_PhoneApp
{
public:
    AppGPIO();
    ~AppGPIO();

    bool run(void) override;
    bool back(void) override;
    bool close(void) override;

    bool init(void) override;
    bool pause(void) override;
    bool resume(void) override;

private:
    /* ── UI elements ── */
    lv_obj_t *_top_bar;
    lv_obj_t *_title_label;
    lv_obj_t *_list;               /* scrollable container for pin rows */

    /* ── per-pin row widgets (dynamic) ── */
    lv_obj_t *_row_containers[GPIO_UTIL_MAX_PIN + 1];
    lv_obj_t *_row_pin_labels[GPIO_UTIL_MAX_PIN + 1];
    lv_obj_t *_row_dir_labels[GPIO_UTIL_MAX_PIN + 1];
    lv_obj_t *_row_state_labels[GPIO_UTIL_MAX_PIN + 1];
    lv_obj_t *_row_func_labels[GPIO_UTIL_MAX_PIN + 1];
    lv_obj_t *_row_high_btns[GPIO_UTIL_MAX_PIN + 1];
    lv_obj_t *_row_low_btns[GPIO_UTIL_MAX_PIN + 1];
    lv_obj_t *_row_hiz_btns[GPIO_UTIL_MAX_PIN + 1];
    lv_obj_t *_row_info_btns[GPIO_UTIL_MAX_PIN + 1];

    /* ── property detail panel ── */
    lv_obj_t *_detail_panel;
    lv_obj_t *_detail_label;
    uint8_t   _detail_pin;

    /* ── state ── */
    lv_timer_t *_refresh_timer;
    bool        _running;
    bool        _paused;
    int         _display_w;
    int         _display_h;
    int         _list_h;

    /* ── helpers ── */
    void  buildUi(void);
    void  buildPinRow(uint8_t pin, int y_offset);
    void  refreshAllRows(void);
    void  refreshRow(uint8_t pin);
    void  showDetail(uint8_t pin);
    void  hideDetail(void);

    /* ── static callbacks ── */
    static void backBtnCb(lv_event_t *e);
    static void refreshTimerCb(lv_timer_t *t);
    static void pinHighCb(lv_event_t *e);
    static void pinLowCb(lv_event_t *e);
    static void pinHiZCb(lv_event_t *e);
    static void pinInfoCb(lv_event_t *e);
    static void detailCloseCb(lv_event_t *e);
};
