/*
 * AppC6Upgrade — ESP32-C6 firmware upgrade via TF card
 *
 * UI flow:
 *   1. App opens → scans TF card for .bin files
 *   2. Found → shows filename + [Upgrade] button
 *   3. Not found → shows "No firmware found" + [Scan] button
 *   4. OTA starts → progress bar + status updates
 *   5. Done → "Success" or "Failed" message
 */

#include "AppC6Upgrade.hpp"
#include "slave_ota.h"
#include "TF.h"

#include <string.h>
#include <stdio.h>
#include <dirent.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#define TAG "c6_upgrade"

/* ===== color palette ===== */
#define C_ACCENT   lv_color_hex(0x2195F6)
#define C_SUCCESS  lv_color_hex(0x4CAF50)
#define C_FAIL     lv_color_hex(0xF44336)
#define C_WHITE    lv_color_hex(0xFFFFFF)
#define C_GRAY     lv_color_hex(0xAAAAAA)
#define C_DARK_BG  lv_color_hex(0x2C2C2C)

/* ===== shared OTA state (for UI polling) ===== */
static struct {
    bool     active;          /* OTA task is running */
    bool     done;            /* OTA completed (success or failure) */
    long     sent_bytes;
    long     total_bytes;
    int      result_code;     /* ota_result_t */
    int      timeout_ticks;   /* count 500ms ticks while waiting */
    char     filename[128];   /* current firmware name */
} s_ota;

static AppC6Upgrade *s_instance = NULL; /* for timer callback */

/* ===== OTA background task ===== */
void ota_task(void *arg)
{
    const char *path = (const char *)arg;

    s_ota.active        = true;
    s_ota.done          = false;
    s_ota.sent_bytes    = 0;
    s_ota.total_bytes   = 0;
    s_ota.timeout_ticks = 0;

    ota_result_t ret = slave_ota_start(path, NULL, NULL);

    s_ota.result_code = (int)ret;
    s_ota.done        = true;
    s_ota.active      = false;

    ESP_LOGI(TAG, "OTA finished: %s", ota_result_str(ret));
    free((void *)path);
    vTaskDelete(NULL);
}

/* ===== constructor / destructor ===== */

AppC6Upgrade::AppC6Upgrade() :
    ESP_Brookesia_PhoneApp("C6 Upgrade", nullptr, true),
    _title_label(nullptr),
    _status_label(nullptr),
    _progress_bar(nullptr),
    _progress_label(nullptr),
    _upgrade_btn(nullptr),
    _upgrade_btn_label(nullptr),
    _scan_btn(nullptr),
    _scan_btn_label(nullptr),
    _running(false),
    _poll_timer(nullptr),
    _is_paused(false),
    _width(0),
    _height(0)
{
    memset(&s_ota, 0, sizeof(s_ota));
}

AppC6Upgrade::~AppC6Upgrade()
{
    s_instance = NULL;
}

/* ===== ESP_Brookesia_PhoneApp overrides ===== */

bool AppC6Upgrade::init(void)
{
    s_instance = this;
    return true;
}

bool AppC6Upgrade::pause(void)
{
    _is_paused = true;
    return true;
}

bool AppC6Upgrade::resume(void)
{
    _is_paused = false;
    return true;
}

bool AppC6Upgrade::close(void)
{
    _running = false;
    if (_poll_timer) {
        lv_timer_del(_poll_timer);
        _poll_timer = NULL;
    }
    return true;
}

bool AppC6Upgrade::back(void)
{
    return true;  /* allow back gesture — framework handles it */
}

/* ===== helpers ===== */

void AppC6Upgrade::updateStatus(const char *msg, lv_color_t color)
{
    if (!_status_label) return;
    lv_label_set_text(_status_label, msg);
    lv_obj_set_style_text_color(_status_label, color, 0);
}

void AppC6Upgrade::updateProgress(long sent, long total)
{
    if (!_progress_bar || total <= 0) return;

    int pct = (int)(sent * 100 / total);
    lv_bar_set_value(_progress_bar, pct, LV_ANIM_OFF);

    if (_progress_label) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%ld / %ld KB  (%d%%)",
                 sent / 1024, total / 1024, pct);
        lv_label_set_text(_progress_label, buf);
    }
}

void AppC6Upgrade::setButtonsEnabled(bool en)
{
    if (_upgrade_btn) {
        if (en)
            lv_obj_clear_state(_upgrade_btn, LV_STATE_DISABLED);
        else
            lv_obj_add_state(_upgrade_btn, LV_STATE_DISABLED);
    }
    if (_scan_btn) {
        if (en)
            lv_obj_clear_state(_scan_btn, LV_STATE_DISABLED);
        else
            lv_obj_add_state(_scan_btn, LV_STATE_DISABLED);
    }
}

static const char *find_first_bin(void)
{
    static char found[256];
    found[0] = '\0';

    TF_Init();

    DIR *d = opendir("/sdcard");
    if (!d) return NULL;

    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_type == DT_DIR) continue;
        size_t len = strlen(e->d_name);
        if (len > 4 && strcasecmp(e->d_name + len - 4, ".bin") == 0) {
            snprintf(found, sizeof(found), "/sdcard/%s", e->d_name);
            break;
        }
    }
    closedir(d);
    return found[0] ? found : NULL;
}

void AppC6Upgrade::scanForFirmware(void)
{
    const char *f = find_first_bin();
    if (f) {
        size_t copy_len = strlen(f);
        if (copy_len >= sizeof(s_ota.filename)) copy_len = sizeof(s_ota.filename) - 1;
        memcpy(s_ota.filename, f, copy_len);
        s_ota.filename[copy_len] = '\0';
        char buf[200];
        const char *fn = strrchr(f, '/');
        fn = fn ? fn + 1 : f;
        snprintf(buf, sizeof(buf), "Found: %s", fn);
        updateStatus(buf, C_SUCCESS);

        /* show upgrade button, hide scan button */
        lv_obj_add_flag(_scan_btn, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(_upgrade_btn, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(_upgrade_btn_label, LV_SYMBOL_UPLOAD "  Upgrade C6");
    } else {
        s_ota.filename[0] = '\0';
        updateStatus("No .bin firmware found on SD card", C_GRAY);

        /* show scan button, hide upgrade button */
        lv_obj_clear_flag(_scan_btn, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(_upgrade_btn, LV_OBJ_FLAG_HIDDEN);
    }
}

void AppC6Upgrade::startOta(const char *path)
{
    if (s_ota.active) return;

    setButtonsEnabled(false);
    lv_obj_clear_flag(_progress_bar, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(_progress_label, LV_OBJ_FLAG_HIDDEN);
    lv_bar_set_value(_progress_bar, 0, LV_ANIM_OFF);
    lv_label_set_text(_progress_label, "Starting...");
    updateStatus("C6 upgrading, do NOT power off...", C_ACCENT);

    char *dup = strdup(path);
    xTaskCreate(ota_task, "ota_c6", 8192, dup, 15, NULL);
}

/* ===== callbacks ===== */

void AppC6Upgrade::upgrade_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;

    AppC6Upgrade *app = s_instance;
    if (!app || !s_ota.filename[0]) return;

    app->startOta(s_ota.filename);
}

void AppC6Upgrade::scan_btn_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;

    AppC6Upgrade *app = s_instance;
    if (!app) return;

    app->scanForFirmware();
}

void AppC6Upgrade::poll_timer_cb(lv_timer_t *t)
{
    AppC6Upgrade *app = s_instance;
    if (!app || app->_is_paused) return;

    /* Timeout detection: if OTA is active but no progress after 30s,
     * the C6 is not responding (no slave firmware). Mark as failed. */
    if (s_ota.active && s_ota.total_bytes == 0) {
        s_ota.timeout_ticks++;
        if (s_ota.timeout_ticks > 60) {  /* 500ms * 60 = 30s */
            ESP_LOGW(TAG, "OTA timeout — C6 not responding");
            s_ota.result_code = (int)OTA_ERR_BEGIN;
            s_ota.active      = false;
            s_ota.done        = true;
            return;
        }
    }

    if (s_ota.active && s_ota.total_bytes > 0) {
        s_ota.timeout_ticks = 0;  /* data flowing, reset timeout */
    }

    if (!s_ota.active && s_ota.done) {
        /* OTA just finished (or timed out) */
        s_ota.done = false;

        app->updateProgress(1, 1);
        app->setButtonsEnabled(true);

        if (s_ota.result_code == (int)OTA_OK) {
            app->updateStatus("Upgrade SUCCESS! C6 rebooting...", C_SUCCESS);
            lv_label_set_text(app->_upgrade_btn_label,
                              LV_SYMBOL_REFRESH "  C6 is rebooting");
        } else {
            char buf[200];
            if (s_ota.timeout_ticks > 60) {
                snprintf(buf, sizeof(buf),
                         "C6 not responding!\n"
                         "Flash C6 slave firmware via USB first.");
            } else {
                snprintf(buf, sizeof(buf), "Failed: %s",
                         ota_result_str((ota_result_t)s_ota.result_code));
            }
            app->updateStatus(buf, C_FAIL);
            lv_obj_add_flag(app->_upgrade_btn, LV_OBJ_FLAG_HIDDEN);
            lv_obj_clear_flag(app->_scan_btn, LV_OBJ_FLAG_HIDDEN);
        }
        /* Reset timeout for next attempt */
        s_ota.timeout_ticks = 0;
    }

    if (s_ota.active && s_ota.total_bytes > 0) {
        app->updateProgress(s_ota.sent_bytes, s_ota.total_bytes);
    }
}

/* ===== UI build ===== */

bool AppC6Upgrade::run(void)
{
    lv_area_t area = getVisualArea();
    _width  = area.x2 - area.x1;
    _height = area.y2 - area.y1;

    _running = true;

    /* clean any previous state */
    memset(&s_ota, 0, sizeof(s_ota));

    /* ---- Title ---- */
    _title_label = lv_label_create(lv_scr_act());
    lv_label_set_text(_title_label, "ESP32-C6 Firmware");
    lv_obj_set_style_text_font(_title_label, &lv_font_montserrat_22, 0);
    lv_obj_set_style_text_color(_title_label, C_WHITE, 0);
    lv_obj_align(_title_label, LV_ALIGN_TOP_MID, 0, 20);

    /* ---- Status label ---- */
    _status_label = lv_label_create(lv_scr_act());
    lv_label_set_text(_status_label, "Scanning SD card...");
    lv_obj_set_style_text_font(_status_label, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(_status_label, C_GRAY, 0);
    lv_obj_set_style_text_align(_status_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(_status_label, _width - 40);
    lv_obj_align(_status_label, LV_ALIGN_TOP_MID, 0, 60);

    /* ---- Progress bar ---- */
    _progress_bar = lv_bar_create(lv_scr_act());
    lv_obj_set_size(_progress_bar, _width - 60, 16);
    lv_obj_align(_progress_bar, LV_ALIGN_CENTER, 0, 0);
    lv_bar_set_range(_progress_bar, 0, 100);
    lv_bar_set_value(_progress_bar, 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(_progress_bar, lv_color_hex(0x444444), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(_progress_bar, 255, LV_PART_MAIN);
    lv_obj_set_style_radius(_progress_bar, 8, LV_PART_MAIN);
    lv_obj_set_style_bg_color(_progress_bar, C_ACCENT, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(_progress_bar, 255, LV_PART_INDICATOR);
    lv_obj_set_style_radius(_progress_bar, 8, LV_PART_INDICATOR);
    lv_obj_add_flag(_progress_bar, LV_OBJ_FLAG_HIDDEN);

    /* ---- Progress label ---- */
    _progress_label = lv_label_create(lv_scr_act());
    lv_label_set_text(_progress_label, "");
    lv_obj_set_style_text_font(_progress_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(_progress_label, C_GRAY, 0);
    lv_obj_align(_progress_label, LV_ALIGN_CENTER, 0, 30);
    lv_obj_add_flag(_progress_label, LV_OBJ_FLAG_HIDDEN);

    /* ---- Upgrade button ---- */
    _upgrade_btn = lv_btn_create(lv_scr_act());
    lv_obj_set_size(_upgrade_btn, _width - 60, 48);
    lv_obj_align(_upgrade_btn, LV_ALIGN_BOTTOM_MID, 0, -40);
    lv_obj_set_style_bg_color(_upgrade_btn, C_ACCENT, 0);
    lv_obj_set_style_bg_opa(_upgrade_btn, 255, 0);
    lv_obj_set_style_radius(_upgrade_btn, 10, 0);
    lv_obj_set_style_border_width(_upgrade_btn, 0, 0);
    lv_obj_set_style_shadow_width(_upgrade_btn, 6, 0);
    lv_obj_set_style_shadow_opa(_upgrade_btn, 40, 0);
    lv_obj_add_flag(_upgrade_btn, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(_upgrade_btn, upgrade_btn_cb, LV_EVENT_CLICKED, NULL);

    _upgrade_btn_label = lv_label_create(_upgrade_btn);
    lv_label_set_text(_upgrade_btn_label, LV_SYMBOL_UPLOAD "  Upgrade C6");
    lv_obj_set_style_text_color(_upgrade_btn_label, C_WHITE, 0);
    lv_obj_set_style_text_font(_upgrade_btn_label, &lv_font_montserrat_18, 0);
    lv_obj_center(_upgrade_btn_label);

    /* ---- Scan button ---- */
    _scan_btn = lv_btn_create(lv_scr_act());
    lv_obj_set_size(_scan_btn, _width - 60, 48);
    lv_obj_align(_scan_btn, LV_ALIGN_BOTTOM_MID, 0, -40);
    lv_obj_set_style_bg_color(_scan_btn, lv_color_hex(0x555555), 0);
    lv_obj_set_style_bg_opa(_scan_btn, 255, 0);
    lv_obj_set_style_radius(_scan_btn, 10, 0);
    lv_obj_set_style_border_width(_scan_btn, 0, 0);
    lv_obj_set_style_shadow_width(_scan_btn, 6, 0);
    lv_obj_set_style_shadow_opa(_scan_btn, 40, 0);
    lv_obj_add_flag(_scan_btn, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(_scan_btn, scan_btn_cb, LV_EVENT_CLICKED, NULL);

    _scan_btn_label = lv_label_create(_scan_btn);
    lv_label_set_text(_scan_btn_label, LV_SYMBOL_REFRESH "  Scan Again");
    lv_obj_set_style_text_color(_scan_btn_label, C_WHITE, 0);
    lv_obj_set_style_text_font(_scan_btn_label, &lv_font_montserrat_18, 0);
    lv_obj_center(_scan_btn_label);

    /* ---- Poll timer (monitors OTA progress) ---- */
    _poll_timer = lv_timer_create(poll_timer_cb, 500, NULL);

    /* ---- Initial scan ---- */
    scanForFirmware();

    return true;
}
