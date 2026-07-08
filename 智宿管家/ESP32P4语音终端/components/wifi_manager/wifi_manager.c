/*
 * WiFi Manager - WiFi 连接管理模块实现
 *
 * 基于 ESP-IDF WiFi STA API 的非阻塞 WiFi 管理器。
 * 支持 ESP32 内置 WiFi 和 ESP32P4 + C6 远程 WiFi。
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "wifi_manager.h"

#include <string.h>
#include <stdlib.h>

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"

#include "esp_log.h"

#define TAG "wifi_mgr"

#if defined(CONFIG_ESP_WIFI_ENABLED) || defined(CONFIG_ESP_HOST_WIFI_ENABLED) || defined(CONFIG_ESP_WIFI_REMOTE_ENABLED)

/* ========================================================================
 *  WiFi 硬件可用 - 完整实现
 * ======================================================================== */

#define MAX_SCAN_RESULTS       32

#define WIFI_CONNECTED_BIT     BIT0
#define WIFI_FAIL_BIT          BIT1

/* esp_wifi_remote's injected esp_wifi.h for some IDF 5.5.x setups expects
 * these CONFIG_WIFI_RMT_* macros even when Kconfig did not emit them.
 */
#ifndef CONFIG_WIFI_RMT_STATIC_RX_BUFFER_NUM
#define CONFIG_WIFI_RMT_STATIC_RX_BUFFER_NUM 16
#endif
#ifndef CONFIG_WIFI_RMT_DYNAMIC_RX_BUFFER_NUM
#define CONFIG_WIFI_RMT_DYNAMIC_RX_BUFFER_NUM 64
#endif
#ifndef CONFIG_WIFI_RMT_TX_BUFFER_TYPE
#define CONFIG_WIFI_RMT_TX_BUFFER_TYPE 1
#endif
#ifndef CONFIG_WIFI_RMT_DYNAMIC_RX_MGMT_BUF
#define CONFIG_WIFI_RMT_DYNAMIC_RX_MGMT_BUF 0
#endif
#ifndef CONFIG_WIFI_RMT_ESPNOW_MAX_ENCRYPT_NUM
#define CONFIG_WIFI_RMT_ESPNOW_MAX_ENCRYPT_NUM 7
#endif

#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "nvs_flash.h"

/* ---------- 静态变量 ---------- */

static wifi_manager_state_t   g_state       = WIFI_MANAGER_IDLE;
static wifi_manager_state_t   g_state_before_scan = WIFI_MANAGER_IDLE;
static char                   g_ssid[33]    = {0};
static int8_t                 g_rssi        = 0;
static bool                   g_inited      = false;
static EventGroupHandle_t     g_event_group = NULL;
static esp_netif_t           *g_netif_sta   = NULL;

static wifi_scan_done_cb_t    g_scan_cb     = NULL;
static wifi_state_change_cb_t g_conn_cb     = NULL;

/* ---------- 事件处理 ---------- */

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT) {
        switch (event_id) {

        case WIFI_EVENT_STA_START:
            ESP_LOGI(TAG, "STA 已启动");
            break;

        case WIFI_EVENT_STA_STOP:
            ESP_LOGI(TAG, "STA 已停止");
            break;

        case WIFI_EVENT_STA_DISCONNECTED: {
            wifi_event_sta_disconnected_t *evt =
                (wifi_event_sta_disconnected_t *)event_data;
            ESP_LOGW(TAG, "断开连接, reason=%d", evt->reason);

            if (g_state == WIFI_MANAGER_CONNECTING) {
                g_state = WIFI_MANAGER_FAILED;
                if (g_conn_cb) g_conn_cb(WIFI_MANAGER_FAILED, NULL);
            } else {
                g_state = WIFI_MANAGER_DISCONNECTED;
                g_ssid[0] = '\0';
                g_rssi = 0;
                if (g_conn_cb) g_conn_cb(WIFI_MANAGER_DISCONNECTED, NULL);
            }
            xEventGroupSetBits(g_event_group, WIFI_FAIL_BIT);
            break;
        }

        case WIFI_EVENT_SCAN_DONE: {
            if (g_scan_cb == NULL) break;

            uint16_t ap_count = MAX_SCAN_RESULTS;
            static wifi_ap_record_t ap_records[MAX_SCAN_RESULTS];

            esp_err_t err = esp_wifi_scan_get_ap_records(&ap_count, ap_records);
            ESP_LOGI(TAG, "扫描完成: err=%d, ap_count=%d", err, ap_count);
            if (err != ESP_OK) {
                g_scan_cb(NULL, 0);
                g_scan_cb = NULL;
                g_state = g_state_before_scan;
                return;
            }

            wifi_scan_result_t *results = NULL;
            if (ap_count > 0) {
                results = calloc(ap_count, sizeof(wifi_scan_result_t));
                if (results) {
                    for (uint16_t i = 0; i < ap_count; i++) {
                        strlcpy(results[i].ssid, (char *)ap_records[i].ssid,
                                sizeof(results[i].ssid));
                        results[i].rssi     = ap_records[i].rssi;
                        results[i].authmode = ap_records[i].authmode;
                    }
                }
            }

            g_state = g_state_before_scan;
            wifi_scan_done_cb_t cb = g_scan_cb;
            g_scan_cb = NULL;
            cb(results, ap_count);
            free(results);
            break;
        }

        default:
            break;
        }

    } else if (event_base == IP_EVENT) {
        if (event_id == IP_EVENT_STA_GOT_IP) {
            ip_event_got_ip_t *evt = (ip_event_got_ip_t *)event_data;
            ESP_LOGI(TAG, "获取 IP: " IPSTR, IP2STR(&evt->ip_info.ip));

            wifi_ap_record_t ap_info;
            if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
                strlcpy(g_ssid, (char *)ap_info.ssid, sizeof(g_ssid));
                g_rssi = ap_info.rssi;
            }

            g_state = WIFI_MANAGER_CONNECTED;
            if (g_conn_cb) g_conn_cb(WIFI_MANAGER_CONNECTED, g_ssid);
            xEventGroupSetBits(g_event_group, WIFI_CONNECTED_BIT);
        }
    }
}

/* ---------- 公开 API ---------- */

void wifi_manager_init(void)
{
    if (g_inited) return;
    ESP_LOGI(TAG, "初始化 WiFi 管理器...");

    g_event_group = xEventGroupCreate();

    ESP_ERROR_CHECK(esp_netif_init());

    esp_err_t ret = esp_event_loop_create_default();
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        ESP_ERROR_CHECK(ret);
    }

    g_netif_sta = esp_netif_create_default_wifi_sta();
    assert(g_netif_sta);

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID,
        &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP,
        &wifi_event_handler, NULL, NULL));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    esp_err_t ps_ret = esp_wifi_set_ps(WIFI_PS_NONE);
    if (ps_ret != ESP_OK)
        ESP_LOGW(TAG, "关闭省电模式失败: %s", esp_err_to_name(ps_ret));
    ESP_ERROR_CHECK(esp_wifi_start());

    g_state  = WIFI_MANAGER_IDLE;
    g_inited = true;
    ESP_LOGI(TAG, "WiFi 管理器初始化完成");
}

void wifi_manager_scan(wifi_scan_done_cb_t callback)
{
    if (g_state == WIFI_MANAGER_SCANNING) {
        ESP_LOGW(TAG, "已有扫描在进行中");
        return;
    }

    ESP_LOGI(TAG, "开始扫描...");
    g_state_before_scan = g_state;
    g_state   = WIFI_MANAGER_SCANNING;
    g_scan_cb = callback;

    wifi_country_t country_cfg = {
        .cc = "CN", .schan = 1, .nchan = 13,
        .max_tx_power = 20, .policy = WIFI_COUNTRY_POLICY_AUTO,
    };
    esp_wifi_set_country(&country_cfg);

    wifi_scan_config_t scan_cfg = {
        .ssid = NULL, .bssid = NULL, .channel = 0,
        .show_hidden = true,
        .scan_type = WIFI_SCAN_TYPE_ACTIVE,
        .scan_time.active.min = 120,
        .scan_time.active.max = 400,
    };

    esp_err_t err = esp_wifi_scan_start(&scan_cfg, false);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "扫描启动失败: %d", err);
        g_state   = g_state_before_scan;
        g_scan_cb = NULL;
        if (callback) callback(NULL, 0);
    }
}

void wifi_manager_connect(const char *ssid, const char *password,
                          wifi_state_change_cb_t callback)
{
    if (!ssid || !ssid[0]) {
        ESP_LOGE(TAG, "SSID 为空");
        return;
    }

    ESP_LOGI(TAG, "正在连接: %s", ssid);

    if (g_state == WIFI_MANAGER_CONNECTED && strcmp(g_ssid, ssid) == 0) {
        ESP_LOGI(TAG, "Already connected: %s", ssid);
        g_conn_cb = callback;
        if (callback) callback(WIFI_MANAGER_CONNECTED, g_ssid);
        xEventGroupSetBits(g_event_group, WIFI_CONNECTED_BIT);
        return;
    }

    g_state   = WIFI_MANAGER_CONNECTING;
    g_conn_cb = callback;
    xEventGroupClearBits(g_event_group, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT);

    wifi_config_t wifi_cfg = {0};
    strlcpy((char *)wifi_cfg.sta.ssid, ssid, sizeof(wifi_cfg.sta.ssid));

    if (password && password[0]) {
        strlcpy((char *)wifi_cfg.sta.password, password,
                sizeof(wifi_cfg.sta.password));
        wifi_cfg.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    } else {
        wifi_cfg.sta.threshold.authmode = WIFI_AUTH_OPEN;
    }
    wifi_cfg.sta.pmf_cfg.capable  = true;
    wifi_cfg.sta.pmf_cfg.required = false;

    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg));
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(200));

    esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "连接请求失败: %d", err);
        g_state = WIFI_MANAGER_FAILED;
        if (callback) callback(WIFI_MANAGER_FAILED, NULL);
    }
}

void wifi_manager_disconnect(void)
{
    ESP_LOGI(TAG, "断开连接");
    if (esp_wifi_disconnect() == ESP_OK) {
        g_state   = WIFI_MANAGER_IDLE;
        g_ssid[0] = '\0';
        g_rssi    = 0;
    }
}

wifi_manager_state_t wifi_manager_get_state(void) { return g_state; }

const char *wifi_manager_get_ssid(void)
{
    if (g_state == WIFI_MANAGER_CONNECTED && g_ssid[0])
        return g_ssid;
    return "--";
}

int8_t wifi_manager_get_rssi(void)
{
    if (g_state == WIFI_MANAGER_CONNECTED) {
        wifi_ap_record_t ap_info;
        if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK)
            g_rssi = ap_info.rssi;
        return g_rssi;
    }
    return 0;
}

/* ── 密码持久化 (NVS) ── */

#define WIFI_NVS_NAMESPACE "wifi_pwd"

void wifi_manager_save_password(const char *ssid, const char *password)
{
    if (!ssid || !ssid[0]) return;
    nvs_handle_t h;
    if (nvs_open(WIFI_NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) return;
    if (password && password[0])
        nvs_set_str(h, ssid, password);
    else
        nvs_erase_key(h, ssid);
    nvs_commit(h);
    nvs_close(h);
    ESP_LOGI(TAG, "密码已保存: %s", ssid);
}

bool wifi_manager_get_saved_password(const char *ssid, char *buf, size_t buflen)
{
    if (!ssid || !buf || buflen == 0) return false;
    nvs_handle_t h;
    if (nvs_open(WIFI_NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) return false;
    size_t len = buflen;
    esp_err_t err = nvs_get_str(h, ssid, buf, &len);
    nvs_close(h);
    return (err == ESP_OK);
}

void wifi_manager_delete_password(const char *ssid)
{
    if (!ssid || !ssid[0]) return;
    nvs_handle_t h;
    if (nvs_open(WIFI_NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_erase_key(h, ssid);
    nvs_commit(h);
    nvs_close(h);
    ESP_LOGI(TAG, "密码已删除: %s", ssid);
}

#else /* WiFi not available */

/* ========================================================================
 *  WiFi 硬件不可用 - 空实现
 * ======================================================================== */

void wifi_manager_init(void)
{
    ESP_LOGW(TAG, "WiFi 不可用 - 此芯片无内置 WiFi 硬件");
}

void wifi_manager_scan(wifi_scan_done_cb_t cb)
{
    ESP_LOGW(TAG, "WiFi 不可用 - 无法扫描");
    if (cb) cb(NULL, 0);
}

void wifi_manager_connect(const char *ssid, const char *pwd,
                           wifi_state_change_cb_t cb)
{
    (void)ssid; (void)pwd;
    ESP_LOGW(TAG, "WiFi 不可用 - 无法连接");
    if (cb) cb(WIFI_MANAGER_FAILED, NULL);
}

void wifi_manager_disconnect(void) {}

wifi_manager_state_t wifi_manager_get_state(void) { return WIFI_MANAGER_IDLE; }

const char *wifi_manager_get_ssid(void) { return "--"; }

int8_t wifi_manager_get_rssi(void) { return 0; }

void wifi_manager_save_password(const char *ssid, const char *pass) { (void)ssid; (void)pass; }
bool wifi_manager_get_saved_password(const char *ssid, char *buf, size_t len) { (void)ssid; (void)buf; (void)len; return false; }
void wifi_manager_delete_password(const char *ssid) { (void)ssid; }

#endif /* WiFi availability */
