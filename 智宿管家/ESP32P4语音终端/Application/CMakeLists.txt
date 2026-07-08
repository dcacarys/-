# Application Component — TF card utilities, C6 firmware upgrade, GPIO control & ext flash
#
# This component provides:
#   - TF.c/h:          SD card mount / file read-write helper
#   - slave_ota.c/h:   ESP32-C6 firmware OTA from TF card
#   - GPIO.c/h:        GPIO pin control utility
#   - ext_flash.c/h:   External SPI NOR flash driver (second flash chip)
#   - AppC6Upgrade:    brookesia phone app UI for C6 upgrade
#   - AppGPIO:         brookesia phone app UI for GPIO control

idf_component_register(
    SRCS
        TF.c
        slave_ota.c
        GPIO.c
        E27_EVK.c
        assets/img_app_gpio.c
        assets/img_app_e27_status.c
        assets/img_app_voice_recorder.c
        AppC6Upgrade.cpp
        AppGPIO.cpp
        AppE27Status.cpp
        VoiceAction.cpp
        VoiceStatusBar.cpp
        VoiceFeedback.cpp
        XiaozhiAgent.cpp
        XiaozhiCloudAgent.cpp
        SpeechCommandConfig.cpp
        VoiceCommandRouter.cpp
        SpeechRecognition.cpp
        GlobalVoiceControl.cpp
        AppVoiceRecorder.cpp
    INCLUDE_DIRS
        .
    PRIV_INCLUDE_DIRS
        ../managed_components/espressif__esp_hosted/host
        ../managed_components/espressif__esp_hosted/host/api/include
        ../managed_components/espressif__esp-brookesia/src
    REQUIRES
        lvgl__lvgl
        espressif__esp32_p4_function_ev_board_noglib
        espressif__esp_hosted
        esp-brookesia
        bsp_extra
        cjk_font
        http_utils
        wifi_manager
        chmorgan__esp-audio-player
        esp-sr
        78__esp-ml307
        78__esp-opus
        78__esp-opus-encoder
        esp_app_format
        app_update
        spi_flash
        driver
    PRIV_REQUIRES
        nvs_flash
        esp_event
        esp_timer
)
