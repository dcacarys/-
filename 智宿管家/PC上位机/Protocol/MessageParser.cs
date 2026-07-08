using System;
using System.Collections.Generic;

namespace ESP32EHC.Protocol
{
    /// <summary>
    /// 简单帧解析器（示例协议：0x7E | len(1) | payload | crc(1)）
    /// 支持粘包/拆包
    /// 可配置为无帧头模式（len 在第0字节）
    /// 对于文本设备，增加基于分隔符（换行）回退解析能力
    /// </summary>
    public class MessageParser
    {
        private readonly List<byte> _buffer = new List<byte>();

        public bool UseHeader { get; set; } = true;
        public byte Header { get; set; } = 0x7E;

        /// <summary>
        /// If true, when no header is found the parser will try to split incoming data by newline (\n)
        /// and emit each line as a message. This helps with devices that send plain text lines.
        /// </summary>
        public bool FallbackToDelimiter { get; set; } = true;

        public event Action<byte[]> MessageParsed;
        public event Action<string> DebugLog;

        private void Log(string s)
        {
            try { DebugLog?.Invoke(s); } catch { }
        }

        public void AppendAndParse(byte[] incoming)
        {
            if (incoming == null || incoming.Length == 0) return;
            _buffer.AddRange(incoming);
            Log($"Append {incoming.Length} bytes, buffer={_buffer.Count} bytes");

            while (true)
            {
                if (_buffer.Count == 0) break;

                if (UseHeader)
                {
                    int headIndex = _buffer.IndexOf(Header);
                    if (headIndex < 0)
                    {
                        // 没有找到帧头
                        if (FallbackToDelimiter)
                        {
                            int nl = _buffer.IndexOf((byte)'\n');
                            if (nl >= 0)
                            {
                                // 提取到换行的内容（去掉可能的回车）
                                int payloadLen = nl;
                                if (payloadLen > 0 && _buffer[payloadLen - 1] == (byte)'\r') payloadLen -= 1;
                                var payload = _buffer.GetRange(0, payloadLen).ToArray();
                                // 移除已处理的行（包括 \n, 以及可能的 \r）
                                int removeCount = nl + 1;
                                _buffer.RemoveRange(0, removeCount);
                                Log($"Fallback: parsed line len={payload.Length}");
                                MessageParsed?.Invoke(payload);
                                continue; // 继续循环，可能还有完整帧或多行
                            }
                            else
                            {
                                // 等待更多数据，不清空缓冲
                                Log("No header and no newline found, waiting for more data");
                                break;
                            }
                        }

                        Log("No header found in buffer, clearing buffer");
                        _buffer.Clear();
                        break;
                    }

                    if (headIndex > 0)
                    {
                        Log($"Discarding {headIndex} bytes before header");
                        _buffer.RemoveRange(0, headIndex);
                    }

                    if (_buffer.Count < 3) break; // 需至少 head + len + crc

                    int len = _buffer[1];
                    int total = 1 + 1 + len + 1;
                    if (_buffer.Count < total)
                    {
                        Log($"Waiting for more data: need {total}, have {_buffer.Count}");
                        break; // 等待更多数据
                    }

                    var frame = _buffer.GetRange(0, total).ToArray();
                    _buffer.RemoveRange(0, total);

                    byte crc = frame[total - 1];
                    byte calc = 0;
                    for (int i = 2; i < 2 + len; i++) calc += frame[i];

                    if (crc == calc)
                    {
                        var payload = new byte[len];
                        Array.Copy(frame, 2, payload, 0, len);
                        Log($"Parsed frame len={len} crc=0x{crc:X2} OK");
                        MessageParsed?.Invoke(payload);
                    }
                    else
                    {
                        Log($"CRC mismatch: expected=0x{crc:X2} calc=0x{calc:X2}");
                        // CRC 错误，继续循环以尝试同步到下一个头
                    }
                }
                else
                {
                    // 无帧头模式：len 在第0字节
                    if (_buffer.Count < 2) break; // 需至少 len + crc
                    int len = _buffer[0];
                    int total = 1 + len + 1; // len + payload + crc
                    if (_buffer.Count < total)
                    {
                        Log($"(NoHeader) Waiting for more data: need {total}, have {_buffer.Count}");
                        break;
                    }

                    var frame = _buffer.GetRange(0, total).ToArray();
                    _buffer.RemoveRange(0, total);

                    byte crc = frame[total - 1];
                    byte calc = 0;
                    for (int i = 1; i < 1 + len; i++) calc += frame[i];

                    if (crc == calc)
                    {
                        var payload = new byte[len];
                        Array.Copy(frame, 1, payload, 0, len);
                        Log($"Parsed (NoHeader) frame len={len} crc=0x{crc:X2} OK");
                        MessageParsed?.Invoke(payload);
                    }
                    else
                    {
                        Log($"(NoHeader) CRC mismatch: expected=0x{crc:X2} calc=0x{calc:X2}");
                    }
                }
            }

            Log($"Parse loop end, buffer={_buffer.Count} bytes remaining");
        }

        /// <summary>
        /// Clear internal buffer and drop any pending partial data.
        /// </summary>
        public void ClearBuffer()
        {
            _buffer.Clear();
            Log("Buffer cleared by ClearBuffer()");
        }
    }
}
