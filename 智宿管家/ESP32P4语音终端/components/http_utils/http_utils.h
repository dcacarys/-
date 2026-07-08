/*
 * HTTP utilities — reusable HTTP GET/POST with JSON, auth, and async support.
 *
 * Adapted from ESP32P4_LVGL_Demo0/Application/data_monitor_screen.c
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ── response buffer ── */
typedef struct {
    char *buf;
    int   len;
    int   cap;
} http_buf_t;

/* ── auth helpers ── */

/**
 * @brief Base64-encode a binary buffer.  Caller must free() the result.
 */
char *http_base64_encode(const unsigned char *src, size_t len);

/**
 * @brief URL-encode a string (reserved-chars → %XX).  Caller must free().
 */
char *http_url_encode(const char *src);

/**
 * @brief HMAC-SHA1 sign a message and return the Base64 result.  Caller must free().
 */
char *http_hmac_sha1_b64(const unsigned char *key, size_t key_len,
                         const char *message);

/**
 * @brief Build a OneNET device authorization token. Caller must free().
 */
char *onenet_token(const char *product_id, const char *device_name,
                   const char *access_key, const char *user_id,
                   unsigned long expire_time);

/* ── simple HTTP helpers ── */

/**
 * @brief Callback type for HTTP response data.
 * @param data      response body so far (null-terminated)
 * @param data_len  bytes just received
 * @param user_ctx  caller-provided context
 * @return ESP_OK to continue, or error to abort
 */
typedef esp_err_t (*http_on_data_cb)(const char *data, int data_len, void *user_ctx);

/**
 * @brief Do a synchronous HTTP GET request.
 *
 * @param url         full URL (https://…)
 * @param headers     NULL-terminated array of "Key: Value" header strings, can be NULL
 * @param on_data     called for each chunk of response body, can be NULL
 * @param user_ctx    passed through to on_data
 * @param timeout_ms  request timeout, 0 = default (8s)
 * @return ESP_OK on success (HTTP 2xx), ESP_FAIL on error.
 */
esp_err_t http_get(const char *url, const char **headers,
                   http_on_data_cb on_data, void *user_ctx,
                   int timeout_ms);

/**
 * @brief Do a synchronous HTTP POST request with JSON body.
 *
 * @param url         full URL
 * @param headers     NULL-terminated array of "Key: Value" strings, can be NULL
 * @param json_body   JSON string (null-terminated) to send as body
 * @param on_data     called for each chunk of response body, can be NULL
 * @param user_ctx    passed through to on_data
 * @param timeout_ms  request timeout, 0 = default (8s)
 * @return ESP_OK on success, ESP_FAIL on error.
 */
esp_err_t http_post_json(const char *url, const char **headers,
                         const char *json_body,
                         http_on_data_cb on_data, void *user_ctx,
                         int timeout_ms);

/**
 * @brief Convenience: GET → collect entire body into a http_buf_t.
 *
 * Usage:
 *   http_buf_t resp = { .buf = malloc(4096), .cap = 4096 };
 *   esp_err_t err = http_get_buffered(url, NULL, &resp, 0);
 *   // resp.buf[resp.len] is the null-terminated response body
 */
esp_err_t http_get_buffered(const char *url, const char **headers,
                            http_buf_t *resp, int timeout_ms);

esp_err_t http_get_buffered_insecure(const char *url, const char **headers,
                                     http_buf_t *resp, int timeout_ms);

/**
 * @brief Convenience: POST JSON → collect entire body into a http_buf_t.
 */
esp_err_t http_post_json_buffered(const char *url, const char **headers,
                                  const char *json_body,
                                  http_buf_t *resp, int timeout_ms);

esp_err_t http_post_json_buffered_insecure(const char *url, const char **headers,
                                           const char *json_body,
                                           http_buf_t *resp, int timeout_ms);

/* ── async HTTP helpers (FreeRTOS task) ── */

/**
 * @brief Complete result of an async HTTP request.
 */
typedef struct {
    esp_err_t err;
    int       http_status;
    char     *body;       /* caller must free() */
    int       body_len;
    void     *user_ctx;
} http_async_result_t;

/**
 * @brief Callback invoked when async HTTP completes.
 *        Called from the LVGL task context via lv_timer.
 */
typedef void (*http_async_cb)(const http_async_result_t *result);

/**
 * @brief Fire an async HTTP GET from a FreeRTOS task.
 *
 * When the request completes, `cb` is called from an LVGL timer callback
 * (safe to update UI).
 *
 * @param url     full URL
 * @param headers header array, can be NULL
 * @param cb      called on completion (LVGL context)
 * @param ctx     passed back in result.user_ctx
 * @param timeout_ms request timeout, 0 = default
 * @return ESP_OK if task was created, ESP_FAIL on error.
 */
esp_err_t http_get_async(const char *url, const char **headers,
                         http_async_cb cb, void *ctx, int timeout_ms);

#ifdef __cplusplus
}
#endif
