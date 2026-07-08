/*
 * SerialConsole - UART2 monitor and sender for GPIO32/GPIO33.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include "lvgl.h"
#include "esp_brookesia.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

class SerialConsole : public ESP_Brookesia_PhoneApp {
public:
    SerialConsole();
    ~SerialConsole();

    bool init(void) override;
    bool run(void) override;
    bool back(void) override;
    bool close(void) override;
    bool pause(void) override;
    bool resume(void) override;

private:
    lv_obj_t *_top_bar;
    lv_obj_t *_title_label;
    lv_obj_t *_rx_area;
    lv_obj_t *_log_label;
    lv_obj_t *_input;
    lv_obj_t *_show_tx_btn;
    lv_obj_t *_keypad;
    lv_obj_t *_status_label;
    lv_timer_t *_refresh_timer;

    SemaphoreHandle_t _lock;
    TaskHandle_t _rx_task;
    bool _uart_ready;
    bool _running;
    bool _paused;
    bool _show_tx;
    char _log_text[4096];
    size_t _log_len;
    uint32_t _rx_bytes;
    uint32_t _tx_bytes;

    bool setupUart(void);
    void buildUi(void);
    void appendRx(const char *data, size_t len);
    void appendLog(const char *tag, const char *color, const char *data, size_t len);
    void clearRx(void);
    void refreshUi(void);
    void sendText(const char *text, bool append_newline);
    void sendEscapedText(const char *text);

    static void rxTask(void *arg);
    static void backCb(lv_event_t *e);
    static void refreshTimerCb(lv_timer_t *t);
    static void sendCb(lv_event_t *e);
    static void clearCb(lv_event_t *e);
    static void quickSendCb(lv_event_t *e);
    static void showTxToggleCb(lv_event_t *e);
    static void keypadCb(lv_event_t *e);
};
