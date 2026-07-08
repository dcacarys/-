using System;
using System.Text;

namespace ESP32EHC.Utils
{
    public static class EncodingHelper
    {
        public static string BytesToString(byte[] bytes, string encodingName)
        {
            if (bytes == null) return string.Empty;
            try
            {
                var enc = GetEncodingByName(encodingName);
                return enc.GetString(bytes);
            }
            catch
            {
                return BitConverter.ToString(bytes).Replace("-", " ");
            }
        }

        public static Encoding GetEncodingByName(string name)
        {
            if (string.IsNullOrWhiteSpace(name)) return Encoding.UTF8;
            name = name.Trim().ToUpperInvariant();
            if (name == "UTF-8" || name == "UTF8") return Encoding.UTF8;
            if (name == "ASCII") return Encoding.ASCII;
            if (name == "GBK" || name == "GB2312")
            {
                // Windows 常用 code page 936 表示 GBK
                return Encoding.GetEncoding(936);
            }

            try
            {
                return Encoding.GetEncoding(name);
            }
            catch
            {
                return Encoding.UTF8;
            }
        }
    }
}
