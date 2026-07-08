/*
 * MemoryMonitor — ESP32-P4 RAM / PSRAM / Flash usage display.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include "lvgl.h"
#include "esp_brookesia.hpp"

class MemoryMonitor : public ESP_Brookesia_PhoneApp {
public:
    MemoryMonitor();
    ~MemoryMonitor();

    bool run(void) override;
    bool back(void) override;
    bool close(void) override;
    bool init(void) override;
    bool pause(void) override;

private:
    lv_obj_t *_top_bar;
    lv_obj_t *_title_label;

    /* Bar widgets */
    lv_obj_t *_bar_int;    /* Internal RAM */
    lv_obj_t *_bar_psram;  /* PSRAM */
    lv_obj_t *_bar_flash;  /* Flash */
    lv_obj_t *_bar_dma;    /* DMA */

    /* Value labels */
    lv_obj_t *_lbl_int;
    lv_obj_t *_lbl_psram;
    lv_obj_t *_lbl_flash;
    lv_obj_t *_lbl_dma;

    /* Title labels */
    lv_obj_t *_ttl_int;
    lv_obj_t *_ttl_psram;
    lv_obj_t *_ttl_flash;
    lv_obj_t *_ttl_dma;

    lv_timer_t *_refresh_timer;

    void buildUi(void);
    void refreshBars(void);

    static void backCb(lv_event_t *e);
    static void refreshTimerCb(lv_timer_t *t);
};
