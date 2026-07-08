# 智宿如归 - 源码说明

## 项目概述
多模态识别与云端协同的智能宿舍管家系统

## 目录结构
```
智宿如归_源码/
├── README.md                  # 项目总说明（本文件）
├── 作品设计报告.md             # 作品设计报告全文
├── ESP32主控/                  # ESP32 主控固件 (PlatformIO + Arduino)
│   ├── src/                   # 核心源码 (main.cpp, oneNET, NFC, ZW101, etc.)
│   ├── platformio.ini         # 构建配置 (已脱敏)
│   └── partitions_16MB.csv    # Flash分区表
├── STM32云台/                  # STM32G431 云台控制固件 (HAL/CMake/Keil)
│   ├── Core/                  # HAL 配置与主程序
│   ├── Function/              # 运动控制、人脸跟踪、LCD、按键
│   └── FOC_YunTai.ioc         # CubeMX 工程文件
├── K230人脸识别/               # K230 AI 人脸识别脚本
│   └── 人脸注册识别串口.py     # Python 人脸检测/注册/识别
├── 移动端App/                  # uni-app 移动端控制应用
│   ├── pages/                 # 页面组件
│   ├── static/                # 图标资源
│   └── manifest.json          # 应用配置
├── PC上位机/                   # C# WinForms 串口调试上位机
│   ├── Protocol/              # MessageParser/Encoder
│   ├── Serial/                # 串口管理
│   └── UI/                    # 窗口界面
└── ESP32P4语音终端/            # ESP32P4 小智语音图形终端
    ├── main/                  # 主程序入口
    └── Application/           # 语音识别、IoT管理、应用页面
```

## 开发环境

| 模块 | 环境 |
|------|------|
| ESP32主控 | PlatformIO + Arduino framework (ESP32/ESP32-S3) |
| STM32云台 | STM32CubeMX + HAL + CMake / Keil MDK (STM32G431) |
| K230人脸 | K230 Python 运行环境 |
| 移动端App | HBuilderX + uni-app |
| PC上位机 | Visual Studio + C# WinForms |
| ESP32P4终端 | ESP-IDF + Xiaozhi SDK |

## 注意事项
1. platformio.ini 中 WiFi 密码和 API Key 已替换为占位符，使用前需填入实际值
2. 本包仅包含核心源码，不包含第三方库（PlatformIO会自动下载依赖）
3. 详细设计说明请参阅 `作品设计报告.md`
