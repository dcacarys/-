#pragma once

#include "SpeechRecognition.hpp"

#include <vector>

enum VoiceCommandId {
    VOICE_CMD_LIGHT_ON = 1,
    VOICE_CMD_UART_OPEN = 2,
    VOICE_CMD_LIGHT_OFF = 3,
    VOICE_CMD_OPEN_TF = 10,
    VOICE_CMD_EXIT_TF = 11,
    VOICE_CMD_OPEN_DATA = 12,
    VOICE_CMD_EXIT_DATA = 13,
    VOICE_CMD_OPEN_MEMORY = 14,
    VOICE_CMD_EXIT_MEMORY = 15,
    VOICE_CMD_OPEN_GPIO = 16,
    VOICE_CMD_EXIT_GPIO = 17,
    VOICE_CMD_OPEN_4G = 18,
    VOICE_CMD_EXIT_4G = 19,
    VOICE_CMD_WIFI_ON = 20,
    VOICE_CMD_WIFI_OFF = 21,
    VOICE_CMD_REPORT_TIME = 22,
    VOICE_CMD_EXIT_CURRENT = 23,
};

std::vector<SrCommandPhrase> makeVoiceRecorderCommandPhrases();
const char *voiceCommandLabel(int command_id);
const char *voiceCommandActionText(int command_id);
