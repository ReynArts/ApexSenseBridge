using ApexSenseBridge.Common;
using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Models;
using System;
using System.Diagnostics;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Web.Script.Serialization;
using System.Threading;
using System.Threading.Tasks;

namespace ApexSenseBridgeTray.Services
{
    public struct GyroMotionState
    {
        public bool Connected;
        public int GyroX;
        public int GyroY;
        public int GyroZ;
        public int AccelX;
        public int AccelY;
        public int AccelZ;
        public double Pitch;
        public double Roll;
        public bool MotionDetected;
        public int SamplesCount;
        public string Error;
    }

    public struct DualSenseVisualState
    {
        public bool Connected;
        public byte LeftTrigger;   // 0 - 255
        public byte RightTrigger;  // 0 - 255
        public short ThumbLX;      // -32768 to 32767
        public short ThumbLY;      // -32768 to 32767
        public short ThumbRX;      // -32768 to 32767
        public short ThumbRY;      // -32768 to 32767
        public bool DpadUp;
        public bool DpadDown;
        public bool DpadLeft;
        public bool DpadRight;
        public bool Cross;         // A
        public bool Circle;        // B
        public bool Square;        // X
        public bool Triangle;      // Y
        public bool L1;            // Left Shoulder
        public bool R1;            // Right Shoulder
        public bool L2Btn;         // Digital trigger threshold
        public bool R2Btn;         // Digital trigger threshold
        public bool L3;            // Left Thumb
        public bool R3;            // Right Thumb
        public bool Create;        // Back / Share
        public bool Options;       // Start
        public bool TouchpadClick; // Guide / Touchpad click
        public bool PsButton;      // PS / Guide
        // Virtual DualSense touchpad contacts (0..1920 x 0..943). These make
        // the stick-driven touchpad behavior visible in the diagnostic window.
        public bool Touch1Active;
        public ushort Touch1X;
        public ushort Touch1Y;
        public bool Touch2Active;
        public ushort Touch2X;
        public ushort Touch2Y;
    }

    public sealed class LatencyTestResult
    {
        public bool Success { get; set; }
        public bool IsBridge { get; set; }
        public double P50Milliseconds { get; set; }
        public double P95Milliseconds { get; set; }
        public double P99Milliseconds { get; set; }
        public int Samples { get; set; }
        public double UpdateRateHz { get; set; }
        public string Error { get; set; }
    }

    public class ControllerTestService : IDisposable
    {
        private const string EngineSessionMutexName =
            @"Local\ApexSenseBridge.ActiveSession.Owner.v1";

        [StructLayout(LayoutKind.Sequential)]
        private struct XINPUT_GAMEPAD
        {
            public ushort wButtons;
            public byte bLeftTrigger;
            public byte bRightTrigger;
            public short sThumbLX;
            public short sThumbLY;
            public short sThumbRX;
            public short sThumbRY;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct XINPUT_STATE
        {
            public uint dwPacketNumber;
            public XINPUT_GAMEPAD Gamepad;
        }

        private const ushort XINPUT_GAMEPAD_DPAD_UP = 0x0001;
        private const ushort XINPUT_GAMEPAD_DPAD_DOWN = 0x0002;
        private const ushort XINPUT_GAMEPAD_DPAD_LEFT = 0x0004;
        private const ushort XINPUT_GAMEPAD_DPAD_RIGHT = 0x0008;
        private const ushort XINPUT_GAMEPAD_START = 0x0010;
        private const ushort XINPUT_GAMEPAD_BACK = 0x0020;
        private const ushort XINPUT_GAMEPAD_LEFT_THUMB = 0x0040;
        private const ushort XINPUT_GAMEPAD_RIGHT_THUMB = 0x0080;
        private const ushort XINPUT_GAMEPAD_LEFT_SHOULDER = 0x0100;
        private const ushort XINPUT_GAMEPAD_RIGHT_SHOULDER = 0x0200;
        private const ushort XINPUT_GAMEPAD_A = 0x1000;
        private const ushort XINPUT_GAMEPAD_B = 0x2000;
        private const ushort XINPUT_GAMEPAD_X = 0x4000;
        private const ushort XINPUT_GAMEPAD_Y = 0x8000;

        [DllImport("xinput1_4.dll", EntryPoint = "XInputGetState")]
        private static extern int XInputGetState14(int dwUserIndex, ref XINPUT_STATE pState);

        [DllImport("xinput9_1_0.dll", EntryPoint = "XInputGetState")]
        private static extern int XInputGetState910(int dwUserIndex, ref XINPUT_STATE pState);

        private static bool useXInput910 = false;
        private static int GetXInputState(int userIndex, ref XINPUT_STATE state)
        {
            if (useXInput910)
            {
                try { return XInputGetState910(userIndex, ref state); } catch { return -1; }
            }

            try
            {
                return XInputGetState14(userIndex, ref state);
            }
            catch (DllNotFoundException)
            {
                useXInput910 = true;
                try { return XInputGetState910(userIndex, ref state); } catch { return -1; }
            }
            catch
            {
                return -1;
            }
        }

        private Process activeTestProcess;
        private Process customPlaybackProcess;
        private readonly object customPlaybackLock = new object();
        private volatile bool customPlaybackActive;
        private volatile bool customPlaybackStopping;
        private volatile string customPlaybackError;
        private string customPlaybackStopFile;
        private readonly Func<string> selectedControllerKey;
        private const string DeviceSlot = "@device@";

        public ControllerTestService() : this(null) { }

        public ControllerTestService(Func<string> selectedControllerKey)
        {
            this.selectedControllerKey = selectedControllerKey;
        }

        private string DeviceIndexSlot()
        {
            string argument = ControllerSelection.DeviceIndexArgument(selectedControllerKey != null ? selectedControllerKey() : null);
            return argument.Length == 0 ? string.Empty : argument.Substring(1) + " ";
        }
        private volatile string lastCliError;

        public string LastCliError
        {
            get { return lastCliError; }
            private set { lastCliError = value; }
        }

        private volatile bool lastFailureWasActiveSession;

        public bool LastFailureWasActiveSession
        {
            get { return lastFailureWasActiveSession; }
            private set { lastFailureWasActiveSession = value; }
        }

        internal static string UnavailableInputMessageKey(bool sessionActive)
        {
            return sessionActive
                ? "Loc_ControllerTestInputSessionActive"
                : "Loc_ControllerTestInputXInputOnly";
        }

        private readonly object processLock = new object();
        private BridgeSession activeLatencySession;
        private readonly object latencySessionLock = new object();
        private readonly object bridgeClientLock = new object();
        private VirtualDualSenseBridgeClient bridgeClient;
        private long bridgeClientStartedTicks;

        private VirtualDualSenseBridgeClient ActiveBridgeClient()
        {
            bool sessionActive = IsBridgeSessionActive();
            VirtualDualSenseBridgeClient retired = null;
            VirtualDualSenseBridgeClient current = null;
            lock (bridgeClientLock)
            {
                if (!sessionActive)
                {
                    retired = bridgeClient;
                    bridgeClient = null;
                }
                else
                {
                    long now = Stopwatch.GetTimestamp();
                    // A synchronous HID read can stay pending forever when the
                    // bridge removes its virtual USB device. Replace a reader
                    // that has produced nothing for 1.2 s; the fresh client
                    // opens the recreated device. Retiring the old client on a
                    // background task keeps the UI thread and window dragging
                    // responsive even if closing its old read blocks.
                    bool stale = bridgeClient != null &&
                                 now - bridgeClientStartedTicks >= Stopwatch.Frequency * 3 / 2 &&
                                 !bridgeClient.HasFreshInput(1200);
                    if (bridgeClient == null || stale)
                    {
                        retired = bridgeClient;
                        bridgeClient = new VirtualDualSenseBridgeClient();
                        bridgeClient.Start();
                        bridgeClientStartedTicks = now;
                    }
                    current = bridgeClient;
                }
            }
            if (retired != null) RetireBridgeClient(retired);
            return current;
        }

        private VirtualDualSenseBridgeClient ReadyBridgeClient()
        {
            var client = ActiveBridgeClient();
            if (client == null) return null;
            if (client.HasFreshInput(1000)) return client;
            return client.WaitForInput(1500) ? client : null;
        }

        private void DisposeBridgeClient()
        {
            VirtualDualSenseBridgeClient client;
            lock (bridgeClientLock)
            {
                client = bridgeClient;
                bridgeClient = null;
            }
            RetireBridgeClient(client);
        }

        private static void RetireBridgeClient(VirtualDualSenseBridgeClient client)
        {
            if (client == null) return;
            Task.Run(() =>
            {
                try { client.Dispose(); } catch { }
            });
        }

        public DualSenseVisualState PollInputState()
        {
            var result = new DualSenseVisualState();
            var bridge = ActiveBridgeClient();
            if (bridge != null)
            {
                VirtualDualSenseSnapshot snapshot;
                if (bridge.TryGetSnapshot(out snapshot, 1000))
                {
                    return VirtualDualSenseProtocol.ToVisualState(snapshot);
                }
                // Never block the UI thread waiting for the HID reader: the
                // background thread reconnects and the next 33 ms poll picks
                // the fresh snapshot. Blocking here made window dragging lag.
            }
            XINPUT_STATE state = new XINPUT_STATE();

            for (int i = 0; i < 4; i++)
            {
                if (GetXInputState(i, ref state) == 0)
                {
                    result.Connected = true;
                    var gp = state.Gamepad;
                    result.LeftTrigger = gp.bLeftTrigger;
                    result.RightTrigger = gp.bRightTrigger;
                    result.L2Btn = gp.bLeftTrigger > 30;
                    result.R2Btn = gp.bRightTrigger > 30;
                    result.ThumbLX = gp.sThumbLX;
                    result.ThumbLY = gp.sThumbLY;
                    result.ThumbRX = gp.sThumbRX;
                    result.ThumbRY = gp.sThumbRY;

                    ushort b = gp.wButtons;
                    result.DpadUp = (b & XINPUT_GAMEPAD_DPAD_UP) != 0;
                    result.DpadDown = (b & XINPUT_GAMEPAD_DPAD_DOWN) != 0;
                    result.DpadLeft = (b & XINPUT_GAMEPAD_DPAD_LEFT) != 0;
                    result.DpadRight = (b & XINPUT_GAMEPAD_DPAD_RIGHT) != 0;
                    result.Options = (b & XINPUT_GAMEPAD_START) != 0;
                    result.Create = (b & XINPUT_GAMEPAD_BACK) != 0;
                    result.L3 = (b & XINPUT_GAMEPAD_LEFT_THUMB) != 0;
                    result.R3 = (b & XINPUT_GAMEPAD_RIGHT_THUMB) != 0;
                    result.L1 = (b & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0;
                    result.R1 = (b & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0;
                    result.Cross = (b & XINPUT_GAMEPAD_A) != 0;
                    result.Circle = (b & XINPUT_GAMEPAD_B) != 0;
                    result.Square = (b & XINPUT_GAMEPAD_X) != 0;
                    result.Triangle = (b & XINPUT_GAMEPAD_Y) != 0;

                    // View/Back button also maps to Touchpad Click in DualSense mode
                    result.TouchpadClick = result.Create;
                    return result;
                }
            }

            result.Connected = false;
            return result;
        }

        public Task<bool> TestTriggerAsync(string side, string mode, int level, int seconds, int apex6Strength = 100)
        {
            if (IsBridgeSessionActive())
            {
                return Task.Run(() => RunBridgeTriggerTest(side, mode, level, seconds));
            }
            string args = "test-trigger " + DeviceSlot + string.Format(CultureInfo.InvariantCulture,
                "--side {0} --mode {1} --level {2} --seconds {3} --apex6-strength {4}",
                side.ToLowerInvariant(), mode.ToLowerInvariant(), level, seconds, apex6Strength);
            return RunCliCommandAsync(args, Math.Max(10000, seconds * 1000 + 7000));
        }

        private bool RunBridgeTriggerTest(string side, string mode, int level, int seconds)
        {
            LastCliError = null;
            LastFailureWasActiveSession = false;
            var bridge = ReadyBridgeClient();
            if (bridge == null)
            {
                LastCliError = "The virtual DualSense controller is not ready yet.";
                return false;
            }
            string usedMode;
            byte[] effect = VirtualDualSenseProtocol.BuildTriggerFeedback(side, mode, level, out usedMode);
            int duration = Math.Max(1, Math.Min(15, seconds)) * 1000;
            var watch = Stopwatch.StartNew();
            try
            {
                // Games normally repeat a trigger report while the effect is
                // active. Repeating it also keeps the virtual controller's
                // trigger state fresh for the bridge translator.
                while (watch.ElapsedMilliseconds < duration)
                {
                    if (!bridge.Send(effect))
                    {
                        LastCliError = bridge.LastError ?? "The virtual DualSense feedback channel is not available.";
                        return false;
                    }
                    Thread.Sleep(200);
                }
                return bridge.Send(VirtualDualSenseProtocol.BuildTriggerOffFeedback(side));
            }
            finally
            {
                bridge.Send(VirtualDualSenseProtocol.BuildTriggerOffFeedback(side));
            }
        }

        public Task<bool> TestCustomTriggerAsync(string profilePath, string side, int seconds,
                                                 int apex6Strength = 100)
        {
            string args = "test-trigger " + DeviceSlot + string.Format(CultureInfo.InvariantCulture,
                "--side {0} --mode resistance --level 2 --seconds {1} --trigger-profile {2} --apex6-strength {3}",
                (side ?? "rt").ToLowerInvariant(), seconds, QuoteArgument(profilePath), apex6Strength);
            return RunCliCommandAsync(args, Math.Max(10000, seconds * 1000 + 7000));
        }

        public bool IsCustomPlaybackRunning
        {
            get { return customPlaybackActive; }
        }

        public string CustomPlaybackError
        {
            get { return customPlaybackError; }
        }

        // Starts an endless live trigger playback on the selected trigger or
        // both. The engine keeps the custom effect armed until the stop file is
        // written, then restores the physical triggers and exits cleanly.
        public bool StartCustomTriggerPlayback(string profilePath, string side, int apex6Strength)
        {
            return StartTriggerPlayback(stopFile => "test-trigger " + DeviceSlot + string.Format(
                CultureInfo.InvariantCulture,
                "--side {0} --mode resistance --level 2 --seconds 0 --trigger-profile {1} --apex6-strength {2} --stop-file {3}",
                (side ?? "both").ToLowerInvariant(), QuoteArgument(profilePath), apex6Strength,
                QuoteArgument(stopFile)));
        }

        // Plays the raw recorded trigger effect (the game's native Feedback
        // rendering) on the recorded trigger, or on both when requested,
        // without any synthetic kickdown.
        public bool StartRecordedTriggerPlayback(byte[] bytes, string side, int apex6Strength)
        {
            if (bytes == null || bytes.Length < 11) return false;
            var csv = string.Join(",", bytes.Take(11).Select(
                value => value.ToString(CultureInfo.InvariantCulture)));
            string requestedSide = (side ?? "both").Trim().ToLowerInvariant();
            if (requestedSide != "lt" && requestedSide != "rt") requestedSide = "both";
            return StartTriggerPlayback(stopFile => "test-trigger " + DeviceSlot + string.Format(
                CultureInfo.InvariantCulture,
                "--side {0} --mode resistance --level 2 --seconds 0 --bytes \"{1}\" --apex6-strength {2} --stop-file {3}",
                requestedSide, csv, apex6Strength, QuoteArgument(stopFile)));
        }

        // Plays several saved/recorded effects as separate tracks, mixed by the
        // engine (each track keeps its own type, range and frequency).
        public bool StartMixedTriggerPlayback(string profilesPath, int apex6Strength)
        {
            return StartTriggerPlayback(stopFile => "test-trigger " + DeviceSlot + string.Format(
                CultureInfo.InvariantCulture,
                "--side both --mode resistance --level 2 --seconds 0 --mix-profiles {0} --apex6-strength {1} --stop-file {2}",
                QuoteArgument(profilesPath), apex6Strength, QuoteArgument(stopFile)));
        }

        private bool StartTriggerPlayback(Func<string, string> buildArguments)
        {
            LastCliError = null;
            LastFailureWasActiveSession = false;
            customPlaybackError = null;
            if (IsBridgeSessionActive())
            {
                LastFailureWasActiveSession = true;
                LastCliError = "A bridge session is active. Stop it before playing the trigger effect.";
                return false;
            }
            var engine = InstallLocator.ResolveEngine();
            if (string.IsNullOrWhiteSpace(engine) || !File.Exists(engine))
            {
                LastCliError = "ApexSenseBridge.exe was not found.";
                customPlaybackError = LastCliError;
                return false;
            }
            StopCustomTriggerPlayback();
            KillActiveTestProcess();
            var stopFile = TriggerStudioPaths.PlaybackStopPath;
            try
            {
                Directory.CreateDirectory(TriggerStudioPaths.DataDirectory);
                if (File.Exists(stopFile)) File.Delete(stopFile);
            }
            catch { }
            string args = buildArguments(stopFile);
            args = args.Replace(DeviceSlot, DeviceIndexSlot()).Trim();

            Process process = null;
            try
            {
                var start = new ProcessStartInfo(engine, args)
                {
                    CreateNoWindow = true,
                    UseShellExecute = false,
                    RedirectStandardOutput = true,
                    RedirectStandardError = true,
                    WorkingDirectory = Path.GetDirectoryName(engine)
                };
                string lastStdout = null;
                string lastStderr = null;
                var outputLock = new object();
                process = new Process { StartInfo = start };
                process.OutputDataReceived += (s, e) =>
                {
                    if (!string.IsNullOrWhiteSpace(e.Data)) lock (outputLock) { lastStdout = e.Data.Trim(); }
                };
                process.ErrorDataReceived += (s, e) =>
                {
                    if (!string.IsNullOrWhiteSpace(e.Data)) lock (outputLock) { lastStderr = e.Data.Trim(); }
                };
                lock (customPlaybackLock)
                {
                    process.Start();
                    customPlaybackProcess = process;
                    customPlaybackStopFile = stopFile;
                    customPlaybackStopping = false;
                    customPlaybackActive = true;
                    customPlaybackError = null;
                }
                process.BeginOutputReadLine();
                process.BeginErrorReadLine();
                Task.Run(() =>
                {
                    string stdout = null;
                    string stderr = null;
                    try
                    {
                        process.WaitForExit();
                        lock (outputLock)
                        {
                            stdout = lastStdout;
                            stderr = lastStderr;
                        }
                    }
                    catch { }
                    var stopping = customPlaybackStopping;
                    var error = !string.IsNullOrWhiteSpace(stderr) ? stderr : stdout;
                    if (!stopping && !string.IsNullOrWhiteSpace(error)) customPlaybackError = error;
                    customPlaybackActive = false;
                    lock (customPlaybackLock)
                    {
                        if (ReferenceEquals(customPlaybackProcess, process)) customPlaybackProcess = null;
                    }
                    try { process.Dispose(); } catch { }
                    try { if (File.Exists(stopFile)) File.Delete(stopFile); } catch { }
                });
                return true;
            }
            catch (Exception ex)
            {
                LastCliError = ex.Message;
                customPlaybackError = ex.Message;
                customPlaybackActive = false;
                if (process != null) { try { process.Dispose(); } catch { } }
                return false;
            }
        }

        public void StopCustomTriggerPlayback()
        {
            Process process;
            string stopFile;
            lock (customPlaybackLock)
            {
                process = customPlaybackProcess;
                stopFile = customPlaybackStopFile;
                customPlaybackStopping = true;
            }
            if (process == null)
            {
                customPlaybackActive = false;
                return;
            }
            try
            {
                if (!string.IsNullOrEmpty(stopFile))
                {
                    Directory.CreateDirectory(TriggerStudioPaths.DataDirectory);
                    File.WriteAllText(stopFile, "stop");
                }
            }
            catch { }
            bool exited = false;
            try { exited = process.WaitForExit(2500); } catch { }
            if (!exited)
            {
                try { process.Kill(); process.WaitForExit(1500); } catch { }
            }
            customPlaybackActive = false;
            lock (customPlaybackLock)
            {
                if (ReferenceEquals(customPlaybackProcess, process)) customPlaybackProcess = null;
            }
            try { if (!string.IsNullOrEmpty(stopFile) && File.Exists(stopFile)) File.Delete(stopFile); } catch { }
        }

        public Task<bool> TestRumbleAsync(int left, int right, int seconds, int apex6Strength = 100)
        {
            if (IsBridgeSessionActive())
            {
                return Task.Run(() => RunBridgeRumbleTest(left, right, seconds));
            }
            string args = "test-rumble " + DeviceSlot + string.Format(CultureInfo.InvariantCulture,
                "--left {0} --right {1} --seconds {2} --apex6-strength {3}", left, right, seconds, apex6Strength);
            return RunCliCommandAsync(args, Math.Max(10000, seconds * 1000 + 7000));
        }

        private bool RunBridgeRumbleTest(int left, int right, int seconds)
        {
            LastCliError = null;
            LastFailureWasActiveSession = false;
            var bridge = ReadyBridgeClient();
            if (bridge == null)
            {
                LastCliError = "The virtual DualSense controller is not ready yet.";
                return false;
            }
            try
            {
                if (!bridge.Send(VirtualDualSenseProtocol.BuildRumbleFeedback(left, right)))
                {
                    LastCliError = bridge.LastError ?? "The virtual DualSense feedback channel is not available.";
                    return false;
                }
                int duration = Math.Max(1, Math.Min(15, seconds)) * 1000;
                var watch = Stopwatch.StartNew();
                while (watch.ElapsedMilliseconds < duration)
                {
                    Thread.Sleep(50);
                }
                return bridge.Send(VirtualDualSenseProtocol.BuildRumbleOffFeedback());
            }
            finally
            {
                bridge.Send(VirtualDualSenseProtocol.BuildRumbleOffFeedback());
            }
        }

        public Task<bool> TestRgbAsync(byte r, byte g, byte b, int seconds)
        {
            if (IsBridgeSessionActive())
            {
                return Task.Run(() => RunBridgeRgbTest(r, g, b, seconds));
            }
            string hex = string.Format("#{0:X2}{1:X2}{2:X2}", r, g, b);
            string args = "test-rgb " + DeviceSlot + hex;
            return RunCliCommandAsync(args, Math.Max(10000, seconds * 1000 + 7000));
        }

        private bool RunBridgeRgbTest(byte red, byte green, byte blue, int seconds)
        {
            LastCliError = null;
            LastFailureWasActiveSession = false;
            var bridge = ReadyBridgeClient();
            if (bridge == null)
            {
                LastCliError = "The virtual DualSense controller is not ready yet.";
                return false;
            }
            try
            {
                if (!bridge.Send(VirtualDualSenseProtocol.BuildRgbFeedback(red, green, blue)))
                {
                    LastCliError = bridge.LastError ?? "The virtual DualSense feedback channel is not available.";
                    return false;
                }
                int duration = Math.Max(1, Math.Min(15, seconds)) * 1000;
                var watch = Stopwatch.StartNew();
                while (watch.ElapsedMilliseconds < duration)
                {
                    Thread.Sleep(50);
                }
                // A game normally owns the lightbar again after a test; leave
                // the controller on the same standard blue as the Reset button.
                return bridge.Send(VirtualDualSenseProtocol.BuildRgbFeedback(0, 55, 145));
            }
            finally
            {
                bridge.Send(VirtualDualSenseProtocol.BuildRgbFeedback(0, 55, 145));
            }
        }

        public Task<bool> ResetAllEffectsAsync()
        {
            KillActiveTestProcess();
            if (IsBridgeSessionActive())
            {
                return Task.Run(() =>
                {
                    LastCliError = null;
                    LastFailureWasActiveSession = false;
                    var bridge = ReadyBridgeClient();
                    if (bridge == null)
                    {
                        LastCliError = "The virtual DualSense controller is not ready yet.";
                        return false;
                    }
                    if (!bridge.Send(VirtualDualSenseProtocol.BuildResetFeedback()))
                    {
                        LastCliError = bridge.LastError ?? "The virtual DualSense feedback channel is not available.";
                        return false;
                    }
                    Thread.Sleep(60);
                    return true;
                });
            }
            return RunCliCommandAsync("clear " + DeviceSlot);
        }

        public Task<LatencyTestResult> TestNativeLatencyAsync(int seconds, CancellationToken cancellationToken)
        {
            return Task.Run(() =>
            {
                var result = new LatencyTestResult { IsBridge = false };
                if (IsBridgeSessionActive())
                {
                    result.Error = "A bridge session is already active. Stop it before running the native test.";
                    return result;
                }

                XINPUT_STATE state = new XINPUT_STATE();
                int controllerIndex = FindFirstConnectedXInputIndex(ref state);

                if (controllerIndex < 0)
                {
                    result.Error = "No XInput controller is available.";
                    return result;
                }

                var samples = new List<double>(Math.Max(1000, seconds * 1000));
                uint lastPacket = state.dwPacketNumber;
                int packetChanges = 0;
                int failedReads = 0;
                var elapsed = Stopwatch.StartNew();

                while (elapsed.Elapsed < TimeSpan.FromSeconds(seconds))
                {
                    cancellationToken.ThrowIfCancellationRequested();
                    long started = Stopwatch.GetTimestamp();
                    int status = GetXInputState(controllerIndex, ref state);
                    long finished = Stopwatch.GetTimestamp();

                    if (status == 0)
                    {
                        samples.Add((finished - started) * 1000.0 / Stopwatch.Frequency);
                        if (state.dwPacketNumber != lastPacket)
                        {
                            lastPacket = state.dwPacketNumber;
                            packetChanges++;
                        }
                    }
                    else
                    {
                        failedReads++;
                    }

                    Thread.Sleep(1);
                }

                if (samples.Count == 0)
                {
                    result.Error = failedReads > 0
                        ? "The controller disconnected during the test."
                        : "No native input sample was collected.";
                    return result;
                }

                samples.Sort();
                result.Success = true;
                result.Samples = samples.Count;
                result.P50Milliseconds = Percentile(samples, 50);
                result.P95Milliseconds = Percentile(samples, 95);
                result.P99Milliseconds = Percentile(samples, 99);
                result.UpdateRateHz = elapsed.Elapsed.TotalSeconds > 0
                    ? packetChanges / elapsed.Elapsed.TotalSeconds
                    : 0.0;
                return result;
            }, cancellationToken);
        }

        public Task<LatencyTestResult> TestBridgeLatencyAsync(
            int seconds, int initializationTimeoutSeconds, CancellationToken cancellationToken)
        {
            return Task.Run(() =>
            {
                var result = new LatencyTestResult { IsBridge = true };
                string telemetryPath = Path.Combine(
                    Path.GetTempPath(),
                    "ApexSenseBridge-latency-" + Guid.NewGuid().ToString("N") + ".json");
                BridgeSession session = null;

                try
                {
                    cancellationToken.ThrowIfCancellationRequested();
                    var engine = InstallLocator.ResolveEngine();
                    if (string.IsNullOrWhiteSpace(engine) || !File.Exists(engine))
                    {
                        result.Error = "ApexSenseBridge.exe was not found.";
                        return result;
                    }

                    XINPUT_STATE xinputState = new XINPUT_STATE();
                    int xinputIndex = FindFirstConnectedXInputIndex(ref xinputState);
                    if (xinputIndex < 0)
                    {
                        result.Error = "No XInput controller is available for the bridge latency test.";
                        return result;
                    }

                    try
                    {
                        string arguments = "bridge-triggers --touchpad-profile none --telemetry-json " +
                                           QuoteArgument(telemetryPath) +
                                           " --xinput-index " +
                                           xinputIndex.ToString(CultureInfo.InvariantCulture);
                        string error;
                        session = BridgeSession.TryStart(
                            engine,
                            arguments,
                            TimeSpan.FromSeconds(Math.Max(5, initializationTimeoutSeconds)),
                            message => AppLog.WriteLine("latency_test.log", message),
                            message => AppLog.WriteLine("latency_test.log", message),
                            out error);

                        if (session == null)
                        {
                            result.Error = string.IsNullOrWhiteSpace(error)
                                ? "The bridge could not start."
                                : error;
                            return result;
                        }

                        lock (latencySessionLock)
                        {
                            activeLatencySession = session;
                        }

                        var measurement = Stopwatch.StartNew();
                        while (measurement.Elapsed < TimeSpan.FromSeconds(seconds))
                        {
                            cancellationToken.ThrowIfCancellationRequested();
                            Thread.Sleep(50);
                        }
                    }
                    finally
                    {
                        if (session != null)
                        {
                            session.StopAndEnsureExit(TimeSpan.FromSeconds(15), TimeSpan.FromSeconds(5));
                            lock (latencySessionLock)
                            {
                                if (ReferenceEquals(activeLatencySession, session))
                                {
                                    activeLatencySession = null;
                                }
                            }
                            session.Dispose();
                        }
                    }

                    cancellationToken.ThrowIfCancellationRequested();
                    if (!File.Exists(telemetryPath))
                    {
                        result.Error = "The bridge did not produce latency telemetry.";
                        return result;
                    }

                    try
                    {
                        return ParseBridgeTelemetry(File.ReadAllText(telemetryPath));
                    }
                    catch (Exception ex)
                    {
                        result.Error = "Invalid bridge telemetry: " + ex.Message;
                        return result;
                    }
                }
                catch (OperationCanceledException)
                {
                    throw;
                }
                catch (Exception ex)
                {
                    result.Error = ex.Message;
                    return result;
                }
                finally
                {
                    try { if (File.Exists(telemetryPath)) File.Delete(telemetryPath); } catch { }
                }
            }, cancellationToken);
        }

        private static int FindFirstConnectedXInputIndex(ref XINPUT_STATE state)
        {
            for (int index = 0; index < 4; index++)
            {
                if (GetXInputState(index, ref state) == 0) return index;
            }
            return -1;
        }

        internal static bool IsBridgeSessionActive()
        {
            try
            {
                using (var sessionMutex = Mutex.OpenExisting(EngineSessionMutexName))
                {
                    try
                    {
                        if (!sessionMutex.WaitOne(0)) return true;
                        sessionMutex.ReleaseMutex();
                        return false;
                    }
                    catch (AbandonedMutexException)
                    {
                        sessionMutex.ReleaseMutex();
                        return false;
                    }
                }
            }
            catch (WaitHandleCannotBeOpenedException)
            {
                return false;
            }
            catch (UnauthorizedAccessException)
            {
                return true;
            }
        }

        public void StopLatencyTest()
        {
            BridgeSession session = null;
            lock (latencySessionLock)
            {
                session = activeLatencySession;
                activeLatencySession = null;
            }
            if (session != null)
            {
                session.StopAndEnsureExit(TimeSpan.FromSeconds(15), TimeSpan.FromSeconds(5));
            }
        }

        internal static double Percentile(List<double> sortedSamples, int percentage)
        {
            if (sortedSamples == null || sortedSamples.Count == 0) return 0.0;
            int index = (int)Math.Ceiling(sortedSamples.Count * (percentage / 100.0)) - 1;
            index = Math.Max(0, Math.Min(sortedSamples.Count - 1, index));
            return sortedSamples[index];
        }

        private static string QuoteArgument(string value)
        {
            return "\"" + (value ?? string.Empty).Replace("\"", "\\\"") + "\"";
        }

        private static double ReadTelemetryNumber(Dictionary<string, object> telemetry, string key)
        {
            object value;
            if (telemetry == null || !telemetry.TryGetValue(key, out value) || value == null)
            {
                return 0.0;
            }
            return Convert.ToDouble(value, CultureInfo.InvariantCulture);
        }

        internal static LatencyTestResult ParseBridgeTelemetry(string json)
        {
            var serializer = new JavaScriptSerializer();
            var telemetry = serializer.Deserialize<Dictionary<string, object>>(json);
            var result = new LatencyTestResult { IsBridge = true };
            result.P50Milliseconds = ReadTelemetryNumber(telemetry, "forward_latency_us_p50") / 1000.0;
            result.P95Milliseconds = ReadTelemetryNumber(telemetry, "forward_latency_us_p95") / 1000.0;
            result.P99Milliseconds = ReadTelemetryNumber(telemetry, "forward_latency_us_p99") / 1000.0;
            result.Samples = (int)ReadTelemetryNumber(telemetry, "forward_latency_samples");
            result.UpdateRateHz = ReadTelemetryNumber(telemetry, "virtual_report_rate_hz");
            result.Success = result.Samples > 0;
            if (!result.Success)
            {
                result.Error = "The bridge completed without forwarding input samples.";
            }
            return result;
        }

        private Task<bool> RunCliCommandAsync(string arguments, int timeoutMilliseconds = 10000)
        {
            return Task.Run(() =>
            {
                LastCliError = null;
                LastFailureWasActiveSession = false;
                if (IsBridgeSessionActive())
                {
                    LastFailureWasActiveSession = true;
                    LastCliError = "A bridge session is active. Stop it before testing the controller.";
                    return false;
                }
                var engine = InstallLocator.ResolveEngine();
                if (string.IsNullOrWhiteSpace(engine) || !File.Exists(engine)) return false;
                arguments = arguments.Replace(DeviceSlot, DeviceIndexSlot()).Trim();

                KillActiveTestProcess();

                Process process = null;
                try
                {
                    var start = new ProcessStartInfo(engine, arguments)
                    {
                        CreateNoWindow = true,
                        UseShellExecute = false,
                        RedirectStandardOutput = true,
                        RedirectStandardError = true,
                        WorkingDirectory = Path.GetDirectoryName(engine)
                    };

                    string lastStdout = null;
                    string lastStderr = null;
                    var outputLock = new object();
                    process = new Process { StartInfo = start };
                    process.OutputDataReceived += (s, e) =>
                    {
                        if (!string.IsNullOrWhiteSpace(e.Data)) lock (outputLock) { lastStdout = e.Data.Trim(); }
                    };
                    process.ErrorDataReceived += (s, e) =>
                    {
                        if (!string.IsNullOrWhiteSpace(e.Data)) lock (outputLock) { lastStderr = e.Data.Trim(); }
                    };

                    lock (processLock)
                    {
                        process.Start();
                        activeTestProcess = process;
                    }
                    process.BeginOutputReadLine();
                    process.BeginErrorReadLine();

                    bool exited = process.WaitForExit(timeoutMilliseconds);
                    if (exited)
                    {
                        process.WaitForExit();
                    }
                    else
                    {
                        try { process.Kill(); } catch { }
                        try { process.WaitForExit(2000); } catch { }
                    }

                    lock (processLock)
                    {
                        if (ReferenceEquals(activeTestProcess, process)) activeTestProcess = null;
                    }

                    bool succeeded = exited && process.ExitCode == 0;
                    if (!succeeded)
                    {
                        lock (outputLock)
                        {
                            LastCliError = lastStderr ?? lastStdout ??
                                (exited ? null : "ApexSenseBridge did not respond in time and was stopped.");
                        }
                    }
                    return succeeded;
                }
                catch (Exception ex)
                {
                    LastCliError = ex.Message;
                    return false;
                }
                finally
                {
                    if (process != null) process.Dispose();
                }
            });
        }

        public async Task<GyroMotionState> TestGyroAsync(int seconds = 3)
        {
            StopGyroStream();
            if (IsBridgeSessionActive())
            {
                return await Task.Run(() => RunBridgeGyroTest(seconds));
            }
            await gyroSessionGate.WaitAsync();
            try { return await RunGyroTestAsync(seconds); }
            finally { gyroSessionGate.Release(); }
        }

        private GyroMotionState RunBridgeGyroTest(int seconds)
        {
            var result = new GyroMotionState();
            var bridge = ReadyBridgeClient();
            if (bridge == null)
            {
                result.Error = "The virtual DualSense controller is not ready yet.";
                return result;
            }

            int duration = Math.Max(1, Math.Min(10, seconds)) * 1000;
            var watch = Stopwatch.StartNew();
            VirtualDualSenseSnapshot latest = new VirtualDualSenseSnapshot();
            bool received = false;
            int samples = 0;
            int minGx = 0, maxGx = 0, minGy = 0, maxGy = 0, minGz = 0, maxGz = 0;
            while (watch.ElapsedMilliseconds < duration)
            {
                VirtualDualSenseSnapshot snapshot;
                if (bridge.TryGetSnapshot(out snapshot, 500))
                {
                    latest = snapshot;
                    if (!received)
                    {
                        received = true;
                        minGx = maxGx = snapshot.GyroX;
                        minGy = maxGy = snapshot.GyroY;
                        minGz = maxGz = snapshot.GyroZ;
                    }
                    else
                    {
                        minGx = Math.Min(minGx, snapshot.GyroX);
                        maxGx = Math.Max(maxGx, snapshot.GyroX);
                        minGy = Math.Min(minGy, snapshot.GyroY);
                        maxGy = Math.Max(maxGy, snapshot.GyroY);
                        minGz = Math.Min(minGz, snapshot.GyroZ);
                        maxGz = Math.Max(maxGz, snapshot.GyroZ);
                    }
                    samples++;
                }
                Thread.Sleep(20);
            }
            if (!received)
            {
                result.Error = "No virtual DualSense motion reports arrived.";
                return result;
            }

            result = VirtualDualSenseProtocol.ToGyroState(latest);
            result.SamplesCount = samples;
            result.MotionDetected = (maxGx - minGx > 15) || (maxGy - minGy > 15) || (maxGz - minGz > 15);
            return result;
        }

        private async Task<GyroMotionState> RunGyroTestAsync(int seconds)
        {
            var result = new GyroMotionState();
            var engine = InstallLocator.ResolveEngine();
            if (string.IsNullOrWhiteSpace(engine) || !File.Exists(engine))
            {
                result.Error = "ApexSenseBridge.exe was not found.";
                return result;
            }

            string args = string.Format("test-gyro {0}--seconds {1} --json", await Task.Run(() => DeviceIndexSlot()), seconds);
            try
            {
                var start = new ProcessStartInfo(engine, args)
                {
                    CreateNoWindow = true,
                    UseShellExecute = false,
                    RedirectStandardOutput = true,
                    RedirectStandardError = true,
                    WorkingDirectory = Path.GetDirectoryName(engine)
                };

                using (var proc = Process.Start(start))
                {
                    if (proc == null) return result;
                    var stderrTask = proc.StandardError.ReadToEndAsync();
                    string stdout = await proc.StandardOutput.ReadToEndAsync();
                    await Task.Run(() => proc.WaitForExit(seconds * 1000 + 4000));
                    string stderr = await stderrTask;
                    if (proc.ExitCode != 0)
                    {
                        result.Error = stderr.Trim();
                        return result;
                    }

                    if (!string.IsNullOrWhiteSpace(stdout))
                    {
                        result.Connected = stdout.Contains("\"received\": true");
                        result.MotionDetected = stdout.Contains("\"motion_detected\": true");

                        result.GyroX = ParseJsonInt(stdout, "gyro_x");
                        result.GyroY = ParseJsonInt(stdout, "gyro_y");
                        result.GyroZ = ParseJsonInt(stdout, "gyro_z");

                        result.AccelX = ParseJsonInt(stdout, "accel_x");
                        result.AccelY = ParseJsonInt(stdout, "accel_y");
                        result.AccelZ = ParseJsonInt(stdout, "accel_z");

                        result.Pitch = ParseJsonDouble(stdout, "pitch_deg");
                        result.Roll = ParseJsonDouble(stdout, "roll_deg");
                        result.SamplesCount = ParseJsonInt(stdout, "samples");
                    }
                }
            }
            catch (Exception ex)
            {
                result.Error = ex.Message;
                AppLog.WriteLine("tray_crash.log", "[WARN] TestGyroAsync failed: " + ex.Message);
            }

            return result;
        }

        private readonly SemaphoreSlim gyroSessionGate = new SemaphoreSlim(1, 1);
        private CancellationTokenSource gyroStreamCts = null;

        public void StartGyroStream(Action<GyroMotionState> onSample)
        {
            StopGyroStream();

            if (IsBridgeSessionActive())
            {
                var bridgeCancellation = new CancellationTokenSource();
                gyroStreamCts = bridgeCancellation;
                var bridgeToken = bridgeCancellation.Token;
                Task.Run(async () =>
                {
                    try
                    {
                        int samples = 0;
                        while (!bridgeToken.IsCancellationRequested)
                        {
                            var bridge = ActiveBridgeClient();
                            if (bridge != null)
                            {
                                VirtualDualSenseSnapshot snapshot;
                                if (bridge.TryGetSnapshot(out snapshot, 1000))
                                {
                                    var state = VirtualDualSenseProtocol.ToGyroState(snapshot);
                                    samples++;
                                    state.SamplesCount = samples;
                                    if (onSample != null) onSample(state);
                                }
                            }
                            await Task.Delay(33, bridgeToken);
                        }
                    }
                    catch (OperationCanceledException) { }
                    catch (Exception ex)
                    {
                        if (!bridgeToken.IsCancellationRequested && onSample != null)
                            onSample(new GyroMotionState { Error = ex.Message });
                    }
                    finally
                    {
                        bridgeCancellation.Dispose();
                    }
                });
                return;
            }

            var engine = InstallLocator.ResolveEngine();
            if (string.IsNullOrWhiteSpace(engine) || !File.Exists(engine))
            {
                if (onSample != null) onSample(new GyroMotionState { Error = "ApexSenseBridge.exe was not found." });
                return;
            }

            var cancellation = new CancellationTokenSource();
            gyroStreamCts = cancellation;
            var token = cancellation.Token;

            Task.Run(async () =>
            {
                bool entered = false;
                BridgeSession session = null;
                try
                {
                    await gyroSessionGate.WaitAsync(token);
                    entered = true;
                    token.ThrowIfCancellationRequested();
                    string error;
                    long lastDelivery = 0;
                    session = BridgeSession.TryStart(engine, "test-gyro " + DeviceIndexSlot() + "--stream",
                        TimeSpan.FromSeconds(8), line => {
                            if (token.IsCancellationRequested) return;
                            const string prefix = "[bridge] ";
                            if (line.StartsWith(prefix)) line = line.Substring(prefix.Length);
                            var sample = ParseGyroStreamLine(line);
                            long now = Stopwatch.GetTimestamp();
                            if (sample.Connected && onSample != null &&
                                now - lastDelivery >= Stopwatch.Frequency / 60)
                            {
                                lastDelivery = now;
                                onSample(sample);
                            }
                        }, line => AppLog.WriteLine("gyro_test.log", line), out error,
                        discoveryName: "Local\\ApexSenseBridge.GyroDiagnostic.Info.v1");

                    if (session == null)
                    {
                        if (!token.IsCancellationRequested && onSample != null)
                            onSample(new GyroMotionState { Error = error });
                        return;
                    }
                    while (!token.IsCancellationRequested)
                    {
                        var status = session.ReadStatus();
                        if (status.Phase == SessionPhase.Failed || status.Phase == SessionPhase.Stopped)
                        {
                            if (onSample != null) onSample(new GyroMotionState { Error = status.Message });
                            break;
                        }
                        await Task.Delay(100, token);
                    }
                }
                catch (OperationCanceledException) { }
                catch (Exception ex)
                {
                    if (!token.IsCancellationRequested && onSample != null)
                        onSample(new GyroMotionState { Error = ex.Message });
                }
                finally
                {
                    if (session != null)
                    {
                        // The engine must restore raw routing before its successor starts.
                        session.StopAndEnsureExit(TimeSpan.FromSeconds(5), TimeSpan.FromSeconds(2));
                        session.Dispose();
                    }
                    if (entered) gyroSessionGate.Release();
                    cancellation.Dispose();
                }
            });
        }

        public void StopGyroStream()
        {
            var cancellation = Interlocked.Exchange(ref gyroStreamCts, null);
            try
            {
                if (cancellation != null) cancellation.Cancel();
            }
            catch (ObjectDisposedException) { }
        }

        internal static GyroMotionState ParseGyroStreamLine(string line)
        {
            var result = new GyroMotionState();
            if (string.IsNullOrWhiteSpace(line)) return result;

            try
            {
                var parts = line.Split(' ');
                foreach (var part in parts)
                {
                    if (part.StartsWith("GYRO:"))
                    {
                        var vals = part.Substring(5).Split(',');
                        if (vals.Length >= 3)
                        {
                            int.TryParse(vals[0], out result.GyroX);
                            int.TryParse(vals[1], out result.GyroY);
                            int.TryParse(vals[2], out result.GyroZ);
                            result.Connected = true;
                        }
                    }
                    else if (part.StartsWith("ACCEL:"))
                    {
                        var vals = part.Substring(6).Split(',');
                        if (vals.Length >= 3)
                        {
                            int.TryParse(vals[0], out result.AccelX);
                            int.TryParse(vals[1], out result.AccelY);
                            int.TryParse(vals[2], out result.AccelZ);
                        }
                    }
                    else if (part.StartsWith("PITCH:"))
                    {
                        double.TryParse(part.Substring(6), NumberStyles.Float, CultureInfo.InvariantCulture, out result.Pitch);
                    }
                    else if (part.StartsWith("ROLL:"))
                    {
                        double.TryParse(part.Substring(5), NumberStyles.Float, CultureInfo.InvariantCulture, out result.Roll);
                    }
                }

                result.MotionDetected = Math.Abs(result.GyroX) > 15 || Math.Abs(result.GyroY) > 15 || Math.Abs(result.GyroZ) > 15;
            }
            catch { }

            return result;
        }

        private static int ParseJsonInt(string json, string key)
        {
            try
            {
                string search = "\"" + key + "\":";
                int idx = json.IndexOf(search);
                if (idx >= 0)
                {
                    int start = idx + search.Length;
                    int end = json.IndexOfAny(new[] { ',', '\n', '}', '\r' }, start);
                    if (end > start)
                    {
                        int val;
                        if (int.TryParse(json.Substring(start, end - start).Trim(), out val)) return val;
                    }
                }
            }
            catch { }
            return 0;
        }

        private static double ParseJsonDouble(string json, string key)
        {
            try
            {
                string search = "\"" + key + "\":";
                int idx = json.IndexOf(search);
                if (idx >= 0)
                {
                    int start = idx + search.Length;
                    int end = json.IndexOfAny(new[] { ',', '\n', '}', '\r' }, start);
                    if (end > start)
                    {
                        double val;
                        if (double.TryParse(json.Substring(start, end - start).Trim(), NumberStyles.Float, CultureInfo.InvariantCulture, out val)) return val;
                    }
                }
            }
            catch { }
            return 0.0;
        }

        public void KillActiveTestProcess()
        {
            lock (processLock)
            {
                if (activeTestProcess != null && !activeTestProcess.HasExited)
                {
                    try { activeTestProcess.Kill(); } catch { }
                    activeTestProcess = null;
                }
            }
        }

        public void Dispose()
        {
            StopGyroStream();
            StopCustomTriggerPlayback();
            KillActiveTestProcess();
            StopLatencyTest();
            DisposeBridgeClient();
            if (IsBridgeSessionActive()) return;
            try
            {
                var engine = InstallLocator.ResolveEngine();
                if (!string.IsNullOrWhiteSpace(engine) && File.Exists(engine))
                {
                    var start = new ProcessStartInfo(engine, ("clear " + DeviceIndexSlot()).Trim())
                    {
                        CreateNoWindow = true,
                        UseShellExecute = false
                    };
                    var p = Process.Start(start);
                    if (p != null) p.WaitForExit(1500);
                }
            }
            catch { }
        }
    }
}
