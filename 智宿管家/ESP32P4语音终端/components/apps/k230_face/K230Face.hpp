/*
 * K230Face - UART2 controller for K230 face recognition.
 *
 * ESP32-P4 side uses GPIO32 as TX and GPIO33 as RX.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include "lvgl.h"
#include "esp_brookesia.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

class K230Face : public ESP_Brookesia_PhoneApp {
public:
    K230Face();
    ~K230Face();

    bool init(void) override;
    bool run(void) override;
    bool back(void) override;
    bool close(void) override;
    bool pause(void) override;
    bool resume(void) override;

private:
    lv_obj_t *_top_bar;
    lv_obj_t *_status_label;
    lv_obj_t *_rx_area;
    lv_obj_t *_log_label;
    lv_obj_t *_name_input;
    lv_obj_t *_keyboard;
    lv_obj_t *_show_tx_btn;
    lv_timer_t *_refresh_timer;

    SemaphoreHandle_t _lock;
    TaskHandle_t _rx_task;
    bool _uart_ready;
    bool _running;
    bool _paused;
    bool _show_tx;
    char _log_text[4096];
    size_t _log_len;
    char _rx_line[128];
    size_t _rx_line_len;
    uint32_t _rx_bytes;
    uint32_t _tx_bytes;
    char _mode[24];
    char _last_result[96];
    char _register_name[32];

    bool setupUart(void);
    void buildUi(void);
    void appendLog(const char *tag, const char *color, const char *data, size_t len);
    void appendRx(const char *data, size_t len);
    void clearLog(void);
    void refreshUi(void);
    void sendCommand(const char *cmd);
    void sendRegisterCommand(void);
    void saveRegisterName(const char *raw);
    void parseRxLine(const char *line, size_t len);

    static void rxTask(void *arg);
    static void backCb(lv_event_t *e);
    static void clearCb(lv_event_t *e);
    static void showTxToggleCb(lv_event_t *e);
    static void commandCb(lv_event_t *e);
    static void registerCb(lv_event_t *e);
    static void nameInputCb(lv_event_t *e);
    static void refreshTimerCb(lv_timer_t *t);
};
