#pragma once

#include "lvgl.h"

class VoiceStatusBar {
public:
    static VoiceStatusBar &instance();

    void attach(lv_obj_t *parent = nullptr);
    void setIdle();
    void setListening();
    void setRecognizing();
    void setExecuting(const char *text = nullptr);
    void showAwake();
    void showResult(const char *text);
    void showError(const char *text);

private:
    VoiceStatusBar();

    void setText(const char *text, bool auto_idle);
    static void idleTimerCb(lv_timer_t *timer);

    lv_obj_t *_bar;
    lv_obj_t *_icon;
    lv_obj_t *_label;
    lv_timer_t *_idle_timer;
};
