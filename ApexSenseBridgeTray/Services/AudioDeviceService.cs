using ApexSenseBridge.Common;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Text;
using System.Threading.Tasks;
using System.Web.Script.Serialization;

namespace ApexSenseBridgeTray.Services
{
    internal sealed class AudioDeviceEntry
    {
        public string Id { get; set; }
        public string Name { get; set; }
        public bool IsDefault { get; set; }
    }

    internal sealed class AudioDeviceSnapshot
    {
        public List<AudioDeviceEntry> Playback { get; } = new List<AudioDeviceEntry>();
        public List<AudioDeviceEntry> Recording { get; } = new List<AudioDeviceEntry>();
        public string Error { get; set; }
    }

    internal static class AudioDeviceService
    {
        internal static Task<AudioDeviceSnapshot> LoadAsync()
        {
            return Task.Run(() => Load());
        }

        internal static AudioDeviceSnapshot Load()
        {
            var snapshot = new AudioDeviceSnapshot();
            var engine = InstallLocator.ResolveEngine();
            if (string.IsNullOrWhiteSpace(engine) || !File.Exists(engine))
            {
                snapshot.Error = "ApexSenseBridge.exe was not found.";
                return snapshot;
            }
            try
            {
                var start = new ProcessStartInfo(engine, "audio-devices --json")
                {
                    CreateNoWindow = true,
                    UseShellExecute = false,
                    RedirectStandardOutput = true,
                    RedirectStandardError = true,
                    StandardOutputEncoding = Encoding.UTF8,
                    StandardErrorEncoding = Encoding.UTF8,
                    WorkingDirectory = Path.GetDirectoryName(engine)
                };
                using (var process = Process.Start(start))
                {
                    if (process == null)
                    {
                        snapshot.Error = "The audio device command did not start.";
                        return snapshot;
                    }
                    var stdout = process.StandardOutput.ReadToEndAsync();
                    var stderr = process.StandardError.ReadToEndAsync();
                    if (!process.WaitForExit(5000))
                    {
                        try { process.Kill(); } catch { }
                        snapshot.Error = "The audio device command timed out.";
                        return snapshot;
                    }
                    if (!Task.WaitAll(new Task[] { stdout, stderr }, 500))
                    {
                        snapshot.Error = "The audio device command did not finish reading its output.";
                        return snapshot;
                    }
                    if (process.ExitCode != 0)
                    {
                        var error = (stderr.Result ?? string.Empty).Trim();
                        snapshot.Error = error.Length > 0
                            ? error
                            : "The audio device command failed.";
                        return snapshot;
                    }
                    return Parse(stdout.Result);
                }
            }
            catch (Exception exception)
            {
                snapshot.Error = exception.Message;
                return snapshot;
            }
        }

        internal static AudioDeviceSnapshot Parse(string json)
        {
            var snapshot = new AudioDeviceSnapshot();
            try
            {
                var serializer = new JavaScriptSerializer { MaxJsonLength = int.MaxValue };
                var root = serializer.DeserializeObject(json ?? string.Empty) as Dictionary<string, object>;
                if (root == null)
                {
                    snapshot.Error = "The audio device response is invalid.";
                    return snapshot;
                }
                ReadList(root, "playback", snapshot.Playback);
                ReadList(root, "recording", snapshot.Recording);
                return snapshot;
            }
            catch (Exception exception)
            {
                snapshot.Error = exception.Message;
                return snapshot;
            }
        }

        private static void ReadList(Dictionary<string, object> root, string key,
                                     List<AudioDeviceEntry> destination)
        {
            object value;
            if (!root.TryGetValue(key, out value)) return;
            var items = value as object[];
            if (items == null) return;
            foreach (var item in items)
            {
                var fields = item as Dictionary<string, object>;
                if (fields == null) continue;
                var id = fields.ContainsKey("id") ? fields["id"] as string : null;
                var name = fields.ContainsKey("name") ? fields["name"] as string : null;
                if (string.IsNullOrWhiteSpace(id)) continue;
                var entry = new AudioDeviceEntry
                {
                    Id = id,
                    Name = string.IsNullOrWhiteSpace(name) ? id : name
                };
                object isDefault;
                if (fields.TryGetValue("is_default", out isDefault) && isDefault is bool)
                {
                    entry.IsDefault = (bool)isDefault;
                }
                destination.Add(entry);
            }
        }
    }
}
