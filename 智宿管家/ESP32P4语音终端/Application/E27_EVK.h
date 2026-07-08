/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief E27-EVK 4G 模组驱动 — 精简接口
 *
 * E27-EVK 是塔石物联网 (Tastek) 基于 E27 4G LTE Cat.1 模组的评估板。
 * 通过 UART AT 指令与 ESP32-P4 通信, 实现蜂窝网络接入。
 *
 * 硬件接线:
 *
 *   ESP32-P4         方向        E27-EVK 排针         说明
 *   ─────────────────────────────────────────────────────────────
 *   GPIO20 (TX)      ──>   Pin22 MAIN_RXD     主串口接收
 *   GPIO21 (RX)      <──   Pin21 MAIN_TXD     主串口发送
 *   GPIO22            ⟩    Pin1  PWRKEY       开机控制 (低有效)
 *   GPIO23            ⟩    Pin3  RESET        复位控制 (低有效)
 *   GND              ───   Pin2/17/20 GND     共地
 *
 *   电平说明:
 *   - MAIN_TXD/MAIN_RXD 支持 1V8/3V3/5V 外部 TTL, 可直连 P4 的 3.3V
 *   - PWRKEY/RESET 默认 1V8 电压阈, 需串 1kΩ 电阻或用 MOS 管做电平匹配
 */

#pragma once

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/*====================================================================
 *  ESP32-P4 连接 GPIO (按实际接线修改)
 *
 *  下列默认值使用 P4 Function EV Board 空闲引脚.
 *  冲突提示: GPIO 17/18 被 SD2 占用, GPIO 6/7/8 被 I2C/C6 占用.
 *  如用其他引脚, 在包含本头文件前 #define 覆盖即可.
 *====================================================================*/
#ifndef CONFIG_E27_MAIN_UART_NUM
#define CONFIG_E27_MAIN_UART_NUM          UART_NUM_1
#endif

#ifndef CONFIG_E27_MAIN_UART_TX
#define CONFIG_E27_MAIN_UART_TX           GPIO_NUM_20     /* P4 TX -> E27 MAIN_RXD */
#endif

#ifndef CONFIG_E27_MAIN_UART_RX
#define CONFIG_E27_MAIN_UART_RX           GPIO_NUM_21     /* P4 RX -> E27 MAIN_TXD */
#endif

#ifndef CONFIG_E27_MAIN_UART_RTS
#define CONFIG_E27_MAIN_UART_RTS          GPIO_NUM_NC     /* 可选硬件流控 */
#endif

#ifndef CONFIG_E27_MAIN_UART_CTS
#define CONFIG_E27_MAIN_UART_CTS          GPIO_NUM_NC     /* 可选硬件流控 */
#endif

#ifndef CONFIG_E27_PWRKEY_GPIO
#define CONFIG_E27_PWRKEY_GPIO            GPIO_NUM_22     /* 控制 PWRKEY, 低有效 */
#endif

#ifndef CONFIG_E27_RESET_GPIO
#define CONFIG_E27_RESET_GPIO             GPIO_NUM_23     /* 控制 RESET, 低有效 */
#endif

/*====================================================================
 *  通信参数
 *====================================================================*/
#define E27_UART_BAUDRATE                 115200
#define E27_UART_RX_BUF_SIZE              2048
#define E27_UART_TX_BUF_SIZE              2048

#define E27_AT_TIMEOUT_MS                 5000            /* AT 命令默认超时 */
#define E27_AT_LONG_TIMEOUT_MS            60000           /* 网络操作超时 */
#define E27_AT_CMD_MAX_LEN                512

/*====================================================================
 *  时序参数 (ms)
 *====================================================================*/
#define E27_PWRKEY_ON_MS                  500             /* PWRKEY 拉低开机保持时间 */
#define E27_PWRKEY_OFF_MS                 1500            /* PWRKEY 拉低强制关机保持时间 */
#define E27_RESET_MS                      1000            /* RESET 拉低最短时间 */
#define E27_STABLE_DELAY_MS              3000            /* 上电/复位后稳定等待 */

/*====================================================================
 *  API
 *====================================================================*/

/**
 * @brief E27-EVK 完整初始化
 *
 * GPIO 配置 → UART 初始化 → 开机 → 等待 AT 就绪 → 关闭回显 + 开启详细错误码
 */
esp_err_t e27_evk_init(void);

/**
 * @brief 发送 AT 命令并获取响应 (自动追加 \r\n)
 *
 * @param cmd        AT 命令 (不含 \r\n)
 * @param resp       响应缓冲区
 * @param resp_len   缓冲区大小
 * @param timeout_ms 超时 (ms), 传 0 使用默认 5s
 * @return ESP_OK (返回 OK) / ESP_ERR_TIMEOUT / ESP_FAIL (返回 ERROR)
 */
esp_err_t e27_evk_at_send(const char *cmd, char *resp, size_t resp_len, uint32_t timeout_ms);

/**
 * @brief 检查模组是否响应 AT 命令
 */
esp_err_t e27_evk_is_ready(uint32_t timeout_ms);

/**
 * @brief 模组开机 (拉低 PWRKEY)
 */
esp_err_t e27_evk_power_on(void);

/**
 * @brief 模组关机 (优先 AT+QPOWD, 失败则强制拉低 PWRKEY)
 */
esp_err_t e27_evk_power_off(void);

/**
 * @brief 模组复位 (拉低 RESET)
 */
esp_err_t e27_evk_reset(void);

/**
 * @brief 配置 APN
 *
 * @param context_id PDP 上下文 ID (通常为 1)
 * @param apn        APN 名称, 如 "cmnet"
 * @param user       用户名 (无则传 "")
 * @param pass       密码 (无则传 "")
 * @param auth       认证类型: 0=NONE, 1=PAP, 2=CHAP
 */
esp_err_t e27_evk_config_apn(int context_id, const char *apn,
                              const char *user, const char *pass, int auth);

/**
 * @brief 激活 PDP 获取 IP (AT+QIACT)
 */
esp_err_t e27_evk_pdp_activate(int context_id);

/**
 * @brief 获取已分配的 IP 地址 (AT+QIACT?)
 */
esp_err_t e27_evk_get_ip(char *ip, size_t len);

/*====================================================================
 *  HTTP(S) AT 命令
 *====================================================================*/

/**
 * @brief HTTP 响应缓冲区
 */
typedef struct {
    char *buf;  /* caller must free() */
    int   len;
    int   cap;
} e27_http_resp_t;

/**
 * @brief 初始化 HTTP 参数 (配置 QHTTPCFG contextid=1)
 *
 * 在 PDP 激活后、首次 HTTP 请求前调用一次即可。
 */
esp_err_t e27_evk_http_init(void);

/**
 * @brief 通过 E27 4G 模组发送 HTTP GET 请求
 *
 * AT 命令序列:
 *   AT+QHTTPCFG="contextid",1
 *   AT+QHTTPURL=<url_len>,80 → CONNECT → <url> → OK
 *   AT+QHTTPGET=60 → OK → +QHTTPGET: <err>,<code>,<len>
 *   AT+QHTTPREAD → CONNECT → <body> → OK → +QHTTPREAD: 0
 *
 * @param url           完整 URL (http:// 或 https://)
 * @param authorization 可选 Authorization 头 (如 OneNET token)，传 NULL 跳过
 * @param resp          响应缓冲区 (buf 由函数 malloc，调用者 free)
 * @param timeout_sec   整体超时，0 使用默认 120s
 * @return ESP_OK on success, ESP_FAIL/ESP_ERR_TIMEOUT on error
 */
esp_err_t e27_evk_http_get(const char *url, const char *authorization,
                           e27_http_resp_t *resp, int timeout_sec);

/**
 * @brief 通过 E27 4G 模组发送 HTTP POST JSON 请求
 *
 * @param url           完整 URL
 * @param authorization 可选 Authorization 头
 * @param json_body     JSON 请求体
 * @param resp          响应缓冲区
 * @param timeout_sec   整体超时，0 使用默认 120s
 */
esp_err_t e27_evk_http_post_json(const char *url, const char *authorization,
                                 const char *json_body,
                                 e27_http_resp_t *resp, int timeout_sec);

/**
 * @brief 取消当前 HTTP 请求 (AT+QHTTPSTOP)
 */
esp_err_t e27_evk_http_stop(void);

/**
 * @brief 查询 E27 的网络模式 (AT+QNWINFO)
 *
 * 返回当前接入网络类型，如 "FDD LTE"、"TDD LTE" 等。
 *
 * @param mode_buf 网络模式字符串缓冲区
 * @param len      缓冲区大小 (建议 >= 32)
 */
esp_err_t e27_evk_get_network_mode(char *mode_buf, size_t len);

#ifdef __cplusplus
}
#endif
