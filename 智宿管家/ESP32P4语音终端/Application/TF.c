/*
 * TF card utility — file-system operations on SD card
 *
 * Uses standard C file I/O (fopen / fread / fwrite) with BSP
 * SD-card mount as the underlying layer.
 */

#include "TF.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "esp_check.h"
#include "esp_log.h"
#include "bsp/esp32_p4_function_ev_board.h"

static const char *TAG = "TF";
static bool s_tf_mounted = false;

/* ---------- path helpers ---------- */

static esp_err_t tf_build_path(const char *path, char *out, size_t out_len)
{
    if (path == NULL || path[0] == '\0')
        path = TF_MOUNT_POINT;

    if (strncmp(path, TF_MOUNT_POINT, strlen(TF_MOUNT_POINT)) == 0) {
        if (snprintf(out, out_len, "%s", path) >= (int)out_len)
            return ESP_ERR_INVALID_SIZE;
    } else if (path[0] == '/') {
        if (snprintf(out, out_len, "%s%s", TF_MOUNT_POINT, path) >= (int)out_len)
            return ESP_ERR_INVALID_SIZE;
    } else {
        if (snprintf(out, out_len, "%s/%s", TF_MOUNT_POINT, path) >= (int)out_len)
            return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}

/* ---------- lifecycle ---------- */

esp_err_t TF_Init(void)
{
    if (s_tf_mounted)
        return ESP_OK;

    /* Check if mount point already accessible (mounted by main.cpp startup) */
    DIR *test = opendir(TF_MOUNT_POINT);
    if (test) {
        closedir(test);
        s_tf_mounted = true;
        ESP_LOGI(TAG, "TF card already mounted at %s", TF_MOUNT_POINT);
        return ESP_OK;
    }

    esp_err_t ret = bsp_sdcard_mount();
    if (ret == ESP_OK || ret == ESP_ERR_INVALID_STATE ||
        ret == ESP_ERR_NOT_FOUND) {    /* LDO already acquired */
        s_tf_mounted = true;
        ESP_LOGI(TAG, "TF card mounted at %s", TF_MOUNT_POINT);
        return ESP_OK;
    }

    ESP_LOGE(TAG, "TF card mount failed: %s (0x%x)", esp_err_to_name(ret), ret);
    return ret;
}

esp_err_t TF_Deinit(void)
{
    if (!s_tf_mounted)
        return ESP_OK;

    esp_err_t ret = bsp_sdcard_unmount();
    if (ret == ESP_OK || ret == ESP_ERR_NOT_FOUND) {
        s_tf_mounted = false;
        return ESP_OK;
    }
    ESP_LOGE(TAG, "TF card unmount failed: %s", esp_err_to_name(ret));
    return ret;
}

bool TF_IsMounted(void)                      { return s_tf_mounted; }
const char *TF_MountPoint(void)              { return TF_MOUNT_POINT; }

/* ---------- write ---------- */

esp_err_t TF_WriteFile(const char *path, const void *data, size_t len)
{
    if (!path || !data) return ESP_ERR_INVALID_ARG;
    ESP_RETURN_ON_ERROR(TF_Init(), TAG, "");

    char full[256];
    ESP_RETURN_ON_ERROR(tf_build_path(path, full, sizeof(full)), TAG, "");

    FILE *fp = fopen(full, "wb");
    if (!fp) { ESP_LOGE(TAG, "Open write failed: %s", full); return ESP_FAIL; }
    bool ok = fwrite(data, 1, len, fp) == len;
    fclose(fp);
    return ok ? ESP_OK : ESP_FAIL;
}

esp_err_t TF_AppendFile(const char *path, const void *data, size_t len)
{
    if (!path || !data) return ESP_ERR_INVALID_ARG;
    ESP_RETURN_ON_ERROR(TF_Init(), TAG, "");

    char full[256];
    ESP_RETURN_ON_ERROR(tf_build_path(path, full, sizeof(full)), TAG, "");

    FILE *fp = fopen(full, "ab");
    if (!fp) { ESP_LOGE(TAG, "Open append failed: %s", full); return ESP_FAIL; }
    bool ok = fwrite(data, 1, len, fp) == len;
    fclose(fp);
    return ok ? ESP_OK : ESP_FAIL;
}

/* ---------- read ---------- */

esp_err_t TF_ReadFile(const char *path, void *buf, size_t buf_len, size_t *bytes_read)
{
    if (!path || !buf) return ESP_ERR_INVALID_ARG;
    ESP_RETURN_ON_ERROR(TF_Init(), TAG, "");

    char full[256];
    ESP_RETURN_ON_ERROR(tf_build_path(path, full, sizeof(full)), TAG, "");

    FILE *fp = fopen(full, "rb");
    if (!fp) { ESP_LOGE(TAG, "Open read failed: %s", full); return ESP_FAIL; }

    size_t n = fread(buf, 1, buf_len, fp);
    bool err = ferror(fp) != 0;
    fclose(fp);
    if (bytes_read) *bytes_read = n;
    return err ? ESP_FAIL : ESP_OK;
}

esp_err_t TF_ReadTextFile(const char *path, char *buf, size_t buf_len)
{
    if (!buf || buf_len == 0) return ESP_ERR_INVALID_ARG;
    size_t n = 0;
    esp_err_t ret = TF_ReadFile(path, buf, buf_len - 1, &n);
    buf[n] = '\0';
    return ret;
}

/* ---------- info / delete ---------- */

bool TF_FileExists(const char *path)
{
    if (!path) return false;
    char full[256];
    if (tf_build_path(path, full, sizeof(full)) != ESP_OK) return false;
    struct stat st;
    return stat(full, &st) == 0;
}

esp_err_t TF_FileSize(const char *path, size_t *size)
{
    if (!path || !size) return ESP_ERR_INVALID_ARG;
    char full[256];
    ESP_RETURN_ON_ERROR(tf_build_path(path, full, sizeof(full)), TAG, "");
    struct stat st;
    if (stat(full, &st) != 0) return ESP_FAIL;
    *size = (size_t)st.st_size;
    return ESP_OK;
}

esp_err_t TF_DeleteFile(const char *path)
{
    if (!path) return ESP_ERR_INVALID_ARG;
    char full[256];
    ESP_RETURN_ON_ERROR(tf_build_path(path, full, sizeof(full)), TAG, "");
    return unlink(full) == 0 ? ESP_OK : ESP_FAIL;
}

/* ---------- directory listing ---------- */

esp_err_t TF_ListDir(const char *path, tf_list_cb_t cb, void *user_ctx)
{
    if (!cb) return ESP_ERR_INVALID_ARG;
    ESP_RETURN_ON_ERROR(TF_Init(), TAG, "");

    char dir_path[256];
    ESP_RETURN_ON_ERROR(tf_build_path(path, dir_path, sizeof(dir_path)), TAG, "");

    DIR *d = opendir(dir_path);
    if (!d) { ESP_LOGE(TAG, "opendir failed: %s", dir_path); return ESP_FAIL; }

    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        char   fp[264];
        struct stat st;
        bool   is_dir = (e->d_type == DT_DIR);
        size_t sz     = 0;

        snprintf(fp, sizeof(fp), "%s/%s", dir_path, e->d_name);
        if (stat(fp, &st) == 0) {
            is_dir = S_ISDIR(st.st_mode);
            sz     = (size_t)st.st_size;
        }
        cb(e->d_name, is_dir, sz, user_ctx);
    }
    closedir(d);
    return ESP_OK;
}
