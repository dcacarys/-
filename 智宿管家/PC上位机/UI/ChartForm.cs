using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;
using System.Windows.Forms;
using ESP32EHC.Utils;

namespace ESP32EHC.UI
{
    public class ChartForm : Form
    {
        public event Action<string, List<ChartPoint>> ViewerRequested;

        private ListBox _lbFolders;
        private ListBox _lbFiles;
        private Panel _plotTemp;
        private Panel _plotHumi;
        private Panel _plotCO1;
        private List<DataPointRow> _rows = new List<DataPointRow>();
        private SplitContainer _mainSplit;

        public ChartForm()
        {
            InitializeComponent();
            LoadFolders();
        }

        private void InitializeComponent()
        {
            this.Text = "折线图查看";
            this.Size = new Size(1000, 600);

            _mainSplit = new SplitContainer() { Dock = DockStyle.Fill, Orientation = Orientation.Vertical };
            _mainSplit.SplitterDistance = 260;

            var leftPanel = new Panel() { Dock = DockStyle.Fill };

            _lbFolders = new ListBox() { Dock = DockStyle.Top, Height = 140 };
            _lbFolders.SelectedIndexChanged += (s, e) => LoadFilesForSelectedFolder();
            _lbFiles = new ListBox() { Dock = DockStyle.Top, Height = 140 };
            _lbFiles.SelectedIndexChanged += (s, e) => LoadAndPlotSelectedFile();

            leftPanel.Controls.AddRange(new Control[] { _lbFiles, _lbFolders });

            var plotLayout = new TableLayoutPanel() { Dock = DockStyle.Fill, RowCount = 3, ColumnCount = 1 };
            plotLayout.RowStyles.Add(new RowStyle(SizeType.Percent, 33.33f));
            plotLayout.RowStyles.Add(new RowStyle(SizeType.Percent, 33.33f));
            plotLayout.RowStyles.Add(new RowStyle(SizeType.Percent, 33.33f));

            _plotTemp = new Panel() { Dock = DockStyle.Fill, BackColor = Color.White, Tag = "temp" };
            _plotHumi = new Panel() { Dock = DockStyle.Fill, BackColor = Color.White, Tag = "humi" };
            _plotCO1 = new Panel() { Dock = DockStyle.Fill, BackColor = Color.White, Tag = "co1" };

            _plotTemp.Paint += PlotPanel_Paint;
            _plotHumi.Paint += PlotPanel_Paint;
            _plotCO1.Paint += PlotPanel_Paint;
            _plotTemp.Click += (s, e) => OpenViewer("温度", "temp");
            _plotHumi.Click += (s, e) => OpenViewer("湿度", "humi");
            _plotCO1.Click += (s, e) => OpenViewer("一氧化碳浓度", "co1");
            _plotTemp.Resize += (s, e) => _plotTemp.Invalidate();
            _plotHumi.Resize += (s, e) => _plotHumi.Invalidate();
            _plotCO1.Resize += (s, e) => _plotCO1.Invalidate();

            plotLayout.Controls.Add(_plotTemp, 0, 0);
            plotLayout.Controls.Add(_plotHumi, 0, 1);
            plotLayout.Controls.Add(_plotCO1, 0, 2);

            _mainSplit.Panel1.Controls.Add(leftPanel);
            _mainSplit.Panel2.Controls.Add(plotLayout);

            this.Controls.Add(_mainSplit);
        }

        public void SetLeftPanelFraction(double fraction)
        {
            if (_mainSplit == null) return;
            fraction = Math.Max(0.1, Math.Min(0.9, fraction));
            int dist = (int)(_mainSplit.Width * fraction);
            _mainSplit.SplitterDistance = dist;
        }

        public void RefreshData()
        {
            LoadFolders();
            LoadFilesForSelectedFolder();
            LoadAndPlotSelectedFile();
        }

        private void LoadFolders()
        {
            _lbFolders.Items.Clear();
            try
            {
                var root = Logger.GetLogRoot();
                if (string.IsNullOrEmpty(root) || !Directory.Exists(root)) return;
                var dirs = Directory.EnumerateDirectories(root).OrderByDescending(d => d).ToList();
                foreach (var d in dirs) _lbFolders.Items.Add(Path.GetFileName(d));
                if (_lbFolders.Items.Count > 0) _lbFolders.SelectedIndex = 0;
            }
            catch { }
        }

        private void LoadFilesForSelectedFolder()
        {
            _lbFiles.Items.Clear();
            try
            {
                if (_lbFolders.SelectedItem == null) return;
                var root = Logger.GetLogRoot();
                var folderName = _lbFolders.SelectedItem.ToString();
                var folder = Path.Combine(root, folderName);
                if (!Directory.Exists(folder)) return;
                var files = Directory.EnumerateFiles(folder, "*.txt", SearchOption.TopDirectoryOnly).OrderByDescending(f => f).ToList();
                foreach (var f in files) _lbFiles.Items.Add(Path.GetFileName(f));
                if (_lbFiles.Items.Count > 0) _lbFiles.SelectedIndex = 0;
            }
            catch { }
        }

        private void LoadAndPlotSelectedFile()
        {
            try
            {
                if (_lbFolders.SelectedItem == null || _lbFiles.SelectedItem == null) return;
                var root = Logger.GetLogRoot();
                var folder = Path.Combine(root, _lbFolders.SelectedItem.ToString());
                var filename = _lbFiles.SelectedItem.ToString();
                var path = Path.Combine(folder, filename);
                if (!File.Exists(path)) return;

                var lines = File.ReadAllLines(path);
                var datePrefix = Path.GetFileNameWithoutExtension(filename); // yyyy-MM-dd
                _rows = ParseLogLines(lines, datePrefix);
                _plotTemp.Invalidate();
                _plotHumi.Invalidate();
                _plotCO1.Invalidate();
            }
            catch (Exception ex)
            {
                MessageBox.Show("加载并绘图失败: " + ex.Message);
            }
        }

        private class DataPointRow
        {
            public DateTime Time;
            public double? Temp;
            public double? Humi;
            public double? CO1;
        }

        private List<DataPointRow> ParseLogLines(string[] lines, string datePrefix)
        {
            var list = new List<DataPointRow>();
            var timeRe = new Regex(@"\[(?<t>\d{2}:\d{2}:\d{2})\]");
            var tempRe = new Regex(@"温度:\s*(?<v>[0-9]+\.?[0-9]*)\s*℃");
            var humiRe = new Regex(@"湿度:\s*(?<v>[0-9]+\.?[0-9]*)\s*%");
            var co1Re = new Regex(@"一氧化碳浓度:\s*(?<v>[0-9]+\.?[0-9]*)\s*PPM", RegexOptions.IgnoreCase);

            foreach (var line in lines)
            {
                if (string.IsNullOrWhiteSpace(line)) continue;
                var m = timeRe.Match(line);
                if (!m.Success) continue;
                var tstr = m.Groups["t"].Value; // HH:mm:ss
                DateTime dt;
                // combine with datePrefix
                if (!DateTime.TryParseExact(datePrefix + " " + tstr, "yyyy-MM-dd HH:mm:ss", CultureInfo.InvariantCulture, DateTimeStyles.None, out dt))
                {
                    // try today's date
                    if (!DateTime.TryParseExact(DateTime.Today.ToString("yyyy-MM-dd") + " " + tstr, "yyyy-MM-dd HH:mm:ss", CultureInfo.InvariantCulture, DateTimeStyles.None, out dt)) continue;
                }

                var row = new DataPointRow { Time = dt };
                var tm = tempRe.Match(line);
                if (tm.Success) row.Temp = double.Parse(tm.Groups["v"].Value, CultureInfo.InvariantCulture);
                var hm = humiRe.Match(line);
                if (hm.Success) row.Humi = double.Parse(hm.Groups["v"].Value, CultureInfo.InvariantCulture);
                var c1 = co1Re.Match(line);
                if (c1.Success) row.CO1 = double.Parse(c1.Groups["v"].Value, CultureInfo.InvariantCulture);

                // only add if any value present
                if (row.Temp.HasValue || row.Humi.HasValue || row.CO1.HasValue) list.Add(row);
            }

            // sort by time
            list.Sort((a, b) => a.Time.CompareTo(b.Time));
            return list;
        }

        private void PlotPanel_Paint(object sender, PaintEventArgs e)
        {
            var panel = sender as Panel;
            if (panel == null) return;

            string kind = panel.Tag as string;
            var g = e.Graphics;
            g.Clear(Color.White);
            if (_rows == null || _rows.Count == 0) return;

            int left = 60, top = 20, right = panel.Width - 20, bottom = panel.Height - 30;
            var rect = new Rectangle(left, top, right - left, bottom - top);
            g.DrawRectangle(Pens.LightGray, rect);

            // 收集当前曲线数据
            List<KeyValuePair<double, double>> series = new List<KeyValuePair<double, double>>();
            foreach (var r in _rows)
            {
                if (kind == "temp" && r.Temp.HasValue) series.Add(new KeyValuePair<double, double>(r.Time.ToOADate(), r.Temp.Value));
                if (kind == "humi" && r.Humi.HasValue) series.Add(new KeyValuePair<double, double>(r.Time.ToOADate(), r.Humi.Value));
                if (kind == "co1" && r.CO1.HasValue) series.Add(new KeyValuePair<double, double>(r.Time.ToOADate(), r.CO1.Value));
            }
            if (series.Count == 0) return;

            var times = series.Select(p => p.Key).ToArray();
            double xmin = times.Min();
            double xmax = times.Max();
            double ymin = series.Min(p => p.Value);
            double ymax = series.Max(p => p.Value);
            double ypad = (ymax - ymin) * 0.15;
            if (ypad == 0) ypad = ymin * 0.1 + 1;
            ymin -= ypad; ymax += ypad;

            // 绘制 Y 轴网格与标签
            int yTicks = 4;
            for (int i = 0; i <= yTicks; i++)
            {
                double fv = ymin + (ymax - ymin) * i / yTicks;
                int y = (int)(rect.Bottom - (rect.Height) * i / (double)yTicks);
                g.DrawLine(Pens.LightGray, rect.Left, y, rect.Right, y);
                g.DrawString(fv.ToString("0.##"), this.Font, Brushes.Black, 6, y - 8);
            }

            // 绘制 X 轴时间标签
            int xTicks = Math.Min(6, series.Count);
            for (int i = 0; i <= xTicks; i++)
            {
                double tx = xmin + (xmax - xmin) * i / xTicks;
                int x = (int)(rect.Left + rect.Width * i / (double)xTicks);
                DateTime dt = DateTime.FromOADate(tx);
                g.DrawLine(Pens.LightGray, x, rect.Top, x, rect.Bottom);
                var s = dt.ToString("HH:mm:ss");
                g.DrawString(s, this.Font, Brushes.Black, x - 30, rect.Bottom + 2);
            }

            Func<double, int> mapX = (oa) => (int)(rect.Left + (oa - xmin) / (xmax - xmin) * rect.Width);
            Func<double, int> mapY = (val) => (int)(rect.Bottom - (val - ymin) / (ymax - ymin) * rect.Height);

            Pen pen = Pens.Red;
            string title = "温度";
            if (kind == "humi") { pen = Pens.Blue; title = "湿度"; }
            if (kind == "co1") { pen = Pens.Green; title = "一氧化碳浓度"; }
            var rawSeries = series.Select(p => new ChartPoint { Time = DateTime.FromOADate(p.Key), Value = p.Value }).ToList();
            var filteredSeries = ApplyEmaFilter(ApplyKalmanFilter(rawSeries));
            var filteredPairs = filteredSeries.Select(r => new KeyValuePair<double, double>(r.Time.ToOADate(), r.Value)).ToList();
            DrawSeries(g, filteredPairs, mapX, mapY, pen);
            g.DrawString(title, this.Font, Brushes.Black, rect.Left + 6, rect.Top + 4);
        }

        private void DrawSeries(Graphics g, List<KeyValuePair<double, double>> points, Func<double, int> mapX, Func<double, int> mapY, Pen pen)
        {
            if (points == null || points.Count < 1) return;
            points.Sort((a, b) => a.Key.CompareTo(b.Key));
            Point? prev = null;
            foreach (var p in points)
            {
                var x = mapX(p.Key);
                var y = mapY(p.Value);
                if (prev.HasValue)
                {
                    g.DrawLine(pen, prev.Value.X, prev.Value.Y, x, y);
                }
                prev = new Point(x, y);
            }
        }

        private void OpenViewer(string title, string kind)
        {
            var points = new List<ChartPoint>();
            foreach (var r in _rows)
            {
                if (kind == "temp" && r.Temp.HasValue) points.Add(new ChartPoint { Time = r.Time, Value = r.Temp.Value });
                if (kind == "humi" && r.Humi.HasValue) points.Add(new ChartPoint { Time = r.Time, Value = r.Humi.Value });
                if (kind == "co1" && r.CO1.HasValue) points.Add(new ChartPoint { Time = r.Time, Value = r.CO1.Value });
            }

            if (points.Count == 0) return;

            ViewerRequested?.Invoke(title, points);
        }

        private List<ChartPoint> ApplyKalmanFilter(List<ChartPoint> input)
        {
            var output = new List<ChartPoint>();
            if (input == null || input.Count == 0) return output;

            double q = 0.01; // 过程噪声
            double r = 0.1;  // 测量噪声
            double p = 1;
            double x = input[0].Value;

            foreach (var pt in input)
            {
                // 预测更新
                p = p + q;
                // 测量更新
                double k = p / (p + r);
                x = x + k * (pt.Value - x);
                p = (1 - k) * p;
                output.Add(new ChartPoint { Time = pt.Time, Value = x });
            }
            return output;
        }

        private List<ChartPoint> ApplyEmaFilter(List<ChartPoint> input)
        {
            var output = new List<ChartPoint>();
            if (input == null || input.Count == 0) return output;

            double alpha = 0.2; // EMA smoothing factor
            double prev = input[0].Value;
            foreach (var pt in input)
            {
                double ema = alpha * pt.Value + (1 - alpha) * prev;
                output.Add(new ChartPoint { Time = pt.Time, Value = ema });
                prev = ema;
            }
            return output;
        }
    }
}
