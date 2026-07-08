#ifndef CALLBACK_H
#define CALLBACK_H

#include <Arduino.h>

void handleNFCData(const String& nfcData);
void handleUartFrame(const char* data, size_t len);


#endif

