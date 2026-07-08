/*
 * MemoryMonitor — ESP32-P4 RAM / PSRAM / Flash 实时监控
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "MemoryMonitor.hpp"

#include <stdio.h>
#include "esp_heap_caps.h"
#include "esp_flash.h"
#include "esp_partition.h"
#include "esp_log.h"
#include "esp_spiffs.h"
#include "cjk_font.h"

using namespace std;

static const char *TAG = "MemMon";

LV_IMG_DECLARE(img_app_memory_monitor);

/* Colours */
#define C_BG       lv_color_hex(0x121218)
#define C_CARD     lv_color_hex(0x1E1E2A)
#define C_BAR_BG   lv_color_hex(0x333344)
#define C_WHITE    lv_color_hex(0xFFFFFF)
#define C_DIM      lv_color_hex(0x888888)

#define BAR_H       28
#define CARD_GAP    12
#define CONTENT_LR  16
#define TOP_BAR_H   50
#define CARD_H      100

MemoryMonitor::MemoryMonitor()
    : ESP_Brookesia_PhoneApp("Memory", &img_app_memory_monitor, true)
{
}

MemoryMonitor::~MemoryMonitor() {}

bool MemoryMonitor::init(void)  { return true; }

bool MemoryMonitor::run(void)   { buildUi();  return true; }

bool MemoryMonitor::pause(void)
{
    if (_refresh_timer) { lv_timer_del(_refresh_timer); _refresh_timer = NULL; }
    return true;
}

bool MemoryMonitor::back(void)  { return notifyCoreClosed(); }

bool MemoryMonitor::close(void)
{
    if (_refresh_timer) { lv_timer_del(_refresh_timer); _refresh_timer = NULL; }
    _top_bar   = NULL;
    _title_label = NULL;
    return true;
}

/* ── Helpers ── */

static void set_bar(lv_obj_t *bar, size_t used, size_t total)
{
    if (total == 0) { lv_bar_set_value(bar, 0, LV_ANIM_OFF); return; }
    int pct = (int)((uint64_t)used * 100 / total);
    if (pct > 100) pct = 100;
    lv_bar_set_value(bar, pct, LV_ANIM_OFF);
}

static void format_size(char *buf, size_t sz, size_t free_bytes, size_t total_bytes)
{
    size_t used = total_bytes - free_bytes;
    if (total_bytes >= 1024 * 1024)
        snprintf(buf, sz, "%u / %u MB",
                 (unsigned)(used  / 1048576),
                 (unsigned)(total_bytes / 1048576));
    else
        snprintf(buf, sz, "%u / %u KB",
                 (unsigned)(used  / 1024),
                 (unsigned)(total_bytes / 1024));
}

static uint32_t get_partition_size(esp_partition_type_t type,
                                   esp_partition_subtype_t subtype,
                                   const char *label)
{
    const esp_partition_t *part = esp_partition_find_first(type, subtype, label);
    return part ? part->size : 0;
}

/* ── UI ── */

void MemoryMonitor::buildUi(void)
{
    lv_area_t a = getVisualArea();
    int cw = a.x2 - a.x1;
    int ch = a.y2 - a.y1;

    /* Top bar */
    _top_bar = lv_obj_create(lv_scr_act());
    lv_obj_set_size(_top_bar, cw, TOP_BAR_H);
    lv_obj_align(_top_bar, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(_top_bar, lv_color_hex(0x202030), 0);
    lv_obj_set_style_border_width(_top_bar, 0, 0);
    lv_obj_set_style_radius(_top_bar, 0, 0);
    lv_obj_clear_flag(_top_bar, LV_OBJ_FLAG_SCROLLABLE);

    /* Back button */
    lv_obj_t *bb = lv_btn_create(_top_bar);
    lv_obj_set_size(bb, 82, 34);
    lv_obj_align(bb, LV_ALIGN_LEFT_MID, 6, 0);
    lv_obj_set_style_bg_color(bb, lv_color_hex(0x333344), 0);
    lv_obj_set_style_radius(bb, 6, 0);
    lv_obj_add_event_cb(bb, backCb, LV_EVENT_CLICKED, this);
    lv_obj_t *bbl = lv_label_create(bb);
    lv_label_set_text(bbl, "\xe5\x9b\x9e\xe9\x80\x80");
    lv_obj_set_style_text_font(bbl, cjk_font_get(), 0);
    lv_obj_center(bbl);

    /* Title */
    _title_label = lv_label_create(_top_bar);
    lv_label_set_text(_title_label, "\xe5\x86\x85\xe5\xad\x98\xe7\x9b\x91\xe6\x8e\xa7");
    lv_obj_set_style_text_color(_title_label, C_WHITE, 0);
    lv_obj_set_style_text_font(_title_label, cjk_font_get(), 0);
    lv_obj_center(_title_label);

    /* ── Content area ── */
    int card_w    = cw - CONTENT_LR * 2;
    int start_y   = TOP_BAR_H + 10;

    const char *titles[] = {
        "\xe5\x86\x85\xe9\x83\xa8\xe5\x86\x85\xe5\xad\x98",
        "\xe5\xa4\x96\xe9\x83\xa8 PSRAM",
        "\xe5\xa4\x96\xe9\x83\xa8 Flash",
        "DMA \xe5\x86\x85\xe5\xad\x98",
    };
    lv_obj_t  **bars[]   = { &_bar_int, &_bar_psram, &_bar_flash, &_bar_dma };
    lv_obj_t  **lbls[]   = { &_lbl_int, &_lbl_psram, &_lbl_flash, &_lbl_dma };
    lv_obj_t  **ttls[]   = { &_ttl_int, &_ttl_psram, &_ttl_flash, &_ttl_dma };

    for (int i = 0; i < 4; i++) {
        int y = start_y + i * (CARD_H + CARD_GAP);

        /* Card background */
        lv_obj_t *card = lv_obj_create(lv_scr_act());
        lv_obj_set_size(card, card_w, CARD_H);
        lv_obj_set_pos(card, CONTENT_LR, y);
        lv_obj_set_style_bg_color(card, C_CARD, 0);
        lv_obj_set_style_radius(card, 10, 0);
        lv_obj_set_style_border_width(card, 0, 0);
        lv_obj_set_style_pad_all(card, 10, 0);
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

        /* Module name — prominent top-left */
        *ttls[i] = lv_label_create(card);
        lv_label_set_text(*ttls[i], titles[i]);
        lv_obj_set_style_text_color(*ttls[i], C_WHITE, 0);
        lv_obj_set_style_text_font(*ttls[i], cjk_font_get(), 0);
        lv_obj_align(*ttls[i], LV_ALIGN_TOP_LEFT, 2, 6);

        /* Value label —  used / total — right side */
        *lbls[i] = lv_label_create(card);
        lv_label_set_text(*lbls[i], "-- / --");
        lv_obj_set_style_text_color(*lbls[i], C_DIM, 0);
        lv_obj_set_style_text_font(*lbls[i], &lv_font_montserrat_16, 0);
        lv_obj_align(*lbls[i], LV_ALIGN_TOP_RIGHT, -2, 8);

        /* Progress bar at the bottom */
        *bars[i] = lv_bar_create(card);
        lv_obj_set_size(*bars[i], card_w - 20, BAR_H);
        lv_obj_align(*bars[i], LV_ALIGN_BOTTOM_MID, 0, -6);
        lv_obj_set_style_bg_color(*bars[i], C_BAR_BG, LV_PART_MAIN);
        lv_obj_set_style_radius(*bars[i], 6, LV_PART_MAIN);
        lv_obj_set_style_radius(*bars[i], 6, LV_PART_INDICATOR);

        lv_color_t bar_colors[] = {
            lv_color_hex(0x2195F6),
            lv_color_hex(0x4CAF50),
            lv_color_hex(0xFF9800),
            lv_color_hex(0xE91E63),
        };
        lv_obj_set_style_bg_color(*bars[i], bar_colors[i], LV_PART_INDICATOR);
    }

    /* Initial refresh */
    refreshBars();

    /* Auto refresh every 2 seconds */
    _refresh_timer = lv_timer_create(refreshTimerCb, 2000, this);
}

void MemoryMonitor::refreshBars(void)
{
    char buf[48];

    /* Internal RAM */
    size_t int_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    size_t int_total= heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
    set_bar(_bar_int, int_total - int_free, int_total);
    format_size(buf, sizeof(buf), int_free, int_total);
    if (_lbl_int) lv_label_set_text(_lbl_int, buf);

    /* PSRAM */
    size_t ps_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t ps_total= heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    set_bar(_bar_psram, ps_total - ps_free, ps_total);
    format_size(buf, sizeof(buf), ps_free, ps_total);
    if (_lbl_psram) lv_label_set_text(_lbl_psram, buf);

    /* Flash: 32MB layout, app/model reserved plus actual SPIFFS usage. */
    uint32_t flash_total = 32 * 1024 * 1024;
    esp_flash_get_size(NULL, &flash_total);

    size_t spiffs_total = 0;
    size_t spiffs_used = 0;
    esp_err_t spiffs_ret = esp_spiffs_info("storage", &spiffs_total, &spiffs_used);
    if (spiffs_ret != ESP_OK) {
        ESP_LOGW(TAG, "Failed to read SPIFFS usage: %s", esp_err_to_name(spiffs_ret));
        spiffs_used = 0;
    }

    uint64_t flash_used =
        get_partition_size(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, "nvs") +
        get_partition_size(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_PHY, "phy_init") +
        get_partition_size(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, NULL) +
        get_partition_size(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "model") +
        spiffs_used;

    if (flash_used > flash_total) {
        flash_used = flash_total;
    }

    set_bar(_bar_flash, (size_t)flash_used, flash_total);
    snprintf(buf, sizeof(buf), "~%lu / %lu MB",
             (unsigned long)(flash_used / 1048576),
             (unsigned long)(flash_total / 1048576));
    if (_lbl_flash) lv_label_set_text(_lbl_flash, buf);

    /* DMA */
    size_t dma_free = heap_caps_get_free_size(MALLOC_CAP_DMA);
    size_t dma_total= heap_caps_get_total_size(MALLOC_CAP_DMA);
    set_bar(_bar_dma, dma_total - dma_free, dma_total);
    format_size(buf, sizeof(buf), dma_free, dma_total);
    if (_lbl_dma) lv_label_set_text(_lbl_dma, buf);
}

/* ── Callbacks ── */

void MemoryMonitor::backCb(lv_event_t *e)
{
    MemoryMonitor *app = (MemoryMonitor *)lv_event_get_user_data(e);
    if (app) app->notifyCoreClosed();
}

void MemoryMonitor::refreshTimerCb(lv_timer_t *t)
{
    MemoryMonitor *app = (MemoryMonitor *)t->user_data;
    if (app) app->refreshBars();
}
