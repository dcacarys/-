/*
 * C6 Slave OTA — upgrade ESP32-C6 firmware from TF card via SPI/SDIO
 *
 * Put any .bin firmware file in the SD card root directory.
 * Call slave_ota_scan_and_upgrade() to auto-scan and prompt,
 *   or slave_ota_start() to upgrade from a specific path.
 *
 * This module is standalone; it does NOT depend on wifi_ui or any
 * other Application GUI module.
 */

#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Result of an OTA operation */
typedef enum {
    OTA_OK = 0,
    OTA_ERR_MOUNT,       /* SD mount failed */
    OTA_ERR_NO_FILE,     /* no .bin firmware found */
    OTA_ERR_OPEN,        /* cannot open file */
    OTA_ERR_BEGIN,       /* esp_hosted_slave_ota_begin() failed */
    OTA_ERR_WRITE,       /* write chunk failed */
    OTA_ERR_END,         /* finalize failed */
    OTA_ERR_ACTIVATE,    /* activate failed */
    OTA_ERR_IN_PROGRESS, /* another OTA is already running */
    OTA_ERR_CANCELLED,   /* user cancelled */
} ota_result_t;

/** Progress callback — called with: current_bytes, total_bytes, user_data */
typedef void (*ota_progress_cb_t)(long sent, long total, void *user_data);

/**
 * @brief Scan TF card root for a .bin firmware and upgrade ESP32-C6.
 *
 * Reports status and errors via log; callbacks through `on_progress`.
 *
 * @param on_progress  progress callback (may be NULL)
 * @param user_data    user pointer passed to callback
 * @return OTA_OK on success, error code otherwise
 */
ota_result_t slave_ota_scan_and_upgrade(ota_progress_cb_t on_progress, void *user_data);

/**
 * @brief Start C6 OTA from a specific firmware file on TF card.
 *
 * @param file_path    full path to the .bin file on SD (e.g. "/sdcard/c6_fw.bin")
 * @param on_progress  progress callback (may be NULL)
 * @param user_data    user pointer passed to callback
 * @return OTA_OK on success, error code otherwise
 */
ota_result_t slave_ota_start(const char *file_path, ota_progress_cb_t on_progress, void *user_data);

/**
 * @brief Convert ota_result_t to a human-readable string.
 */
const char *ota_result_str(ota_result_t r);

#ifdef __cplusplus
}
#endif
