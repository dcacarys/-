using System;
using System.Collections.Generic;
using System.Drawing;
using System.Linq;
using System.Windows.Forms;

namespace ESP32EHC.UI
{
    public class ChartViewerForm : Form
    {
        private List<ChartPoint> _points;
        private Panel _plotFiltered;
        private Panel _plotRaw;
        private HScrollBar _scroll;
        private int _viewCount = 50;
        private int _viewStart = 0;

        public ChartViewerForm(string title, List<ChartPoint> points)
        {
            _points = points ?? new List<ChartPoint>();
            this.Text = title;
            this.Size = new Size(900, 600);
            InitializeComponent();
            InitializeView();
        }

        private void InitializeComponent()
        {
            var layout = new TableLayoutPanel { Dock = DockStyle.Fill, RowCount = 2, ColumnCount = 1 };
            layout.RowStyles.Add(new RowStyle(SizeType.Percent, 50));
            layout.RowStyles.Add(new RowStyle(SizeType.Percent, 50));

            _plotFiltered = new Panel { Dock = DockStyle.Fill, BackColor = Color.White, Tag = "filtered" };
            _plotRaw = new Panel { Dock = DockStyle.Fill, BackColor = Color.White, Tag = "raw" };
            _plotFiltered.Paint += PlotPanel_Paint;
            _plotRaw.Paint += PlotPanel_Paint;
            _plotFiltered.MouseWheel += PlotPanel_MouseWheel;
            _plotRaw.MouseWheel += PlotPanel_MouseWheel;
            _plotFiltered.Resize += (s, e) => { _plotFiltered.Invalidate(); _plotRaw.Invalidate(); };
            _plotRaw.Resize += (s, e) => { _plotFiltered.Invalidate(); _plotRaw.Invalidate(); };

            layout.Controls.Add(_plotFiltered, 0, 0);
            layout.Controls.Add(_plotRaw, 0, 1);

            _scroll = new HScrollBar { Dock = DockStyle.Bottom, Height = 18 };
            _scroll.ValueChanged += (s, e) => { _viewStart = _scroll.Value; _plotFiltered.Invalidate(); _plotRaw.Invalidate(); };

            this.Controls.Add(layout);
            this.Controls.Add(_scroll);
        }

        private void InitializeView()
        {
            _points.Sort((a, b) => a.Time.CompareTo(b.Time));
            if (_points.Count <= 0) return;
            _viewCount = Math.Min(100, _points.Count);
            UpdateScroll();
        }

        private void UpdateScroll()
        {
            if (_points.Count <= 0)
            {
                _scroll.Enabled = false;
                return;
            }

            _scroll.Enabled = true;
            int maxStart = Math.Max(0, _points.Count - _viewCount);
            _scroll.Minimum = 0;
            _scroll.Maximum = maxStart + _scroll.LargeChange - 1;
            _scroll.LargeChange = Math.Max(1, _viewCount);
            _scroll.SmallChange = 1;
            if (_viewStart > maxStart) _viewStart = maxStart;
            _scroll.Value = _viewStart;
        }

        private void PlotPanel_MouseWheel(object sender, MouseEventArgs e)
        {
            if (_points.Count == 0) return;
            if (e.Delta > 0)
            {
                _viewCount = Math.Max(5, _viewCount - 5);
            }
            else
            {
                _viewCount = Math.Min(_points.Count, _viewCount + 5);
            }
            UpdateScroll();
            _plotFiltered.Invalidate();
            _plotRaw.Invalidate();
        }

        private void PlotPanel_Paint(object sender, PaintEventArgs e)
        {
            var g = e.Graphics;
            g.Clear(Color.White);
            if (_points.Count == 0) return;

            var view = _points.Skip(_viewStart).Take(_viewCount).ToList();
            if (view.Count == 0) return;

            var panel = sender as Panel;
            bool filtered = panel != null && (panel.Tag as string) == "filtered";
            var plotPoints = filtered ? ApplyKalmanFilter(view) : view;

            int left = 60, top = 20, right = panel.Width - 20, bottom = panel.Height - 40;
            var rect = new Rectangle(left, top, right - left, bottom - top);
            g.DrawRectangle(Pens.LightGray, rect);

            var times = plotPoints.Select(p => p.Time.ToOADate()).ToArray();
            double xmin = times.Min();
            double xmax = times.Max();
            double ymin = plotPoints.Min(p => p.Value);
            double ymax = plotPoints.Max(p => p.Value);

            double ypad = (ymax - ymin) * 0.15;
            if (ypad == 0) ypad = ymin * 0.1 + 1;
            ymin -= ypad;
            ymax += ypad;

            int yTicks = 6;
            for (int i = 0; i <= yTicks; i++)
            {
                double fv = ymin + (ymax - ymin) * i / yTicks;
                int y = (int)(rect.Bottom - (rect.Height) * i / (double)yTicks);
                g.DrawLine(Pens.LightGray, rect.Left, y, rect.Right, y);
                g.DrawString(fv.ToString("0.##"), this.Font, Brushes.Black, 6, y - 8);
            }

            int xTicks = Math.Min(8, view.Count);
            for (int i = 0; i <= xTicks; i++)
            {
                double tx = xmin + (xmax - xmin) * i / xTicks;
                int x = (int)(rect.Left + rect.Width * i / (double)xTicks);
                DateTime dt = DateTime.FromOADate(tx);
                g.DrawLine(Pens.LightGray, x, rect.Top, x, rect.Bottom);
                g.DrawString(dt.ToString("HH:mm:ss"), this.Font, Brushes.Black, x - 30, rect.Bottom + 2);
            }

            Func<double, int> mapX = (oa) => (int)(rect.Left + (oa - xmin) / (xmax - xmin) * rect.Width);
            Func<double, int> mapY = (val) => (int)(rect.Bottom - (val - ymin) / (ymax - ymin) * rect.Height);

            Point? prev = null;
            foreach (var p in plotPoints)
            {
                var x = mapX(p.Time.ToOADate());
                var y = mapY(p.Value);
                if (prev.HasValue)
                {
                    g.DrawLine(filtered ? Pens.Red : Pens.Blue, prev.Value.X, prev.Value.Y, x, y);
                }
                prev = new Point(x, y);
            }

            g.DrawString(filtered ? "滤波" : "原始", this.Font, Brushes.Black, rect.Left + 6, rect.Top + 4);
        }

        private List<ChartPoint> ApplyKalmanFilter(List<ChartPoint> input)
        {
            var output = new List<ChartPoint>();
            if (input == null || input.Count == 0) return output;

            double q = 0.01; // 过程噪声
            double r = 0.1; // 测量噪声
            double p = 1;
            double x = input[0].Value;

            foreach (var pt in input)
            {
                p = p + q;
                double k = p / (p + r);
                x = x + k * (pt.Value - x);
                p = (1 - k) * p;
                output.Add(new ChartPoint { Time = pt.Time, Value = x });
            }
            return output;
        }

        public void SetData(string title, List<ChartPoint> points)
        {
            this.Text = title;
            _points = points ?? new List<ChartPoint>();
            _viewStart = 0;
            InitializeView();
            _plotFiltered.Invalidate();
            _plotRaw.Invalidate();
        }
    }

    public class ChartPoint
    {
        public DateTime Time { get; set; }
        public double Value { get; set; }
    }
}
