#include "Func.h"
#include "ADC.h"

// 定义全局对象
Servo doorServo;
DHT dht(DHTPIN, DHTTYPE);

void setupRelays() {
    pinMode(RELAY_A_PIN, OUTPUT);
    digitalWrite(RELAY_A_PIN, LOW);

    pinMode(RELAY_B_PIN, OUTPUT);
    digitalWrite(RELAY_B_PIN, LOW);

    Serial.println("继电器初始化完成: GPIO13=关, GPIO32=关");
}

bool controlRelayByCommand(int command) {
    switch (command) {
        case 0:
            digitalWrite(RELAY_A_PIN, LOW);
            digitalWrite(RELAY_B_PIN, LOW);
            Serial.println("继电器命令0: GPIO13关, GPIO32关");
            return true;
        case 1:
            digitalWrite(RELAY_A_PIN, HIGH);
            Serial.println("继电器命令1: GPIO13开");
            return true;
        case 2:
            digitalWrite(RELAY_B_PIN, HIGH);
            Serial.println("继电器命令2: GPIO32开");
            return true;
        case 3:
            digitalWrite(RELAY_A_PIN, LOW);
            Serial.println("继电器命令3: GPIO13关");
            return true;
        case 4:
            digitalWrite(RELAY_B_PIN, LOW);
            Serial.println("继电器命令4: GPIO32关");
            return true;
        default:
            return false;
    }
}

bool controlRelayByTextCommand(const String& command) {
    String cmd = command;
    cmd.trim();
    cmd.toUpperCase();

    if (cmd == "GPIO13-1" || cmd == "GPIO12-1") {
        digitalWrite(RELAY_A_PIN, HIGH);
        Serial.println("串口继电器命令: GPIO13=1");
        return true;
    }
    if (cmd == "GPIO13-0" || cmd == "GPIO12-0") {
        digitalWrite(RELAY_A_PIN, LOW);
        Serial.println("串口继电器命令: GPIO13=0");
        return true;
    }
    if (cmd == "GPIO32-1" || cmd == "GPIO15-1") {
        digitalWrite(RELAY_B_PIN, HIGH);
        Serial.println("串口继电器命令: GPIO32=1");
        return true;
    }
    if (cmd == "GPIO32-0" || cmd == "GPIO15-0") {
        digitalWrite(RELAY_B_PIN, LOW);
        Serial.println("串口继电器命令: GPIO32=0");
        return true;
    }

    return false;
}

// 舵机控制函数
void controlDoor(bool openDoor) {
    if (openDoor) {
        Serial.println("开门:舵机旋转90度");
        doorServo.write(90);
    } else {
        Serial.println("关门:舵机旋转回0度");
        doorServo.write(0);
    }
}

// 读取传感器数据
void readSensorData() {
    // 读取DHT传感器
    float temp = dht.readTemperature();
    int hum = dht.readHumidity();

    if (!isnan(temp) && !isnan(hum)) {
        temperature = temp;
        humidity = hum;
    }

    // 读取一氧化碳浓度（多次测量取平均值，减少噪声）
    long coSum = 0;
    int coSamples = 5;
    for (int i = 0; i < coSamples; i++) {
        coSum += readCOConcentration();
        delay(50);
    }
    co1 = coSum / coSamples;

    // 模拟读取其他传感器数据
    finger = random(0, 2);
    ir = random(0, 2);
}

// 上传传感器数据
void uploadSensorData() {
    oneNET.loop();
    if (!oneNET.isConnected()) {
        Serial.println("MQTT not connected before sensor upload");
        return;
    }
    oneNET.uploadTemperatureHumidity(temperature, humidity);
    oneNET.uploadCO1(co1);
    oneNET.uploadFinger(10);
    oneNET.uploadIR(1);
    oneNET.uploadNFC(nfcstr);
}
