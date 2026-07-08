#ifndef STORAGE_H
#define STORAGE_H

#include <Arduino.h>

bool storageBegin();
void storageEnd();

// Append a record to storage. Returns false on failure.
bool storageWrite(const uint8_t *data, size_t len);
bool storageWriteString(const String &value);

// Read a record by index. Returns false if not found or buffer too small.
bool storageRead(uint32_t index, uint8_t *out, size_t maxLen, size_t *outLen);
bool storageReadString(uint32_t index, String &out);

// Persistent write position and record count.
uint32_t storageGetWriteIndex();
uint32_t storageGetCount();

// Erase all records and reset indices.
bool storageClear();

// 存储时间+ADC+温湿度记录，成功返回写入位置，失败返回-1，空间满返回-2
int32_t storageStoreEnv(int adcValue, float temperature, int humidity);

// 读取下一条待上传记录（不删除）
bool storagePeekNextRecord(String &out, uint32_t *index);

// 标记指定记录已上传并删除
bool storageMarkUploaded(uint32_t index);

#endif
