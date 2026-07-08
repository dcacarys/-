#pragma once

#include <stddef.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

class XiaozhiAgent {
public:
    static XiaozhiAgent &instance();

    void onWakeWord();
    bool onCommandId(int command_id, char *status, size_t status_len);
    bool onText(const char *text, char *status, size_t status_len);
    void onTimeout();
    void onError(const char *text);

private:
    XiaozhiAgent();
    static void wakeTask(void *arg);

    bool _awake;
    TaskHandle_t _wake_task;
};
