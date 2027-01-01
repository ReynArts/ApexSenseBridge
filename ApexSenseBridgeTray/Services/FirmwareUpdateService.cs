using ApexSenseBridge.Common;
using ApexSenseBridgeTray.Common;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Net;
using System.Text;
using System.Threading;
using System.Web.Script.Serialization;

namespace ApexSenseBridgeTray.Services
{
    public enum FirmwareCheckStatus
    {
        UpdateAvailable,
        UpToDate,
        BridgeActive,
        NoController,
        Unsupported,
        Error
    }

    public sealed class FirmwareUpdateResult
    {
        public FirmwareCheckStatus Status { get; set; }
        public string CurrentVersion { get; set; }
        public string LatestVersion { get; set; }
        public string ReleaseNotes { get; set; }
        public string ErrorDetail { get; set; }
        public string SpaceStationPath { get; set; }
        public bool IsScreenUpdate { get; set; }
        public int DeviceType { get; set; }
        public bool HasSpaceStation
        {
            get { return !string.IsNullOrWhiteSpace(SpaceStationPath) && File.Exists(SpaceStationPath); }
        }
    }

    /// <summary>
    /// Checks whether Flydigi has a newer firmware for the connected APEX 5 or
    /// APEX 6 Pro.
    ///
    /// The current version is read from the controller by the engine's
    /// `firmware-info --json` command (APEX 6 GetInfo report: main firmware is
    /// encoded as four hex nibbles, e.g. 0x9086 = 9.0.8.6). The available
    /// version is queried from the same cloud endpoint Space Station uses for
    /// its Firmware Update page: POST https://api.flydigi.com/pc/Update/firmware.
    /// That endpoint returns main_chip:null when the supplied version is
    /// already the latest one, or main_chip {version, info, url, is_push} when
    /// a newer firmware exists.
    /// </summary>
    public sealed class FirmwareUpdateService
    {
        private const string ApiBaseUrl = "https://api.flydigi.com/pc";
        private const string SpaceStationUrl = "https://space_station.flydigi.com/";
        private const string SpaceStationAppVersion = "4.2.3.1";
        private const string DeviceCodeApex6 = "k6";
        private const string DeviceCodeApex5 = "k5";
        private const int EngineAttempts = 3;
        private const int EngineTimeoutMilliseconds = 8000;
        private const int HttpTimeoutMilliseconds = 15000;
        private readonly Func<bool> bridgeBusy;

        public FirmwareUpdateService(Func<bool> bridgeBusy = null)
        {
            this.bridgeBusy = bridgeBusy;
            SpaceStationPath = FindSpaceStationExecutable();
        }

        public string SpaceStationPath { get; private set; }
        public string SpaceStationWebUrl { get { return SpaceStationUrl; } }

        /// <summary>
        /// Runs the full check synchronously. Intended to be called from a
        /// background task; the dialog awaits Task.Run(Check).
        /// The optional version override is for diagnostics/tests only.
        /// </summary>
        internal FirmwareUpdateResult Check(string currentVersionOverride = null)
        {
            var result = new FirmwareUpdateResult
            {
                SpaceStationPath = SpaceStationPath,
                Status = FirmwareCheckStatus.Error
            };

            if (bridgeBusy != null && bridgeBusy())
            {
                result.Status = FirmwareCheckStatus.BridgeActive;
                return result;
            }

            EngineFirmwareInfo device = null;
            string lastError = null;
            for (int attempt = 0; attempt < EngineAttempts; attempt++)
            {
                if (bridgeBusy != null && bridgeBusy())
                {
                    result.Status = FirmwareCheckStatus.BridgeActive;
                    return result;
                }
                bool unsupported;
                string error;
                device = ReadEngineFirmware(result, out unsupported, out error);
                if (device != null) break;
                if (unsupported)
                {
                    result.Status = FirmwareCheckStatus.Unsupported;
                    return result;
                }
                lastError = error;
                if (attempt + 1 < EngineAttempts) Thread.Sleep(250);
            }

            if (device == null)
            {
                result.Status = FirmwareCheckStatus.NoController;
                result.ErrorDetail = lastError;
                return result;
            }

            result.DeviceType = device.DeviceType;
            result.CurrentVersion = !string.IsNullOrWhiteSpace(currentVersionOverride)
                ? currentVersionOverride.Trim()
                : device.MainVersion;
            if (string.IsNullOrWhiteSpace(result.CurrentVersion) ||
                string.Equals(result.CurrentVersion, "0.0.0.0", StringComparison.Ordinal))
            {
                result.Status = FirmwareCheckStatus.Error;
                result.ErrorDetail = "The controller did not report a main firmware version.";
                return result;
            }

            return QueryCloud(device, result.CurrentVersion, result);
        }

        /// <summary>
        /// Reads only the current main firmware version from the controller (no
        /// cloud request). Used by the dashboard header pill, which displays the
        /// installed version, e.g. 9.0.8.6 (APEX 6 Pro) or 7.0.4.5 (APEX 5).
        /// Returns null when the controller is absent/busy or reports no version.
        /// </summary>
        internal string ReadCurrentVersion()
        {
            for (int attempt = 0; attempt < 2; attempt++)
            {
                try
                {
                    bool unsupported;
                    string error;
                    EngineFirmwareInfo info = ReadEngineFirmware(new FirmwareUpdateResult(), out unsupported, out error);
                    if (info != null && !string.IsNullOrWhiteSpace(info.MainVersion)) return info.MainVersion.Trim();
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

        private static EngineFirmwareInfo ReadEngineFirmware(FirmwareUpdateResult result,
            out bool unsupported, out string error)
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

        private FirmwareUpdateResult QueryCloud(EngineFirmwareInfo device, string currentVersion,
            FirmwareUpdateResult result)
        {
            try
            {
                try { ServicePointManager.SecurityProtocol |= SecurityProtocolType.Tls12; } catch { }
                string url = ApiBaseUrl + "/Update/firmware";
                var payload = new Dictionary<string, object>
                {
                    { "device_code", device.DeviceCode },
                    { "device_id", device.DeviceType },
                    { "app_version", SpaceStationAppVersion },
                    { "main_chip", currentVersion },
                    // APEX 5 has no separate LED/screen chip; only APEX 6 Pro
                    // reports a ledVersion/screen component.
                    { "led_chip", device.DeviceCode == DeviceCodeApex6 ? (device.LedVersion ?? string.Empty) : string.Empty }
                };
                string body = new JavaScriptSerializer().Serialize(payload);
                byte[] bytes = Encoding.UTF8.GetBytes(body);

                var request = (HttpWebRequest)WebRequest.Create(url);
                request.Method = "POST";
                request.ContentType = "application/json";
                request.Accept = "application/json";
                request.UserAgent = "ApexSenseBridge/1.2.0";
                request.Timeout = HttpTimeoutMilliseconds;
                request.ReadWriteTimeout = HttpTimeoutMilliseconds;
                request.Headers["appversion"] = SpaceStationAppVersion;
                // The Flydigi API localizes release notes via this header. It
                // has no Russian localization, so ask for English (more useful
                // than the Chinese default) and keep the original notes.
                request.Headers["language"] = "en";
                request.ContentLength = bytes.Length;
                using (Stream requestStream = request.GetRequestStream())
                {
                    requestStream.Write(bytes, 0, bytes.Length);
                }

                string responseText;
                using (var response = (HttpWebResponse)request.GetResponse())
                using (var reader = new StreamReader(response.GetResponseStream(), Encoding.UTF8))
                {
                    responseText = reader.ReadToEnd();
                }

                var serializer = new JavaScriptSerializer { MaxJsonLength = int.MaxValue };
                var root = serializer.Deserialize<Dictionary<string, object>>(responseText);
                if (root == null)
                {
                    result.Status = FirmwareCheckStatus.Error;
                    result.ErrorDetail = "Empty answer from the Flydigi firmware service.";
                    return result;
                }
                int code = ReadInt(root, "code");
                if (code != 0 && code != 200)
                {
                    result.Status = FirmwareCheckStatus.Error;
                    result.ErrorDetail = ReadString(root, "message") ?? ("API code " + code);
                    return result;
                }
                var data = root.ContainsKey("data") ? root["data"] as Dictionary<string, object> : null;
                var chipList = data != null && data.ContainsKey("chip_list")
                    ? data["chip_list"] as Dictionary<string, object>
                    : null;
                if (chipList == null)
                {
                    result.Status = FirmwareCheckStatus.Error;
                    result.ErrorDetail = "The Flydigi firmware service returned no chip list.";
                    return result;
                }

                var main = chipList.ContainsKey("main_chip")
                    ? chipList["main_chip"] as Dictionary<string, object>
                    : null;
                var led = chipList.ContainsKey("led_chip")
                    ? chipList["led_chip"] as Dictionary<string, object>
                    : null;

                string mainVersion = main != null ? ReadString(main, "version") : null;
                string ledVersion = led != null ? ReadString(led, "version") : null;
                bool mainUpdate = main != null && !string.IsNullOrWhiteSpace(mainVersion) &&
                                  !string.Equals(mainVersion.Trim(), currentVersion.Trim(), StringComparison.OrdinalIgnoreCase);
                bool ledUpdate = led != null && !string.IsNullOrWhiteSpace(ledVersion) &&
                                 !string.IsNullOrWhiteSpace(device.LedVersion) &&
                                 !string.Equals(ledVersion.Trim(), device.LedVersion.Trim(), StringComparison.OrdinalIgnoreCase) &&
                                 !string.Equals(ledVersion.Trim(), "0.0.0.0", StringComparison.Ordinal);

                if (!mainUpdate && !ledUpdate)
                {
                    result.Status = FirmwareCheckStatus.UpToDate;
                    result.LatestVersion = currentVersion;
                    return result;
                }

                result.Status = FirmwareCheckStatus.UpdateAvailable;
                if (mainUpdate)
                {
                    result.LatestVersion = mainVersion.Trim();
                    result.ReleaseNotes = NormalizeNotes(ReadString(main, "info"));
                    result.IsScreenUpdate = false;
                }
                else
                {
                    result.IsScreenUpdate = true;
                    result.LatestVersion = ledVersion.Trim();
                    result.ReleaseNotes = NormalizeNotes(ReadString(led, "info"));
                }
                try
                {
                    AppLog.WriteLine("tray_detection.log",
                        "[FirmwareCheck] Update available: current=" + currentVersion +
                        " latest=" + result.LatestVersion + " screen=" + result.IsScreenUpdate +
                        " spaceStation=" + (SpaceStationPath ?? string.Empty));
                }
                catch { }
                return result;
            }
            catch (WebException ex)
            {
                result.Status = FirmwareCheckStatus.Error;
                result.ErrorDetail = ex.Message;
                return result;
            }
            catch (Exception ex)
            {
                result.Status = FirmwareCheckStatus.Error;
                result.ErrorDetail = ex.Message;
                return result;
            }
        }

        private static string NormalizeNotes(string notes)
        {
            if (string.IsNullOrWhiteSpace(notes)) return string.Empty;
            string text = notes.Replace("\r\n", "\n").Replace('\r', '\n').Trim();
            if (text.Length > 6000) text = text.Substring(0, 6000).TrimEnd() + "...";
            return text;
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

        public static string FindSpaceStationExecutable()
        {
            try
            {
                var roots = new List<string>();
                string pf = Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles);
                string pf86 = Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86);
                if (!string.IsNullOrWhiteSpace(pf)) roots.Add(pf);
                if (!string.IsNullOrWhiteSpace(pf86) && !roots.Contains(pf86)) roots.Add(pf86);
                string local = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
                if (!string.IsNullOrWhiteSpace(local)) roots.Add(Path.Combine(local, "Programs"));
                foreach (string root in roots)
                {
                    string candidate = Path.Combine(root, "Flydigi Space Station", "Flydigi Space Station.exe");
                    if (File.Exists(candidate)) return candidate;
                }
            }
            catch { }
            return null;
        }
    }
}
