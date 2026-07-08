#include "ZW101.h"

// 全局变量
SoftwareSerial fingerprintSerial(FINGERPRINT_RX, FINGERPRINT_TX);
static uint8_t BUFFER_ID = 0;
static const uint32_t DEVICE_ADDRESS = 0xFFFFFFFF;
static const uint16_t TEMPLATE_ID = 0;
static bool isInit = false;
static int g_lastConfirm = -1;
static bool g_printRawInSearch = false;

// 内部辅助函数声明
static void send_cmd(uint8_t cmd);
static void send_cmd2(uint8_t cmd, uint8_t param1);
static void sendCommand(uint8_t cmd, uint8_t param1, uint16_t param2);
static void sendCommand1(uint8_t cmd, uint8_t param1, uint16_t param2, uint16_t param3);
static bool receiveResponse();
static void printHex(uint8_t* data, uint8_t len);
static void printResponse(uint8_t *response, uint8_t length);
static bool receiveResponseWithTimeout(uint16_t timeoutMs);
static int receiveSearchResBack(uint16_t *page, uint16_t *score, uint16_t timeoutMs);
static int receiveConfirmCode(uint16_t timeoutMs);
static void sendCommandBytes(uint8_t cmd, const uint8_t* params, uint8_t paramLen);
static void flushFingerprintRx();
static bool readSysPara(uint16_t *used, uint16_t *total);
static void printRawResponse(const uint8_t *data, size_t len);
static int findLastPacketStart(const uint8_t *data, size_t len);
static bool parsePacketAt(const uint8_t *data, size_t len, size_t start, uint16_t *outLen);
static bool findPacketByPayloadLen(const uint8_t *data, size_t len, uint16_t expectedLen, size_t *outStart);
static bool readTemplateCount(uint16_t *count);
static int receiveAutoIdentifyResult(uint16_t *page, uint16_t *score, uint16_t timeoutMs);

// 初始化ZW101指纹模块串口
// 作用：设置模块串口波特率，准备后续指令通信
// 说明：使用SoftwareSerial与指纹模块通信，波特率为57600
void ZW101_init() {
    fingerprintSerial.begin(57600);
}

// 打印调试用的命令说明
// 作用：在串口监视器中提示可输入的调试命令
// 说明：仅用于人工测试与调试，不影响模块工作流程
void ZW101_printCommandUsage() {
    Serial.println("------------------------------------------");
    Serial.println("command input:");
    Serial.println("\"1\" means \"register fingerprint.\"");
    Serial.println("\"2\" means \"search fingerprint.\"");
    Serial.println("\"3\" means \"clear fingerprint.\"");
    Serial.println("------------------------------------------");
}

// 读取指纹模块系统参数
// 作用：发送读取系统参数指令，并解析返回数据
// 返回：1表示读取成功并打印参数，0表示失败
// 说明：函数会阻塞等待最多约2秒的响应
int ZW101_readInfo() {
  uint8_t response[32];

  Serial.println("ZW101 FPM info:");
  send_cmd(CMD_READ_SYSPARA);

  size_t len = ZW101_readRawResponse(response, sizeof(response), 2000);
  printRawResponse(response, len);

  if (len >= 28 && response[9] == 0x00) {
        uint16_t register_cnt = (uint16_t)(response[10]<<8) | response[11];
        uint16_t fp_temp_size = (uint16_t)(response[12]<<8) | response[13];
        uint16_t fp_lib_size  = (uint16_t)(response[14]<<8) | response[15];
        uint16_t score_level  = (uint16_t)(response[16]<<8) | response[17];
        uint32_t device_addr  = (uint32_t)(response[18]<<24) | (response[19]<<16)| (response[20]<<8) | response[21];
        uint16_t data_pack_size = (uint16_t)(response[22]<<8) | response[23];
        if(0 == data_pack_size) data_pack_size = 32;
        else if(1 == data_pack_size) data_pack_size = 64;
        else if(2 == data_pack_size) data_pack_size = 128;
        else if(3 == data_pack_size) data_pack_size = 256;
        uint16_t baud_set = (uint16_t)(response[24]<<8) | response[25];

        Serial.print("register cnt:");
        Serial.println(register_cnt);
        Serial.print("temp size:0x");
        Serial.println(fp_temp_size,HEX);
        Serial.print("lib size:");
        Serial.println(fp_lib_size);
        Serial.print("level:");
        Serial.println(score_level);
        Serial.print("devece address:0x");
        Serial.println(device_addr,HEX);
        Serial.print("data size:");
        Serial.println(data_pack_size);
        Serial.print("baud:");
        Serial.println(baud_set*9600);
        return 1;
    } else {
        return 0;
    }
}

// 获取指纹库已存数量与剩余数量
// 返回：1成功，0失败
int ZW101_getLibStats(uint16_t *used, uint16_t *remain) {
  if (!used || !remain) return 0;
  uint16_t total = 0;
  if (!readTemplateCount(used)) return 0;
  uint16_t dummyUsed = 0;
  if (!readSysPara(&dummyUsed, &total)) return 0;
  if (total >= *used) {
    *remain = (uint16_t)(total - *used);
  } else {
    *remain = 0;
  }
  return 1;
}

// 采集指纹并注册模板
// 作用：循环采集指纹图像并生成特征，合成模板并存储
// 返回：1表示注册成功，0表示失败
// 说明：内部多次采样以提高成功率，最终写入模板ID
int ZW101_register() {
    BUFFER_ID = 1;
    while(BUFFER_ID <= 5) {
        send_cmd(CMD_GET_IMAGE);
      int confirm = receiveConfirmCode(1000);
      if (confirm != 0x00) {
        Serial.print("[ZW101] GET_IMAGE fail, code=0x");
      if (confirm < 0) {
        Serial.println("FF");
      } else {
        Serial.println(confirm, HEX);
      }
            ZW101_setLED(ZW101_LED_R);
            delay(100);
            ZW101_setLED(ZW101_LED_N);
            continue;
        }
        send_cmd2(CMD_GEN_CHAR, BUFFER_ID);
        if (receiveResponse()) {
            BUFFER_ID++;
            ZW101_setLED(ZW101_LED_G);
            delay(100);
            ZW101_setLED(ZW101_LED_N);
        } else {
        Serial.print("[ZW101] GEN_CHAR fail, code=0x");
        Serial.println(g_lastConfirm, HEX);
            continue;
        }
    }
    send_cmd(CMD_REG_MODEL);
  if (!receiveResponse()) {
    Serial.print("[ZW101] REG_MODEL fail, code=0x");
    Serial.println(g_lastConfirm, HEX);
    return 0;
  }

    BUFFER_ID = 1;
    sendCommand(CMD_STORE_CHAR, BUFFER_ID, TEMPLATE_ID);
  if (!receiveResponse()) {
    Serial.print("[ZW101] STORE_CHAR fail, code=0x");
    Serial.println(g_lastConfirm, HEX);
    return 0;
  }

    return 1;
}

// 自动注册模板（PS_AutoEnroll）
// id: 模板ID，times: 录入次数，param: 参数位
// timeoutMs: 总超时
int ZW101_autoEnroll(uint16_t id, uint8_t times, uint16_t param, uint16_t timeoutMs) {
  uint8_t params[5] = {
    (uint8_t)(id >> 8),
    (uint8_t)(id & 0xFF),
    times,
    (uint8_t)(param >> 8),
    (uint8_t)(param & 0xFF)
  };

  sendCommandBytes(CMD_AUTO_ENROLL, params, 5);

  uint32_t startTime = millis();
  while (millis() - startTime < timeoutMs) {
    uint8_t response[64];
    size_t len = ZW101_readRawResponse(response, sizeof(response), 800);
    if (len == 0) continue;

    printRawResponse(response, len);

#if defined(HLK_DEBUG)
    printResponse(response, (uint8_t)len);
#endif

    size_t start = 0;
    uint16_t pktLen = 0;
    if (!findPacketByPayloadLen(response, len, 0x0005, &start)) continue;
    if (!parsePacketAt(response, len, start, &pktLen)) continue;

    uint8_t confirm = response[start + 9];
    uint8_t p1 = response[start + 10];
    uint8_t p2 = response[start + 11];

    // 最终存储结果
    if (p1 == 0x06 && p2 == 0xF2) {
      return (confirm == 0x00) ? 1 : 0;
    }

    // 关键失败（合法性/参数/库满/已存在等）
    if (p1 == 0x00 && p2 == 0x00 && confirm != 0x00) {
      return 0;
    }
  }

  return 0;
}

// 快速指纹检测
// 作用：发送取图指令，快速判断是否有手指
// 返回：1表示检测到指纹，0表示未检测到或超时
int ZW101_detectFinger() {
  send_cmd(CMD_GET_IMAGE);
  if (receiveResponseWithTimeout(120)) return 1;
  return 0;
}

// 呼吸灯自动/手动模式切换
int ZW101_setBreathAutoMode(bool autoMode) {
  uint8_t mode = autoMode ? 0xFF : 0x00;
  send_cmd2(CMD_BLN_AUTO_SW, mode);
  if (receiveResponse()) return 1;
  return 0;
}

// 普通三色灯控制
int ZW101_controlBLN_basic(uint8_t func, uint8_t startColor, uint8_t endColor, uint8_t loop) {
  uint8_t params[4] = {func, startColor, endColor, loop};
  sendCommandBytes(CMD_CONTROL_BLN, params, 4);
  if (receiveResponse()) return 1;
  return 0;
}

// 多功能三色灯控制
int ZW101_controlBLN_adv(uint8_t func, uint8_t startColor, uint8_t endColor, uint8_t duty, uint8_t loop, uint8_t time) {
  uint8_t params[6] = {func, startColor, endColor, duty, loop, time};
  sendCommandBytes(CMD_CONTROL_BLN, params, 6);
  if (receiveResponse()) return 1;
  return 0;
}

// 简化灯光控制
int ZW101_setLED(uint8_t color) {
  if (color == ZW101_LED_F) {
    return ZW101_controlBLN_basic(0x04, 0x00, 0x00, 0x00);
  }
  return ZW101_controlBLN_basic(0x03, color, color, 0x00);
}

// 搜索指纹模板
// 作用：采集指纹生成特征后在库中搜索匹配
// 返回：1表示匹配成功，0表示匹配失败
// 说明：内部最多尝试5次采样
int ZW101_search() {
  // 1:N 自动验证，ID=0xFFFF
  int page = ZW101_autoIdentify(0x03, 0xFFFF, 0x0000, 800);
  return page;
}

// 自动验证指纹（PS_AutoIdentify）
int ZW101_autoIdentify(uint8_t scoreLevel, uint16_t id, uint16_t param, uint16_t timeoutMs) {
  sendCommand1(CMD_AUTO_IDENTIFY, scoreLevel, id, param);

  uint16_t page = 0;
  uint16_t score = 0;
  int confirm = receiveAutoIdentifyResult(&page, &score, timeoutMs);
  if (confirm == 0x00) {
    return (int)page;
  }
  if (confirm == 0x09) {
    return -1; // 未找到
  }
  if (confirm == 0x17) {
    return -2; // 残留指纹
  }
  return -3;
}

// 清空指纹库
// 作用：删除模块内的所有指纹模板
// 返回：1表示清空成功，0表示清空失败
int ZW101_clearLib() {
    send_cmd(CMD_CLEAR_LIB);
  int confirm = receiveConfirmCode(2000);
  if (confirm != 0x00) return 0;

  uint32_t start = millis();
  while (millis() - start < 10000) {
    uint16_t used = 0;
    if (readTemplateCount(&used)) {
      if (used == 0) return 1;
    }
    delay(100);
  }
  return 0;
}

// 恢复出厂设定
// 成功返回1，失败返回0
int ZW101_restSetting() {
  send_cmd(CMD_REST_SETTING);
  int confirm = receiveConfirmCode(5000);
  if (confirm == 0x00) return 1;
  return 0;
}

// 串口命令交互入口
// 作用：从串口读取命令并执行注册/搜索/清库
// 说明：仅用于调试，命令为"1"/"2"/"3"
void ZW101_runCommand() {
    if (Serial.available() > 0) {
        String command = Serial.readStringUntil('\n');
        command.trim();
        if (command == "1") {
            Serial.println("[INFO] registering...");
            if(ZW101_register()) {
                Serial.println("FP registration process complete!");
            } else {
                Serial.println("FP registration process fail! Please 'register' again!!!");
            }
        } else if (command == "2") {
            Serial.println("[INFO] searching...");
          int page = ZW101_search();
          if (page >= 0) {
            Serial.print("FP match succ! page=");
            Serial.println(page);
          } else if (page == -2) {
            Serial.println("FP match residual fingerprint!");
          } else if (page == -1) {
            Serial.println("FP not found.");
          } else {
            Serial.println("FP match fail! Please 'search' again!!!");
          }
        } else if (command == "3") {
            Serial.println("[INFO] clearing...");
            if(ZW101_clearLib()) {
                Serial.println("FP clear FP all lib succ!");
            } else {
                Serial.println("FP clear FP all lib fail! Please 'clear' again!!!");
            }
        } else {
            Serial.print("[ERROR] unknown cmd: ");
            Serial.println(command);
        }
    }
}

// 读取指纹模块原始响应数据
// 作用：从指纹串口读取原始字节流到缓冲区
// 参数：out为输出缓冲区，maxLen为最大长度，timeoutMs为总超时
// 返回：实际读取到的字节数
// 说明：如果超过30ms未再收到数据则提前结束
size_t ZW101_readRawResponse(uint8_t* out, size_t maxLen, uint16_t timeoutMs) {
  if (!out || maxLen == 0) return 0;

  size_t index = 0;
  uint32_t startTime = millis();
  uint32_t lastRxTime = startTime;

  while ((millis() - startTime) < timeoutMs && index < maxLen) {
    if (fingerprintSerial.available()) {
      out[index++] = fingerprintSerial.read();
      lastRxTime = millis();
    } else {
      if ((millis() - lastRxTime) > 30) {
        break;
      }
      delay(1);
    }
  }

  return index;
}

// 发送无参数指令包
// 作用：构建并发送只有指令码的命令包
// 参数：cmd为指令码
// 说明：包格式遵循模块协议，包含包头、地址、长度、校验和
void send_cmd(uint8_t cmd) {
  flushFingerprintRx();
  uint8_t packet[12];
  uint16_t length=3;
  uint16_t checksum =  1+length+cmd;

  // 构建指令包
  packet[0] = HEADER_HIGH;
  packet[1] = HEADER_LOW;
  packet[2] = (DEVICE_ADDRESS >> 24) & 0xFF;
  packet[3] = (DEVICE_ADDRESS >> 16) & 0xFF;
  packet[4] = (DEVICE_ADDRESS >> 8) & 0xFF;
  packet[5] = DEVICE_ADDRESS & 0xFF;
  packet[6] = 0x01;  // 包标识：命令包
  packet[7] = (length >> 8) & 0xFF;  // 包长度高字节
  packet[8] = length & 0xFF;  // 包长度低字节
  packet[9] = cmd;
  
  packet[10] = (checksum >> 8) & 0xFF;
  packet[11] = checksum & 0xFF;

#if defined(HLK_DEBUG)
  Serial.println("send1:");
  printHex(packet,(2+4+3+length));
#endif

  // 发送指令包
  for (int i = 0; i < (2+4+3+length); i++) {
    fingerprintSerial.write(packet[i]);
  }
  
}
// 发送带1字节参数的指令包
// 作用：构建并发送包含1字节参数的命令包
// 参数：cmd为指令码，param1为参数
void send_cmd2(uint8_t cmd, uint8_t param1 ) {
  flushFingerprintRx();
  uint8_t packet[13];
  uint16_t length=4;
  uint16_t checksum =  1+length+cmd + param1;

  // 构建指令包
  packet[0] = HEADER_HIGH;
  packet[1] = HEADER_LOW;
  packet[2] = (DEVICE_ADDRESS >> 24) & 0xFF;
  packet[3] = (DEVICE_ADDRESS >> 16) & 0xFF;
  packet[4] = (DEVICE_ADDRESS >> 8) & 0xFF;
  packet[5] = DEVICE_ADDRESS & 0xFF;
  packet[6] = 0x01;  // 包标识：命令包
  packet[7] = (length >> 8) & 0xFF;  // 包长度高字节
  packet[8] = length & 0xFF;  // 包长度低字节
  packet[9] = cmd;
  packet[10] = param1;
  packet[11] = (checksum >> 8) & 0xFF;
  packet[12] = checksum & 0xFF;

#if defined(HLK_DEBUG)
  Serial.println("send2:");
  printHex(packet,(2+4+3+length));
#endif

  // 发送指令包
  for (int i = 0; i < (2+4+3+length); i++) {
    fingerprintSerial.write(packet[i]);
  }

}

// 发送带1字节+2字节参数的指令包
// 作用：构建并发送包含1字节和2字节参数的命令包
// 参数：cmd为指令码，param1为参数1，param2为参数2
void sendCommand(uint8_t cmd, uint8_t param1, uint16_t param2) {
  flushFingerprintRx();
  uint8_t packet[15];
  uint16_t length=6;
  uint16_t checksum =  1+length+cmd + param1 + (param2 >> 8) + (param2 & 0xFF);

  // 构建指令包
  packet[0] = HEADER_HIGH;
  packet[1] = HEADER_LOW;
  packet[2] = (DEVICE_ADDRESS >> 24) & 0xFF;
  packet[3] = (DEVICE_ADDRESS >> 16) & 0xFF;
  packet[4] = (DEVICE_ADDRESS >> 8) & 0xFF;
  packet[5] = DEVICE_ADDRESS & 0xFF;
  packet[6] = 0x01;  // 包标识：命令包
  packet[7] = (length >> 8) & 0xFF;  // 包长度高字节
  packet[8] = length & 0xFF;  // 包长度低字节
  packet[9] = cmd;
  packet[10] = param1;
  packet[11] = (param2 >> 8) & 0xFF;
  packet[12] = param2 & 0xFF;
  packet[13] = (checksum >> 8) & 0xFF;
  packet[14] = checksum & 0xFF;

#if defined(HLK_DEBUG)
  Serial.println("send:");
  printHex(packet,(2+4+3+length));
#endif

  // 发送指令包
  for (int i = 0; i < (2+4+3+length); i++) {
    fingerprintSerial.write(packet[i]);
  }
}

// 发送带1字节+2字节+2字节参数的指令包
// 作用：构建并发送包含三个参数的命令包
// 参数：cmd为指令码，param1为参数1，param2/param3为参数2/3
void sendCommand1(uint8_t cmd, uint8_t param1, uint16_t param2, uint16_t param3) {
  flushFingerprintRx();
  uint8_t packet[17];
  uint16_t length=8;
  uint16_t checksum =  1+length+cmd + param1 + (param2 >> 8) + (param2 & 0xFF) + (param3 >> 8) + (param3 & 0xFF);

  // 构建指令包
  packet[0] = HEADER_HIGH;
  packet[1] = HEADER_LOW;
  packet[2] = (DEVICE_ADDRESS >> 24) & 0xFF;
  packet[3] = (DEVICE_ADDRESS >> 16) & 0xFF;
  packet[4] = (DEVICE_ADDRESS >> 8) & 0xFF;
  packet[5] = DEVICE_ADDRESS & 0xFF;
  packet[6] = 0x01;  // 包标识：命令包
  packet[7] = (length >> 8) & 0xFF;  // 包长度高字节
  packet[8] = length & 0xFF;  // 包长度低字节
  packet[9] = cmd;
  packet[10] = param1;
  packet[11] = (param2 >> 8) & 0xFF;
  packet[12] = param2 & 0xFF;
  packet[13] = (param3 >> 8) & 0xFF;
  packet[14] = param3 & 0xFF;
  packet[15] = (checksum >> 8) & 0xFF;
  packet[16] = checksum & 0xFF;

#if defined(HLK_DEBUG)
  Serial.println("send:");
  printHex(packet,(2+4+3+length));
#endif

  // 发送指令包
  for (int i = 0; i < (2+4+3+length); i++) {
    fingerprintSerial.write(packet[i]);
  }
}

// 接收并解析响应包的确认码
// 作用：在固定时间窗口内读取响应并检查确认码
// 返回：true表示模块返回ACK成功，false表示失败或超时
// 说明：只判断确认码，不解析具体数据字段
bool receiveResponse() {
  return receiveResponseWithTimeout(500);
}

// 带超时的响应接收
static bool receiveResponseWithTimeout(uint16_t timeoutMs) {
  uint8_t response[50];
  size_t len = ZW101_readRawResponse(response, sizeof(response), timeoutMs);

  printRawResponse(response, len);

#if defined(HLK_DEBUG)
  printResponse(response, (uint8_t)len);
#endif

  size_t start = 0;
  uint16_t pktLen = 0;
  if (!findPacketByPayloadLen(response, len, 0x0003, &start)) return false;
  if (!parsePacketAt(response, len, start, &pktLen)) return false;
  g_lastConfirm = (int)response[start + 9];
  return (g_lastConfirm == 0x00);
}

// 读取确认码（适用于只返回确认码的指令）
static int receiveConfirmCode(uint16_t timeoutMs) {
  uint8_t response[32];
  size_t len = ZW101_readRawResponse(response, sizeof(response), timeoutMs);

  printRawResponse(response, len);

#if defined(HLK_DEBUG)
  printResponse(response, (uint8_t)len);
#endif

  size_t start = 0;
  uint16_t pktLen = 0;
  if (!findPacketByPayloadLen(response, len, 0x0003, &start)) {
    g_lastConfirm = -1;
    return -1;
  }
  if (!parsePacketAt(response, len, start, &pktLen)) {
    g_lastConfirm = -1;
    return -1;
  }
  g_lastConfirm = (int)response[start + 9];
  return g_lastConfirm;
}

// 解析 SearchResBack 返回包
// 返回确认码(>=0)，失败返回-1
static int receiveSearchResBack(uint16_t *page, uint16_t *score, uint16_t timeoutMs) {
  uint32_t startTime = millis();
  while (millis() - startTime < timeoutMs) {
    uint8_t response[64];
    size_t len = ZW101_readRawResponse(response, sizeof(response), 300);
    if (len == 0) continue;

    printRawResponse(response, len);

#if defined(HLK_DEBUG)
    printResponse(response, (uint8_t)len);
#endif

    size_t start = 0;
    uint16_t pktLen = 0;
    if (!findPacketByPayloadLen(response, len, 0x0007, &start)) {
      continue;
    }
    if (!parsePacketAt(response, len, start, &pktLen)) {
      continue;
    }
    uint8_t confirm = response[start + 9];
    if (page) {
      *page = (uint16_t)((response[start + 10] << 8) | response[start + 11]);
    }
    if (score) {
      *score = (uint16_t)((response[start + 12] << 8) | response[start + 13]);
    }
    return (int)confirm;
  }
  return -1;
}

// 解析 AutoIdentify 返回包（长度 0x0008）
// 返回确认码(>=0)，失败返回-1
static int receiveAutoIdentifyResult(uint16_t *page, uint16_t *score, uint16_t timeoutMs) {
  uint32_t startTime = millis();
  while (millis() - startTime < timeoutMs) {
    uint8_t response[64];
    size_t len = ZW101_readRawResponse(response, sizeof(response), 400);
    if (len == 0) continue;

    printRawResponse(response, len);

#if defined(HLK_DEBUG)
    printResponse(response, (uint8_t)len);
#endif

    size_t start = 0;
    uint16_t pktLen = 0;
    if (!findPacketByPayloadLen(response, len, 0x0008, &start)) {
      continue;
    }
    if (!parsePacketAt(response, len, start, &pktLen)) {
      continue;
    }

    uint8_t confirm = response[start + 9];
    uint8_t p1 = response[start + 10];
    uint16_t id = (uint16_t)((response[start + 11] << 8) | response[start + 12]);
    uint16_t sc = (uint16_t)((response[start + 13] << 8) | response[start + 14]);

    // 搜索结果阶段
    if (p1 == 0x05) {
      if (page) *page = id;
      if (score) *score = sc;
      return (int)confirm;
    }
  }
  return -1;
}

// 通用多参数指令发送
static void sendCommandBytes(uint8_t cmd, const uint8_t* params, uint8_t paramLen) {
  flushFingerprintRx();
  uint8_t packet[32];
  if (paramLen > 16) return;

  uint16_t length = (uint16_t)(paramLen + 3);
  uint16_t checksum = 1 + length + cmd;

  packet[0] = HEADER_HIGH;
  packet[1] = HEADER_LOW;
  packet[2] = (DEVICE_ADDRESS >> 24) & 0xFF;
  packet[3] = (DEVICE_ADDRESS >> 16) & 0xFF;
  packet[4] = (DEVICE_ADDRESS >> 8) & 0xFF;
  packet[5] = DEVICE_ADDRESS & 0xFF;
  packet[6] = 0x01;
  packet[7] = (length >> 8) & 0xFF;
  packet[8] = length & 0xFF;
  packet[9] = cmd;

  for (uint8_t i = 0; i < paramLen; ++i) {
    packet[10 + i] = params[i];
    checksum += params[i];
  }

  packet[10 + paramLen] = (checksum >> 8) & 0xFF;
  packet[11 + paramLen] = checksum & 0xFF;

#if defined(HLK_DEBUG)
  Serial.println("send multi:");
  printHex(packet, (2 + 4 + 3 + length));
#endif

  for (int i = 0; i < (2 + 4 + 3 + length); i++) {
    fingerprintSerial.write(packet[i]);
  }
}

// 清空串口接收缓冲，避免读取到上一次的残留响应
static void flushFingerprintRx() {
  while (fingerprintSerial.available()) {
    fingerprintSerial.read();
  }
}

// 读取系统参数：已存数量与库容量
static bool readSysPara(uint16_t *used, uint16_t *total) {
  if (!used || !total) return false;
  for (int attempt = 0; attempt < 3; ++attempt) {
    send_cmd(CMD_READ_SYSPARA);

    uint8_t response[32];
    size_t len = ZW101_readRawResponse(response, sizeof(response), 2000);

    printRawResponse(response, len);

#if defined(HLK_DEBUG)
    printResponse(response, (uint8_t)len);
#endif

    size_t start = 0;
    uint16_t pktLen = 0;
    if (!findPacketByPayloadLen(response, len, 0x0013, &start)) {
      delay(50);
      continue;
    }
    if (!parsePacketAt(response, len, start, &pktLen)) {
      delay(50);
      continue;
    }
    if (response[start + 9] != 0x00) {
      delay(50);
      continue;
    }

    *used  = (uint16_t)(response[start + 10] << 8) | response[start + 11];
    *total = (uint16_t)(response[start + 14] << 8) | response[start + 15];
    return true;
  }
  return false;
}

// 读取已存模板数量
static bool readTemplateCount(uint16_t *count) {
  if (!count) return false;
  send_cmd(CMD_TEMPLATE_NUM);

  uint8_t response[32];
  size_t len = ZW101_readRawResponse(response, sizeof(response), 2000);

  printRawResponse(response, len);

#if defined(HLK_DEBUG)
  printResponse(response, (uint8_t)len);
#endif

  size_t start = 0;
  uint16_t pktLen = 0;
  if (!findPacketByPayloadLen(response, len, 0x0005, &start)) return false;
  if (!parsePacketAt(response, len, start, &pktLen)) return false;
  if (response[start + 9] != 0x00) return false;

  *count = (uint16_t)((response[start + 10] << 8) | response[start + 11]);
  return true;
}

// 打印原始响应包
static void printRawResponse(const uint8_t *data, size_t len) {
#if defined(HLK_DEBUG)
  Serial.print("@ZW101:");
  for (size_t i = 0; i < len; ++i) {
    if (data[i] < 0x10) Serial.print('0');
    Serial.print(data[i], HEX);
  }
  Serial.println("@");
#else
  if (g_printRawInSearch) {
    Serial.print("@ZW101:");
    for (size_t i = 0; i < len; ++i) {
      if (data[i] < 0x10) Serial.print('0');
      Serial.print(data[i], HEX);
    }
    Serial.println("@");
    return;
  }
  (void)data;
  (void)len;
#endif
}

// 从缓冲区中寻找最后一个包的起始位置
static int findLastPacketStart(const uint8_t *data, size_t len) {
  if (!data || len < 12) return -1;
  for (int i = (int)len - 2; i >= 0; --i) {
    if (data[i] == HEADER_HIGH && data[i + 1] == HEADER_LOW) {
      return i;
    }
  }
  return -1;
}

// 校验包长度是否完整
static bool parsePacketAt(const uint8_t *data, size_t len, size_t start, uint16_t *outLen) {
  if (!data || start + 9 > len) return false;
  uint16_t payloadLen = (uint16_t)((data[start + 7] << 8) | data[start + 8]);
  size_t total = 9 + payloadLen;
  if (start + total > len) return false;
  if (outLen) *outLen = payloadLen;
  return true;
}

// 根据期望 payload 长度查找最后一个完整包
static bool findPacketByPayloadLen(const uint8_t *data, size_t len, uint16_t expectedLen, size_t *outStart) {
  if (!data || len < 12) return false;
  for (int i = (int)len - 2; i >= 0; --i) {
    if (data[i] == HEADER_HIGH && data[i + 1] == HEADER_LOW) {
      uint16_t payloadLen = (uint16_t)((data[i + 7] << 8) | data[i + 8]);
      if (expectedLen != 0 && payloadLen != expectedLen) continue;
      size_t total = 9 + payloadLen;
      if ((size_t)i + total > len) continue;
      if (outStart) *outStart = (size_t)i;
      return true;
    }
  }
  return false;
}

// 灯光开关
void ZW101_lightOn() {
  ZW101_controlBLN_basic(0x03, 0x07, 0x07, 0x00);
}

void ZW101_lightOff() {
  ZW101_controlBLN_basic(0x04, 0x00, 0x00, 0x00);
}

// 打印响应包的十六进制内容
// 作用：以HEX格式输出响应数据，便于调试
// 参数：response为数据指针，length为数据长度
void printResponse(uint8_t *response, uint8_t length) {
  Serial.print("Response:");
  for (int i = 0; i < length; i++) {
    if(response[i] < 0x10) Serial.print('0');
    Serial.print(response[i], HEX);
    Serial.print(" ");
  }
  Serial.println();
}
