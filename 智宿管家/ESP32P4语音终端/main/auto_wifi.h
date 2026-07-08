/*
 * WiFi Auto-Connect — saves credentials to NVS and reconnects on boot.
 *
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize the WiFi stack (STA mode, event loop, event handler).
 *        Idempotent — safe to call multiple times.
 */
esp_err_t auto_wifi_init(void);

/**
 * @brief Read saved credentials from NVS and attempt to connect.
 *        Non-blocking — returns immediately; connection proceeds async.
 *
 * @return ESP_OK if credentials found and connect() queued,
 *         ESP_ERR_NOT_FOUND if no saved credentials.
 */
esp_err_t auto_wifi_connect_saved(void);

/**
 * @brief Persist WiFi credentials to NVS for future auto-connect.
 *
 * @param ssid     AP SSID (max 32 bytes, null-terminated)
 * @param password AP password (max 64 bytes, null-terminated)
 */
esp_err_t auto_wifi_save_credentials(const char *ssid, const char *password);

/**
 * @brief Read persisted credentials from NVS.
 *
 * @return ESP_OK on success, ESP_ERR_NOT_FOUND if not set.
 */
esp_err_t auto_wifi_get_credentials(char *ssid_buf, size_t ssid_len,
                                    char *pass_buf, size_t pass_len);

/**
 * @brief Erase saved credentials from NVS.
 */
esp_err_t auto_wifi_clear_credentials(void);

/**
 * @brief Enable or disable saved WiFi auto-connect/reconnect.
 */
esp_err_t auto_wifi_set_enabled(bool enabled);

/**
 * @brief Return true if saved WiFi auto-connect is enabled.
 */
bool auto_wifi_is_enabled(void);

/**
 * @brief Return true if currently connected to an AP.
 */
bool auto_wifi_is_connected(void);

/**
 * @brief Return true if auto_wifi_init() has been called successfully.
 */
bool auto_wifi_is_inited(void);

#ifdef __cplusplus
}
#endif
