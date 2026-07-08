/*
 * GBK → UTF-8 converter (GB2312 subset).
 *
 * Covers all 7445 assigned codepoints in the GB2312 grid
 * (lead 0xA1–0xF7 × trail 0xA1–0xFE).
 *
 * Characters outside GB2312 are rendered as "\\xNN" hex escapes.
 * ASCII bytes (0x00–0x7F) pass through unchanged.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "gbk_utf8.h"
#include <stdio.h>
#include <string.h>

/* ──────────── generated table (16 KB) ──────────── */

#define GB_ROWS   (0xF7 - 0xA1 + 1)   /* 87 */
#define GB_COLS   (0xFE - 0xA1 + 1)   /* 94 */
#define GB_TOTAL  (GB_ROWS * GB_COLS)  /* 8178 */

#include "gbk_table.inc"

/* ──────────── UTF-8 encoder ──────────── */

static inline int utf8_encode(uint32_t cp, char *out)
{
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 |  (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 |  (cp       & 0x3F));
        return 3;
    }
    /* surrogate pairs / beyond BMP — rare in GBK, skip */
    return 0;
}

/* ──────────── GBK → UTF-8 ──────────── */

size_t gbk_to_utf8(const char *gbk, char *utf8_out, size_t out_size)
{
    if (!gbk || !utf8_out || out_size < 2)
        return 0;

    const uint8_t *src = (const uint8_t *)gbk;
    char *dst = utf8_out;
    char *dst_end = utf8_out + out_size - 1; /* reserve space for NUL */

    while (*src && dst < dst_end) {
        uint8_t b1 = *src;

        if (b1 < 0x80) {
            /* ASCII — pass through */
            *dst++ = (char)b1;
            src++;
            continue;
        }

        if (b1 >= 0x81 && b1 <= 0xFE) {
            /* Possibly a GBK two-byte sequence */
            uint8_t b2 = *(src + 1);
            if (b2 == 0) break; /* unexpected end of string */

            uint32_t cp = 0;

            /* Check if within GB2312 grid */
            if (b1 >= 0xA1 && b1 <= 0xF7 &&
                b2 >= 0xA1 && b2 <= 0xFE) {
                int row = b1 - 0xA1;
                int col = b2 - 0xA1;
                int idx = row * GB_COLS + col;
                if (idx >= 0 && idx < GB_TOTAL) {
                    cp = gb2312_unicode_table[idx];
                }
            }

            if (cp != 0) {
                int n = utf8_encode(cp, dst);
                if (n > 0 && dst + n <= dst_end) {
                    dst += n;
                } else {
                    break; /* output buffer full */
                }
            } else {
                /* Unmapped GBK byte — render as hex escape */
                if (dst + 5 <= dst_end) {
                    dst += snprintf(dst, 5, "\\x%02X", b1);
                } else break;
            }
            src += 2;
            continue;
        }

        /* Lone high byte (>= 0x80) not in GBK range — escape it */
        if (dst + 5 <= dst_end) {
            dst += snprintf(dst, 5, "\\x%02X", b1);
        } else break;
        src++;
    }

    *dst = '\0';
    return (size_t)(dst - utf8_out);
}

int gbk_has_cjk(const char *s)
{
    if (!s) return 0;
    while (*s) {
        uint8_t b = (uint8_t)*s;
        if (b >= 0x81 && b <= 0xFE)
            return 1;
        s++;
    }
    return 0;
}
