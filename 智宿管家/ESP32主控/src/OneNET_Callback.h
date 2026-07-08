#ifndef ONENET_CALLBACK_H
#define ONENET_CALLBACK_H

#include <Arduino.h>

// Data属性回调：接收到什么数据就通过串口发送
void handleDataValue(const String& dataValue);
void handleVoiceText(const String& voiceText);

#endif
