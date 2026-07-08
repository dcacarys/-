/*
 * AppE27Status — E27 4G 模组状态监控
 *
 * 一键查看 E27-EVK 模组的关键状态:
 *   - IMEI / ICCID
 *   - SIM 卡就绪状态
 *   - 信号强度 (CSQ)
 *   - 网络注册状态 (CREG)
 *   - 本机 IP 地址
 *   - 固件版本
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include "lvgl.h"
#include "esp_brookesia.hpp"

class AppE27Status : public ESP_Brookesia_PhoneApp
{
public:
    AppE27Status();
    ~AppE27Status();

    bool run(void) override;
    bool back(void) override;
    bool close(void) override;
    bool init(void) override;
    bool pause(void) override;

private:
    lv_obj_t *_top_bar;
    lv_obj_t *_title_label;

    /* status rows */
    lv_obj_t *_lbl_imei;
    lv_obj_t *_lbl_iccid;
    lv_obj_t *_lbl_sim;
    lv_obj_t *_lbl_signal;
    lv_obj_t *_lbl_network;
    lv_obj_t *_lbl_ip;
    lv_obj_t *_lbl_version;

    /* overall status */
    lv_obj_t *_lbl_e27_status;
    lv_color_t _status_color;

    lv_timer_t *_init_timer;
    lv_timer_t *_refresh_timer;
    bool        _e27_initialized;
    volatile bool _e27_init_done;
    volatile bool _e27_init_ok;
    volatile bool _e27_init_busy;
    volatile bool _refresh_busy;
    bool        _running;

    void buildUi(void);
    void refreshAll(void);
    void startInitTask(void);
    void startRefreshTask(void);

    static void initTask(void *arg);
    static void refreshTask(void *arg);
    static void backBtnCb(lv_event_t *e);
    static void refreshBtnCb(lv_event_t *e);
    static void initTimerCb(lv_timer_t *t);
    static void timerCb(lv_timer_t *t);
};
