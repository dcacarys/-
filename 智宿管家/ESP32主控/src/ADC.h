#ifndef ADC_H
#define ADC_H

#include <Arduino.h>

// 引脚与ADC参数
#define CO_SENSOR_PIN 34  // 一氧化碳传感器ADC引脚
#define CO_ADC_MAX 4095    // ESP32 ADC最大值（12位）
#define CO_VOLTAGE_REF 3.3 // 参考电压3.3V
#define CO_SENSOR_SENSITIVITY 0.0000000001 // 传感器灵敏度，需要根据实际传感器调整

// ADC/CO相关接口
void calibrateCOSensor();
int readCOConcentration();
float mapVoltageToPPM(int adcValue);
int getLastCOAdc();
float getLastCOVoltage();
float getLastCOPpm();

#endif
