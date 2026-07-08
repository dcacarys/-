# K230 Face 语音控制接入说明

本文档说明如何通过小智云端语音识别打开项目中的 `K230 Face` 人脸识别 APP。

## 功能目标

用户唤醒小智后，说出以下任意命令，设备应打开 `K230 Face` APP：

- 打开 K230 Face
- 打开 K230
- 打开人脸识别
- 打开人脸
- 打开刷脸
- open face

当前只实现“打开软件即可”，不包含 K230 Face APP 内部按钮、注册、识别模式切换等二级操作。

## 实现路径

语音链路如下：

1. 用户说“你好小智”。
2. 设备本地 WakeNet 检测到唤醒词。
3. 设备连接小智云端并上传语音。
4. 小智云端返回 STT 文本，例如“打开人脸识别”。
5. `XiaozhiCloudAgent` 收到 `stt` 文本。
6. `VoiceAction::executeText()` 匹配 `K230 / k230 / 人脸 / 人臉 / 刷脸 / face / ren lian` 等关键词。
7. `VoiceAction::openApp("k230_face")` 向 Brookesia Phone 发送 APP 启动事件。
8. 小智云端继续用云端 TTS 回复用户，设备本地不播放 wav 提示音。

## 代码改动

### APP 注册

在 `main/main.cpp` 中，`K230Face` 安装完成后注册语音路由：

```cpp
VoiceAction::instance().registerApp("k230_face", k230_face_id);
```

### 文本命令匹配

在 `Application/VoiceAction.cpp` 中新增 K230 Face 关键词匹配：

```cpp
K230 / k230 / 人脸 / 人臉 / 刷脸 / 刷臉 / face / ren lian
```

匹配成功后执行：

```cpp
openApp("k230_face", status, status_len);
```

### 云端 IoT 工具描述

在 `Application/XiaozhiCloudAgent.cpp` 的 `toolDescriptorsJson()` 中，`open_app` 支持列表加入：

```text
k230_face
```

## 测试方法

刷机后串口观察以下日志：

```text
VoiceAction: registered app name=k230_face id=...
```

然后测试：

1. 说“你好小智”。
2. 等小智回应。
3. 说“打开人脸识别”或“打开 K230 Face”。

预期日志：

```text
XIAOZHI_WS_RX_TYPE=stt
VoiceAction: open app name=k230_face app_id=... ret=1
XIAOZHI_STT_LOCAL_COMMAND ...
local command handled, keep cloud TTS response
```

预期现象：

- 屏幕打开 `K230 Face` APP。
- 小智使用云端 TTS 回复用户。
- 本地 wav 不播放。

## 小智角色/知识库建议

角色简述可加入：

```text
当用户说“打开 K230 Face”“打开人脸识别”“打开人脸”“打开刷脸”等命令时，设备端会自动打开 K230 Face 人脸识别 APP。你需要用自然简短的话确认操作，例如“好的，已经打开人脸识别”。
```

知识库中可加入：

```text
K230 Face 是设备中的人脸识别 APP。用户可以通过“打开 K230 Face”“打开人脸识别”“打开人脸”“打开刷脸”等语音命令进入该 APP。当前语音控制只负责打开 APP，APP 内部的人脸注册、识别、清空日志等操作仍通过触摸界面完成。
```
