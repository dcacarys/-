# OneNET 云端控制说明

本文档说明 `test_1`、`test_2` 两个设备在 OneNET 云端的控制权限、下发输入格式和设备上报输出格式。

## 设备分工

| 设备名 | 宏选择值 | 允许控制对象 | 不允许控制对象 |
| --- | --- | --- | --- |
| `test_1` | `ONENET_DEVICE_INDEX=1` | 舵机门锁 | 两个继电器 |
| `test_2` | `ONENET_DEVICE_INDEX=2` | 两个继电器 | 舵机门锁 |

设备选择在 `src/oneNET.h` 中配置：

```cpp
#define ONENET_DEVICE_INDEX 1  // test_1
```

烧录 `test_2` 时改为：

```cpp
#define ONENET_DEVICE_INDEX 2  // test_2
```

## MQTT 主题

当前产品 ID：

```text
CC3Z1xRJv3
```

设备订阅云端属性设置主题：

```text
$sys/{PRODUCT_ID}/{DEVICE_ID}/thing/property/set
```

示例：

```text
$sys/CC3Z1xRJv3/test_1/thing/property/set
$sys/CC3Z1xRJv3/test_2/thing/property/set
```

设备上报属性主题：

```text
$sys/{PRODUCT_ID}/{DEVICE_ID}/thing/property/post
```

## test_1 舵机控制

`test_1` 只用于控制舵机门锁。

### 云端输入

通过 OneNET 物模型属性设置下发 `NFC` 字段：

```json
{
  "params": {
    "NFC": "DDDD"
  }
}
```

当前代码中 `NFC=DDDD` 的动作：

1. 舵机转到 `90` 度，开门。
2. 延时 `1000 ms`。
3. 舵机回到 `0` 度，关门。

### 其他 NFC 控制值

| 下发字段 | 下发值 | 当前动作 |
| --- | --- | --- |
| `NFC` | `AAAA` | 读取 NFC 卡相关提示 |
| `NFC` | `BBBB` | 保存当前 NFC 卡 |
| `NFC` | `CCCC` | 清空所有 NFC 卡 |
| `NFC` | `DDDD` | 舵机开门 1 秒后关门 |
| `NFC` | `EEEE` | 预留调试 |
| `NFC` | `FFFF` | 预留调试 |

### 设备输出

舵机动作主要通过串口打印确认。当前代码没有为 `NFC=DDDD` 单独上报成功字段到云端。

常规传感器上报仍会从 `test_1` 发出，例如：

```json
{
  "id": "30214",
  "version": "1.0",
  "params": {
    "temp": {
      "value": 16.1
    },
    "Humi": {
      "value": 36
    }
  }
}
```

## test_2 继电器控制

`test_2` 只用于控制两个继电器：

| 继电器 | ESP32 引脚 | 文本控制名 |
| --- | --- | --- |
| 继电器 1 | GPIO12 | `GPIO12` |
| 继电器 2 | GPIO15 | `GPIO15` |

注意：GPIO15 是 ESP32 启动绑带脚，继电器模块不要在上电时强拉该引脚。

### 云端输入方式 1：Data 文本命令

下发 `Data` 字段：

```json
{
  "params": {
    "Data": "GPIO12-1"
  }
}
```

支持的文本命令：

| 下发字段 | 下发值 | 动作 |
| --- | --- | --- |
| `Data` | `GPIO12-1` | 继电器 1 打开 |
| `Data` | `GPIO12-0` | 继电器 1 关闭 |
| `Data` | `GPIO15-1` | 继电器 2 打开 |
| `Data` | `GPIO15-0` | 继电器 2 关闭 |

### 云端输入方式 2：Relay 数字命令

下发 `Relay` 字段：

```json
{
  "params": {
    "Relay": 1
  }
}
```

支持的数字命令：

| 下发字段 | 下发值 | 动作 |
| --- | --- | --- |
| `Relay` | `0` | 继电器 1 关闭，继电器 2 关闭 |
| `Relay` | `1` | 继电器 1 打开 |
| `Relay` | `2` | 继电器 2 打开 |
| `Relay` | `3` | 继电器 1 关闭 |
| `Relay` | `4` | 继电器 2 关闭 |

### 云端输入方式 3：JDQ 数字命令

`JDQ` 与 `Relay` 使用相同的数字命令。

直接数字格式：

```json
{
  "params": {
    "JDQ": 2
  }
}
```

物模型 value 格式：

```json
{
  "params": {
    "JDQ": {
      "value": 2
    }
  }
}
```

### 设备输出

继电器命令执行成功后，设备会通过 `Data` 属性上报执行结果：

```json
{
  "id": "123456",
  "version": "1.0",
  "params": {
    "Data": {
      "value": "继电器命令已执行:GPIO12-1"
    }
  }
}
```

数字命令示例：

```json
{
  "id": "123456",
  "version": "1.0",
  "params": {
    "Data": {
      "value": "继电器命令已执行:1"
    }
  }
}
```

无效数字命令会返回：

```json
{
  "params": {
    "Data": {
      "value": "继电器命令无效:5"
    }
  }
}
```

## 云端配置建议

建议 OneNET 物模型中至少包含以下属性：

| 属性名 | 类型 | 读写 | 用途 |
| --- | --- | --- | --- |
| `NFC` | string | 下发 | `test_1` 舵机开门命令，使用 `DDDD` |
| `Data` | string | 下发/上报 | 文本命令、执行结果回传 |
| `Relay` | int | 下发 | `test_2` 继电器数字控制 |
| `JDQ` | int | 下发 | `test_2` 继电器数字控制，备用字段 |
| `temp` | float | 上报 | 温度 |
| `Humi` | int | 上报 | 湿度 |
| `CO1` | int | 上报 | CO 浓度估算值 |
| `Finger` | int | 上报 | 指纹状态或示例值 |
| `IR` | bool | 上报 | 红外状态或示例值 |

## 控制权限注意事项

当前代码通过 `ONENET_DEVICE_INDEX` 区分连接到 OneNET 的设备身份：

- `test_1` 使用 `test_1` 的 MQTT token 和主题。
- `test_2` 使用 `test_2` 的 MQTT token 和主题。

云端控制时应按设备分工下发：

- 给 `test_1` 只下发舵机相关命令，例如 `NFC=DDDD`。
- 给 `test_2` 只下发继电器相关命令，例如 `Data=GPIO12-1`、`Relay=1`、`JDQ=2`。

如果需要在固件层强制限制权限，建议后续在回调处理里根据 `ONENET_DEVICE_INDEX` 屏蔽不属于本设备的控制命令。
