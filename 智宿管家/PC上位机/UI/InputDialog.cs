using System;
using System.Drawing;
using System.Windows.Forms;

namespace ESP32EHC.UI
{
    public class InputDialog : Form
    {
        private TextBox _txtLabel;
        private TextBox _txtData;
        private Button _btnOk;
        private Button _btnCancel;

        public string LabelText => _txtLabel.Text;
        public string DataText => _txtData.Text;

        public InputDialog(string title, string label, string data)
        {
            InitializeComponent();
            this.Text = title;
            _txtLabel.Text = label ?? string.Empty;
            _txtData.Text = data ?? string.Empty;
        }

        private void InitializeComponent()
        {
            this.Size = new Size(420, 180);
            this.FormBorderStyle = FormBorderStyle.FixedDialog;
            this.StartPosition = FormStartPosition.CenterParent;
            this.MaximizeBox = false;
            this.MinimizeBox = false;

            var lbl1 = new Label { Left = 10, Top = 15, Width = 80, Text = "按钮名称" };
            var lbl2 = new Label { Left = 10, Top = 50, Width = 80, Text = "发送内容" };

            _txtLabel = new TextBox { Left = 100, Top = 12, Width = 290 };
            _txtData = new TextBox { Left = 100, Top = 47, Width = 290 };

            _btnOk = new Button { Text = "确定", Left = 220, Top = 85, Width = 80 };
            _btnCancel = new Button { Text = "取消", Left = 310, Top = 85, Width = 80 };

            _btnOk.Click += (s, e) => { this.DialogResult = DialogResult.OK; this.Close(); };
            _btnCancel.Click += (s, e) => { this.DialogResult = DialogResult.Cancel; this.Close(); };

            this.Controls.AddRange(new Control[] { lbl1, lbl2, _txtLabel, _txtData, _btnOk, _btnCancel });
        }
    }
}
