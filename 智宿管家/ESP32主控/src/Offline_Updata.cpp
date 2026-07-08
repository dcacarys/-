#include "Offline_Updata.h"
#include "System_Time.h"

bool parseStorageRecord(const String &record, String &timeOut, int &adc, float &temp, int &humi) {
	int c1 = record.indexOf(',');
	int c2 = record.indexOf(',', c1 + 1);
	int c3 = record.indexOf(',', c2 + 1);
	if (c1 <= 0 || c2 <= c1 || c3 <= c2) return false;

	String rawTime = record.substring(0, c1); // MMDDHHMMSS
	if (rawTime.length() != 10) return false;

	int month = rawTime.substring(0, 2).toInt();
	int day = rawTime.substring(2, 4).toInt();
	int hour = rawTime.substring(4, 6).toInt();
	int minute = rawTime.substring(6, 8).toInt();
	int second = rawTime.substring(8, 10).toInt();

	int year = 0;
	struct tm nowInfo;
	if (systemTimeGet(&nowInfo)) {
		year = nowInfo.tm_year + 1900;
	}

	char buf[24];
	snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
			 year, month, day, hour, minute, second);
	timeOut = String(buf);

	adc = record.substring(c1 + 1, c2).toInt();
	temp = record.substring(c2 + 1, c3).toFloat();
	humi = record.substring(c3 + 1).toInt();
	return true;
}

void printDataSentTempHumi(float temp, int humi) {
	char params[140];
	snprintf(params, sizeof(params),
			 "{\"id\":\"%lu\",\"version\":\"1.0\",\"params\":{\"temp\":{\"value\":%.1f},\"Humi\":{\"value\":%d}}}",
			 (unsigned long)millis(), temp, humi);
	Serial.print("Data sent to OneNET: ");
	Serial.println(params);
}

void printDataSentCO(int ppm) {
	char params[120];
	snprintf(params, sizeof(params),
			 "{\"id\":\"%lu\",\"version\":\"1.0\",\"params\":{\"CO1\":{\"value\":%d}}}",
			 (unsigned long)millis(), ppm);
	Serial.print("Data sent to OneNET: ");
	Serial.println(params);
}

void printDataSentFinger(int finger) {
	char params[120];
	snprintf(params, sizeof(params),
			 "{\"id\":\"%lu\",\"version\":\"1.0\",\"params\":{\"Finger\":{\"value\":%d}}}",
			 (unsigned long)millis(), finger);
	Serial.print("Data sent to OneNET: ");
	Serial.println(params);
}

void printDataSentIR(bool ir) {
	char params[120];
	snprintf(params, sizeof(params),
			 "{\"id\":\"%lu\",\"version\":\"1.0\",\"params\":{\"IR\":{\"value\":%s}}}",
			 (unsigned long)millis(), ir ? "true" : "false");
	Serial.print("Data sent to OneNET: ");
	Serial.println(params);
}

void printDataSentNFC(const String &nfc) {
	char params[180];
	snprintf(params, sizeof(params),
			 "{\"id\":\"%lu\",\"version\":\"1.0\",\"params\":{\"NFC\":{\"value\":\"%s\"}}}",
			 (unsigned long)millis(), nfc.c_str());
	Serial.print("Data sent to OneNET: ");
	Serial.println(params);
}
