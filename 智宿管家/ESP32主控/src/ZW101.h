#ifndef ZW101_H
#define ZW101_H

#include <Arduino.h>
#include <SoftwareSerial.h>

#ifdef __cplusplus
extern "C" {
#endif

// UART引脚定义（可根据实际需要修改）
#define FINGERPRINT_RX 16
#define FINGERPRINT_TX 17

// 调试日志开关
// #define HLK_DEBUG

// 指令包格式
#define HEADER_HIGH 0xEF
#define HEADER_LOW  0x01

// 指令码定义
#define CMD_GET_IMAGE    0x01
#define CMD_GEN_CHAR     0x02
#define CMD_MATCH        0x03
#define CMD_SEARCH       0x04
#define CMD_SEARCH_RESBACK 0x56
#define CMD_REG_MODEL    0x05
#define CMD_STORE_CHAR   0x06
#define CMD_CLEAR_LIB    0x0D
#define CMD_READ_SYSPARA 0x0F
#define CMD_TEMPLATE_NUM 0x1D
#define CMD_AUTO_ENROLL  0x31
#define CMD_AUTO_IDENTIFY 0x32
#define CMD_REST_SETTING 0x3B
#define CMD_CONTROL_BLN  0x3C
#define CMD_BLN_AUTO_SW  0x60

// 颜色简化定义
#define ZW101_LED_R 0x04
#define ZW101_LED_G 0x02
#define ZW101_LED_B 0x01
#define ZW101_LED_N 0x01
#define ZW101_LED_F 0x00

// 初始化指纹模块（串口等）
void ZW101_init();

// 打印命令使用说明
void ZW101_printCommandUsage();

// 读取指纹模块信息
int ZW101_readInfo();

// 获取指纹库已存数量与剩余数量（成功返回1）
int ZW101_getLibStats(uint16_t *used, uint16_t *remain);

// 注册指纹
int ZW101_register();

// 自动注册模板（成功返回1，失败返回0）
int ZW101_autoEnroll(uint16_t id, uint8_t times, uint16_t param, uint16_t timeoutMs);

// 快速指纹检测（检测到指纹返回1，否则返回0）
int ZW101_detectFinger();

// 呼吸灯自动/手动模式切换（true=自动, false=手动）
int ZW101_setBreathAutoMode(bool autoMode);

// 普通三色灯控制
int ZW101_controlBLN_basic(uint8_t func, uint8_t startColor, uint8_t endColor, uint8_t loop);

// 多功能三色灯控制
int ZW101_controlBLN_adv(uint8_t func, uint8_t startColor, uint8_t endColor, uint8_t duty, uint8_t loop, uint8_t time);

// 简化灯光控制（使用R/G/B/N/F组合）
int ZW101_setLED(uint8_t color);

// 搜索指纹（PS_Search）：返回页码(>=0)，未找到=-1，残留=-2，其他错误=-3
int ZW101_search();

// 自动验证指纹（PS_AutoIdentify）：成功返回页码(>=0)，失败返回负值
int ZW101_autoIdentify(uint8_t scoreLevel, uint16_t id, uint16_t param, uint16_t timeoutMs);

// 清空指纹库
int ZW101_clearLib();

// 恢复出厂设定（成功返回1）
int ZW101_restSetting();

// 命令处理（串口接收命令并执行）
void ZW101_runCommand();

// 灯光开关
void ZW101_lightOn();
void ZW101_lightOff();

// 读取指纹模块原始响应数据
size_t ZW101_readRawResponse(uint8_t* out, size_t maxLen, uint16_t timeoutMs);

#ifdef __cplusplus
}
#endif

#endif // ZW101_H


