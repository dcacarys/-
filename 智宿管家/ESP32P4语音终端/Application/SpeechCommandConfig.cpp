#include "SpeechCommandConfig.hpp"

std::vector<SrCommandPhrase> makeVoiceRecorderCommandPhrases()
{
    return {
        {VOICE_CMD_LIGHT_ON, "kai deng", "Light on"},
        {VOICE_CMD_LIGHT_ON, "da kai dian deng", "Light on"},
        {VOICE_CMD_LIGHT_OFF, "guan deng", "Light off"},
        {VOICE_CMD_LIGHT_OFF, "guan bi dian deng", "Light off"},

        {VOICE_CMD_UART_OPEN, "da kai chuan kou", "UART open"},
        {VOICE_CMD_UART_OPEN, "kai qi chuan kou", "UART open"},

        {VOICE_CMD_OPEN_TF, "cha kan cun chu ka", "Open TF card"},
        {VOICE_CMD_OPEN_TF, "cha kan ti ai fu ka", "Open TF card"},
        {VOICE_CMD_OPEN_TF, "da kai ti ai fu", "Open TF card"},
        {VOICE_CMD_OPEN_TF, "da kai wen jian", "Open TF card"},
        {VOICE_CMD_EXIT_TF, "tui chu cun chu ka", "Exit TF card"},
        {VOICE_CMD_EXIT_TF, "tui chu ti ai fu ka", "Exit TF card"},

        {VOICE_CMD_OPEN_DATA, "cha kan shu ju", "Open data view"},
        {VOICE_CMD_OPEN_DATA, "da kai shu ju", "Open data view"},
        {VOICE_CMD_EXIT_DATA, "tui chu shu ju", "Exit data view"},

        {VOICE_CMD_OPEN_MEMORY, "cha kan nei cun", "Open memory view"},
        {VOICE_CMD_OPEN_MEMORY, "da kai nei cun", "Open memory view"},
        {VOICE_CMD_EXIT_MEMORY, "tui chu nei cun", "Exit memory view"},

        {VOICE_CMD_OPEN_GPIO, "cha kan yin jiao", "Open GPIO view"},
        {VOICE_CMD_OPEN_GPIO, "cha kan ji pi ai ou", "Open GPIO view"},
        {VOICE_CMD_OPEN_GPIO, "da kai ji pi ai ou", "Open GPIO view"},
        {VOICE_CMD_OPEN_GPIO, "da kai yin jiao", "Open GPIO view"},
        {VOICE_CMD_EXIT_GPIO, "tui chu yin jiao", "Exit GPIO view"},
        {VOICE_CMD_EXIT_GPIO, "tui chu ji pi ai ou", "Exit GPIO view"},

        {VOICE_CMD_OPEN_4G, "cha kan si ji ka", "Open 4G info"},
        {VOICE_CMD_OPEN_4G, "cha kan si ji xin xi", "Open 4G info"},
        {VOICE_CMD_EXIT_4G, "tui chu si ji ka", "Exit 4G info"},

        {VOICE_CMD_WIFI_ON, "kai qi wai fai", "WiFi on"},
        {VOICE_CMD_WIFI_OFF, "guan bi wai fai", "WiFi off"},

        {VOICE_CMD_REPORT_TIME, "xian zai ji dian", "Report time"},
        {VOICE_CMD_REPORT_TIME, "bao shi", "Report time"},

        {VOICE_CMD_EXIT_CURRENT, "tui chu", "Exit current view"},
        {VOICE_CMD_EXIT_CURRENT, "guan bi ying yong", "Exit current view"},
        {VOICE_CMD_EXIT_CURRENT, "tui chu ying yong", "Exit current view"},
        {VOICE_CMD_EXIT_CURRENT, "fan hui zhu ye", "Exit current view"},
    };
}

const char *voiceCommandLabel(int command_id)
{
    switch (command_id) {
    case VOICE_CMD_LIGHT_ON:
        return "Light on";
    case VOICE_CMD_UART_OPEN:
        return "UART open";
    case VOICE_CMD_LIGHT_OFF:
        return "Light off";
    case VOICE_CMD_OPEN_TF:
        return "Open TF card";
    case VOICE_CMD_EXIT_TF:
        return "Exit TF card";
    case VOICE_CMD_OPEN_DATA:
        return "Open data view";
    case VOICE_CMD_EXIT_DATA:
        return "Exit data view";
    case VOICE_CMD_OPEN_MEMORY:
        return "Open memory view";
    case VOICE_CMD_EXIT_MEMORY:
        return "Exit memory view";
    case VOICE_CMD_OPEN_GPIO:
        return "Open GPIO view";
    case VOICE_CMD_EXIT_GPIO:
        return "Exit GPIO view";
    case VOICE_CMD_OPEN_4G:
        return "Open 4G info";
    case VOICE_CMD_EXIT_4G:
        return "Exit 4G info";
    case VOICE_CMD_WIFI_ON:
        return "WiFi on";
    case VOICE_CMD_WIFI_OFF:
        return "WiFi off";
    case VOICE_CMD_REPORT_TIME:
        return "Report time";
    case VOICE_CMD_EXIT_CURRENT:
        return "Return home";
    default:
        return "Unknown command";
    }
}

const char *voiceCommandActionText(int command_id)
{
    switch (command_id) {
    case VOICE_CMD_LIGHT_ON:
        return "Light on command received";
    case VOICE_CMD_UART_OPEN:
        return "UART open command received";
    case VOICE_CMD_LIGHT_OFF:
        return "Light off command received";
    case VOICE_CMD_OPEN_TF:
        return "Opening TF card";
    case VOICE_CMD_EXIT_TF:
        return "Exiting TF card";
    case VOICE_CMD_OPEN_DATA:
        return "Opening data view";
    case VOICE_CMD_EXIT_DATA:
        return "Exiting data view";
    case VOICE_CMD_OPEN_MEMORY:
        return "Opening memory view";
    case VOICE_CMD_EXIT_MEMORY:
        return "Exiting memory view";
    case VOICE_CMD_OPEN_GPIO:
        return "Opening GPIO view";
    case VOICE_CMD_EXIT_GPIO:
        return "Exiting GPIO view";
    case VOICE_CMD_OPEN_4G:
        return "Opening 4G card info";
    case VOICE_CMD_EXIT_4G:
        return "Exiting 4G card info";
    case VOICE_CMD_WIFI_ON:
        return "WiFi on command received";
    case VOICE_CMD_WIFI_OFF:
        return "WiFi off command received";
    case VOICE_CMD_REPORT_TIME:
        return "Report time command received";
    case VOICE_CMD_EXIT_CURRENT:
        return "Returning home";
    default:
        return "Unknown command received";
    }
}
