using ApexSenseBridge.Common;
using ApexSenseBridgeTray.Common;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Text;
using System.Threading;
using System.Web.Script.Serialization;

namespace ApexSenseBridgeTray.Services
{
    public sealed class ControllerBatteryInfo
    {
        public bool Known { get; set; }
        public int Percent { get; set; }
        public bool Charging { get; set; }
        public int ChargingStatus { get; set; }
    }

    public sealed class FirmwareUpdateService
    {
        private const string DeviceCodeApex6 = "k6";
        private const string DeviceCodeApex5 = "k5";
        private const int EngineTimeoutMilliseconds = 8000;
        /// <summary>
        /// Reads the controller's battery/charging state locally (no cloud). The
        /// dashboard calls this only while its window is active: on activation,
        /// once every 15 minutes, and on a click on the battery pill.
        /// Returns null when the read failed; Known=false when the controller
        /// answered but does not report a battery level.
        /// </summary>
        internal ControllerBatteryInfo ReadBattery()
        {
            for (int attempt = 0; attempt < 2; attempt++)
            {
                try
                {
                    bool unsupported;
                    string error;
                    EngineFirmwareInfo info = ReadEngineFirmware(out unsupported, out error);
                    if (info != null)
                    {
                        if (!info.HasBattery)
                            return new ControllerBatteryInfo { Known = false };
                        return new ControllerBatteryInfo
                        {
                            Known = true,
                            Percent = Math.Max(0, Math.Min(100, info.BatteryPercent)),
                            Charging = info.Charging,
                            ChargingStatus = info.ChargingStatus
                        };
                    }
                    if (unsupported) return null;
                }
                catch { }
                if (attempt == 0) Thread.Sleep(200);
            }
            return null;
        }

        private sealed class EngineFirmwareInfo
        {
            public string Model;
            public string DeviceCode;
            public int DeviceType;
            public string MainVersion;
            public string LedVersion;
            public bool HasBattery;
            public int BatteryPercent;
            public bool Charging;
            public int ChargingStatus;
        }

        private static EngineFirmwareInfo ReadEngineFirmware(out bool unsupported, out string error)
        {
            unsupported = false;
            error = null;
            try
            {
                // Prefer the engine shipped next to the Tray assembly; this
                // also makes a side-by-side probe use its own copy instead of
                // an older registered installation.
                string colocated = null;
                try
                {
                    string assemblyDirectory = Path.GetDirectoryName(typeof(FirmwareUpdateService).Assembly.Location);
                    if (!string.IsNullOrWhiteSpace(assemblyDirectory))
                        colocated = Path.Combine(assemblyDirectory, "ApexSenseBridge.exe");
                }
                catch { }
                string engine = InstallLocator.ResolveEngine(colocated);
                if (string.IsNullOrWhiteSpace(engine) || !File.Exists(engine))
                {
                    error = "Engine executable not found.";
                    return null;
                }

                var startInfo = new ProcessStartInfo(engine, "firmware-info --json")
                {
                    UseShellExecute = false,
                    CreateNoWindow = true,
                    WindowStyle = ProcessWindowStyle.Hidden,
                    WorkingDirectory = Path.GetDirectoryName(engine),
                    RedirectStandardOutput = true,
                    RedirectStandardError = true,
                    StandardOutputEncoding = Encoding.UTF8,
                    StandardErrorEncoding = Encoding.UTF8
                };
                string stdout = null;
                string stderr = null;
                int exitCode = -1;
                using (var process = new Process { StartInfo = startInfo })
                {
                    process.Start();
                    var stdoutTask = process.StandardOutput.ReadToEndAsync();
                    var stderrTask = process.StandardError.ReadToEndAsync();
                    if (!process.WaitForExit(EngineTimeoutMilliseconds))
                    {
                        try { process.Kill(); } catch { }
                        error = "Controller did not answer the firmware query in time.";
                        return null;
                    }
                    stdout = stdoutTask.GetAwaiter().GetResult();
                    stderr = stderrTask.GetAwaiter().GetResult();
                    exitCode = process.ExitCode;
                }

                var serializer = new JavaScriptSerializer { MaxJsonLength = int.MaxValue };
                string trimmed = (stdout ?? string.Empty).Trim();
                int start = trimmed.IndexOf('{');
                int end = trimmed.LastIndexOf('}');
                if (start < 0 || end <= start)
                {
                    error = (stderr ?? string.Empty).Trim();
                    return null;
                }

                var root = serializer.Deserialize<Dictionary<string, object>>(trimmed.Substring(start, end - start + 1));
                if (root == null)
                {
                    error = "Invalid firmware query response.";
                    return null;
                }

                bool ok = ReadBool(root, "ok");
                if (!ok)
                {
                    string code = ReadString(root, "error");
                    if (string.Equals(code, "unsupported_model", StringComparison.OrdinalIgnoreCase))
                    {
                        unsupported = true;
                        return null;
                    }
                    error = code ?? ((stderr ?? string.Empty).Trim());
                    return null;
                }

                var info = new EngineFirmwareInfo();
                info.DeviceType = ReadInt(root, "deviceType");
                info.Model = ReadString(root, "model") ?? string.Empty;
                if (string.Equals(info.Model, "apex6", StringComparison.OrdinalIgnoreCase))
                    info.DeviceCode = DeviceCodeApex6;
                else if (string.Equals(info.Model, "apex5", StringComparison.OrdinalIgnoreCase))
                    info.DeviceCode = DeviceCodeApex5;
                else
                {
                    unsupported = true;
                    return null;
                }
                info.HasBattery = ReadBool(root, "hasBattery");
                info.BatteryPercent = ReadInt(root, "batteryPercent");
                info.Charging = ReadBool(root, "charging");
                info.ChargingStatus = ReadInt(root, "chargingStatus");
                var firmware = root.ContainsKey("firmware") ? root["firmware"] as Dictionary<string, object> : null;
                if (firmware != null)
                {
                    info.MainVersion = ReadString(firmware, "mainVersion");
                    info.LedVersion = ReadString(firmware, "ledVersion");
                    if (string.IsNullOrWhiteSpace(info.MainVersion))
                    {
                        int raw = ReadInt(firmware, "main");
                        if (raw > 0) info.MainVersion = DottedNibbles(raw);
                    }
                }
                if (string.IsNullOrWhiteSpace(info.MainVersion))
                {
                    error = "The controller did not report a firmware version.";
                    return null;
                }
                // Belt-and-braces model/device-type validation (APEX 6 Pro:
                // 150/152; APEX 5: 128/129/133/134/135/136).
                if (info.DeviceCode == DeviceCodeApex6)
                {
                    if (info.DeviceType != 150 && info.DeviceType != 152) { unsupported = true; return null; }
                }
                else if (info.DeviceCode == DeviceCodeApex5)
                {
                    if (info.DeviceType != 128 && info.DeviceType != 129 &&
                        info.DeviceType != 133 && info.DeviceType != 134 &&
                        info.DeviceType != 135 && info.DeviceType != 136)
                    {
                        unsupported = true;
                        return null;
                    }
                }
                else
                {
                    unsupported = true;
                    return null;
                }
                return info;
            }
            catch (Exception ex)
            {
                error = ex.Message;
                return null;
            }
        }

        private static string DottedNibbles(int raw)
        {
            raw &= 0xFFFF;
            return string.Format("{0}.{1}.{2}.{3}",
                (raw >> 12) & 0xF, (raw >> 8) & 0xF, (raw >> 4) & 0xF, raw & 0xF);
        }

        private static string ReadString(Dictionary<string, object> dict, string key)
        {
            if (dict == null || !dict.ContainsKey(key) || dict[key] == null) return null;
            return dict[key].ToString();
        }

        private static int ReadInt(Dictionary<string, object> dict, string key)
        {
            if (dict == null || !dict.ContainsKey(key) || dict[key] == null) return 0;
            try { return Convert.ToInt32(dict[key]); } catch { return 0; }
        }

        private static bool ReadBool(Dictionary<string, object> dict, string key)
        {
            if (dict == null || !dict.ContainsKey(key) || dict[key] == null) return false;
            try { return Convert.ToBoolean(dict[key]); } catch { return false; }
        }

    }
}
