using System;
using System.IO;
using System.Text;

namespace ESP32EHC.Utils
{
    public static class Logger
    {
        private static readonly object _lock = new object();
        private static string _baseDir;
        private static string _lastWrittenLine;
        private static string _lastWrittenDate; // yyyy-MM-dd

        static Logger()
        {
            try
            {
                // 从程序目录向上查找 readme.txt
                string dir = AppDomain.CurrentDomain.BaseDirectory;
                string found = null;
                for (int i = 0; i < 10 && !string.IsNullOrEmpty(dir); i++)
                {
                    var candidate = Path.Combine(dir, "readme.txt");
                    if (File.Exists(candidate))
                    {
                        found = dir;
                        break;
                    }
                    var parent = Directory.GetParent(dir);
                    dir = parent?.FullName;
                }

                if (!string.IsNullOrEmpty(found))
                {
                    _baseDir = Path.Combine(found, "log");
                }
                else
                {
                    // 兜底路径
                    var fallback = Path.Combine("D:", "AAA重要文件", "1_C#_Prj", "ESP32_V1.0", "ESP32上位机", "log");
                    _baseDir = fallback;
                }

                if (!Directory.Exists(_baseDir)) Directory.CreateDirectory(_baseDir);
            }
            catch
            {
                _baseDir = null;
            }
        }

        public static string GetLogRoot()
        {
            return _baseDir;
        }

        public static void LogMessage(string message)
        {
            if (string.IsNullOrEmpty(message)) return;
            if (string.IsNullOrEmpty(_baseDir)) return;

            LogMessage(message, null);
        }

        public static void LogMessage(string message, DateTime? timestamp)
        {
            if (string.IsNullOrEmpty(message)) return;
            if (string.IsNullOrEmpty(_baseDir)) return;

            try
            {
                var now = timestamp ?? DateTime.Now;
                var date = now.ToString("yyyy-MM-dd");
                var monthDir = Path.Combine(_baseDir, now.ToString("yyyy-MM"));
                var single = message.Replace("\r", " ").Replace("\n", " ").Trim();

                lock (_lock)
                {
                    // 日期变化时重置缓存
                    if (_lastWrittenDate != date)
                    {
                        _lastWrittenDate = date;
                        _lastWrittenLine = null;
                    }

                    // 与上一条相同则跳过
                    if (string.Equals(_lastWrittenLine, single, StringComparison.Ordinal))
                    {
                        return;
                    }

                    if (!Directory.Exists(monthDir)) Directory.CreateDirectory(monthDir);
                    var filePath = Path.Combine(monthDir, date + ".txt");
                    var line = $"[{now:HH:mm:ss}] {single}{Environment.NewLine}";

                    // 添加时间前缀
                    File.AppendAllText(filePath, line, Encoding.UTF8);

                    _lastWrittenLine = single;
                }
            }
            catch
            {
                // 忽略日志异常
            }
        }
    }
}
