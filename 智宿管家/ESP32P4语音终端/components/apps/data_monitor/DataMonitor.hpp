/*
 * DataMonitor - OneNET IoT 数据监控
 *
 * HTTP 获取设备属性，以卡片 UI 展示温度/湿度/CO/NFC/指纹/红外
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <string>
#include <vector>
#include "lvgl.h"
#include "esp_brookesia.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

/* ── 网络模式 ── */
enum DataMode { MODE_WIFI = 0, MODE_E27_4G = 1 };

class DataMonitor : public ESP_Brookesia_PhoneApp {
public:
    static constexpr int DEVICE_COUNT = 2;

    // ── 设备数据 ──
    struct DevData {
        char temp[16], humi[16], data[24], nfc[16], finger[16], voice[24];
        char upd_time[24];
    };

    DataMonitor();
    ~DataMonitor();

    bool run(void) override;
    bool back(void) override;
    bool close(void) override;
    bool init(void) override;
    bool pause(void) override;

private:
    DevData _data[DEVICE_COUNT];
    char    _status[48];
    lv_color_t _status_color;

    // ── 状态锁 ──
    SemaphoreHandle_t _lock;
    bool _fetching;
    bool _posting;
    uint32_t _last_post_tick;

    // ── LVGL 定时器 ──
    lv_timer_t *_ui_timer;
    lv_timer_t *_fetch_timer;
    lv_timer_t *_retry_timer;  /* WiFi 就绪后自动重试 */

    // ── 页面切换 ──
    bool _show_memory;           /* false=IOT数据, true=内存信息 */
    bool _show_command;

    // ── UI 控件 ──
    lv_obj_t *_top_bar;
    lv_obj_t *_title_label;
    lv_obj_t *_content_area;
    lv_obj_t *_card_vals[6];     /* IOT 卡片数值标签 (复用为 mem 标签) */
    lv_obj_t *_card_titles[6];   /* IOT 卡片标题标签 (复用为 mem 标签) */
    lv_obj_t *_card_objects[6];  /* 卡片容器对象 */
    lv_obj_t *_time_lbl;
    lv_obj_t *_status_lbl;
    lv_obj_t *_mem_btn;          /* 内存信息切换按钮 */
    lv_obj_t *_mode_btn;         /* 网络模式切换按钮 */
    lv_obj_t *_cmd_btn;

    // ── 网络模式 ──
    DataMode    _mode;           /* MODE_WIFI 或 MODE_E27_4G */

    // ── 布局参数 (由 visual area 计算) ──
    int _cw, _ch;
    int _card_w, _card_h;
    int _top_bar_h;

    // ── 内部方法 ──
    void buildUi(void);
    void switchToIotView(void);
    void switchToMemView(void);
    void switchToCommandView(void);
    void refreshCardLabels(void);
    void refreshMemLabels(void);
    void refreshCommandLabels(void);
    void setStatus(const char *text, lv_color_t color);
    void doFetch(void);
    void doPostCommand(int cmd_index);
    void switchMode(DataMode new_mode);        /* 切换网络模式 */
    const char *modeLabel(void);               /* "WiFi" / "4G" */
    lv_color_t modeColor(void);                /* 按钮颜色 */

    // ── 静态回调 ──
    static void backBtnCb(lv_event_t *e);
    static void refreshBtnCb(lv_event_t *e);
    static void memBtnCb(lv_event_t *e);
    static void modeBtnCb(lv_event_t *e);
    static void cmdBtnCb(lv_event_t *e);
    static void cardBtnCb(lv_event_t *e);
    static void uiTimerCb(lv_timer_t *t);
    static void fetchTimerCb(lv_timer_t *t);
    static void retryTimerCb(lv_timer_t *t);
    static void httpTask(void *arg);
    static void e27HttpTask(void *arg);       /* E27 4G HTTP 任务 */
    static void postCommandTask(void *arg);
};
