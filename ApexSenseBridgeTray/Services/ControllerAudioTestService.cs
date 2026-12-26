using ApexSenseBridge.Common;
using ApexSenseBridgeTray.Common;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Text;
using System.Threading.Tasks;
using System.Web.Script.Serialization;

namespace ApexSenseBridgeTray.Services
{
    public sealed class AudioTestLevel
    {
        public double Rms { get; set; }
        public double Peak { get; set; }
        public int ElapsedMilliseconds { get; set; }
    }

    public sealed class AudioTestOutcome
    {
        public bool Success { get; set; }
        public string Error { get; set; }
        public string Device { get; set; }
        public double Peak { get; set; }
        public double Rms { get; set; }
        public long Frames { get; set; }
    }

    internal enum AudioTestLineKind
    {
        None,
        Level,
        Summary,
        Error,
        ToneResult,
    }

    internal sealed class AudioTestLine
    {
        public AudioTestLineKind Kind { get; set; }
        public double Rms { get; set; }
        public double Peak { get; set; }
        public int ElapsedMilliseconds { get; set; }
        public bool Ok { get; set; }
        public string Device { get; set; }
        public string Error { get; set; }
        public long Frames { get; set; }
    }

    internal static class AudioTestProtocol
    {
        internal static AudioTestLine ParseLine(string line)
        {
            if (string.IsNullOrWhiteSpace(line)) return null;
            try
            {
                var serializer = new JavaScriptSerializer { MaxJsonLength = int.MaxValue };
                var map = serializer.Deserialize<Dictionary<string, object>>(line);
                if (map == null) return null;
                string type = ReadString(map, "type");
                if (string.Equals(type, "level", StringComparison.OrdinalIgnoreCase))
                {
                    return new AudioTestLine
                    {
                        Kind = AudioTestLineKind.Level,
                        Rms = ReadDouble(map, "rms"),
                        Peak = ReadDouble(map, "peak"),
                        ElapsedMilliseconds = (int)Math.Round(ReadDouble(map, "elapsed_ms")),
                    };
                }
                if (string.Equals(type, "summary", StringComparison.OrdinalIgnoreCase))
                {
                    return new AudioTestLine
                    {
                        Kind = AudioTestLineKind.Summary,
                        Ok = ReadBool(map, "ok"),
                        Device = ReadString(map, "device"),
                        Frames = (long)Math.Round(ReadDouble(map, "frames")),
                        Peak = ReadDouble(map, "peak"),
                        Rms = ReadDouble(map, "rms"),
                    };
                }
                if (string.Equals(type, "error", StringComparison.OrdinalIgnoreCase))
                {
                    return new AudioTestLine
                    {
                        Kind = AudioTestLineKind.Error,
                        Ok = false,
                        Error = ReadString(map, "error"),
                    };
                }
                if (map.ContainsKey("ok"))
                {
                    return new AudioTestLine
                    {
                        Kind = AudioTestLineKind.ToneResult,
                        Ok = ReadBool(map, "ok"),
                        Device = ReadString(map, "device"),
                        Frames = (long)Math.Round(ReadDouble(map, "frames")),
                        Error = ReadString(map, "error"),
                    };
                }
                return null;
            }
            catch
            {
                return null;
            }
        }

        internal static string BuildArguments(bool microphone, bool virtualDualSense,
            string deviceId, int seconds)
        {
            var builder = new StringBuilder();
            builder.Append(microphone ? "audio-test-mic " : "audio-test-tone ");
            if (virtualDualSense)
            {
                builder.Append("--virtual ");
            }
            else if (!string.IsNullOrWhiteSpace(deviceId))
            {
                builder.Append("--device ").Append(QuoteArgument(deviceId)).Append(' ');
            }
            int clamped = microphone ? Math.Max(1, Math.Min(15, seconds)) : Math.Max(1, Math.Min(10, seconds));
            builder.Append("--seconds ").Append(clamped.ToString(CultureInfo.InvariantCulture)).Append(" --json");
            return builder.ToString();
        }

        internal static string QuoteArgument(string value)
        {
            if (string.IsNullOrEmpty(value)) return "\"\"";
            if (value.IndexOfAny(new[] { ' ', '\t', '"' }) < 0) return value;
            var builder = new StringBuilder("\"");
            int backslashes = 0;
            foreach (char character in value)
            {
                if (character == '\\')
                {
                    backslashes++;
                    continue;
                }
                if (character == '"')
                {
                    builder.Append('\\', backslashes * 2 + 1);
                    builder.Append('"');
                    backslashes = 0;
                    continue;
                }
                builder.Append('\\', backslashes);
                backslashes = 0;
                builder.Append(character);
            }
            builder.Append('\\', backslashes * 2);
            builder.Append('"');
            return builder.ToString();
        }

        private static string ReadString(Dictionary<string, object> map, string key)
        {
            object value;
            return map.TryGetValue(key, out value) && value != null ? Convert.ToString(value, CultureInfo.InvariantCulture) : null;
        }

        private static double ReadDouble(Dictionary<string, object> map, string key)
        {
            object value;
            if (!map.TryGetValue(key, out value) || value == null) return 0.0;
            try { return Convert.ToDouble(value, CultureInfo.InvariantCulture); }
            catch { return 0.0; }
        }

        private static bool ReadBool(Dictionary<string, object> map, string key)
        {
            object value;
            if (!map.TryGetValue(key, out value) || value == null) return false;
            if (value is bool) return (bool)value;
            bool parsed;
            return bool.TryParse(Convert.ToString(value, CultureInfo.InvariantCulture), out parsed) && parsed;
        }
    }

    /// <summary>
    /// Runs the engine's audio diagnostics while the bridge may be active. The
    /// engine plays a tone into the virtual DualSense speaker or captures the
    /// virtual DualSense microphone, so both tests exercise the complete audio
    /// routing path without taking ownership of the gamepad. When routing is
    /// disabled, the same commands can test the real endpoint directly.
    /// </summary>
    public sealed class ControllerAudioTestService : IDisposable
    {
        private readonly object processLock = new object();
        private Process activeProcess;
        private volatile bool cancelled;

        public async Task<AudioTestOutcome> PlayToneAsync(bool virtualDualSense,
            string deviceId, int seconds)
        {
            string args = AudioTestProtocol.BuildArguments(false, virtualDualSense, deviceId, seconds);
            var outcome = new AudioTestOutcome();
            string stderr = null;
            int exitCode = await RunAsync(args, seconds * 1000 + 6000, line =>
            {
                if (line.Kind == AudioTestLineKind.ToneResult)
                {
                    outcome.Success = line.Ok;
                    outcome.Device = line.Device;
                    outcome.Frames = line.Frames;
                    if (!line.Ok) outcome.Error = line.Error;
                }
                else if (line.Kind == AudioTestLineKind.Error)
                {
                    outcome.Success = false;
                    outcome.Error = line.Error;
                }
            }, value => stderr = value).ConfigureAwait(false);
            if (!outcome.Success && string.IsNullOrWhiteSpace(outcome.Error))
            {
                outcome.Error = string.IsNullOrWhiteSpace(stderr)
                    ? "The audio output test did not complete (exit code " + exitCode + ")."
                    : stderr.Trim();
            }
            return outcome;
        }

        public async Task<AudioTestOutcome> TestMicrophoneAsync(bool virtualDualSense,
            string deviceId, int seconds, Action<AudioTestLevel> onLevel)
        {
            string args = AudioTestProtocol.BuildArguments(true, virtualDualSense, deviceId, seconds);
            var outcome = new AudioTestOutcome();
            string stderr = null;
            int exitCode = await RunAsync(args, seconds * 1000 + 7000, line =>
            {
                if (line.Kind == AudioTestLineKind.Level && onLevel != null)
                {
                    onLevel(new AudioTestLevel
                    {
                        Rms = line.Rms,
                        Peak = line.Peak,
                        ElapsedMilliseconds = line.ElapsedMilliseconds,
                    });
                }
                else if (line.Kind == AudioTestLineKind.Summary)
                {
                    outcome.Success = line.Ok;
                    outcome.Device = line.Device;
                    outcome.Frames = line.Frames;
                    outcome.Peak = line.Peak;
                    outcome.Rms = line.Rms;
                }
                else if (line.Kind == AudioTestLineKind.Error)
                {
                    outcome.Success = false;
                    outcome.Error = line.Error;
                }
            }, value => stderr = value).ConfigureAwait(false);
            if (!outcome.Success && string.IsNullOrWhiteSpace(outcome.Error))
            {
                outcome.Error = string.IsNullOrWhiteSpace(stderr)
                    ? "The microphone test did not complete (exit code " + exitCode + ")."
                    : stderr.Trim();
            }
            return outcome;
        }

        private async Task<int> RunAsync(string arguments, int timeoutMilliseconds,
            Action<AudioTestLine> onLine, Action<string> onStderr)
        {
            cancelled = false;
            var engine = InstallLocator.ResolveEngine();
            if (string.IsNullOrWhiteSpace(engine) || !File.Exists(engine))
            {
                throw new FileNotFoundException("ApexSenseBridge.exe was not found.", engine);
            }
            var start = new ProcessStartInfo(engine, arguments)
            {
                CreateNoWindow = true,
                UseShellExecute = false,
                RedirectStandardOutput = true,
                RedirectStandardError = true,
                StandardOutputEncoding = Encoding.UTF8,
                StandardErrorEncoding = Encoding.UTF8,
                WorkingDirectory = Path.GetDirectoryName(engine),
            };
            Process process = new Process { StartInfo = start };
            lock (processLock)
            {
                activeProcess = process;
            }
            try
            {
                process.Start();
                Task<string> stderrTask = process.StandardError.ReadToEndAsync();
                var allOutput = new StringBuilder();
                string line;
                while ((line = await process.StandardOutput.ReadLineAsync().ConfigureAwait(false)) != null)
                {
                    allOutput.AppendLine(line);
                    var parsed = AudioTestProtocol.ParseLine(line);
                    if (parsed != null) onLine(parsed);
                }
                string stderr = await stderrTask.ConfigureAwait(false);
                onStderr(stderr);
                if (!process.WaitForExit(timeoutMilliseconds))
                {
                    try { process.Kill(); } catch { }
                    return -1;
                }
                if (cancelled) return -2;
                return process.ExitCode;
            }
            finally
            {
                lock (processLock)
                {
                    if (ReferenceEquals(activeProcess, process)) activeProcess = null;
                }
                try { process.Dispose(); } catch { }
            }
        }

        public void Cancel()
        {
            cancelled = true;
            Process process;
            lock (processLock)
            {
                process = activeProcess;
            }
            if (process != null)
            {
                try { if (!process.HasExited) process.Kill(); } catch { }
            }
        }

        public void Dispose()
        {
            Cancel();
        }
    }
}
