using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;

namespace ApexSenseBridgeTray.Services
{
    // Resolves the game's executable name (for example "vodka.exe") so custom
    // trigger effects can be stored per game and the correct game profile can be
    // handed to the bridge.
    internal static class TriggerGameDetector
    {
        [StructLayout(LayoutKind.Sequential)]
        private struct RECT
        {
            public int Left;
            public int Top;
            public int Right;
            public int Bottom;
        }

        [DllImport("user32.dll")]
        private static extern IntPtr GetForegroundWindow();

        [DllImport("user32.dll")]
        private static extern uint GetWindowThreadProcessId(IntPtr window, out uint processId);

        [DllImport("user32.dll")]
        private static extern bool IsWindowVisible(IntPtr window);

        [DllImport("user32.dll")]
        private static extern bool GetWindowRect(IntPtr window, out RECT rect);

        private static readonly HashSet<string> IgnoredProcesses = new HashSet<string>(
            new[]
            {
                "ApexSenseBridgeTray.exe", "ApexSenseBridge.exe", "ApexSenseBridgeDock.exe",
                "ApexSenseBridgeRGB.exe", "ApexSenseBridgeRecovery.exe", "explorer.exe",
                "ApplicationFrameHost.exe", "ShellExperienceHost.exe", "SearchHost.exe",
                "StartMenuExperienceHost.exe", "TextInputHost.exe", "LockApp.exe",
                "SystemSettings.exe", "Taskmgr.exe", "dwm.exe", "csrss.exe", "winlogon.exe"
            }, StringComparer.OrdinalIgnoreCase);

        public static string NormalizeProcessName(string value)
        {
            if (string.IsNullOrWhiteSpace(value)) return string.Empty;
            var trimmed = value.Trim();
            try
            {
                var fileName = Path.GetFileName(trimmed);
                if (!string.IsNullOrWhiteSpace(fileName)) trimmed = fileName;
            }
            catch { }
            if (!trimmed.EndsWith(".exe", StringComparison.OrdinalIgnoreCase)) trimmed += ".exe";
            return trimmed;
        }

        public static bool IsIgnored(string processName)
        {
            var normalized = NormalizeProcessName(processName);
            return string.IsNullOrEmpty(normalized) || IgnoredProcesses.Contains(normalized);
        }

        private static string NameForProcessId(uint processId)
        {
            if (processId == 0) return null;
            try
            {
                using (var process = Process.GetProcessById((int)processId))
                {
                    var name = NormalizeProcessName(process.ProcessName);
                    return IsIgnored(name) ? null : name;
                }
            }
            catch
            {
                return null;
            }
        }

        public static string GetForegroundProcessName()
        {
            try
            {
                var window = GetForegroundWindow();
                if (window == IntPtr.Zero) return null;
                uint processId;
                GetWindowThreadProcessId(window, out processId);
                return NameForProcessId(processId);
            }
            catch
            {
                return null;
            }
        }

        public static string DetectKnownGameProcess(ProcessMonitorService monitorService)
        {
            if (monitorService == null) return null;
            try
            {
                IntPtr window;
                string title;
                if (!monitorService.TryGetRunningGameWindow(out window, out title)) return null;
                if (window == IntPtr.Zero) return null;
                uint processId;
                GetWindowThreadProcessId(window, out processId);
                return NameForProcessId(processId);
            }
            catch
            {
                return null;
            }
        }

        public static string DetectLargestWindowProcess()
        {
            string best = null;
            long bestArea = 0;
            Process[] processes;
            try { processes = Process.GetProcesses(); }
            catch { return null; }
            foreach (var process in processes)
            {
                try
                {
                    var handle = process.MainWindowHandle;
                    if (handle == IntPtr.Zero || !IsWindowVisible(handle)) continue;
                    var name = NormalizeProcessName(process.ProcessName);
                    if (IsIgnored(name)) continue;
                    RECT rect;
                    if (!GetWindowRect(handle, out rect)) continue;
                    long width = rect.Right - rect.Left;
                    long height = rect.Bottom - rect.Top;
                    if (width < 320 || height < 240) continue;
                    var area = width * height;
                    if (area <= bestArea) continue;
                    bestArea = area;
                    best = name;
                }
                catch { }
                finally
                {
                    try { process.Dispose(); } catch { }
                }
            }
            return best;
        }
    }
}
