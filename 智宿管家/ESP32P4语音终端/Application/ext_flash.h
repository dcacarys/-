/*
 * ext_flash.h — External SPI NOR Flash Driver (Second Flash Chip)
 *
 * Shares the **MSPI bus** (same CLK / D / Q / WP / HOLD traces as the
 * main flash chip on the PCB) with a different Chip Select line on
 * GPIO23.  This is the standard "dual‑flash" topology on ESP32‑P4.
 *
 * Hardware:
 *   - CLK, MOSI, MISO, WP, HOLD → same physical traces as main flash
 *   - CS → GPIO23 (pin‑header expansion pin, per PIN_USAGE.md)
 *
 * The MSPI controller handles arbitration between the two CS lines;
 * no GPIO‑matrix routing is needed for the shared data/clock pads.
 *
 * API mirrors the standard NOR‑flash command set (read / write / erase)
 * through ESP‑IDF's `esp_flash` subsystem.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef EXT_FLASH_H
#define EXT_FLASH_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"
#include "esp_flash.h"
#include "driver/gpio.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ── pin configuration ── */
#define EXT_FLASH_CS_GPIO   GPIO_NUM_23   /* second CS — per PIN_USAGE.md */

/* ── flash geometry (auto‑detected; defaults for W25Q128) ── */
#define EXT_FLASH_SECTOR_SIZE    4096    /* 4 KB */
#define EXT_FLASH_BLOCK_SIZE    65536    /* 64 KB */
#define EXT_FLASH_PAGE_SIZE       256

/* ── flash info ── */
typedef struct {
    uint32_t    jedec_id;           /* 3-byte manufacturer + device ID */
    uint32_t    capacity_bytes;
    uint32_t    sector_size;
    uint32_t    block_size;
    uint32_t    page_size;
    char        manufacturer[16];
    char        part_number[24];
} ext_flash_info_t;

/* ═══════════════════════════════════════════════════════════════
 * Public API
 * ═══════════════════════════════════════════════════════════════ */

/**
 * @brief  Initialise the external flash and probe the chip.
 *
 * Registers the second flash chip on the MSPI bus with CS = GPIO23.
 * Populates `info` with detected geometry.
 *
 * @param info  [out] may be NULL
 * @return ESP_OK on success
 */
esp_err_t ext_flash_init(ext_flash_info_t *info);

/**
 * @brief  De‑initialise.
 */
esp_err_t ext_flash_deinit(void);

/**
 * @brief  Read `len` bytes from `addr` into `buf`.
 */
esp_err_t ext_flash_read(uint32_t addr, void *buf, size_t len);

/**
 * @brief  Program `data` (page‑boundary aware) to `addr`.
 *
 * Sector(s) must be erased first.
 */
esp_err_t ext_flash_write(uint32_t addr, const void *data, size_t len);

/**
 * @brief  Erase one 4 KB sector.
 */
esp_err_t ext_flash_erase_sector(uint32_t addr);

/**
 * @brief  Erase one 64 KB block.
 */
esp_err_t ext_flash_erase_block(uint32_t addr);

/**
 * @brief  Full chip erase (may take 30–200 s).
 */
esp_err_t ext_flash_erase_chip(void);

/**
 * @brief  Get cached info (call ext_flash_init first).
 */
const ext_flash_info_t *ext_flash_get_info(void);

/**
 * @brief  Is the chip ready?
 */
bool ext_flash_is_ready(void);

/**
 * @brief  Raw esp_flash_t handle for advanced use (partition API, etc.).
 */
esp_flash_t *ext_flash_get_handle(void);

#ifdef __cplusplus
}
#endif

#endif /* EXT_FLASH_H */
