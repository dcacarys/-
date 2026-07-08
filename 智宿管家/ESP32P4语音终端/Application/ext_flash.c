/*
 * ext_flash.c — External SPI NOR Flash Driver (second chip, MSPI-shared bus)
 *
 * Registers a second NOR flash chip on the MSPI bus (same CLK / D / Q /
 * WP / HOLD traces as the main flash) with CS = GPIO23.  The MSPI
 * controller arbitrates between the two CS lines automatically.
 *
 * Uses ESP‑IDF's `esp_flash` subsystem — no bit‑banging.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "ext_flash.h"

#include <string.h>
#include "esp_log.h"
#include "esp_check.h"
#include "esp_flash_spi_init.h"
#include "sdkconfig.h"

static const char *TAG = "ext_flash";

/* ── internal state ── */
static esp_flash_t      *s_chip  = NULL;
static ext_flash_info_t  s_info;
static bool              s_ready = false;

/* ── JEDEC ID → info (capacity from esp_flash, ID fields decoded manually) ── */

static void decode_jedec(uint32_t id, ext_flash_info_t *info)
{
    memset(info, 0, sizeof(*info));
    info->jedec_id = id;

    uint8_t mfr = (id >> 16) & 0xFF;
    uint8_t typ = (id >> 8)  & 0xFF;
    uint8_t dev = id         & 0xFF;

    switch (mfr) {
    case 0xEF: strlcpy(info->manufacturer, "Winbond",   16); break;
    case 0xC8: strlcpy(info->manufacturer, "GigaDevice",16); break;
    case 0x20: strlcpy(info->manufacturer, "Micron",    16); break;
    case 0x1C: strlcpy(info->manufacturer, "EON",       16); break;
    case 0x9D: strlcpy(info->manufacturer, "ISSI",      16); break;
    case 0xC2: strlcpy(info->manufacturer, "MXIC",      16); break;
    default:   snprintf(info->manufacturer, 16, "MFR_%02X", mfr); break;
    }

    /* Decode common part numbers from (type, device-id) */
    if (mfr == 0xEF) {
        /* Winbond W25X / W25Q series */
        switch (typ) {
        case 0x40:  /* W25Q series, 3.3V */
            switch (dev) {
            case 0x14: snprintf(info->part_number, 24, "W25Q80");   break;  /*  8Mbit */
            case 0x15: snprintf(info->part_number, 24, "W25Q16");   break;  /* 16Mbit */
            case 0x16: snprintf(info->part_number, 24, "W25Q32");   break;  /* 32Mbit */
            case 0x17: snprintf(info->part_number, 24, "W25Q64");   break;  /* 64Mbit */
            case 0x18: snprintf(info->part_number, 24, "W25Q128");  break;  /*128Mbit */
            case 0x19: snprintf(info->part_number, 24, "W25Q256");  break;  /*256Mbit */
            case 0x20: snprintf(info->part_number, 24, "W25Q512");  break;  /*512Mbit */
            case 0x21: snprintf(info->part_number, 24, "W25Q01");   break;  /*  1Gbit */
            default:   snprintf(info->part_number, 24, "W25Q_%02X%02X", typ, dev); break;
            }
            break;
        case 0x60:  /* W25Q series, 1.8V */
            switch (dev) {
            case 0x18: snprintf(info->part_number, 24, "W25Q128DW"); break;
            default:   snprintf(info->part_number, 24, "W25Q_%02X%02X", typ, dev); break;
            }
            break;
        default:
            snprintf(info->part_number, 24, "W_%02X%02X", typ, dev);
            break;
        }
    } else if (mfr == 0xC8) {
        /* GigaDevice GD25Q series */
        snprintf(info->part_number, 24, "GD25Q%u", (unsigned)(info->capacity_bytes / 131072));
    } else {
        snprintf(info->part_number, 24, "0x%02X%02X", typ, dev);
    }
    info->sector_size = EXT_FLASH_SECTOR_SIZE;
    info->block_size  = EXT_FLASH_BLOCK_SIZE;
    info->page_size   = EXT_FLASH_PAGE_SIZE;

    /* capacity is set by caller from esp_flash_get_chip_size() */
}

/* ═══════════════════════════════════════════════════════════════
 * Public API
 * ═══════════════════════════════════════════════════════════════ */

esp_err_t ext_flash_init(ext_flash_info_t *info)
{
    if (s_ready) return ESP_OK;

    /* ── Register the second flash on the MSPI bus ── */
    esp_flash_spi_device_config_t dev_cfg = {
        .host_id       = SPI1_HOST,           /* MSPI controller       */
        .cs_id         = 1,                   /* second CS line        */
        .cs_io_num     = EXT_FLASH_CS_GPIO,   /* GPIO23               */
        .io_mode       = SPI_FLASH_DIO,       /* match main flash      */
        .speed         = 40,                  /* MHz                   */
        .input_delay_ns = 0,
    };

    esp_err_t ret = spi_bus_add_flash_device(&s_chip, &dev_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_add_flash_device failed: 0x%x  ─ "
                 "is GPIO23 wired to the second flash CS?", ret);
        return ret;
    }

    /* ── Probe the chip ── */
    ret = esp_flash_init(s_chip);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_flash_init failed: 0x%x  ─ chip present?", ret);
        spi_bus_remove_flash_device(s_chip);
        s_chip = NULL;
        return ret;
    }

    /* ── Fill info ── */
    uint32_t id = 0;
    esp_flash_read_id(s_chip, &id);
    decode_jedec(id, &s_info);

    /* Use esp_flash's own size detection (always correct) */
    uint32_t size = 0;
    esp_flash_get_size(s_chip, &size);
    s_info.capacity_bytes = size;

    s_ready = true;

    ESP_LOGI(TAG, "Ready: %s %s  %u MB  CS=GPIO%u",
             s_info.manufacturer,
             s_info.part_number,
             (unsigned)(s_info.capacity_bytes / 1048576),
             EXT_FLASH_CS_GPIO);

    if (info) memcpy(info, &s_info, sizeof(s_info));
    return ESP_OK;
}

esp_err_t ext_flash_deinit(void)
{
    if (!s_ready) return ESP_OK;

    esp_err_t ret = esp_flash_erase_region(s_chip, 0, 0); /* no‑op check */
    (void)ret;
    spi_bus_remove_flash_device(s_chip);
    s_chip  = NULL;
    s_ready = false;
    return ESP_OK;
}

esp_err_t ext_flash_read(uint32_t addr, void *buf, size_t len)
{
    ESP_RETURN_ON_FALSE(s_ready, ESP_ERR_INVALID_STATE, TAG, "not init");
    return esp_flash_read(s_chip, buf, addr, len);
}

esp_err_t ext_flash_write(uint32_t addr, const void *data, size_t len)
{
    ESP_RETURN_ON_FALSE(s_ready, ESP_ERR_INVALID_STATE, TAG, "not init");
    return esp_flash_write(s_chip, data, addr, len);
}

esp_err_t ext_flash_erase_sector(uint32_t addr)
{
    ESP_RETURN_ON_FALSE(s_ready, ESP_ERR_INVALID_STATE, TAG, "not init");
    return esp_flash_erase_region(s_chip, addr, EXT_FLASH_SECTOR_SIZE);
}

esp_err_t ext_flash_erase_block(uint32_t addr)
{
    ESP_RETURN_ON_FALSE(s_ready, ESP_ERR_INVALID_STATE, TAG, "not init");
    return esp_flash_erase_region(s_chip, addr, EXT_FLASH_BLOCK_SIZE);
}

esp_err_t ext_flash_erase_chip(void)
{
    ESP_RETURN_ON_FALSE(s_ready, ESP_ERR_INVALID_STATE, TAG, "not init");
    ESP_LOGW(TAG, "Chip erase — may take minutes");
    return esp_flash_erase_chip(s_chip);
}

const ext_flash_info_t *ext_flash_get_info(void)
{
    return s_ready ? &s_info : NULL;
}

bool ext_flash_is_ready(void)
{
    return s_ready;
}

esp_flash_t *ext_flash_get_handle(void)
{
    return s_chip;
}
