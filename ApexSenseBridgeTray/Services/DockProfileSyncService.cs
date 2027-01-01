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
        private readonly Timer restoreTimer;
        private readonly Timer webRecoveryTimer;
        private int webRecoveryRunning;
        private Process restoreProcess;
        private int restorePercent = -1;
        internal int RestorePercent { get { return Volatile.Read(ref restorePercent); } }
        private static readonly string DisabledPath = Path.Combine(
            DockPaths.DataDirectory, "dock_profile_sync.disabled");
        internal static readonly string NeedsPresetPath = Path.Combine(
            DockPaths.DataDirectory, "dock_profile_sync.needs_preset");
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
            restoreTimer = new Timer(_ => RestoreIfPending(), null,
                                     Timeout.Infinite, Timeout.Infinite);
            webRecoveryTimer = new Timer(_ => RefreshWebRecovery(), null,
                                         Timeout.Infinite, Timeout.Infinite);
        }

        public void Apply(bool value)
        {
            lock (sync)
            {
                if (disposed) return;
                // The in-game worker outlives the idle helper and must also stop
                // writing before we can safely restore the dock.
                try
                {
                    Directory.CreateDirectory(DockPaths.DataDirectory);
                    if (value) File.Delete(DisabledPath);
                    else File.WriteAllText(DisabledPath, "disabled");
                    File.Delete(NeedsPresetPath);
                }
                catch (Exception ex)
                {
                    try { AppLog.WriteLine("tray_detection.log", "[DockProfileSync] " + ex.Message); } catch { }
                    value = false;
                }
                enabled = value;
                loggedStartFailure = false;
                if (enabled)
                {
                    Volatile.Write(ref restorePercent, -1);
                    webRecoveryTimer.Change(0, 10000);
                    restoreTimer.Change(Timeout.Infinite, Timeout.Infinite);
                    if (!bridgeSuspended && !firmwareSuspended)
                    {
                        StartLocked();
                        restartTimer.Change(3000, 5000);
                    }
                }
                else
                {
                    webRecoveryTimer.Change(Timeout.Infinite, Timeout.Infinite);
                    restartTimer.Change(Timeout.Infinite, Timeout.Infinite);
                    StopLocked(finishUpload: true);
                    // Retry after unplugging or restarting, without blocking the UI.
                    restoreTimer.Change(300, 10000);
                }
            }
        }

        private void RefreshWebRecovery()
        {
            if (Interlocked.Exchange(ref webRecoveryRunning, 1) != 0) return;
            try { DockWebRecovery.Refresh(DockPaths.DataDirectory); }
            catch (Exception ex)
            {
                try { AppLog.WriteLine("tray_detection.log", "[DockWebRecovery] " + ex.Message); } catch { }
            }
            finally { Interlocked.Exchange(ref webRecoveryRunning, 0); }
        }

        // Same custom lighting format as buildChargingDockLightingBlob. Freeze
        // the chosen frames so a later preset reorder cannot select another GIF.
        internal static void SaveRestorePreset(DockPreset preset)
        {
            var path = Path.Combine(DockPaths.DataDirectory, "dock_fallback.bin");
            if (preset == null) { File.Delete(path); return; }
            Directory.CreateDirectory(DockPaths.DataDirectory);
            using (var output = new BinaryWriter(File.Create(path + ".tmp")))
            {
                output.Write((byte)preset.Frames.Count);
                output.Write((byte)Math.Max(1, Math.Min(255, (preset.FrameDelayMs + 10) / 20)));
                output.Write((byte)preset.Brightness);
                output.Write(new byte[] { 3, 0, 0 });
                foreach (var frame in preset.Frames) output.Write(frame.Rgb);
            }
            if (File.Exists(path)) File.Replace(path + ".tmp", path, null);
            else File.Move(path + ".tmp", path);
        }

        internal static bool HasPendingRestore()
        {
            try
            {
                return Directory.GetFiles(DockPaths.DataDirectory, "dock_restore_*.bin").Length != 0;
            }
            catch (IOException) { return false; }
            catch (UnauthorizedAccessException) { return false; }
        }

        private void RestoreIfPending()
        {
            lock (sync)
            {
                if (disposed || enabled || firmwareSuspended) return;
                try
                {
                    if (restoreProcess != null)
                    {
                        if (!restoreProcess.HasExited) return;
                        restoreProcess.Dispose();
                        restoreProcess = null;
                        Volatile.Write(ref restorePercent, -1);
                    }
                    if (process != null && process.HasExited) DisposeProcessLocked();
                    if (!HasPendingRestore())
                    {
                        restoreTimer.Change(Timeout.Infinite, Timeout.Infinite);
                        return;
                    }
                    if (File.Exists(DockPaths.DockEditorPausePath)) return;
                    var engine = InstallLocator.ResolveHelper("ApexSenseBridgeDock.exe");
                    if (string.IsNullOrEmpty(engine) || !File.Exists(engine)) return;
                    var worker = new Process
                    {
                        StartInfo = new ProcessStartInfo(engine, "dock-profile-sync --restore")
                        {
                            UseShellExecute = false, CreateNoWindow = true,
                            WindowStyle = ProcessWindowStyle.Hidden,
                            WorkingDirectory = Path.GetDirectoryName(engine),
                            RedirectStandardOutput = true
                        },
                        EnableRaisingEvents = true
                    };
                    worker.OutputDataReceived += (sender, args) =>
                    {
                        const string prefix = "restore-progress ";
                        if (args.Data == null || !args.Data.StartsWith(prefix, StringComparison.Ordinal) ||
                            !int.TryParse(args.Data.Substring(prefix.Length), out int percent) ||
                            percent < -1 || percent > 100) return;
                        lock (sync)
                        {
                            if (!disposed && !enabled && ReferenceEquals(worker, restoreProcess))
                                Volatile.Write(ref restorePercent, percent);
                        }
                    };
                    worker.Exited += (sender, args) =>
                    {
                        lock (sync)
                        {
                            if (!disposed && ReferenceEquals(worker, restoreProcess) && worker.ExitCode != 0)
                                Volatile.Write(ref restorePercent, -1);
                        }
                    };
                    restoreProcess = worker;
                    Volatile.Write(ref restorePercent, -1);
                    try
                    {
                        if (!worker.Start()) throw new InvalidOperationException("Dock restore helper could not start.");
                        worker.BeginOutputReadLine();
                    }
                    catch
                    {
                        restoreProcess = null;
                        worker.Dispose();
                        throw;
                    }
                }
                catch (Exception ex)
                {
                    try { AppLog.WriteLine("tray_detection.log", "[DockProfileSync] " + ex.Message); } catch { }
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

        private void StopLocked(bool finishUpload = false)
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
                // Large animations can take several seconds. The restore worker
                // waits on the same lighting mutex until the last packet is sent.
                if (finishUpload && !process.WaitForExit(150)) return;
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
                restoreTimer.Dispose();
                webRecoveryTimer.Dispose();
                if (restoreProcess != null) restoreProcess.Dispose();
            }
        }
    }
}
