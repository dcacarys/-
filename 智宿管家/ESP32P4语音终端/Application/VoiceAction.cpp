#include "VoiceAction.hpp"

#include "SpeechCommandConfig.hpp"
#include "VoiceFeedback.hpp"
#include "VoiceStatusBar.hpp"

#include "esp_brookesia.hpp"
#include "esp_err.h"
#include "esp_log.h"

#include <stdio.h>
#include <string.h>

extern "C" esp_err_t esp_lv_adapter_lock(int32_t timeout_ms);
extern "C" void esp_lv_adapter_unlock(void);

static const char *TAG = "VoiceAction";

VoiceAction &VoiceAction::instance()
{
    static VoiceAction action;
    return action;
}

VoiceAction::VoiceAction()
    : _phone(nullptr)
    , _app_count(0)
{
    for (auto &app : _apps) {
        app.name = nullptr;
        app.app_id = -1;
    }
}

void VoiceAction::registerPhone(ESP_Brookesia_Phone *phone)
{
    _phone = phone;
}

void VoiceAction::registerApp(const char *name, int app_id)
{
    const char *normalized = normalizeName(name);
    if (!normalized || app_id < 0) {
        return;
    }

    for (size_t i = 0; i < _app_count; ++i) {
        if (strcmp(_apps[i].name, normalized) == 0) {
            _apps[i].app_id = app_id;
            ESP_LOGI(TAG, "updated app name=%s id=%d", normalized, app_id);
            return;
        }
    }

    if (_app_count >= (sizeof(_apps) / sizeof(_apps[0]))) {
        ESP_LOGW(TAG, "app route table full, skip %s", normalized);
        return;
    }

    _apps[_app_count++] = {normalized, app_id};
    ESP_LOGI(TAG, "registered app name=%s id=%d", normalized, app_id);
}

bool VoiceAction::openApp(const char *name, char *status, size_t status_len)
{
    const char *normalized = normalizeName(name);
    int app_id = findAppId(normalized);
    if (!_phone || app_id < 0) {
        setStatus(status, status_len, "语音应用路由未就绪");
        VoiceStatusBar::instance().showError("应用路由未就绪");
        VoiceFeedback::instance().playError("route");
        return true;
    }

    const char *result = resultTextForApp(normalized);
    VoiceStatusBar::instance().setExecuting(result);

    if (esp_lv_adapter_lock(200) != ESP_OK) {
        setStatus(status, status_len, "屏幕忙，请稍后再试");
        VoiceStatusBar::instance().showError("屏幕忙，请稍后再试");
        VoiceFeedback::instance().playError("display");
        return true;
    }

    ESP_Brookesia_CoreAppEventData_t data = {
        .id = app_id,
        .type = ESP_BROOKESIA_CORE_APP_EVENT_TYPE_START,
        .data = nullptr,
    };
    bool ok = _phone->sendAppEvent(&data);
    esp_lv_adapter_unlock();

    ESP_LOGI(TAG, "open app name=%s app_id=%d ret=%d", normalized, app_id, ok);
    if (!ok) {
        setStatus(status, status_len, "打开应用失败");
        VoiceStatusBar::instance().showError("打开应用失败");
        VoiceFeedback::instance().playError("open");
        return true;
    }

    setStatus(status, status_len, result);
    VoiceStatusBar::instance().showResult(result);
    VoiceFeedback::instance().playOpened(normalized);
    return true;
}

bool VoiceAction::closeCurrentApp(char *status, size_t status_len)
{
    return goHome(status, status_len);
}

bool VoiceAction::goHome(char *status, size_t status_len)
{
    if (!_phone) {
        setStatus(status, status_len, "语音应用路由未就绪");
        VoiceStatusBar::instance().showError("应用路由未就绪");
        VoiceFeedback::instance().playError("route");
        return true;
    }

    VoiceStatusBar::instance().setExecuting("正在关闭应用...");
    if (esp_lv_adapter_lock(200) != ESP_OK) {
        setStatus(status, status_len, "屏幕忙，请稍后再试");
        VoiceStatusBar::instance().showError("屏幕忙，请稍后再试");
        VoiceFeedback::instance().playError("display");
        return true;
    }

    bool ok = _phone->sendNavigateEvent(ESP_BROOKESIA_CORE_NAVIGATE_TYPE_HOME);
    esp_lv_adapter_unlock();

    ESP_LOGI(TAG, "go home ret=%d", ok);
    if (!ok) {
        setStatus(status, status_len, "关闭应用失败");
        VoiceStatusBar::instance().showError("关闭应用失败");
        VoiceFeedback::instance().playError("close");
        return true;
    }

    setStatus(status, status_len, "已关闭应用");
    VoiceStatusBar::instance().showResult("已关闭应用");
    VoiceFeedback::instance().playClosed();
    return true;
}

bool VoiceAction::executeCommandId(int command_id, char *status, size_t status_len)
{
    switch (command_id) {
    case VOICE_CMD_OPEN_TF:
        return openApp("tf", status, status_len);
    case VOICE_CMD_EXIT_TF:
        return goHome(status, status_len);
    case VOICE_CMD_OPEN_DATA:
        return openApp("data", status, status_len);
    case VOICE_CMD_EXIT_DATA:
        return goHome(status, status_len);
    case VOICE_CMD_OPEN_MEMORY:
        return openApp("memory", status, status_len);
    case VOICE_CMD_EXIT_MEMORY:
        return goHome(status, status_len);
    case VOICE_CMD_OPEN_GPIO:
        return openApp("gpio", status, status_len);
    case VOICE_CMD_EXIT_GPIO:
        return goHome(status, status_len);
    case VOICE_CMD_OPEN_4G:
        return openApp("e27", status, status_len);
    case VOICE_CMD_EXIT_4G:
    case VOICE_CMD_EXIT_CURRENT:
        return goHome(status, status_len);
    default:
        return false;
    }
}

bool VoiceAction::executeText(const char *text, char *status, size_t status_len)
{
    if (!text || !text[0]) {
        return false;
    }

    if (strstr(text, "返回") || strstr(text, "退出") || strstr(text, "关闭") ||
        strstr(text, "主页") || strstr(text, "主頁") || strstr(text, "桌面") ||
        strstr(text, "close") || strstr(text, "home") || strstr(text, "tui chu") ||
        strstr(text, "fan hui")) {
        return goHome(status, status_len);
    }
    if (strstr(text, "内存") || strstr(text, "內存") || strstr(text, "内。") ||
        strstr(text, "內。") || strstr(text, "内 ") || strstr(text, "內 ") ||
        strstr(text, "memory") || strstr(text, "nei cun")) {
        return openApp("memory", status, status_len);
    }
    if (strstr(text, "TF") || strstr(text, "tf") || strstr(text, "文件") ||
        strstr(text, "存储") || strstr(text, "存儲") || strstr(text, "存储卡") ||
        strstr(text, "SD") || strstr(text, "sd") || strstr(text, "ti ai fu") ||
        strstr(text, "wen jian") || strstr(text, "cun chu")) {
        return openApp("tf", status, status_len);
    }
    if (strstr(text, "GPIO") || strstr(text, "gpio") || strstr(text, "引脚") ||
        strstr(text, "引腳") || strstr(text, "IO") || strstr(text, "io") ||
        strstr(text, "ji pi ai ou") || strstr(text, "yin jiao")) {
        return openApp("gpio", status, status_len);
    }
    if (strstr(text, "数据") || strstr(text, "數據") || strstr(text, "监控") ||
        strstr(text, "監控") || strstr(text, "data") || strstr(text, "shu ju")) {
        return openApp("data", status, status_len);
    }
    if (strstr(text, "设置") || strstr(text, "設定") || strstr(text, "设定") ||
        strstr(text, "setting") || strstr(text, "she zhi")) {
        return openApp("setting", status, status_len);
    }
    if (strstr(text, "语音") || strstr(text, "語音") || strstr(text, "录音") ||
        strstr(text, "錄音") || strstr(text, "voice") || strstr(text, "yu yin")) {
        return openApp("voice", status, status_len);
    }
    if (strstr(text, "设备状态") || strstr(text, "設備狀態") || strstr(text, "4G") ||
        strstr(text, "4g") || strstr(text, "E27") || strstr(text, "e27")) {
        return openApp("e27", status, status_len);
    }

    return false;
}

const char *VoiceAction::normalizeName(const char *name) const
{
    if (!name) {
        return nullptr;
    }
    if (strcmp(name, "tf_viewer") == 0 || strcmp(name, "file") == 0 || strcmp(name, "storage") == 0) {
        return "tf";
    }
    if (strcmp(name, "memory_monitor") == 0 || strcmp(name, "mem") == 0) {
        return "memory";
    }
    if (strcmp(name, "data_monitor") == 0) {
        return "data";
    }
    if (strcmp(name, "settings") == 0) {
        return "setting";
    }
    if (strcmp(name, "voice_recorder") == 0) {
        return "voice";
    }
    if (strcmp(name, "4g") == 0 || strcmp(name, "e27_status") == 0) {
        return "e27";
    }
    return name;
}

const char *VoiceAction::resultTextForApp(const char *name) const
{
    if (!name) {
        return "已打开应用";
    }
    if (strcmp(name, "memory") == 0) {
        return "已打开内存";
    }
    if (strcmp(name, "tf") == 0) {
        return "已打开 TF";
    }
    if (strcmp(name, "gpio") == 0) {
        return "已打开 GPIO";
    }
    if (strcmp(name, "data") == 0) {
        return "已打开数据";
    }
    if (strcmp(name, "setting") == 0) {
        return "已打开设置";
    }
    if (strcmp(name, "voice") == 0) {
        return "已打开语音";
    }
    if (strcmp(name, "e27") == 0) {
        return "已打开设备状态";
    }
    return "已打开应用";
}

int VoiceAction::findAppId(const char *name) const
{
    if (!name) {
        return -1;
    }
    for (size_t i = 0; i < _app_count; ++i) {
        if (_apps[i].name && strcmp(_apps[i].name, name) == 0) {
            return _apps[i].app_id;
        }
    }
    return -1;
}

void VoiceAction::setStatus(char *status, size_t status_len, const char *text) const
{
    if (status && status_len > 0) {
        snprintf(status, status_len, "%s", text ? text : "");
    }
}
