#include "VoiceStatusBar.hpp"

#include "cjk_font.h"
#include "esp_err.h"
#include "esp_log.h"

#include <stdio.h>

extern "C" esp_err_t esp_lv_adapter_lock(int32_t timeout_ms);
extern "C" void esp_lv_adapter_unlock(void);

static const char *TAG = "VoiceStatusBar";

VoiceStatusBar &VoiceStatusBar::instance()
{
    static VoiceStatusBar bar;
    return bar;
}

VoiceStatusBar::VoiceStatusBar()
    : _bar(nullptr)
    , _icon(nullptr)
    , _label(nullptr)
    , _idle_timer(nullptr)
{
}

void VoiceStatusBar::attach(lv_obj_t *parent)
{
    if (_bar) {
        return;
    }

    if (!parent) {
        parent = lv_layer_top();
    }

    _bar = lv_obj_create(parent);
    lv_obj_set_size(_bar, 390, 34);
    lv_obj_align(_bar, LV_ALIGN_TOP_LEFT, 34, 8);
    lv_obj_set_style_radius(_bar, 8, 0);
    lv_obj_set_style_border_width(_bar, 1, 0);
    lv_obj_set_style_border_color(_bar, lv_color_hex(0x3F4B5F), 0);
    lv_obj_set_style_bg_color(_bar, lv_color_hex(0x101722), 0);
    lv_obj_set_style_bg_opa(_bar, LV_OPA_90, 0);
    lv_obj_set_style_pad_left(_bar, 12, 0);
    lv_obj_set_style_pad_right(_bar, 12, 0);
    lv_obj_clear_flag(_bar, LV_OBJ_FLAG_SCROLLABLE);

    _icon = lv_label_create(_bar);
    lv_label_set_text(_icon, LV_SYMBOL_AUDIO);
    lv_obj_set_style_text_color(_icon, lv_color_hex(0x8FD3FF), 0);
    lv_obj_align(_icon, LV_ALIGN_LEFT_MID, 0, 0);

    _label = lv_label_create(_bar);
    lv_label_set_long_mode(_label, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_width(_label, 330);
    lv_obj_set_style_text_color(_label, lv_color_hex(0xF5F7FA), 0);
    lv_obj_set_style_text_font(_label, cjk_font_get(), 0);
    lv_obj_align_to(_label, _icon, LV_ALIGN_OUT_RIGHT_MID, 8, 0);
    lv_label_set_text(_label, "语音: 待命");

    _idle_timer = lv_timer_create(idleTimerCb, 12000, this);
    lv_timer_pause(_idle_timer);

    ESP_LOGI(TAG, "attached");
}

void VoiceStatusBar::setIdle()
{
    setText("语音: 待命", false);
}

void VoiceStatusBar::setListening()
{
    setText("语音: 等待唤醒", false);
}

void VoiceStatusBar::setRecognizing()
{
    setText("语音: 正在识别", false);
}

void VoiceStatusBar::setExecuting(const char *text)
{
    char buf[96];
    snprintf(buf, sizeof(buf), "语音: %s", (text && text[0]) ? text : "执行中");
    setText(buf, false);
}

void VoiceStatusBar::showAwake()
{
    setText("小智: 已唤醒", false);
}

void VoiceStatusBar::showResult(const char *text)
{
    char buf[128];
    snprintf(buf, sizeof(buf), "语音: %s", (text && text[0]) ? text : "已完成");
    setText(buf, true);
}

void VoiceStatusBar::showError(const char *text)
{
    char buf[128];
    snprintf(buf, sizeof(buf), "语音: %s", (text && text[0]) ? text : "未识别");
    setText(buf, true);
}

void VoiceStatusBar::setText(const char *text, bool auto_idle)
{
    if (esp_lv_adapter_lock(200) != ESP_OK) {
        ESP_LOGW(TAG, "display busy, skip status: %s", text ? text : "");
        return;
    }

    if (!_bar) {
        attach(nullptr);
    }

    if (_label) {
        lv_label_set_text(_label, text ? text : "");
    }
    if (_bar) {
        lv_obj_move_foreground(_bar);
    }

    if (_idle_timer) {
        if (auto_idle) {
            lv_timer_reset(_idle_timer);
            lv_timer_resume(_idle_timer);
        } else {
            lv_timer_pause(_idle_timer);
        }
    }

    esp_lv_adapter_unlock();
}

void VoiceStatusBar::idleTimerCb(lv_timer_t *timer)
{
    VoiceStatusBar *bar = static_cast<VoiceStatusBar *>(timer->user_data);
    if (!bar || !bar->_label) {
        return;
    }
    lv_label_set_text(bar->_label, "语音: 待命");
    lv_timer_pause(timer);
}
