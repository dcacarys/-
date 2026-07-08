#include "NFC.h"
#include "Func.h"
#include <Arduino.h>
#include <EEPROM.h>
#include <cstring>

// NFC卡片信息存储（最多10张卡片，存储前四位UID）
// NFC对象与卡片信息
NFC nfc(5, 22);
String nfcstr = "0xef 0xee 0xff 0xf1";

static const int MAX_NFC_CARDS = 10;
String nfcCardList[MAX_NFC_CARDS];
int nfcCardCount = 0;

#define EEPROM_SIZE 320 // 每张卡固定32字节，10张卡

NFC::NFC(uint8_t ssPin, uint8_t rstPin) 
  : _mfrc522(ssPin, rstPin), _ssPin(ssPin), _rstPin(rstPin) {
}

bool NFC::begin() {
  SPI.begin(); // 初始化SPI总线
  SPI.setFrequency(125000); // 设置为125kHz
  _mfrc522.PCD_Init(); // 初始化MFRC522
  
  // 检查模块是否能正常通信
  if (!isConnected()) {
    Serial.println("[NFC] 未检测到MFRC522模块,请检查接线或模块！");
    return false;
  }
  
  Serial.print("[NFC] MFRC522模块已连接,版本号: 0x");
  Serial.println(getVersion(), HEX);
  Serial.println("NFC读取程序已启动,请将卡片靠近读卡器...");
  
  return true;
}

bool NFC::isNewCardPresent() {
  return _mfrc522.PICC_IsNewCardPresent();
}

bool NFC::readCardSerial() {
  return _mfrc522.PICC_ReadCardSerial();
}

String NFC::getCardUID() {
  String uidString = "";
  for (byte i = 0; i < _mfrc522.uid.size; i++) {
    if (_mfrc522.uid.uidByte[i] < 0x10) {
      uidString += "0";
    }
    uidString += String(_mfrc522.uid.uidByte[i], HEX);
  }
  uidString.toUpperCase();
  return uidString;
}

void NFC::getCardUIDBytes(byte *uidBuffer, uint8_t *uidSize) {
  if (uidBuffer != nullptr && uidSize != nullptr) {
    *uidSize = _mfrc522.uid.size;
    memcpy(uidBuffer, _mfrc522.uid.uidByte, _mfrc522.uid.size);
  }
}

void NFC::printCardInfo() {
  Serial.print("卡片UID: ");
  for (byte i = 0; i < _mfrc522.uid.size; i++) {
    Serial.print(_mfrc522.uid.uidByte[i] < 0x10 ? " 0" : " ");
    Serial.print(_mfrc522.uid.uidByte[i], HEX);
  }
  Serial.println();

  // 打印关键寄存器信息 - 使用正确的枚举类型
  byte comIrq = readRegister(MFRC522::ComIrqReg);
  Serial.printf("ComIrqReg: 0x%02X\n", comIrq);
  
  byte fifoLevel = readRegister(MFRC522::FIFOLevelReg);
  Serial.printf("FIFOLevel: %d\n", fifoLevel);
  
  if (fifoLevel > 0) {
    Serial.print("Received data: ");
    for (int i = 0; i < fifoLevel; i++) {
      byte data = readRegister(MFRC522::FIFODataReg);
      Serial.printf("%02X ", data);
    }
    Serial.println();
  }
}

void NFC::haltCard() {
  _mfrc522.PICC_HaltA();
}

byte NFC::getVersion() {
  return _mfrc522.PCD_ReadRegister(MFRC522::VersionReg);
}

bool NFC::isConnected() {
  byte version = getVersion();
  return (version != 0x00 && version != 0xFF);
}

byte NFC::readRegister(MFRC522::PCD_Register reg) {
  return _mfrc522.PCD_ReadRegister(reg);
}

// 修改processNFCCard函数，使其返回是否检测到新卡片
bool processNFCCard() {
  if (nfc.isNewCardPresent() && nfc.readCardSerial()) {
    nfc.printCardInfo();
    
    String uid = nfc.getCardUID();
    Serial.print("UID字符串: ");
    Serial.println(uid);
    
    byte uidBytes[10];
    uint8_t uidSize;
    nfc.getCardUIDBytes(uidBytes, &uidSize);
    Serial.print("UID字节数组: ");
    for (uint8_t i = 0; i < uidSize; i++) {
      Serial.printf("%02X ", uidBytes[i]);
    }
    Serial.println();
    
    String uidStr = "";
    for (uint8_t i = 0; i < uidSize; i++) {
      char buf[6];
      sprintf(buf, "0x%02X", uidBytes[i]);
      uidStr += buf;
      if (i < uidSize - 1) uidStr += " ";
    }
    Serial.print("UID字符串形式: ");
    Serial.println(uidStr);

    nfcstr = uidStr;
    oneNET.uploadNFC(nfcstr);
    
    nfc.haltCard();
    return true; // 检测到新卡片
  }
  return false; // 没有检测到新卡片
}

void clearNFCCards() {
  nfcCardCount = 0;
  for (int i = 0; i < MAX_NFC_CARDS; i++) {
    nfcCardList[i] = "";
  }
  saveNFCCardsToEEPROM();
  Serial.println("所有NFC卡片信息已清空!");
  Serial.print("已存储卡片数量: ");
  Serial.print(nfcCardCount);
  Serial.print("，剩余可存储卡片数量: ");
  Serial.println(MAX_NFC_CARDS - nfcCardCount);
}

// 从EEPROM加载卡片信息
void loadNFCCardsFromEEPROM() {
  EEPROM.begin(EEPROM_SIZE);
  nfcCardCount = 0;
  for (int i = 0; i < MAX_NFC_CARDS; i++) {
    char buf[33] = {0};
    bool allZero = true;
    for (int j = 0; j < 32; j++) {
      buf[j] = EEPROM.read(i * 32 + j);
      if (buf[j] != 0) allZero = false;
    }
    String card = String(buf);
    // 过滤掉全0和空字符串
    if (!allZero && card.length() > 0 && card != "\0") {
      nfcCardList[nfcCardCount++] = card;
    }
  }
}

// 保存卡片信息到EEPROM
void saveNFCCardsToEEPROM() {
  for (int i = 0; i < MAX_NFC_CARDS; i++) {
    char buf[32] = {0};
    if (i < nfcCardCount) {
      strncpy(buf, nfcCardList[i].c_str(), 31);
    }
    for (int j = 0; j < 32; j++) {
      EEPROM.write(i * 32 + j, buf[j]);
    }
  }
  EEPROM.commit();
}

// 判断卡片信息是否已存在
bool isNFCExist(const String& cardInfo) {
  for (int i = 0; i < nfcCardCount; i++) {
    if (nfcCardList[i] == cardInfo) {
      return true;
    }
  }
  return false;
}

// 存储卡片信息（不重复，最多10张）
void storeNFCInfo(const String& cardInfo) {
  if (isNFCExist(cardInfo)) {
    Serial.println("卡片已存在，无需重复存储。");
  } else if (nfcCardCount < MAX_NFC_CARDS) {
    nfcCardList[nfcCardCount++] = cardInfo;
    Serial.print("新卡片已存储: ");
    Serial.println(cardInfo);
    saveNFCCardsToEEPROM();
  } else {
    Serial.println("卡片存储已满，无法继续存储！");
  }
  Serial.print("已存储卡片数量: ");
  Serial.print(nfcCardCount);
  Serial.print("，剩余可存储卡片数量: ");
  Serial.println(MAX_NFC_CARDS - nfcCardCount);
}

