using System;
using System.Drawing;
using System.Text;
using System.Windows.Forms;
using System.Collections.Generic;
using System.Text.RegularExpressions;
using System.IO;
using System.Linq;
using ESP32EHC.Serial;
using ESP32EHC.Protocol;
using ESP32EHC.Utils;

namespace ESP32EHC.UI
{
    public class MainForm : Form
    {
        private ISerialPort _serial;
        private MessageParser _parser;

        private ComboBox _cbPorts;
        private ComboBox _cbBaud;
        private Button _btnOpen;
        private Button _btnClose;
        private TextBox _txtLog; // parser/debug logs
        private RichTextBox _txtMessages; // raw messages
        private TextBox _txtSend;
        private Button _btnSendText;
        private Button _btnSendHex;
        private ComboBox _cbEncoding;
        private Button _btnBtnSend;
        private Button _btnViewLogs;
        private Button _btnChart;
        private Label _lblStatus;
        private CheckBox _chkRaw;
        private Button _btnToggleHeader;
        private CheckBox _chkPlainText;
        private Button _btnClearBuffer; // 清空接收区
        private Button _btnClearDisplay; // 清空显示 (raw messages)
        private CheckBox _chkShowParserLog; // 是否显示解析器日志
        private ListView _lvData; // parsed fields from OneNET
        private SplitContainer _splitLR;
        private SplitContainer _splitMain;
        private Panel _sendPanel;
        private LogPanelControl _logPanel;
        private ChartPanelControl _chartPanel;
        private Panel _topPanel;
        private TableLayoutPanel _quickSendPanel;
        private readonly List<QuickSendItem> _quickSendItems = new List<QuickSendItem>();

        // 最新字段缓存（跨消息保留）
        private readonly Dictionary<string, string> _latestValues = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        private DateTime? _lastDeviceTime;

        public MainForm()
        {
            InitializeComponent();
            WireEvents();
            // 初始化完成后加载可用资源
            LoadAvailablePorts();
            UpdateStatus(false);
            InitQuickSendItems();
            LoadQuickSendItems();
            RenderQuickSendButtons();
            this.Shown += MainForm_Shown;
        }

        private void InitializeComponent()
        {
            this.Text = "ESP32 上位机";
            this.MinimumSize = new Size(800, 500);
            this.Size = new Size(1000, 700);

            // 顶部工具栏（两行布局，保证按钮可见）
            _topPanel = new Panel() { Dock = DockStyle.Top, Height = 110 };
            var topRow = new FlowLayoutPanel() { Left = 0, Top = 0, Dock = DockStyle.Top, Height = 56, FlowDirection = FlowDirection.LeftToRight, WrapContents = false, Padding = new Padding(8) };
            var bottomRow = new FlowLayoutPanel() { Left = 0, Top = 56, Dock = DockStyle.Top, Height = 52, FlowDirection = FlowDirection.LeftToRight, WrapContents = false, Padding = new Padding(8) };

            _cbPorts = new ComboBox() { Width = 120, DropDownStyle = ComboBoxStyle.DropDownList, Margin = new Padding(6) };
            _cbBaud = new ComboBox() { Width = 100, DropDownStyle = ComboBoxStyle.DropDownList, Margin = new Padding(6) };
            _cbBaud.Items.AddRange(new object[] { "9600", "19200", "38400", "57600", "115200" });
            _cbBaud.SelectedIndex = 4;

            _btnOpen = new Button() { Width = 80, Text = "打开", Margin = new Padding(6) };
            _btnClose = new Button() { Width = 80, Text = "关闭", Margin = new Padding(6) };
            
            _lblStatus = new Label() { Width = 100, Height = 24, Text = "未连接", TextAlign = ContentAlignment.MiddleCenter, BackColor = Color.LightCoral, Margin = new Padding(6) };

            _chkRaw = new CheckBox() { Width = 140, Text = "Raw 模式 (无帧)", Margin = new Padding(6) };
            _btnToggleHeader = new Button() { Width = 100, Text = "切换无头/有头", Margin = new Padding(6) };

            _chkPlainText = new CheckBox() { Width = 120, Text = "仅显示文本", Margin = new Padding(6) };

            _btnClearBuffer = new Button() { Width = 100, Text = "清空接收区", Margin = new Padding(6) };
            _btnClearBuffer.Click += (s, e) => ClearReceiveBuffer();

            _btnClearDisplay = new Button() { Width = 100, Text = "清空原始", Margin = new Padding(6) };
            _btnClearDisplay.Click += (s, e) => ClearDisplay();

            _chkShowParserLog = new CheckBox() { Width = 140, Text = "显示解析器日志", Checked = false, Margin = new Padding(6) };

            _btnViewLogs = new Button() { Width = 100, Text = "查看日志", Margin = new Padding(6) };
            _btnChart = new Button() { Width = 100, Text = "折线图查看", Margin = new Padding(6) };
            
            // 控件分两行显示，保持布局一致
            topRow.Controls.AddRange(new Control[] { _cbPorts, _cbBaud, _btnOpen, _btnClose, _lblStatus, _chkRaw, _btnToggleHeader });
            bottomRow.Controls.AddRange(new Control[] { _chkPlainText, _btnClearBuffer, _btnClearDisplay, _chkShowParserLog, _btnChart, _btnViewLogs });
            _topPanel.Controls.Add(topRow);
            _topPanel.Controls.Add(bottomRow);

            // 主分割：上方显示区，下方日志/发送区
            _splitMain = new SplitContainer() { Dock = DockStyle.Fill, Orientation = Orientation.Horizontal };

            // 左右分割：左侧解析数据，右侧原始消息
            _splitLR = new SplitContainer() { Dock = DockStyle.Fill, Orientation = Orientation.Vertical };

            // 左侧解析数据列表
            _lvData = new ListView() { Dock = DockStyle.Fill, View = View.Details, FullRowSelect = true };
            _lvData.Columns.Add("Field", 200);
            _lvData.Columns.Add("Value", 300);

            // 右侧原始消息显示
            _txtMessages = new RichTextBox() { Dock = DockStyle.Fill, ReadOnly = true, DetectUrls = false, HideSelection = false };

            _splitLR.Panel1.Controls.Add(_lvData);
            _splitLR.Panel2.Controls.Add(_txtMessages);

            _splitMain.Panel1.Controls.Add(_splitLR);

            // 底部区域：日志与发送控件
            _txtLog = new TextBox() { Dock = DockStyle.Top, Height = 100, Multiline = true, ScrollBars = ScrollBars.Vertical, ReadOnly = true, ForeColor = Color.Gray };

            _sendPanel = new Panel() { Dock = DockStyle.Fill };
            _txtSend = new TextBox() { Left = 10, Top = 8, Width = 560, Anchor = AnchorStyles.Left | AnchorStyles.Top | AnchorStyles.Right };
            _btnSendText = new Button() { Left = 580, Top = 6, Width = 100, Text = "发送文本", Anchor = AnchorStyles.Top | AnchorStyles.Right };
            _btnSendHex = new Button() { Left = 690, Top = 6, Width = 100, Text = "发送HEX", Anchor = AnchorStyles.Top | AnchorStyles.Right };
            _btnSendText.Click += (s, e) => SendText();
            _btnSendHex.Click += (s, e) => SendHex();

            _cbEncoding = new ComboBox() { Left = 10, Top = 36, Width = 120, Anchor = AnchorStyles.Left | AnchorStyles.Top };
            _cbEncoding.Items.AddRange(new object[] { "UTF-8", "GBK", "ASCII" });
            _cbEncoding.SelectedIndex = 0;

            _btnBtnSend = new Button() { Left = 140, Top = 36, Width = 100, Text = "按键发送", Anchor = AnchorStyles.Left | AnchorStyles.Top };
            _btnBtnSend.Click += (s, e) => BtnSend();

            _quickSendPanel = new TableLayoutPanel()
            {
                Left = 10,
                Top = 68,
                Width = 1100,
                Height = 64,
                Anchor = AnchorStyles.Left | AnchorStyles.Top,
                ColumnCount = 10,
                RowCount = 2
            };
            for (int i = 0; i < 10; i++) _quickSendPanel.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 110f));
            _quickSendPanel.RowStyles.Add(new RowStyle(SizeType.Percent, 50f));
            _quickSendPanel.RowStyles.Add(new RowStyle(SizeType.Percent, 50f));

            _sendPanel.Controls.AddRange(new Control[] { _txtSend, _btnSendText, _btnSendHex, _cbEncoding, _btnBtnSend, _quickSendPanel });

            _splitMain.Panel2.Controls.Add(_sendPanel);
            _splitMain.Panel2.Controls.Add(_txtLog);

            this.Controls.Add(_splitMain);
            this.Controls.Add(_topPanel);

            // 内嵌日志面板（默认隐藏）
            _logPanel = new LogPanelControl();
            // 内嵌折线图面板（默认隐藏）
            _chartPanel = new ChartPanelControl();
            _chartPanel.ExitRequested += (s, e) => ExitChartMode();
        }

        private void MainForm_Shown(object sender, EventArgs e)
        {
            try
            {
                // 启动时左右区域等分
                if (_splitLR != null)
                {
                    _splitLR.SplitterDistance = _splitLR.Width / 2;
                }
            }
            catch { }
        }

        private void ClearDisplay()
        {
            try
            {
                // 仅清空右侧原始显示区
                _txtMessages.Clear();
            }
            catch (Exception ex)
            {
                AppendLog("清空显示失败: " + ex.Message);
            }
        }

        private void ClearReceiveBuffer()
        {
            try
            {
                _parser.ClearBuffer();
                AppendLog("接收区已清空");
            }
            catch (Exception ex)
            {
                AppendLog("清空接收区失败: " + ex.Message);
            }
        }

        private void LoadAvailablePorts()
        {
            try
            {
                var ports = System.IO.Ports.SerialPort.GetPortNames();
                _cbPorts.Items.Clear();
                _cbPorts.Items.AddRange(ports);
                if (_cbPorts.Items.Count > 0) _cbPorts.SelectedIndex = 0;
            }
            catch { }
        }

        private void UpdateStatus(bool connected)
        {
            if (_lblStatus == null) return;
            if (connected)
            {
                _lblStatus.Text = "已连接";
                _lblStatus.BackColor = Color.LightGreen;
            }
            else
            {
                _lblStatus.Text = "未连接";
                _lblStatus.BackColor = Color.LightCoral;
            }
        }

        private void OpenPort()
        {
            if (_cbPorts.SelectedItem == null) { AppendLog("请选择串口"); return; }
            if (_cbBaud.SelectedItem == null) { AppendLog("请选择波特率"); return; }
            try
            {
                string port = _cbPorts.SelectedItem.ToString();
                int baud = int.Parse(_cbBaud.SelectedItem.ToString());
                _serial.Open(port, baud);
                AppendLog($"已打开 {port} @{baud}");
                UpdateStatus(true);
            }
            catch (Exception ex)
            {
                AppendLog("打开串口失败: " + ex.Message);
                UpdateStatus(false);
            }
        }

        private void ClosePort()
        {
            try
            {
                _serial.Close();
                AppendLog("串口已关闭");
                UpdateStatus(false);
            }
            catch (Exception ex)
            {
                AppendLog("关闭串口失败: " + ex.Message);
            }
        }

        private void SendText()
        {
            try
            {
                string text = _txtSend.Text ?? string.Empty;
                string enc = _cbEncoding.SelectedItem != null ? _cbEncoding.SelectedItem.ToString() : "UTF-8";
                _serial.SendText(text, enc);
                AppendLog($"下发文本({enc}): {text}");
                AppendMessageColored("[TX] " + text, Color.Blue);
            }
            catch (Exception ex)
            {
                AppendLog("发送失败: " + ex.Message);
            }
        }

        private void SendHex()
        {
            try
            {
                string txt = _txtSend.Text ?? string.Empty;
                var tokens = txt.Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries);
                var data = new byte[tokens.Length];
                for (int i = 0; i < tokens.Length; i++) data[i] = Convert.ToByte(tokens[i], 16);
                _serial.SendBytes(MessageEncoder.EncodeFrame(data));
                AppendLog("下发十六进制数据: " + BitConverter.ToString(data).Replace("-", " "));
                AppendMessageColored("[TX HEX] " + BitConverter.ToString(data).Replace("-", " "), Color.Blue);
            }
            catch (Exception ex)
            {
                AppendLog("发送HEX失败: " + ex.Message);
            }
        }

        private void BtnSend()
        {
            try
            {
                var sample = Encoding.UTF8.GetBytes("Button Pressed");
                _serial.SendBytes(MessageEncoder.EncodeFrame(sample));
                AppendLog("按键帧已发送");
                AppendMessageColored("[TX] Button Pressed", Color.Blue);
            }
            catch (Exception ex)
            {
                AppendLog("按键发送失败: " + ex.Message);
            }
        }

        private void ToggleParserHeaderMode()
        {
            _parser.UseHeader = !_parser.UseHeader;
            AppendLog("Parser.UseHeader = " + _parser.UseHeader);
        }

        private void OnSerialDataReceived(byte[] raw)
        {
            if (this.InvokeRequired)
            {
                this.BeginInvoke(new Action<byte[]>(OnSerialDataReceived), raw);
                return;
            }

            if (_chkRaw != null && _chkRaw.Checked)
            {
                DisplayRaw(raw);
            }
            else
            {
                _parser.AppendAndParse(raw);
            }
        }

        private void DisplayRaw(byte[] raw)
        {
            try
            {
                string enc = _cbEncoding.SelectedItem != null ? _cbEncoding.SelectedItem.ToString() : "UTF-8";
                string text = EncodingHelper.BytesToString(raw, enc);
                if (_chkPlainText != null && _chkPlainText.Checked)
                {
                    AppendMessage(text);
                    TryParseAndDisplayOneNet(text);
                }
                else
                {
                    string hex = BitConverter.ToString(raw).Replace("-", " ");
                    AppendMessage("---- 原始接收 ----");
                    AppendMessage("HEX:  " + hex);
                    AppendMessage("TEXT: " + text);
                    AppendMessage("------------------");
                    TryParseAndDisplayOneNet(text);
                }
            }
            catch (Exception ex)
            {
                AppendLog("解析原始数据失败: " + ex.Message);
            }
        }

        private void OnMessageParsed(byte[] payload)
        {
            if (this.InvokeRequired)
            {
                this.BeginInvoke(new Action<byte[]>(OnMessageParsed), payload);
                return;
            }

            string enc = _cbEncoding.SelectedItem != null ? _cbEncoding.SelectedItem.ToString() : "UTF-8";
            string text = EncodingHelper.BytesToString(payload, enc);

            if (_chkPlainText != null && _chkPlainText.Checked)
            {
                AppendMessage(text);
                TryParseAndDisplayOneNet(text);
            }
            else
            {
                string hex = BitConverter.ToString(payload).Replace("-", " ");
                AppendMessage("---- 收到消息 ----");
                AppendMessage("HEX:  " + hex);
                AppendMessage("TEXT: " + text);
                AppendMessage("==================");
                TryParseAndDisplayOneNet(text);
            }
        }

        private void TryParseAndDisplayOneNet(string text)
        {
            if (string.IsNullOrEmpty(text)) return;
            TryUpdateDeviceTime(text);
            const string marker = "Data sent to OneNET:";
            int idx = text.IndexOf(marker, StringComparison.OrdinalIgnoreCase);
            if (idx < 0) return;

            int jsonStart = text.IndexOf('{', idx);
            int jsonEnd = text.LastIndexOf('}');
            if (jsonStart < 0 || jsonEnd <= jsonStart) return;

            string json = text.Substring(jsonStart, jsonEnd - jsonStart + 1);
            try
            {
                var map = new Dictionary<string, string>();

                // 定位 "params" 对象
                int paramsIdx = json.IndexOf("\"params\"", StringComparison.OrdinalIgnoreCase);
                if (paramsIdx < 0) return;
                int paramsObjStart = json.IndexOf('{', paramsIdx);
                if (paramsObjStart < 0) return;

                int brace = 1;
                int pos = paramsObjStart + 1;
                while (pos < json.Length && brace > 0)
                {
                    if (json[pos] == '{') brace++;
                    else if (json[pos] == '}') brace--;
                    pos++;
                }

                if (brace != 0) return; // malformed

                string paramsObj = json.Substring(paramsObjStart, pos - paramsObjStart);

                // 解析 paramsObj 顶层字段
                int i = 1; // skip initial '{'
                while (i < paramsObj.Length - 1)
                {
                    // 跳过空白和逗号
                    while (i < paramsObj.Length - 1 && (char.IsWhiteSpace(paramsObj[i]) || paramsObj[i] == ',')) i++;
                    if (i >= paramsObj.Length - 1) break;

                    if (paramsObj[i] != '"') break;
                    int keyStart = i + 1;
                    int keyEnd = paramsObj.IndexOf('"', keyStart);
                    if (keyEnd < 0) break;
                    string key = paramsObj.Substring(keyStart, keyEnd - keyStart);
                    i = keyEnd + 1;

                    // 跳到冒号
                    while (i < paramsObj.Length && paramsObj[i] != ':') i++;
                    if (i >= paramsObj.Length) break;
                    i++; // skip ':'

                    // 跳过空白
                    while (i < paramsObj.Length && char.IsWhiteSpace(paramsObj[i])) i++;
                    if (i >= paramsObj.Length) break;

                    string val = "";

                    if (paramsObj[i] == '{')
                    {
                        // 对象值，计算边界
                        int objStart = i;
                        int b = 1;
                        int p = objStart + 1;
                        while (p < paramsObj.Length && b > 0)
                        {
                            if (paramsObj[p] == '{') b++;
                            else if (paramsObj[p] == '}') b--;
                            p++;
                        }
                        if (b != 0) break;
                        string obj = paramsObj.Substring(objStart, p - objStart);

                        // 在对象内查找 "value"
                        int vIdx = obj.IndexOf("\"value\"", StringComparison.OrdinalIgnoreCase);
                        if (vIdx >= 0)
                        {
                            int colon = obj.IndexOf(':', vIdx);
                            if (colon >= 0)
                            {
                                int vpos = colon + 1;
                                // 去除空白
                                while (vpos < obj.Length && char.IsWhiteSpace(obj[vpos])) vpos++;
                                int vend = vpos;
                                // value 可能是字符串/数字/布尔
                                if (obj[vpos] == '"')
                                {
                                    vend = obj.IndexOf('"', vpos + 1);
                                    if (vend >= 0) { val = obj.Substring(vpos + 1, vend - vpos - 1); }
                                }
                                else
                                {
                                    while (vend < obj.Length && ",}\r\n".IndexOf(obj[vend]) < 0) vend++;
                                    val = obj.Substring(vpos, vend - vpos).Trim();
                                }
                            }
                        }

                        i = p; // 跳过对象
                    }
                    else
                    {
                        // 原始值
                        int vend = i;
                        if (paramsObj[vend] == '"')
                        {
                            vend = paramsObj.IndexOf('"', vend + 1);
                            if (vend < 0) break;
                            val = paramsObj.Substring(i + 1, vend - i - 1);
                            i = vend + 1;
                        }
                        else
                        {
                            while (vend < paramsObj.Length && ",}\r\n".IndexOf(paramsObj[vend]) < 0) vend++;
                            val = paramsObj.Substring(i, vend - i).Trim();
                            i = vend;
                        }
                    }

                    map[key] = val;
                }

                // 合并到最新字段缓存，保留之前字段
                foreach (var kv in map)
                {
                    _latestValues[kv.Key] = kv.Value;
                }

                // 尝试从原始文本中提取 ADC 值并保存
                try
                {
                    var adcMatch = Regex.Match(text ?? string.Empty, @"ADC值[:：\s]*([0-9]+)", RegexOptions.IgnoreCase);
                    if (adcMatch.Success)
                    {
                        var adc = adcMatch.Groups[1].Value;
                        _latestValues["CO1_ADC"] = adc;
                    }
                }
                catch { }

                UpdateDataView(new Dictionary<string, string>(_latestValues, StringComparer.OrdinalIgnoreCase));

                // 将解析字段写入日志（本地化、单行）
                try
                {
                    // 避免仅温湿度等局部更新时写日志
                    var importantKeys = new[] { "co1", "nfc", "finger", "ir", "co1_adc" };
                    bool hasImportantInMap = false;
                    foreach (var k in map.Keys)
                    {
                        foreach (var ik in importantKeys) if (string.Equals(k, ik, StringComparison.OrdinalIgnoreCase)) { hasImportantInMap = true; break; }
                        if (hasImportantInMap) break;
                    }
                    if (!hasImportantInMap)
                    {
                        // do not write log for partial updates like only temp/humi
                    }
                    else
                    {
                        var parts = new List<string>();
                        // 按优先顺序输出，提升可读性
                        var orderForLog = new[] { "temp", "humi", "co1", "co1_adc", "finger", "ir", "nfc" };
                        var added = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                        foreach (var k in orderForLog)
                        {
                            if (map.TryGetValue(k, out var v) || _latestValues.TryGetValue(k, out v))
                            {
                                var name = LocalizeKey(k);
                                var value = FormatField(k, v);
                                parts.Add(name + ": " + value);
                                added.Add(k);
                            }
                        }
                        // 添加剩余字段
                        foreach (var kv in map)
                        {
                            if (added.Contains(kv.Key)) continue;
                            var name = LocalizeKey(kv.Key);
                            var value = FormatField(kv.Key, kv.Value);
                            parts.Add(name + ": " + value);
                            added.Add(kv.Key);
                        }

                        // 若存在 ADC 值则补充显示
                        if (!added.Contains("co1_adc") && _latestValues.TryGetValue("CO1_ADC", out var adcVal))
                        {
                            parts.Add(LocalizeKey("CO1_ADC") + ": " + adcVal);
                        }

                        var line = string.Join(" | ", parts);
                        if (!string.IsNullOrWhiteSpace(line)) Logger.LogMessage(line, _lastDeviceTime);
                    }
                }
                catch { }
            }
            catch (Exception ex)
            {
                AppendLog("Parse OneNET JSON failed: " + ex.Message);
            }
        }

        private void TryUpdateDeviceTime(string text)
        {
            try
            {
                var match = Regex.Match(text ?? string.Empty, @"当前时间\(在线\)[:：]\s*(\d{4}-\d{2}-\d{2}\s+\d{2}:\d{2}:\d{2})", RegexOptions.IgnoreCase);
                if (!match.Success) return;
                DateTime parsed;
                if (DateTime.TryParse(match.Groups[1].Value, out parsed))
                {
                    _lastDeviceTime = parsed;
                }
            }
            catch { }
        }

        private void UpdateDataView(Dictionary<string, string> map)
        {
            if (map == null) return;

            // 优先显示顺序
            var order = new[] { "NFC", "IR", "Finger", "CO1", "temp", "Humi" };

            _lvData.BeginUpdate();
            _lvData.Items.Clear();

            // 按优先顺序添加
            foreach (var key in order)
            {
                string lowerKey = key.ToLowerInvariant();
                foreach (var kv in map)
                {
                    if (kv.Key.Equals(lowerKey, StringComparison.OrdinalIgnoreCase) || kv.Key.Equals(key, StringComparison.OrdinalIgnoreCase))
                    {
                        var item = new ListViewItem(new[] { LocalizeKey(kv.Key), FormatField(kv.Key, kv.Value) });
                        _lvData.Items.Add(item);
                    }
                }
            }

            // 添加剩余字段
            foreach (var kv in map)
            {
                bool inOrder = false;
                foreach (var k in order) if (kv.Key.Equals(k, StringComparison.OrdinalIgnoreCase)) { inOrder = true; break; }
                if (inOrder) continue;
                var item = new ListViewItem(new[] { LocalizeKey(kv.Key), FormatField(kv.Key, kv.Value) });
                _lvData.Items.Add(item);
            }

            _lvData.EndUpdate();
        }

        private string LocalizeKey(string key)
        {
            if (string.IsNullOrEmpty(key)) return string.Empty;
            switch (key.Trim().ToLowerInvariant())
            {
                case "temp": return "温度";
                case "humi": return "湿度";
                case "co1": return "一氧化碳浓度";
                case "co1_adc": return "ADC值";
                case "adc": return "ADC值";
                case "finger": return "指纹";
                case "ir": return "红外";
                case "nfc": return "NFC";
                default: return key; // fallback to original
            }
        }

        private string FormatField(string key, string val)
        {
            if (string.IsNullOrEmpty(key)) return val ?? string.Empty;
            string k = key.Trim();
            string v = val ?? string.Empty;

            switch (k.ToLowerInvariant())
            {
                case "temp":
                    // 温度，保留一位小数，附加 ℃
                    return v + " ℃";
                case "humi":
                    return v + " %";
                case "co1":
                    // 以 ADC 原始值为主显示，并备注浓度
                    string adc = null;
                    if (_latestValues != null)
                    {
                        if (!_latestValues.TryGetValue("CO1_ADC", out adc))
                        {
                            // try other common keys
                            _latestValues.TryGetValue("ADC", out adc);
                        }
                    }
                    if (!string.IsNullOrEmpty(adc))
                    {
                        return "ADC: " + adc + "  // " + v + " PPM";
                    }
                    return v + " PPM"; 
                case "finger":
                    return v; // 状态码，显示原值
                case "ir":
                    return v.ToLowerInvariant(); // true/false
                case "nfc":
                    return v; // 已是十六进制字符串
                default:
                    return v;
            }
        }

        private void AppendMessage(string line)
        {
            _txtMessages.AppendText(line + Environment.NewLine);
        }

        private void AppendLog(string line)
        {
            _txtLog.AppendText(line + Environment.NewLine);
        }

        private class QuickSendItem
        {
            public string Label { get; set; }
            public string Data { get; set; }
        }

        private void InitQuickSendItems()
        {
            _quickSendItems.Clear();
            // 20 slots, initially empty
            for (int i = 0; i < 20; i++)
            {
                _quickSendItems.Add(new QuickSendItem { Label = string.Empty, Data = string.Empty });
            }
        }

        private string GetQuickSendPath()
        {
            try
            {
                var logRoot = Logger.GetLogRoot();
                if (!string.IsNullOrEmpty(logRoot))
                {
                    var parent = Directory.GetParent(logRoot);
                    if (parent != null) return Path.Combine(parent.FullName, "quick_send.txt");
                }
            }
            catch { }

            return Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "quick_send.txt");
        }

        private string EncodeField(string value)
        {
            if (value == null) return string.Empty;
            return value.Replace("\\", "\\\\").Replace("|", "\\|").Replace("\r", "\\r").Replace("\n", "\\n");
        }

        private string DecodeField(string value)
        {
            if (value == null) return string.Empty;
            return value.Replace("\\n", "\n").Replace("\\r", "\r").Replace("\\|", "|").Replace("\\\\", "\\");
        }

        private void LoadQuickSendItems()
        {
            try
            {
                var path = GetQuickSendPath();
                // 如果主文件不存在但存在备份，则从备份恢复
                var bak = path + ".bak";
                if (!File.Exists(path) && File.Exists(bak))
                {
                    try { File.Copy(bak, path, true); } catch { }
                }
                if (!File.Exists(path)) return;
                var lines = File.ReadAllLines(path, Encoding.UTF8);
                for (int i = 0; i < _quickSendItems.Count && i < lines.Length; i++)
                {
                    var line = lines[i];
                    var parts = SplitLine(line);
                    if (parts.Length >= 2)
                    {
                        _quickSendItems[i].Label = DecodeField(parts[0]);
                        _quickSendItems[i].Data = DecodeField(parts[1]);
                    }
                }
            }
            catch { }
        }

        private void SaveQuickSendItems()
        {
            try
            {
                var path = GetQuickSendPath();
                var lines = new List<string>();
                // 先备份已有文件
                try
                {
                    if (File.Exists(path))
                    {
                        var bak = path + ".bak";
                        File.Copy(path, bak, true);
                    }
                }
                catch { }
                foreach (var item in _quickSendItems)
                {
                    var label = EncodeField(item.Label);
                    var data = EncodeField(item.Data);
                    lines.Add(label + "|" + data);
                }
                File.WriteAllLines(path, lines, Encoding.UTF8);
            }
            catch { }
        }

        private string[] SplitLine(string line)
        {
            if (line == null) return new string[0];
            var parts = new List<string>();
            var current = new StringBuilder();
            bool escape = false;
            foreach (char c in line)
            {
                if (escape)
                {
                    current.Append('\\');
                    current.Append(c);
                    escape = false;
                    continue;
                }
                if (c == '\\')
                {
                    escape = true;
                    continue;
                }
                if (c == '|')
                {
                    parts.Add(current.ToString());
                    current.Clear();
                }
                else
                {
                    current.Append(c);
                }
            }
            parts.Add(current.ToString());
            return parts.ToArray();
        }

        private void RenderQuickSendButtons()
        {
            if (_quickSendPanel == null) return;
            _quickSendPanel.Controls.Clear();

            int index = 1;
            bool plusShown = false;
            for (int i = 0; i < _quickSendItems.Count; i++)
            {
                var item = _quickSendItems[i];
                bool isEmpty = string.IsNullOrWhiteSpace(item.Label) && string.IsNullOrWhiteSpace(item.Data);
                Button btn;
                if (isEmpty && !plusShown)
                {
                    btn = new Button { Text = "+", Dock = DockStyle.Fill, Tag = item };
                    btn.Click += (s, e) => ShowQuickSendEditDialog(item, btn, index);
                    btn.MouseUp += (s, e) =>
                    {
                        if (e.Button == MouseButtons.Right)
                        {
                            ShowQuickSendEditDialog(item, btn, index);
                        }
                    };
                    plusShown = true;
                }
                else if (isEmpty)
                {
                    index++;
                    continue;
                }
                else
                {
                    btn = new Button { Text = item.Label, Dock = DockStyle.Fill, Tag = item };
                    btn.Click += (s, e) => QuickSend(item);
                    btn.MouseUp += (s, e) =>
                    {
                        if (e.Button == MouseButtons.Right)
                        {
                            ShowQuickSendContextMenu(item, btn, index);
                        }
                    };
                }

                int row = i / 10;
                int col = i % 10;
                _quickSendPanel.Controls.Add(btn, col, row);
                index++;
            }
        }

        private void ShowQuickSendContextMenu(QuickSendItem item, Control owner, int index)
        {
            var menu = new ContextMenuStrip();
            var edit = new ToolStripMenuItem("编辑");
            var del = new ToolStripMenuItem("删除");
            edit.Click += (s, e) => ShowQuickSendEditDialog(item, owner, index);
            del.Click += (s, e) => { ClearQuickSendItem(item); };
            menu.Items.Add(edit);
            menu.Items.Add(del);
            menu.Show(owner, owner.PointToClient(Cursor.Position));
        }

        private void ClearQuickSendItem(QuickSendItem item)
        {
            if (item == null) return;
            item.Label = string.Empty;
            item.Data = string.Empty;
            SaveQuickSendItems();
            RenderQuickSendButtons();
        }

        private void QuickSend(QuickSendItem item)
        {
            try
            {
                if (item == null) return;
                string enc = _cbEncoding.SelectedItem != null ? _cbEncoding.SelectedItem.ToString() : "UTF-8";
                _serial.SendText(item.Data ?? string.Empty, enc);
                AppendLog("快捷发送: " + item.Label + " -> " + (item.Data ?? string.Empty));
                AppendMessageColored("[TX] " + (item.Data ?? string.Empty), Color.Blue);
            }
            catch (Exception ex)
            {
                AppendLog("快捷发送失败: " + ex.Message);
            }
        }

        private void ShowQuickSendEditDialog(QuickSendItem item, Control owner, int index)
        {
            if (item == null) return;
            using (var dlg = new InputDialog("编辑快捷发送", string.IsNullOrWhiteSpace(item.Label) ? "快捷" + index : item.Label, item.Data))
            {
                if (dlg.ShowDialog(this) == DialogResult.OK)
                {
                    item.Label = dlg.LabelText;
                    item.Data = dlg.DataText;
                    SaveQuickSendItems();
                    RenderQuickSendButtons();
                }
            }
        }

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            try { _serial.Close(); } catch { }
            try { SaveQuickSendItems(); } catch { }
            base.OnFormClosing(e);
        }

        private void EnterLogMode()
        {
            try
            {
                _splitMain.Panel1.Controls.Clear();
                if (_topPanel != null) _topPanel.Visible = false;
                _splitMain.Panel2Collapsed = true;
                _splitMain.Panel1.Controls.Add(_logPanel);
                _logPanel.Visible = true;
                _logPanel.LoadFolders();
            }
            catch (Exception ex)
            {
                AppendLog("进入日志模式失败: " + ex.Message);
            }
        }

        private void EnterChartMode()
        {
            try
            {
                _splitMain.Panel1.Controls.Clear();
                if (_topPanel != null) _topPanel.Visible = false;
                _splitMain.Panel2Collapsed = true;

                _splitMain.Panel1.Controls.Add(_chartPanel);
                _chartPanel.Visible = true;
                _chartPanel.ShowChart();
            }
            catch (Exception ex)
            {
                AppendLog("进入折线图模式失败: " + ex.Message);
            }
        }

        private void ExitLogMode()
        {
            try
            {
                _logPanel.Visible = false;
                _splitMain.Panel1.Controls.Clear();
                _splitMain.Panel1.Controls.Add(_splitLR);
                _splitMain.Panel2Collapsed = false;
                if (_topPanel != null) _topPanel.Visible = true;
            }
            catch (Exception ex)
            {
                AppendLog("退出日志模式失败: " + ex.Message);
            }
        }

        private void ExitChartMode()
        {
            try
            {
                _chartPanel.Visible = false;
                _splitMain.Panel1.Controls.Clear();
                _splitMain.Panel1.Controls.Add(_splitLR);
                _splitMain.Panel2Collapsed = false;
                if (_topPanel != null) _topPanel.Visible = true;
            }
            catch (Exception ex)
            {
                AppendLog("退出折线图模式失败: " + ex.Message);
            }
        }

        private void AppendMessageColored(string line, Color color)
        {
            if (_txtMessages == null) return;
            _txtMessages.SelectionStart = _txtMessages.TextLength;
            _txtMessages.SelectionLength = 0;
            _txtMessages.SelectionColor = color;
            _txtMessages.AppendText(line + Environment.NewLine);
            _txtMessages.SelectionColor = _txtMessages.ForeColor;
            _txtMessages.SelectionStart = _txtMessages.TextLength;
            _txtMessages.SelectionLength = 0;
            _txtMessages.ScrollToCaret();
            _txtMessages.Refresh();
        }

        private void WireEvents()
        {
            // 串口与解析器初始化
            try
            {
                _serial = new SerialPortManager();
                _parser = new MessageParser();
                _serial.DataReceived += OnSerialDataReceived;
                _parser.MessageParsed += OnMessageParsed;
                _parser.DebugLog += s =>
                {
                    if (_chkShowParserLog == null || _chkShowParserLog.Checked)
                    {
                        AppendLog("[Parser] " + s);
                    }
                };
            }
            catch { }

            // UI 事件绑定
            if (_btnOpen != null) _btnOpen.Click += (s, e) => OpenPort();
            if (_btnClose != null) _btnClose.Click += (s, e) => ClosePort();
            if (_btnToggleHeader != null) _btnToggleHeader.Click += (s, e) => ToggleParserHeaderMode();
            if (_btnClearBuffer != null) _btnClearBuffer.Click += (s, e) => ClearReceiveBuffer();
            if (_btnClearDisplay != null) _btnClearDisplay.Click += (s, e) => ClearDisplay();
            if (_btnSendText != null) _btnSendText.Click += (s, e) => SendText();
            if (_btnSendHex != null) _btnSendHex.Click += (s, e) => SendHex();
            if (_btnBtnSend != null) _btnBtnSend.Click += (s, e) => BtnSend();
            if (_btnViewLogs != null) _btnViewLogs.Click += (s, e) => EnterLogMode();
            if (_btnChart != null) _btnChart.Click += (s, e) => EnterChartMode();

            // 面板退出事件
            if (_logPanel != null) _logPanel.ExitRequested += (s, e) => ExitLogMode();
            if (_chartPanel != null) _chartPanel.ExitRequested += (s, e) => ExitChartMode();
        }
    }
}
