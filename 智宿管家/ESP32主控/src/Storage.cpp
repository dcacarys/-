#include "Storage.h"
#include "System_Time.h"

#include <nvs.h>
#include <nvs_flash.h>

namespace {
const char *kPartition = "storage";
const char *kNamespace = "store";
const char *kKeyWriteIndex = "write_index";
const char *kKeyCount = "count";
const char *kKeyUploadIndex = "upload_index";

bool readU32(nvs_handle_t handle, const char *key, uint32_t *out) {
	if (!out) return false;
	esp_err_t err = nvs_get_u32(handle, key, out);
	if (err == ESP_ERR_NVS_NOT_FOUND) {
		*out = 0;
		return true;
	}
	return err == ESP_OK;
}

bool writeU32(nvs_handle_t handle, const char *key, uint32_t value) {
	return nvs_set_u32(handle, key, value) == ESP_OK;
}

String recordKey(uint32_t index) {
	char buf[16];
	snprintf(buf, sizeof(buf), "r%08lu", static_cast<unsigned long>(index));
	return String(buf);
}
} // namespace

// 初始化 storage 分区的 NVS，必要时自动擦除并重建。
bool storageBegin() {
	esp_err_t err = nvs_flash_init_partition(kPartition);
	if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
		if (nvs_flash_erase_partition(kPartition) != ESP_OK) return false;
		err = nvs_flash_init_partition(kPartition);
	}
	return err == ESP_OK;
}

// 释放 storage 分区的 NVS 资源。
void storageEnd() {
	nvs_flash_deinit_partition(kPartition);
}

// 追加写入一条记录（断电不丢失）。
bool storageWrite(const uint8_t *data, size_t len) {
	if (!data || len == 0) return false;

	nvs_handle_t handle;
	esp_err_t err = nvs_open_from_partition(kPartition, kNamespace, NVS_READWRITE, &handle);
	if (err != ESP_OK) return false;

	uint32_t writeIndex = 0;
	uint32_t count = 0;
	if (!readU32(handle, kKeyWriteIndex, &writeIndex) || !readU32(handle, kKeyCount, &count)) {
		nvs_close(handle);
		return false;
	}

	String key = recordKey(writeIndex);
	err = nvs_set_blob(handle, key.c_str(), data, len);
	if (err != ESP_OK) {
		nvs_close(handle);
		return false;
	}

	writeIndex++;
	count++;
	if (!writeU32(handle, kKeyWriteIndex, writeIndex) || !writeU32(handle, kKeyCount, count)) {
		nvs_close(handle);
		return false;
	}

	err = nvs_commit(handle);
	nvs_close(handle);
	return err == ESP_OK;
}

// 追加写入字符串记录。
bool storageWriteString(const String &value) {
	return storageWrite(reinterpret_cast<const uint8_t *>(value.c_str()), value.length());
}

// 按序号读取记录到缓冲区。
bool storageRead(uint32_t index, uint8_t *out, size_t maxLen, size_t *outLen) {
	if (!out || maxLen == 0) return false;

	nvs_handle_t handle;
	esp_err_t err = nvs_open_from_partition(kPartition, kNamespace, NVS_READONLY, &handle);
	if (err != ESP_OK) return false;

	String key = recordKey(index);
	size_t required = 0;
	err = nvs_get_blob(handle, key.c_str(), nullptr, &required);
	if (err != ESP_OK || required == 0 || required > maxLen) {
		nvs_close(handle);
		return false;
	}

	err = nvs_get_blob(handle, key.c_str(), out, &required);
	nvs_close(handle);
	if (err != ESP_OK) return false;

	if (outLen) *outLen = required;
	return true;
}

// 按序号读取记录为字符串。
bool storageReadString(uint32_t index, String &out) {
	nvs_handle_t handle;
	esp_err_t err = nvs_open_from_partition(kPartition, kNamespace, NVS_READONLY, &handle);
	if (err != ESP_OK) return false;

	String key = recordKey(index);
	size_t required = 0;
	err = nvs_get_blob(handle, key.c_str(), nullptr, &required);
	if (err != ESP_OK || required == 0) {
		nvs_close(handle);
		return false;
	}

	uint8_t *buf = static_cast<uint8_t *>(malloc(required + 1));
	if (!buf) {
		nvs_close(handle);
		return false;
	}
	err = nvs_get_blob(handle, key.c_str(), buf, &required);
	nvs_close(handle);
	if (err != ESP_OK) {
		free(buf);
		return false;
	}
	buf[required] = 0;
	out = String(reinterpret_cast<char *>(buf));
	free(buf);
	return true;
}

// 获取当前写入序号（持久化）。
uint32_t storageGetWriteIndex() {
	nvs_handle_t handle;
	esp_err_t err = nvs_open_from_partition(kPartition, kNamespace, NVS_READONLY, &handle);
	if (err != ESP_OK) return 0;
	uint32_t writeIndex = 0;
	readU32(handle, kKeyWriteIndex, &writeIndex);
	nvs_close(handle);
	return writeIndex;
}

// 获取已写入记录总数（持久化）。
uint32_t storageGetCount() {
	nvs_handle_t handle;
	esp_err_t err = nvs_open_from_partition(kPartition, kNamespace, NVS_READONLY, &handle);
	if (err != ESP_OK) return 0;
	uint32_t count = 0;
	readU32(handle, kKeyCount, &count);
	nvs_close(handle);
	return count;
}

// 清空所有记录并重置索引。
bool storageClear() {
	nvs_handle_t handle;
	esp_err_t err = nvs_open_from_partition(kPartition, kNamespace, NVS_READWRITE, &handle);
	if (err != ESP_OK) return false;

	err = nvs_erase_all(handle);
	if (err != ESP_OK) {
		nvs_close(handle);
		return false;
	}

	if (!writeU32(handle, kKeyWriteIndex, 0) || !writeU32(handle, kKeyCount, 0) ||
		!writeU32(handle, kKeyUploadIndex, 0)) {
		nvs_close(handle);
		return false;
	}

	err = nvs_commit(handle);
	nvs_close(handle);
	return err == ESP_OK;
}

// 存储时间+ADC+温湿度记录，成功返回写入位置，失败返回-1，空间满返回-2
int32_t storageStoreEnv(int adcValue, float temperature, int humidity) {
	String timeStr;
	if (!systemTimeGetString(timeStr, "%m%d%H%M%S")) {
		return -1;
	}

	String record = timeStr;
	record += ",";
	record += String(adcValue);
	record += ",";
	record += String(temperature, 1);
	record += ",";
	record += String(humidity);

	nvs_handle_t handle;
	esp_err_t err = nvs_open_from_partition(kPartition, kNamespace, NVS_READWRITE, &handle);
	if (err != ESP_OK) return -1;

	uint32_t writeIndex = 0;
	uint32_t count = 0;
	uint32_t uploadIndex = 0;
	if (!readU32(handle, kKeyWriteIndex, &writeIndex) || !readU32(handle, kKeyCount, &count)) {
		nvs_close(handle);
		return -1;
	}
	readU32(handle, kKeyUploadIndex, &uploadIndex);

	String key = recordKey(writeIndex);
	err = nvs_set_blob(handle, key.c_str(), record.c_str(), record.length());
	if (err == ESP_ERR_NVS_NOT_ENOUGH_SPACE || err == ESP_ERR_NVS_NO_FREE_PAGES) {
		nvs_close(handle);
		return -2;
	}
	if (err != ESP_OK) {
		nvs_close(handle);
		return -1;
	}

	writeIndex++;
	count++;
	if (!writeU32(handle, kKeyWriteIndex, writeIndex) || !writeU32(handle, kKeyCount, count) ||
		!writeU32(handle, kKeyUploadIndex, uploadIndex)) {
		nvs_close(handle);
		return -1;
	}

	err = nvs_commit(handle);
	nvs_close(handle);
	if (err != ESP_OK) return -1;

	return static_cast<int32_t>(writeIndex - 1);
}

// 读取下一条待上传记录（不删除）
bool storagePeekNextRecord(String &out, uint32_t *index) {
	nvs_handle_t handle;
	esp_err_t err = nvs_open_from_partition(kPartition, kNamespace, NVS_READONLY, &handle);
	if (err != ESP_OK) return false;

	uint32_t writeIndex = 0;
	uint32_t count = 0;
	uint32_t uploadIndex = 0;
	if (!readU32(handle, kKeyWriteIndex, &writeIndex) || !readU32(handle, kKeyCount, &count) ||
		!readU32(handle, kKeyUploadIndex, &uploadIndex)) {
		nvs_close(handle);
		return false;
	}

	if (count == 0 || uploadIndex >= writeIndex) {
		nvs_close(handle);
		return false;
	}

	String key = recordKey(uploadIndex);
	size_t required = 0;
	err = nvs_get_blob(handle, key.c_str(), nullptr, &required);
	if (err != ESP_OK || required == 0) {
		nvs_close(handle);
		return false;
	}

	uint8_t *buf = static_cast<uint8_t *>(malloc(required + 1));
	if (!buf) {
		nvs_close(handle);
		return false;
	}
	err = nvs_get_blob(handle, key.c_str(), buf, &required);
	nvs_close(handle);
	if (err != ESP_OK) {
		free(buf);
		return false;
	}
	buf[required] = 0;
	out = String(reinterpret_cast<char *>(buf));
	free(buf);
	if (index) *index = uploadIndex;
	return true;
}

// 标记指定记录已上传并删除
bool storageMarkUploaded(uint32_t index) {
	nvs_handle_t handle;
	esp_err_t err = nvs_open_from_partition(kPartition, kNamespace, NVS_READWRITE, &handle);
	if (err != ESP_OK) return false;

	uint32_t writeIndex = 0;
	uint32_t count = 0;
	uint32_t uploadIndex = 0;
	if (!readU32(handle, kKeyWriteIndex, &writeIndex) || !readU32(handle, kKeyCount, &count) ||
		!readU32(handle, kKeyUploadIndex, &uploadIndex)) {
		nvs_close(handle);
		return false;
	}

	if (count == 0 || index != uploadIndex) {
		nvs_close(handle);
		return false;
	}

	String key = recordKey(index);
	err = nvs_erase_key(handle, key.c_str());
	if (err != ESP_OK) {
		nvs_close(handle);
		return false;
	}

	if (count > 0) count--;
	uploadIndex++;
	if (count == 0) {
		writeIndex = 0;
		uploadIndex = 0;
	}

	if (!writeU32(handle, kKeyWriteIndex, writeIndex) || !writeU32(handle, kKeyCount, count) ||
		!writeU32(handle, kKeyUploadIndex, uploadIndex)) {
		nvs_close(handle);
		return false;
	}

	err = nvs_commit(handle);
	nvs_close(handle);
	return err == ESP_OK;
}
