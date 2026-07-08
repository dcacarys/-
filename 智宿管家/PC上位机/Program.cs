using System;
using System.Windows.Forms;
using System.Runtime.InteropServices;
using ESP32EHC.UI;

namespace ESP32EHC
{
    internal static class Program
    {
        [DllImport("kernel32.dll")]
        private static extern IntPtr GetConsoleWindow();

        [DllImport("user32.dll")]
        private static extern bool ShowWindow(IntPtr hWnd, int nCmdShow);

        private const int SW_HIDE = 0;
        private const int SW_SHOW = 5;

        [STAThread]
        static void Main()
        {
            // Hide console window if the project is a Console application
            try
            {
                var consoleHandle = GetConsoleWindow();
                if (consoleHandle != IntPtr.Zero)
                {
                    ShowWindow(consoleHandle, SW_HIDE);
                }
            }
            catch
            {
                // ignore if P/Invoke fails
            }

            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new MainForm());
        }
    }
}
