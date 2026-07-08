#ifndef NFC_H
#define NFC_H

#include <Arduino.h>
#include <SPI.h>
#include <MFRC522.h>

class NFC {
public:
  // 构造函数
  NFC(uint8_t ssPin = 5, uint8_t rstPin = 22);
  
  // 初始化NFC模块
  bool begin();
  
  // 检查是否有新卡片
  bool isNewCardPresent();
  
  // 读取卡片数据
  bool readCardSerial();
  
  // 获取卡片UID
  String getCardUID();
  
  // 获取卡片UID字节数组
  void getCardUIDBytes(byte *uidBuffer, uint8_t *uidSize);
  
  // 打印卡片信息（包含寄存器信息）
  void printCardInfo();
  
  // 让卡片进入休眠状态
  void haltCard();
  
  // 获取模块版本
  byte getVersion();
  
  // 检查模块是否连接正常
  bool isConnected();

private:
  MFRC522 _mfrc522;
  uint8_t _ssPin;
  uint8_t _rstPin;
  
  // 读取寄存器值 - 使用正确的类型
  byte readRegister(MFRC522::PCD_Register reg);
};

// NFC卡片信息存储（最多10张卡片，存储前四位UID）
extern String nfcCardList[10];
extern int nfcCardCount;

// NFC卡片信息存取函数
void clearNFCCards();
void loadNFCCardsFromEEPROM();
void saveNFCCardsToEEPROM();
bool isNFCExist(const String& cardInfo);
void storeNFCInfo(const String& cardInfo);

#endif

