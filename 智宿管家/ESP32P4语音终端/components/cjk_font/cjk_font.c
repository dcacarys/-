/*
 * CJK font: PIL-rendered GB2312 level-1/common UI patch font with SimSun fallback.
 * No FreeType. No SD card. Used by Chinese UI labels via cjk_font_get().
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "cjk_font.h"
#include "esp_log.h"

LV_FONT_DECLARE(lv_font_simsun_16_cjk);
LV_FONT_DECLARE(cjk_patch_font);

static lv_font_t s_font;

void cjk_font_init(void)
{
    static bool done = false;
    if (done) return;
    done = true;

    s_font = cjk_patch_font;
    s_font.fallback = (lv_font_t *)&lv_font_simsun_16_cjk; // SimSun 6763 glyphs

    ESP_LOGI("cjk_font", "ready: common CJK patch(16px 8bpp) + SimSun fallback");
}

const lv_font_t *cjk_font_get(void)
{
    return &s_font;
}

/* unused stubs */
const lv_font_t *cjk_font_get_ttf(void) { return NULL; }
const lv_font_t *cjk_font_load_ttf(void) { return NULL; }
