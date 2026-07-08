#ifndef FUNC_H
#define FUNC_H

#include <Arduino.h>
#include "oneNET.h"
#include <DHT.h>
#include "NFC.h"
#include "ZW101.h"
#include "MAX98357.h"
#include <ESP32Servo.h>
#include <WiFi.h>

// 声明外部对象和变量
extern NFC nfc;
extern Servo doorServo;
extern DHT dht;

// 传感器数据变量声明
extern float temperature;
extern int humidity;
extern int co1;
extern String nfcstr;
extern int finger;
extern bool ir;
extern unsigned long lastReadTime;
extern const unsigned long READ_INTERVAL;


// 引脚定义
#define DHTPIN 33
#define DHTTYPE DHT11
#define SERVO_PIN 27
#define RELAY_A_PIN 13
#define RELAY_B_PIN 32

// 函数声明
void controlDoor(bool openDoor);
void setupRelays();
bool controlRelayByCommand(int command);
bool controlRelayByTextCommand(const String& command);
void handleNFCData(const String& nfcData);
bool initializeNFC();
void setupSensors();
void readSensorData();
bool processNFCCard();

void uploadSensorData();

#endif
