# ESP32-P4X Function EV Board 引脚使用情况

资料来源：

- `ESP32-P4X-Function-EV-Board/01_Schematic/SCH_ESP32-P4X_FUNCTION_EV_BOARD_V1.7_20260203.pdf`
- 原理图版本：V1.7，日期：2026-02-03

说明：

- “已占用”表示该 GPIO 在原理图中连接到板载外设或关键功能网络。
- “排针/预留”表示该 GPIO 主要通过 `CNN_GPIOxx` 等网络引到排针，可作为用户扩展使用，但仍需确认 0 欧电阻、启动状态和软件配置。
- ESP32-P4 的部分高速接口、启动脚和供电脚不建议随意复用。

## 推荐优先使用的扩展 GPIO

这些 GPIO 在原理图中主要以 `CNN_GPIOxx` 形式引到排针，适合作为普通扩展 IO 优先考虑：

| GPIO | 原理图网络 | 备注 |
| --- | --- | --- |
| GPIO0 | `CNN_GPIO0` | 引到排针，注意启动/下载相关状态 |
| GPIO1 | `CNN_GPIO1` | 引到排针 |
| GPIO2 | `CNN_GPIO2` | 引到排针 |
| GPIO3 | `CNN_GPIO3` | 引到排针 |
| GPIO4 | `CNN_GPIO4` | 引到排针 |
| GPIO5 | `CNN_GPIO5` | 引到排针 |
| GPIO20 | `CNN_GPIO20` | 引到排针 |
| GPIO21 | `CNN_GPIO21` | 引到排针 |
| GPIO22 | `CNN_GPIO22` | 引到排针 |
| GPIO23 | `CNN_GPIO23` | 引到排针 |
| GPIO32 | `CNN_GPIO32` | 引到排针 |
| GPIO33 | `CNN_GPIO33` | 引到排针 |
| GPIO45 | `CNN_GPIO45` | 引到排针 |
| GPIO46 | `CNN_GPIO46` | 引到排针 |
| GPIO47 | `CNN_GPIO47` | 引到排针 |
| GPIO48 | `CNN_GPIO48` | 引到排针 |

## 需要谨慎使用的扩展/复用 GPIO

这些 GPIO 虽然也能看到外部连接或排针网络，但和板载控制、启动配置、USB 或其他功能存在复用关系，使用前要重点确认：

| GPIO | 原理图网络/功能 | 建议 |
| --- | --- | --- |
| GPIO6 | `CNN_GPIO6`, `C6_WAKEUP` | 与 WiFi/BT 模块唤醒相关，谨慎复用 |
| GPIO7 | `CNN_GPIO7`, `ESP_I2C_SDA` | 板载 I2C 数据线，谨慎复用 |
| GPIO8 | `CNN_GPIO8`, `ESP_I2C_SCL` | 板载 I2C 时钟线，谨慎复用 |
| GPIO26 | `CNN_GPIO26`, USB HS 相关 | 可能与 USB 高速接口相关，谨慎复用 |
| GPIO27 | `CNN_GPIO27`, USB HS 相关 | 可能与 USB 高速接口相关，谨慎复用 |
| GPIO34 | `GPIO34_BOOTMODE`, `RMII_TXD0` | 启动配置/以太网相关，不建议普通扩展 |
| GPIO35 | `GPIO35_BOOTMODE`, `RMII_TXD1` | 启动配置/以太网相关，不建议普通扩展 |
| GPIO36 | `GPIO36_BOOTMODE`, `CNN_GPIO36` | 启动配置相关，谨慎复用 |
| GPIO37 | `GPIO37_BOOTMODE`, `CNN_GPIO37` | 启动配置相关，谨慎复用 |
| GPIO38 | `GPIO38_BOOTMODE`, `CNN_GPIO38` | 启动配置相关，谨慎复用 |
| GPIO53 | `CNN_GPIO53`, `PA_CTRL`, `MDIO` | 音频功放控制/以太网管理接口相关 |
| GPIO54 | `CNN_GPIO54`, `C6_EN`, `MDC` | WiFi/BT 模块使能/以太网管理接口相关 |

## 板载外设已占用 GPIO

| GPIO | 原理图网络 | 主要用途 |
| --- | --- | --- |
| GPIO9 | `I2S_DSDIN` | 音频 Codec I2S |
| GPIO10 | `I2S_LRCK` | 音频 Codec I2S |
| GPIO11 | `I2S_ASDOUT` | 音频 Codec I2S |
| GPIO12 | `I2S_SCLK` | 音频 Codec I2S |
| GPIO13 | `I2S_MCLK` | 音频 Codec I2S |
| GPIO14 | `SD2_D0` | MicroSD / SD2 |
| GPIO15 | `SD2_D1` | MicroSD / SD2 |
| GPIO16 | `SD2_D2` | MicroSD / SD2 |
| GPIO17 | `SD2_D3` | MicroSD / SD2 |
| GPIO18 | `SD2_CLK` | MicroSD / SD2 |
| GPIO19 | `SD2_CMD` | MicroSD / SD2 |
| GPIO28 | `RMII_CRSDV` | Ethernet RMII |
| GPIO29 | `RMII_RXD0` | Ethernet RMII |
| GPIO30 | `RMII_RXD1` | Ethernet RMII |
| GPIO31 | `PHY_RSTN` | Ethernet PHY reset |
| GPIO39 | `SD1_D0` | WiFi/BT 模块 SDIO |
| GPIO40 | `SD1_D1` | WiFi/BT 模块 SDIO |
| GPIO41 | `SD1_D2` | WiFi/BT 模块 SDIO |
| GPIO42 | `SD1_D3` | WiFi/BT 模块 SDIO |
| GPIO43 | `SD1_CLK` | WiFi/BT 模块 SDIO |
| GPIO44 | `SD1_CMD` | WiFi/BT 模块 SDIO |
| GPIO49 | `RMII_TXEN` | Ethernet RMII |
| GPIO50 | `RMII_CLK` | Ethernet RMII |
| GPIO51 | `MDC` | Ethernet PHY 管理接口 |
| GPIO52 | `MDIO` | Ethernet PHY 管理接口 |

## Flash / 启动 / USB / 高速专用相关

| 引脚/网络 | 用途 | 建议 |
| --- | --- | --- |
| `FLASH_CS` | SPI Flash 片选 | 不建议复用 |
| `FLASH_Q` | SPI Flash 数据 | 不建议复用 |
| `FLASH_WP` | SPI Flash 写保护 | 不建议复用 |
| `FLASH_HOLD` | SPI Flash HOLD | 不建议复用 |
| `FLASH_CK` | SPI Flash 时钟 | 不建议复用 |
| `FLASH_D` | SPI Flash 数据 | 不建议复用 |
| `GPIO34_BOOTMODE` | 启动配置 | 保持原设计状态 |
| `GPIO35_BOOTMODE` | 启动配置 | 保持原设计状态 |
| `GPIO36_BOOTMODE` | 启动配置 | 保持原设计状态 |
| `GPIO37_BOOTMODE` | 启动配置 | 保持原设计状态 |
| `GPIO38_BOOTMODE` | 启动配置 | 保持原设计状态 |
| `USB_DP` / `USB_DM` | USB Full Speed | 不作为普通 GPIO 使用 |
| `USB1P1_P` / `USB1P1_N` | USB High Speed | 不作为普通 GPIO 使用 |
| `USB1P1_P_2` / `USB1P1_N_2` | USB High Speed | 不作为普通 GPIO 使用 |
| `DSI_*` | MIPI DSI | 高速显示接口，不作为普通 GPIO 使用 |
| `CSI_*` | MIPI CSI | 高速摄像头接口，不作为普通 GPIO 使用 |

## 快速结论

- 优先扩展使用：`GPIO0-5`, `GPIO20-23`, `GPIO32-33`, `GPIO45-48`。
- 谨慎使用：`GPIO6-8`, `GPIO26-27`, `GPIO34-38`, `GPIO53-54`。
- 不建议作为普通 IO 使用：Flash、USB、MIPI CSI/DSI、SDIO、RMII、I2S 等已连接板载外设的引脚。
- 原理图中未明显看到完全未连接的 ESP32-P4X GPIO；大部分 GPIO 都已被外设占用或引到排针。
