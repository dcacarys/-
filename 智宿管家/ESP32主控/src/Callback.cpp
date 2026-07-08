#include "Callback.h"
#include "Func.h"
#include "ADC.h"
#include "Offline_Updata.h"
#include "Storage.h"
#include "System_Time.h"

extern uint8_t flag;
extern bool offlineStartStoreFlag;

// NFC数据处理回调函数
void handleNFCData(const String& nfcData) {
    Serial.println("=== NFC数据回调函数 ===");
    Serial.println("接收到NFC数据: " + nfcData);
    
    if (nfcData == "AAAA") {
        Serial.println("执行AAAA对应操作: 读取NFC卡");
    }
    else if (nfcData == "BBBB") {
        Serial.println("执行BBBB对应操作: 录取NFC卡");
        // 存储当前卡片前四位信息（nfcstr）
        storeNFCInfo(nfcstr);
    }
    else if (nfcData == "CCCC") {
        Serial.println("执行CCCC对应操作: 清空所有NFC卡片信息");
        clearNFCCards();
    }
    else if (nfcData == "DDDD") {
        Serial.println("执行DDDD对应操作: 开门");
        controlDoor(true);
        delay(1000);
        controlDoor(false);
        Serial.println("开门操作完成");
    }
    else if (nfcData == "EEEE") {
        Serial.println("EEEEEEEEEEEEEEEEE");
        
    }
    else if (nfcData == "FFFF") {
        Serial.println("FFFFFFFFFFFFF");
    }
    Serial.println("=== 回调函数结束 ===");
}

void handleUartFrame(const char* data, size_t len) {
    if (!data || len == 0) return;

    String cmd;
    cmd.reserve(len);
    for (size_t i = 0; i < len; ++i) cmd += data[i];
    cmd.trim();

    if (cmd == "Read_Figner") {

        Serial.print(ZW101_readInfo());

        uint8_t buf[64];
        size_t n = ZW101_readRawResponse(buf, sizeof(buf), 500);

        Serial.print("@ZW101:");
        for (size_t i = 0; i < n; ++i) {
            if (buf[i] < 0x10) Serial.print('0');
            Serial.print(buf[i], HEX);
        }
        Serial.println("@");
        ZW101_setLED(ZW101_LED_F);
        cmd = "";
    } 
    else if (cmd == "Record_Figner") {
        // 开始注册：蓝灯常亮
        ZW101_setLED(ZW101_LED_N);
        uint16_t used = 0;
        uint16_t remain = 0;
        uint16_t id = 1;
        if (ZW101_getLibStats(&used, &remain)) {
            id = (uint16_t)(used + 1);
        }
        if (ZW101_autoEnroll(id, 5, 0x0000, 20000)) {
            // 成功：绿灯亮1秒后熄灭
            ZW101_setLED(ZW101_LED_G);
            delay(1000);
            ZW101_setLED(ZW101_LED_F);
            Serial.println("Figner Record successful");
        } else {
            // 失败：红灯闪三次后熄灭
            ZW101_controlBLN_basic(0x02, ZW101_LED_R, ZW101_LED_R, 0x03);
            delay(800);
            ZW101_setLED(ZW101_LED_F);
        }
        cmd = "";
    }
    else if (cmd == "Search_Figner") {
        flag = 1;
        ZW101_setLED(ZW101_LED_F);
        cmd = "";
    }
    else if (cmd == "Clean_Figner") {
        ZW101_setLED(ZW101_LED_R);
        if(ZW101_clearLib()) {
            Serial.println("指纹清除成功");
        } else {
            Serial.println("指纹清除失败");
        }
        ZW101_setLED(ZW101_LED_F);
        cmd = "";
    }
    else if (cmd == "ZW101_getLibStats") {
        uint16_t used, remain;
        if (ZW101_getLibStats(&used, &remain)) {
            Serial.print("已经使用的指纹数:");
            Serial.print(used);
            Serial.print(", 未使用指纹数:");
            Serial.println(remain);
        } else {
            Serial.println("Failed to get library stats");
        }
        ZW101_setLED(ZW101_LED_F);
        cmd = "";
    }
    else if (cmd == "Factory_Reset") {
        if (ZW101_restSetting()) {
            Serial.println("已经恢复出厂设置");
        } else {
            Serial.println("恢复出厂设置失败");
        }
        ZW101_setLED(ZW101_LED_F);
        cmd = "";
    }
    else if (cmd == "Read_Storage") {
        bool printedAny = false;
        while (true) {
            String record;
            uint32_t index = 0;
            if (!storagePeekNextRecord(record, &index)) {
                break;
            }

            String timeStr;
            int adc = 0;
            float temp = 0.0f;
            int humi = 0;
            if (parseStorageRecord(record, timeStr, adc, temp, humi)) {
                float voltage = (adc * CO_VOLTAGE_REF) / CO_ADC_MAX;
                float ppm = mapVoltageToPPM(adc);

                Serial.print("当前时间(在线): ");
                Serial.println(timeStr);
                Serial.print("一氧化碳传感器 - ADC值: ");
                Serial.print(adc);
                Serial.print(", 电压: ");
                Serial.print(voltage, 4);
                Serial.print("V, 浓度: ");
                Serial.print(ppm, 2);
                Serial.println(" PPM");

                printDataSentTempHumi(temp, humi);
                printDataSentCO((int)ppm);
                printDataSentFinger(finger);
                printDataSentIR(ir);
                printDataSentNFC(nfcstr);
                printedAny = true;
            } else {
                Serial.println("存储记录解析失败");
            }

            if (!storageMarkUploaded(index)) {
                Serial.println("存储记录删除失败");
                break;
            }
        }

        if (!printedAny) {
            Serial.println("存储器没有可读数据");
        }
        cmd = "";
    }
    else if (cmd == "Start_Storage") {
        Serial.println("已开启存储功能");
        offlineStartStoreFlag = 1;
        systemTimeForceOffline(true);
        cmd = "";
    }
    else if (cmd == "End_Storage") {
        Serial.println("已关闭存储功能");
        offlineStartStoreFlag = 0;
        systemTimeForceOffline(false);
        cmd = "";
    }
    else if (cmd == "Clean_Storage") {
        if(storageClear()) {
            Serial.println("存储器清除成功");
        } else {
            Serial.println("存储器清除失败");
        }
        cmd = "";
    }
    ZW101_setLED(ZW101_LED_F);
}
