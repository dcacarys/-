#ifndef ONENET_H
#define ONENET_H

#include <WiFi.h>
#include <PubSubClient.h>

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

#ifndef WIFI_PASS
#define WIFI_PASS WIFI_PASSWORD
#endif

// OneNET MQTT配置
#define MQTT_SERVER "mqtts.heclouds.com"
#define MQTT_PORT 1883
#define PRODUCT_ID "CC3Z1xRJv3"
#ifndef ONENET_DEVICE_INDEX
#define ONENET_DEVICE_INDEX 2
#endif


#if ONENET_DEVICE_INDEX == 1
#define DEVICE_ID "test_1"
#define MQTT_TOKEN "version=2018-10-31&res=products%2FCC3Z1xRJv3%2Fdevices%2Ftest_1&et=2075273139&method=md5&sign=XhodxqkAiHlEP%2BAIaFitDA%3D%3D"
#elif ONENET_DEVICE_INDEX == 2
#define DEVICE_ID "test_2"
#define MQTT_DEVICE_SECRET "eDNVbUNQV1o4aGcwTjhLYlBndGNRbm5KcFVWSFpZMTU="
#define MQTT_TOKEN "version=2018-10-31&res=products%2FCC3Z1xRJv3%2Fdevices%2Ftest_2&et=2075273139&method=md5&sign=BJfvBmvB4WrmUyfoW2uu9g%3D%3D"
#else
#error "ONENET_DEVICE_INDEX must be 1 or 2"
#endif

// OneNET主题定义
#define ONENET_TOPIC_PROP_POST "$sys/%s/%s/thing/property/post"
#define ONENET_TOPIC_PROP_SET "$sys/%s/%s/thing/property/set"

// NFC数据处理回调函数类型
typedef void (*NFCDataCallback)(const String& nfcData);
typedef void (*DataCallback)(const String& dataValue);
typedef void (*VoiceTextCallback)(const String& voiceText);

class OneNETClient {
public:
    OneNETClient();
    void begin();
    void loop();
    
    // 数据上传函数
    void uploadTemperatureHumidity(float temperature, int humidity);
    void uploadCO1(int co1);
    void uploadNFC(String nfc);
    void uploadFinger(int finger);
    void uploadIR(bool ir);
    bool uploadOfflineRecord(const String& timeStr, int adc, float temp, int humi);
    bool sendDataValue(const String& value);
    
    // 检查连接状态
    bool isConnected();
    void disconnect();
    
    // 设置NFC数据回调函数
    void setNFCDataCallback(NFCDataCallback callback);
    void setDataCallback(DataCallback callback);
    void setVoiceTextCallback(VoiceTextCallback callback);
    
private:
    WiFiClient espClient;
    PubSubClient client;
    
    char topic_post[128];
    char topic_set[128];
    
    // NFC数据回调函数
    NFCDataCallback nfcCallback = nullptr;
    // Data数据回调函数
    DataCallback dataCallback = nullptr;
    // VoiceText数据回调函数
    VoiceTextCallback voiceTextCallback = nullptr;
    
    bool setupWiFi();
    void initMQTTTopics();
    void reconnect();
    void callback(char* topic, byte* payload, unsigned int length);
    
    // 通用数据上传函数
    void uploadData(const char* paramName, float value);
    void uploadData(const char* paramName, int value);
    void uploadData(const char* paramName, const char* value);
    void uploadData(const char* paramName, bool value);
    void uploadMultipleData(const char* jsonParams);
    
    // NFC数据处理函数
    String extractNFCData(const String& message);
    bool isSpecialCharacter(const String& nfcData);
    void processSpecialCharacter(const String& nfcData);
};

extern OneNETClient oneNET;

#endif
