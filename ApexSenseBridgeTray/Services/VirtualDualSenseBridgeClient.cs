using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using Microsoft.Win32.SafeHandles;

namespace ApexSenseBridgeTray.Services
{
    /// <summary>
    /// Snapshot decoded from a USB DualSense input report (0x01) emitted by the
    /// virtual controller while the bridge session owns the physical gamepad.
    /// </summary>
    internal struct VirtualDualSenseSnapshot
    {
        public long TimestampTicks;
        public byte LeftX;
        public byte LeftY;
        public byte RightX;
        public byte RightY;
        public byte LeftTrigger;
        public byte RightTrigger;
        public byte Dpad;
        public byte Buttons1;
        public byte Buttons2;
        public byte Buttons3;
        public short GyroX;
        public short GyroY;
        public short GyroZ;
        public short AccelX;
        public short AccelY;
        public short AccelZ;
        public bool Touch1Active;
        public ushort Touch1X;
        public ushort Touch1Y;
        public bool Touch2Active;
        public ushort Touch2X;
        public ushort Touch2Y;
    }

    /// <summary>
    /// Pure protocol helpers for the virtual DualSense HID device. The bridge
    /// exposes this controller to games; the gamepad test sends ordinary
    /// DualSense output reports to it and reads ordinary input reports from it,
    /// so every bridge-mode test travels through the same translation path as
    /// real game feedback.
    /// </summary>
    internal static class VirtualDualSenseProtocol
    {
        internal const int InputReportLength = 64;
        internal const int OutputReportLength = 48;
        internal const byte OutputReportId = 0x02;

        internal const byte EnableCompatibleRumble = 0x01;
        internal const byte EnableLightbar = 0x04;
        internal const byte EnableRightTrigger = 0x04;
        internal const byte EnableLeftTrigger = 0x08;

        internal const byte FaceSquare = 0x10;
        internal const byte FaceCross = 0x20;
        internal const byte FaceCircle = 0x40;
        internal const byte FaceTriangle = 0x80;

        internal const byte ShoulderL1 = 0x01;
        internal const byte ShoulderR1 = 0x02;
        internal const byte ShoulderL2 = 0x04;
        internal const byte ShoulderR2 = 0x08;
        internal const byte ShoulderCreate = 0x10;
        internal const byte ShoulderOptions = 0x20;
        internal const byte ShoulderL3 = 0x40;
        internal const byte ShoulderR3 = 0x80;

        internal const byte SystemPs = 0x01;
        internal const byte SystemTouchpad = 0x02;
        internal const byte SystemMicMute = 0x04;

        private const int RightTriggerOffset = 11;
        private const int LeftTriggerOffset = 22;

        internal static bool TryParseInput(byte[] report, int length, out VirtualDualSenseSnapshot snapshot)
        {
            snapshot = new VirtualDualSenseSnapshot();
            if (report == null || length < 54 || report.Length < length) return false;
            if (report[0] != 0x01) return false;

            snapshot.LeftX = report[1];
            snapshot.LeftY = report[2];
            snapshot.RightX = report[3];
            snapshot.RightY = report[4];
            snapshot.LeftTrigger = report[5];
            snapshot.RightTrigger = report[6];
            snapshot.Buttons1 = report[8];
            snapshot.Buttons2 = report[9];
            snapshot.Buttons3 = report[10];
            snapshot.Dpad = (byte)(report[8] & 0x0F);
            snapshot.GyroX = ReadInt16(report, 16);
            snapshot.GyroY = ReadInt16(report, 18);
            snapshot.GyroZ = ReadInt16(report, 20);
            snapshot.AccelX = ReadInt16(report, 22);
            snapshot.AccelY = ReadInt16(report, 24);
            snapshot.AccelZ = ReadInt16(report, 26);
            // DualSense USB report 0x01: bytes 33..36 and 37..40 are the two
            // touch points. Contact bit 7 means "inactive"; X is 12 bits at
            // 34..36 and Y is 12 bits at 35..37 (low nibble at the end of 35).
            snapshot.Touch1Active = (report[33] & 0x80) == 0;
            snapshot.Touch1X = (ushort)(report[34] | ((report[35] & 0x0F) << 8));
            snapshot.Touch1Y = (ushort)(((report[35] >> 4) & 0x0F) | (report[36] << 4));
            snapshot.Touch2Active = (report[37] & 0x80) == 0;
            snapshot.Touch2X = (ushort)(report[38] | ((report[39] & 0x0F) << 8));
            snapshot.Touch2Y = (ushort)(((report[39] >> 4) & 0x0F) | (report[40] << 4));
            return true;
        }

        internal static DualSenseVisualState ToVisualState(VirtualDualSenseSnapshot snapshot)
        {
            var state = new DualSenseVisualState();
            state.Connected = true;
            state.LeftTrigger = snapshot.LeftTrigger;
            state.RightTrigger = snapshot.RightTrigger;
            state.L2Btn = snapshot.LeftTrigger > 30 || (snapshot.Buttons2 & ShoulderL2) != 0;
            state.R2Btn = snapshot.RightTrigger > 30 || (snapshot.Buttons2 & ShoulderR2) != 0;
            // Scale 0..255 around 128 to the signed XInput range. Clamp before
            // casting: a full up value (raw 0 → +32768) used to wrap to -32768
            // in a short, making the stick dot jump to the opposite direction.
            state.ThumbLX = ScaleThumbAxis(snapshot.LeftX - 128);
            state.ThumbLY = ScaleThumbAxis(128 - snapshot.LeftY);
            state.ThumbRX = ScaleThumbAxis(snapshot.RightX - 128);
            state.ThumbRY = ScaleThumbAxis(128 - snapshot.RightY);

            switch (snapshot.Dpad)
            {
                case 0: state.DpadUp = true; break;
                case 1: state.DpadUp = true; state.DpadRight = true; break;
                case 2: state.DpadRight = true; break;
                case 3: state.DpadDown = true; state.DpadRight = true; break;
                case 4: state.DpadDown = true; break;
                case 5: state.DpadDown = true; state.DpadLeft = true; break;
                case 6: state.DpadLeft = true; break;
                case 7: state.DpadUp = true; state.DpadLeft = true; break;
            }

            state.Square = (snapshot.Buttons1 & FaceSquare) != 0;
            state.Cross = (snapshot.Buttons1 & FaceCross) != 0;
            state.Circle = (snapshot.Buttons1 & FaceCircle) != 0;
            state.Triangle = (snapshot.Buttons1 & FaceTriangle) != 0;
            state.L1 = (snapshot.Buttons2 & ShoulderL1) != 0;
            state.R1 = (snapshot.Buttons2 & ShoulderR1) != 0;
            state.L3 = (snapshot.Buttons2 & ShoulderL3) != 0;
            state.R3 = (snapshot.Buttons2 & ShoulderR3) != 0;
            state.Create = (snapshot.Buttons2 & ShoulderCreate) != 0;
            state.Options = (snapshot.Buttons2 & ShoulderOptions) != 0;
            state.PsButton = (snapshot.Buttons3 & SystemPs) != 0;
            state.TouchpadClick = (snapshot.Buttons3 & SystemTouchpad) != 0 || state.Create;
            state.Touch1Active = snapshot.Touch1Active;
            state.Touch1X = snapshot.Touch1X;
            state.Touch1Y = snapshot.Touch1Y;
            state.Touch2Active = snapshot.Touch2Active;
            state.Touch2X = snapshot.Touch2X;
            state.Touch2Y = snapshot.Touch2Y;
            return state;
        }

        private static short ScaleThumbAxis(int offset)
        {
            int scaled = offset * 256;
            if (scaled > short.MaxValue) scaled = short.MaxValue;
            if (scaled < short.MinValue) scaled = short.MinValue;
            return (short)scaled;
        }

        internal static GyroMotionState ToGyroState(VirtualDualSenseSnapshot snapshot)
        {
            var state = new GyroMotionState();
            state.Connected = true;
            state.GyroX = snapshot.GyroX;
            state.GyroY = snapshot.GyroY;
            state.GyroZ = snapshot.GyroZ;
            state.AccelX = snapshot.AccelX;
            state.AccelY = snapshot.AccelY;
            state.AccelZ = snapshot.AccelZ;

            // Same normalisation as the engine's test-gyro command and the
            // shared motionTilt helper (angles are scale-invariant).
            double ax = snapshot.AccelX / 10000.0;
            double ay = snapshot.AccelY / 10000.0;
            double az = snapshot.AccelZ / 10000.0;
            const double degrees = 180.0 / Math.PI;
            state.Pitch = Math.Atan2(az, Math.Sqrt(ax * ax + ay * ay)) * degrees;
            state.Roll = Math.Atan2(ax, ay) * degrees;
            return state;
        }

        internal static byte[] BuildTriggerFeedback(string side, string mode, int level, out string usedMode)
        {
            string normalized = NormalizeTriggerMode(mode);
            usedMode = normalized;
            var report = NewOutputReport();
            if (IsLeftSide(side) || IsBothSides(side))
            {
                report[1] |= EnableLeftTrigger;
                WriteEffect(report, LeftTriggerOffset, BuildTestTriggerEffect(normalized, level));
            }
            if (IsRightSide(side) || IsBothSides(side))
            {
                report[1] |= EnableRightTrigger;
                WriteEffect(report, RightTriggerOffset, BuildTestTriggerEffect(normalized, level));
            }
            return report;
        }

        internal static byte[] BuildTriggerOffFeedback(string side)
        {
            var report = NewOutputReport();
            var off = new byte[11];
            off[0] = 0x05;
            if (IsLeftSide(side) || IsBothSides(side))
            {
                report[1] |= EnableLeftTrigger;
                WriteEffect(report, LeftTriggerOffset, off);
            }
            if (IsRightSide(side) || IsBothSides(side))
            {
                report[1] |= EnableRightTrigger;
                WriteEffect(report, RightTriggerOffset, off);
            }
            return report;
        }

        internal static byte[] BuildRumbleFeedback(int left, int right)
        {
            var report = NewOutputReport();
            report[1] |= EnableCompatibleRumble;
            report[3] = (byte)ClampMotor(right);
            report[4] = (byte)ClampMotor(left);
            return report;
        }

        internal static byte[] BuildRumbleOffFeedback()
        {
            var report = NewOutputReport();
            report[1] |= EnableCompatibleRumble;
            report[3] = 0;
            report[4] = 0;
            return report;
        }

        internal static byte[] BuildRgbFeedback(byte red, byte green, byte blue)
        {
            var report = NewOutputReport();
            report[2] |= EnableLightbar;
            report[45] = red;
            report[46] = green;
            report[47] = blue;
            return report;
        }

        /// <summary>
        /// Safe baseline used by "reset all effects": release both triggers, stop
        /// rumble and restore the standard PlayStation blue lightbar.
        /// </summary>
        internal static byte[] BuildResetFeedback()
        {
            var report = BuildTriggerOffFeedback("both");
            report[1] |= EnableCompatibleRumble;
            report[2] |= EnableLightbar;
            report[3] = 0;
            report[4] = 0;
            report[45] = 0;
            report[46] = 55;
            report[47] = 145;
            return report;
        }

        internal static string NormalizeTriggerMode(string mode)
        {
            string value = (mode ?? string.Empty).Trim().ToLowerInvariant();
            switch (value)
            {
                case "weapon":
                case "break":
                case "sniper":
                case "snap":
                case "pistol":
                case "shotgun":
                case "sniperrifle":
                case "sword":
                case "blade":
                case "dagger":
                case "axe":
                case "club":
                    return "weapon";
                case "vibration":
                case "rattle":
                case "recoil":
                case "machinegun":
                case "rifle":
                case "smg":
                case "submachinegun":
                case "lmg":
                case "lightmachinegun":
                    return "vibration";
                case "bow":
                    return "bow";
                default:
                    return "resistance";
            }
        }

        internal static bool IsTriggerPreset(string mode)
        {
            string value = (mode ?? string.Empty).Trim().ToLowerInvariant();
            switch (value)
            {
                case "machinegun":
                case "rifle":
                case "smg":
                case "submachinegun":
                case "lmg":
                case "lightmachinegun":
                case "pistol":
                case "shotgun":
                case "sniperrifle":
                case "sword":
                case "blade":
                case "dagger":
                case "axe":
                case "club":
                    return true;
                default:
                    return false;
            }
        }

        private static byte[] NewOutputReport()
        {
            var report = new byte[OutputReportLength];
            report[0] = OutputReportId;
            return report;
        }

        private static void WriteEffect(byte[] report, int offset, byte[] effect)
        {
            for (int index = 0; index < 11 && index < effect.Length; index++)
            {
                report[offset + index] = effect[index];
            }
        }

        // Mirrors makeApex6TestTriggerEffect() for the four base modes. These
        // are ordinary DualSense trigger-effect packets; the running bridge
        // translates them exactly as it translates a game's feedback.
        private static byte[] BuildTestTriggerEffect(string mode, int level)
        {
            int clampedLevel = Math.Max(1, Math.Min(4, level));
            int[] strengthByLevel = { 2, 4, 6, 8 };
            int strength = strengthByLevel[clampedLevel - 1];
            var bytes = new byte[11];
            switch (mode)
            {
                case "weapon":
                {
                    bytes[0] = 0x25;
                    SetZoneMask(bytes, (1 << 2) | (1 << 6));
                    bytes[3] = (byte)(strength - 1);
                    break;
                }
                case "vibration":
                {
                    bytes[0] = 0x26;
                    int mask = 0;
                    var strengths = new int[10];
                    for (int zone = 1; zone < 10; zone++)
                    {
                        strengths[zone] = strength;
                        mask |= 1 << zone;
                    }
                    SetZoneMask(bytes, mask);
                    PackZoneStrengths(bytes, strengths);
                    bytes[9] = 130;
                    break;
                }
                case "bow":
                {
                    bytes[0] = 0x22;
                    SetZoneMask(bytes, (1 << 1) | (1 << 7));
                    int snap = Math.Min(8, strength + 3);
                    bytes[3] = (byte)((strength - 1) | ((snap - 1) << 3));
                    break;
                }
                default:
                {
                    bytes[0] = 0x21;
                    int mask = 0;
                    var strengths = new int[10];
                    const int first = 1;
                    const int last = 9;
                    int span = last - first;
                    for (int zone = first; zone <= last; zone++)
                    {
                        strengths[zone] = 1 + ((strength - 1) * (zone - first) + span / 2) / span;
                        mask |= 1 << zone;
                    }
                    SetZoneMask(bytes, mask);
                    PackZoneStrengths(bytes, strengths);
                    break;
                }
            }
            return bytes;
        }

        private static void SetZoneMask(byte[] bytes, int mask)
        {
            bytes[1] = (byte)(mask & 0xFF);
            bytes[2] = (byte)((mask >> 8) & 0xFF);
        }

        private static void PackZoneStrengths(byte[] bytes, int[] strengths)
        {
            uint packed = 0;
            for (int zone = 0; zone < 10; zone++)
            {
                if (strengths[zone] == 0) continue;
                packed |= (uint)(strengths[zone] - 1) << (zone * 3);
            }
            bytes[3] = (byte)(packed & 0xFF);
            bytes[4] = (byte)((packed >> 8) & 0xFF);
            bytes[5] = (byte)((packed >> 16) & 0xFF);
            bytes[6] = (byte)((packed >> 24) & 0xFF);
        }

        private static bool IsLeftSide(string side)
        {
            string value = (side ?? string.Empty).Trim().ToLowerInvariant();
            return value == "lt" || value == "left" || value == "l2";
        }

        private static bool IsRightSide(string side)
        {
            string value = (side ?? string.Empty).Trim().ToLowerInvariant();
            return value == "rt" || value == "right" || value == "r2";
        }

        private static bool IsBothSides(string side)
        {
            string value = (side ?? string.Empty).Trim().ToLowerInvariant();
            return value.Length == 0 || value == "both";
        }

        private static int ClampMotor(int value)
        {
            return Math.Max(0, Math.Min(255, value));
        }

        private static short ReadInt16(byte[] data, int offset)
        {
            return (short)(data[offset] | (data[offset + 1] << 8));
        }
    }

    /// <summary>
    /// Finds the virtual DualSense HID gamepad created by the active bridge and
    /// keeps a small read thread alive. Output reports go through a separate
    /// write handle so feedback tests work while the reader is blocked waiting
    /// for the next input report.
    /// </summary>
    internal sealed class VirtualDualSenseBridgeClient : IDisposable
    {
        private const uint GenericRead = 0x80000000;
        private const uint GenericWrite = 0x40000000;
        private const uint FileShareRead = 0x00000001;
        private const uint FileShareWrite = 0x00000002;
        private const uint OpenExisting = 3;
        private const int DigcfPresent = 0x00000002;
        private const int DigcfDeviceInterface = 0x00000010;
        private const int ErrorNoMoreItems = 259;

        private readonly object stateLock = new object();
        private readonly object writeLock = new object();
        private readonly object openLock = new object();
        private Thread readThread;
        private volatile bool stopRequested;
        private FileStream readStream;
        private FileStream writeStream;
        private VirtualDualSenseSnapshot latestSnapshot;
        private long latestTimestamp;
        private long lastOpenAttempt;
        private string lastError;

        public string LastError
        {
            get { lock (stateLock) { return lastError; } }
        }

        public bool HasFreshInput(int maximumAgeMilliseconds)
        {
            lock (stateLock)
            {
                if (latestTimestamp == 0) return false;
                long age = Stopwatch.GetTimestamp() - latestTimestamp;
                return age <= Stopwatch.Frequency * (long)maximumAgeMilliseconds / 1000L;
            }
        }

        public bool TryGetSnapshot(out VirtualDualSenseSnapshot snapshot, int maximumAgeMilliseconds)
        {
            snapshot = new VirtualDualSenseSnapshot();
            lock (stateLock)
            {
                if (latestTimestamp == 0) return false;
                long age = Stopwatch.GetTimestamp() - latestTimestamp;
                if (age > Stopwatch.Frequency * (long)maximumAgeMilliseconds / 1000L) return false;
                snapshot = latestSnapshot;
                snapshot.TimestampTicks = latestTimestamp;
                return true;
            }
        }

        public void Start()
        {
            stopRequested = false;
            readThread = new Thread(ReadLoop);
            readThread.IsBackground = true;
            readThread.Name = "ApexSenseBridge Virtual DualSense reader";
            readThread.Start();
        }

        /// <summary>
        /// Waits briefly for the background reader to connect. UI actions call
        /// this only when PollInputState has not already obtained a snapshot.
        /// </summary>
        public bool WaitForInput(int timeoutMilliseconds)
        {
            var watch = Stopwatch.StartNew();
            while (watch.ElapsedMilliseconds < timeoutMilliseconds)
            {
                if (HasFreshInput(1000)) return true;
                Thread.Sleep(25);
            }
            return HasFreshInput(1000);
        }

        public bool Send(byte[] report)
        {
            if (report == null || report.Length == 0) return false;
            lock (writeLock)
            {
                if (writeStream == null) return false;
                try
                {
                    writeStream.Write(report, 0, report.Length);
                    writeStream.Flush();
                    lock (stateLock) { lastError = null; }
                    return true;
                }
                catch (Exception ex)
                {
                    lock (stateLock) { lastError = ex.Message; }
                    CloseWriteStream();
                    return false;
                }
            }
        }

        private void ReadLoop()
        {
            var buffer = new byte[VirtualDualSenseProtocol.InputReportLength];
            while (!stopRequested)
            {
                try
                {
                    FileStream reader;
                    lock (openLock) { reader = readStream; }
                    if (reader == null)
                    {
                        TryOpenDevice();
                        if (readStream == null)
                        {
                            Thread.Sleep(300);
                            continue;
                        }
                        continue;
                    }

                    int length = reader.Read(buffer, 0, buffer.Length);
                    if (length <= 0)
                    {
                        CloseReadStream();
                        Thread.Sleep(100);
                        continue;
                    }

                    VirtualDualSenseSnapshot snapshot;
                    if (!VirtualDualSenseProtocol.TryParseInput(buffer, length, out snapshot)) continue;
                    long timestamp = Stopwatch.GetTimestamp();
                    lock (stateLock)
                    {
                        latestSnapshot = snapshot;
                        latestTimestamp = timestamp;
                    }
                }
                catch (Exception ex)
                {
                    if (stopRequested) break;
                    lock (stateLock) { lastError = ex.Message; }
                    CloseReadStream();
                    Thread.Sleep(300);
                }
            }
        }

        private void TryOpenDevice()
        {
            long now = Stopwatch.GetTimestamp();
            if (now - lastOpenAttempt < Stopwatch.Frequency / 2) return;
            lastOpenAttempt = now;

            try
            {
                string path;
                int inLength;
                int outLength;
                string error;
                if (!FindVirtualDualSenseHid(out path, out inLength, out outLength, out error))
                {
                    lock (stateLock) { lastError = error; }
                    return;
                }

                SafeFileHandle readHandle = CreateFile(path, GenericRead, FileShareRead | FileShareWrite,
                    IntPtr.Zero, OpenExisting, 0, IntPtr.Zero);
                if (readHandle.IsInvalid)
                {
                    int code = Marshal.GetLastWin32Error();
                    readHandle.Dispose();
                    lock (stateLock) { lastError = "Cannot open the virtual DualSense input (Win32 error " + code + ")."; }
                    return;
                }

                SafeFileHandle writeHandle = CreateFile(path, GenericWrite, FileShareRead | FileShareWrite,
                    IntPtr.Zero, OpenExisting, 0, IntPtr.Zero);
                if (writeHandle.IsInvalid)
                {
                    int code = Marshal.GetLastWin32Error();
                    writeHandle.Dispose();
                    readHandle.Dispose();
                    lock (stateLock) { lastError = "Cannot open the virtual DualSense feedback channel (Win32 error " + code + ")."; }
                    return;
                }

                var reader = new FileStream(readHandle, FileAccess.Read, inLength, false);
                var writer = new FileStream(writeHandle, FileAccess.Write, outLength, false);
                lock (openLock)
                {
                    readStream = reader;
                }
                lock (writeLock) { writeStream = writer; }
                lock (stateLock) { lastError = null; }
            }
            catch (Exception ex)
            {
                lock (stateLock) { lastError = ex.Message; }
            }
        }

        private void CloseReadStream()
        {
            FileStream reader;
            lock (openLock)
            {
                reader = readStream;
                readStream = null;
            }
            if (reader != null)
            {
                try { reader.Dispose(); } catch { }
            }
        }

        private void CloseWriteStream()
        {
            FileStream writer;
            lock (writeLock)
            {
                writer = writeStream;
                writeStream = null;
            }
            if (writer != null)
            {
                try { writer.Dispose(); } catch { }
            }
        }

        private void CloseStreams()
        {
            CloseReadStream();
            CloseWriteStream();
        }

        public void Dispose()
        {
            stopRequested = true;
            CloseStreams();
            var thread = readThread;
            readThread = null;
            if (thread != null && thread.IsAlive)
            {
                try { thread.Join(700); } catch { }
            }
        }

        private static bool FindVirtualDualSenseHid(out string path, out int inputLength,
            out int outputLength, out string error)
        {
            path = null;
            inputLength = VirtualDualSenseProtocol.InputReportLength;
            outputLength = VirtualDualSenseProtocol.OutputReportLength;
            error = "The virtual DualSense controller is not available.";
            Guid hidGuid;
            HidD_GetHidGuid(out hidGuid);
            IntPtr set = SetupDiGetClassDevs(ref hidGuid, IntPtr.Zero, IntPtr.Zero,
                DigcfPresent | DigcfDeviceInterface);
            if (set == new IntPtr(-1))
            {
                error = "HID device enumeration failed.";
                return false;
            }

            try
            {
                for (int index = 0; ; index++)
                {
                    var interfaceData = new SP_DEVICE_INTERFACE_DATA();
                    interfaceData.cbSize = Marshal.SizeOf(typeof(SP_DEVICE_INTERFACE_DATA));
                    if (!SetupDiEnumDeviceInterfaces(set, IntPtr.Zero, ref hidGuid, index, ref interfaceData))
                    {
                        if (Marshal.GetLastWin32Error() == ErrorNoMoreItems) break;
                        continue;
                    }

                    int required = 0;
                    var devInfo = new SP_DEVINFO_DATA();
                    devInfo.cbSize = Marshal.SizeOf(typeof(SP_DEVINFO_DATA));
                    SetupDiGetDeviceInterfaceDetailWithInfo(set, ref interfaceData, IntPtr.Zero, 0,
                        out required, ref devInfo);
                    if (required <= 0) continue;
                    IntPtr buffer = Marshal.AllocHGlobal(required);
                    try
                    {
                        // SetupAPI.h packs this structure to 1 byte on 32-bit
                        // Windows: DWORD cbSize + WCHAR DevicePath[1] = 6.
                        // The Tray is a 32-bit process, so using the usual
                        // x86-ANSI value (5) makes the API reject the buffer.
                        Marshal.WriteInt32(buffer, IntPtr.Size == 8 ? 8 : 6);
                        if (!SetupDiGetDeviceInterfaceDetailWithInfo(set, ref interfaceData, buffer, required,
                                out required, ref devInfo))
                        {
                            continue;
                        }
                        string candidate = Marshal.PtrToStringUni(IntPtr.Add(buffer, 4));
                        if (string.IsNullOrEmpty(candidate)) continue;
                        string lower = candidate.ToLowerInvariant();
                        if (lower.IndexOf("vid_054c", StringComparison.Ordinal) < 0 ||
                            lower.IndexOf("pid_0ce6", StringComparison.Ordinal) < 0)
                        {
                            continue;
                        }
                        // Prefer a DualSense that sits behind the USBIP filter
                        // (the bridge's virtual controller). A real DualSense
                        // must not be captured as the test target.
                        if (!IsUsbipAttached(set, ref devInfo)) continue;
                        if (!IsGamepadInterface(candidate, out inputLength, out outputLength)) continue;
                        path = candidate;
                        error = null;
                        return true;
                    }
                    finally
                    {
                        Marshal.FreeHGlobal(buffer);
                    }
                }
            }
            finally
            {
                SetupDiDestroyDeviceInfoList(set);
            }

            error = "The virtual DualSense controller is not available. Start the bridge and wait for its controller to connect.";
            return false;
        }

        private static bool IsUsbipAttached(IntPtr deviceInfoSet, ref SP_DEVINFO_DATA devInfo)
        {
            try
            {
                var instanceId = new StringBuilder(512);
                int required;
                if (!SetupDiGetDeviceInstanceId(deviceInfoSet, ref devInfo, instanceId,
                        instanceId.Capacity, out required))
                {
                    return false;
                }
                uint devInst;
                if (CM_Locate_DevNode(out devInst, instanceId.ToString(), 0) != 0) return false;
                for (int depth = 0; depth < 6; depth++)
                {
                    uint parent;
                    if (CM_Get_Parent(out parent, devInst, 0) != 0) break;
                    devInst = parent;
                    string stack;
                    if (TryGetDeviceStack(devInst, out stack) &&
                        stack.IndexOf("usbip", StringComparison.OrdinalIgnoreCase) >= 0)
                    {
                        return true;
                    }
                }
            }
            catch
            {
            }
            return false;
        }

        private static bool TryGetDeviceStack(uint devInst, out string stack)
        {
            stack = null;
            var key = new DEVPROPKEY
            {
                FormatId = new Guid("540b947e-8b40-45bc-a8a2-6a0b894cbda2"),
                PropertyId = 14,
            };
            uint type;
            uint size = 2048;
            var buffer = new byte[size];
            if (CM_Get_DevNode_Property(devInst, ref key, out type, buffer, ref size, 0) != 0)
                return false;
            if (size == 0 || size > buffer.Length) return false;
            stack = Encoding.Unicode.GetString(buffer, 0, (int)size);
            return true;
        }

        private static bool IsGamepadInterface(string candidate, out int inputLength, out int outputLength)
        {
            inputLength = VirtualDualSenseProtocol.InputReportLength;
            outputLength = VirtualDualSenseProtocol.OutputReportLength;
            SafeFileHandle handle = CreateFile(candidate, 0, FileShareRead | FileShareWrite,
                IntPtr.Zero, OpenExisting, 0, IntPtr.Zero);
            if (handle.IsInvalid)
            {
                handle.Dispose();
                return false;
            }
            try
            {
                IntPtr preparsed = IntPtr.Zero;
                if (!HidD_GetPreparsedData(handle, out preparsed)) return false;
                try
                {
                    var caps = new HIDP_CAPS();
                    if (HidP_GetCaps(preparsed, ref caps) != 0x00110000) return false;
                    if (caps.UsagePage != 1 || caps.Usage != 5) return false;
                    if (caps.InputReportByteLength > 0) inputLength = caps.InputReportByteLength;
                    if (caps.OutputReportByteLength > 0) outputLength = caps.OutputReportByteLength;
                    return true;
                }
                finally
                {
                    HidD_FreePreparsedData(preparsed);
                }
            }
            finally
            {
                handle.Dispose();
            }
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct SP_DEVICE_INTERFACE_DATA
        {
            public int cbSize;
            public Guid InterfaceClassGuid;
            public int Flags;
            public IntPtr Reserved;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct SP_DEVINFO_DATA
        {
            public int cbSize;
            public Guid ClassGuid;
            public uint DevInst;
            public IntPtr Reserved;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct DEVPROPKEY
        {
            public Guid FormatId;
            public uint PropertyId;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct HIDP_CAPS
        {
            public ushort Usage;
            public ushort UsagePage;
            public ushort InputReportByteLength;
            public ushort OutputReportByteLength;
            public ushort FeatureReportByteLength;
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 17)]
            public ushort[] Reserved;
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 20)]
            public ushort[] Reserved2;
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 20)]
            public ushort[] Reserved3;
        }

        [DllImport("hid.dll")]
        private static extern void HidD_GetHidGuid(out Guid interfaceClassGuid);

        [DllImport("hid.dll", SetLastError = true)]
        private static extern bool HidD_GetPreparsedData(SafeFileHandle device, out IntPtr preparsedData);

        [DllImport("hid.dll", SetLastError = true)]
        private static extern bool HidD_FreePreparsedData(IntPtr preparsedData);

        [DllImport("hid.dll", SetLastError = true)]
        private static extern int HidP_GetCaps(IntPtr preparsedData, ref HIDP_CAPS capabilities);

        [DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        private static extern IntPtr SetupDiGetClassDevs(ref Guid classGuid, IntPtr enumerator,
            IntPtr hwndParent, int flags);

        [DllImport("setupapi.dll", SetLastError = true)]
        private static extern bool SetupDiEnumDeviceInterfaces(IntPtr deviceInfoSet, IntPtr deviceInfo,
            ref Guid interfaceClassGuid, int memberIndex, ref SP_DEVICE_INTERFACE_DATA deviceInterfaceData);

        [DllImport("setupapi.dll", EntryPoint = "SetupDiGetDeviceInterfaceDetailW",
            CharSet = CharSet.Unicode, SetLastError = true)]
        private static extern bool SetupDiGetDeviceInterfaceDetailWithInfo(IntPtr deviceInfoSet,
            ref SP_DEVICE_INTERFACE_DATA deviceInterfaceData, IntPtr deviceInterfaceDetailData,
            int deviceInterfaceDetailDataSize, out int requiredSize, ref SP_DEVINFO_DATA deviceInfoData);

        [DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        private static extern bool SetupDiGetDeviceInstanceId(IntPtr deviceInfoSet,
            ref SP_DEVINFO_DATA deviceInfoData, StringBuilder deviceInstanceId, int deviceInstanceIdSize,
            out int requiredSize);

        [DllImport("setupapi.dll")]
        private static extern bool SetupDiDestroyDeviceInfoList(IntPtr deviceInfoSet);

        [DllImport("cfgmgr32.dll", CharSet = CharSet.Unicode)]
        private static extern int CM_Locate_DevNode(out uint devInst, string deviceId, uint flags);

        [DllImport("cfgmgr32.dll")]
        private static extern int CM_Get_Parent(out uint parentDevInst, uint devInst, uint flags);

        [DllImport("cfgmgr32.dll", CharSet = CharSet.Unicode)]
        private static extern int CM_Get_DevNode_Property(uint devInst, ref DEVPROPKEY propertyKey,
            out uint propertyType, byte[] propertyBuffer, ref uint propertyBufferSize, uint flags);

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        private static extern SafeFileHandle CreateFile(string fileName, uint desiredAccess,
            uint shareMode, IntPtr securityAttributes, uint creationDisposition,
            uint flagsAndAttributes, IntPtr templateFile);
    }
}
