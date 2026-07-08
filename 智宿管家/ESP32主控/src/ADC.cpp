#include "ADC.h"
#include <Arduino.h>
#include <cstring>
#include <cmath>

// ADC优化相关定义
#define CO_SAMPLE_COUNT 64          // 采样次数
#define CO_FILTER_THRESHOLD 30      // 滤波阈值
#define CO_MIN_VOLTAGE 0.01         // 最小有效电压
#define CO_READ_DELAY 100           // 采样间隔(微秒)

// 一氧化碳传感器校准参数
struct COSensorCalibration {
	float zeroPointVoltage = 0.04;    // 零点电压
	float sensitivity = 0.5;          // 灵敏度系数
	float r0 = 10000.0;              // 清洁空气中电阻
	float rl = 10000.0;              // 分压电阻
};

static COSensorCalibration coCalibration;
static int lastAdcValue = 0;
static float lastVoltageValue = 0.0f;
static float lastPpmValue = 0.0f;

// 优化的ADC读取函数（专门针对低电压）
static int readFilteredADC(uint8_t pin) {
	int samples[CO_SAMPLE_COUNT];
	int validSamples = 0;
	long sum = 0;
    
	// 采集多个样本
	for (int i = 0; i < CO_SAMPLE_COUNT; i++) {
		samples[i] = analogRead(pin);
		delayMicroseconds(CO_READ_DELAY);
	}
    
	// 计算中值用于异常值过滤
	int tempSamples[CO_SAMPLE_COUNT];
	memcpy(tempSamples, samples, sizeof(samples));
    
	// 简单排序找中值
	for (int i = 0; i < CO_SAMPLE_COUNT - 1; i++) {
		for (int j = i + 1; j < CO_SAMPLE_COUNT; j++) {
			if (tempSamples[i] > tempSamples[j]) {
				int temp = tempSamples[i];
				tempSamples[i] = tempSamples[j];
				tempSamples[j] = temp;
			}
		}
	}
	int median = tempSamples[CO_SAMPLE_COUNT / 2];
    
	// 过滤异常值并计算平均值
	for (int i = 0; i < CO_SAMPLE_COUNT; i++) {
		if (abs(samples[i] - median) <= CO_FILTER_THRESHOLD) {
			sum += samples[i];
			validSamples++;
		}
	}
    
	return validSamples > 0 ? sum / validSamples : median;
}

// 电压转换为电阻值
static float voltageToResistance(float voltage) {
	if (voltage <= 0.0 || voltage >= CO_VOLTAGE_REF) return 0.0;
	float vrl = voltage;
	float vcc = CO_VOLTAGE_REF;
	float rl = coCalibration.rl;
    
	// 计算传感器电阻 Rs = (Vcc - Vrl) * Rl / Vrl
	float rs = (vcc - vrl) * rl / vrl;
	return rs;
}

// 电压线性转换为PPM
// PPM = voltage * SCALE（后续校准可调整该系数）
static float voltageToPPM(float voltage) {
	float scale = 300.0;  // 线性系数: 3.3V对应约990 PPM
	float ppm = voltage * scale;
	return constrain(ppm, 0, 1000);
}

// 传感器校准函数
void calibrateCOSensor() {
	Serial.println("一氧化碳传感器校准中...");
	Serial.println("请确保传感器处于清洁空气中");
	delay(500); // 等待传感器稳定

	long sum = 0;
	int samples = 50;
	int validReads = 0;

	for (int i = 0; i < samples; i++) {
		int raw = readFilteredADC(CO_SENSOR_PIN);
		// 过滤掉明显无效的读数
		if (raw > 10 && raw < 4080) {
			sum += raw;
			validReads++;
		}
		delay(5);
	}

	if (validReads < samples / 2) {
		Serial.printf("校准失败: 有效读数不足 (%d/%d)，使用默认R0=10000\n", validReads, samples);
		coCalibration.r0 = 10000.0;
		return;
	}

	int avgADC = sum / validReads;
	float voltage = (avgADC * CO_VOLTAGE_REF) / CO_ADC_MAX;
	float rs = voltageToResistance(voltage);

	// 验证R0计算结果的合理性
	if (rs <= 0 || rs > 1000000) {
		Serial.printf("校准失败: R0值异常 (%.2f)，使用默认R0=10000\n", rs);
		coCalibration.r0 = 10000.0;
		return;
	}

	coCalibration.r0 = rs;

	Serial.printf("校准完成 - avgADC: %d, voltage: %.4fV, R0: %.2f ohm\n",
	              avgADC, voltage, coCalibration.r0);
}

// ADC值转PPM浓度函数（线性映射）
float mapVoltageToPPM(int adcValue) {
	if (adcValue <= 0) return 0.0;

	// 转换为电压
	float voltage = (adcValue * CO_VOLTAGE_REF) / CO_ADC_MAX;

	// 电压过低检测（噪声）
	if (voltage < CO_MIN_VOLTAGE) return 0.0;

	// 线性转换: 电压越大 → PPM越大
	float ppm = voltageToPPM(voltage);

	// 调试输出: 每10秒打印一次
	static unsigned long lastDebugPrint = 0;
	if (millis() - lastDebugPrint > 10000) {
		Serial.printf("[ADC DEBUG] ADC=%d, V=%.4f, PPM=%.2f\n",
		              adcValue, voltage, ppm);
		lastDebugPrint = millis();
	}

	return ppm;
}

// 优化后的一氧化碳浓度读取函数
int readCOConcentration() {
	// 使用滤波后的ADC值
	int adcValue = readFilteredADC(CO_SENSOR_PIN);
    
	// 将ADC值转换为电压
	float voltage = (adcValue * CO_VOLTAGE_REF) / CO_ADC_MAX;
    
	// 将电压转换为PPM浓度值
	float ppm = mapVoltageToPPM(adcValue);

	lastAdcValue = adcValue;
	lastVoltageValue = voltage;
	lastPpmValue = ppm;
    
	// 限制输出频率，避免串口拥堵
	static unsigned long lastPrint = 0;
	if (millis() - lastPrint > 2000) {
		Serial.print("一氧化碳传感器 - ADC值: ");
		Serial.print(adcValue);
		Serial.print(", 电压: ");
		Serial.print(voltage, 4);
		Serial.print("V, 浓度: ");
		Serial.print(ppm, 2);
		Serial.println(" PPM");
		lastPrint = millis();
	}
    
	return (int)ppm;
}

int getLastCOAdc() {
	return lastAdcValue;
}

float getLastCOVoltage() {
	return lastVoltageValue;
}

float getLastCOPpm() {
	return lastPpmValue;
}
