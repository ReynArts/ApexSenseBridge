using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Web.Script.Serialization;
using ApexSenseBridgeTray.Common;

namespace ApexSenseBridgeTray.Services
{
    // A card references a built-in effect. A complete pattern stores only
    // tactile data, never the source game's matching keys or trigger side.
    internal sealed class UserTriggerPreset
    {
        public string Name { get; set; }
        public string BaseId { get; set; }
        public int Strength { get; set; }
        public bool NormalizedPower { get; set; }
        public int Rate { get; set; }
        public int StartRaw { get; set; }
        public int? ModeStart { get; set; }
        public int? FrequencyHz { get; set; }
        public TriggerPattern Pattern { get; set; }

        [ScriptIgnore]
        public string Summary
        {
            get
            {
                if (Pattern != null && Pattern.VibrationOnly)
                    return LocalizationManager.Format("Loc_PaletteRhythmSummary", Pattern.Rhythm.Levels.Length,
                        Pattern.Rhythm.StepMs, Pattern.Bands[0].StartPercent, Pattern.Bands[0].EndPercent,
                        Pattern.Rhythm.Loop ? "↻" : "1×");
                if (Pattern != null) return (Pattern.Rhythm == null ? "" : "∿  ") + LocalizationManager.Format("Loc_PalettePatternSummary",
                    Pattern.Bands.Count, Pattern.Clicks.Count, Pattern.Weapons.Count);
                var preset = TriggerEditorPresets.Find(BaseId);
                int power = preset.IsBand && !NormalizedPower
                    ? VibrationPower.Display(preset.LegacyMedium(Strength), false, 100) : Strength;
                var title = LocalizationManager.Get(preset.NameKey) + "   ·   " + power + "%";
                if (preset.IsWeapon) title += "   ·   " + LocalizationManager.Get("Loc_PaletteStart") +
                    " " + Math.Round(StartRaw * 100.0 / 255.0) + "%";
                if (ModeStart.HasValue) title += "   ·   " + LocalizationManager.Get("Loc_PaletteStart") + " " + ModeStart + "%";
                if (FrequencyHz.HasValue) title += "   ·   " + LocalizationManager.Format("Loc_PaletteRhythmHz", FrequencyHz);
                if (preset.IsWeapon && preset.Kind == TriggerEditorPresetKind.Pulsation)
                    title += "   ·   " + LocalizationManager.Get("Loc_TriggerStudioPresetFreq" +
                        (Rate == 0 ? "Low" : Rate == 1 ? "Medium" : "High"));
                return title;
            }
        }

        public bool IsValid()
        {
            if (string.IsNullOrWhiteSpace(Name) || Name.Length > 48 || Name.Any(char.IsControl)) return false;
            if (Pattern != null) return Pattern.IsValid();
            var preset = TriggerEditorPresets.Find(BaseId);
            return preset != null && (NormalizedPower
                    ? preset.IsBand && Strength >= 0 && Strength <= 100
                    : Strength >= 25 && Strength <= 150) &&
                (!ModeStart.HasValue || (ModeStart >= 0 && ModeStart <= 100)) &&
                (!FrequencyHz.HasValue || (FrequencyHz >= 1 && FrequencyHz <= 180)) &&
                Rate >= 0 && Rate <= 2 && StartRaw >= 0 && StartRaw <= 255;
        }
    }

    internal sealed class TriggerPattern
    {
        public int Boost { get; set; }
        public bool VibrationOnly { get; set; }
        public VibrationRhythm Rhythm { get; set; }
        public List<TriggerVibrationSegment> Bands { get; set; }
        public List<TriggerEffectItem> Clicks { get; set; }
        public List<TriggerWeaponPresetEffect> Weapons { get; set; }

        public static TriggerPattern Capture(TriggerKickdownProfile source)
        {
            var copy = source.Clone();
            return new TriggerPattern
            {
                Boost = copy.VibrationBoostPercent, Bands = copy.VibrationSegments, Rhythm = copy.Rhythm,
                Clicks = copy.Effects, Weapons = copy.WeaponPresets
            };
        }

        public bool IsValid()
        {
            return Boost >= 100 && Boost <= 1000 &&
                (Rhythm == null || Rhythm.IsValid()) &&
                (!VibrationOnly || (Rhythm != null && Bands != null && Bands.Count == 1)) &&
                Bands != null && Bands.Count <= 16 && Bands.All(b => b != null &&
                    (b.Rhythm == null || (string.IsNullOrEmpty(b.Curve) && b.Rhythm.IsValid())) &&
                    (string.IsNullOrEmpty(b.Curve) || b.Curve == "resistance" || b.Curve == "bow" || b.Curve == "pulsation") &&
                    b.StartPercent >= 0 && b.StartPercent < b.EndPercent && b.EndPercent <= 100 &&
                    b.MediumPercent >= 0 && b.MediumPercent <= (b.NormalizedPower ? 100 : 400) && b.Frequency >= 1 && b.Frequency <= 180) &&
                Clicks != null && Clicks.Count <= 8 && Clicks.All(c => c != null &&
                    c.Shape >= 0 && c.Shape <= 11 && c.StrengthPercent >= 0 && c.StrengthPercent <= 200 &&
                    c.PositionPercent >= 1 && c.PositionPercent <= 100 && c.EndPercent <= 100 &&
                    (c.EndPercent > c.PositionPercent || c.EndPercent == 100)) &&
                Weapons != null && Weapons.Count <= 8 && Weapons.All(w => w != null &&
                    TriggerEditorPresets.Find("weapon:" + w.Preset) != null &&
                    w.StrengthPercent >= 25 && w.StrengthPercent <= 200 &&
                    w.EndRaw <= 255 && (w.EndRaw > w.StartRaw || w.EndRaw == 255) &&
                    w.StartRaw >= 0 && w.StartRaw <= 255 && w.PeriodPercent >= 25 && w.PeriodPercent <= 200) &&
                Bands.Count + Clicks.Count + Weapons.Count > 0;
        }

        public TriggerKickdownProfile ApplyTo(TriggerKickdownProfile target)
        {
            if (!IsValid() || (target.Mode != 0x21 && (target.Mode != 0x25 || Bands.Count > 0 || Rhythm != null)))
                throw new InvalidOperationException();
            var result = target.Clone();
            result.Rhythm = Rhythm?.Clone();
            result.VibrationSegmentsSpecified = true;
            result.VibrationSegments = Bands.Select(b => b.Clone()).ToList();
            if (VibrationOnly)
            {
                result.VibrationSegments.AddRange(target.VibrationSegments
                    .Where(b => !string.IsNullOrEmpty(b.Curve)).Select(b => b.Clone()));
            }
            else
            {
                result.VibrationBoostPercent = Boost;
                result.Effects = Clicks.Select(c => c.Clone()).ToList();
                result.WeaponPresets = Weapons.Select(w => w.Clone()).ToList();
            }
            var first = Bands.FirstOrDefault();
            result.StartPercent = first == null ? 0 : first.StartPercent;
            result.ClickPercent = first == null ? (target.Mode == 0x25 ? 100 : 1) : first.EndPercent;
            result.MediumPercent = first == null ? 0 : first.MediumPercent;
            result.NormalizedPower = first != null && first.NormalizedPower;
            result.Frequency = first == null ? 85 : first.Frequency;
            return result;
        }
    }

    internal static class TriggerPresetLibrary
    {
        public static List<UserTriggerPreset> Load(string path)
        {
            if (!File.Exists(path)) return new List<UserTriggerPreset>();
            var items = new JavaScriptSerializer().Deserialize<List<UserTriggerPreset>>(File.ReadAllText(path));
            Validate(items);
            return items;
        }

        private static void Validate(List<UserTriggerPreset> items)
        {
            if (items == null || items.Any(p => p == null || !p.IsValid()) ||
                items.Select(p => p.Name).Distinct(StringComparer.OrdinalIgnoreCase).Count() != items.Count)
                throw new InvalidDataException();
        }

        public static void Save(string path, List<UserTriggerPreset> items)
        {
            Validate(items);
            Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(path)));
            var temp = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
            try
            {
                File.WriteAllText(temp, new JavaScriptSerializer().Serialize(items), new UTF8Encoding(false));
                if (File.Exists(path)) File.Replace(temp, path, path + ".bak");
                else File.Move(temp, path);
            }
            finally
            {
                if (File.Exists(temp)) File.Delete(temp);
            }
        }
    }
}
