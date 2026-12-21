using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;
using System.Web.Script.Serialization;

namespace ApexSenseBridgeTray.Services
{
    internal sealed class DockPresetExportData
    {
        public string Name { get; set; }
        public int ProfileSlot { get; set; }
        public int Brightness { get; set; }
        public int FrameDelayMs { get; set; }
        public List<byte[]> Frames { get; set; }
    }

    // Shareable preset file (JSON):
    // {
    //   "format": "ApexSenseBridge.DockPreset", "version": 2,
    //   "name": "...", "profileSlot": 1..4 or 5 = Off (0 = none),
    //   "brightness": 1..100, "frameDelayMs": 20..1000,
    //   "frameCount": N, "ledCount": 162,
    //   "frames": ["<base64 of 486 RGB bytes>", ...]
    // }
    // Rendered LED frames are exported; the local GIF source path/position is
    // not included, so sharing does not leak local paths.
    internal static class DockPresetExchange
    {
        internal const string FormatName = "ApexSenseBridge.DockPreset";
        internal const int FormatVersion = 2;
        internal const int LegacyFormatVersion = 1;
        internal const int LedCount = 162;
        internal const int FrameBytes = LedCount * 3;
        internal const int MaxFrames = 48;
        internal const int MaxFileBytes = 512 * 1024;
        internal const string FileExtension = ".asbdockpreset";

        private static readonly JavaScriptSerializer Serializer =
            new JavaScriptSerializer { MaxJsonLength = int.MaxValue };

        internal static int Clamp(int value, int minimum, int maximum)
        {
            return value < minimum ? minimum : value > maximum ? maximum : value;
        }

        internal static string LimitName(string name)
        {
            if (name == null) return string.Empty;
            var value = name.Trim();
            if (value.Length > 48) value = value.Substring(0, 48);
            while (value.Length > 0 && Encoding.UTF8.GetByteCount(value) > 63)
                value = value.Substring(0, value.Length - 1);
            return value;
        }

        internal static string ToJson(DockPresetExportData data)
        {
            if (data == null) throw new ArgumentNullException("data");
            if (data.Frames == null || data.Frames.Count == 0 || data.Frames.Count > MaxFrames)
                throw new InvalidDataException("A preset must contain between 1 and 48 frames.");
            var frames = new List<string>(data.Frames.Count);
            foreach (var frame in data.Frames)
            {
                if (frame == null || frame.Length != FrameBytes)
                    throw new InvalidDataException("Every frame must contain 162 RGB LEDs (486 bytes).");
                frames.Add(Convert.ToBase64String(frame));
            }
            string name = LimitName(data.Name);
            if (name.Length == 0) name = "Preset";
            int profileSlot = Clamp(data.ProfileSlot, 0, DockPresetSet.OffSlot);
            var payload = new Dictionary<string, object>
            {
                { "format", FormatName },
                { "version", FormatVersion },
                { "name", name },
                { "profileSlot", profileSlot },
                { "brightness", Clamp(data.Brightness, 1, 100) },
                { "frameDelayMs", Clamp(data.FrameDelayMs, 20, 1000) },
                { "frameCount", frames.Count },
                { "ledCount", LedCount },
                { "frames", frames }
            };
            return Serializer.Serialize(payload);
        }

        internal static DockPresetExportData FromJson(string json)
        {
            if (string.IsNullOrWhiteSpace(json))
                throw new InvalidDataException("The preset file is empty.");
            if (Encoding.UTF8.GetByteCount(json) > MaxFileBytes)
                throw new InvalidDataException("The preset file is too large.");
            object parsed;
            try
            {
                parsed = Serializer.DeserializeObject(json);
            }
            catch (Exception ex)
            {
                throw new InvalidDataException("The file is not valid JSON: " + ex.Message, ex);
            }
            var root = parsed as Dictionary<string, object>;
            if (root == null)
                throw new InvalidDataException("The preset file does not contain a JSON object.");
            string format = ReadString(root, "format");
            if (!string.Equals(format, FormatName, StringComparison.Ordinal))
                throw new InvalidDataException("This is not an ApexSenseBridge dock preset file.");
            int version = ReadInt(root, "version", 0);
            if (version != FormatVersion && version != LegacyFormatVersion)
                throw new InvalidDataException("Unsupported dock preset file version " + version + ".");
            int ledCount = ReadInt(root, "ledCount", LedCount);
            if (ledCount != LedCount)
                throw new InvalidDataException("Unsupported LED count " + ledCount + " (expected 162).");
            object rawFrames;
            if (!root.TryGetValue("frames", out rawFrames))
                throw new InvalidDataException("The preset file has no frames.");
            var frameArray = rawFrames as object[];
            if (frameArray == null)
                throw new InvalidDataException("The preset file's frames are not a list.");
            if (frameArray.Length == 0 || frameArray.Length > MaxFrames)
                throw new InvalidDataException("A preset must contain between 1 and 48 frames.");
            int declaredCount = ReadInt(root, "frameCount", frameArray.Length);
            if (declaredCount != frameArray.Length)
                throw new InvalidDataException("The preset file's frame count does not match its frames.");
            var frames = new List<byte[]>(frameArray.Length);
            foreach (var raw in frameArray)
            {
                string base64 = raw as string;
                if (base64 == null || base64.Length == 0 || base64.Length > 700)
                    throw new InvalidDataException("A frame is not valid base64 data.");
                byte[] rgb;
                try { rgb = Convert.FromBase64String(base64); }
                catch (FormatException ex) { throw new InvalidDataException("A frame is not valid base64 data.", ex); }
                if (rgb.Length != FrameBytes)
                    throw new InvalidDataException("A frame must contain 162 RGB LEDs (486 bytes).");
                frames.Add(rgb);
            }
            string name = LimitName(ReadString(root, "name"));
            if (name.Length == 0) name = "Imported preset";
            int brightness = Clamp(ReadInt(root, "brightness", 100), 1, 100);
            int frameDelay = Clamp(ReadInt(root, "frameDelayMs", 100), 20, 1000);
            int profileSlot = Clamp(ReadInt(root, "profileSlot", 0), 0, DockPresetSet.OffSlot);
            return new DockPresetExportData
            {
                Name = name,
                ProfileSlot = profileSlot,
                Brightness = brightness,
                FrameDelayMs = frameDelay,
                Frames = frames
            };
        }

        internal static string DefaultFileName(string presetName)
        {
            string name = LimitName(presetName);
            if (name.Length == 0) name = "dock-profile";
            var builder = new StringBuilder();
            var invalid = Path.GetInvalidFileNameChars();
            foreach (char c in name)
            {
                bool bad = char.IsControl(c);
                if (!bad)
                {
                    foreach (char invalidChar in invalid)
                    {
                        if (c == invalidChar) { bad = true; break; }
                    }
                }
                builder.Append(bad ? '_' : c);
            }
            string clean = builder.ToString().Trim().TrimEnd('.');
            if (clean.Length == 0) clean = "dock-profile";
            if (clean.Length > 80) clean = clean.Substring(0, 80);
            return clean + FileExtension;
        }

        private static string ReadString(Dictionary<string, object> root, string key)
        {
            object value;
            if (!root.TryGetValue(key, out value) || value == null) return string.Empty;
            return Convert.ToString(value, CultureInfo.InvariantCulture) ?? string.Empty;
        }

        private static int ReadInt(Dictionary<string, object> root, string key, int fallback)
        {
            object value;
            if (!root.TryGetValue(key, out value) || value == null) return fallback;
            try
            {
                return Convert.ToInt32(value, CultureInfo.InvariantCulture);
            }
            catch
            {
                throw new InvalidDataException("The field \"" + key + "\" is not a number.");
            }
        }
    }
}
