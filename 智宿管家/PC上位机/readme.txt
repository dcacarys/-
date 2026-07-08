ESP32 上位机 - 说明文档

目标环境
- C# 7.3
- .NET Framework 4.7.2
- Windows + Visual Studio

功能概览
- 串口连接：端口/波特率选择、打开/关闭、发送文本/HEX。
- 接收显示：原始接收区支持自动滚动、收发区分颜色。
- 快捷发送：20 个快捷键，支持新增/编辑/删除，自动保存。
- 解析展示：解析 OneNET 数据并在左侧列表展示字段值。
- 日志管理：日志按月/天保存，支持查看/清空。
- 折线图：主图显示滤波后的曲线，单图查看支持“滤波/原始”上下对比并同步滚动。

目录与职责
- Program.cs
  - 程序入口，启动 WinForms 主界面。
- App.config
  - .NET 运行时配置。
- Utils/Logger.cs
  - 日志写入，支持使用设备时间写入。
- Utils/EncodingHelper.cs
  - 编码转换（UTF-8/GBK/ASCII）。
- Serial/ISerialPort.cs
  - 串口接口抽象。
- Serial/SerialPortManager.cs
  - 串口实现，接收原始字节。
- Protocol/MessageParser.cs
  - 帧解析与 OneNET JSON 提取。
- Protocol/MessageEncoder.cs
  - 发送帧编码。
- UI/MainForm.cs
  - 主界面：串口操作、接收显示、快捷发送、解析展示。
- UI/LogPanelControl.cs
  - 日志查看与管理面板。
- UI/ChartPanelControl.cs
  - 折线图面板与单图查看切换。
- UI/ChartForm.cs
  - 三条折线图绘制（滤波后曲线）。
- UI/ChartViewerForm.cs
  - 单图查看：上方滤波、下方原始，同步滚动。
- UI/InputDialog.cs
  - 快捷发送编辑弹窗。

关键细节
- 设备时间解析：从“当前时间(在线): yyyy-MM-dd HH:mm:ss”中提取时间，日志写入使用该时间。
- 滤波方式：卡尔曼一阶 + EMA（指数平滑）。
- 快捷发送保存：保存在 `quick_send.txt`，启动自动加载。

使用说明
1. 选择串口与波特率，点击“打开”。
2. 使用发送文本/HEX/快捷按键发送数据。
3. 接收区显示数据，日志按钮进入日志查看。
4. 折线图按钮进入折线图查看，点击曲线进入单图查看。

扩展建议
- 将滤波参数（卡尔曼/EMA）做成可配置。
- 日志导出为 CSV/Excel。
- 支持更多协议字段展示与绘图。