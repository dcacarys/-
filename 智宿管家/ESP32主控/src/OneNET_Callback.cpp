#include "OneNET_Callback.h"
#include "oneNET.h"
#include "NFC.h"
#include "ZW101.h"
#include "System_Time.h"
#include "MAX98357.h"
#include "Func.h"

extern String nfcstr;
extern bool offlineStartStoreFlag;

void handleVoiceText(const String& voiceText) {
    Serial.print("接收到VoiceText: ");
    Serial.println(voiceText);

    if (voiceText.length() == 0) {
        return;
    }

    bool ok = max98357Speak(voiceText);
    if (ok) {
        Serial.println("VoiceText TTS played successfully.");
        oneNET.sendDataValue("语音播报完成");
    } else {
        Serial.println("VoiceText TTS failed.");
        oneNET.sendDataValue("语音播报失败");
    }
}

// Data属性回调：接收到什么数据就通过串口发送
void handleDataValue(const String& dataValue) {
	Serial.print("接收到Data: ");
	Serial.println(dataValue);

    if (controlRelayByTextCommand(dataValue)) {
        oneNET.sendDataValue("继电器命令已执行:" + dataValue);
        return;
    }

    if (dataValue.length() == 1 && dataValue[0] >= '0' && dataValue[0] <= '4') {
        int relayCommand = dataValue.toInt();
        if (controlRelayByCommand(relayCommand)) {
            oneNET.sendDataValue("继电器命令已执行:" + dataValue);
        } else {
            oneNET.sendDataValue("继电器命令无效:" + dataValue);
        }
        return;
    }

    if(dataValue == "配置NFC")
    {
        Serial.println("正在配置NFC卡片...");
        oneNET.sendDataValue("正在配置NFC卡片...");
        delay(500);
        if (nfcstr.length() > 0) {
            storeNFCInfo(nfcstr);
        } else {
            Serial.println("未读取到NFC卡片信息");
        }
        Serial.println("NFC卡片配置完成！");
        oneNET.sendDataValue("NFC卡片配置完成！");
    }
    else if(dataValue == "删除NFC")
    {
        Serial.println("正在删除NFC卡片...");
        oneNET.sendDataValue("正在删除NFC卡片...");
        if (nfcstr.length() > 0) {
            bool removed = false;
            for (int i = 0; i < nfcCardCount; ++i) {
                if (nfcCardList[i] == nfcstr) {
                    for (int j = i; j < nfcCardCount - 1; ++j) {
                        nfcCardList[j] = nfcCardList[j + 1];
                    }
                    nfcCardList[nfcCardCount - 1] = "";
                    nfcCardCount--;
                    saveNFCCardsToEEPROM();
                    removed = true;
                    break;
                }
            }
            if (!removed) {
                Serial.println("未找到当前NFC卡片信息");
                oneNET.sendDataValue("未找到当前NFC卡片信息");
            }
        } else {
            Serial.println("未读取到NFC卡片信息");
            oneNET.sendDataValue("未读取到NFC卡片信息");
        }
        Serial.println("NFC卡片删除完成！");
        oneNET.sendDataValue("NFC卡片删除完成！");
    }
    else if(dataValue == "指纹配置")
    {
        Serial.println("正在配置指纹...");
        oneNET.sendDataValue("正在配置指纹...");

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
            oneNET.sendDataValue("指纹配置完成！");
        } else {
            // 失败：红灯闪三次后熄灭
            ZW101_controlBLN_basic(0x02, ZW101_LED_R, ZW101_LED_R, 0x03);
            delay(800);
            ZW101_setLED(ZW101_LED_F);
            oneNET.sendDataValue("指纹配置失败！");
        }
        // 这里添加指纹配置代码
        Serial.println("指纹配置完成！");

    }
    else if(dataValue == "指纹删除")
    {
        Serial.println("正在删除指纹...");
        oneNET.sendDataValue("正在删除指纹...");
         ZW101_setLED(ZW101_LED_R);
        if(ZW101_clearLib()) {
            Serial.println("指纹清除成功");
        } else {
            Serial.println("指纹清除失败");
        }
        ZW101_setLED(ZW101_LED_F);
        // 这里添加指纹删除代码
        Serial.println("指纹删除完成！");
        oneNET.sendDataValue("指纹删除完成！");
    }
    else if(dataValue == "指纹数")
    {
        uint16_t used, remain;
        if (ZW101_getLibStats(&used, &remain)) {
            Serial.print("已经使用的指纹数:");
            Serial.print(used);
            Serial.print(", 未使用指纹数:");
            Serial.println(remain);
            oneNET.sendDataValue("已经使用的指纹数:" + String(used) + ", 未使用指纹数:" + String(remain));
        } else {
            Serial.println("Failed to get library stats");
        }
        ZW101_setLED(ZW101_LED_F);
    }
    else if(dataValue == "开启存储")
    {
        offlineStartStoreFlag = 1;
        systemTimeForceOffline(true);
        Serial.println("已开启存储功能");
        oneNET.sendDataValue("已开启存储功能");
    }
    else if(dataValue == "关闭存储")
    {
        offlineStartStoreFlag = 0;
        systemTimeForceOffline(false);
        Serial.println("已关闭存储功能");
        oneNET.sendDataValue("已关闭存储功能");
    }
    else if(dataValue == "查看存储")
    {
        
    }
    
}
