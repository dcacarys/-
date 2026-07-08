#ifndef SYSTEM_TIME_H
#define SYSTEM_TIME_H

#include <Arduino.h>
#include <time.h>

// 初始化 WiFi 并同步 NTP 时间
bool systemTimeBegin();

// 获取当前本地时间结构体
bool systemTimeGet(struct tm *out);

// 获取格式化时间字符串，例如 "%Y-%m-%d %H:%M:%S"
bool systemTimeGetString(String &out, const char *format = "%Y-%m-%d %H:%M:%S");

// 最近一次获取时间是否使用了离线时间
bool systemTimeIsOffline();

// 强制使用离线时间基准（使用缓存时间 + millis 推算）
void systemTimeForceOffline(bool enable);

#endif
