#include "Func.h"
#include "UART.h"
#include "System_Time.h"
#include "Storage.h"
#include "ADC.h"
#include "Offline_Updata.h"
#include "OneNET_Callback.h"
#include "Callback.h"
#include "oneNET.h"

// 添加全局变量用于跟踪上次开门状态
String lastOpenedCard = "";
bool cardProcessed = false;

uint8_t flag = 1;
unsigned long lastTimePrint = 0;
unsigned long lastStoreTime = 0;
unsigned long lastUploadTime = 0;
unsigned long lastTimeUpload = 0;
bool offlineStoreFlag = false;
bool offlineStartStoreFlag = false;

static const int I2S_BCLK = 26; // BCLK
static const int I2S_LRC  = 25; // LRCK
static const int I2S_DOUT = 14; // DIN

static const char *TTS_TEXT = "你好，欢迎使用 Minimax 文字转语音服务。";
static const char *TTS_READY_TEXT = "初始化完成，系统已准备就绪。";
static const unsigned long STARTUP_TTS_DELAY_MS = 5000;
static const unsigned long STARTUP_TTS_GAP_MS = 20000;
static uint8_t startupTtsStage = 0;
static unsigned long startupTtsDue = 0;
static String serialCommandLine;

static void handleSerialCommandLine(const String& line) {
    String cmd = line;
    cmd.trim();
    if (cmd.length() == 0) return;

    if (controlRelayByTextCommand(cmd)) {
        Serial.println("OK");
    }
}

static bool connectStartupWiFi() {
    if (WiFi.status() == WL_CONNECTED) {
        return true;
    }

    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(true);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    Serial.print("[WiFi] connecting for TTS");
    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
        delay(300);
        Serial.print('.');
    }
    Serial.println();

    if (WiFi.status() == WL_CONNECTED) {
        Serial.print("[WiFi] connected, IP: ");
        Serial.println(WiFi.localIP());
        return true;
    }

    Serial.println("[WiFi] connect failed, skip startup TTS");
    return false;
}

static void serviceStartupTTS() {
    if (startupTtsStage == 0) return;
    if ((long)(millis() - startupTtsDue) < 0) return;
    if (WiFi.status() != WL_CONNECTED) {
        startupTtsDue = millis() + 5000;
        return;
    }

    const char *text = (startupTtsStage == 1) ? TTS_TEXT : TTS_READY_TEXT;
    Serial.printf("[TTS] startup stage %u begin\n", startupTtsStage);
    bool ok = max98357Speak(text);
    if (ok) {
        Serial.println("TTS played successfully.");
    } else {
        Serial.println("Minimax TTS failed.");
    }

    if (startupTtsStage >= 2) {
        startupTtsStage = 0;
    } else {
        startupTtsStage++;
        startupTtsDue = millis() + STARTUP_TTS_GAP_MS;
    }
}


void setup() {
    Serial.begin(115200);
    delay(200);

    Serial.printf("Deafult free size: %d\n", heap_caps_get_free_size(MALLOC_CAP_DEFAULT));
    Serial.printf("PSRAM free size: %d\n", heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    Serial.printf("Flash size: %d bytes\n", ESP.getFlashChipSize());

    max98357Begin(I2S_BCLK, I2S_LRC, I2S_DOUT, 21);
    max98357SetVoice("female-tianmei");

    connectStartupWiFi();
    // 开机语音播报已关闭，保留云端 VoiceText 实时语音功能。

    if (!storageBegin()) {
        Serial.println("Storage初始化失败");
    }

    UART_init();
    UART_set_frame_callback(handleUartFrame);

    ZW101_init();

    // 默认关灯
    ZW101_setLED(ZW101_LED_F);

    ZW101_printCommandUsage();

    oneNET.begin();
    delay(200);

    if (systemTimeBegin()) {
        Serial.println("NTP时间同步成功");
    } else {
        Serial.println("NTP时间同步失败");
    }

    setupSensors();
    // 启动时加载NFC卡片信息
    loadNFCCardsFromEEPROM();

    // 设置NFC数据回调函数
    oneNET.setNFCDataCallback(handleNFCData);
    // 设置Data属性回调函数
    oneNET.setDataCallback(handleDataValue);
    // 设置VoiceText属性回调函数
    oneNET.setVoiceTextCallback(handleVoiceText);
    
    Serial.println("System started");

	

    // 使用重试机制初始化NFC
    if (!initializeNFC()) {
        Serial.println("NFC初始化失败,程序停止！");
        while (1) {
            delay(1000);
        }
    }
    
}

void loop() {
    oneNET.loop();
    max98357Loop();
    serviceStartupTTS();


    int page = ZW101_search();
    if(page >= 0) {
        ZW101_setLED(ZW101_LED_G);
        Serial.print("指纹匹配成功, 页码=");
        Serial.println(page);
        Serial.println("开门操作完成");
        controlDoor(true);
        delay(1000);
        controlDoor(false);
        ZW101_setLED(ZW101_LED_F);
    }
    else{
        ZW101_setLED(ZW101_LED_F);
    }
    
    

    while (Serial.available()) {
        uint8_t b = (uint8_t)Serial.read();
        UART_feed(b);

        if (b == '\r' || b == '\n') {
            handleSerialCommandLine(serialCommandLine);
            serialCommandLine = "";
        } else if (serialCommandLine.length() < 64) {
            serialCommandLine += (char)b;
        } else {
            serialCommandLine = "";
        }
    }
    
    // 每5秒读取并上传传感器数据
    if (startupTtsStage == 0 && millis() - lastReadTime > READ_INTERVAL) {
        String timeStr;
        bool ok = systemTimeGetString(timeStr, "%Y-%m-%d %H:%M:%S");
        if (systemTimeIsOffline()) {
            Serial.print("当前时间(离线): ");
        } else {
            Serial.print("当前时间(在线): ");
        }
        if (ok) {
            Serial.println(timeStr);
        } else {
            // Ensure the line ends even when time fetch fails.
            Serial.println("time-unavailable");
        }
        lastTimePrint = millis();

        readSensorData();
        uploadSensorData();
        lastReadTime = millis();
    }

    // 每10秒上传一次时间（测试用）
    // if (millis() - lastTimeUpload >= 10000) {
    //     String timeStr;
    //     if (systemTimeGetString(timeStr, "%Y-%m-%d %H:%M:%S")) {
    //         oneNET.sendDataValue(timeStr);
    //     }
    //     lastTimeUpload = millis();
    // }

    // 无法连接网络时置标志位
    if (WiFi.status() != WL_CONNECTED) {
        offlineStoreFlag = true;
    } else {
        offlineStoreFlag = false;
    }


    // 离线状态下每5分钟存储一次
    if ((offlineStartStoreFlag || offlineStoreFlag) && (millis() - lastStoreTime >= 120000))
    {
        int adcValue = getLastCOAdc();
        int32_t pos = storageStoreEnv(adcValue, temperature, humidity);
        if (pos >= 0) {
            Serial.print("离线存储成功, 位置=");
            Serial.println(pos);
        } else if (pos == -2) {
            Serial.println("离线存储空间已满");
        } else {
            Serial.println("离线存储失败");
        }
        lastStoreTime = millis();
    }

    // 联网后上传离线记录
    // if (WiFi.status() == WL_CONNECTED && oneNET.isConnected() && (millis() - lastUploadTime >= 2000)) {
    //     String record;
    //     uint32_t index = 0;
    //     if (storagePeekNextRecord(record, &index)) {
    //         int c1 = record.indexOf(',');
    //         int c2 = record.indexOf(',', c1 + 1);
    //         int c3 = record.indexOf(',', c2 + 1);
    //         if (c1 > 0 && c2 > c1 && c3 > c2) {
    //             String timeStr = record.substring(0, c1);
    //             int adc = record.substring(c1 + 1, c2).toInt();
    //             float temp = record.substring(c2 + 1, c3).toFloat();
    //             int humi = record.substring(c3 + 1).toInt();

    //             bool ok = oneNET.uploadOfflineRecord(timeStr, adc, temp, humi);
    //             if (ok && storageMarkUploaded(index)) {
    //                 Serial.print("离线记录已上传, 位置=");
    //                 Serial.println(index);
    //             } else if (!ok) {
    //                 Serial.println("离线上传失败, 稍后重试");
    //             } else {
    //                 Serial.println("离线记录删除失败");
    //             }
    //         } else {
    //             Serial.println("离线记录格式错误");
    //         }
    //         Serial.print("离线记录内容: ");
    //         Serial.println(record);
    //     }
    //     lastUploadTime = millis();
    // }

    // 处理NFC卡片
    bool newCardDetected = processNFCCard();
    
    // 如果检测到新卡片且卡片已存储，则控制舵机
    if (newCardDetected) {
        bool found = false;
        for (int i = 0; i < nfcCardCount; i++) {
            if (nfcstr == nfcCardList[i] && nfcstr != lastOpenedCard) {
                Serial.print("识别到已存储卡片: ");
                Serial.println(nfcstr);
                Serial.print("与存储卡片匹配: ");
                Serial.println(nfcCardList[i]);
                Serial.println("检测到已存储卡片，舵机开门");
                
                controlDoor(true);
                delay(1000);
                controlDoor(false);
                
                Serial.println("开门操作完成");
                
                lastOpenedCard = nfcstr;
                found = true;
                break;
            }
        }
        
        if (!found && nfcstr != "") {
            Serial.print("卡片未存储或已处理: ");
            Serial.println(nfcstr);
        }
        
        // 重置卡片处理状态
        cardProcessed = true;
    } else {
        // 没有检测到卡片时重置状态
        if (cardProcessed) {
            lastOpenedCard = "";  // 重置，允许同一张卡片再次触发
            cardProcessed = false;
        }
    }
    
    delay(50); // 减少延迟以提高响应性
}
