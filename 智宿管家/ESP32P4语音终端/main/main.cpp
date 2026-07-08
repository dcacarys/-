/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_check.h"
#include "esp_memory_utils.h"
#include "esp_heap_caps.h"
#include "lvgl.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "bsp_board_extra.h"
#include "esp_lv_adapter.h"
#include "lvgl_adapter_init.h"
#include "esp_ldo_regulator.h"
#include "esp_hosted.h"

#include "auto_wifi.h"
#include "cjk_font.h"
#include "TF.h"
#include "GPIO.h"
#include "AppGPIO.hpp"
#include "AppE27Status.hpp"
#include "VoiceCommandRouter.hpp"
#include "VoiceAction.hpp"
#include "VoiceFeedback.hpp"
#include "VoiceStatusBar.hpp"
#include "GlobalVoiceControl.hpp"
#include "esp_brookesia.hpp"
#include "app_examples/phone/squareline/src/phone_app_squareline.hpp"
#include "apps.h"

static const char *TAG = "main";

static esp_ldo_channel_handle_t sd_ldo_handle = NULL;

static bool init_hosted_wifi_link(void)
{
    esp_err_t err = esp_hosted_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_hosted_init failed: %s", esp_err_to_name(err));
        return false;
    }

    err = esp_hosted_connect_to_slave();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "ESP-Hosted connect returned %s, verifying link state", esp_err_to_name(err));
    }

    esp_hosted_coprocessor_fwver_t fwver = {};
    err = esp_hosted_get_coprocessor_fwversion(&fwver);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "ESP-Hosted slave is not ready, skip WiFi init: %s", esp_err_to_name(err));
        return false;
    }

    ESP_LOGI(TAG, "ESP-Hosted slave firmware: %lu.%lu.%lu",
             (unsigned long)fwver.major1, (unsigned long)fwver.minor1, (unsigned long)fwver.patch1);
    return true;
}

static void dummy_touch_read_cb(lv_indev_drv_t *drv, lv_indev_data_t *data)
{
    (void)drv;
    data->point.x = 0;
    data->point.y = 0;
    data->state = LV_INDEV_STATE_REL;
}

static lv_indev_t *find_pointer_device(lv_display_t *disp)
{
    lv_indev_t *indev = lv_indev_get_next(NULL);
    while (indev != NULL) {
        if (indev->driver->disp == disp && indev->driver->type == LV_INDEV_TYPE_POINTER) {
            return indev;
        }
        indev = lv_indev_get_next(indev);
    }
    return NULL;
}

static lv_indev_t *create_dummy_touch_device(lv_display_t *disp)
{
    static lv_indev_drv_t indev_drv;

    lv_indev_drv_init(&indev_drv);
    indev_drv.type = LV_INDEV_TYPE_POINTER;
    indev_drv.disp = disp;
    indev_drv.read_cb = dummy_touch_read_cb;

    return lv_indev_drv_register(&indev_drv);
}
static esp_err_t init_sd_ldo_only(void)
{
    esp_ldo_channel_config_t ldo_cfg = {
        .chan_id = 4,
        .voltage_mv = 3300,
    };
    return esp_ldo_acquire_channel(&ldo_cfg, &sd_ldo_handle);
}

extern "C" void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    ESP_ERROR_CHECK(bsp_spiffs_mount());
    ESP_LOGI(TAG, "SPIFFS mount successfully");

    /* Init embedded CJK font. No SD card needed — always works. */
    cjk_font_init();

    /* Start WiFi auto-connect (non-blocking).
     * If saved credentials exist, connects automatically.
     * If not, WiFi stack still inits so Settings app works. */
    if (init_hosted_wifi_link()) {
        auto_wifi_init();
        auto_wifi_connect_saved();
    } else {
        ESP_LOGW(TAG, "Continue without WiFi because ESP-Hosted slave link is down");
    }

    /* SD card can also be mounted lazily by TF_Init() when the C6 Upgrade app opens.
     * Do not call init_sd_ldo_only() here; it conflicts with bsp_sdcard_mount(). */

    ESP_ERROR_CHECK(bsp_extra_codec_init());

    bsp_display_cfg_t cfg = {
        .hw_cfg = {
            .hdmi_resolution = BSP_HDMI_RES_NONE,
            .dsi_bus = {
                .lane_bit_rate_mbps = BSP_LCD_MIPI_DSI_LANE_BITRATE_MBPS,
            },
        },
    };
    lv_display_t *disp = lvgl_adapter_init(&cfg);
    assert(disp != nullptr && "Failed to init LVGL adapter");
    bsp_display_backlight_on();

    ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));

    /* Do not mount TF card at boot.
     * On ESP32-P4 Function EV Board, WiFi remote uses the SDIO host to talk
     * with the C6 coprocessor. Mounting TF here can leave H_SDIO_DRV in an
     * unrecoverable state and cause a software restart. TF apps mount it
     * on demand later.
     */

    ESP_Brookesia_Phone *phone = new ESP_Brookesia_Phone();
    assert(phone != nullptr && "Failed to create phone");

    lv_indev_t *touch = find_pointer_device(disp);
    if (touch == nullptr) {
        ESP_LOGW(TAG, "No real touch device found, using dummy touch input");
        touch = create_dummy_touch_device(disp);
    }
    assert(touch != nullptr && "Failed to create touch device");
    assert(phone->setTouchDevice(touch) && "Failed to set touch device");

    ESP_Brookesia_PhoneStylesheet_t *phone_stylesheet = new ESP_Brookesia_PhoneStylesheet_t ESP_BROOKESIA_PHONE_1024_600_DARK_STYLESHEET();
    ESP_BROOKESIA_CHECK_NULL_EXIT(phone_stylesheet, "Create phone stylesheet failed");
    ESP_BROOKESIA_CHECK_FALSE_EXIT(phone->addStylesheet(*phone_stylesheet), "Add phone stylesheet failed");
    ESP_BROOKESIA_CHECK_FALSE_EXIT(phone->activateStylesheet(*phone_stylesheet), "Activate phone stylesheet failed");

    assert(phone->begin() && "Failed to begin phone");
    VoiceCommandRouter::instance().registerPhone(phone);
    VoiceAction::instance().registerPhone(phone);
    VoiceStatusBar::instance().attach();
    VoiceFeedback::instance().init();

    PhoneAppSquareline *smart_gadget = new PhoneAppSquareline();
    assert(smart_gadget != nullptr && "Failed to create phone app squareline");
    assert((phone->installApp(smart_gadget) >= 0) && "Failed to install phone app squareline");

    Calculator *calculator = new Calculator();
    assert(calculator != nullptr && "Failed to create calculator");
    assert((phone->installApp(calculator) >= 0) && "Failed to begin calculator");

    AppSettings *app_settings = new AppSettings();
    assert(app_settings != nullptr && "Failed to create app_settings");
    int app_settings_id = phone->installApp(app_settings);
    assert((app_settings_id >= 0) && "Failed to begin app_settings");
    VoiceAction::instance().registerApp("setting", app_settings_id);

    Game2048 *game_2048 = new Game2048();
    assert(game_2048 != nullptr && "Failed to create game_2048");
    assert((phone->installApp(game_2048) >= 0) && "Failed to begin game_2048");

    // CAMERA TEMP DISABLE:
    // Camera and face-detect are temporarily disabled to reserve app flash and
    // PSRAM while ESP-SR wake word / command recognition is being integrated.
    // Restore the include in components/apps/apps.h and this block when camera
    // face recognition is needed again.
    //
    // Camera *camera = new Camera(BSP_LCD_H_RES, BSP_LCD_V_RES);
    // assert(camera != nullptr && "Failed to create camera");
    // assert((phone->installApp(camera) >= 0) && "Failed to begin camera");

#if CONFIG_EXAMPLE_ENABLE_SD_CARD
    ESP_LOGW(TAG, "Using Video Player example requires inserting the SD card in advance and saving an MJPEG format video on the SD card");
    AppVideoPlayer *app_video_player = new AppVideoPlayer();
    assert(app_video_player != nullptr && "Failed to create app_video_player");
    assert((phone->installApp(app_video_player) >= 0) && "Failed to begin app_video_player");
#endif

    AppC6Upgrade *app_c6_upgrade = new AppC6Upgrade();
    assert(app_c6_upgrade != nullptr && "Failed to create app_c6_upgrade");
    assert((phone->installApp(app_c6_upgrade) >= 0) && "Failed to begin app_c6_upgrade");

    TFViewer *tf_viewer = new TFViewer();
    assert(tf_viewer != nullptr && "Failed to create tf_viewer");
    int tf_viewer_id = phone->installApp(tf_viewer);
    assert((tf_viewer_id >= 0) && "Failed to begin tf_viewer");
    VoiceCommandRouter::instance().registerApp(VOICE_APP_TF_VIEWER, tf_viewer_id);

    DataMonitor *data_monitor = new DataMonitor();
    assert(data_monitor != nullptr && "Failed to create data_monitor");
    int data_monitor_id = phone->installApp(data_monitor);
    assert((data_monitor_id >= 0) && "Failed to begin data_monitor");
    VoiceCommandRouter::instance().registerApp(VOICE_APP_DATA_MONITOR, data_monitor_id);

    MemoryMonitor *memory_monitor = new MemoryMonitor();
    assert(memory_monitor != nullptr && "Failed to create memory_monitor");
    int memory_monitor_id = phone->installApp(memory_monitor);
    assert((memory_monitor_id >= 0) && "Failed to begin memory_monitor");
    VoiceCommandRouter::instance().registerApp(VOICE_APP_MEMORY_MONITOR, memory_monitor_id);

    AppGPIO *gpio_app = new AppGPIO();
    assert(gpio_app != nullptr && "Failed to create gpio_app");
    int gpio_app_id = phone->installApp(gpio_app);
    assert((gpio_app_id >= 0) && "Failed to begin gpio_app");
    VoiceCommandRouter::instance().registerApp(VOICE_APP_GPIO, gpio_app_id);

    K230Face *k230_face = new K230Face();
    assert(k230_face != nullptr && "Failed to create k230_face");
    int k230_face_id = phone->installApp(k230_face);
    assert((k230_face_id >= 0) && "Failed to begin k230_face");

    AppE27Status *e27_app = new AppE27Status();
    assert(e27_app != nullptr && "Failed to create e27_app");
    int e27_app_id = phone->installApp(e27_app);
    assert((e27_app_id >= 0) && "Failed to begin e27_app");
    VoiceCommandRouter::instance().registerApp(VOICE_APP_4G_STATUS, e27_app_id);

    AppVoiceRecorder *voice_recorder = new AppVoiceRecorder();
    assert(voice_recorder != nullptr && "Failed to create voice_recorder");
    int voice_recorder_id = phone->installApp(voice_recorder);
    assert((voice_recorder_id >= 0) && "Failed to begin voice_recorder");
    VoiceAction::instance().registerApp("voice", voice_recorder_id);

    esp_lv_adapter_unlock();

    esp_err_t voice_ret = GlobalVoiceControl::instance().setEnabled(true);
    if (voice_ret != ESP_OK) {
        ESP_LOGW(TAG, "Global voice auto start failed: %s", esp_err_to_name(voice_ret));
    }
}
