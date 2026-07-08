/*
 * SerialConsole - UART2 monitor and simple sender.
 *
 * Uses GPIO32 as TX and GPIO33 as RX.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "SerialConsole.hpp"

#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_err.h"
#include "esp_log.h"
#include "cjk_font.h"

static const char *TAG = "SerialConsole";

LV_IMG_DECLARE(img_app_serial_console);

#define SERIAL_UART_NUM       UART_NUM_2
#define SERIAL_UART_TX        GPIO_NUM_32
#define SERIAL_UART_RX        GPIO_NUM_33
#define SERIAL_UART_BAUD      115200
#define SERIAL_UART_BUF       2048
#define RX_TEXT_CAP           4096

#define C_BG                  lv_color_hex(0x121218)
#define C_BAR                 lv_color_hex(0x1A1A28)
#define C_PANEL               lv_color_hex(0x1E1E2C)
#define C_BTN                 lv_color_hex(0x2A2A3A)
#define C_ACCENT              lv_color_hex(0x2195F6)
#define C_OK                  lv_color_hex(0x4CAF50)
#define C_ERR                 lv_color_hex(0xF44336)
#define C_DIM                 lv_color_hex(0x888888)
#define C_WHITE               lv_color_hex(0xFFFFFF)

static void style_btn(lv_obj_t *btn, lv_color_t color)
{
    lv_obj_set_style_bg_color(btn, color, 0);
    lv_obj_set_style_radius(btn, 6, 0);
    lv_obj_set_style_border_width(btn, 0, 0);
}

static lv_obj_t *make_button(lv_obj_t *parent, const char *text, int w, int h,
                             lv_event_cb_t cb, void *user_data, lv_color_t color)
{
    lv_obj_t *btn = lv_btn_create(parent);
    lv_obj_set_size(btn, w, h);
    style_btn(btn, color);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user_data);

    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_color(label, C_WHITE, 0);
    lv_obj_set_style_text_font(label, cjk_font_get(), 0);
    lv_obj_center(label);
    return btn;
}

SerialConsole::SerialConsole()
    : ESP_Brookesia_PhoneApp("Serial", &img_app_serial_console, true)
    , _top_bar(nullptr)
    , _title_label(nullptr)
    , _rx_area(nullptr)
    , _log_label(nullptr)
    , _input(nullptr)
    , _show_tx_btn(nullptr)
    , _keypad(nullptr)
    , _status_label(nullptr)
    , _refresh_timer(nullptr)
    , _lock(nullptr)
    , _rx_task(nullptr)
    , _uart_ready(false)
    , _running(false)
    , _paused(false)
    , _show_tx(true)
    , _log_len(0)
    , _rx_bytes(0)
    , _tx_bytes(0)
{
    memset(_log_text, 0, sizeof(_log_text));
}

SerialConsole::~SerialConsole() {}

bool SerialConsole::init(void)
{
    if (!_lock) {
        _lock = xSemaphoreCreateMutex();
    }
    return true;
}

bool SerialConsole::setupUart(void)
{
    if (_uart_ready) return true;

    uart_config_t cfg = {
        .baud_rate = SERIAL_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    esp_err_t err = uart_driver_install(SERIAL_UART_NUM, SERIAL_UART_BUF, SERIAL_UART_BUF, 0, NULL, 0);
    if (err == ESP_FAIL) {
        ESP_LOGW(TAG, "UART2 driver already installed, reuse it");
    } else if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "uart_driver_install failed: %s", esp_err_to_name(err));
        return false;
    }

    err = uart_param_config(SERIAL_UART_NUM, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_param_config failed: %s", esp_err_to_name(err));
        return false;
    }

    err = uart_set_pin(SERIAL_UART_NUM, SERIAL_UART_TX, SERIAL_UART_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_set_pin failed: %s", esp_err_to_name(err));
        return false;
    }

    uart_flush_input(SERIAL_UART_NUM);
    _uart_ready = true;
    ESP_LOGI(TAG, "UART2 ready: TX=GPIO32 RX=GPIO33 baud=%d", SERIAL_UART_BAUD);
    return true;
}

bool SerialConsole::run(void)
{
    if (!setupUart()) return false;
    _running = true;
    _paused = false;
    buildUi();

    if (!_rx_task) {
        xTaskCreate(rxTask, "serial_rx", 4096, this, 6, &_rx_task);
    }
    if (!_refresh_timer) {
        _refresh_timer = lv_timer_create(refreshTimerCb, 200, this);
    }
    return true;
}

bool SerialConsole::pause(void)
{
    _paused = true;
    if (_refresh_timer) {
        lv_timer_del(_refresh_timer);
        _refresh_timer = nullptr;
    }
    return true;
}

bool SerialConsole::resume(void)
{
    _paused = false;
    if (_running && !_refresh_timer) {
        _refresh_timer = lv_timer_create(refreshTimerCb, 200, this);
    }
    return true;
}

bool SerialConsole::back(void)
{
    return notifyCoreClosed();
}

bool SerialConsole::close(void)
{
    _running = false;
    _paused = false;
    if (_refresh_timer) {
        lv_timer_del(_refresh_timer);
        _refresh_timer = nullptr;
    }
    _top_bar = nullptr;
    _title_label = nullptr;
    _rx_area = nullptr;
    _log_label = nullptr;
    _input = nullptr;
    _show_tx_btn = nullptr;
    _keypad = nullptr;
    _status_label = nullptr;
    return true;
}

void SerialConsole::buildUi(void)
{
    lv_area_t a = getVisualArea();
    int cw = a.x2 - a.x1;
    int ch = a.y2 - a.y1;

    lv_obj_t *root = lv_obj_create(lv_scr_act());
    lv_obj_set_size(root, cw, ch);
    lv_obj_set_pos(root, a.x1, a.y1);
    lv_obj_set_style_bg_color(root, C_BG, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_radius(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    _top_bar = lv_obj_create(root);
    lv_obj_set_size(_top_bar, cw, 50);
    lv_obj_set_pos(_top_bar, 0, 0);
    lv_obj_set_style_bg_color(_top_bar, C_BAR, 0);
    lv_obj_set_style_border_width(_top_bar, 0, 0);
    lv_obj_set_style_radius(_top_bar, 0, 0);
    lv_obj_clear_flag(_top_bar, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *back = make_button(_top_bar, "\xe5\x9b\x9e\xe9\x80\x80", 78, 34, backCb, this, C_BTN);
    lv_obj_align(back, LV_ALIGN_LEFT_MID, 6, 0);

    _title_label = lv_label_create(_top_bar);
    lv_label_set_text(_title_label, "\xe4\xb8\xb2\xe5\x8f\xa3\xe8\xb0\x83\xe8\xaf\x95");
    lv_obj_set_style_text_color(_title_label, C_WHITE, 0);
    lv_obj_set_style_text_font(_title_label, cjk_font_get(), 0);
    lv_obj_center(_title_label);

    _show_tx_btn = make_button(_top_bar, "TX", 46, 34, showTxToggleCb, this, C_ACCENT);
    lv_obj_align(_show_tx_btn, LV_ALIGN_RIGHT_MID, -90, 0);

    lv_obj_t *clear = make_button(_top_bar, "CLR", 72, 34, clearCb, this, lv_color_hex(0x3A3440));
    lv_obj_align(clear, LV_ALIGN_RIGHT_MID, -6, 0);

    _status_label = lv_label_create(root);
    lv_obj_set_style_text_color(_status_label, C_DIM, 0);
    lv_obj_set_style_text_font(_status_label, &lv_font_montserrat_14, 0);
    lv_obj_set_pos(_status_label, 12, 56);
    lv_label_set_text(_status_label, "UART2 115200 TX=GPIO32 RX=GPIO33");

    int content_y = 78;
    int margin = 10;
    int gap = 8;
    int keypad_w = cw / 3;
    if (keypad_w < 190) keypad_w = 190;
    if (keypad_w > 280) keypad_w = 280;
    if (cw < 560) keypad_w = cw * 44 / 100;
    int left_w = cw - keypad_w - margin * 2 - gap;
    int keypad_x = margin + left_w + gap;
    int content_h = ch - content_y - margin;
    int input_h = 44;
    int quick_h = 38;
    int rx_h = content_h - input_h - quick_h - 24;
    if (rx_h < 150) rx_h = 150;

    _rx_area = lv_obj_create(root);
    lv_obj_set_size(_rx_area, left_w, rx_h);
    lv_obj_set_pos(_rx_area, margin, content_y);
    lv_obj_set_style_bg_color(_rx_area, C_PANEL, 0);
    lv_obj_set_style_border_width(_rx_area, 0, 0);
    lv_obj_set_style_radius(_rx_area, 8, 0);
    lv_obj_set_style_pad_all(_rx_area, 8, 0);
    lv_obj_set_scroll_dir(_rx_area, LV_DIR_VER);

    _log_label = lv_label_create(_rx_area);
    lv_obj_set_width(_log_label, left_w - 20);
    lv_label_set_long_mode(_log_label, LV_LABEL_LONG_WRAP);
    lv_label_set_recolor(_log_label, true);
    lv_label_set_text(_log_label, "");
    lv_obj_set_style_text_color(_log_label, C_WHITE, 0);
    lv_obj_set_style_text_font(_log_label, &lv_font_montserrat_14, 0);
    lv_obj_align(_log_label, LV_ALIGN_TOP_LEFT, 0, 0);

    int input_y = content_y + rx_h + 8;
    _input = lv_textarea_create(root);
    lv_obj_set_size(_input, left_w - 92, input_h);
    lv_obj_set_pos(_input, margin, input_y);
    lv_textarea_set_one_line(_input, true);
    lv_textarea_set_placeholder_text(_input, "text, use \\r \\n");
    lv_obj_set_style_bg_color(_input, lv_color_hex(0x252536), 0);
    lv_obj_set_style_text_color(_input, C_WHITE, 0);
    lv_obj_set_style_border_width(_input, 0, 0);
    lv_obj_set_style_radius(_input, 7, 0);
    lv_obj_t *send = make_button(root, "\xe5\x8f\x91\xe9\x80\x81", 84, input_h, sendCb, this, C_ACCENT);
    lv_obj_set_pos(send, margin + left_w - 84, input_y);

    static const char *quick[] = { "PING", "HELLO", "0", "1" };
    int qy = input_y + input_h + 8;
    int qw = (left_w - 3 * gap) / 4;
    for (int i = 0; i < 4; i++) {
        lv_obj_t *btn = make_button(root, quick[i], qw, quick_h, quickSendCb, this, C_BTN);
        lv_obj_set_pos(btn, margin + i * (qw + gap), qy);
    }

    static const char *keypad_map[] = {
        "1", "2", "3", "4", "5", "\n",
        "6", "7", "8", "9", "0", "\n",
        "A", "B", "C", "D", "E", "\n",
        "F", "G", "H", "I", "J", "\n",
        "K", "L", "M", "N", "O", "\n",
        "P", "Q", "R", "S", "T", "\n",
        "U", "V", "W", "X", "Y", "\n",
        "Z", "\\r", "\\n", "SP", "DEL", "\n",
        "SEND", ""
    };

    _keypad = lv_btnmatrix_create(root);
    lv_obj_set_size(_keypad, keypad_w, content_h);
    lv_obj_set_pos(_keypad, keypad_x, content_y);
    lv_btnmatrix_set_map(_keypad, keypad_map);
    lv_obj_add_event_cb(_keypad, keypadCb, LV_EVENT_VALUE_CHANGED, this);
    lv_obj_set_style_bg_color(_keypad, C_PANEL, 0);
    lv_obj_set_style_border_width(_keypad, 0, 0);
    lv_obj_set_style_radius(_keypad, 8, 0);
    lv_obj_set_style_pad_all(_keypad, 6, 0);
    lv_obj_set_style_pad_row(_keypad, 4, 0);
    lv_obj_set_style_pad_column(_keypad, 4, 0);
    lv_obj_set_style_bg_color(_keypad, C_BTN, LV_PART_ITEMS);
    lv_obj_set_style_text_color(_keypad, C_WHITE, LV_PART_ITEMS);
    lv_obj_set_style_text_font(_keypad, &lv_font_montserrat_14, LV_PART_ITEMS);
}

void SerialConsole::appendRx(const char *data, size_t len)
{
    if (!data || len == 0) return;
    appendLog("RX", "4CAF50", data, len);

    if (_lock) xSemaphoreTake(_lock, portMAX_DELAY);
    _rx_bytes += len;
    if (_lock) xSemaphoreGive(_lock);
}

void SerialConsole::appendLog(const char *tag, const char *color, const char *data, size_t len)
{
    if (!tag || !color || !data || len == 0) return;
    if (_lock) xSemaphoreTake(_lock, portMAX_DELAY);

    size_t need = len + 32;
    while (_log_len + need >= RX_TEXT_CAP - 1 && _log_len > 0) {
        char *next = strchr(_log_text + 1, '\n');
        size_t drop = next ? (size_t)(next - _log_text + 1) : RX_TEXT_CAP / 4;
        if (drop > _log_len) drop = _log_len;
        memmove(_log_text, _log_text + drop, _log_len - drop);
        _log_len -= drop;
        _log_text[_log_len] = '\0';
    }

    char line[512];
    size_t line_len = 0;
    int prefix_len = snprintf(line, sizeof(line), "#%s %s: ", color, tag);
    if (prefix_len < 0) prefix_len = 0;
    if (prefix_len >= (int)sizeof(line)) prefix_len = sizeof(line) - 1;
    line_len = (size_t)prefix_len;

    for (size_t i = 0; i < len; i++) {
        char c = data[i];

        if (c == '\r') {
            continue;
        }

        if (c == '\n' || line_len >= sizeof(line) - 4) {
            if (_log_len + line_len + 2 < RX_TEXT_CAP) {
                memcpy(_log_text + _log_len, line, line_len);
                _log_len += line_len;
                memcpy(_log_text + _log_len, "#\n", 2);
                _log_len += 2;
                _log_text[_log_len] = '\0';
            }
            prefix_len = snprintf(line, sizeof(line), "#%s %s: ", color, tag);
            if (prefix_len < 0) prefix_len = 0;
            if (prefix_len >= (int)sizeof(line)) prefix_len = sizeof(line) - 1;
            line_len = (size_t)prefix_len;
            if (c == '\n') continue;
        }

        if (c == '\t' || isprint((unsigned char)c)) {
            line[line_len++] = (c == '#') ? '?' : c;
        } else {
            line[line_len++] = '.';
        }
    }

    if (line_len > (size_t)prefix_len && _log_len + line_len + 2 < RX_TEXT_CAP) {
        memcpy(_log_text + _log_len, line, line_len);
        _log_len += line_len;
        memcpy(_log_text + _log_len, "#\n", 2);
        _log_len += 2;
        _log_text[_log_len] = '\0';
    }

    if (_lock) xSemaphoreGive(_lock);
}

void SerialConsole::clearRx(void)
{
    if (_lock) xSemaphoreTake(_lock, portMAX_DELAY);
    _log_len = 0;
    _log_text[0] = '\0';
    _rx_bytes = 0;
    _tx_bytes = 0;
    if (_lock) xSemaphoreGive(_lock);
    refreshUi();
}

void SerialConsole::refreshUi(void)
{
    if (!_rx_area || !_status_label) return;

    char local[RX_TEXT_CAP];
    uint32_t rx_bytes = 0;
    uint32_t tx_bytes = 0;
    if (_lock) xSemaphoreTake(_lock, portMAX_DELAY);
    strlcpy(local, _log_text, sizeof(local));
    rx_bytes = _rx_bytes;
    tx_bytes = _tx_bytes;
    if (_lock) xSemaphoreGive(_lock);

    if (_log_label) {
        lv_label_set_text(_log_label, local);
        lv_obj_update_layout(_log_label);
        lv_obj_scroll_to_y(_rx_area, lv_obj_get_height(_log_label), LV_ANIM_OFF);
    }

    char status[96];
    snprintf(status, sizeof(status), "UART2 115200 TX=GPIO32 RX=GPIO33   RX:%lu TX:%lu",
             (unsigned long)rx_bytes, (unsigned long)tx_bytes);
    lv_label_set_text(_status_label, status);
}

void SerialConsole::sendText(const char *text, bool append_newline)
{
    if (!text || !text[0] || !_uart_ready) return;

    uart_write_bytes(SERIAL_UART_NUM, text, strlen(text));
    if (append_newline) {
        uart_write_bytes(SERIAL_UART_NUM, "\r\n", 2);
    }

    if (_show_tx) {
        appendLog("TX", "2195F6", text, strlen(text));
    }

    if (_lock) xSemaphoreTake(_lock, portMAX_DELAY);
    _tx_bytes += strlen(text) + (append_newline ? 2 : 0);
    if (_lock) xSemaphoreGive(_lock);
}

void SerialConsole::sendEscapedText(const char *text)
{
    if (!text || !text[0] || !_uart_ready) return;

    char out[512];
    size_t out_len = 0;
    for (size_t i = 0; text[i] != '\0' && out_len < sizeof(out); i++) {
        if (text[i] == '\\' && text[i + 1] == 'r') {
            out[out_len++] = '\r';
            i++;
        } else if (text[i] == '\\' && text[i + 1] == 'n') {
            out[out_len++] = '\n';
            i++;
        } else {
            out[out_len++] = text[i];
        }
    }

    if (out_len == 0) return;
    uart_write_bytes(SERIAL_UART_NUM, out, out_len);

    if (_show_tx) {
        appendLog("TX", "2195F6", text, strlen(text));
    }

    if (_lock) xSemaphoreTake(_lock, portMAX_DELAY);
    _tx_bytes += out_len;
    if (_lock) xSemaphoreGive(_lock);
}

void SerialConsole::rxTask(void *arg)
{
    SerialConsole *app = (SerialConsole *)arg;
    uint8_t buf[128];

    while (app && app->_running) {
        if (app->_paused) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        int n = uart_read_bytes(SERIAL_UART_NUM, buf, sizeof(buf), pdMS_TO_TICKS(100));
        if (n > 0) {
            app->appendRx((const char *)buf, (size_t)n);
        }
    }
    if (app) app->_rx_task = nullptr;
    vTaskDelete(NULL);
}

void SerialConsole::backCb(lv_event_t *e)
{
    SerialConsole *app = (SerialConsole *)lv_event_get_user_data(e);
    if (app) app->back();
}

void SerialConsole::refreshTimerCb(lv_timer_t *t)
{
    SerialConsole *app = (SerialConsole *)t->user_data;
    if (app && !app->_paused) app->refreshUi();
}

void SerialConsole::sendCb(lv_event_t *e)
{
    SerialConsole *app = (SerialConsole *)lv_event_get_user_data(e);
    if (!app || !app->_input) return;
    app->sendEscapedText(lv_textarea_get_text(app->_input));
    lv_textarea_set_text(app->_input, "");
}

void SerialConsole::clearCb(lv_event_t *e)
{
    SerialConsole *app = (SerialConsole *)lv_event_get_user_data(e);
    if (app) app->clearRx();
}

void SerialConsole::quickSendCb(lv_event_t *e)
{
    SerialConsole *app = (SerialConsole *)lv_event_get_user_data(e);
    lv_obj_t *btn = lv_event_get_target(e);
    lv_obj_t *label = lv_obj_get_child(btn, 0);
    const char *text = label ? lv_label_get_text(label) : NULL;
    if (app && text && text[0]) {
        app->sendText(text, true);
    }
}

void SerialConsole::showTxToggleCb(lv_event_t *e)
{
    SerialConsole *app = (SerialConsole *)lv_event_get_user_data(e);
    if (!app || !app->_show_tx_btn) return;

    app->_show_tx = !app->_show_tx;
    lv_obj_set_style_bg_color(app->_show_tx_btn,
                              app->_show_tx ? C_ACCENT : lv_color_hex(0x3A3440),
                              0);
}

void SerialConsole::keypadCb(lv_event_t *e)
{
    SerialConsole *app = (SerialConsole *)lv_event_get_user_data(e);
    lv_obj_t *matrix = lv_event_get_target(e);
    if (!app || !app->_input || !matrix) return;

    uint16_t id = lv_btnmatrix_get_selected_btn(matrix);
    const char *text = lv_btnmatrix_get_btn_text(matrix, id);
    if (!text) return;

    if (strcmp(text, "SEND") == 0) {
        app->sendEscapedText(lv_textarea_get_text(app->_input));
        lv_textarea_set_text(app->_input, "");
    } else if (strcmp(text, "DEL") == 0) {
        lv_textarea_del_char(app->_input);
    } else if (strcmp(text, "SP") == 0) {
        lv_textarea_add_text(app->_input, " ");
    } else {
        lv_textarea_add_text(app->_input, text);
    }
}
