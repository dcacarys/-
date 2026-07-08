using System;

namespace ESP32EHC.Protocol
{
    /// <summary>
    /// 与解析器对应的帧构造：0x7E | len | payload | crc
    /// </summary>
    public static class MessageEncoder
    {
        public static byte[] EncodeFrame(byte[] payload)
        {
            if (payload == null) payload = new byte[0];
            int len = payload.Length;
            var frame = new byte[1 + 1 + len + 1];
            frame[0] = 0x7E;
            frame[1] = (byte)len;
            if (len > 0) Array.Copy(payload, 0, frame, 2, len);
            byte crc = 0;
            for (int i = 0; i < len; i++) crc += payload[i];
            frame[frame.Length - 1] = crc;
            return frame;
        }
    }
}
