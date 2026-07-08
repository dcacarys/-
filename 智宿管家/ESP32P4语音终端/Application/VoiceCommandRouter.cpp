#include "VoiceCommandRouter.hpp"

#include "SpeechCommandConfig.hpp"
#include "VoiceAction.hpp"

#include "esp_log.h"

static const char *TAG = "VoiceRouter";

static const char *slotName(VoiceAppSlot slot)
{
    switch (slot) {
    case VOICE_APP_TF_VIEWER:
        return "tf";
    case VOICE_APP_DATA_MONITOR:
        return "data";
    case VOICE_APP_MEMORY_MONITOR:
        return "memory";
    case VOICE_APP_GPIO:
        return "gpio";
    case VOICE_APP_4G_STATUS:
        return "e27";
    default:
        return nullptr;
    }
}

VoiceCommandRouter &VoiceCommandRouter::instance()
{
    static VoiceCommandRouter router;
    return router;
}

VoiceCommandRouter::VoiceCommandRouter()
{
}

void VoiceCommandRouter::registerPhone(ESP_Brookesia_Phone *phone)
{
    VoiceAction::instance().registerPhone(phone);
}

void VoiceCommandRouter::registerApp(VoiceAppSlot slot, int app_id)
{
    const char *name = slotName(slot);
    if (!name) {
        return;
    }
    VoiceAction::instance().registerApp(name, app_id);
    ESP_LOGI(TAG, "registered app slot=%d name=%s id=%d", slot, name, app_id);
}

bool VoiceCommandRouter::dispatch(int command_id, char *status, size_t status_len)
{
    return VoiceAction::instance().executeCommandId(command_id, status, status_len);
}
