#include "XiaozhiAgent.hpp"

#include "VoiceAction.hpp"
#include "VoiceFeedback.hpp"
#include "VoiceStatusBar.hpp"
#include "GlobalVoiceControl.hpp"
#include "XiaozhiCloudAgent.hpp"

#include "esp_heap_caps.h"
#include "esp_log.h"

#include <stdio.h>

static const char *TAG = "XiaozhiAgent";
static constexpr uint32_t XIAOZHI_WAKE_STACK = 16 * 1024;
static constexpr uint32_t XIAOZHI_WAKE_STACK_FALLBACK = 10 * 1024;

XiaozhiAgent &XiaozhiAgent::instance()
{
    static XiaozhiAgent agent;
    return agent;
}

XiaozhiAgent::XiaozhiAgent()
    : _awake(false)
    , _wake_task(nullptr)
{
}

void XiaozhiAgent::onWakeWord()
{
    _awake = true;
    if (_wake_task) {
        ESP_LOGW(TAG, "wake task already running");
        return;
    }

    BaseType_t ret = xTaskCreatePinnedToCoreWithCaps(
        wakeTask,
        "xiaozhi_wake",
        XIAOZHI_WAKE_STACK,
        this,
        5,
        &_wake_task,
        0,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
    );

    if (ret != pdPASS) {
        ESP_LOGW(TAG, "failed to create PSRAM wake task, fallback internal stack. largest internal=%u psram=%u",
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        ret = xTaskCreatePinnedToCore(
            wakeTask,
            "xiaozhi_wake",
            XIAOZHI_WAKE_STACK_FALLBACK,
            this,
            5,
            &_wake_task,
            0
        );
    }

    if (ret != pdPASS) {
        _wake_task = nullptr;
        ESP_LOGE(TAG, "failed to create wake task. largest internal=%u psram=%u",
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    }
}

bool XiaozhiAgent::onCommandId(int command_id, char *status, size_t status_len)
{
    _awake = false;
    return VoiceAction::instance().executeCommandId(command_id, status, status_len);
}

bool XiaozhiAgent::onText(const char *text, char *status, size_t status_len)
{
    _awake = false;
    if (VoiceAction::instance().executeText(text, status, status_len)) {
        return true;
    }

    if (status && status_len > 0) {
        snprintf(status, status_len, "小智AI对话暂未连接");
    }
    VoiceStatusBar::instance().showError("小智AI对话暂未连接");
    VoiceFeedback::instance().playUnrecognized();
    return true;
}

void XiaozhiAgent::onTimeout()
{
    _awake = false;
    XiaozhiCloudAgent::instance().stopSession();
    VoiceStatusBar::instance().setListening();
}

void XiaozhiAgent::onError(const char *text)
{
    _awake = false;
    VoiceStatusBar::instance().showError(text && text[0] ? text : "语音识别错误");
    VoiceFeedback::instance().playError("xiaozhi");
}

void XiaozhiAgent::wakeTask(void *arg)
{
    auto *agent = static_cast<XiaozhiAgent *>(arg);
    ESP_LOGI(TAG, "wake task start stack_hwm=%u", (unsigned)uxTaskGetStackHighWaterMark(nullptr));
    VoiceStatusBar::instance().showAwake();
    GlobalVoiceControl::instance().pauseForCloud();
    bool started = XiaozhiCloudAgent::instance().sendWakeWord("你好小智");
    GlobalVoiceControl::instance().resumeAfterCloud();
    if (!started) {
        VoiceFeedback::instance().playError("xiaozhi");
        VoiceStatusBar::instance().setListening();
        if (agent) {
            agent->_awake = false;
        }
    }
    if (agent) {
        agent->_wake_task = nullptr;
    }
    ESP_LOGI(TAG, "wake task done stack_hwm=%u", (unsigned)uxTaskGetStackHighWaterMark(nullptr));
    vTaskDelete(nullptr);
}
