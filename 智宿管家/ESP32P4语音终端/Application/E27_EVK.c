/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <string.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_check.h"
#include "E27_EVK.h"

static const char *TAG = "E27_EVK";

static bool s_uart_ok = false;
static bool s_gpio_ok = false;

/* ---- 内部辅助 ---- */

static inline void delay_ms(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

static void uart_flush_rx(void)
{
    uint8_t buf[128];
    size_t len;
    while (uart_get_buffered_data_len(CONFIG_E27_MAIN_UART_NUM, &len) == ESP_OK && len > 0) {
        uart_read_bytes(CONFIG_E27_MAIN_UART_NUM, buf,
                        len > sizeof(buf) ? sizeof(buf) : len, pdMS_TO_TICKS(10));
    }
}

static int uart_wait_data(uint32_t timeout_ms)
{
    size_t len = 0;
    for (uint32_t t = 0; t < timeout_ms; t += 50) {
        if (uart_get_buffered_data_len(CONFIG_E27_MAIN_UART_NUM, &len) == ESP_OK && len > 0) {
            return (int)len;
        }
        delay_ms(50);
    }
    uart_get_buffered_data_len(CONFIG_E27_MAIN_UART_NUM, &len);
    return (int)len;
}

static esp_err_t parse_at_resp(const char *s)
{
    if (!s) return ESP_FAIL;
    if (strstr(s, "\r\nOK\r\n"))       return ESP_OK;
    if (strstr(s, "+CME ERROR:"))      { ESP_LOGW(TAG, "%s", strstr(s, "+CME ERROR:")); return ESP_FAIL; }
    if (strstr(s, "+CMS ERROR:"))      { ESP_LOGW(TAG, "%s", strstr(s, "+CMS ERROR:")); return ESP_FAIL; }
    if (strstr(s, "\r\nERROR\r\n"))    { ESP_LOGW(TAG, "ERROR");     return ESP_FAIL; }
    return ESP_FAIL;
}

static bool at_resp_complete(const char *s)
{
    if (strstr(s, "\r\nOK\r\n") || strstr(s, "\r\nERROR\r\n")) {
        return true;
    }

    const char *p = strstr(s, "+CME ERROR:");
    if (!p) {
        p = strstr(s, "+CMS ERROR:");
    }
    if (p) {
        return strstr(p, "\r\n") != NULL;
    }

    return false;
}

static esp_err_t gpio_out_init(int gpio, const char *name)
{
    if (gpio == GPIO_NUM_NC) return ESP_OK;
    gpio_config_t c = { .pin_bit_mask = (1ULL << gpio),
                        .mode = GPIO_MODE_OUTPUT,
                        .intr_type = GPIO_INTR_DISABLE };
    ESP_RETURN_ON_ERROR(gpio_config(&c), TAG, "%s config fail", name);
    gpio_set_level(gpio, 1);
    return ESP_OK;
}

/*====================================================================
 *  UART
 *====================================================================*/

static esp_err_t uart_init(void)
{
    if (s_uart_ok) return ESP_OK;

    uart_config_t cfg = { .baud_rate  = E27_UART_BAUDRATE,
                          .data_bits  = UART_DATA_8_BITS,
                          .parity     = UART_PARITY_DISABLE,
                          .stop_bits  = UART_STOP_BITS_1,
                          .flow_ctrl  = UART_HW_FLOWCTRL_DISABLE,
                          .source_clk = UART_SCLK_DEFAULT };

    ESP_RETURN_ON_ERROR(uart_driver_install(CONFIG_E27_MAIN_UART_NUM,
                        E27_UART_RX_BUF_SIZE, E27_UART_TX_BUF_SIZE, 0, NULL, 0),
                        TAG, "driver install fail");
    ESP_RETURN_ON_ERROR(uart_param_config(CONFIG_E27_MAIN_UART_NUM, &cfg),
                        TAG, "param config fail");
    ESP_RETURN_ON_ERROR(uart_set_pin(CONFIG_E27_MAIN_UART_NUM,
                        CONFIG_E27_MAIN_UART_TX, CONFIG_E27_MAIN_UART_RX,
                        CONFIG_E27_MAIN_UART_RTS, CONFIG_E27_MAIN_UART_CTS),
                        TAG, "set pin fail");

    s_uart_ok = true;
    ESP_LOGI(TAG, "UART%u %d baud TX=%d RX=%d",
             CONFIG_E27_MAIN_UART_NUM, E27_UART_BAUDRATE,
             CONFIG_E27_MAIN_UART_TX, CONFIG_E27_MAIN_UART_RX);
    return ESP_OK;
}

/*====================================================================
 *  GPIO
 *====================================================================*/

static esp_err_t gpio_init(void)
{
    if (s_gpio_ok) return ESP_OK;
    ESP_RETURN_ON_ERROR(gpio_out_init(CONFIG_E27_PWRKEY_GPIO, "PWRKEY"), TAG, "");
    ESP_RETURN_ON_ERROR(gpio_out_init(CONFIG_E27_RESET_GPIO, "RESET"),  TAG, "");
    s_gpio_ok = true;
    return ESP_OK;
}

/*====================================================================
 *  AT 命令
 *====================================================================*/

esp_err_t e27_evk_at_send(const char *cmd, char *resp, size_t resp_len, uint32_t timeout_ms)
{
    if (!cmd)                        return ESP_ERR_INVALID_ARG;
    if (!s_uart_ok)                  return ESP_ERR_INVALID_STATE;
    if (!timeout_ms) timeout_ms = E27_AT_TIMEOUT_MS;

    uart_flush_rx();

    char buf[E27_AT_CMD_MAX_LEN + 4];
    int  n = snprintf(buf, sizeof(buf), "%s\r\n", cmd);
    uart_write_bytes(CONFIG_E27_MAIN_UART_NUM, buf, n);
    ESP_LOGI(TAG, "AT TX: %s", cmd);

    if (uart_wait_data(timeout_ms) <= 0) {
        ESP_LOGW(TAG, "timeout: %s", cmd);
        return ESP_ERR_TIMEOUT;
    }

    int total = 0;
    char local_resp[128];
    char *out = resp;
    size_t out_len = resp_len;

    if (!out || out_len == 0) {
        out = local_resp;
        out_len = sizeof(local_resp);
    }

    for (uint32_t t = 0; t < timeout_ms && total < (int)(out_len - 1); ) {
        uint8_t ch;
        if (uart_read_bytes(CONFIG_E27_MAIN_UART_NUM, &ch, 1, pdMS_TO_TICKS(200)) <= 0) {
            t += 200;
            if (total > 0 && uart_wait_data(50) <= 0) break;
            continue;
        }
        out[total++] = (char)ch;
        out[total] = '\0';

        if (at_resp_complete(out)) {
            break;
        }
    }
    out[total] = '\0';
    ESP_LOGI(TAG, "AT RX: %s", out);
    return parse_at_resp(out);
}

/*====================================================================
 *  电源控制
 *====================================================================*/

esp_err_t e27_evk_power_on(void)
{
    if (!s_gpio_ok) return ESP_ERR_INVALID_STATE;
    if (CONFIG_E27_PWRKEY_GPIO == GPIO_NUM_NC) return ESP_ERR_NOT_SUPPORTED;

    ESP_LOGI(TAG, "Power on...");
    gpio_set_level(CONFIG_E27_PWRKEY_GPIO, 0);
    delay_ms(E27_PWRKEY_ON_MS);
    gpio_set_level(CONFIG_E27_PWRKEY_GPIO, 1);
    delay_ms(E27_STABLE_DELAY_MS);
    ESP_LOGI(TAG, "Powered on");
    return ESP_OK;
}

esp_err_t e27_evk_power_off(void)
{
    if (!s_gpio_ok) return ESP_ERR_INVALID_STATE;

    /* 优先 AT+QPOWD 软关机 */
    if (s_uart_ok) {
        char r[128];
        if (e27_evk_at_send("AT+QPOWD=0", r, sizeof(r), E27_AT_TIMEOUT_MS) == ESP_OK) {
            ESP_LOGI(TAG, "Shutdown via AT+QPOWD");
            delay_ms(2000);
            return ESP_OK;
        }
    }

    /* 强制拉低 PWRKEY */
    if (CONFIG_E27_PWRKEY_GPIO != GPIO_NUM_NC) {
        gpio_set_level(CONFIG_E27_PWRKEY_GPIO, 0);
        delay_ms(E27_PWRKEY_OFF_MS);
        gpio_set_level(CONFIG_E27_PWRKEY_GPIO, 1);
    }
    ESP_LOGI(TAG, "Powered off");
    return ESP_OK;
}

esp_err_t e27_evk_reset(void)
{
    if (!s_gpio_ok) return ESP_ERR_INVALID_STATE;
    if (CONFIG_E27_RESET_GPIO == GPIO_NUM_NC) return ESP_ERR_NOT_SUPPORTED;

    ESP_LOGI(TAG, "Reset...");
    gpio_set_level(CONFIG_E27_RESET_GPIO, 0);
    delay_ms(E27_RESET_MS);
    gpio_set_level(CONFIG_E27_RESET_GPIO, 1);
    delay_ms(E27_STABLE_DELAY_MS);
    ESP_LOGI(TAG, "Reset done");
    return ESP_OK;
}

/*====================================================================
 *  状态
 *====================================================================*/

esp_err_t e27_evk_is_ready(uint32_t timeout_ms)
{
    char r[64];
    return e27_evk_at_send("AT", r, sizeof(r), timeout_ms);
}

/*====================================================================
 *  网络
 *====================================================================*/

esp_err_t e27_evk_config_apn(int cid, const char *apn,
                              const char *user, const char *pass, int auth)
{
    if (!apn) return ESP_ERR_INVALID_ARG;
    if (!user) user = "";
    if (!pass) pass = "";

    char cmd[E27_AT_CMD_MAX_LEN];
    snprintf(cmd, sizeof(cmd), "AT+QICSGP=%d,1,\"%s\",\"%s\",\"%s\",%d",
             cid, apn, user, pass, auth);

    char r[256];
    ESP_RETURN_ON_ERROR(e27_evk_at_send(cmd, r, sizeof(r), E27_AT_LONG_TIMEOUT_MS),
                        TAG, "config APN fail");
    ESP_LOGI(TAG, "APN[%d] = %s", cid, apn);
    return ESP_OK;
}

esp_err_t e27_evk_pdp_activate(int cid)
{
    char cmd[32], r[256];
    snprintf(cmd, sizeof(cmd), "AT+QIACT=%d", cid);
    ESP_RETURN_ON_ERROR(e27_evk_at_send(cmd, r, sizeof(r), E27_AT_LONG_TIMEOUT_MS),
                        TAG, "PDP activate fail");
    ESP_LOGI(TAG, "PDP[%d] activated", cid);
    return ESP_OK;
}

esp_err_t e27_evk_get_ip(char *ip, size_t len)
{
    if (!ip || len < 16) return ESP_ERR_INVALID_ARG;

    char r[256];
    ESP_RETURN_ON_ERROR(e27_evk_at_send("AT+QIACT?", r, sizeof(r), E27_AT_TIMEOUT_MS),
                        TAG, "get IP fail");

    char *p = strstr(r, "+QIACT:");
    if (p) {
        int cid, st; char ips[48] = {0};
        if (sscanf(p, "+QIACT: %d,%d,\"%47[^\"]\"", &cid, &st, ips) >= 3 && st == 1) {
            strncpy(ip, ips, len - 1);
            ip[len - 1] = '\0';
            ESP_LOGI(TAG, "IP: %s", ip);
            return ESP_OK;
        }
    }
    return ESP_FAIL;
}

/*====================================================================
 *  完整初始化
 *====================================================================*/

esp_err_t e27_evk_init(void)
{
    esp_err_t ret;

    ESP_RETURN_ON_ERROR(gpio_init(), TAG, "GPIO init fail");
    ESP_RETURN_ON_ERROR(uart_init(), TAG, "UART init fail");
    ESP_RETURN_ON_ERROR(e27_evk_power_on(), TAG, "Power on fail");

    /* 等待模组就绪 */
    for (int i = 0; i < 10; i++) {
        if (e27_evk_is_ready(2000) == ESP_OK) goto ready;
        ESP_LOGI(TAG, "Waiting... (%d/10)", i + 1);
        delay_ms(1000);
    }
    ESP_LOGE(TAG, "Module not responding");
    return ESP_FAIL;

ready:
    e27_evk_at_send("ATE0",    NULL, 0, E27_AT_TIMEOUT_MS);   /* 关回显 */
    e27_evk_at_send("AT+CMEE=2", NULL, 0, E27_AT_TIMEOUT_MS); /* 详细错误码 */

    ESP_LOGI(TAG, "==================== E27-EVK Ready ====================");
    ESP_LOGI(TAG, "  UART%u  %d baud  PWRKEY=GPIO%d  RESET=GPIO%d",
             CONFIG_E27_MAIN_UART_NUM, E27_UART_BAUDRATE,
             CONFIG_E27_PWRKEY_GPIO, CONFIG_E27_RESET_GPIO);
    ESP_LOGI(TAG, "============================================================");
    return ESP_OK;
}

/*====================================================================
 *  HTTP(S) — 内部辅助
 *====================================================================*/

#define HTTP_CMD_MAX      1536
#define HTTP_BUF_SIZE     8192

static bool s_http_inited = false;

/* UART read with timeout — returns bytes read, -1 on timeout */
static int uart_read_with_timeout(char *buf, size_t buf_len, uint32_t timeout_ms)
{
    size_t total = 0;
    uint32_t elapsed = 0;
    const uint32_t tick = 50;

    while (total < buf_len - 1 && elapsed < timeout_ms) {
        size_t avail = 0;
        if (uart_get_buffered_data_len(CONFIG_E27_MAIN_UART_NUM, &avail) != ESP_OK) {
            break;
        }
        if (avail > 0) {
            if (avail > buf_len - total - 1) avail = buf_len - total - 1;
            int n = uart_read_bytes(CONFIG_E27_MAIN_UART_NUM, (uint8_t *)(buf + total),
                                    avail, pdMS_TO_TICKS(200));
            if (n > 0) { total += n; buf[total] = '\0'; continue; }
        }
        delay_ms(tick);
        elapsed += tick;
    }
    return (total > 0) ? (int)total : -1;
}

/* Read until pattern appears or timeout.  Returns 1 on match, 0 on timeout, -1 on overflow. */
static int uart_read_until(char *buf, size_t buf_len, const char *pattern,
                           uint32_t timeout_ms, bool *got_ok)
{
    size_t total = 0;
    uint32_t elapsed = 0;
    const uint32_t tick = 30;

    buf[0] = '\0';
    if (got_ok) *got_ok = false;

    while (elapsed < timeout_ms && total < buf_len - 1) {
        size_t avail = 0;
        if (uart_get_buffered_data_len(CONFIG_E27_MAIN_UART_NUM, &avail) != ESP_OK) {
            break;
        }
        if (avail > 0) {
            if (avail > buf_len - total - 1) avail = buf_len - total - 1;
            int n = uart_read_bytes(CONFIG_E27_MAIN_UART_NUM, (uint8_t *)(buf + total),
                                    avail, pdMS_TO_TICKS(10));
            if (n > 0) {
                total += n;
                buf[total] = '\0';
                if (got_ok && strstr(buf, "\r\nOK\r\n")) *got_ok = true;
                if (strstr(buf, pattern)) return 1;
            }
        }
        delay_ms(tick);
        elapsed += tick;
    }
    return 0;
}

/* Send AT command and expect "CONNECT" response (transparent mode entry) */
static esp_err_t at_send_wait_connect(const char *cmd, uint32_t timeout_ms)
{
    uart_flush_rx();

    char full_cmd[E27_AT_CMD_MAX_LEN + 4];
    int n = snprintf(full_cmd, sizeof(full_cmd), "%s\r\n", cmd);
    uart_write_bytes(CONFIG_E27_MAIN_UART_NUM, full_cmd, n);
    ESP_LOGI(TAG, "AT TX(HTTP): %s", cmd);

    char buf[256] = {0};
    int ret = uart_read_until(buf, sizeof(buf), "\r\nCONNECT\r\n", timeout_ms, NULL);
    if (ret == 1) {
        ESP_LOGD(TAG, "CONNECT received");
        return ESP_OK;
    }
    ESP_LOGW(TAG, "Expected CONNECT, got: %s", buf);
    return ESP_ERR_TIMEOUT;
}

/* Send an HTTP AT command whose following stream must be consumed by caller. */
static void http_at_write_cmd(const char *cmd)
{
    uart_flush_rx();

    char full_cmd[E27_AT_CMD_MAX_LEN + 4];
    int n = snprintf(full_cmd, sizeof(full_cmd), "%s\r\n", cmd);
    uart_write_bytes(CONFIG_E27_MAIN_UART_NUM, full_cmd, n);
    ESP_LOGI(TAG, "AT TX(HTTP): %s", cmd);
}

/* Send raw data in transparent mode and wait for OK */
static esp_err_t send_raw_wait_ok(const char *data, uint32_t timeout_ms)
{
    if (data) {
        size_t len = strlen(data);
        uart_write_bytes(CONFIG_E27_MAIN_UART_NUM, data, len);
        ESP_LOGD(TAG, "TX(RAW, %u bytes)", (unsigned)len);
    }

    char buf[512] = {0};
    int ret = uart_read_until(buf, sizeof(buf), "\r\nOK\r\n", timeout_ms, NULL);
    if (ret == 1) {
        ESP_LOGD(TAG, "OK after raw data");
        return ESP_OK;
    }
    ESP_LOGW(TAG, "No OK after raw data, got: %s", buf);
    return ESP_ERR_TIMEOUT;
}

/* Wait for HTTP URC (+QHTTPGET: or +QHTTPPOST:), parse err/code/len */
static esp_err_t wait_http_urc(const char *urc_prefix, int *out_err,
                               int *out_http_code, int *out_content_len,
                               uint32_t timeout_ms)
{
    char buf[512] = {0};
    int ret = uart_read_until(buf, sizeof(buf), urc_prefix, timeout_ms, NULL);
    if (ret != 1) {
        ESP_LOGW(TAG, "HTTP URC timeout: %s", urc_prefix);
        return ESP_ERR_TIMEOUT;
    }

    char *p = strstr(buf, urc_prefix);
    if (!p) return ESP_ERR_TIMEOUT;

    char *fields = p + strlen(urc_prefix);
    while (*fields == ':' || *fields == ' ' || *fields == '\t') fields++;

    int err = -1, http_code = 0, content_len = 0;
    int n_parsed = sscanf(fields, "%d,%d,%d", &err, &http_code, &content_len);
    if (n_parsed < 2) {
        /* Try without content_length */
        n_parsed = sscanf(fields, "%d,%d", &err, &http_code);
    }

    ESP_LOGI(TAG, "HTTP URC: err=%d http=%d len=%d (parsed=%d fields)",
             err, http_code, content_len, n_parsed);

    if (out_err) *out_err = err;
    if (out_http_code) *out_http_code = http_code;
    if (out_content_len) *out_content_len = content_len;

    if (err != 0) {
        ESP_LOGW(TAG, "HTTP request error: %d", err);
        return ESP_FAIL;
    }

    return ESP_OK;
}

/* Read HTTP response body from QHTTPREAD transparent mode */
static esp_err_t read_http_body(e27_http_resp_t *resp, uint32_t timeout_ms)
{
    char *body_buf = (char *)malloc(resp->cap);
    if (!body_buf) {
        ESP_LOGE(TAG, "OOM for HTTP response");
        return ESP_ERR_NO_MEM;
    }
    memset(body_buf, 0, resp->cap);

    size_t total = 0;
    uint32_t elapsed = 0;
    const uint32_t tick = 30;
    bool got_read_urc = false;
    bool got_ok = false;

    /* Read until we see both OK and +QHTTPREAD: */
    while (elapsed < timeout_ms && total < resp->cap - 1) {
        size_t avail = 0;
        if (uart_get_buffered_data_len(CONFIG_E27_MAIN_UART_NUM, &avail) != ESP_OK) {
            break;
        }
        if (avail > 0) {
            if (avail > resp->cap - total - 1) avail = resp->cap - total - 1;
            int n = uart_read_bytes(CONFIG_E27_MAIN_UART_NUM,
                                    (uint8_t *)(body_buf + total),
                                    avail, pdMS_TO_TICKS(50));
            if (n > 0) {
                total += n;
                body_buf[total] = '\0';
                if (strstr(body_buf, "+QHTTPREAD:")) got_read_urc = true;
                if (strstr(body_buf, "\r\nOK\r\n")) got_ok = true;
                if (got_read_urc && got_ok) break;
            }
        }
        delay_ms(tick);
        elapsed += tick;
    }

    /* Strip CONNECT and AT command echoes — extract just the body.
     * The raw buffer contains: CONNECT\r\n<body>\r\nOK\r\n+QHTTPREAD: 0\r\n
     * We want to remove the framing. */
    if (!got_read_urc || !got_ok) {
        ESP_LOGW(TAG, "HTTP body read incomplete: bytes=%u ok=%d read_urc=%d",
                 (unsigned)total, got_ok, got_read_urc);
        free(body_buf);
        return ESP_ERR_TIMEOUT;
    }

    char *body_start = body_buf;

    /* Skip leading CONNECT if present */
    if (strncmp(body_start, "CONNECT\r\n", 9) == 0) {
        body_start += 9;
    } else if (strncmp(body_start, "\r\nCONNECT", 9) == 0) {
        body_start += 9;
    } else if (*body_start == '\n' && strncmp(body_start + 1, "CONNECT", 7) == 0) {
        body_start = strstr(body_start, "\n") + 1;
        if (strncmp(body_start, "CONNECT", 7) == 0) body_start = strstr(body_start, "\n") + 1;
    }

    /* Find the trailing OK and strip everything after it */
    char *ok_pos = strstr(body_start, "\r\nOK\r\n");
    if (ok_pos) {
        *ok_pos = '\0';  /* Null-terminate at OK */
    } else {
        /* Try other variants */
        ok_pos = strstr(body_start, "OK\r\n");
        if (ok_pos) *ok_pos = '\0';
    }

    /* Also strip any +QHTTPREAD trailing */
    char *read_pos = strstr(body_start, "\r\n+QHTTPREAD:");
    if (read_pos) *read_pos = '\0';

    /* Handle leading newline */
    while (*body_start == '\r' || *body_start == '\n') body_start++;

    size_t body_len = strlen(body_start);
    if (body_len > (size_t)(resp->cap - 1)) body_len = resp->cap - 1;
    memcpy(resp->buf, body_start, body_len);
    resp->buf[body_len] = '\0';
    resp->len = (int)body_len;

    free(body_buf);
    ESP_LOGI(TAG, "HTTP body: %d bytes", resp->len);
    return ESP_OK;
}

/*====================================================================
 *  HTTP(S) — 公开 API
 *====================================================================*/

esp_err_t e27_evk_http_init(void)
{
    if (s_http_inited) return ESP_OK;

    char r[256];

    /* 配置 HTTP 使用 PDP context 1 */
    esp_err_t err = e27_evk_at_send("AT+QHTTPCFG=\"contextid\",1", r, sizeof(r),
                                    E27_AT_TIMEOUT_MS);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "QHTTPCFG contextid failed: %s", esp_err_to_name(err));
        return err;
    }

    /* 配置 SSL context ID = 1（HTTPS 需要；QSSLCFG 本固件不支持，依赖模块默认值）*/
    e27_evk_at_send("AT+QHTTPCFG=\"sslctxid\",1", r, sizeof(r), E27_AT_TIMEOUT_MS);

    /* 不输出响应头 */
    e27_evk_at_send("AT+QHTTPCFG=\"responseheader\",0", r, sizeof(r), E27_AT_TIMEOUT_MS);

    /* 默认不启用自定义 header 模式 */
    e27_evk_at_send("AT+QHTTPCFG=\"requestheader\",0", r, sizeof(r), E27_AT_TIMEOUT_MS);

    s_http_inited = true;
    ESP_LOGI(TAG, "HTTP(S) initialized (firmware default SSL)");
    return ESP_OK;
}

esp_err_t e27_evk_http_get(const char *url, const char *authorization,
                           e27_http_resp_t *resp, int timeout_sec)
{
    if (!url || !resp || !resp->buf || resp->cap <= 0) return ESP_ERR_INVALID_ARG;
    if (!s_uart_ok) return ESP_ERR_INVALID_STATE;
    if (timeout_sec <= 0) timeout_sec = 120;

    esp_err_t err = ESP_FAIL;
    char r[512];
    char cmd[HTTP_CMD_MAX];
    bool need_auth = (authorization && authorization[0]);

    /* 确保 HTTP 已初始化 */
    if (!s_http_inited) {
        err = e27_evk_http_init();
        if (err != ESP_OK) return err;
    }

    e27_evk_http_stop();

    /* Keep normal URL input mode for QHTTPURL.  This E27 firmware expects
     * requestheader=1 to be enabled after the URL is accepted and before
     * QHTTPGET=<timeout>,<request_len>,<input_timeout>. */
    e27_evk_at_send("AT+QHTTPCFG=\"requestheader\",0",
                    r, sizeof(r), E27_AT_TIMEOUT_MS);

    /* ── 2. 设置 URL（进入 CONNECT 透传模式）── */
    int url_len = (int)strlen(url);
    snprintf(cmd, sizeof(cmd), "AT+QHTTPURL=%d,80", url_len);
    err = at_send_wait_connect(cmd, 10000);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "QHTTPURL CONNECT failed");
        e27_evk_http_stop();
        goto restore;
    }

    /* 发送 URL */
    delay_ms(100);
    err = send_raw_wait_ok(url, 10000);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "URL send failed");
        e27_evk_http_stop();
        goto restore;
    }

    if (need_auth) {
        err = e27_evk_at_send("AT+QHTTPCFG=\"requestheader\",1",
                              r, sizeof(r), E27_AT_TIMEOUT_MS);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Enable requestheader failed");
            e27_evk_http_stop();
            goto restore;
        }
    }

    /* ── 3. 发送 HTTP GET 请求 ── */
    if (need_auth) {
        /* 手动模式：构造完整的 HTTP GET 请求 */
        const char *url_body = url;
        if (strncmp(url_body, "https://", 8) == 0) url_body += 8;
        else if (strncmp(url_body, "http://", 7) == 0) url_body += 7;

        const char *path_start = strchr(url_body, '/');
        char host[256] = {0};
        char path[768] = {0};

        if (path_start) {
            size_t host_len = path_start - url_body;
            if (host_len >= sizeof(host)) host_len = sizeof(host) - 1;
            memcpy(host, url_body, host_len);
            host[host_len] = '\0';
            strlcpy(path, path_start, sizeof(path));
        } else {
            strlcpy(host, url_body, sizeof(host));
            strlcpy(path, "/", sizeof(path));
        }

        char req[1024];
        snprintf(req, sizeof(req),
                 "GET %s HTTP/1.1\r\n"
                 "Host: %s\r\n"
                 "authorization: %s\r\n"
                 "Connection: close\r\n"
                 "\r\n",
                 path, host, authorization);
        int req_len = (int)strlen(req);

        ESP_LOGI(TAG, "Manual GET: host=%s path=%s req_len=%d", host, path, req_len);

        snprintf(cmd, sizeof(cmd), "AT+QHTTPGET=%d,%d,80", timeout_sec, req_len);
        err = at_send_wait_connect(cmd, 20000);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "QHTTPGET CONNECT failed");
            e27_evk_http_stop();
            goto restore;
        }

        delay_ms(100);
        err = send_raw_wait_ok(req, 20000);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Manual header send failed (may need HTTP not HTTPS)");
            e27_evk_http_stop();
            goto restore;
        }
    } else {
        /* 简单模式：无自定义 header */
        snprintf(cmd, sizeof(cmd), "AT+QHTTPGET=%d", timeout_sec);
        err = e27_evk_at_send(cmd, r, sizeof(r), (uint32_t)timeout_sec * 1000);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "QHTTPGET failed");
            e27_evk_http_stop();
            goto restore;
        }
    }

    /* ── 4. 等待 URC ── */
    {
        int http_err = -1, http_code = 0, content_len = 0;
        err = wait_http_urc("+QHTTPGET:", &http_err, &http_code, &content_len,
                            (uint32_t)(timeout_sec * 1000));
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "HTTP GET URC: err=%d code=%d len=%d", http_err, http_code, content_len);
            e27_evk_http_stop();
            if (http_code > 0) {
                /* 即使 AT error，如果收到 http_code 也算部分成功 */
            } else {
                err = ESP_FAIL;
                goto restore;
            }
        }
    }

    /* ── 5. 读取响应体 ── */
    http_at_write_cmd("AT+QHTTPREAD");
    err = read_http_body(resp, (uint32_t)(timeout_sec * 1000));
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Read body failed");
        e27_evk_http_stop();
        goto restore;
    }

    /* ── 6. 停止 HTTP 会话 ── */
    e27_evk_http_stop();

restore:
    /* 恢复默认配置 */
    if (need_auth) {
        e27_evk_at_send("AT+QHTTPCFG=\"requestheader\",0", r, sizeof(r), E27_AT_TIMEOUT_MS);
    }

    return err;
}

esp_err_t e27_evk_http_post_json(const char *url, const char *authorization,
                                 const char *json_body,
                                 e27_http_resp_t *resp, int timeout_sec)
{
    if (!url || !json_body || !resp || !resp->buf || resp->cap <= 0)
        return ESP_ERR_INVALID_ARG;
    if (!s_uart_ok) return ESP_ERR_INVALID_STATE;
    if (timeout_sec <= 0) timeout_sec = 120;

    esp_err_t err = ESP_FAIL;
    char r[512];
    char cmd[HTTP_CMD_MAX];
    bool need_auth = (authorization && authorization[0]);

    if (!s_http_inited) {
        err = e27_evk_http_init();
        if (err != ESP_OK) return err;
    }

    /* 设置 Content-Type 为 text/plain (JSON 数据) */
    e27_evk_at_send("AT+QHTTPCFG=\"contenttype\",1", r, sizeof(r), E27_AT_TIMEOUT_MS);

    /* ── Authorization: 如果不需要 auth，简单 POST；否则使用手动 header 模式 ── */
    if (need_auth) {
        /* 固件不支持 reqheader/add，跳过 auth。
         * TODO: 使用 requestheader=1 手动模式构造完整 HTTP POST 请求 */
        ESP_LOGW(TAG, "POST with auth not supported on this firmware (no reqheader/add);"
                 " proceeding without Authorization");
    }
    e27_evk_at_send("AT+QHTTPCFG=\"requestheader\",0", r, sizeof(r), E27_AT_TIMEOUT_MS);

    /* ── 设置 URL ── */
    int url_len = (int)strlen(url);
    snprintf(cmd, sizeof(cmd), "AT+QHTTPURL=%d,80", url_len);
    err = at_send_wait_connect(cmd, 10000);
    if (err != ESP_OK) { e27_evk_http_stop(); goto restore_post; }
    err = send_raw_wait_ok(url, 10000);
    if (err != ESP_OK) { e27_evk_http_stop(); goto restore_post; }

    /* ── POST 请求体 ── */
    int body_len = (int)strlen(json_body);
    snprintf(cmd, sizeof(cmd), "AT+QHTTPPOST=%d,%d,%d", body_len, 30, timeout_sec);
    err = at_send_wait_connect(cmd, 15000);
    if (err != ESP_OK) { e27_evk_http_stop(); goto restore_post; }
    delay_ms(100);
    err = send_raw_wait_ok(json_body, 15000);
    if (err != ESP_OK) { e27_evk_http_stop(); goto restore_post; }

    /* ── 等待 URC ── */
    {
        int http_err = -1, http_code = 0, content_len = 0;
        err = wait_http_urc("+QHTTPPOST:", &http_err, &http_code, &content_len,
                            (uint32_t)(timeout_sec * 1000));
        if (err != ESP_OK) { e27_evk_http_stop(); goto restore_post; }
    }

    /* ── 读取响应体 ── */
    http_at_write_cmd("AT+QHTTPREAD");
    err = read_http_body(resp, (uint32_t)(timeout_sec * 1000));
    if (err != ESP_OK) { e27_evk_http_stop(); goto restore_post; }

    e27_evk_http_stop();

restore_post:
    /* 恢复 Content-Type */
    e27_evk_at_send("AT+QHTTPCFG=\"contenttype\",0", r, sizeof(r), E27_AT_TIMEOUT_MS);

    return err;
}

esp_err_t e27_evk_http_stop(void)
{
    char r[64];
    esp_err_t err = e27_evk_at_send("AT+QHTTPSTOP", r, sizeof(r), 10000);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "HTTP session stopped");
    }
    return err;
}

esp_err_t e27_evk_get_network_mode(char *mode_buf, size_t len)
{
    if (!mode_buf || len < 4) return ESP_ERR_INVALID_ARG;
    if (!s_uart_ok) return ESP_ERR_INVALID_STATE;

    char r[256];
    esp_err_t err = e27_evk_at_send("AT+QNWINFO", r, sizeof(r), E27_AT_TIMEOUT_MS);
    if (err != ESP_OK) {
        strlcpy(mode_buf, "--", len);
        return err;
    }

    /* +QNWINFO: <Act>,<oper>,<band>,<channel>
     * Act: "FDD LTE" / "TDD LTE" / "WCDMA" / "GSM" / "CAT-M1" / "CAT-NB1" */
    char *p = strstr(r, "+QNWINFO:");
    if (p) {
        char act[32] = {0};
        if (sscanf(p, "+QNWINFO: \"%31[^\"]\"", act) >= 1) {
            strlcpy(mode_buf, act, len);
            ESP_LOGI(TAG, "Network mode: %s", mode_buf);
            return ESP_OK;
        }
    }

    strlcpy(mode_buf, "LTE", len);
    return ESP_OK;
}
