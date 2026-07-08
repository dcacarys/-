# 小智云端控制 Brookesia Phone APP 接入方案

本文档说明如何把云端小智接入当前 `esp_brookesia_phone` 项目，让用户唤醒“小智”后，由云端理解语音并通过工具调用操作本项目里的 APP。

当前项目路径：

```text
D:\4_ESP32_VScode\esp-dev-kits_7.0\examples\esp_brookesia_phone
```

小智参考代码路径：

```text
D:\4_ESP32_VScode\esp-dev-kits_7.0\examples\esp_brookesia_phone\xiaozhi_dev
```

## 项目基础

根目录没有 `README.md`，当前应以 `README_CN.md` 为准。该示例基于 ESP_Brookesia，运行在 ESP32-P4X-Function-EV-Board 上，使用：

```text
ESP32-P4 主控
ESP32-C6 hosted Wi-Fi
7 英寸 1024 x 600 MIPI-DSI LCD
MIPI-CSI 摄像头接口
SD/TF 卡
音频输入输出接口
ESP-IDF release/v5.5
```

当前项目已经不是纯原始示例，已经加入了小智和语音控制相关代码：

```text
Application\XiaozhiAgent.hpp / .cpp
Application\XiaozhiCloudAgent.hpp / .cpp
Application\GlobalVoiceControl.hpp / .cpp
Application\SpeechRecognition.hpp / .cpp
Application\VoiceAction.hpp / .cpp
Application\VoiceCommandRouter.hpp / .cpp
Application\VoiceStatusBar.hpp / .cpp
Application\VoiceFeedback.hpp / .cpp
main\auto_wifi.c
main\main.cpp
components\wifi_manager
components\http_utils
```

因此后续工作不应从零迁移 `xiaozhi_dev/main`，而应基于当前项目已有的 `XiaozhiCloudAgent + VoiceAction` 继续补强。

## 最终目标

最终交互链路：

```text
用户说“你好小智”
  -> 本地 WakeNet 唤醒
  -> 设备连接小智 OTA / WebSocket
  -> 设备把麦克风 PCM 编码为 Opus 上传
  -> 云端小智做语音识别和意图理解
  -> 云端下发 IoT 工具调用
  -> 设备执行 VoiceAction
  -> Brookesia Phone 打开/关闭对应 APP
  -> 顶部 VoiceStatusBar 显示结果
  -> 云端 TTS 或本地 VoiceFeedback 播放回应
```

目标示例：

```text
用户：你好小智，打开内存
云端工具：self.phone.open_app {"name":"memory"}
设备动作：打开 MemoryMonitor APP
状态栏：已打开内存
扬声器：云端 TTS 或本地反馈“已打开内存”
```

```text
用户：你好小智，返回主页
云端工具：self.phone.back_home {}
设备动作：Brookesia Phone 返回 Home
状态栏：已关闭应用
扬声器：云端 TTS 或本地反馈“已关闭”
```

明确不做：

```text
不做独立聊天页面作为主功能
不显示完整对话气泡列表
不让小智直接操作 LVGL 对象
不整体迁移 xiaozhi_dev 的 Board / Display / AudioCodec 框架
不让云端返回任意 C/C++ 代码或任意 UI 指令
```

## 现有实现状态

当前项目已经具备以下能力：

### 1. APP 路由

`main\main.cpp` 已安装并注册这些 APP：

```text
setting
tf
data
memory
gpio
e27
voice
```

注册路径：

```text
main.cpp
  -> VoiceCommandRouter::registerPhone()
  -> VoiceAction::registerPhone()
  -> VoiceAction::registerApp()
```

`VoiceAction` 已提供统一执行入口：

```cpp
bool openApp(const char *name, char *status = nullptr, size_t status_len = 0);
bool closeCurrentApp(char *status = nullptr, size_t status_len = 0);
bool goHome(char *status = nullptr, size_t status_len = 0);
bool executeCommandId(int command_id, char *status = nullptr, size_t status_len = 0);
bool executeText(const char *text, char *status = nullptr, size_t status_len = 0);
```

小智云端必须只调用这些受控接口，不直接调用 Brookesia 或 LVGL。

### 2. 本地唤醒和音频采集

`GlobalVoiceControl` 初始化 `SpeechRecognition`，并设置音频回调：

```text
SpeechRecognition PCM callback
  -> XiaozhiCloudAgent::sendPcm()
```

唤醒词事件：

```text
SR_EVT_WAKEUP
  -> XiaozhiAgent::onWakeWord()
  -> XiaozhiCloudAgent::sendWakeWord("你好小智")
```

当前日志显示 WakeNet 使用过 `wn9s_nihaoxiaozhi`，说明唤醒入口已经打通。

### 3. 小智云端连接

`XiaozhiCloudAgent` 已实现：

```text
OTA 请求：https://api.tenclass.net/xiaozhi/ota/
WebSocket 连接：wss://api.tenclass.net/xiaozhi/v1/
Device-Id / Client-Id 请求头
NVS 保存 websocket 配置
hello 消息
listen start / stop
Opus 编码上传
Opus 解码播放
TTS 状态处理
IoT commands 处理
```

从日志看，设备已经能完成：

```text
Wi-Fi 获取 IP
OTA 获取小智配置
WebSocket handshake OK
hello sent
tool descriptors sent
uplink audio packet sent
server audio params received
TTS 音频播放
```

### 4. 工具调用分发

`XiaozhiCloudAgent::handleIotCommands()` 已支持：

```text
self.phone.open_app
self.phone.close_app
self.phone.back_home
self.status.show
```

工具描述由 `toolDescriptorsJson()` 发给云端。

## 推荐架构

```text
Cloud Xiaozhi
  |
  | WebSocket JSON / binary Opus
  v
Application\XiaozhiCloudAgent
  |
  | iot commands
  v
Application\VoiceAction
  |
  | Brookesia app event / navigation event
  v
ESP_Brookesia_Phone APPs
```

配套状态与反馈：

```text
XiaozhiCloudAgent / VoiceAction
  -> VoiceStatusBar 显示状态
  -> VoiceFeedback 本地错误兜底
  -> 云端 TTS 正常对话回应
```

核心原则：

```text
小智云端负责理解用户意图
设备端负责校验、映射和执行动作
VoiceAction 是唯一 APP 操作入口
LVGL/Brookesia 操作必须走安全上下文
云端工具参数必须白名单化
```

## 云端工具设计

### 工具列表

建议向小智云端暴露以下工具：

| 工具名 | 作用 | 参数 |
|---|---|---|
| `self.phone.open_app` | 打开 APP | `name` |
| `self.phone.close_app` | 关闭当前 APP，返回桌面 | 无 |
| `self.phone.back_home` | 返回桌面 | 无 |
| `self.phone.list_apps` | 查询可打开的 APP | 无 |
| `self.status.show` | 顶部状态栏显示短文本 | `text` |
| `self.voice.say` | 播放本地固定反馈，作为 TTS 失败兜底 | `text` 或 `key` |

当前代码已实现前 4 个中的 `open_app / close_app / back_home / status.show`，建议下一步补 `list_apps` 和可选的 `voice.say`。

### APP 名称白名单

云端允许使用的 APP 名称必须限制为：

| 名称 | 目标 APP | 说明 |
|---|---|---|
| `memory` | MemoryMonitor | 内存监控 |
| `tf` | TFViewer | TF/文件查看 |
| `gpio` | AppGPIO | GPIO 引脚查看和控制入口 |
| `data` | DataMonitor | 数据监控 |
| `setting` | AppSettings | 设置 |
| `voice` | AppVoiceRecorder | 语音录音/语音入口 |
| `e27` | AppE27Status | 设备状态 |

`VoiceAction::normalizeName()` 可保留别名：

```text
memory_monitor -> memory
mem -> memory
tf_viewer -> tf
file -> tf
storage -> tf
data_monitor -> data
settings -> setting
voice_recorder -> voice
4g -> e27
e27_status -> e27
```

不在白名单内的工具参数必须拒绝，状态栏显示“暂不支持这个应用”，不要尝试打开未知 APP。

### 工具调用示例

云端下发：

```json
{
  "type": "iot",
  "commands": [
    {
      "name": "self.phone.open_app",
      "parameters": {
        "name": "memory"
      }
    }
  ]
}
```

设备执行：

```text
XiaozhiCloudAgent::handleIotCommands()
  -> VoiceAction::openApp("memory", status, sizeof(status))
  -> VoiceStatusBar::showResult("已打开内存")
  -> VoiceFeedback::playOpened("memory")
```

## 需要补强的实现点

### 1. 工具执行结果要回传云端

当前 `handleIotCommands()` 调用 `VoiceAction` 后只在本地显示结果，没有把执行成功/失败结果回传给云端。建议增加工具执行结果上报，方便小智决定是否 TTS 回复“已打开内存”或“没有找到这个应用”。

建议新增：

```cpp
bool sendIotCommandResult(const char *command_name, bool ok, const char *message);
```

返回内容建议：

```json
{
  "type": "iot",
  "result": {
    "name": "self.phone.open_app",
    "success": true,
    "message": "已打开内存"
  }
}
```

如果小智协议要求 JSON-RPC 或特定字段名，应按小智服务端实际协议调整，但设备端必须形成“工具执行有回执”的闭环。

### 2. `openApp()` 的失败返回值需要区分

当前 `VoiceAction::openApp()` 即使失败也多处返回 `true`，含义更像“命令已处理”，不是“执行成功”。接入云端工具后建议拆成两个概念：

```cpp
enum class VoiceActionResult {
    HandledOk,
    HandledFailed,
    NotHandled,
};
```

或至少让 `status` 携带错误，并在 `XiaozhiCloudAgent` 中判断错误关键路径。否则云端可能把“应用路由未就绪”当成成功。

### 3. 补 `self.phone.list_apps`

建议让云端知道可操作范围：

```json
{
  "apps": [
    {"name":"memory","title":"内存"},
    {"name":"tf","title":"TF 文件"},
    {"name":"gpio","title":"GPIO"},
    {"name":"data","title":"数据"},
    {"name":"setting","title":"设置"},
    {"name":"voice","title":"语音"},
    {"name":"e27","title":"设备状态"}
  ]
}
```

这样用户说“你能打开什么”时，小智能正确回答，而不是幻想不存在的 APP。

### 4. 修复 TTS 后恢复本地唤醒的内存问题

日志里出现过：

```text
Wake listening resume failed: ESP_ERR_NO_MEM
esp_mn_commands_clear: The mn commands is not initialized
```

这说明云端 TTS 结束后重新创建本地 MultiNet/WakeNet 可能存在内存碎片或状态机重复释放问题。建议优先处理，否则用户一轮小智对话后可能无法继续唤醒。

建议方向：

```text
减少频繁 stop/start 本地 SR
TTS 时只暂停上传和识别结果处理，尽量不销毁 MultiNet
如果必须 stop/start，确认 SpeechRecognition::stop() 等待任务退出后再 clear commands
把云端 PCM / audio task 栈放 PSRAM，保留足够 internal heap 给 ESP-SR
在恢复前打印 largest internal heap 和 PSRAM
```

### 5. 状态栏文本编码统一为 UTF-8

部分日志里中文显示为乱码，常见原因是串口/终端编码不一致。源码和文档建议统一 UTF-8；串口日志不作为 UI 显示依据。设备屏幕上的 `VoiceStatusBar` 应直接使用 UTF-8 字符串。

### 6. 云端和本地命令的优先级

推荐策略：

```text
未唤醒小智时：本地命令可直接控制 APP
唤醒小智后：自然语言交给云端理解
云端连接失败：回退本地 executeText / executeCommandId
云端超时：状态栏提示网络较慢，并恢复本地唤醒
```

这样网络不稳定时设备仍可用。

## 推荐修改文件

第一批建议修改：

```text
Application\XiaozhiCloudAgent.hpp
Application\XiaozhiCloudAgent.cpp
Application\VoiceAction.hpp
Application\VoiceAction.cpp
Application\GlobalVoiceControl.cpp
Application\SpeechRecognition.cpp
```

可选修改：

```text
Application\VoiceFeedback.hpp
Application\VoiceFeedback.cpp
Application\VoiceStatusBar.cpp
Application\SpeechCommandConfig.cpp
```

不建议整体搬迁：

```text
xiaozhi_dev\main\application.cc
xiaozhi_dev\main\display
xiaozhi_dev\main\boards
xiaozhi_dev\main\audio_codecs
xiaozhi_dev\main\main.cc
```

可继续参考：

```text
xiaozhi_dev\main\ota.cc
xiaozhi_dev\main\protocols\websocket_protocol.cc
xiaozhi_dev\main\iot\thing_manager.cc
xiaozhi_dev\main\iot\thing.cc
```

## 实施顺序

### 阶段 1：稳定云端连接

目标：

```text
设备启动后 Wi-Fi 自动连接
说“你好小智”后能连接 OTA / WebSocket
云端能收到音频
设备能播放云端 TTS
TTS 后能恢复本地唤醒
```

验收：

```text
日志出现 WebSocket handshake OK
日志出现 tool descriptors sent
日志出现 uplink audio packet
日志出现 tts state: start / stop
连续唤醒 5 次不需要重启设备
```

### 阶段 2：稳定工具调用

目标：

```text
云端下发 self.phone.open_app
设备打开对应 APP
云端下发 self.phone.back_home
设备返回桌面
设备把执行结果回传云端
```

验收口令：

```text
你好小智，打开内存
你好小智，打开 GPIO
你好小智，查看 TF 文件
你好小智，打开设置
你好小智，返回主页
```

每条口令都应满足：

```text
APP 动作正确
状态栏显示正确
扬声器有回应
不会卡死触摸和 UI
```

### 阶段 3：完善 APP 能力

目标：

```text
支持 list_apps
支持未知 APP 拒绝
支持常见别名
支持 GPIO 子操作前的安全确认
```

GPIO 子操作如果后续开放，例如“打开 12 号引脚”，必须单独设计工具：

```text
self.gpio.set_level
self.gpio.get_level
self.gpio.list_pins
```

不要把 GPIO 控制混进 `open_app`。

### 阶段 4：体验优化

目标：

```text
状态栏显示：正在连接小智 / 小智正在听 / 正在执行 / 已完成 / 网络错误
云端慢时本地超时恢复
TTS 播放时避免麦克风回声上传
工具失败时小智能说出失败原因
```

## 云端提示词建议

小智云端应被告知：

```text
你正在控制一台 ESP Brookesia Phone 设备。
你不能直接操作屏幕坐标，也不能生成代码。
你只能通过工具控制设备。
用户想打开应用时，调用 self.phone.open_app。
用户想退出、关闭、返回桌面时，调用 self.phone.back_home 或 self.phone.close_app。
支持的应用名称只有 memory、tf、gpio、data、setting、voice、e27。
如果用户要求打开不存在的应用，先说明暂不支持，不要编造工具参数。
工具调用后，根据设备返回结果用简短中文回复。
```

APP 别名建议：

```text
内存 / RAM / 内存状态 -> memory
文件 / TF / 存储卡 / SD 卡 -> tf
引脚 / GPIO / IO -> gpio
数据 / 监控数据 -> data
设置 / Wi-Fi 设置 / 系统设置 -> setting
语音 / 录音 -> voice
设备状态 / 4G / E27 -> e27
主页 / 桌面 / 返回 / 退出 / 关闭应用 -> back_home
```

## 安全边界

必须保留的安全边界：

```text
工具名白名单
APP 名称白名单
未知参数拒绝执行
LVGL 操作加 esp_lv_adapter_lock()
网络回调不直接长时间占用 UI 锁
TTS 播放和麦克风上传互斥或降噪处理
云端失败不影响本地桌面基本操作
```

GPIO、升级、Wi-Fi 配置这类高风险动作要更谨慎：

```text
GPIO 输出控制需要确认可控引脚列表
C6 升级不建议通过普通语音直接触发
Wi-Fi 开关会影响云端小智连接，应有二次确认或本地兜底
```

## 验证清单

### 启动验证

```text
SPIFFS mount successfully
ESP-Hosted slave firmware 正常
Wi-Fi 获取 IP
VoiceStatusBar attached
各 APP registerApp 成功
Speech recognition ready
```

### 云端验证

```text
说“你好小智”后状态栏显示小智相关状态
OTA request 成功
WebSocket handshake OK
hello sent
tool descriptors sent
云端 TTS 可播放
TTS stop 后本地唤醒恢复成功
```

### APP 控制验证

```text
打开 memory 成功
打开 tf 成功
打开 gpio 成功
打开 data 成功
打开 setting 成功
back_home 成功
未知 app 不执行并提示
连续 20 次工具调用不崩溃
```

### 资源验证

```text
连接小智前后 largest internal heap 有日志
TTS 前后没有持续内存下降
Opus audio queue 不长期满队列
SR stop/start 不出现任务残留
没有反复 esp_mn_commands_clear 错误
```

## 当前最优先的下一步

当前代码已经具备云端小智链路雏形，下一步不应再写“先做本地语音第一版”，而应优先做：

```text
1. 给 XiaozhiCloudAgent 增加工具执行结果回传
2. 给 VoiceAction 增加清晰的成功/失败/未处理结果
3. 增加 self.phone.list_apps 工具描述和处理
4. 修复 TTS 后恢复本地唤醒的 ESP_ERR_NO_MEM 问题
5. 用实际口令验证云端 open_app / back_home
```

完成这五步后，云端 Xiaozhi 就能真正作为当前 Brookesia Phone 的 APP 操作入口，而不是只完成语音聊天或 TTS 播放。
