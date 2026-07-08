using System;
using System.Collections.Generic;
using System.Windows.Forms;

namespace ESP32EHC.UI
{
    public class ChartPanelControl : UserControl
    {
        private readonly Panel _chartHost;
        private readonly Panel _viewerHost;
        private readonly Panel _viewerPanel;
        private readonly Button _btnExitChart;
        private readonly Button _btnRefresh;
        private readonly Button _btnExitViewer;

        private ChartForm _chartForm;
        private ChartViewerForm _viewerForm;

        public event EventHandler ExitRequested;

        public ChartPanelControl()
        {
            Dock = DockStyle.Fill;

            var header = new Panel { Dock = DockStyle.Top, Height = 36 };
            _btnExitChart = new Button { Text = "退出折线图", Left = 8, Top = 6, Width = 100 };
            _btnRefresh = new Button { Text = "刷新", Left = 116, Top = 6, Width = 80 };
            _btnExitChart.Click += (s, e) => ExitRequested?.Invoke(this, EventArgs.Empty);
            _btnRefresh.Click += (s, e) => { if (_chartForm != null) _chartForm.RefreshData(); };
            header.Controls.AddRange(new Control[] { _btnExitChart, _btnRefresh });

            _chartHost = new Panel { Dock = DockStyle.Fill };

            // 单图查看面板
            _viewerPanel = new Panel { Dock = DockStyle.Fill, Visible = false };
            var viewerHeader = new Panel { Dock = DockStyle.Top, Height = 36 };
            _btnExitViewer = new Button { Text = "返回折线图", Left = 8, Top = 6, Width = 100 };
            _btnExitViewer.Click += (s, e) => HideViewer();
            viewerHeader.Controls.Add(_btnExitViewer);
            _viewerHost = new Panel { Dock = DockStyle.Fill };
            _viewerPanel.Controls.Add(_viewerHost);
            _viewerPanel.Controls.Add(viewerHeader);

            Controls.Add(_chartHost);
            Controls.Add(_viewerPanel);
            Controls.Add(header);
        }

        public void ShowChart()
        {
            if (_chartForm == null)
            {
                _chartForm = new ChartForm();
                _chartForm.TopLevel = false;
                _chartForm.FormBorderStyle = FormBorderStyle.None;
                _chartForm.Dock = DockStyle.Fill;
                _chartForm.SetLeftPanelFraction(0.3);
                _chartForm.ViewerRequested += ShowViewer;
            }

            if (_chartForm.Parent != _chartHost)
            {
                _chartHost.Controls.Clear();
                _chartHost.Controls.Add(_chartForm);
            }

            _viewerPanel.Visible = false;
            _chartHost.BringToFront();
            _chartForm.Show();
        }

        private void ShowViewer(string title, List<ChartPoint> points)
        {
            if (_viewerForm == null)
            {
                _viewerForm = new ChartViewerForm(title, points);
                _viewerForm.TopLevel = false;
                _viewerForm.FormBorderStyle = FormBorderStyle.None;
                _viewerForm.Dock = DockStyle.Fill;
            }
            else
            {
                _viewerForm.SetData(title, points);
            }

            if (_viewerForm.Parent != _viewerHost)
            {
                _viewerHost.Controls.Clear();
                _viewerHost.Controls.Add(_viewerForm);
            }

            _viewerForm.Show();
            _viewerPanel.Visible = true;
            _viewerPanel.BringToFront();
        }

        private void HideViewer()
        {
            if (_viewerForm != null) _viewerForm.Hide();
            _viewerPanel.Visible = false;
            _chartHost.BringToFront();
        }
    }
}
