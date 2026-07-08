using System;
using System.IO.Ports;
using System.Text;
using ESP32EHC.Utils;
using ESP32EHC.Protocol;

namespace ESP32EHC.Serial
{
    public class SerialPortManager : ISerialPort
    {
        private SerialPort _port;

        public bool IsOpen => _port != null && _port.IsOpen;

        public event Action<byte[]> DataReceived;

        public void Open(string portName, int baudRate)
        {
            if (IsOpen) Close();

            _port = new SerialPort(portName, baudRate, Parity.None, 8, StopBits.One)
            {
                Handshake = Handshake.None,
                Encoding = Encoding.Default
            };
            _port.DataReceived += OnPortDataReceived;
            _port.Open();
        }

        public void Close()
        {
            if (_port == null) return;
            try
            {
                _port.DataReceived -= OnPortDataReceived;
                if (_port.IsOpen) _port.Close();
                _port.Dispose();
            }
            finally
            {
                _port = null;
            }
        }

        public void SendBytes(byte[] data)
        {
            if (!IsOpen) throw new InvalidOperationException("串口未打开");
            _port.Write(data, 0, data.Length);
        }

        public void SendText(string text, string encodingName)
        {
            var enc = EncodingHelper.GetEncodingByName(encodingName);
            var payload = enc.GetBytes(text);
            SendBytes(MessageEncoder.EncodeFrame(payload));
        }

        private void OnPortDataReceived(object sender, SerialDataReceivedEventArgs e)
        {
            try
            {
                int count = _port.BytesToRead;
                if (count <= 0) return;
                var buffer = new byte[count];
                int read = _port.Read(buffer, 0, count);
                if (read > 0)
                {
                    DataReceived?.Invoke(buffer);
                }
            }
            catch
            {
                // 可在此处记录日志
            }
        }
    }
}
