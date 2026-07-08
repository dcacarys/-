#pragma once

#include <stddef.h>

class ESP_Brookesia_Phone;

class VoiceAction {
public:
    static VoiceAction &instance();

    void registerPhone(ESP_Brookesia_Phone *phone);
    void registerApp(const char *name, int app_id);

    bool openApp(const char *name, char *status = nullptr, size_t status_len = 0);
    bool closeCurrentApp(char *status = nullptr, size_t status_len = 0);
    bool goHome(char *status = nullptr, size_t status_len = 0);
    bool executeCommandId(int command_id, char *status = nullptr, size_t status_len = 0);
    bool executeText(const char *text, char *status = nullptr, size_t status_len = 0);

private:
    VoiceAction();

    const char *normalizeName(const char *name) const;
    const char *resultTextForApp(const char *name) const;
    int findAppId(const char *name) const;
    void setStatus(char *status, size_t status_len, const char *text) const;

    struct AppRoute {
        const char *name;
        int app_id;
    };

    ESP_Brookesia_Phone *_phone;
    AppRoute _apps[12];
    size_t _app_count;
};
