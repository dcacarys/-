/*
 * WiFi Manager - WiFi 连接管理模块
 *
 * 提供 WiFi 扫描、连接、断开、密码持久化等功能的非阻塞 API。
 * 在无 WiFi 硬件的芯片 (如 ESP32P4) 上通过 esp_wifi_remote 转发到 C6。
 *
 * 用法:
 *   wifi_manager_init();                           // 初始化
 *   wifi_manager_scan(on_scan_done);               // 扫描
 *   wifi_manager_connect("ssid", "pwd", on_conn);  // 连接
 *   wifi_manager_get_state();                      // 状态查询
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_wifi_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ── 状态 ── */

typedef enum {
    WIFI_MANAGER_IDLE = 0,         /* 空闲 / 已断开 */
    WIFI_MANAGER_SCANNING,         /* 正在扫描 */
    WIFI_MANAGER_CONNECTING,       /* 正在连接 */
    WIFI_MANAGER_CONNECTED,        /* 已连接, 已获取 IP */
    WIFI_MANAGER_DISCONNECTED,     /* 连接已断开 */
    WIFI_MANAGER_FAILED            /* 连接失败 */
} wifi_manager_state_t;

/* ── 数据结构 ── */

typedef struct {
    char            ssid[33];
    int8_t          rssi;           /* dBm */
    wifi_auth_mode_t authmode;
} wifi_scan_result_t;

/** 扫描完成回调 — 结果按信号强度降序排列 */
typedef void (*wifi_scan_done_cb_t)(wifi_scan_result_t *results, uint16_t count);

/** 状态变化回调 */
typedef void (*wifi_state_change_cb_t)(wifi_manager_state_t state,
                                       const char *ssid);

/* ── 生命周期 ── */

/** 初始化 WiFi 管理器（STA 模式），可多次调用（幂等） */
void wifi_manager_init(void);

/** 获取当前 WiFi 状态 */
wifi_manager_state_t wifi_manager_get_state(void);

/** 获取当前连接的 SSID，未连接时返回 "--" */
const char *wifi_manager_get_ssid(void);

/** 获取当前 RSSI (dBm)，未连接时返回 0 */
int8_t wifi_manager_get_rssi(void);

/* ── 操作 ── */

/** 开始扫描 — 异步，完成后回调 */
void wifi_manager_scan(wifi_scan_done_cb_t callback);

/** 连接到指定 AP — 异步，结果通过 callback 通知 */
void wifi_manager_connect(const char *ssid, const char *password,
                          wifi_state_change_cb_t callback);

/** 断开当前连接 */
void wifi_manager_disconnect(void);

/* ── 密码持久化 (NVS namespace: "wifi_pwd") ── */

/** 保存 SSID 对应的密码到 NVS */
void wifi_manager_save_password(const char *ssid, const char *password);

/** 从 NVS 读取已保存的密码 */
bool wifi_manager_get_saved_password(const char *ssid, char *buf, size_t buflen);

/** 删除已保存的密码 */
void wifi_manager_delete_password(const char *ssid);

#ifdef __cplusplus
}
#endif
