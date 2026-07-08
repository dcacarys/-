using System;
using System.IO;
using System.Linq;
using System.Text;
using System.Windows.Forms;
using ESP32EHC.Utils;

namespace ESP32EHC.UI
{
    public class LogPanelControl : UserControl
    {
        private readonly ListBox _lbFolders;
        private readonly ListBox _lbFiles;
        private readonly TextBox _txtContent;
        private readonly Button _btnExit;
        private readonly Button _btnRefresh;
        private readonly Button _btnDelete;

        public event EventHandler ExitRequested;

        public LogPanelControl()
        {
            Dock = DockStyle.Fill;

            var logSplit = new SplitContainer { Dock = DockStyle.Fill, Orientation = Orientation.Vertical };
            var leftSplit = new SplitContainer { Dock = DockStyle.Fill, Orientation = Orientation.Horizontal, SplitterDistance = 200 };

            _lbFolders = new ListBox { Dock = DockStyle.Fill };
            _lbFiles = new ListBox { Dock = DockStyle.Fill };
            _lbFolders.SelectedIndexChanged += (s, e) => LoadFilesForSelectedFolder();
            _lbFiles.SelectedIndexChanged += (s, e) => ShowSelectedFile();

            leftSplit.Panel1.Controls.Add(_lbFolders);
            leftSplit.Panel2.Controls.Add(_lbFiles);

            _txtContent = new TextBox { Dock = DockStyle.Fill, Multiline = true, ScrollBars = ScrollBars.Both, ReadOnly = true, Font = new System.Drawing.Font("Consolas", 10) };

            var header = new Panel { Dock = DockStyle.Top, Height = 36 };
            _btnRefresh = new Button { Text = "刷新", Left = 8, Width = 80, Top = 6 };
            _btnDelete = new Button { Text = "删除", Left = 96, Width = 80, Top = 6 };
            _btnExit = new Button { Text = "退出日志", Left = 184, Width = 100, Top = 6 };
            _btnRefresh.Click += (s, e) => LoadFolders();
            _btnDelete.Click += (s, e) => { ClearSelectedFile(); LoadFilesForSelectedFolder(); };
            _btnExit.Click += (s, e) => ExitRequested?.Invoke(this, EventArgs.Empty);
            header.Controls.AddRange(new Control[] { _btnRefresh, _btnDelete, _btnExit });

            logSplit.Panel1.Controls.Add(leftSplit);
            logSplit.Panel2.Controls.Add(_txtContent);

            Controls.Add(logSplit);
            Controls.Add(header);
        }

        public void LoadFolders()
        {
            _lbFolders.Items.Clear();
            try
            {
                var logRoot = Logger.GetLogRoot();
                if (string.IsNullOrEmpty(logRoot) || !Directory.Exists(logRoot)) return;

                var dirs = Directory.EnumerateDirectories(logRoot).OrderByDescending(d => d).ToList();
                foreach (var d in dirs) _lbFolders.Items.Add(new LogItem { Path = d, Display = Path.GetFileName(d) });
                if (_lbFolders.Items.Count > 0) _lbFolders.SelectedIndex = 0;
            }
            catch { }
        }

        private void LoadFilesForSelectedFolder()
        {
            _lbFiles.Items.Clear();
            try
            {
                var sel = _lbFolders.SelectedItem as LogItem;
                if (sel == null) return;
                var files = Directory.EnumerateFiles(sel.Path, "*.txt", SearchOption.TopDirectoryOnly).OrderByDescending(f => f).ToList();
                foreach (var f in files) _lbFiles.Items.Add(new LogItem { Path = f, Display = Path.GetFileName(f) });
                if (_lbFiles.Items.Count > 0) _lbFiles.SelectedIndex = 0;
            }
            catch { }
        }

        private void ShowSelectedFile()
        {
            try
            {
                var sel = _lbFiles.SelectedItem as LogItem;
                if (sel == null) { _txtContent.Clear(); return; }
                _txtContent.Text = File.ReadAllText(sel.Path, Encoding.UTF8);
            }
            catch { }
        }

        private void ClearSelectedFile()
        {
            try
            {
                var sel = _lbFiles.SelectedItem as LogItem;
                if (sel == null) return;
                File.WriteAllText(sel.Path, string.Empty, Encoding.UTF8);
                ShowSelectedFile();
            }
            catch { }
        }

        private class LogItem
        {
            public string Path { get; set; }
            public string Display { get; set; }
            public override string ToString() { return Display; }
        }
    }
}
