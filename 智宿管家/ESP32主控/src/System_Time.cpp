#include "System_Time.h"

#include <WiFi.h>
#include <time.h>

// WiFi配置
#ifndef WIFI_SSID
#define WIFI_SSID "espp4"
#endif

#ifndef WIFI_PASSWORD
#ifdef WIFI_PASS
#define WIFI_PASSWORD WIFI_PASS
#else
#define WIFI_PASSWORD "12345678"
#endif
#endif

// 定义NTP服务器地址和时区偏移（秒）
// 中国标准时间 (UTC+8) 的时区偏移是 8 * 3600 = 28800 秒
const char *ntpServer = "cn.pool.ntp.org";
const long gmtOffset_sec = 28800;
const int daylightOffset_sec = 0; // 中国不使用夏令时
const uint32_t offlineValidSec = 30UL * 24UL * 60UL * 60UL; // 30天有效期

static bool hasCachedTime = false;
static time_t cachedEpoch = 0;
static uint32_t cachedMillis = 0;
static bool lastUsedOffline = false;
static bool forceOffline = false;

static void updateCachedTime() {
	time_t now = time(nullptr);
	if (now > 0) {
		cachedEpoch = now;
		cachedMillis = millis();
		hasCachedTime = true;
	}
}

static bool waitForTimeSync(uint32_t timeoutMs) {
	const uint32_t start = millis();
	struct tm timeinfo;
	while (millis() - start < timeoutMs) {
		if (getLocalTime(&timeinfo, 1000)) {
			return true;
		}
		delay(200);
	}
	return false;
}

bool systemTimeBegin() {
	if (WiFi.status() != WL_CONNECTED) {
		WiFi.mode(WIFI_STA);
		WiFi.persistent(false);
		WiFi.setSleep(true);
		WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
		const uint32_t start = millis();
		while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
			delay(200);
		}
		if (WiFi.status() != WL_CONNECTED) {
			return false;
		}
	}


	configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);
	if (!waitForTimeSync(15000)) {
		return false;
	}
	updateCachedTime();
	return true;
}

bool systemTimeGet(struct tm *out) {
	if (!out) return false;
	if (!forceOffline) {
		if (getLocalTime(out, 1000)) {
			lastUsedOffline = false;
			updateCachedTime();
			return true;
		}
	}

	if (forceOffline && !hasCachedTime) {
		if (getLocalTime(out, 1000)) {
			updateCachedTime();
		}
	}

	if (!hasCachedTime) return false;
	uint32_t elapsedSec = (millis() - cachedMillis) / 1000;
	if (elapsedSec > offlineValidSec) return false;

	time_t offlineEpoch = cachedEpoch + static_cast<time_t>(elapsedSec);
	localtime_r(&offlineEpoch, out);
	lastUsedOffline = true;
	return true;
}

bool systemTimeGetString(String &out, const char *format) {
	struct tm timeinfo;
	if (!systemTimeGet(&timeinfo)) return false;

	char buf[48];
	if (!format) format = "%Y-%m-%d %H:%M:%S";
	size_t n = strftime(buf, sizeof(buf), format, &timeinfo);
	if (n == 0) return false;

	out = String(buf);
	return true;
}

bool systemTimeIsOffline() {
	return lastUsedOffline;
}

void systemTimeForceOffline(bool enable) {
	forceOffline = enable;
	if (enable) {
		updateCachedTime();
	}
}
