/*
 * TF card utility — mount / read / write / list SD card files
 *
 * Wraps bsp_sdcard_mount/unmount with C standard file I/O (fopen/fread/fwrite).
 * Use TF_Init() before any operation; it is idempotent.
 */

#ifndef TF_H
#define TF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Must match BSP SD mount point (CONFIG_BSP_SD_MOUNT_POINT) */
#ifndef TF_MOUNT_POINT
#define TF_MOUNT_POINT "/sdcard"
#endif

/** Callback for TF_ListDir — called once per entry. */
typedef void (*tf_list_cb_t)(const char *name, bool is_dir, size_t size, void *user_ctx);

/* ---------- lifecycle ---------- */
esp_err_t   TF_Init(void);
esp_err_t   TF_Deinit(void);
bool        TF_IsMounted(void);
const char *TF_MountPoint(void);

/* ---------- file operations ---------- */
esp_err_t TF_WriteFile  (const char *path, const void *data, size_t len);
esp_err_t TF_AppendFile (const char *path, const void *data, size_t len);
esp_err_t TF_ReadFile   (const char *path, void *buffer, size_t buffer_len, size_t *bytes_read);
esp_err_t TF_ReadTextFile(const char *path, char *buffer, size_t buffer_len);

bool      TF_FileExists (const char *path);
esp_err_t TF_FileSize   (const char *path, size_t *size);
esp_err_t TF_DeleteFile (const char *path);
esp_err_t TF_ListDir    (const char *path, tf_list_cb_t cb, void *user_ctx);

#ifdef __cplusplus
}
#endif

#endif /* TF_H */
