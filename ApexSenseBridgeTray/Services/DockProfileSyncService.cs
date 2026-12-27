using ApexSenseBridge.Common;
using ApexSenseBridgeTray.Common;
using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Text;
using System.Threading;

namespace ApexSenseBridgeTray.Services
{
    // Supervises the hidden ApexSenseBridgeDock helper that
    // mirrors the active onboard Apex profile (1..4) onto the Flydigi Charging
    // Dock 2 Pro as one large LED digit while no bridge session is running. The
    // helper pauses itself while a bridge engine owns the controller; the engine
    // updates the digit during a session when --dock-profile-sync is passed.
    internal sealed class DockProfileSyncService : IDisposable
    {
        internal static string PauseFilePath
        {
            get
            {
                return Path.Combine(DockPaths.DataDirectory,
                                    "dock_profile_sync.pause");
            }
        }

        // ControllerDetectionService asks the helper to release the controller
        // before running an identity probe; the helper notices this file within
        // one polling slice and closes its HID handles without redrawing the dock.
        internal static void PauseForProbe()
        {
            try
            {
                Directory.CreateDirectory(DockPaths.DataDirectory);
                File.WriteAllText(PauseFilePath, "pause");
            }
            catch { }
        }

        internal static void ResumeAfterProbe()
        {
            try
            {
                if (File.Exists(PauseFilePath)) File.Delete(PauseFilePath);
            }
            catch { }
        }

        // The preset editor pauses the helper for as long as it is open, so
        // saving presets and previewing arbitrary presets on the dock cannot
        // race with the active profile's own upload. This is a separate file
        // from the short probe pause above: Tray identity probes delete only
        // their own pause file and must not resume the helper mid-edit.
        internal static void PauseForEditor()
        {
            try
            {
                Directory.CreateDirectory(DockPaths.DataDirectory);
                try
                {
                    var preview = DockPaths.DockEditorPreviewPath;
                    if (File.Exists(preview)) File.Delete(preview);
                }
                catch { }
                File.WriteAllText(DockPaths.DockEditorPausePath, "pause");
            }
            catch { }
        }

        internal static void ResumeAfterEditor()
        {
            try
            {
                var path = DockPaths.DockEditorPausePath;
                if (File.Exists(path)) File.Delete(path);
            }
            catch { }
        }

        // Called after the "Show on dock" engine command succeeded. The helper
        // and bridge engine consume this receipt when the editor closes: if the
        // previewed preset is still the active profile's preset and its content
        // is unchanged, the dock is already showing the right thing and must not
        // be re-uploaded (that would visibly restart an animation).
        internal static void RecordEditorPreview(int presetNumber)
        {
            if (presetNumber < 1) return;
            try
            {
                Directory.CreateDirectory(DockPaths.DataDirectory);
                string signature;
                try
                {
                    signature = ComputeDockPresetContentSignature(
                        File.ReadAllBytes(DockPaths.DockPresetsPath));
                }
                catch
                {
                    signature = "defaults";
                }
                var text = "preset=" +
                           presetNumber.ToString(CultureInfo.InvariantCulture) +
                           "\nsignature=" + signature +
                           "\nwritten=" +
                           DateTimeOffset.UtcNow.ToUnixTimeSeconds().ToString(
                               CultureInfo.InvariantCulture) + "\n";
                File.WriteAllText(DockPaths.DockEditorPreviewPath, text,
                    new UTF8Encoding(false));
            }
            catch { }
        }

        // Must match dockPresetsContentSignature() in src/flydigi/DockPresets.cpp:
        // 64-bit FNV-1a over the shared dock_presets.bin bytes, lowercase hex.
        internal static string ComputeDockPresetContentSignature(byte[] bytes)
        {
            unchecked
            {
                ulong hash = 14695981039346656037UL;
                if (bytes != null)
                {
                    for (int i = 0; i < bytes.Length; i++)
                    {
                        hash ^= bytes[i];
                        hash *= 1099511628211UL;
                    }
                }
                return hash.ToString("x16", CultureInfo.InvariantCulture);
            }
        }

        private readonly object sync = new object();
        private readonly string stopFile = Path.Combine(
            DockPaths.DataDirectory, "dock_profile_sync.stop");
        private readonly Timer restartTimer;
        private Process process;
        private bool enabled;
        private bool stopping;
        private bool loggedStartFailure;
        private bool disposed;
        private bool bridgeSuspended;
        private bool firmwareSuspended;

        public DockProfileSyncService()
        {
            restartTimer = new Timer(_ => EnsureRunning(), null,
                                     Timeout.Infinite, Timeout.Infinite);
        }

        public void Apply(bool value)
        {
            lock (sync)
            {
                if (disposed) return;
                enabled = value;
                loggedStartFailure = false;
                if (enabled)
                {
                    if (!bridgeSuspended && !firmwareSuspended)
                    {
                        StartLocked();
                        restartTimer.Change(3000, 5000);
                    }
                }
                else
                {
                    restartTimer.Change(Timeout.Infinite, Timeout.Infinite);
                    StopLocked();
                }
            }
        }

        private void EnsureRunning()
        {
            lock (sync)
            {
                if (disposed || !enabled || stopping || bridgeSuspended || firmwareSuspended) return;
                if (process != null && !process.HasExited) return;
                DisposeProcessLocked();
                StartLocked();
            }
        }

        private void StartLocked()
        {
            if (bridgeSuspended || firmwareSuspended) return;
            if (process != null && !process.HasExited) return;
            DisposeProcessLocked();
            try
            {
                var engine = InstallLocator.ResolveHelper("ApexSenseBridgeDock.exe");
                if (string.IsNullOrWhiteSpace(engine) || !File.Exists(engine)) return;
                Directory.CreateDirectory(DockPaths.DataDirectory);
                try { if (File.Exists(stopFile)) File.Delete(stopFile); } catch { }
                try { if (File.Exists(PauseFilePath)) File.Delete(PauseFilePath); } catch { }
                try
                {
                    var editorPause = DockPaths.DockEditorPausePath;
                    if (File.Exists(editorPause)) File.Delete(editorPause);
                }
                catch { }
                var arguments = "dock-profile-sync --owner-pid " +
                                Process.GetCurrentProcess().Id +
                                " --stop-file \"" + stopFile + "\"";
                var startInfo = new ProcessStartInfo(engine, arguments)
                {
                    UseShellExecute = false,
                    CreateNoWindow = true,
                    WindowStyle = ProcessWindowStyle.Hidden,
                    WorkingDirectory = Path.GetDirectoryName(engine)
                };
                process = Process.Start(startInfo);
                if (process != null)
                {
                    loggedStartFailure = false;
                    AppLog.WriteLine("tray_detection.log",
                        "[DockProfileSync] Helper started for the charging dock.");
                }
            }
            catch (Exception ex)
            {
                if (!loggedStartFailure)
                {
                    loggedStartFailure = true;
                    try
                    {
                        AppLog.WriteLine("tray_detection.log",
                            "[DockProfileSync] Could not start the dock sync helper: " +
                            ex.Message);
                    }
                    catch { }
                }
            }
        }

        private void StopLocked()
        {
            if (stopping) return;
            stopping = true;
            try
            {
                if (process == null || process.HasExited)
                {
                    DisposeProcessLocked();
                    return;
                }
                try
                {
                    Directory.CreateDirectory(DockPaths.DataDirectory);
                    File.WriteAllText(stopFile, "stop");
                }
                catch { }
                if (!process.WaitForExit(2000))
                {
                    try { process.Kill(); } catch { }
                    try { process.WaitForExit(1000); } catch { }
                }
                DisposeProcessLocked();
                try { if (File.Exists(stopFile)) File.Delete(stopFile); } catch { }
                try { if (File.Exists(PauseFilePath)) File.Delete(PauseFilePath); } catch { }
                try
                {
                    var editorPause = DockPaths.DockEditorPausePath;
                    if (File.Exists(editorPause)) File.Delete(editorPause);
                }
                catch { }
                AppLog.WriteLine("tray_detection.log",
                    "[DockProfileSync] Helper stopped.");
            }
            finally
            {
                stopping = false;
            }
        }

        private void DisposeProcessLocked()
        {
            if (process == null) return;
            try { process.Dispose(); } catch { }
            process = null;
        }

        // The bridge engine updates the charging dock itself while it runs, so
        // the standalone dock helper is redundant (and only paused) during a
        // session. Stop it on bridge start and start it again when the session
        // ends; this keeps the process count at Tray + bridge + HID watchdog.
        public void SuspendForBridge()
        {
            lock (sync)
            {
                if (disposed || bridgeSuspended) return;
                bridgeSuspended = true;
                restartTimer.Change(Timeout.Infinite, Timeout.Infinite);
                StopLocked();
                try
                {
                    AppLog.WriteLine("tray_detection.log",
                        "[DockProfileSync] Helper stopped while bridge is active.");
                }
                catch { }
            }
        }

        public void ResumeAfterBridge()
        {
            lock (sync)
            {
                if (disposed || !bridgeSuspended) return;
                bridgeSuspended = false;
                if (!enabled || firmwareSuspended) return;
                try
                {
                    StartLocked();
                    restartTimer.Change(3000, 5000);
                    AppLog.WriteLine("tray_detection.log",
                        "[DockProfileSync] Resumed after bridge.");
                }
                catch { }
            }
        }

        public void SuspendForFirmwareUpdate()
        {
            lock (sync)
            {
                if (disposed || firmwareSuspended) return;
                firmwareSuspended = true;
                restartTimer.Change(Timeout.Infinite, Timeout.Infinite);
                try
                {
                    StopLocked();
                    AppLog.WriteLine("tray_detection.log",
                        "[FirmwareMode] Dock profile helper stopped.");
                }
                catch (Exception ex)
                {
                    try { AppLog.WriteLine("tray_detection.log", "[FirmwareMode] Dock suspend failed: " + ex.Message); } catch { }
                }
            }
        }

        public void ResumeAfterFirmwareUpdate()
        {
            lock (sync)
            {
                if (disposed || !firmwareSuspended) return;
                firmwareSuspended = false;
                if (!enabled || bridgeSuspended) return;
                try
                {
                    StartLocked();
                    restartTimer.Change(3000, 5000);
                    AppLog.WriteLine("tray_detection.log",
                        "[FirmwareMode] Dock profile helper resumed.");
                }
                catch { }
            }
        }

        public void Dispose()
        {
            lock (sync)
            {
                if (disposed) return;
                disposed = true;
                enabled = false;
                restartTimer.Change(Timeout.Infinite, Timeout.Infinite);
                StopLocked();
                restartTimer.Dispose();
            }
        }
    }
}
