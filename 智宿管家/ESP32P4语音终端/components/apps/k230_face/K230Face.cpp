/*
 * K230Face - UART2 controller for K230 face recognition.
 *
 * K230 side: UART1 GPIO3/GPIO4, 115200 8N1.
 * ESP32-P4 side: UART2 GPIO32/GPIO33, 115200 8N1.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "K230Face.hpp"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_err.h"
#include "esp_log.h"
#include "cjk_font.h"

static const char *TAG = "K230Face";

LV_IMG_DECLARE(img_app_k230_face);

#define K230_UART_NUM       UART_NUM_2
#define K230_UART_TX        GPIO_NUM_32
#define K230_UART_RX        GPIO_NUM_33
#define K230_UART_BAUD      115200
#define K230_UART_BUF       2048
#define LOG_TEXT_CAP        4096

#define C_BG                lv_color_hex(0x121218)
#define C_BAR               lv_color_hex(0x1A1A28)
#define C_PANEL             lv_color_hex(0x1E1E2C)
#define C_BTN               lv_color_hex(0x2A2A3A)
#define C_ACCENT            lv_color_hex(0x2195F6)
#define C_OK                lv_color_hex(0x4CAF50)
#define C_WARN              lv_color_hex(0xFF9800)
#define C_DIM               lv_color_hex(0x888888)
#define C_WHITE             lv_color_hex(0xFFFFFF)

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

K230Face::K230Face()
    : ESP_Brookesia_PhoneApp("K230 Face", &img_app_k230_face, true)
    , _top_bar(nullptr)
    , _status_label(nullptr)
    , _rx_area(nullptr)
    , _log_label(nullptr)
    , _name_input(nullptr)
    , _keyboard(nullptr)
    , _show_tx_btn(nullptr)
    , _refresh_timer(nullptr)
    , _lock(nullptr)
    , _rx_task(nullptr)
    , _uart_ready(false)
    , _running(false)
    , _paused(false)
    , _show_tx(true)
    , _log_len(0)
    , _rx_line_len(0)
    , _rx_bytes(0)
    , _tx_bytes(0)
{
    memset(_log_text, 0, sizeof(_log_text));
    memset(_rx_line, 0, sizeof(_rx_line));
    strlcpy(_mode, "unknown", sizeof(_mode));
    strlcpy(_last_result, "-", sizeof(_last_result));
    strlcpy(_register_name, "zhangsan", sizeof(_register_name));
}

K230Face::~K230Face() {}

bool K230Face::init(void)
{
    if (!_lock) {
        _lock = xSemaphoreCreateMutex();
    }
    return true;
}

bool K230Face::setupUart(void)
{
    if (_uart_ready) return true;

    uart_config_t cfg = {
        .baud_rate = K230_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    esp_err_t err = uart_driver_install(K230_UART_NUM, K230_UART_BUF, K230_UART_BUF, 0, NULL, 0);
    if (err == ESP_FAIL) {
        ESP_LOGW(TAG, "UART2 driver already installed, reuse it");
    } else if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "uart_driver_install failed: %s", esp_err_to_name(err));
        return false;
    }

    err = uart_param_config(K230_UART_NUM, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_param_config failed: %s", esp_err_to_name(err));
        return false;
    }

    err = uart_set_pin(K230_UART_NUM, K230_UART_TX, K230_UART_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_set_pin failed: %s", esp_err_to_name(err));
        return false;
    }

    uart_flush_input(K230_UART_NUM);
    _uart_ready = true;
    ESP_LOGI(TAG, "K230 UART ready: TX=GPIO32 RX=GPIO33 baud=%d", K230_UART_BAUD);
    return true;
}

bool K230Face::run(void)
{
    if (!setupUart()) return false;
    _running = true;
    _paused = false;
    buildUi();

    if (!_rx_task) {
        xTaskCreate(rxTask, "k230_face_rx", 4096, this, 6, &_rx_task);
    }
    if (!_refresh_timer) {
        _refresh_timer = lv_timer_create(refreshTimerCb, 200, this);
    }
    sendCommand("STATUS");
    return true;
}

bool K230Face::pause(void)
{
    _paused = true;
    if (_refresh_timer) {
        lv_timer_del(_refresh_timer);
        _refresh_timer = nullptr;
    }
    return true;
}

bool K230Face::resume(void)
{
    _paused = false;
    if (_running && !_refresh_timer) {
        _refresh_timer = lv_timer_create(refreshTimerCb, 200, this);
    }
    return true;
}

bool K230Face::back(void)
{
    return notifyCoreClosed();
}

bool K230Face::close(void)
{
    _running = false;
    _paused = false;
    if (_refresh_timer) {
        lv_timer_del(_refresh_timer);
        _refresh_timer = nullptr;
    }
    _top_bar = nullptr;
    _status_label = nullptr;
    _rx_area = nullptr;
    _log_label = nullptr;
    _name_input = nullptr;
    _keyboard = nullptr;
    _show_tx_btn = nullptr;
    return true;
}

void K230Face::buildUi(void)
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

    lv_obj_t *title = lv_label_create(_top_bar);
    lv_label_set_text(title, "K230 Face");
    lv_obj_set_style_text_color(title, C_WHITE, 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_center(title);

    _show_tx_btn = make_button(_top_bar, "TX", 46, 34, showTxToggleCb, this, C_ACCENT);
    lv_obj_align(_show_tx_btn, LV_ALIGN_RIGHT_MID, -90, 0);

    lv_obj_t *clear = make_button(_top_bar, "CLR", 72, 34, clearCb, this, lv_color_hex(0x3A3440));
    lv_obj_align(clear, LV_ALIGN_RIGHT_MID, -6, 0);

    _status_label = lv_label_create(root);
    lv_obj_set_style_text_color(_status_label, C_DIM, 0);
    lv_obj_set_style_text_font(_status_label, &lv_font_montserrat_14, 0);
    lv_obj_set_pos(_status_label, 12, 56);
    lv_label_set_text(_status_label, "UART2 115200 TX=GPIO32 RX=GPIO33");

    int margin = 10;
    int gap = 10;
    int content_y = 78;
    int content_h = ch - content_y - margin;
    int control_w = cw / 3;
    if (control_w < 240) control_w = 240;
    if (control_w > 320) control_w = 320;
    int log_w = cw - control_w - margin * 2 - gap;

    _rx_area = lv_obj_create(root);
    lv_obj_set_size(_rx_area, log_w, content_h);
    lv_obj_set_pos(_rx_area, margin, content_y);
    lv_obj_set_style_bg_color(_rx_area, C_PANEL, 0);
    lv_obj_set_style_border_width(_rx_area, 0, 0);
    lv_obj_set_style_radius(_rx_area, 8, 0);
    lv_obj_set_style_pad_all(_rx_area, 8, 0);
    lv_obj_set_scroll_dir(_rx_area, LV_DIR_VER);

    _log_label = lv_label_create(_rx_area);
    lv_obj_set_width(_log_label, log_w - 20);
    lv_label_set_long_mode(_log_label, LV_LABEL_LONG_WRAP);
    lv_label_set_recolor(_log_label, true);
    lv_label_set_text(_log_label, "");
    lv_obj_set_style_text_color(_log_label, C_WHITE, 0);
    lv_obj_set_style_text_font(_log_label, &lv_font_montserrat_14, 0);
    lv_obj_align(_log_label, LV_ALIGN_TOP_LEFT, 0, 0);

    lv_obj_t *panel = lv_obj_create(root);
    lv_obj_set_size(panel, control_w, content_h);
    lv_obj_set_pos(panel, margin + log_w + gap, content_y);
    lv_obj_set_style_bg_color(panel, C_PANEL, 0);
    lv_obj_set_style_border_width(panel, 0, 0);
    lv_obj_set_style_radius(panel, 8, 0);
    lv_obj_set_style_pad_all(panel, 10, 0);
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);

    int bw = control_w - 20;
    int y = 0;
    lv_obj_t *rec = make_button(panel, "REC", bw, 46, commandCb, this, C_OK);
    lv_obj_set_pos(rec, 0, y);
    y += 54;

    lv_obj_t *stop = make_button(panel, "STOP", bw, 46, commandCb, this, C_WARN);
    lv_obj_set_pos(stop, 0, y);
    y += 54;

    lv_obj_t *status = make_button(panel, "STATUS", bw, 46, commandCb, this, C_BTN);
    lv_obj_set_pos(status, 0, y);
    y += 62;

    lv_obj_t *name_lbl = lv_label_create(panel);
    lv_label_set_text(name_lbl, "Register name");
    lv_obj_set_style_text_color(name_lbl, C_DIM, 0);
    lv_obj_set_style_text_font(name_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_pos(name_lbl, 0, y);
    y += 24;

    _name_input = lv_textarea_create(panel);
    lv_obj_set_size(_name_input, bw, 44);
    lv_obj_set_pos(_name_input, 0, y);
    lv_textarea_set_one_line(_name_input, true);
    lv_textarea_set_text(_name_input, _register_name);
    lv_textarea_set_placeholder_text(_name_input, "user name");
    lv_textarea_set_max_length(_name_input, 31);
    lv_obj_add_event_cb(_name_input, nameInputCb, LV_EVENT_ALL, this);
    lv_obj_set_style_bg_color(_name_input, lv_color_hex(0x252536), 0);
    lv_obj_set_style_text_color(_name_input, C_WHITE, 0);
    lv_obj_set_style_border_width(_name_input, 0, 0);
    lv_obj_set_style_radius(_name_input, 7, 0);
    y += 54;

    lv_obj_t *reg = make_button(panel, "REG", bw, 46, registerCb, this, C_ACCENT);
    lv_obj_set_pos(reg, 0, y);
    y += 62;

    lv_obj_t *hint = lv_label_create(panel);
    lv_label_set_text(hint, "K230 UART1: GPIO3/4\nESP TX/RX: GPIO32/33\nCommands end with \\n");
    lv_obj_set_width(hint, bw);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(hint, C_DIM, 0);
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_14, 0);
    lv_obj_set_pos(hint, 0, y);

    _keyboard = lv_keyboard_create(root);
    lv_obj_set_size(_keyboard, cw, ch / 3);
    lv_obj_align(_keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(_keyboard, _name_input);
    lv_obj_add_flag(_keyboard, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(_keyboard, nameInputCb, LV_EVENT_ALL, this);
}

void K230Face::appendLog(const char *tag, const char *color, const char *data, size_t len)
{
    if (!tag || !color || !data || len == 0) return;
    if (_lock) xSemaphoreTake(_lock, portMAX_DELAY);

    size_t need = len + 32;
    while (_log_len + need >= LOG_TEXT_CAP - 1 && _log_len > 0) {
        char *next = strchr(_log_text + 1, '\n');
        size_t drop = next ? (size_t)(next - _log_text + 1) : LOG_TEXT_CAP / 4;
        if (drop > _log_len) drop = _log_len;
        memmove(_log_text, _log_text + drop, _log_len - drop);
        _log_len -= drop;
        _log_text[_log_len] = '\0';
    }

    char line[512];
    int prefix_len = snprintf(line, sizeof(line), "#%s %s: ", color, tag);
    if (prefix_len < 0) prefix_len = 0;
    if (prefix_len >= (int)sizeof(line)) prefix_len = sizeof(line) - 1;
    size_t line_len = (size_t)prefix_len;

    for (size_t i = 0; i < len; i++) {
        char c = data[i];
        if (c == '\r') continue;

        if (c == '\n' || line_len >= sizeof(line) - 4) {
            if (_log_len + line_len + 2 < LOG_TEXT_CAP) {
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

    if (line_len > (size_t)prefix_len && _log_len + line_len + 2 < LOG_TEXT_CAP) {
        memcpy(_log_text + _log_len, line, line_len);
        _log_len += line_len;
        memcpy(_log_text + _log_len, "#\n", 2);
        _log_len += 2;
        _log_text[_log_len] = '\0';
    }

    if (_lock) xSemaphoreGive(_lock);
}

void K230Face::appendRx(const char *data, size_t len)
{
    if (!data || len == 0) return;
    appendLog("RX", "4CAF50", data, len);

    if (_lock) xSemaphoreTake(_lock, portMAX_DELAY);
    for (size_t i = 0; i < len; i++) {
        char c = data[i];
        if (c == '\r') continue;
        if (c == '\n' || _rx_line_len >= sizeof(_rx_line) - 1) {
            if (_rx_line_len > 0) {
                _rx_line[_rx_line_len] = '\0';
                char line[128];
                size_t line_len = _rx_line_len;
                strlcpy(line, _rx_line, sizeof(line));
                _rx_line_len = 0;
                _rx_line[0] = '\0';
                if (_lock) xSemaphoreGive(_lock);
                parseRxLine(line, line_len);
                if (_lock) xSemaphoreTake(_lock, portMAX_DELAY);
            }
            continue;
        }
        _rx_line[_rx_line_len++] = c;
    }

    _rx_bytes += len;
    if (_lock) xSemaphoreGive(_lock);
}

void K230Face::parseRxLine(const char *line, size_t len)
{
    if (!line || len == 0) return;
    if (_lock) xSemaphoreTake(_lock, portMAX_DELAY);
    if (strncmp(line, "MODE:", 5) == 0) {
        strlcpy(_mode, line + 5, sizeof(_mode));
    } else if (strncmp(line, "name:", 5) == 0 ||
               strncmp(line, "unknown", 7) == 0 ||
               strncmp(line, "REG_OK:", 7) == 0 ||
               strncmp(line, "REG_FAIL:", 9) == 0 ||
               strcmp(line, "data") == 0) {
        strlcpy(_last_result, line, sizeof(_last_result));
    }
    if (_lock) xSemaphoreGive(_lock);
}

void K230Face::clearLog(void)
{
    if (_lock) xSemaphoreTake(_lock, portMAX_DELAY);
    _log_len = 0;
    _log_text[0] = '\0';
    _rx_line_len = 0;
    _rx_line[0] = '\0';
    _rx_bytes = 0;
    _tx_bytes = 0;
    strlcpy(_last_result, "-", sizeof(_last_result));
    if (_lock) xSemaphoreGive(_lock);
    refreshUi();
}

void K230Face::refreshUi(void)
{
    if (!_rx_area || !_status_label) return;

    char local[LOG_TEXT_CAP];
    char mode[24];
    char result[96];
    uint32_t rx_bytes = 0;
    uint32_t tx_bytes = 0;

    if (_lock) xSemaphoreTake(_lock, portMAX_DELAY);
    strlcpy(local, _log_text, sizeof(local));
    strlcpy(mode, _mode, sizeof(mode));
    strlcpy(result, _last_result, sizeof(result));
    rx_bytes = _rx_bytes;
    tx_bytes = _tx_bytes;
    if (_lock) xSemaphoreGive(_lock);

    if (_log_label) {
        lv_label_set_text(_log_label, local);
        lv_obj_update_layout(_log_label);
        lv_obj_scroll_to_y(_rx_area, lv_obj_get_height(_log_label), LV_ANIM_OFF);
    }

    char status[160];
    snprintf(status, sizeof(status), "UART2 GPIO32/33  Mode:%s  RX:%lu TX:%lu  Last:%s",
             mode, (unsigned long)rx_bytes, (unsigned long)tx_bytes, result);
    lv_label_set_text(_status_label, status);
}

void K230Face::sendCommand(const char *cmd)
{
    if (!cmd || !cmd[0] || !_uart_ready) return;
    uart_write_bytes(K230_UART_NUM, cmd, strlen(cmd));
    uart_write_bytes(K230_UART_NUM, "\n", 1);

    if (_show_tx) {
        appendLog("TX", "2195F6", cmd, strlen(cmd));
    }

    if (_lock) xSemaphoreTake(_lock, portMAX_DELAY);
    _tx_bytes += strlen(cmd) + 1;
    if (_lock) xSemaphoreGive(_lock);
}

void K230Face::sendRegisterCommand(void)
{
    const char *raw = _name_input ? lv_textarea_get_text(_name_input) : "";
    saveRegisterName(raw);

    char cmd[80];
    snprintf(cmd, sizeof(cmd), "REG:%s", _register_name);
    sendCommand(cmd);
}

void K230Face::saveRegisterName(const char *raw)
{
    if (!raw || !raw[0]) {
        raw = "user";
    }

    char name[64];
    size_t out = 0;
    for (size_t i = 0; raw[i] != '\0' && out < sizeof(name) - 1; i++) {
        char c = raw[i];
        if (isalnum((unsigned char)c) || c == '_' || c == '-') {
            name[out++] = c;
        } else {
            name[out++] = '_';
        }
    }
    name[out] = '\0';
    if (out == 0) strlcpy(name, "user", sizeof(name));

    strlcpy(_register_name, name, sizeof(_register_name));
    if (_name_input && strcmp(lv_textarea_get_text(_name_input), _register_name) != 0) {
        lv_textarea_set_text(_name_input, _register_name);
    }
}

void K230Face::rxTask(void *arg)
{
    K230Face *app = (K230Face *)arg;
    uint8_t buf[128];

    while (app && app->_running) {
        if (app->_paused) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        int n = uart_read_bytes(K230_UART_NUM, buf, sizeof(buf), pdMS_TO_TICKS(100));
        if (n > 0) {
            app->appendRx((const char *)buf, (size_t)n);
        }
    }
    if (app) app->_rx_task = nullptr;
    vTaskDelete(NULL);
}

void K230Face::backCb(lv_event_t *e)
{
    K230Face *app = (K230Face *)lv_event_get_user_data(e);
    if (app) app->back();
}

void K230Face::clearCb(lv_event_t *e)
{
    K230Face *app = (K230Face *)lv_event_get_user_data(e);
    if (app) app->clearLog();
}

void K230Face::showTxToggleCb(lv_event_t *e)
{
    K230Face *app = (K230Face *)lv_event_get_user_data(e);
    if (!app || !app->_show_tx_btn) return;
    app->_show_tx = !app->_show_tx;
    lv_obj_set_style_bg_color(app->_show_tx_btn,
                              app->_show_tx ? C_ACCENT : lv_color_hex(0x3A3440),
                              0);
}

void K230Face::commandCb(lv_event_t *e)
{
    K230Face *app = (K230Face *)lv_event_get_user_data(e);
    lv_obj_t *btn = lv_event_get_target(e);
    lv_obj_t *label = btn ? lv_obj_get_child(btn, 0) : nullptr;
    const char *cmd = label ? lv_label_get_text(label) : nullptr;
    if (app && cmd && cmd[0]) {
        app->sendCommand(cmd);
    }
}

void K230Face::registerCb(lv_event_t *e)
{
    K230Face *app = (K230Face *)lv_event_get_user_data(e);
    if (app) app->sendRegisterCommand();
}

void K230Face::nameInputCb(lv_event_t *e)
{
    K230Face *app = (K230Face *)lv_event_get_user_data(e);
    if (!app || !app->_keyboard || !app->_name_input) {
        return;
    }

    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *target = lv_event_get_target(e);

    if (target == app->_name_input && (code == LV_EVENT_FOCUSED || code == LV_EVENT_CLICKED)) {
        lv_keyboard_set_textarea(app->_keyboard, app->_name_input);
        lv_obj_clear_flag(app->_keyboard, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(app->_keyboard);
    } else if (target == app->_name_input && code == LV_EVENT_DEFOCUSED) {
        app->saveRegisterName(lv_textarea_get_text(app->_name_input));
        lv_obj_add_flag(app->_keyboard, LV_OBJ_FLAG_HIDDEN);
    } else if (code == LV_EVENT_READY) {
        app->saveRegisterName(lv_textarea_get_text(app->_name_input));
        lv_obj_add_flag(app->_keyboard, LV_OBJ_FLAG_HIDDEN);
        lv_keyboard_set_textarea(app->_keyboard, nullptr);
        lv_obj_clear_state(app->_name_input, LV_STATE_FOCUSED);
    } else if (code == LV_EVENT_CANCEL) {
        lv_obj_add_flag(app->_keyboard, LV_OBJ_FLAG_HIDDEN);
        lv_keyboard_set_textarea(app->_keyboard, nullptr);
        lv_obj_clear_state(app->_name_input, LV_STATE_FOCUSED);
    }
}

void K230Face::refreshTimerCb(lv_timer_t *t)
{
    K230Face *app = (K230Face *)t->user_data;
    if (app && !app->_paused) app->refreshUi();
}
