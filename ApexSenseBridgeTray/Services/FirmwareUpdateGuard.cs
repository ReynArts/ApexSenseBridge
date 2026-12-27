using ApexSenseBridgeTray.Common;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Threading;

namespace ApexSenseBridgeTray.Services
{
    internal sealed class FirmwareUpdateGuard : IDisposable
    {
        internal const int CheckMilliseconds = 1000;
        internal static readonly TimeSpan ReleaseDelay = TimeSpan.FromSeconds(30);

        private static readonly HashSet<string> ToolNames = new HashSet<string>(StringComparer.OrdinalIgnoreCase)
        {
            "FirmwareConsole", "BurnTool", "hid_boot_command"
        };

        private readonly Func<uint[]> processIds;
        private readonly Func<uint, string> processName;
        private readonly Func<TimeSpan> clock;
        private readonly Action started;
        private readonly Action ended;
        private readonly Dictionary<uint, bool> known = new Dictionary<uint, bool>();
        private readonly object gate = new object();
        private readonly Timer timer;
        private TimeSpan lastSeen;
        private bool running;
        private bool disposed;

        public FirmwareUpdateGuard(Action started, Action ended)
            : this(NativeMethods.GetProcessIds, ReadProcessName, Uptime(), started, ended)
        {
            lock (gate) timer.Change(0, Timeout.Infinite);
        }

        internal FirmwareUpdateGuard(Func<uint[]> processIds, Func<uint, string> processName, Func<TimeSpan> clock,
            Action started, Action ended)
        {
            this.processIds = processIds;
            this.processName = processName;
            this.clock = clock;
            this.started = started;
            this.ended = ended;
            timer = new Timer(OnTimer, null, Timeout.Infinite, Timeout.Infinite);
        }

        internal static bool IsFirmwareTool(string name)
        {
            return name != null && ToolNames.Contains(name);
        }

        internal void Check()
        {
            var current = processIds();
            if (current == null || current.Length == 0) return;

            bool toolRunning = false;
            var alive = new HashSet<uint>(current);
            foreach (var id in alive)
            {
                bool isTool;
                if (!known.TryGetValue(id, out isTool))
                {
                    isTool = id != 0 && IsFirmwareTool(processName(id));
                    known[id] = isTool;
                }
                toolRunning |= isTool;
            }
            foreach (var id in new List<uint>(known.Keys))
                if (!alive.Contains(id)) known.Remove(id);

            var now = clock();
            if (toolRunning)
            {
                lastSeen = now;
                if (running) return;
                running = true;
                started();
            }
            else if (running && now - lastSeen >= ReleaseDelay)
            {
                running = false;
                ended();
            }
        }

        public void Dispose()
        {
            lock (gate)
            {
                disposed = true;
                timer.Dispose();
            }
        }

        private static Func<TimeSpan> Uptime()
        {
            var watch = Stopwatch.StartNew();
            return () => watch.Elapsed;
        }

        private static string ReadProcessName(uint id)
        {
            try
            {
                var path = NativeMethods.GetProcessPath(id);
                if (!string.IsNullOrEmpty(path)) return Path.GetFileNameWithoutExtension(path);
                using (var process = Process.GetProcessById((int)id)) return process.ProcessName;
            }
            catch
            {
                return null;
            }
        }

        private void OnTimer(object state)
        {
            lock (gate) if (disposed) return;
            try
            {
                Check();
            }
            catch (Exception ex)
            {
                AppLog.WriteLine("tray_crash.log", "[FirmwareUpdateGuard] " + ex);
            }
            lock (gate)
            {
                if (!disposed) timer.Change(CheckMilliseconds, Timeout.Infinite);
            }
        }
    }
}
