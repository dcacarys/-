/*
 * AppC6Upgrade — ESP32-C6 firmware upgrade via TF card
 *
 * Shows a simple UI with:
 *   - Firmware file detection status
 *   - "Upgrade" button (scans TF card for .bin and flashes C6)
 *   - Progress bar during OTA
 */

#pragma once

#include "lvgl.h"
#include "esp_brookesia.hpp"

class AppC6Upgrade : public ESP_Brookesia_PhoneApp
{
public:
    AppC6Upgrade();
    ~AppC6Upgrade();

    bool run(void);
    bool back(void);
    bool close(void);

    bool init(void) override;
    bool pause(void) override;
    bool resume(void) override;

private:
    /* --- UI elements --- */
    lv_obj_t *_title_label;
    lv_obj_t *_status_label;
    lv_obj_t *_progress_bar;
    lv_obj_t *_progress_label;
    lv_obj_t *_upgrade_btn;
    lv_obj_t *_upgrade_btn_label;
    lv_obj_t *_scan_btn;
    lv_obj_t *_scan_btn_label;

    /* --- state --- */
    bool      _running;
    lv_timer_t *_poll_timer;
    bool      _is_paused;
    uint16_t  _width;
    uint16_t  _height;

    /* --- helpers --- */
    void updateStatus(const char *msg, lv_color_t color);
    void updateProgress(long sent, long total);
    void setButtonsEnabled(bool en);
    void scanForFirmware(void);
    void startOta(const char *path);

    /* --- callbacks --- */
    static void upgrade_btn_cb(lv_event_t *e);
    static void scan_btn_cb(lv_event_t *e);
    static void poll_timer_cb(lv_timer_t *t);
};
