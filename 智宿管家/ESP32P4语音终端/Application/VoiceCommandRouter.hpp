#pragma once

#include <stddef.h>

class ESP_Brookesia_Phone;

enum VoiceAppSlot {
    VOICE_APP_TF_VIEWER = 0,
    VOICE_APP_DATA_MONITOR,
    VOICE_APP_MEMORY_MONITOR,
    VOICE_APP_GPIO,
    VOICE_APP_4G_STATUS,
    VOICE_APP_MAX,
};

class VoiceCommandRouter {
public:
    static VoiceCommandRouter &instance();

    void registerPhone(ESP_Brookesia_Phone *phone);
    void registerApp(VoiceAppSlot slot, int app_id);

    bool dispatch(int command_id, char *status, size_t status_len);

private:
    VoiceCommandRouter();
};
