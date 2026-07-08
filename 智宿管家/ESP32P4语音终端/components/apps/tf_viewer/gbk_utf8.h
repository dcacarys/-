/*
 * GBK → UTF-8 conversion utility for embedded systems.
 *
 * Handles the GB2312 subset of GBK (lead bytes 0xA1–0xF7).
 * Characters outside this range are rendered as "\\xNN".
 *
 * The conversion table maps each (lead, trail) pair in the GB2312
 * grid to its Unicode code-point.  Entries that are not assigned
 * are stored as 0x0000 (skipped on output).
 *
 * This covers ~7445 characters including:
 *   - Chinese punctuation, fullwidth ASCII (A1–A3)
 *   - Hiragana, Katakana (A4–A5)
 *   - Greek, Cyrillic (A6–A7)
 *   - Pinyin / box-drawing (A8–A9)
 *   - CJK Unified Ideographs level 1 (B0–D7)
 *   - CJK Unified Ideographs level 2 (D8–F7)
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Convert a GBK-encoded string to UTF-8.
 *
 * @param gbk      null-terminated GBK input
 * @param utf8_out output buffer for UTF-8 result
 * @param out_size size of utf8_out buffer
 * @return number of bytes written to utf8_out (excluding terminator),
 *         or 0 on error.
 */
size_t gbk_to_utf8(const char *gbk, char *utf8_out, size_t out_size);

/**
 * @brief Quick check: does this string contain any GBK two-byte sequences?
 *        (i.e. bytes >= 0x81)
 */
int gbk_has_cjk(const char *s);

#ifdef __cplusplus
}
#endif
