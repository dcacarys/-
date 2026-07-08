#pragma once

class VoiceFeedback {
public:
    static VoiceFeedback &instance();

    void init();
    void playOpened(const char *app_name);
    void playClosed();
    void playUnrecognized();
    void playError(const char *reason = nullptr);

private:
    VoiceFeedback();
    void playFile(const char *path);

    bool _ready;
};
