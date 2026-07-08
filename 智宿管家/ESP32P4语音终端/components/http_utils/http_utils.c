/*
 * HTTP utilities — clean, reusable HTTP GET/POST with JSON and auth.
 *
 * Adapted from ESP32P4_LVGL_Demo0/Application/data_monitor_screen.c
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "http_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/base64.h"
#include "mbedtls/md.h"
#include "lvgl.h"

static const char *TAG = "http_utils";

/* ────────────────────────────────────────────────────
 *  Base64 / URL encode / HMAC
 * ──────────────────────────────────────────────────── */

char *http_base64_encode(const unsigned char *src, size_t len)
{
    size_t olen = 0, written = 0;
    mbedtls_base64_encode(NULL, 0, &olen, src, len);

    char *out = malloc(olen + 1);
    if (!out) return NULL;

    if (mbedtls_base64_encode((unsigned char *)out, olen + 1, &written,
                               src, len) != 0) {
        free(out);
        return NULL;
    }
    out[written] = '\0';
    return out;
}

char *http_url_encode(const char *src)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t len = strlen(src);
    char *out = malloc(len * 3 + 1);
    if (!out) return NULL;

    char *dst = out;
    while (*src) {
        unsigned char c = (unsigned char)*src++;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~') {
            *dst++ = (char)c;
        } else {
            *dst++ = '%';
            *dst++ = hex[c >> 4];
            *dst++ = hex[c & 0x0F];
        }
    }
    *dst = '\0';
    return out;
}

char *http_hmac_sha1_b64(const unsigned char *key, size_t key_len,
                         const char *message)
{
    unsigned char sig[32] = {0};
    mbedtls_md_context_t ctx;
    const mbedtls_md_info_t *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA1);

    mbedtls_md_init(&ctx);
    mbedtls_md_setup(&ctx, md, 1);
    mbedtls_md_hmac_starts(&ctx, key, key_len);
    mbedtls_md_hmac_update(&ctx, (const unsigned char *)message, strlen(message));
    mbedtls_md_hmac_finish(&ctx, sig);
    mbedtls_md_free(&ctx);

    return http_base64_encode(sig, mbedtls_md_get_size(md));
}

/* ────────────────────────────────────────────────────
 *  Response collector (internal usage)
 * ──────────────────────────────────────────────────── */

typedef struct {
    http_on_data_cb user_cb;
    void           *user_ctx;
    http_buf_t     *buf;
} http_collector_t;

static esp_err_t http_do_with_tls(esp_http_client_method_t method,
                                  const char *url, const char **headers,
                                  const char *body,
                                  http_on_data_cb on_data, void *user_ctx,
                                  http_buf_t *buf, int timeout_ms,
                                  bool verify_tls);

static esp_err_t collector_cb(esp_http_client_event_t *evt)
{
    http_collector_t *col = (http_collector_t *)evt->user_data;

    /* Forward to user callback first */
    if (col->user_cb)
        col->user_cb((const char *)evt->data, evt->data_len, col->user_ctx);

    /* If we have a buffer, append */
    if (col->buf && evt->event_id == HTTP_EVENT_ON_DATA &&
        evt->data && evt->data_len > 0) {
        int n = evt->data_len;
        if (col->buf->len + n >= col->buf->cap)
            n = col->buf->cap - col->buf->len - 1;
        if (n > 0) {
            memcpy(col->buf->buf + col->buf->len, evt->data, n);
            col->buf->len += n;
            col->buf->buf[col->buf->len] = '\0';
        }
    }
    return ESP_OK;
}

/* ────────────────────────────────────────────────────
 *  Common HTTP request helper
 * ──────────────────────────────────────────────────── */

static esp_err_t http_do(esp_http_client_method_t method,
                         const char *url, const char **headers,
                         const char *body,
                         http_on_data_cb on_data, void *user_ctx,
                         http_buf_t *buf, int timeout_ms)
{
    return http_do_with_tls(method, url, headers, body, on_data, user_ctx, buf, timeout_ms, true);
}

static esp_err_t http_do_with_tls(esp_http_client_method_t method,
                                  const char *url, const char **headers,
                                  const char *body,
                                  http_on_data_cb on_data, void *user_ctx,
                                  http_buf_t *buf, int timeout_ms,
                                  bool verify_tls)
{
    if (!url) return ESP_ERR_INVALID_ARG;
    if (timeout_ms <= 0) timeout_ms = 8000;

    http_collector_t col = {
        .user_cb  = on_data,
        .user_ctx = user_ctx,
        .buf      = buf,
    };

    esp_http_client_config_t cfg = {
        .url              = url,
        .method           = method,
        .event_handler    = collector_cb,
        .user_data        = &col,
        .timeout_ms       = timeout_ms,
        .crt_bundle_attach = verify_tls ? esp_crt_bundle_attach : NULL,
        .skip_cert_common_name_check = !verify_tls,
        .buffer_size      = 1024,
    };

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) {
        ESP_LOGE(TAG, "esp_http_client_init failed");
        return ESP_FAIL;
    }

    /* Set custom headers */
    if (headers) {
        for (int i = 0; headers[i] != NULL; i++) {
            const char *sep = strchr(headers[i], ':');
            if (!sep) {
                ESP_LOGW(TAG, "Ignore malformed header: %s", headers[i]);
                continue;
            }

            size_t key_len = sep - headers[i];
            while (key_len > 0 && headers[i][key_len - 1] == ' ') {
                key_len--;
            }
            if (key_len == 0 || key_len >= 64) {
                ESP_LOGW(TAG, "Ignore invalid header key: %s", headers[i]);
                continue;
            }

            char key[64];
            memcpy(key, headers[i], key_len);
            key[key_len] = '\0';

            const char *value = sep + 1;
            while (*value == ' ') {
                value++;
            }
            esp_http_client_set_header(client, key, value);
        }
    }

    /* For POST, set content type and body */
    if (method == HTTP_METHOD_POST && body) {
        esp_http_client_set_header(client, "Content-Type", "application/json");
        esp_http_client_set_post_field(client, body, strlen(body));
    }

    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    if (err == ESP_OK && status >= 200 && status < 300) {
        return ESP_OK;
    }

    ESP_LOGW(TAG, "HTTP %s %s → status=%d, err=%s",
             method == HTTP_METHOD_GET ? "GET" : "POST",
             url, status, esp_err_to_name(err));
    return ESP_FAIL;
}

/* ────────────────────────────────────────────────────
 *  Public synchronous API
 * ──────────────────────────────────────────────────── */

esp_err_t http_get(const char *url, const char **headers,
                   http_on_data_cb on_data, void *user_ctx, int timeout_ms)
{
    return http_do(HTTP_METHOD_GET, url, headers, NULL,
                   on_data, user_ctx, NULL, timeout_ms);
}

esp_err_t http_post_json(const char *url, const char **headers,
                         const char *json_body,
                         http_on_data_cb on_data, void *user_ctx,
                         int timeout_ms)
{
    return http_do(HTTP_METHOD_POST, url, headers, json_body,
                   on_data, user_ctx, NULL, timeout_ms);
}

esp_err_t http_get_buffered(const char *url, const char **headers,
                            http_buf_t *resp, int timeout_ms)
{
    if (!resp || !resp->buf) return ESP_ERR_INVALID_ARG;
    resp->len = 0;
    resp->buf[0] = '\0';
    return http_do(HTTP_METHOD_GET, url, headers, NULL,
                   NULL, NULL, resp, timeout_ms);
}

esp_err_t http_get_buffered_insecure(const char *url, const char **headers,
                                     http_buf_t *resp, int timeout_ms)
{
    if (!resp || !resp->buf) return ESP_ERR_INVALID_ARG;
    resp->len = 0;
    resp->buf[0] = '\0';
    ESP_LOGW(TAG, "HTTP GET insecure TLS fallback: %s", url ? url : "(null)");
    return http_do_with_tls(HTTP_METHOD_GET, url, headers, NULL,
                            NULL, NULL, resp, timeout_ms, false);
}

esp_err_t http_post_json_buffered(const char *url, const char **headers,
                                  const char *json_body,
                                  http_buf_t *resp, int timeout_ms)
{
    if (!resp || !resp->buf) return ESP_ERR_INVALID_ARG;
    resp->len = 0;
    resp->buf[0] = '\0';
    return http_do(HTTP_METHOD_POST, url, headers, json_body,
                   NULL, NULL, resp, timeout_ms);
}

esp_err_t http_post_json_buffered_insecure(const char *url, const char **headers,
                                           const char *json_body,
                                           http_buf_t *resp, int timeout_ms)
{
    if (!resp || !resp->buf) return ESP_ERR_INVALID_ARG;
    resp->len = 0;
    resp->buf[0] = '\0';
    ESP_LOGW(TAG, "HTTP POST insecure TLS fallback: %s", url ? url : "(null)");
    return http_do_with_tls(HTTP_METHOD_POST, url, headers, json_body,
                            NULL, NULL, resp, timeout_ms, false);
}

/* ────────────────────────────────────────────────────
 *  Async HTTP (FreeRTOS task + LVGL timer callback)
 * ──────────────────────────────────────────────────── */

#define ASYNC_BUF_CAP   8192
#define ASYNC_STACK      8192

typedef struct {
    esp_http_client_method_t method;
    char    *url;
    char   **headers;
    char    *body;
    http_async_cb cb;
    void   *ctx;
    int     timeout_ms;
} async_task_arg_t;

typedef struct {
    http_async_result_t result;
    http_async_cb       cb;      /* user callback */
    lv_timer_t         *timer;
} async_cb_pack_t;

static void async_lvgl_cb(lv_timer_t *timer)
{
    async_cb_pack_t *pack = (async_cb_pack_t *)timer->user_data;
    if (pack) {
        if (pack->cb) pack->cb(&pack->result);
        if (pack->result.body) free(pack->result.body);
    }
    lv_timer_del(timer);
    free(pack);
}

static void async_http_task(void *arg)
{
    async_task_arg_t *a = (async_task_arg_t *)arg;

    /* Allocate response buffer */
    char *buf = calloc(1, ASYNC_BUF_CAP);
    http_buf_t resp = { .buf = buf, .len = 0, .cap = ASYNC_BUF_CAP };

    esp_err_t err = ESP_FAIL;
    if (buf) {
        err = http_do(a->method, a->url,
                      (const char **)a->headers, a->body,
                      NULL, NULL, &resp, a->timeout_ms);
    }

    /* Build callback pack */
    async_cb_pack_t *pack = calloc(1, sizeof(async_cb_pack_t));
    if (pack) {
        pack->result.err         = err;
        pack->result.http_status = 0;
        pack->result.body        = buf;
        pack->result.body_len    = resp.len;
        pack->result.user_ctx    = a->ctx;
        pack->cb                 = a->cb;
    } else {
        free(buf);
    }

    /* Clean up task args */
    if (a->headers) {
        for (int i = 0; a->headers[i]; i++) free(a->headers[i]);
        free(a->headers);
    }
    free(a->url);
    free(a->body);
    free(a);

    /* Post to LVGL task */
    if (pack) {
        lv_timer_create(async_lvgl_cb, 1, pack);
    }

    vTaskDelete(NULL);
}

esp_err_t http_get_async(const char *url, const char **headers,
                         http_async_cb cb, void *ctx, int timeout_ms)
{
    if (!url || !cb) return ESP_ERR_INVALID_ARG;

    async_task_arg_t *a = calloc(1, sizeof(async_task_arg_t));
    if (!a) return ESP_ERR_NO_MEM;

    a->method     = HTTP_METHOD_GET;
    a->url        = strdup(url);
    a->cb         = cb;
    a->ctx        = ctx;
    a->timeout_ms = timeout_ms;

    /* Dup headers array */
    if (headers) {
        int n = 0;
        while (headers[n]) n++;
        a->headers = calloc(n + 1, sizeof(char *));
        for (int i = 0; i < n; i++) a->headers[i] = strdup(headers[i]);
    }

    BaseType_t ret = xTaskCreate(async_http_task, "http_async",
                                 ASYNC_STACK, a, 5, NULL);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "Failed to create async HTTP task");
        if (a->headers) {
            for (int i = 0; a->headers && a->headers[i]; i++) free(a->headers[i]);
            free(a->headers);
        }
        free(a->url);
        free(a);
        return ESP_FAIL;
    }

    return ESP_OK;
}

/* ────────────────────────────────────────────────────
 *  OneNET IoT Platform auth token helper
 * ──────────────────────────────────────────────────── */

char *onenet_token(const char *product_id, const char *device_name,
                   const char *access_key, const char *user_id,
                   unsigned long expire_time)
{
    /* access_key is base64-encoded — decode first */
    unsigned char key[128] = {0};
    size_t key_len = 0;
    mbedtls_base64_decode(key, sizeof(key), &key_len,
                          (const unsigned char *)access_key,
                          strlen(access_key));
    if (key_len == 0) {
        /* Fallback: treat as raw */
        key_len = strlen(access_key);
        if (key_len > sizeof(key)) key_len = sizeof(key);
        memcpy(key, access_key, key_len);
    }

    /* Build resource string "products/<pid>/devices/<dname>" */
    size_t res_sz = strlen(product_id) + strlen(device_name) + 64;
    char *res = malloc(res_sz);
    if (!res) return NULL;
    snprintf(res, res_sz, "products/%s/devices/%s", product_id, device_name);

    char sign_input[512];
    snprintf(sign_input, sizeof(sign_input), "%lu\nsha1\n%s\n2022-05-01",
             expire_time, res);

    char *sign_b64 = http_hmac_sha1_b64(key, key_len, sign_input);
    char *sign_enc = sign_b64 ? http_url_encode(sign_b64) : NULL;
    char *res_enc  = http_url_encode(res);

    char *token = NULL;
    if (sign_enc && res_enc) {
        size_t tok_sz = strlen(sign_enc) + strlen(res_enc) + 128;
        token = malloc(tok_sz);
        if (token) {
            snprintf(token, tok_sz,
                     "version=2022-05-01&res=%s&et=%lu&method=sha1&sign=%s",
                     res_enc, expire_time, sign_enc);
        }
    }

    free(res);
    free(res_enc);
    free(sign_enc);
    free(sign_b64);
    return token;
}
