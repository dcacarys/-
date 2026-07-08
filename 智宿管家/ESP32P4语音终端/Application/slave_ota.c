/*
 * C6 Slave OTA — Send firmware to ESP32-C6 via SPI transport
 *
 * Usage:
 *   - Place firmware .bin in TF card root
 *   - Call slave_ota_scan_and_upgrade() to auto-detect and flash
 *   - Or call slave_ota_start("/sdcard/fw.bin") with a specific path
 *
 * This is a synchronous blocking call (runs in the calling task).
 * For non-blocking use, wrap in a FreeRTOS task.
 *
 * Dependencies: TF.h  esp_hosted_ota.h
 */

#include "slave_ota.h"
#include "TF.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <dirent.h>

#include "esp_log.h"
#include "esp_hosted_ota.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TAG "slave_ota"

#define CHUNK_SIZE    256
#define CHUNK_DELAY_MS 8

/* ---------- result string ---------- */

const char *ota_result_str(ota_result_t r)
{
    switch (r) {
    case OTA_OK:            return "OK";
    case OTA_ERR_MOUNT:     return "SD card mount failed";
    case OTA_ERR_NO_FILE:   return "No .bin firmware found";
    case OTA_ERR_OPEN:      return "Cannot open file";
    case OTA_ERR_BEGIN:     return "OTA begin failed";
    case OTA_ERR_WRITE:     return "Write chunk failed";
    case OTA_ERR_END:       return "OTA verify failed";
    case OTA_ERR_ACTIVATE:  return "Activate failed";
    case OTA_ERR_IN_PROGRESS: return "OTA already running";
    case OTA_ERR_CANCELLED: return "Cancelled";
    default:                return "Unknown";
    }
}

static volatile bool s_running = false;

/* ---------- internal OTA worker ---------- */

static ota_result_t ota_do(const char *path, ota_progress_cb_t on_progress, void *user_data)
{
    s_running = true;

    ESP_LOGI(TAG, "===== OTA START: %s =====", path);

    /* 1. Open firmware */
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        ESP_LOGE(TAG, "Cannot open: %s", path);
        s_running = false;
        return OTA_ERR_OPEN;
    }

    fseek(fp, 0, SEEK_END);
    long total = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (total <= 0) { fclose(fp); s_running = false; return OTA_ERR_OPEN; }

    ESP_LOGI(TAG, "Size: %ld bytes, chunk=%d delay=%dms", total, CHUNK_SIZE, CHUNK_DELAY_MS);

    /* 2. Begin OTA */
    esp_err_t err = esp_hosted_slave_ota_begin();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "begin failed: 0x%x", err);
        fclose(fp); s_running = false;
        return OTA_ERR_BEGIN;
    }

    /* 3. Stream data */
    uint8_t chunk[CHUNK_SIZE];
    long sent = 0;
    int  last_pct = -1;
    size_t read;

    while ((read = fread(chunk, 1, CHUNK_SIZE, fp)) > 0) {
        err = esp_hosted_slave_ota_write(chunk, (uint32_t)read);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "write failed at %ld/%ld: 0x%x", sent, total, err);
            fclose(fp);
            esp_hosted_slave_ota_end();
            s_running = false;
            return OTA_ERR_WRITE;
        }
        sent += (long)read;
        int pct = (int)(sent * 100 / total);
        if ((pct - last_pct) >= 5 || sent == total) {
            last_pct = pct;
            ESP_LOGI(TAG, "%ld/%ld KB (%d%%)", sent / 1024, total / 1024, pct);
        }
        if (on_progress) on_progress(sent, total, user_data);
        vTaskDelay(pdMS_TO_TICKS(CHUNK_DELAY_MS));
    }
    fclose(fp);

    /* 4. End OTA */
    ESP_LOGI(TAG, "Data sent, verifying...");
    err = esp_hosted_slave_ota_end();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "end failed: 0x%x", err);
        s_running = false;
        return OTA_ERR_END;
    }

    /* 5. Activate (re-boots C6) */
    ESP_LOGI(TAG, "===== OTA SUCCESS, activating =====");
    err = esp_hosted_slave_ota_activate();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "activate failed: 0x%x", err);
        s_running = false;
        return OTA_ERR_ACTIVATE;
    }

    s_running = false;
    return OTA_OK;
}

/* ---------- public API ---------- */

ota_result_t slave_ota_start(const char *file_path, ota_progress_cb_t on_progress, void *user_data)
{
    if (s_running) {
        ESP_LOGW(TAG, "OTA already in progress");
        return OTA_ERR_IN_PROGRESS;
    }
    if (!file_path || !file_path[0])
        return OTA_ERR_OPEN;

    /* Ensure SD is mounted */
    esp_err_t ret = TF_Init();
    if (ret != ESP_OK) return OTA_ERR_MOUNT;

    return ota_do(file_path, on_progress, user_data);
}

ota_result_t slave_ota_scan_and_upgrade(ota_progress_cb_t on_progress, void *user_data)
{
    if (s_running) {
        ESP_LOGW(TAG, "OTA already in progress");
        return OTA_ERR_IN_PROGRESS;
    }

    /* Ensure SD is mounted */
    esp_err_t ret = TF_Init();
    if (ret != ESP_OK) return OTA_ERR_MOUNT;

    /* Scan for first .bin file */
    char found[256] = {0};
    DIR *d = opendir("/sdcard");
    if (d) {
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
    }

    if (!found[0]) return OTA_ERR_NO_FILE;

    return ota_do(found, on_progress, user_data);
}
