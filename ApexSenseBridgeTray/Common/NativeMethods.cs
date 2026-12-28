using System;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

namespace ApexSenseBridgeTray.Common
{
    internal static class NativeMethods
    {
        public const uint PROCESS_QUERY_LIMITED_INFORMATION = 0x1000;

        [DllImport("user32.dll")]
        public static extern IntPtr GetForegroundWindow();

        [DllImport("user32.dll", SetLastError = true)]
        public static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint lpdwProcessId);

        [StructLayout(LayoutKind.Sequential)]
        internal struct WindowBounds
        {
            public int Left;
            public int Top;
            public int Right;
            public int Bottom;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct MonitorDetails
        {
            public int Size;
            public WindowBounds Monitor;
            public WindowBounds WorkArea;
            public uint Flags;
        }

        private const uint MONITOR_DEFAULTTONEAREST = 2;

        [DllImport("user32.dll")]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool GetWindowRect(IntPtr hWnd, out WindowBounds bounds);

        [DllImport("user32.dll")]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool IsZoomed(IntPtr hWnd);

        [DllImport("user32.dll")]
        private static extern IntPtr MonitorFromWindow(IntPtr hWnd, uint flags);

        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool GetMonitorInfoW(IntPtr monitor, ref MonitorDetails details);

        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        private static extern int GetClassNameW(IntPtr hWnd, StringBuilder name, int capacity);

        internal static bool IsFullScreenGameWindow(uint processId)
        {
            var window = GetForegroundWindow();
            uint owner;
            if (window == IntPtr.Zero || GetWindowThreadProcessId(window, out owner) == 0 || owner != processId || IsZoomed(window)) return false;
            var name = new StringBuilder(256);
            GetClassNameW(window, name, name.Capacity);
            WindowBounds bounds;
            var details = new MonitorDetails { Size = Marshal.SizeOf(typeof(MonitorDetails)) };
            return !IsBrowserWindow(name.ToString()) && GetWindowRect(window, out bounds) &&
                GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), ref details) &&
                Covers(bounds, details.Monitor);
        }

        internal static bool IsBrowserWindow(string className)
        {
            return className.StartsWith("Chrome_WidgetWin", StringComparison.Ordinal) ||
                className.StartsWith("Mozilla", StringComparison.Ordinal);
        }

        internal static bool Covers(WindowBounds window, WindowBounds monitor)
        {
            return window.Left <= monitor.Left && window.Top <= monitor.Top &&
                window.Right >= monitor.Right && window.Bottom >= monitor.Bottom;
        }

        [DllImport("user32.dll", SetLastError = true, CharSet = CharSet.Auto)]
        public static extern int GetWindowText(IntPtr hWnd, StringBuilder lpString, int nMaxCount);

        [DllImport("user32.dll", SetLastError = true, CharSet = CharSet.Auto)]
        public static extern int GetWindowTextLength(IntPtr hWnd);

        [DllImport("user32.dll")]
        public static extern bool IsWindow(IntPtr hWnd);

        [DllImport("user32.dll")]
        public static extern bool IsWindowVisible(IntPtr hWnd);

        [DllImport("user32.dll")]
        public static extern bool ShowWindow(IntPtr hWnd, int nCmdShow);

        [DllImport("user32.dll")]
        public static extern bool SetForegroundWindow(IntPtr hWnd);

        [DllImport("user32.dll")]
        public static extern bool BringWindowToTop(IntPtr hWnd);

        [DllImport("user32.dll")]
        public static extern IntPtr SetFocus(IntPtr hWnd);

        [DllImport("user32.dll")]
        public static extern bool AttachThreadInput(uint idAttach, uint idAttachTo, bool fAttach);

        [DllImport("user32.dll")]
        public static extern bool AllowSetForegroundWindow(uint dwProcessId);

        [DllImport("user32.dll")]
        public static extern void SwitchToThisWindow(IntPtr hWnd, bool fAltTab);

        [DllImport("user32.dll", SetLastError = true)]
        public static extern bool SetWindowPos(
            IntPtr hWnd, IntPtr hWndInsertAfter, int x, int y, int cx, int cy, uint flags);

        [DllImport("user32.dll")]
        private static extern int GetWindowLong(IntPtr hWnd, int nIndex);

        [DllImport("kernel32.dll")]
        public static extern uint GetCurrentThreadId();

        private static readonly IntPtr HwndTopmost = new IntPtr(-1);
        private static readonly IntPtr HwndNotTopmost = new IntPtr(-2);
        public const uint SWP_NOSIZE = 0x0001;
        public const uint SWP_NOMOVE = 0x0002;
        public const uint SWP_NOZORDER = 0x0004;
        public const uint SWP_NOACTIVATE = 0x0010;
        private const int GWL_EXSTYLE = -20;
        private const int WS_EX_TOPMOST = 0x00000008;

        public static bool IsWindowTopmost(IntPtr hWnd)
        {
            if (hWnd == IntPtr.Zero || !IsWindow(hWnd)) return false;
            return (GetWindowLong(hWnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        }

        public static void SetWindowTopmost(IntPtr hWnd, bool topmost)
        {
            if (hWnd == IntPtr.Zero || !IsWindow(hWnd)) return;
            SetWindowPos(
                hWnd,
                topmost ? HwndTopmost : HwndNotTopmost,
                0, 0, 0, 0,
                SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
        }

        // Force a window to the foreground even when the calling process is not
        // the current foreground owner. Used only for the invisible focus pulse
        // and for returning focus to the game; never minimizes or moves a window.
        public static bool ForceForegroundWindow(IntPtr hWnd)
        {
            if (hWnd == IntPtr.Zero || !IsWindow(hWnd)) return false;
            if (GetForegroundWindow() == hWnd) return true;

            AllowSetForegroundWindow(0xFFFFFFFF);
            IntPtr foreground = GetForegroundWindow();
            uint foregroundPid;
            uint foregroundThread = GetWindowThreadProcessId(foreground, out foregroundPid);
            uint currentThread = GetCurrentThreadId();
            bool attached = foreground != IntPtr.Zero &&
                            foregroundThread != 0 &&
                            foregroundThread != currentThread &&
                            AttachThreadInput(currentThread, foregroundThread, true);
            try
            {
                BringWindowToTop(hWnd);
                SetForegroundWindow(hWnd);
                SetFocus(hWnd);
                SwitchToThisWindow(hWnd, false);
            }
            finally
            {
                if (attached) AttachThreadInput(currentThread, foregroundThread, false);
            }
            Thread.Sleep(150);
            return GetForegroundWindow() == hWnd;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct RECT
        {
            public int Left;
            public int Top;
            public int Right;
            public int Bottom;
        }

        [DllImport("user32.dll")]
        public static extern bool GetWindowRect(IntPtr hWnd, out RECT lpRect);

        [DllImport("user32.dll")]
        public static extern bool GetClientRect(IntPtr hWnd, out RECT lpRect);

        [DllImport("user32.dll")]
        public static extern IntPtr SendMessage(IntPtr hWnd, uint msg, IntPtr wParam, IntPtr lParam);

        private const uint WM_SIZE = 0x0005;

        // Games can leave DualSense haptic audio bound to an older controller
        // instance after it is replaced. Sending a window-size minimize/restore
        // pair primes the game to reinitialize the haptic path without changing
        // the real window state or minimizing it. The Tray follows with an
        // invisible focus pulse (App.PulseGameFocus) for games that need a real
        // activation transition; synthetic activation messages are deliberately
        // not sent because they caused a visible flicker.
        public static bool RefreshGameWindowHaptics(IntPtr gameWindow)
        {
            if (gameWindow == IntPtr.Zero || !IsWindow(gameWindow) ||
                !IsWindowVisible(gameWindow)) {
                return false;
            }
            RECT rect;
            if (!GetClientRect(gameWindow, out rect)) return false;
            int width = Math.Max(1, rect.Right - rect.Left);
            int height = Math.Max(1, rect.Bottom - rect.Top);
            var restoredSize = new IntPtr(((height & 0xFFFF) << 16) | (width & 0xFFFF));

            SendMessage(gameWindow, WM_SIZE, new IntPtr(1), IntPtr.Zero);
            Thread.Sleep(350);
            SendMessage(gameWindow, WM_SIZE, IntPtr.Zero, restoredSize);
            Thread.Sleep(350);
            return IsWindow(gameWindow);
        }

        [DllImport("dwmapi.dll")]
        public static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int attrValue, int attrSize);

        public const int DWMWA_WINDOW_CORNER_PREFERENCE = 33;
        public const int DWMWCP_ROUND = 2;

        [DllImport("kernel32.dll", SetLastError = true)]
        public static extern IntPtr OpenProcess(uint processAccess, bool bInheritHandle, uint processId);

        [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Auto)]
        public static extern bool QueryFullProcessImageName(IntPtr hProcess, uint flags, StringBuilder lpExeName, ref uint lpdwSize);

        [DllImport("kernel32.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        public static extern bool CloseHandle(IntPtr hObject);

        [DllImport("psapi.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool EnumProcesses(
            [Out] uint[] processIds,
            uint bufferSize,
            out uint bytesReturned);

        public static uint[] GetProcessIds()
        {
            var capacity = 512;
            while (capacity <= 32768)
            {
                var processIds = new uint[capacity];
                uint bytesReturned;
                if (!EnumProcesses(
                    processIds,
                    (uint)(processIds.Length * sizeof(uint)),
                    out bytesReturned))
                {
                    return new uint[0];
                }

                int count = (int)(bytesReturned / sizeof(uint));
                if (count < processIds.Length)
                {
                    var result = new uint[count];
                    Array.Copy(processIds, result, count);
                    return result;
                }
                capacity *= 2;
            }
            return new uint[0];
        }

        [StructLayout(LayoutKind.Sequential)]
        internal struct ProcessMemoryCountersEx
        {
            public uint cb;
            public uint PageFaultCount;
            public UIntPtr PeakWorkingSetSize;
            public UIntPtr WorkingSetSize;
            public UIntPtr QuotaPeakPagedPoolUsage;
            public UIntPtr QuotaPagedPoolUsage;
            public UIntPtr QuotaPeakNonPagedPoolUsage;
            public UIntPtr QuotaNonPagedPoolUsage;
            public UIntPtr PagefileUsage;
            public UIntPtr PeakPagefileUsage;
            public UIntPtr PrivateUsage;
        }

        [StructLayout(LayoutKind.Sequential)]
        internal struct MemoryStatusEx
        {
            public uint dwLength;
            public uint dwMemoryLoad;
            public ulong ullTotalPhys;
            public ulong ullAvailPhys;
            public ulong ullTotalPageFile;
            public ulong ullAvailPageFile;
            public ulong ullTotalVirtual;
            public ulong ullAvailVirtual;
            public ulong ullAvailExtendedVirtual;
        }

        [StructLayout(LayoutKind.Sequential)]
        internal struct MemoryBasicInformation
        {
            public IntPtr BaseAddress;
            public IntPtr AllocationBase;
            public uint AllocationProtect;
            public UIntPtr RegionSize;
            public uint State;
            public uint Protect;
            public uint Type;
        }

        internal const uint MEM_FREE = 0x10000;

        [DllImport("kernel32.dll")]
        internal static extern IntPtr GetCurrentProcess();

        [DllImport("psapi.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        internal static extern bool GetProcessMemoryInfo(
            IntPtr process, out ProcessMemoryCountersEx counters, uint size);

        [DllImport("kernel32.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        internal static extern bool GlobalMemoryStatusEx(ref MemoryStatusEx buffer);

        [DllImport("kernel32.dll", SetLastError = true)]
        internal static extern UIntPtr VirtualQuery(
            IntPtr address, out MemoryBasicInformation buffer, UIntPtr length);

        public static string GetActiveProcessPath(IntPtr hwnd, out uint processId)
        {
            processId = 0;
            if (hwnd == IntPtr.Zero) return null;

            GetWindowThreadProcessId(hwnd, out processId);
            if (processId == 0) return null;

            return GetProcessPath(processId);
        }

        public static string GetProcessPath(uint processId)
        {
            if (processId == 0) return null;

            var hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, false, processId);
            if (hProcess == IntPtr.Zero) return null;

            try
            {
                var sb = new StringBuilder(32768);
                uint size = (uint)sb.Capacity;
                if (QueryFullProcessImageName(hProcess, 0, sb, ref size))
                {
                    return sb.ToString();
                }
            }
            finally
            {
                CloseHandle(hProcess);
            }
            return null;
        }

        public static string GetActiveWindowTitle(IntPtr hwnd)
        {
            if (hwnd == IntPtr.Zero) return string.Empty;
            int length = GetWindowTextLength(hwnd);
            if (length <= 0) return string.Empty;

            var sb = new StringBuilder(length + 1);
            GetWindowText(hwnd, sb, sb.Capacity);
            return sb.ToString();
        }
    }
}
