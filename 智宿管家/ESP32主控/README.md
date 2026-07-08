# 25DaChuang ESP32 智能门禁与环境监测系统

这是一个基于 ESP32 的 PlatformIO/Arduino 项目，用于实现门禁控制、环境数据采集、云端通信、离线存储和语音提示。系统集成了 ZW101 指纹模块、MFRC522 NFC 模块、DHT11 温湿度传感器、CO 模拟传感器、舵机门锁、MAX98357 I2S 音频功放，并通过 OneNET MQTT 平台上传数据和接收控制指令。

## 功能概览

- 指纹识别开门：ZW101 指纹模块匹配成功后驱动舵机开门。
- NFC 刷卡开门：MFRC522 读取卡片 UID，已登记卡片可触发开门。
- NFC 卡片管理：支持登记、删除、清空和 EEPROM 持久化保存。
- 环境监测：周期读取 DHT11 温湿度和 CO 传感器 ADC 数据。
- OneNET 上报：通过 MQTT 上传温湿度、CO、NFC、指纹、红外等属性。
- OneNET 下发控制：支持云端触发 NFC/指纹配置、删除、查询和离线存储控制。
- 离线存储：网络不可用或手动开启离线模式时，将时间、ADC、温湿度写入独立 NVS 分区。
- 语音播报：通过 Minimax TTS 获取语音 URL，并使用 ESP32-audioI2S 与 MAX98357 播放。
- 本地串口控制：支持 `@...@` 帧格式发送调试和控制命令。

## 硬件与引脚

| 模块 | 用途 | ESP32 引脚/接口 |
| --- | --- | --- |
| DHT11 | 温湿度采集 | GPIO33 |
| CO 模拟传感器 | 一氧化碳浓度 ADC 采集 | GPIO34 |
| 舵机 | 门锁开关 | GPIO27 |
| MFRC522 NFC | 刷卡识别 | SS=GPIO5, RST=GPIO22, SPI 默认总线 |
| ZW101 指纹模块 | 指纹录入、识别、清库 | RX=GPIO16, TX=GPIO17, 57600 baud |
| MAX98357 | I2S 音频输出 | BCLK=GPIO26, LRC=GPIO25, DOUT=GPIO14 |
| 串口监视器 | 日志与命令输入 | 115200 baud |

> 注意：实际接线时请确认各模块供电电压、电平兼容性和共地连接。CO 传感器输出不要超过 ESP32 ADC 可承受范围。

## 软件环境

- PlatformIO
- ESP32 Arduino framework
- 16MB Flash ESP32 开发板

项目使用自定义板卡文件：

- `boards/esp32dev_16mb.json`

主要依赖在 `platformio.ini` 中声明：

- `EspSoftwareSerial`
- `PubSubClient`
- `ArduinoJson`
- `DHT sensor library`
- `MFRC522`
- `ESP32Servo`
- `ESP32-audioI2S`
- `NTPClient`

## 分区布局

项目使用 `partitions_16MB.csv`：

| 分区 | 用途 | 大小 |
| --- | --- | --- |
| `nvs` | 默认 NVS | `0x5000` |
| `otadata` | OTA 元数据 | `0x2000` |
| `app0` / `app1` | OTA 应用分区 | 各 `0x300000` |
| `storage` | 离线数据 NVS 分区 | `0x3F0000` |
| `spiffs` | TTS 音频缓存等文件 | `0x600000` |

## 配置项

当前项目中部分网络和云端参数直接写在源码中：

- OneNET Wi-Fi 与 MQTT：`src/oneNET.h`
- NTP Wi-Fi：`src/System_Time.cpp`
- Minimax TTS Wi-Fi 与 API Key：`src/MAX98357.h`

需要按实际环境修改：

```cpp
#define WIFI_SSID "your-wifi-ssid"
#define WIFI_PASSWORD "your-wifi-password"

#define PRODUCT_ID "your-product-id"
#define DEVICE_ID "your-device-id"
#define MQTT_TOKEN "your-onenet-token"
```

建议后续把 Wi-Fi 密码、OneNET token、Minimax API Key 移到本地私有配置文件或通过 PlatformIO `build_flags` 注入，避免密钥直接提交到仓库。

## 构建、烧录与串口监视

在项目根目录执行：

```bash
pio run
```

烧录到 ESP32：

```bash
pio run -t upload
```

打开串口监视器：

```bash
pio device monitor -b 115200
```

也可以使用 PlatformIO VS Code 插件进行 Build、Upload 和 Monitor。

## 运行流程

启动后 `setup()` 会按顺序完成：

1. 初始化串口、离线存储、UART 帧解析器。
2. 初始化 ZW101 指纹模块并关闭指示灯。
3. 连接 OneNET MQTT。
4. 同步 NTP 时间，失败时可使用缓存时间进入离线计时。
5. 初始化 DHT11、舵机、CO ADC，并进行 CO 传感器校准。
6. 从 EEPROM 加载 NFC 卡片列表。
7. 注册 OneNET 下发回调。
8. 初始化 MAX98357 I2S 音频播放。
9. 初始化 MFRC522 NFC 模块，失败会停止在循环中等待。
10. 网络可用时播放 TTS 欢迎语音。

主循环 `loop()` 会持续：

- 维持 OneNET MQTT 连接。
- 驱动音频播放循环。
- 搜索指纹，匹配成功后舵机开门 1 秒再关闭。
- 解析串口 `@...@` 命令帧。
- 每 10 秒读取并上传传感器数据。
- 网络断开或手动离线时，每 120 秒写入一条离线环境记录。
- 读取 NFC 卡片，若 UID 已登记则开门。

## OneNET 属性

设备向 OneNET 上传的主要属性：

| 属性 | 含义 |
| --- | --- |
| `temp` | 温度 |
| `Humi` | 湿度 |
| `CO1` | CO 浓度估算值 |
| `NFC` | 当前 NFC UID 字符串 |
| `Finger` | 指纹状态/示例值 |
| `IR` | 红外状态/示例值 |
| `Data` | 通用文本消息 |

设备订阅 OneNET 物模型属性设置主题：

```text
$sys/{PRODUCT_ID}/{DEVICE_ID}/thing/property/set
```

云端下发 `NFC` 字段时，会触发 `handleNFCData()`：

| 下发值 | 行为 |
| --- | --- |
| `AAAA` | 读取 NFC 卡相关操作提示 |
| `BBBB` | 保存当前 NFC 卡 |
| `CCCC` | 清空全部 NFC 卡 |
| `DDDD` | 直接开门 |
| `EEEE` / `FFFF` | 预留调试分支 |

云端下发 `Data` 字段时，会触发 `handleDataValue()`。源码中包含以下中文命令分支：

| 命令 | 行为 |
| --- | --- |
| `配置NFC` | 保存当前读取到的 NFC 卡 |
| `删除NFC` | 删除当前 NFC 卡 |
| `指纹配置` | 自动录入指纹 |
| `指纹删除` | 清空指纹库 |
| `指纹数` | 查询已使用和剩余指纹容量 |
| `开启存储` | 开启离线存储并强制使用离线时间 |
| `关闭存储` | 关闭离线存储并恢复在线时间 |
| `查看存储` | 预留分支，当前未实现具体逻辑 |

## 本地串口命令

UART 帧解析器使用 `@` 作为开始和结束符，例如：

```text
@Record_Figner@
```

已实现的完整帧命令：

| 命令 | 行为 |
| --- | --- |
| `Read_Figner` | 读取 ZW101 模块信息并输出原始响应 |
| `Record_Figner` | 自动录入一枚新指纹 |
| `Search_Figner` | 进入/恢复指纹搜索状态 |
| `Clean_Figner` | 清空指纹库 |
| `ZW101_getLibStats` | 查询指纹库已用/剩余容量 |
| `Factory_Reset` | 恢复 ZW101 出厂设置 |
| `Read_Storage` | 读取并打印离线存储记录，随后标记为已上传 |
| `Start_Storage` | 开启离线存储 |
| `End_Storage` | 关闭离线存储 |
| `Clean_Storage` | 清空离线存储 |

通用短格式命令也会被解析成标志位：

```text
@VOICE:你好@
@FINGER:1@
@SERVO:90@
```

其中 `VOICE`、`FINGER`、`SERVO` 分别会写入 `uart_voice_text`、`uart_finger_id`、`uart_servo_angle`，供后续逻辑使用。

ZW101 模块还保留了直接输入 `1`、`2`、`3` 的调试说明，对应注册、搜索、清空指纹库；当前主循环主要使用 `@...@` 帧解析。

## 离线存储

离线数据写入 `storage` NVS 分区，记录格式为：

```text
MMDDHHMMSS,ADC,TEMP,HUMI
```

例如：

```text
0625103055,1234,26.5,60
```

相关接口在 `src/Storage.cpp`：

- `storageStoreEnv()`：保存一条环境记录。
- `storagePeekNextRecord()`：读取下一条待处理记录但不删除。
- `storageMarkUploaded()`：删除已处理记录并推进索引。
- `storageClear()`：清空所有离线记录。

当前 `main.cpp` 中“联网后自动上传离线记录”的代码块是注释状态；本地串口 `@Read_Storage@` 会读取记录并按 OneNET 上报格式打印。

## 目录结构

```text
.
├── boards/
│   └── esp32dev_16mb.json        # 16MB ESP32 板卡配置
├── partitions_16MB.csv           # Flash 分区表
├── platformio.ini                # PlatformIO 工程配置
├── src/
│   ├── main.cpp                  # 启动流程和主循环
│   ├── Func.*                    # 传感器读取、舵机控制、数据上传
│   ├── oneNET.*                  # Wi-Fi、MQTT、OneNET 物模型通信
│   ├── OneNET_Callback.*         # OneNET Data 字段下发处理
│   ├── Callback.*                # NFC 下发和本地 UART 帧命令处理
│   ├── NFC.*                     # MFRC522 读卡与卡片 EEPROM 管理
│   ├── ZW101.*                   # 指纹模块协议和指纹库管理
│   ├── UART.*                    # @...@ 串口帧解析
│   ├── ADC.*                     # CO 传感器 ADC 滤波、校准、换算
│   ├── Storage.*                 # 离线 NVS 存储
│   ├── System_Time.*             # NTP 时间与离线时间缓存
│   ├── MAX98357.*                # Minimax TTS 与 I2S 音频播放
│   └── Offline_Updata.*          # 离线记录解析和上报格式打印
└── fail/
    └── 指纹模组产品用户手册_V1.5.1.pdf
```

## 注意事项

- `src/oneNET.h`、`src/System_Time.cpp` 和 `src/MAX98357.h` 中存在多组 Wi-Fi 配置，修改网络时需要保持一致。
- `src/MAX98357.h` 中包含明文 Minimax API Key，公开或提交前应更换并移出源码。
- `src/Func.cpp` 中 `uploadSensorData()` 目前上传的 `Finger` 和 `IR` 是固定/示例值，不是实时指纹或红外状态。
- `src/OneNET_Callback.cpp` 和部分注释在当前仓库中存在编码显示异常，建议统一转换为 UTF-8 后再继续维护。
- NFC 卡片最多保存 10 张，每张占 32 字节 EEPROM 空间。
- CO 传感器 PPM 换算目前是线性估算，实际使用前需要按具体传感器型号和标定曲线校准。
