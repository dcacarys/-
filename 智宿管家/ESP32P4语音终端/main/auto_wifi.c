/*
 * WiFi Auto-Connect — 开机自动连接已保存的 WiFi
 *
 * 基于 wifi_manager 组件:
 *   1. 初始化 WiFi (wifi_manager_init)
 *   2. 从 NVS 读取上次保存的 SSID/密码
 *   3. 自动发起连接
 *   4. 断线后自动重连
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "auto_wifi.h"

#include <string.h>
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "wifi_manager.h"

static const char *TAG = "auto_wifi";

#define NVS_NAMESPACE "auto_wifi"
#define NVS_KEY_SSID  "ssid"
#define NVS_KEY_PASS  "password"
#define NVS_KEY_ENABLED "enabled"

static char s_ssid[33];
static char s_pass[65];
static bool s_enabled = true;
static bool s_inited = false;
static TaskHandle_t s_reconnect_task = NULL;

/* ── 状态变化回调: 断线时自动重连 ── */

static void on_state_change(wifi_manager_state_t state, const char *ssid);

static void reconnect_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(5000));
    s_reconnect_task = NULL;

    if (s_enabled && s_ssid[0] && wifi_manager_get_state() != WIFI_MANAGER_CONNECTED) {
        wifi_manager_connect(s_ssid, s_pass, on_state_change);
    }

    vTaskDelete(NULL);
}

static void schedule_reconnect(void)
{
    if (!s_enabled) {
        ESP_LOGI(TAG, "WiFi auto-connect disabled, skip reconnect");
        return;
    }
    if (s_reconnect_task) {
        return;
    }
    xTaskCreate(reconnect_task, "auto_wifi_reconnect", 4096, NULL, 4,
                &s_reconnect_task);
}

static void on_state_change(wifi_manager_state_t state, const char *ssid)
{
    switch (state) {
    case WIFI_MANAGER_CONNECTED:
        ESP_LOGI(TAG, "已连接: %s", ssid ? ssid : "?");
        break;
    case WIFI_MANAGER_DISCONNECTED:
        ESP_LOGW(TAG, "连接断开, 5秒后自动重连...");
        schedule_reconnect();
        break;
    case WIFI_MANAGER_FAILED:
        ESP_LOGW(TAG, "连接失败, 5秒后重试...");
        schedule_reconnect();
        break;
    default:
        break;
    }
}

/* ── 公开 API ── */

esp_err_t auto_wifi_init(void)
{
    if (s_inited) return ESP_OK;

    /* 从 NVS 读取已保存的凭证 */
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        size_t len = sizeof(s_ssid);
        nvs_get_str(h, NVS_KEY_SSID, s_ssid, &len);
        len = sizeof(s_pass);
        nvs_get_str(h, NVS_KEY_PASS, s_pass, &len);
        uint8_t enabled = 1;
        nvs_get_u8(h, NVS_KEY_ENABLED, &enabled);
        s_enabled = (enabled != 0);
        nvs_close(h);
    }

    /* 初始化 WiFi */
    wifi_manager_init();

    s_inited = true;
    ESP_LOGI(TAG, "WiFi 自动连接就绪, 已保存 SSID=%s",
             s_ssid[0] ? s_ssid : "(无)");
    return ESP_OK;
}

esp_err_t auto_wifi_connect_saved(void)
{
    if (!s_inited) return ESP_ERR_INVALID_STATE;
    if (!s_enabled) {
        ESP_LOGI(TAG, "WiFi auto-connect disabled, skip saved connection");
        return ESP_ERR_INVALID_STATE;
    }
    if (!s_ssid[0]) {
        ESP_LOGI(TAG, "无已保存的 WiFi 凭证, 跳过自动连接");
        return ESP_ERR_NOT_FOUND;
    }

    wifi_manager_connect(s_ssid, s_pass, on_state_change);
    return ESP_OK;
}

esp_err_t auto_wifi_save_credentials(const char *ssid, const char *password)
{
    if (!ssid || !password) return ESP_ERR_INVALID_ARG;

    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    err  = nvs_set_str(h, NVS_KEY_SSID, ssid);
    err |= nvs_set_str(h, NVS_KEY_PASS, password);
    err |= nvs_set_u8(h, NVS_KEY_ENABLED, 1);
    err |= nvs_commit(h);
    nvs_close(h);

    if (err == ESP_OK) {
        strlcpy(s_ssid, ssid, sizeof(s_ssid));
        strlcpy(s_pass, password, sizeof(s_pass));
        s_enabled = true;
        /* 同时保存到 wifi_manager 的 NVS */
        wifi_manager_save_password(ssid, password);
        ESP_LOGI(TAG, "凭证已保存: %s", ssid);
    }
    return err;
}

esp_err_t auto_wifi_get_credentials(char *ssid_buf, size_t ssid_len,
                                    char *pass_buf, size_t pass_len)
{
    if (!ssid_buf || !pass_buf) return ESP_ERR_INVALID_ARG;
    if (!s_ssid[0]) return ESP_ERR_NOT_FOUND;
    strlcpy(ssid_buf, s_ssid, ssid_len);
    strlcpy(pass_buf, s_pass, pass_len);
    return ESP_OK;
}

esp_err_t auto_wifi_clear_credentials(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_key(h, NVS_KEY_SSID);
        nvs_erase_key(h, NVS_KEY_PASS);
        nvs_set_u8(h, NVS_KEY_ENABLED, 0);
        nvs_commit(h);
        nvs_close(h);
    }
    memset(s_ssid, 0, sizeof(s_ssid));
    memset(s_pass, 0, sizeof(s_pass));
    s_enabled = false;
    ESP_LOGI(TAG, "凭证已清除");
    return ESP_OK;
}

esp_err_t auto_wifi_set_enabled(bool enabled)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    err = nvs_set_u8(h, NVS_KEY_ENABLED, enabled ? 1 : 0);
    err |= nvs_commit(h);
    nvs_close(h);

    if (err == ESP_OK) {
        s_enabled = enabled;
        ESP_LOGI(TAG, "WiFi auto-connect %s", enabled ? "enabled" : "disabled");
    }
    return err;
}

bool auto_wifi_is_enabled(void)
{
    return s_enabled;
}

bool auto_wifi_is_connected(void)
{
    return wifi_manager_get_state() == WIFI_MANAGER_CONNECTED;
}

bool auto_wifi_is_inited(void)
{
    return s_inited;
}
