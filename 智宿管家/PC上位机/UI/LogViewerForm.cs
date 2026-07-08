using System;
using System.IO;
using System.Linq;
using System.Text;
using System.Windows.Forms;
using ESP32EHC.Utils;

namespace ESP32EHC.UI
{
    public class LogViewerForm : Form
    {
        private ListBox _lbFolders; // month folders
        private ListBox _lbFiles;   // files inside selected folder
        private TextBox _txtContent;
        private Button _btnRefresh;
        private Button _btnClearFile;
        private Button _btnClearAll;
        private SplitContainer _mainSplit;
        private SplitContainer _rightSplit;

        // helper class to keep display name and real path
        private class LogItem
        {
            public string Path { get; set; }
            public string Display { get; set; }
            public override string ToString() { return Display; }
        }

        public LogViewerForm()
        {
            InitializeComponent();
            LoadFolders();
        }

        private void InitializeComponent()
        {
            this.Text = "日志查看器";
            this.Size = new System.Drawing.Size(1000, 600);

            _mainSplit = new SplitContainer() { Dock = DockStyle.Fill, Orientation = Orientation.Vertical };
            // left: folders
            _lbFolders = new ListBox() { Dock = DockStyle.Fill };
            _lbFolders.SelectedIndexChanged += (s, e) => OnFolderSelected();

            // right: split into files (left) and content (right)
            _rightSplit = new SplitContainer() { Dock = DockStyle.Fill, Orientation = Orientation.Vertical };
            _lbFiles = new ListBox() { Dock = DockStyle.Fill };
            _lbFiles.SelectedIndexChanged += (s, e) => ShowSelectedFile();

            var rightPanelTop = new Panel() { Dock = DockStyle.Top, Height = 36 };
            _btnRefresh = new Button() { Text = "刷新", Left = 8, Width = 80, Top = 6 };
            _btnRefresh.Click += (s, e) => { LoadFolders(); LoadFilesForSelectedFolder(); };
            _btnClearFile = new Button() { Text = "清空选中日志", Left = 96, Width = 120, Top = 6 };
            _btnClearFile.Click += (s, e) => { ClearSelectedFile(); LoadFilesForSelectedFolder(); };
            _btnClearAll = new Button() { Text = "清空当月日志", Left = 224, Width = 120, Top = 6 };
            _btnClearAll.Click += (s, e) => { ClearAllInMonth(); LoadFilesForSelectedFolder(); };

            rightPanelTop.Controls.AddRange(new Control[] { _btnRefresh, _btnClearFile, _btnClearAll });

            _txtContent = new TextBox() { Dock = DockStyle.Fill, Multiline = true, ScrollBars = ScrollBars.Both, ReadOnly = true, Font = new System.Drawing.Font("Consolas", 10) };

            _rightSplit.Panel1.Controls.Add(_lbFiles);
            _rightSplit.Panel2.Controls.Add(_txtContent);
            _rightSplit.Panel2.Controls.Add(rightPanelTop);

            _mainSplit.Panel1.Controls.Add(_lbFolders);
            _mainSplit.Panel2.Controls.Add(_rightSplit);

            this.Controls.Add(_mainSplit);
        }

        private void LoadFolders()
        {
            _lbFolders.Items.Clear();
            try
            {
                var logRoot = Logger.GetLogRoot();
                if (string.IsNullOrEmpty(logRoot) || !Directory.Exists(logRoot)) return;

                var dirs = Directory.EnumerateDirectories(logRoot)
                    .OrderByDescending(d => d)
                    .ToList();

                foreach (var d in dirs)
                {
                    var item = new LogItem { Path = d, Display = System.IO.Path.GetFileName(d) };
                    _lbFolders.Items.Add(item);
                }

                if (_lbFolders.Items.Count > 0) _lbFolders.SelectedIndex = 0;
            }
            catch { }
        }

        private void OnFolderSelected()
        {
            LoadFilesForSelectedFolder();
        }

        private void LoadFilesForSelectedFolder()
        {
            _lbFiles.Items.Clear();
            try
            {
                var sel = _lbFolders.SelectedItem as LogItem;
                if (sel == null) return;
                var folder = sel.Path;

                var files = Directory.EnumerateFiles(folder, "*.txt", SearchOption.TopDirectoryOnly)
                    .OrderByDescending(f => f)
                    .ToList();

                foreach (var f in files)
                {
                    var item = new LogItem { Path = f, Display = System.IO.Path.GetFileName(f) };
                    _lbFiles.Items.Add(item);
                }

                if (_lbFiles.Items.Count > 0) _lbFiles.SelectedIndex = 0;
            }
            catch { }
        }

        private void ShowSelectedFile()
        {
            try
            {
                var sel = _lbFiles.SelectedItem as LogItem;
                if (sel == null)
                {
                    _txtContent.Clear();
                    return;
                }
                var path = sel.Path;
                _txtContent.Text = File.ReadAllText(path, Encoding.UTF8);
            }
            catch (Exception ex)
            {
                MessageBox.Show("读取文件失败: " + ex.Message);
            }
        }

        private void ClearSelectedFile()
        {
            try
            {
                var sel = _lbFiles.SelectedItem as LogItem;
                if (sel == null) return;
                var path = sel.Path;
                File.WriteAllText(path, string.Empty, Encoding.UTF8);
                ShowSelectedFile();
            }
            catch (Exception ex)
            {
                MessageBox.Show("清空文件失败: " + ex.Message);
            }
        }

        private void ClearAllInMonth()
        {
            try
            {
                var sel = _lbFolders.SelectedItem as LogItem;
                if (sel == null) return;
                var folder = sel.Path;
                var files = Directory.GetFiles(folder, "*.txt");
                foreach (var f in files) File.WriteAllText(f, string.Empty, Encoding.UTF8);
                LoadFilesForSelectedFolder();
            }
            catch (Exception ex)
            {
                MessageBox.Show("清空当月日志失败: " + ex.Message);
            }
        }
    }
}
