using ApexSenseBridgeTray.Common;
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Web.Script.Serialization;

namespace ApexSenseBridgeTray.Services
{
    internal sealed class TriggerRawEvent
    {
        public long Ms;
        public string Side = "rt";
        public string Status = "off";
        public int Position;
        public int EnableBits;
        public byte[] Bytes = new byte[11];
        public bool IsInput;
        public int LeftPosition;
        public int RightPosition;

        public bool IsActive
        {
            get
            {
                if (!string.Equals(Status, "active", StringComparison.OrdinalIgnoreCase)) return false;
                if (Bytes == null || Bytes.Length < 11) return false;
                return Bytes[0] != 0 && Bytes[0] != 0x05;
            }
        }
    }

    internal sealed class RecordedTriggerEffect : INotifyPropertyChanged
    {
        private string labelOverride;
        private string bytesOverride;

        public string Side = "rt";
        public byte[] Bytes = new byte[11];
        public byte Mode;
        public int Mask;
        public uint Packed;
        public int Frequency;
        public string TypeKey = "other";
        public int StartZone;
        public int EndZone;
        public int[] ZoneStrengths = new int[10];
        public int Strength;
        public int SnapStrength;
        public int Occurrences;
        public long FirstMs;
        public long LastMs;
        public string Name = "";
        public string GameProcess = "";

        public string EffectId
        {
            get { return BytesDisplay; }
        }

        public string MatchKey
        {
            get { return Side + "|" + Mode.ToString(CultureInfo.InvariantCulture) + "|" + Mask + "|" + Packed; }
        }

        public bool IsFeedback { get { return Mode == 0x21; } }

        public string BytesDisplay
        {
            get
            {
                if (bytesOverride != null) return bytesOverride;
                if (Bytes == null || Bytes.Length == 0) return string.Empty;
                return string.Join(" ", Bytes.Take(11).Select(
                    b => b.ToString("X2", CultureInfo.InvariantCulture)));
            }
        }

        public int ActiveZoneCount
        {
            get { return ZoneStrengths.Count(value => value > 0); }
        }

        public bool IsLocalizedFeedback
        {
            get
            {
                return IsFeedback && ActiveZoneCount == 1 && StartZone > 0 && EndZone < 9;
            }
        }

        public int EndBoundaryPosition
        {
            get
            {
                if (EndZone >= 9) return 255;
                return ((EndZone + 1) * 256 + 9) / 10 - 1;
            }
        }

        public int StartBoundaryPosition
        {
            get { return (StartZone * 256 + 9) / 10; }
        }

        public int DefaultClickPercent
        {
            get
            {
                if (Mask != 0)
                {
                    return Math.Max(1, Math.Min(100, (int)Math.Round(EndBoundaryPosition * 100.0 / 255.0)));
                }
                return 80;
            }
        }

        public int DefaultStartPercent
        {
            get
            {
                if (Mask != 0)
                {
                    return Math.Max(0, Math.Min(99,
                        (int)Math.Round(StartBoundaryPosition * 100.0 / 255.0)));
                }
                return Math.Max(0, DefaultClickPercent - 15);
            }
        }

        public int DefaultMediumPercent
        {
            get
            {
                if (Mode == 0x25) return 0;
                if (Mode == 0x22)
                {
                    var level = Strength > 0 ? Strength : 1;
                    return Math.Max(1, Math.Min(300, (int)Math.Round(level * 37.5)));
                }
                if (Mode == 0x26 || Mode == 0x23 || Mode == 0x27)
                {
                    var peak = ZoneStrengths.Max();
                    if (peak < 1) peak = 1;
                    return Math.Max(1, Math.Min(300, (int)Math.Round(peak * 37.5)));
                }
                if (Mask != 0)
                {
                    var peak = ZoneStrengths.Max();
                    if (peak < 1) peak = 1;
                    return Math.Max(0, Math.Min(300, peak * 80));
                }
                if (Strength > 0) return Math.Max(0, Math.Min(300, Strength * 80));
                return 100;
            }
        }

        public int DefaultFrequency
        {
            get
            {
                if (Mode == 0x26 && Frequency > 0)
                {
                    return Math.Max(1, Math.Min(180, Frequency));
                }
                return 85;
            }
        }

        private static int BurstPercentForStrength(int strength)
        {
            if (strength <= 0) return 0;
            var force = strength * 8.0;
            var fraction = Math.Max(0.0, Math.Min(1.0, (force - 8.0) / (48.0 - 8.0)));
            var drive = 70.0 + (127.0 - 70.0) * fraction;
            return Math.Max(1, Math.Min(100, (int)Math.Round(drive / 127.0 * 100.0)));
        }

        public int DefaultWeaponShotPercent
        {
            get { return BurstPercentForStrength(Strength); }
        }

        public int DefaultBowSnapPercent
        {
            get { return BurstPercentForStrength(SnapStrength); }
        }

        private static int ZoneStartPosition(int zone)
        {
            return (Math.Max(0, Math.Min(9, zone)) * 256 + 9) / 10;
        }

        // Weapon (0x25) fires its burst when the trigger crosses the start of
        // the last active zone; Bow (0x22) starts drawing at the first active
        // zone and snaps at the start of the last active zone.
        public int DefaultWeaponPositionPercent
        {
            get
            {
                return Math.Max(1, Math.Min(100,
                    (int)Math.Round(ZoneStartPosition(EndZone) * 100.0 / 255.0)));
            }
        }

        public int DefaultBowStartPercent
        {
            get
            {
                return Math.Max(0, Math.Min(99,
                    (int)Math.Round(ZoneStartPosition(StartZone) * 100.0 / 255.0)));
            }
        }

        public int DefaultBowEndPercent
        {
            get
            {
                return Math.Max(1, Math.Min(100,
                    (int)Math.Round(ZoneStartPosition(EndZone) * 100.0 / 255.0)));
            }
        }

        public string Label
        {
            get
            {
                if (!string.IsNullOrEmpty(labelOverride)) return labelOverride;
                var description = TriggerEffectStudioService.DescribeEffect(this);
                return string.IsNullOrWhiteSpace(Name) ? description : Name + " · " + description;
            }
        }

        public string LabelOverride
        {
            get { return labelOverride; }
            set
            {
                if (labelOverride == value) return;
                labelOverride = value;
                OnPropertyChanged("Label");
                OnPropertyChanged("LabelOverride");
            }
        }

        public string BytesOverride
        {
            get { return bytesOverride; }
            set
            {
                if (bytesOverride == value) return;
                bytesOverride = value;
                OnPropertyChanged("BytesDisplay");
                OnPropertyChanged("BytesOverride");
            }
        }

        public event PropertyChangedEventHandler PropertyChanged;

        private void OnPropertyChanged(string name)
        {
            var handler = PropertyChanged;
            if (handler != null) handler(this, new PropertyChangedEventArgs(name));
        }
    }


    internal sealed class TriggerEffectItem
    {
        public int PositionPercent = 80;
        public int Shape = 0;
        public int StrengthPercent = 100;

        public TriggerEffectItem Clone()
        {
            return new TriggerEffectItem
            {
                PositionPercent = PositionPercent,
                Shape = Shape,
                StrengthPercent = StrengthPercent
            };
        }
    }

    internal sealed class TriggerEffectPreset
    {
        public int Id;
        public string IniName;
        public string LocalizationKey;

        public static readonly IReadOnlyList<TriggerEffectPreset> All = new[]
        {
            new TriggerEffectPreset { Id = 0, IniName = "button", LocalizationKey = "Loc_TriggerStudioShape0" },
            new TriggerEffectPreset { Id = 1, IniName = "shot", LocalizationKey = "Loc_TriggerStudioShape1" },
            new TriggerEffectPreset { Id = 2, IniName = "tick", LocalizationKey = "Loc_TriggerStudioShape2" },
            new TriggerEffectPreset { Id = 3, IniName = "soft", LocalizationKey = "Loc_TriggerStudioShape3" },
            new TriggerEffectPreset { Id = 4, IniName = "crisp", LocalizationKey = "Loc_TriggerStudioShape4" },
            new TriggerEffectPreset { Id = 5, IniName = "thock", LocalizationKey = "Loc_TriggerStudioShape5" },
            new TriggerEffectPreset { Id = 6, IniName = "double", LocalizationKey = "Loc_TriggerStudioShape6" },
            new TriggerEffectPreset { Id = 7, IniName = "snap", LocalizationKey = "Loc_TriggerStudioShape7" },
            new TriggerEffectPreset { Id = 8, IniName = "knock", LocalizationKey = "Loc_TriggerStudioShape8" },
            new TriggerEffectPreset { Id = 9, IniName = "press", LocalizationKey = "Loc_TriggerStudioShape9" },
            new TriggerEffectPreset { Id = 10, IniName = "clack", LocalizationKey = "Loc_TriggerStudioShape10" },
            new TriggerEffectPreset { Id = 11, IniName = "pop", LocalizationKey = "Loc_TriggerStudioShape11" }
        };

        public static TriggerEffectPreset ForId(int id)
        {
            foreach (var preset in All)
            {
                if (preset.Id == id) return preset;
            }
            return All[0];
        }

        public static string IniNameFor(int id)
        {
            return ForId(id).IniName;
        }

        public static int ParseShape(string name)
        {
            var value = (name ?? string.Empty).Trim().ToLowerInvariant();
            foreach (var preset in All)
            {
                if (value == preset.IniName) return preset.Id;
            }
            if (value == "weapon") return 1;
            int parsed;
            if (int.TryParse(value, NumberStyles.Integer, CultureInfo.InvariantCulture, out parsed))
            {
                for (var id = 0; id < All.Count; ++id)
                {
                    if (id == parsed) return id;
                }
            }
            return 0;
        }
    }

    // One custom trigger effect. A profile belongs to one game process and one
    // recorded trigger effect (identified by the raw effect bytes), and can be
    // renamed by the user. ApplyToBoth makes it cover every Feedback effect of
    // that game instead of only the recorded trigger.
    internal sealed class TriggerKickdownProfile
    {
        public string Id = "";
        public string Game = "";
        public string Name = "";
        public string EffectId = "";
        public string SourceSide = "rt";
        public bool MatchAnyFeedback = false;
        public byte Mode = 0x21;
        public int Mask;
        public uint Packed;
        public int StartPercent = 65;
        public int ClickPercent = 80;
        public int MediumPercent = 100;
        public int Frequency = 85;
        public List<TriggerEffectItem> Effects = new List<TriggerEffectItem>();

        public TriggerKickdownProfile Clone()
        {
            var copy = (TriggerKickdownProfile)MemberwiseClone();
            copy.Effects = new List<TriggerEffectItem>();
            if (Effects != null)
            {
                foreach (var effect in Effects) copy.Effects.Add(effect.Clone());
            }
            return copy;
        }

        public string EffectsIniValue()
        {
            if (Effects == null || Effects.Count == 0) return string.Empty;
            return string.Join(";", Effects
                .OrderBy(effect => effect.PositionPercent)
                .Select(effect =>
                    effect.PositionPercent.ToString(CultureInfo.InvariantCulture) + ":" +
                    TriggerEffectPreset.IniNameFor(effect.Shape) + ":" +
                    effect.StrengthPercent.ToString(CultureInfo.InvariantCulture)));
        }

        public string ToIniSection()
        {
            var ordered = (Effects ?? new List<TriggerEffectItem>())
                .OrderBy(effect => effect.PositionPercent).ToList();
            var first = ordered.Count > 0 ? ordered[0] : null;
            var builder = new StringBuilder();
            builder.AppendLine("[profile]");
            builder.AppendLine("game=" + OneLine(Game));
            builder.AppendLine("name=" + OneLine(Name));
            builder.AppendLine("effect_id=" + OneLine(EffectId));
            builder.AppendLine("side=" + (SourceSide == "lt" ? "lt" : "rt"));
            builder.AppendLine("mode=0x" + Mode.ToString("X2", CultureInfo.InvariantCulture));
            builder.AppendLine("match=" + (MatchAnyFeedback ? "any" : "exact"));
            builder.AppendLine("mask=" + Mask.ToString(CultureInfo.InvariantCulture));
            builder.AppendLine("packed=" + Packed.ToString(CultureInfo.InvariantCulture));
            builder.AppendLine("start=" + StartPercent.ToString(CultureInfo.InvariantCulture));
            builder.AppendLine("click=" + ClickPercent.ToString(CultureInfo.InvariantCulture));
            builder.AppendLine("medium=" + MediumPercent.ToString(CultureInfo.InvariantCulture));
            builder.AppendLine("burst=" + (first != null ? first.StrengthPercent : 0).ToString(CultureInfo.InvariantCulture));
            builder.AppendLine("shape=" + TriggerEffectPreset.IniNameFor(first != null ? first.Shape : 0));
            builder.AppendLine("frequency=" + Frequency.ToString(CultureInfo.InvariantCulture));
            builder.AppendLine("effects=" + EffectsIniValue());
            return builder.ToString();
        }

        public string DisplayName
        {
            get { return string.IsNullOrWhiteSpace(Name) ? Game : Name; }
        }

        public string DisplayDetail
        {
            get
            {
                var summary = TriggerEffectStudioService.DescribeProfile(this);
                return string.IsNullOrWhiteSpace(EffectId)
                    ? summary : EffectId + " · " + summary;
            }
        }

        private static string OneLine(string value)
        {
            return (value ?? string.Empty).Replace("\r", " ").Replace("\n", " ").Trim();
        }
    }

    internal sealed class TriggerStudioProfiles
    {
        private readonly List<TriggerKickdownProfile> profiles;

        private TriggerStudioProfiles(List<TriggerKickdownProfile> profiles)
        {
            this.profiles = profiles;
        }

        public static TriggerStudioProfiles Load(string path)
        {
            var loaded = new List<TriggerKickdownProfile>();
            try
            {
                if (!File.Exists(path)) return new TriggerStudioProfiles(loaded);
                TriggerKickdownProfile current = null;
                var effectsSeen = false;
                var recognizedFormat = false;
                var sawLegacy = false;
                var finished = new List<TriggerKickdownProfile>();

                Action finish = () =>
                {
                    if (current == null) return;
                    if (recognizedFormat && !string.IsNullOrWhiteSpace(current.Game))
                    {
                        if (string.IsNullOrWhiteSpace(current.Name)) current.Name = current.Game;
                        if (string.IsNullOrWhiteSpace(current.Id)) current.Id = Guid.NewGuid().ToString("N");
                        if (!effectsSeen) current.Effects = new List<TriggerEffectItem>();
                        finished.Add(current);
                    }
                    else
                    {
                        sawLegacy = true;
                    }
                    current = null;
                    effectsSeen = false;
                    recognizedFormat = false;
                };

                foreach (var raw in File.ReadAllLines(path, Encoding.UTF8))
                {
                    var line = raw.Trim().TrimStart('\uFEFF');
                    if (line.Length == 0 || line.StartsWith("#", StringComparison.Ordinal) ||
                        line.StartsWith(";", StringComparison.Ordinal))
                    {
                        continue;
                    }
                    if (string.Equals(line, "[profile]", StringComparison.OrdinalIgnoreCase))
                    {
                        finish();
                        current = new TriggerKickdownProfile();
                        effectsSeen = false;
                        recognizedFormat = false;
                        continue;
                    }
                    if (current == null) continue;
                    var separator = line.IndexOf('=');
                    if (separator <= 0) continue;
                    var key = line.Substring(0, separator).Trim().ToLowerInvariant();
                    var value = line.Substring(separator + 1).Trim();
                    switch (key)
                    {
                        case "id":
                            current.Id = value;
                            break;
                        case "game":
                            recognizedFormat = true;
                            current.Game = value;
                            break;
                        case "name":
                            current.Name = value;
                            break;
                        case "effect_id":
                            current.EffectId = value;
                            break;
                        case "side":
                            current.SourceSide = IsLeft(value) ? "lt" : "rt";
                            break;
                        case "mode":
                            byte mode;
                            var modeOk = value.StartsWith("0x", StringComparison.OrdinalIgnoreCase)
                                ? byte.TryParse(value.Substring(2), NumberStyles.HexNumber,
                                    CultureInfo.InvariantCulture, out mode)
                                : byte.TryParse(value, NumberStyles.Integer,
                                    CultureInfo.InvariantCulture, out mode);
                            if (modeOk) current.Mode = mode;
                            break;
                        case "match":
                            recognizedFormat = true;
                            current.MatchAnyFeedback =
                                string.Equals(value, "any", StringComparison.OrdinalIgnoreCase) ||
                                string.Equals(value, "all", StringComparison.OrdinalIgnoreCase) ||
                                string.Equals(value, "both", StringComparison.OrdinalIgnoreCase);
                            break;
                        case "mask":
                            current.Mask = ParseInt(value, 0, 0x3FF, 0);
                            break;
                        case "packed":
                            uint packed;
                            if (uint.TryParse(value, NumberStyles.Integer, CultureInfo.InvariantCulture, out packed))
                                current.Packed = packed;
                            break;
                        case "start":
                            current.StartPercent = ParseInt(value, 0, 99, 65);
                            break;
                        case "click":
                        case "end":
                            current.ClickPercent = ParseInt(value, 1, 100, 80);
                            break;
                        case "medium":
                            current.MediumPercent = ParseInt(value, 0, 300, 100);
                            break;
                        case "frequency":
                            current.Frequency = ParseInt(value, 1, 255, 85);
                            break;
                        case "effects":
                            effectsSeen = true;
                            current.Effects.Clear();
                            if (value.Length > 0)
                            {
                                foreach (var rawItem in value.Split(';'))
                                {
                                    var item = rawItem.Trim();
                                    if (item.Length == 0) continue;
                                    var pieces = item.Split(':');
                                    if (pieces.Length < 2) continue;
                                    int position;
                                    if (!int.TryParse(pieces[0].Trim(), NumberStyles.Integer,
                                            CultureInfo.InvariantCulture, out position))
                                    {
                                        continue;
                                    }
                                    var shape = TriggerEffectPreset.ParseShape(pieces[1]);
                                    var strength = 100;
                                    if (pieces.Length >= 3)
                                    {
                                        int.TryParse(pieces[2].Trim(), NumberStyles.Integer,
                                            CultureInfo.InvariantCulture, out strength);
                                    }
                                    if (current.Effects.Count >= 8) break;
                                    current.Effects.Add(new TriggerEffectItem
                                    {
                                        PositionPercent = ParseInt(position.ToString(CultureInfo.InvariantCulture), 1, 100, 80),
                                        Shape = Math.Max(0, Math.Min(11, shape)),
                                        StrengthPercent = ParseInt(strength.ToString(CultureInfo.InvariantCulture), 0, 200, 100)
                                    });
                                }
                            }
                            break;
                    }
                }
                finish();
                if (sawLegacy)
                {
                    try { new TriggerStudioProfiles(finished).Save(path); } catch { }
                }
                loaded.AddRange(finished);
            }
            catch
            {
                // A broken profile file must not break the Tray; the engine also
                // ignores malformed entries.
            }
            return new TriggerStudioProfiles(loaded);
        }

        public IList<TriggerKickdownProfile> All
        {
            get { return profiles; }
        }

        public bool HasProfiles
        {
            get { return profiles.Count > 0; }
        }

        public IList<string> Games
        {
            get
            {
                return profiles
                    .Where(profile => !string.IsNullOrWhiteSpace(profile.Game))
                    .Select(profile => profile.Game)
                    .Distinct(StringComparer.OrdinalIgnoreCase)
                    .OrderBy(game => game, StringComparer.OrdinalIgnoreCase)
                    .ToList();
            }
        }

        public IList<TriggerKickdownProfile> ForGame(string game)
        {
            if (string.IsNullOrWhiteSpace(game)) return new List<TriggerKickdownProfile>();
            return profiles
                .Where(profile => string.Equals(profile.Game, game, StringComparison.OrdinalIgnoreCase))
                .OrderBy(profile => profile.Name, StringComparer.OrdinalIgnoreCase)
                .Select(profile => profile.Clone())
                .ToList();
        }

        public TriggerKickdownProfile FindMatch(string game, string side, byte mode,
                                               int mask, uint packed)
        {
            var exact = profiles.FirstOrDefault(profile =>
                !profile.MatchAnyFeedback &&
                string.Equals(profile.Game, game, StringComparison.OrdinalIgnoreCase) &&
                string.Equals(profile.SourceSide, side, StringComparison.OrdinalIgnoreCase) &&
                profile.Mode == mode && profile.Mask == mask && profile.Packed == packed);
            if (exact != null) return exact.Clone();
            var any = profiles.FirstOrDefault(profile =>
                profile.MatchAnyFeedback &&
                string.Equals(profile.Game, game, StringComparison.OrdinalIgnoreCase) &&
                profile.Mode == mode);
            return any != null ? any.Clone() : null;
        }

        public void Upsert(TriggerKickdownProfile profile)
        {
            if (profile == null) return;
            if (string.IsNullOrWhiteSpace(profile.Name)) profile.Name = profile.Game;
            if (string.IsNullOrWhiteSpace(profile.Id))
            {
                var existing = profiles.FirstOrDefault(item =>
                    !item.MatchAnyFeedback && !profile.MatchAnyFeedback &&
                    string.Equals(item.Game, profile.Game, StringComparison.OrdinalIgnoreCase) &&
                    string.Equals(item.SourceSide, profile.SourceSide, StringComparison.OrdinalIgnoreCase) &&
                    item.Mode == profile.Mode && item.Mask == profile.Mask &&
                    item.Packed == profile.Packed);
                profile.Id = existing != null ? existing.Id : Guid.NewGuid().ToString("N");
            }
            profiles.RemoveAll(item => string.Equals(item.Id, profile.Id, StringComparison.OrdinalIgnoreCase));
            profiles.Add(profile.Clone());
        }

        public void Delete(TriggerKickdownProfile profile)
        {
            if (profile == null) return;
            profiles.RemoveAll(item => string.Equals(item.Id, profile.Id, StringComparison.OrdinalIgnoreCase));
        }

        public int DeleteGame(string game)
        {
            if (string.IsNullOrWhiteSpace(game)) return 0;
            return profiles.RemoveAll(profile =>
                string.Equals(profile.Game, game, StringComparison.OrdinalIgnoreCase));
        }

        public void Save(string path)
        {
            var directory = Path.GetDirectoryName(path);
            if (!string.IsNullOrEmpty(directory)) Directory.CreateDirectory(directory);
            var builder = new StringBuilder();
            foreach (var profile in profiles
                .OrderBy(item => item.Game, StringComparer.OrdinalIgnoreCase)
                .ThenBy(item => item.Name, StringComparer.OrdinalIgnoreCase))
            {
                builder.Append(profile.ToIniSection());
                builder.AppendLine();
            }
            var temp = path + ".tmp";
            File.WriteAllText(temp, builder.ToString(), new UTF8Encoding(false));
            if (File.Exists(path))
            {
                File.Copy(temp, path, true);
                File.Delete(temp);
            }
            else
            {
                File.Move(temp, path);
            }
        }

        // Export the vibration config for one game (or all games when game is
        // empty). The file uses the same [profile] format as trigger_profiles.ini.
        public int Export(string path, string game)
        {
            var selected = string.IsNullOrWhiteSpace(game)
                ? profiles.ToList()
                : profiles.Where(item =>
                    string.Equals(item.Game, game, StringComparison.OrdinalIgnoreCase)).ToList();
            if (selected.Count == 0) return 0;
            var directory = Path.GetDirectoryName(path);
            if (!string.IsNullOrEmpty(directory)) Directory.CreateDirectory(directory);
            var builder = new StringBuilder();
            foreach (var profile in selected
                .OrderBy(item => item.Game, StringComparer.OrdinalIgnoreCase)
                .ThenBy(item => item.Name, StringComparer.OrdinalIgnoreCase))
            {
                builder.Append(profile.ToIniSection());
                builder.AppendLine();
            }
            File.WriteAllText(path, builder.ToString(), new UTF8Encoding(false));
            return selected.Count;
        }

        // Import profiles from a config file. When targetGame is set, every
        // imported profile is applied to that game; otherwise each profile keeps
        // the game named in the file. Affected games are replaced as a whole.
        public int Import(string path, string targetGame, out string error,
                          out IList<string> affectedGames)
        {
            error = null;
            affectedGames = new List<string>();
            var loaded = Load(path);
            var incoming = new List<TriggerKickdownProfile>();
            foreach (var profile in loaded.All)
            {
                var clone = profile.Clone();
                if (!string.IsNullOrWhiteSpace(targetGame)) clone.Game = targetGame;
                clone.Game = (clone.Game ?? string.Empty).Trim();
                if (clone.Game.Length == 0) continue;
                if (string.IsNullOrWhiteSpace(clone.Name)) clone.Name = clone.Game;
                clone.Id = Guid.NewGuid().ToString("N");
                incoming.Add(clone);
            }
            if (incoming.Count == 0)
            {
                error = "no_profiles";
                return 0;
            }
            var games = incoming
                .Select(item => item.Game)
                .Distinct(StringComparer.OrdinalIgnoreCase)
                .ToList();
            profiles.RemoveAll(item => games.Any(game =>
                string.Equals(item.Game, game, StringComparison.OrdinalIgnoreCase)));
            foreach (var profile in incoming) profiles.Add(profile);
            affectedGames = games;
            return incoming.Count;
        }

        public static void WriteSinglePreview(string path, TriggerKickdownProfile profile)
        {
            var directory = Path.GetDirectoryName(path);
            if (!string.IsNullOrEmpty(directory)) Directory.CreateDirectory(directory);
            File.WriteAllText(path, profile.ToIniSection(), new UTF8Encoding(false));
        }

        public static void WritePreviewMix(string path, IEnumerable<TriggerKickdownProfile> profiles)
        {
            var directory = Path.GetDirectoryName(path);
            if (!string.IsNullOrEmpty(directory)) Directory.CreateDirectory(directory);
            var builder = new StringBuilder();
            foreach (var profile in profiles)
            {
                if (profile == null) continue;
                builder.AppendLine(profile.ToIniSection());
            }
            File.WriteAllText(path, builder.ToString(), new UTF8Encoding(false));
        }

        public TriggerKickdownProfile BuildDefault(RecordedTriggerEffect effect, string game)
        {
            var profile = new TriggerKickdownProfile
            {
                Game = game ?? string.Empty,
                Name = game ?? string.Empty,
                EffectId = effect.BytesDisplay,
                SourceSide = effect.Side,
                MatchAnyFeedback = false,
                Mode = effect.Mode,
                Mask = effect.Mask,
                Packed = effect.Packed,
                StartPercent = Math.Max(0, Math.Min(99, effect.DefaultStartPercent)),
                ClickPercent = Math.Max(1, Math.Min(100, effect.DefaultClickPercent)),
                MediumPercent = effect.DefaultMediumPercent,
                Frequency = effect.DefaultFrequency,
                Effects = new List<TriggerEffectItem>()
            };
            if (profile.StartPercent >= profile.ClickPercent)
            {
                profile.StartPercent = Math.Max(0, profile.ClickPercent - 1);
            }
            if (effect.Mode == 0x25)
            {
                profile.StartPercent = 0;
                profile.ClickPercent = 100;
                profile.MediumPercent = 0;
                profile.Frequency = 85;
                profile.Effects.Add(new TriggerEffectItem
                {
                    PositionPercent = effect.DefaultWeaponPositionPercent,
                    Shape = 1,
                    StrengthPercent = effect.DefaultWeaponShotPercent
                });
            }
            else if (effect.Mode == 0x22)
            {
                profile.StartPercent = effect.DefaultBowStartPercent;
                profile.ClickPercent = Math.Max(profile.StartPercent + 1, effect.DefaultBowEndPercent);
                profile.MediumPercent = effect.DefaultMediumPercent;
                profile.Frequency = 85;
                profile.Effects.Add(new TriggerEffectItem
                {
                    PositionPercent = profile.ClickPercent,
                    Shape = 1,
                    StrengthPercent = effect.DefaultBowSnapPercent
                });
            }
            return profile;
        }

        internal static bool IsLeft(string side)
        {
            side = (side ?? string.Empty).Trim().ToLowerInvariant();
            return side == "lt" || side == "left" || side == "l2";
        }

        private static int ParseInt(string value, int minimum, int maximum, int fallback)
        {
            int parsed;
            if (!int.TryParse(value, NumberStyles.Integer, CultureInfo.InvariantCulture, out parsed))
                return fallback;
            return Math.Max(minimum, Math.Min(maximum, parsed));
        }
    }

    internal sealed class TriggerRecordingSession
    {
        private readonly string logPath;
        private int startLineCount;
        private long startFileLength;
        private readonly JavaScriptSerializer serializer = new JavaScriptSerializer();

        public TriggerRecordingSession(string logPath)
        {
            this.logPath = logPath;
        }

        public DateTime StartedAt { get; private set; }
        public bool IsRecording { get; private set; }

        public void Start()
        {
            startLineCount = 0;
            startFileLength = 0;
            try
            {
                if (File.Exists(logPath))
                {
                    var info = new FileInfo(logPath);
                    startFileLength = info.Length;
                    startLineCount = ReadLinesShared(logPath).Length;
                }
            }
            catch (Exception ex)
            {
                startLineCount = 0;
                startFileLength = 0;
                AppLog.WriteLine("tray_detection.log",
                    "[TriggerStudio] Could not read trigger log at start: " + ex.Message);
            }
            StartedAt = DateTime.Now;
            IsRecording = true;
            AppLog.WriteLine("tray_detection.log",
                "[TriggerStudio] Recording started: lines=" + startLineCount +
                ", bytes=" + startFileLength);
        }

        public IList<RecordedTriggerEffect> Stop()
        {
            IsRecording = false;
            List<string> lines;
            try
            {
                if (!File.Exists(logPath))
                {
                    AppLog.WriteLine("tray_detection.log",
                        "[TriggerStudio] Recording stopped: trigger log does not exist.");
                    return new List<RecordedTriggerEffect>();
                }
                lines = ReadLinesShared(logPath).ToList();
            }
            catch (Exception ex)
            {
                AppLog.WriteLine("tray_detection.log",
                    "[TriggerStudio] Could not read trigger log at stop: " + ex.Message);
                return new List<RecordedTriggerEffect>();
            }

            // If a new session truncated the file while recording, treat all
            // current lines as the recording window.
            var prefixCount = startLineCount;
            try
            {
                if (new FileInfo(logPath).Length < startFileLength) prefixCount = 0;
            }
            catch
            {
                prefixCount = 0;
            }
            prefixCount = Math.Max(0, Math.Min(prefixCount, lines.Count));

            var active = new Dictionary<string, TriggerRawEvent>(StringComparer.OrdinalIgnoreCase);
            var prefixInputSeen = false;
            var lastPrefixLeft = 0;
            var lastPrefixRight = 0;
            for (var index = 0; index < prefixCount; ++index)
            {
                TriggerRawEvent ev;
                if (!TryParseEvent(lines[index], out ev)) continue;
                if (ev.IsInput)
                {
                    prefixInputSeen = true;
                    lastPrefixLeft = ev.LeftPosition;
                    lastPrefixRight = ev.RightPosition;
                    continue;
                }
                if (ev.IsActive)
                {
                    active[ev.Side] = ev;
                }
                else if (string.Equals(ev.Status, "off", StringComparison.OrdinalIgnoreCase))
                {
                    active.Remove(ev.Side);
                }
            }

            var recorded = new Dictionary<string, RecordedTriggerEffect>(StringComparer.Ordinal);
            var parseFailures = 0;
            var windowEvents = 0;
            var inputSamples = 0;
            var maxLeft = prefixInputSeen ? lastPrefixLeft : 0;
            var maxRight = prefixInputSeen ? lastPrefixRight : 0;
            foreach (var ev in active.Values)
            {
                AddRecorded(recorded, ev);
            }
            for (var index = 0; index < prefixCount; ++index)
            {
                TriggerRawEvent ignored;
                if (!TryParseEvent(lines[index], out ignored)) ++parseFailures;
            }
            for (var index = prefixCount; index < lines.Count; ++index)
            {
                TriggerRawEvent ev;
                if (!TryParseEvent(lines[index], out ev))
                {
                    ++parseFailures;
                    continue;
                }
                if (ev.IsInput)
                {
                    ++inputSamples;
                    maxLeft = Math.Max(maxLeft, ev.LeftPosition);
                    maxRight = Math.Max(maxRight, ev.RightPosition);
                    continue;
                }
                ++windowEvents;
                if (!ev.IsActive) continue;
                AddRecorded(recorded, ev);
            }
            var pressedSides = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            const int pressThreshold = 48;
            if (maxLeft >= pressThreshold) pressedSides.Add("lt");
            if (maxRight >= pressThreshold) pressedSides.Add("rt");
            var beforeFilter = recorded.Count;
            if (pressedSides.Count > 0)
            {
                recorded = recorded
                    .Where(pair => pressedSides.Contains(pair.Value.Side))
                    .ToDictionary(pair => pair.Key, pair => pair.Value, StringComparer.Ordinal);
            }
            AppLog.WriteLine("tray_detection.log",
                "[TriggerStudio] Recording stopped: lines=" + lines.Count +
                ", prefix=" + prefixCount + ", window=" + windowEvents +
                ", parsed=" + (lines.Count - parseFailures) +
                ", prefixActive=" + active.Count +
                ", parseFailures=" + parseFailures +
                ", inputSamples=" + inputSamples +
                ", maxLeft=" + maxLeft + ", maxRight=" + maxRight +
                ", pressedSides=" + string.Join("/", pressedSides) +
                ", effects=" + beforeFilter + "->" + recorded.Count);
            return recorded.Values
                .OrderBy(effect => effect.FirstMs)
                .ThenByDescending(effect => effect.IsFeedback)
                .ThenBy(effect => effect.Side)
                .ToList();
        }

        private static string[] ReadLinesShared(string path)
        {
            using (var stream = new FileStream(path, FileMode.Open, FileAccess.Read,
                                               FileShare.ReadWrite | FileShare.Delete))
            using (var reader = new StreamReader(stream, Encoding.UTF8, true))
            {
                var lines = new List<string>();
                string line;
                while ((line = reader.ReadLine()) != null) lines.Add(line);
                return lines.ToArray();
            }
        }

        private static void AddRecorded(Dictionary<string, RecordedTriggerEffect> recorded,
                                        TriggerRawEvent ev)
        {
            var effect = TriggerEffectStudioService.Decode(ev);
            if (effect == null) return;
            RecordedTriggerEffect existing;
            if (recorded.TryGetValue(effect.MatchKey, out existing))
            {
                existing.Occurrences += 1;
                existing.LastMs = Math.Max(existing.LastMs, ev.Ms);
            }
            else
            {
                effect.Occurrences = 1;
                effect.FirstMs = ev.Ms;
                effect.LastMs = ev.Ms;
                recorded[effect.MatchKey] = effect;
            }
        }

        private bool TryParseEvent(string line, out TriggerRawEvent ev)
        {
            ev = null;
            if (string.IsNullOrWhiteSpace(line)) return false;
            try
            {
                var dict = serializer.Deserialize<Dictionary<string, object>>(line);
                if (dict == null) return false;
                var result = new TriggerRawEvent();
                object value;
                if (dict.TryGetValue("kind", out value) && value != null &&
                    string.Equals(Convert.ToString(value, CultureInfo.InvariantCulture),
                        "input", StringComparison.OrdinalIgnoreCase))
                {
                    result.IsInput = true;
                    result.Status = "input";
                    if (dict.TryGetValue("left", out value) && value != null)
                        result.LeftPosition = Convert.ToInt32(value, CultureInfo.InvariantCulture);
                    if (dict.TryGetValue("right", out value) && value != null)
                        result.RightPosition = Convert.ToInt32(value, CultureInfo.InvariantCulture);
                    ev = result;
                    return true;
                }
                if (dict.TryGetValue("ms", out value) && value != null)
                    result.Ms = Convert.ToInt64(value, CultureInfo.InvariantCulture);
                if (dict.TryGetValue("side", out value) && value != null)
                    result.Side = Convert.ToString(value, CultureInfo.InvariantCulture);
                if (dict.TryGetValue("status", out value) && value != null)
                    result.Status = Convert.ToString(value, CultureInfo.InvariantCulture);
                if (dict.TryGetValue("position", out value) && value != null)
                    result.Position = Convert.ToInt32(value, CultureInfo.InvariantCulture);
                if (dict.TryGetValue("enable_bits", out value) && value != null)
                    result.EnableBits = Convert.ToInt32(value, CultureInfo.InvariantCulture);
                if (dict.TryGetValue("bytes", out value) && value != null)
                {
                    var items = value as object[];
                    var enumerable = value as System.Collections.IEnumerable;
                    if (items == null && enumerable != null)
                    {
                        var list = new List<object>();
                        foreach (var item in enumerable) list.Add(item);
                        items = list.ToArray();
                    }
                    if (items == null || items.Length != 11) return false;
                    for (var index = 0; index < 11; ++index)
                    {
                        result.Bytes[index] = Convert.ToByte(items[index], CultureInfo.InvariantCulture);
                    }
                }
                ev = result;
                return true;
            }
            catch
            {
                return false;
            }
        }
    }

    internal static class TriggerEffectStudioService
    {
        public static RecordedTriggerEffect Decode(TriggerRawEvent ev)
        {
            if (ev == null || ev.Bytes == null || ev.Bytes.Length < 11) return null;
            if (!ev.IsActive) return null;
            var bytes = ev.Bytes;
            var effect = new RecordedTriggerEffect
            {
                Side = TriggerStudioProfiles.IsLeft(ev.Side) ? "lt" : "rt",
                Bytes = (byte[])bytes.Clone(),
                Mode = bytes[0],
                Frequency = bytes[9],
                TypeKey = "other"
            };
            if (bytes[0] == 0x21 || bytes[0] == 0x26 || bytes[0] == 0x25 || bytes[0] == 0x22)
            {
                effect.Mask = bytes[1] | (bytes[2] << 8);
                if (effect.Mask == 0) return null;
                var first = 10;
                var last = 0;
                for (var zone = 0; zone < 10; ++zone)
                {
                    if ((effect.Mask & (1 << zone)) == 0) continue;
                    first = Math.Min(first, zone);
                    last = zone;
                }
                effect.StartZone = first;
                effect.EndZone = last;
                effect.Packed = (uint)bytes[3] | ((uint)bytes[4] << 8) |
                                ((uint)bytes[5] << 16) | ((uint)bytes[6] << 24);
                if (bytes[0] == 0x25 || bytes[0] == 0x22)
                {
                    effect.TypeKey = bytes[0] == 0x25 ? "weapon" : "bow";
                    effect.Strength = (bytes[3] & 0x07) + 1;
                    effect.SnapStrength = ((bytes[3] >> 3) & 0x07) + 1;
                    return effect;
                }
                for (var zone = 0; zone < 10; ++zone)
                {
                    if ((effect.Mask & (1 << zone)) == 0) continue;
                    effect.ZoneStrengths[zone] =
                        (int)((effect.Packed >> (zone * 3)) & 0x07U) + 1;
                }
                if (bytes[0] == 0x26 && bytes[9] <= 30)
                {
                    effect.TypeKey = "rhythm";
                }
                else
                {
                    effect.TypeKey = bytes[0] == 0x21 ? "feedback" : "vibration";
                }
                return effect;
            }
            if (bytes[0] == 0x23 || bytes[0] == 0x27)
            {
                effect.TypeKey = "rhythm";
                effect.Mask = bytes[1] | (bytes[2] << 8);
                effect.Packed = (uint)bytes[3] | ((uint)bytes[4] << 8) |
                                ((uint)bytes[5] << 16) | ((uint)bytes[6] << 24);
                var firstZone = 10;
                var lastZone = 0;
                for (var zone = 0; zone < 10; ++zone)
                {
                    if ((effect.Mask & (1 << zone)) == 0) continue;
                    firstZone = Math.Min(firstZone, zone);
                    lastZone = zone;
                }
                effect.StartZone = firstZone == 10 ? 0 : firstZone;
                effect.EndZone = lastZone;
                return effect;
            }
            return effect;
        }

        public static string DescribeEffect(RecordedTriggerEffect effect)
        {
            if (effect == null) return string.Empty;
            var side = effect.Side == "lt"
                ? LocalizationManager.Get("Loc_TriggerStudioSideLeft")
                : LocalizationManager.Get("Loc_TriggerStudioSideRight");
            var type = LocalizationManager.Get("Loc_TriggerStudioType" + Capitalize(effect.TypeKey));
            if (type.StartsWith("Loc_", StringComparison.Ordinal)) type = effect.TypeKey;
            string zones = string.Empty;
            if (effect.Mask != 0)
            {
                if (effect.StartZone == effect.EndZone)
                {
                    zones = string.Format(
                        LocalizationManager.Get("Loc_TriggerStudioZoneOneFormat"),
                        effect.StartZone,
                        ZoneStartPercent(effect.StartZone),
                        ZoneEndPercent(effect.StartZone));
                }
                else
                {
                    zones = string.Format(
                        LocalizationManager.Get("Loc_TriggerStudioZoneRangeFormat"),
                        effect.StartZone,
                        effect.EndZone,
                        ZoneStartPercent(effect.StartZone),
                        ZoneEndPercent(effect.EndZone));
                }
            }
            string strength = string.Empty;
            if (effect.TypeKey == "weapon" || effect.TypeKey == "bow")
            {
                strength = string.Format(
                    LocalizationManager.Get("Loc_TriggerStudioStrengthFormat"), effect.Strength);
            }
            else if (effect.Mask != 0 &&
                     (effect.TypeKey == "feedback" || effect.TypeKey == "vibration"))
            {
                var peak = effect.ZoneStrengths.Max();
                strength = string.Format(
                    LocalizationManager.Get("Loc_TriggerStudioStrengthFormat"), peak);
            }
            var parts = new List<string> { side, type };
            if (zones.Length > 0) parts.Add(zones);
            if (strength.Length > 0) parts.Add(strength);
            return string.Join(" · ", parts);
        }

        public static string DescribeRawBytes(RecordedTriggerEffect effect)
        {
            if (effect == null || effect.Bytes == null) return string.Empty;
            return string.Join(" ", effect.Bytes.Select(b => b.ToString("X2", CultureInfo.InvariantCulture)));
        }

        public static string DescribeProfile(TriggerKickdownProfile profile)
        {
            if (profile == null) return string.Empty;
            if (profile.Mode == 0x25)
            {
                var shots = profile.Effects ?? new List<TriggerEffectItem>();
                if (shots.Count == 0)
                    return LocalizationManager.Get("Loc_TriggerStudioWeaponNoEffectsShort");
                if (shots.Count == 1)
                {
                    return string.Format(LocalizationManager.Get("Loc_TriggerStudioShotSummaryFormat"),
                        shots[0].PositionPercent, shots[0].StrengthPercent);
                }
                return string.Format(LocalizationManager.Get("Loc_TriggerStudioShotsSummaryFormat"),
                    string.Join(", ", shots.OrderBy(item => item.PositionPercent)
                        .Select(item => item.PositionPercent + "%")));
            }
            var parts = new List<string>
            {
                string.Format(LocalizationManager.Get("Loc_TriggerStudioBandSummaryFormat"),
                    profile.StartPercent, profile.ClickPercent)
            };
            if (profile.Effects == null || profile.Effects.Count == 0)
            {
                parts.Add(LocalizationManager.Get("Loc_TriggerStudioNoEffectsShort"));
            }
            else
            {
                parts.Add(string.Format(LocalizationManager.Get("Loc_TriggerStudioEffectsCountFormat"),
                    profile.Effects.Count));
            }
            return string.Join(" · ", parts);
        }

        public static string SideLabel(string side)
        {
            return side == "lt"
                ? LocalizationManager.Get("Loc_TriggerStudioSideLeft")
                : LocalizationManager.Get("Loc_TriggerStudioSideRight");
        }

        public static bool IsLeft(string side)
        {
            return TriggerStudioProfiles.IsLeft(side);
        }

        private static string Capitalize(string value)
        {
            if (string.IsNullOrEmpty(value)) return string.Empty;
            return char.ToUpperInvariant(value[0]) + value.Substring(1);
        }

        private static int ZoneStartPercent(int zone)
        {
            return (int)Math.Round(zone * 10.0);
        }

        private static int ZoneEndPercent(int zone)
        {
            return (int)Math.Round((zone + 1) * 10.0);
        }
    }
}
