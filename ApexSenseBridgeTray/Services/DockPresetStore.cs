using ApexSenseBridgeTray.Common;
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace ApexSenseBridgeTray.Services
{
    internal sealed class DockPresetFrame
    {
        internal const int LedCount = 162;
        internal const int RgbLength = LedCount * 3;

        public byte[] Rgb { get; private set; }

        public DockPresetFrame()
        {
            Rgb = new byte[RgbLength];
        }

        public DockPresetFrame(byte[] source)
        {
            Rgb = new byte[RgbLength];
            if (source != null) Array.Copy(source, Rgb, Math.Min(source.Length, RgbLength));
        }

        public DockPresetFrame Clone()
        {
            return new DockPresetFrame(Rgb);
        }

        public void SetPixel(int index, byte r, byte g, byte b)
        {
            if (index < 0 || index >= LedCount) return;
            Rgb[index * 3] = r;
            Rgb[index * 3 + 1] = g;
            Rgb[index * 3 + 2] = b;
        }

        public bool IsPixelOn(int index)
        {
            if (index < 0 || index >= LedCount) return false;
            return Rgb[index * 3] != 0 || Rgb[index * 3 + 1] != 0 || Rgb[index * 3 + 2] != 0;
        }
    }

    internal sealed class DockPreset
    {
        public string Name { get; set; }
        public int Brightness { get; set; }
        public int FrameDelayMs { get; set; }
        public List<DockPresetFrame> Frames { get; set; }
        // Optional source of an imported GIF/image. The frames above stay the
        // rendered LED result (used by the helper/engine); the source path and
        // transform let the editor reload and reposition the GIF after reopen.
        public string SourcePath { get; set; }
        public double SourceOffsetX { get; set; }
        public double SourceOffsetY { get; set; }
        public double SourceZoom { get; set; }
        public DockImageFilter SourceFilter { get; set; }

        public DockPreset()
        {
            Name = string.Empty;
            Brightness = 60;
            FrameDelayMs = 100;
            Frames = new List<DockPresetFrame>();
            SourcePath = string.Empty;
            SourceOffsetX = 0.0;
            SourceOffsetY = 0.0;
            SourceZoom = 1.0;
        }

        public DockPreset Clone()
        {
            var copy = new DockPreset
            {
                Name = Name,
                Brightness = Brightness,
                FrameDelayMs = FrameDelayMs,
                SourcePath = SourcePath,
                SourceOffsetX = SourceOffsetX,
                SourceOffsetY = SourceOffsetY,
                SourceZoom = SourceZoom,
                SourceFilter = SourceFilter
            };
            foreach (var frame in Frames) copy.Frames.Add(frame.Clone());
            return copy;
        }
    }

    internal sealed class DockPresetSet
    {
        internal const int StandardCount = 5;
        internal const int OffSlot = 5;
        internal const int OffPresetIndex = 4;
        internal const int MaxPresets = 64;
        internal const int MaxFrames = 48;
        internal const int MinFrameDelayMs = 20;
        internal const int MaxFrameDelayMs = 1000;

        public List<DockPreset> Presets { get; set; }
        // Index 0..3 = profile slot 1..4, index 4 = Off profile (slot 5);
        // value = preset index or -1 for none.
        public int[] SlotMap { get; set; }

        public DockPresetSet()
        {
            Presets = new List<DockPreset>();
            SlotMap = new[] { 0, 1, 2, 3, 4 };
        }

        public void Normalize()
        {
            if (Presets == null) Presets = new List<DockPreset>();
            if (SlotMap == null || SlotMap.Length != StandardCount)
                SlotMap = new[] { -1, -1, -1, -1, -1 };
            if (Presets.Count > MaxPresets) Presets.RemoveRange(MaxPresets, Presets.Count - MaxPresets);
            foreach (var preset in Presets)
            {
                if (preset == null) continue;
                preset.Name = DockPresetStore.LimitName(preset.Name);
                if (string.IsNullOrEmpty(preset.Name)) preset.Name = "Preset";
                preset.Brightness = Math.Max(1, Math.Min(100, preset.Brightness));
                preset.FrameDelayMs = Math.Max(MinFrameDelayMs, Math.Min(MaxFrameDelayMs, preset.FrameDelayMs));
                if (preset.Frames == null) preset.Frames = new List<DockPresetFrame>();
                if (preset.Frames.Count == 0) preset.Frames.Add(new DockPresetFrame());
                if (preset.Frames.Count > MaxFrames) preset.Frames.RemoveRange(MaxFrames, preset.Frames.Count - MaxFrames);
                if (preset.SourcePath == null) preset.SourcePath = string.Empty;
                preset.SourcePath = preset.SourcePath.Trim();
                if (preset.SourcePath.Length > 512) preset.SourcePath = preset.SourcePath.Substring(0, 512);
                if (preset.SourcePath.Length == 0)
                {
                    preset.SourceOffsetX = 0.0;
                    preset.SourceOffsetY = 0.0;
                    preset.SourceZoom = 1.0;
                    preset.SourceFilter = default(DockImageFilter);
                }
                else
                {
                    preset.SourceOffsetX = Math.Max(-1.0, Math.Min(1.0, preset.SourceOffsetX));
                    preset.SourceOffsetY = Math.Max(-1.0, Math.Min(1.0, preset.SourceOffsetY));
                    preset.SourceZoom = DockAnimationImporter.ClampZoom(preset.SourceZoom);
                }
            }
            for (int slot = 0; slot < SlotMap.Length; slot++)
            {
                if (SlotMap[slot] < 0 || SlotMap[slot] >= Presets.Count) SlotMap[slot] = -1;
            }
        }
    }

    internal static class DockPresetStore
    {
        private static readonly byte[] Magic = Encoding.ASCII.GetBytes("ASBDPR01");
        private static readonly byte[] MetadataMagic = Encoding.ASCII.GetBytes("ASBPMD01");
        private const byte LegacyFormatVersion = 1;
        private const byte FormatVersion = 2;
        private const byte MetadataVersion = 1;
        private const uint FilterMagic = 0x31464C44; // DLF1, following all placement records

        internal static string FilePath
        {
            get { return DockPaths.DockPresetsPath; }
        }

        public static DockPresetSet Load()
        {
            try
            {
                if (!File.Exists(FilePath))
                {
                    var created = Defaults();
                    Save(created);
                    return created;
                }
                var bytes = File.ReadAllBytes(FilePath);
                DockPresetSet parsed;
                if (!TryParse(bytes, out parsed))
                {
                    // Never leave the helper reading a malformed file: fall back
                    // to the standard digits and rewrite a clean copy.
                    var fallback = Defaults();
                    try { File.Copy(FilePath, FilePath + ".bad", true); } catch { }
                    Save(fallback);
                    return fallback;
                }
                parsed.Normalize();
                return parsed;
            }
            catch
            {
                return Defaults();
            }
        }

        public static void Save(DockPresetSet set)
        {
            if (set == null) throw new ArgumentNullException("set");
            set.Normalize();
            if (set.Presets.Count < DockPresetSet.StandardCount) throw new InvalidOperationException("At least five presets are required.");
            var directory = Path.GetDirectoryName(FilePath);
            if (!string.IsNullOrEmpty(directory)) Directory.CreateDirectory(directory);
            var bytes = Serialize(set);
            var temp = FilePath + ".tmp";
            File.WriteAllBytes(temp, bytes);
            if (File.Exists(FilePath))
            {
                try { File.Replace(temp, FilePath, null); }
                catch
                {
                    File.Copy(temp, FilePath, true);
                    File.Delete(temp);
                }
            }
            else
            {
                File.Move(temp, FilePath);
            }
        }

        public static DockPresetSet Defaults()
        {
            var set = new DockPresetSet();
            for (int index = 0; index < DockPresetSet.StandardCount; index++)
                set.Presets.Add(CreateDefaultStandardPreset(index));
            set.SlotMap = new[] { 0, 1, 2, 3, 4 };
            return set;
        }

        internal static DockPreset CreateDefaultStandardPreset(int index)
        {
            index = Math.Max(0, Math.Min(DockPresetSet.StandardCount - 1, index));
            bool off = index == DockPresetSet.OffPresetIndex;
            string name;
            if (off)
            {
                try { name = LocalizationManager.Get("Loc_DockPresetDefaultOffName"); }
                catch { name = "Off"; }
                if (string.IsNullOrWhiteSpace(name) || name.StartsWith("Loc_", StringComparison.Ordinal))
                    name = "Off";
            }
            else
            {
                try { name = LocalizationManager.Format("Loc_DockPresetDefaultName", index + 1); }
                catch { name = "Preset " + (index + 1); }
                if (string.IsNullOrWhiteSpace(name) || name.StartsWith("Loc_", StringComparison.Ordinal))
                    name = "Preset " + (index + 1);
            }
            var preset = new DockPreset
            {
                Name = name,
                Brightness = 60,
                FrameDelayMs = 100
            };
            preset.Frames.Add(off ? RenderOffFrame() : RenderDigitFrame(index + 1));
            return preset;
        }

        public static byte[] Serialize(DockPresetSet set)
        {
            using (var stream = new MemoryStream())
            using (var writer = new BinaryWriter(stream, Encoding.UTF8, true))
            {
                writer.Write(Magic);
                writer.Write(FormatVersion);
                writer.Write((byte)set.Presets.Count);
                for (int slot = 0; slot < DockPresetSet.StandardCount; slot++)
                {
                    int mapped = set.SlotMap != null && slot < set.SlotMap.Length ? set.SlotMap[slot] : -1;
                    if (mapped < 0 || mapped >= set.Presets.Count) mapped = -1;
                    writer.Write((byte)(mapped < 0 ? 0xFF : mapped));
                }
                foreach (var preset in set.Presets)
                {
                    var nameBytes = Encoding.UTF8.GetBytes(LimitName(preset.Name));
                    writer.Write((byte)nameBytes.Length);
                    writer.Write(nameBytes);
                    writer.Write((byte)Math.Max(1, Math.Min(100, preset.Brightness)));
                    int delay = Math.Max(DockPresetSet.MinFrameDelayMs, Math.Min(DockPresetSet.MaxFrameDelayMs, preset.FrameDelayMs));
                    writer.Write((ushort)delay);
                    var frames = preset.Frames != null && preset.Frames.Count > 0 ? preset.Frames : new List<DockPresetFrame> { new DockPresetFrame() };
                    writer.Write((byte)Math.Min(DockPresetSet.MaxFrames, frames.Count));
                    for (int index = 0; index < Math.Min(DockPresetSet.MaxFrames, frames.Count); index++)
                    {
                        var frame = frames[index] ?? new DockPresetFrame();
                        writer.Write(frame.Rgb, 0, DockPresetFrame.RgbLength);
                    }
                }
                // Optional trailing metadata (ignored by the C++ reader): source
                // path and GIF placement for presets imported from a file.
                var sourceIndexes = new List<int>();
                for (int index = 0; index < set.Presets.Count; index++)
                {
                    if (!string.IsNullOrEmpty(set.Presets[index].SourcePath)) sourceIndexes.Add(index);
                }
                if (sourceIndexes.Count > 0)
                {
                    writer.Write(MetadataMagic);
                    writer.Write(MetadataVersion);
                    writer.Write((byte)Math.Min(255, sourceIndexes.Count));
                    foreach (var index in sourceIndexes)
                    {
                        var preset = set.Presets[index];
                        var pathBytes = Encoding.UTF8.GetBytes(preset.SourcePath ?? string.Empty);
                        if (pathBytes.Length > 2048) Array.Resize(ref pathBytes, 2048);
                        writer.Write((byte)index);
                        writer.Write((ushort)pathBytes.Length);
                        writer.Write(pathBytes);
                        writer.Write((short)Math.Round(Math.Max(-1.0, Math.Min(1.0, preset.SourceOffsetX)) * 1000.0));
                        writer.Write((short)Math.Round(Math.Max(-1.0, Math.Min(1.0, preset.SourceOffsetY)) * 1000.0));
                        writer.Write((ushort)Math.Round(DockAnimationImporter.ClampZoom(preset.SourceZoom) * 100.0));
                    }
                    // Keep the placement section byte-compatible with previous clients.
                    writer.Write(FilterMagic);
                    foreach (var index in sourceIndexes)
                    {
                        var filter = set.Presets[index].SourceFilter;
                        writer.Write((byte)index);
                        writer.Write((byte)filter.Mode);
                        writer.Write(filter.ShadowPercent);
                    }
                }
                writer.Flush();
                return stream.ToArray();
            }
        }

        public static bool TryParse(byte[] bytes, out DockPresetSet set)
        {
            set = null;
            if (bytes == null || bytes.Length < 11) return false;
            for (int i = 0; i < Magic.Length; i++)
            {
                if (bytes[i] != Magic[i]) return false;
            }
            int version = bytes[8];
            if (version != LegacyFormatVersion && version != FormatVersion) return false;
            int presetCount = bytes[9];
            if (presetCount < 1 || presetCount > DockPresetSet.MaxPresets) return false;
            bool legacy = version == LegacyFormatVersion;
            int legacySlotCount = 4;
            int slotCount = legacy ? legacySlotCount : DockPresetSet.StandardCount;
            int headerSize = 10 + slotCount;
            if (bytes.Length < headerSize) return false;
            int position = headerSize;
            var result = new DockPresetSet();
            result.SlotMap = new int[DockPresetSet.StandardCount];
            for (int slot = 0; slot < result.SlotMap.Length; slot++) result.SlotMap[slot] = -1;
            for (int slot = 0; slot < slotCount; slot++)
            {
                byte mapped = bytes[10 + slot];
                result.SlotMap[slot] = mapped == 0xFF ? -1 : mapped;
            }
            for (int index = 0; index < presetCount; index++)
            {
                if (position >= bytes.Length) return false;
                int nameLength = bytes[position++];
                if (nameLength > 63 || position + nameLength > bytes.Length) return false;
                var preset = new DockPreset
                {
                    Name = Encoding.UTF8.GetString(bytes, position, nameLength)
                };
                position += nameLength;
                if (position + 4 > bytes.Length) return false;
                preset.Brightness = Math.Max(1, Math.Min(100, (int)bytes[position++]));
                preset.FrameDelayMs = Math.Max(DockPresetSet.MinFrameDelayMs,
                    Math.Min(DockPresetSet.MaxFrameDelayMs, bytes[position] | (bytes[position + 1] << 8)));
                position += 2;
                int frameCount = bytes[position++];
                if (frameCount < 1 || frameCount > DockPresetSet.MaxFrames ||
                    position + frameCount * DockPresetFrame.RgbLength > bytes.Length) return false;
                for (int frame = 0; frame < frameCount; frame++)
                {
                    var rgb = new byte[DockPresetFrame.RgbLength];
                    Array.Copy(bytes, position, rgb, 0, DockPresetFrame.RgbLength);
                    position += DockPresetFrame.RgbLength;
                    preset.Frames.Add(new DockPresetFrame(rgb));
                }
                result.Presets.Add(preset);
            }
            if (legacy)
            {
                if (result.Presets.Count < 4) return false;
            }
            else if (result.Presets.Count < DockPresetSet.StandardCount)
            {
                return false;
            }
            // Optional trailing placement metadata. C++ ignores it and reads
            // only the rendered frames; a malformed tail is also ignored.
            try
            {
                if (position + 10 <= bytes.Length)
                {
                    bool magicOk = true;
                    for (int i = 0; i < MetadataMagic.Length; i++)
                    {
                        if (bytes[position + i] != MetadataMagic[i]) { magicOk = false; break; }
                    }
                    if (magicOk && bytes[position + 8] == MetadataVersion)
                    {
                        int entryCount = bytes[position + 9];
                        int p = position + 10;
                        for (int entry = 0; entry < entryCount; entry++)
                        {
                            if (p + 3 > bytes.Length) break;
                            int presetIndex = bytes[p++];
                            int pathLength = bytes[p] | (bytes[p + 1] << 8);
                            p += 2;
                            if (p + pathLength + 6 > bytes.Length) break;
                            string sourcePath = Encoding.UTF8.GetString(bytes, p, pathLength);
                            p += pathLength;
                            short offsetX = unchecked((short)(bytes[p] | (bytes[p + 1] << 8))); p += 2;
                            short offsetY = unchecked((short)(bytes[p] | (bytes[p + 1] << 8))); p += 2;
                            ushort zoom = (ushort)(bytes[p] | (bytes[p + 1] << 8)); p += 2;
                            if (presetIndex >= 0 && presetIndex < result.Presets.Count)
                            {
                                var preset = result.Presets[presetIndex];
                                preset.SourcePath = sourcePath;
                                preset.SourceOffsetX = Math.Max(-1.0, Math.Min(1.0, offsetX / 1000.0));
                                preset.SourceOffsetY = Math.Max(-1.0, Math.Min(1.0, offsetY / 1000.0));
                                preset.SourceZoom = DockAnimationImporter.ClampZoom(zoom / 100.0);
                            }
                        }
                        if (p + 4 + 3 * entryCount <= bytes.Length && BitConverter.ToUInt32(bytes, p) == FilterMagic)
                        {
                            p += 4;
                            for (int entry = 0; entry < entryCount; entry++)
                            {
                                int index = bytes[p++];
                                byte mode = bytes[p++];
                                byte threshold = bytes[p++];
                                if (index < result.Presets.Count && mode <= (byte)DockSampling.Monochrome)
                                    result.Presets[index].SourceFilter = new DockImageFilter((DockSampling)mode, threshold);
                            }
                        }
                    }
                }
            }
            catch { }
            if (legacy)
            {
                // Version 1 had four standard presets and custom presets started
                // at index 4. Migrate exactly like the C++ helper: insert the
                // new Off preset at index 4 (after source metadata was applied
                // to the old indexes), shift old mid-list mappings by one and
                // map the new Off slot (5) to it.
                if (result.Presets.Count >= DockPresetSet.MaxPresets)
                {
                    int keep = DockPresetSet.MaxPresets - 1;
                    result.Presets.RemoveRange(keep, result.Presets.Count - keep);
                }
                for (int slot = 0; slot < legacySlotCount; slot++)
                {
                    if (result.SlotMap[slot] >= 4) result.SlotMap[slot]++;
                }
                result.Presets.Insert(DockPresetSet.OffPresetIndex,
                    CreateDefaultStandardPreset(DockPresetSet.OffPresetIndex));
                result.SlotMap[DockPresetSet.OffSlot - 1] = DockPresetSet.OffPresetIndex;
            }
            if (result.Presets.Count < DockPresetSet.StandardCount) return false;
            result.Normalize();
            set = result;
            return true;
        }

        public static DockPresetFrame BlankFrame()
        {
            return new DockPresetFrame();
        }

        // The binary format stores at most 63 UTF-8 bytes and the editor shows
        // at most 48 characters. Truncate by code point so a multi-byte name is
        // never split in the middle of a character.
        internal static string LimitName(string name)
        {
            if (name == null) return string.Empty;
            var value = name.Trim();
            if (value.Length > 48) value = value.Substring(0, 48);
            while (value.Length > 0 && Encoding.UTF8.GetByteCount(value) > 63)
                value = value.Substring(0, value.Length - 1);
            return value;
        }

        // Mirrors renderChargingDockProfileDigit in src/flydigi/ChargingDock.cpp so
        // the four built-in digit presets match the pre-editor dock digits exactly.
        // The fifth standard preset uses RenderOffFrame (renderChargingDockOffFrame).
        public static DockPresetFrame RenderDigitFrame(int digit)
        {
            digit = Math.Max(1, Math.Min(4, digit));
            var rgb = new byte[DockPresetFrame.RgbLength];
            int[] rowLengths = { 14, 15, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3 };
            int led = 0;
            for (int row = 0; row < rowLengths.Length; row++)
            {
                int length = rowLengths[row];
                for (int col = 0; col < length; col++)
                {
                    double x = col - (length - 1) / 2.0;
                    double y = row;
                    if (DigitLit(digit, x, y))
                    {
                        double t = Math.Max(0.0, Math.Min(1.0, (y - 1.0) / 11.0));
                        rgb[led * 3] = (byte)Math.Round(150.0 + (45.0 - 150.0) * t);
                        rgb[led * 3 + 1] = (byte)Math.Round(225.0 + (120.0 - 225.0) * t);
                        rgb[led * 3 + 2] = 255;
                    }
                    led++;
                }
            }
            return new DockPresetFrame(rgb);
        }

        // Mirrors renderChargingDockOffFrame in src/flydigi/ChargingDock.cpp:
        // an amber-to-red power symbol for the fifth ("Off" / "Выкл") profile.
        public static DockPresetFrame RenderOffFrame()
        {
            var rgb = new byte[DockPresetFrame.RgbLength];
            int[] rowLengths = { 14, 15, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3 };
            int led = 0;
            for (int row = 0; row < rowLengths.Length; row++)
            {
                int length = rowLengths[row];
                for (int col = 0; col < length; col++)
                {
                    double x = col - (length - 1) / 2.0;
                    double y = row;
                    double dx = x;
                    double dy = y - 7.5;
                    bool ring = Math.Abs(Math.Sqrt(dx * dx + dy * dy) - 4.15) <= 0.78 &&
                                !(y < 5.4 && Math.Abs(x) < 1.55);
                    bool stem = Math.Abs(x) <= 0.62 && y >= 1.2 && y <= 7.0;
                    if (ring || stem)
                    {
                        double t = Math.Max(0.0, Math.Min(1.0, (y - 2.0) / 9.0));
                        rgb[led * 3] = (byte)Math.Round(255.0 + (255.0 - 255.0) * t,
                            MidpointRounding.AwayFromZero);
                        rgb[led * 3 + 1] = (byte)Math.Round(205.0 + (95.0 - 205.0) * t,
                            MidpointRounding.AwayFromZero);
                        rgb[led * 3 + 2] = (byte)Math.Round(125.0 + (55.0 - 125.0) * t,
                            MidpointRounding.AwayFromZero);
                    }
                    led++;
                }
            }
            return new DockPresetFrame(rgb);
        }

        private struct Segment
        {
            public double X1, Y1, X2, Y2, Thickness;
        }

        private static readonly Segment SegmentA = new Segment { X1 = -2.7, Y1 = 1.15, X2 = 2.7, Y2 = 1.15, Thickness = 0.80 };
        private static readonly Segment SegmentB = new Segment { X1 = 2.9, Y1 = 1.7, X2 = 2.9, Y2 = 5.8, Thickness = 0.78 };
        private static readonly Segment SegmentC = new Segment { X1 = 2.35, Y1 = 7.0, X2 = 2.35, Y2 = 11.2, Thickness = 0.78 };
        private static readonly Segment SegmentD = new Segment { X1 = -2.2, Y1 = 11.85, X2 = 2.2, Y2 = 11.85, Thickness = 0.85 };
        private static readonly Segment SegmentE = new Segment { X1 = -2.35, Y1 = 7.0, X2 = -2.35, Y2 = 11.2, Thickness = 0.78 };
        private static readonly Segment SegmentF = new Segment { X1 = -2.9, Y1 = 1.7, X2 = -2.9, Y2 = 5.8, Thickness = 0.78 };
        private static readonly Segment SegmentG = new Segment { X1 = -2.7, Y1 = 6.45, X2 = 2.7, Y2 = 6.45, Thickness = 0.82 };
        private static readonly Segment Stem = new Segment { X1 = 0.45, Y1 = 1.15, X2 = 0.45, Y2 = 11.55, Thickness = 0.90 };
        private static readonly Segment Flag = new Segment { X1 = -1.65, Y1 = 2.15, X2 = 0.45, Y2 = 1.15, Thickness = 0.80 };
        private static readonly Segment Base = new Segment { X1 = -1.95, Y1 = 11.85, X2 = 2.15, Y2 = 11.85, Thickness = 0.90 };

        private static bool DigitLit(int digit, double x, double y)
        {
            if (digit == 1)
                return Distance(x, y, Stem) <= Stem.Thickness ||
                       Distance(x, y, Flag) <= Flag.Thickness ||
                       Distance(x, y, Base) <= Base.Thickness;
            Segment[] segments;
            switch (digit)
            {
                case 2: segments = new[] { SegmentA, SegmentB, SegmentG, SegmentE, SegmentD }; break;
                case 3: segments = new[] { SegmentA, SegmentB, SegmentG, SegmentC, SegmentD }; break;
                case 4: segments = new[] { SegmentF, SegmentG, SegmentB, SegmentC }; break;
                default: return false;
            }
            foreach (var segment in segments)
            {
                if (Distance(x, y, segment) <= segment.Thickness) return true;
            }
            return false;
        }

        private static double Distance(double px, double py, Segment s)
        {
            double dx = s.X2 - s.X1;
            double dy = s.Y2 - s.Y1;
            double lengthSquared = dx * dx + dy * dy;
            double t = 0.0;
            if (lengthSquared > 0.0)
            {
                t = ((px - s.X1) * dx + (py - s.Y1) * dy) / lengthSquared;
                t = Math.Max(0.0, Math.Min(1.0, t));
            }
            double qx = s.X1 + t * dx;
            double qy = s.Y1 + t * dy;
            return Math.Sqrt((px - qx) * (px - qx) + (py - qy) * (py - qy));
        }
    }
}
