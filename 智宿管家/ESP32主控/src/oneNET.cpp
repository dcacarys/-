#include "oneNET.h"
#include <ArduinoJson.h>

OneNETClient oneNET;

OneNETClient::OneNETClient() 
    : client(espClient) {
}

void OneNETClient::begin() {
    Serial.begin(115200);
    if (!setupWiFi()) {
        Serial.println("WiFi initialization deferred; MQTT will retry later.");
    }
    
    client.setServer(MQTT_SERVER, MQTT_PORT);
    client.setBufferSize(512);
    client.setKeepAlive(60);
    client.setSocketTimeout(5);
    client.setCallback([this](char* topic, byte* payload, unsigned int length) {
        this->callback(topic, payload, length);
    });
    
    initMQTTTopics();
    
    Serial.println("OneNET Client initialized");
}

void OneNETClient::setNFCDataCallback(NFCDataCallback callback) {
    this->nfcCallback = callback;
}

void OneNETClient::setDataCallback(DataCallback callback) {
    this->dataCallback = callback;
}

void OneNETClient::setVoiceTextCallback(VoiceTextCallback callback) {
    this->voiceTextCallback = callback;
}

void OneNETClient::loop() {
    if (!client.connected()) {
        reconnect();
    }
    client.loop();
}

bool OneNETClient::setupWiFi() {
    if (WiFi.status() == WL_CONNECTED) {
        Serial.println("WiFi already connected");
        Serial.print("IP address: ");
        Serial.println(WiFi.localIP());
        return true;
    }

    delay(10);
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(true);

    Serial.println("\nConnecting to WiFi");
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    const uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
        delay(500);
        Serial.print(".");
    }

    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("\nWiFi connect timeout");
        return false;
    }

    Serial.println("\nWiFi connected");
    Serial.print("IP address: ");
    Serial.println(WiFi.localIP());
    return true;
}

void OneNETClient::initMQTTTopics() {
    sprintf(topic_post, ONENET_TOPIC_PROP_POST, PRODUCT_ID, DEVICE_ID);
    sprintf(topic_set, ONENET_TOPIC_PROP_SET, PRODUCT_ID, DEVICE_ID);
}

void OneNETClient::reconnect() {
    while (!client.connected()) {
        Serial.print("Connecting to OneNET...");
        if (client.connect(DEVICE_ID, PRODUCT_ID, MQTT_TOKEN)) {
            Serial.println("connected");
            bool subscribed = client.subscribe(topic_set);
            Serial.print("Subscribe topic_set ");
            Serial.println(subscribed ? "OK" : "FAILED");
        } else {
            Serial.print("failed, rc=");
            Serial.print(client.state());
            delay(5000);
        }
    }
}

void OneNETClient::callback(char* topic, byte* payload, unsigned int length) {
    Serial.print("Message arrived [");
    Serial.print(topic);
    Serial.println("]");

    // 解析控制指令
    String message;
    for (int i = 0; i < length; i++) {
        message += (char)payload[i];
    }

    Serial.println("Received message: " + message);

    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, message);
    if (error) {
        Serial.print("JSON解析错误: ");
        Serial.println(error.c_str());
        return;
    }

    JsonDocument innerDoc;
    JsonObjectConst params;
    if (doc["message"].is<const char*>()) {
        const char *innerMessage = doc["message"].as<const char*>();
        DeserializationError innerError = deserializeJson(innerDoc, innerMessage);
        if (innerError) {
            Serial.print("message内层JSON解析错误: ");
            Serial.println(innerError.c_str());
            return;
        }
        if (innerDoc["params"].is<JsonObjectConst>()) {
            params = innerDoc["params"].as<JsonObjectConst>();
        }
    } else if (doc["params"].is<JsonObjectConst>()) {
        params = doc["params"].as<JsonObjectConst>();
    }

    if (params.isNull()) {
        Serial.println("No params object found in message");
        return;
    }

    if (params["NFC"].is<const char*>()) {
        String nfcData = params["NFC"].as<String>();
        nfcData.trim();
        if (!nfcData.isEmpty()) {
            Serial.println("Extracted NFC data: " + nfcData);

            if (isSpecialCharacter(nfcData)) {
                processSpecialCharacter(nfcData);
            }

            if (nfcCallback != nullptr) {
                nfcCallback(nfcData);
            }
        }
    }

    if (params["Data"].is<const char*>()) {
        String dataValue = params["Data"].as<String>();
        dataValue.trim();
        if (!dataValue.isEmpty()) {
            Serial.println("Extracted Data value: " + dataValue);
            if (dataCallback != nullptr) {
                dataCallback(dataValue);
            }
        }
    }

    if (params["Relay"].is<int>()) {
        String relayValue = String(params["Relay"].as<int>());
        Serial.println("Extracted Relay value: " + relayValue);
        if (dataCallback != nullptr) {
            dataCallback(relayValue);
        }
    }

    if (params["JDQ"].is<int>()) {
        String jdqValue = String(params["JDQ"].as<int>());
        Serial.println("Extracted JDQ value: " + jdqValue);
        if (dataCallback != nullptr) {
            dataCallback(jdqValue);
        }
    } else if (params["JDQ"]["value"].is<int>()) {
        String jdqValue = String(params["JDQ"]["value"].as<int>());
        Serial.println("Extracted JDQ value: " + jdqValue);
        if (dataCallback != nullptr) {
            dataCallback(jdqValue);
        }
    }

    if (params["VoiceText"].is<const char*>()) {
        String voiceText = params["VoiceText"].as<String>();
        voiceText.trim();
        if (!voiceText.isEmpty()) {
            Serial.println("Extracted VoiceText value: " + voiceText);
            if (voiceTextCallback != nullptr) {
                voiceTextCallback(voiceText);
            }
        }
    }
}

String OneNETClient::extractNFCData(const String& message) {
    // 使用ArduinoJson解析JSON
    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, message);
    
    if (error) {
        Serial.print("JSON解析错误: ");
        Serial.println(error.c_str());
        return "";
    }
    
    // 根据接收到的消息格式提取NFC数据
    // 格式1: {"id":"21","version":"1.0","params":{"NFC":"AAAA"}}
    if (doc["params"].is<JsonObject>() && doc["params"]["NFC"].is<const char*>()) {
        return doc["params"]["NFC"].as<String>();
    }
    
    return "";
}

bool OneNETClient::isSpecialCharacter(const String& nfcData) {
    // 检查数据长度
    if (nfcData.length() != 4) {
        return false;
    }
    
    // 检查是否全为大写字母（正常NFC数据）
    bool allUpperCase = true;
    for (int i = 0; i < nfcData.length(); i++) {
        char c = nfcData[i];
        if (c < 'A' || c > 'Z') {
            allUpperCase = false;
            break;
        }
    }
    
    // 如果不是全大写字母，认为是特殊字符
    if (!allUpperCase) {
        return true;
    }
    
    // 检查特定特殊字符串模式
    String specialPatterns[] = {"NULL", "TTTT", "0000", "XXXX", "TEST"};
    for (const String& pattern : specialPatterns) {
        if (nfcData.equals(pattern)) {
            return true;
        }
    }
    
    return false;
}

void OneNETClient::processSpecialCharacter(const String& nfcData) {
    Serial.println("=== 检测到特殊NFC字符 ===");
    Serial.println("特殊字符: " + nfcData);
    
    // 根据不同的特殊字符执行不同的操作
    if (nfcData.equals("NULL")) {
        Serial.println("执行操作: 系统重置");
        // 这里添加系统重置代码
    }
    else if (nfcData.equals("TTTT")) {
        Serial.println("执行操作: 进入测试模式");
        // 这里添加测试模式代码
    }
    else if (nfcData.equals("0000")) {
        Serial.println("执行操作: 清除数据");
        // 这里添加数据清除代码
    }
    else if (nfcData.equals("TEST")) {
        Serial.println("执行操作: 设备自检");
        // 这里添加设备自检代码
    }
    else {
        Serial.println("执行通用特殊字符处理");
        // 通用的特殊字符处理逻辑
        Serial.println("未知特殊字符，执行默认处理流程");
    }
    
    Serial.println("=== 特殊字符处理完成 ===");
}

bool OneNETClient::isConnected() {
    return client.connected();
}

void OneNETClient::disconnect() {
    if (client.connected()) {
        client.disconnect();
    }
    espClient.stop();
}

// 上传温湿度数据
void OneNETClient::uploadTemperatureHumidity(float temperature, int humidity) {
    char params[100];
    sprintf(params, "{\"temp\":{\"value\":%.1f},\"Humi\":{\"value\":%d}}", temperature, humidity);
    uploadMultipleData(params);
}

// 上传一氧化碳深度数据
void OneNETClient::uploadCO1(int co1) {
    uploadData("CO1", co1);
}

// 上传NFC数据
void OneNETClient::uploadNFC(String nfc) {
    uploadData("NFC", nfc.c_str());
}

// 上传指纹数据
void OneNETClient::uploadFinger(int finger) {
    uploadData("Finger", finger);
}

// 上传红外检测数据
void OneNETClient::uploadIR(bool ir) {
    uploadData("IR", ir);
}

bool OneNETClient::uploadOfflineRecord(const String& timeStr, int adc, float temp, int humi) {
    if (!client.connected()) {
        Serial.println("MQTT not connected, skipping upload");
        return false;
    }

    char params[160];
    snprintf(params, sizeof(params),
             "{\"Time\":{\"value\":\"%s\"},\"ADC\":{\"value\":%d},\"Temp\":{\"value\":%.1f},\"Humi\":{\"value\":%d}}",
             timeStr.c_str(), adc, temp, humi);

    JsonDocument doc;
    doc["id"] = String(millis());
    doc["version"] = "1.0";

    JsonDocument paramsDoc;
    deserializeJson(paramsDoc, params);
    doc["params"] = paramsDoc.as<JsonObject>();

    String payload;
    serializeJson(doc, payload);

    if (client.publish(topic_post, payload.c_str())) {
        Serial.println("Offline data sent: " + payload);
        return true;
    }

    Serial.println("Offline data send failed");
    return false;
}

// 通用数据上传函数 - 浮点数
void OneNETClient::uploadData(const char* paramName, float value) {
    char params[100];
    sprintf(params, "{\"%s\":{\"value\":%.1f}}", paramName, value);
    uploadMultipleData(params);
}

// 通用数据上传函数 - 整数
void OneNETClient::uploadData(const char* paramName, int value) {
    char params[100];
    sprintf(params, "{\"%s\":{\"value\":%d}}", paramName, value);
    uploadMultipleData(params);
}

// 通用数据上传函数 - 字符串
void OneNETClient::uploadData(const char* paramName, const char* value) {
    char params[100];
    sprintf(params, "{\"%s\":{\"value\":\"%s\"}}", paramName, value);
    uploadMultipleData(params);
}

// 通用数据上传函数 - 布尔值
void OneNETClient::uploadData(const char* paramName, bool value) {
    char params[100];
    sprintf(params, "{\"%s\":{\"value\":%s}}", paramName, value ? "true" : "false");
    uploadMultipleData(params);
}

// 上传多个数据
void OneNETClient::uploadMultipleData(const char* jsonParams) {
    if (!client.connected()) {
        Serial.println("MQTT not connected, skipping upload");
        return;
    }
    
    // 构建完整的消息
    JsonDocument doc;
    doc["id"] = String(millis());
    doc["version"] = "1.0";
    
    // 解析参数JSON
    JsonDocument paramsDoc;
    deserializeJson(paramsDoc, jsonParams);
    doc["params"] = paramsDoc.as<JsonObject>();

    String payload;
    serializeJson(doc, payload);
    
    if (client.publish(topic_post, payload.c_str())) 
    {
        Serial.println("Data sent to OneNET: " + payload);
    } else {
        Serial.println("Failed to send data to OneNET");
    }
}

bool OneNETClient::sendDataValue(const String& value) {
    if (!client.connected()) {
        Serial.println("MQTT not connected, skipping upload");
        return false;
    }

    JsonDocument doc;
    doc["id"] = String(millis());
    doc["version"] = "1.0";
    doc["params"]["Data"]["value"] = value;

    String payload;
    serializeJson(doc, payload);

    if (client.publish(topic_post, payload.c_str())) {
        Serial.println("Data sent to OneNET: " + payload);
        return true;
    }

    Serial.println("Data send failed");
    return false;
}
