/*
 * Shared CJK font: embedded 16x16 bitmap font as the safe default.
 *
 * Usage:
 *   cjk_font_init();                 // Call once at boot
 *   cjk_font_load_ttf();                  // Optional, after SD card is mounted
 *   const lv_font_t *f = cjk_font_get();  // Always valid embedded font
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include "lvgl.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Initialize CJK font bookkeeping (idempotent). */
void cjk_font_init(void);

/** Get the safe default CJK font pointer: embedded 16px bitmap. */
const lv_font_t *cjk_font_get(void);

/** Get the loaded TF-card TTF font pointer, or NULL if unavailable.
 *  Do not use this as a global/system UI font unless the rendering task stack
 *  is sized for FreeType glyph rasterization.
 */
const lv_font_t *cjk_font_get_ttf(void);

/** Try to load a TTF font from /sdcard/FONT/TTF.
 *  Returns the TTF font on success, NULL if not available. */
const lv_font_t *cjk_font_load_ttf(void);

#ifdef __cplusplus
}
#endif
