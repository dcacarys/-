#ifndef OFFLINE_UPDATA_H
#define OFFLINE_UPDATA_H

#include <Arduino.h>

bool parseStorageRecord(const String &record, String &timeOut, int &adc, float &temp, int &humi);
void printDataSentTempHumi(float temp, int humi);
void printDataSentCO(int ppm);
void printDataSentFinger(int finger);
void printDataSentIR(bool ir);
void printDataSentNFC(const String &nfc);

#endif
