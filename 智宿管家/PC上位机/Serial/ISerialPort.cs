using System;

namespace ESP32EHC.Serial
{
    /// <summary>
    /// 串口抽象，便于替换真实串口或模拟实现用于单元测试
    /// </summary>
    public interface ISerialPort
    {
        bool IsOpen { get; }
        void Open(string portName, int baudRate);
        void Close();
        void SendBytes(byte[] data);
        void SendText(string text, string encodingName);
        event Action<byte[]> DataReceived;
    }
}
