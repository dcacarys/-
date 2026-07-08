#include "Func.h"
#include "ADC.h"

// 传感器数据变量定义
float temperature = 0;
int humidity = 0;
int co1 = 0;
int finger = 0;
bool ir = false;
unsigned long lastReadTime = 0;
const unsigned long READ_INTERVAL = 10000; // 10秒上传间隔

// NFC初始化函数（支持重试）
bool initializeNFC() {
    int maxRetries = 5;
    int retryCount = 0;
    
    while (retryCount < maxRetries) {
        Serial.print("尝试初始化NFC模块,第 ");
        Serial.print(retryCount + 1);
        Serial.println(" 次");
        
        if (nfc.begin()) {
            Serial.println("NFC初始化成功!");
            return true;
        } else {
            Serial.println("NFC初始化失败,3秒后重试...");
            retryCount++;
            delay(3000);
        }
    }
    
    Serial.println("NFC初始化失败,已达到最大重试次数！");
    return false;
}

// 传感器初始化
void setupSensors() {
    dht.begin();
    setupRelays();
    
    // 初始化舵机
    doorServo.attach(SERVO_PIN);
    doorServo.write(0);
    Serial.println("舵机初始化完成,初始位置:0度");
    
    // 初始化ADC引脚
    pinMode(CO_SENSOR_PIN, INPUT);
    
    calibrateCOSensor();
    
    Serial.println("一氧化碳传感器ADC初始化完成");
}
