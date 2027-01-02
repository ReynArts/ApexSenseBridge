using ApexSenseBridge.Common;
using ApexSenseBridgeTray.Services;
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Web.Script.Serialization;

namespace ApexSenseBridgeTray.Models
{
    public sealed class ControllerCalibration
    {
        public int TriggerStrengthPercent { get; set; } = 100;
        public int VibrationStrengthPercent { get; set; } = 100;
        public int HapticThresholdPercent { get; set; } = 12;
        public bool EnableRumble { get; set; } = true;
        public bool SyncLightbar { get; set; }
        // Upper limit for the synchronized lightbar. The engine uses the lower
        // of this and the brightness saved in Flydigi Space Station.
        public int LightbarBrightnessPercent { get; set; } = 100;
        public int GyroStrengthPercent { get; set; } = 100;
        public int GyroYawStrengthPercent { get; set; } = 100;

        internal void Normalize(string model, int triggerMaximum, int vibrationMaximum)
        {
            TriggerStrengthPercent = Math.Max(0, Math.Min(triggerMaximum, TriggerStrengthPercent));
            VibrationStrengthPercent = Math.Max(0, Math.Min(vibrationMaximum, VibrationStrengthPercent));
            HapticThresholdPercent = model == "apex6" ? 0 : Math.Max(0, Math.Min(95, HapticThresholdPercent));
            SyncLightbar = (model == "apex5" || model == "apex6") && SyncLightbar;
            LightbarBrightnessPercent = model == "apex5" || model == "apex6" ? Math.Max(0, Math.Min(100, LightbarBrightnessPercent)) : 100;
            GyroStrengthPercent = model == "apex4" ? Math.Max(25, Math.Min(400, GyroStrengthPercent)) : 100;
            GyroYawStrengthPercent = model == "apex4" ? Math.Max(25, Math.Min(400, GyroYawStrengthPercent)) : 100;
        }
    }

    public sealed class GameTuning
    {
        public int TriggerStrengthPercent { get; set; }
        public int VibrationStrengthPercent { get; set; }
        public int HapticThresholdPercent { get; set; }
        public bool VibrationAlways { get; set; }
        public string LightbarColor { get; set; }

        public GameTuning()
        {
            TriggerStrengthPercent = 100;
            VibrationStrengthPercent = 100;
            HapticThresholdPercent = 12;
        }

        public GameTuning Clone()
        {
            return new GameTuning
            {
                TriggerStrengthPercent = Math.Max(0, Math.Min(200, TriggerStrengthPercent)),
                VibrationStrengthPercent = Math.Max(0, Math.Min(200, VibrationStrengthPercent)),
                HapticThresholdPercent = Math.Max(0, Math.Min(95, HapticThresholdPercent)),
                VibrationAlways = VibrationAlways,
                LightbarColor = TraySettings.NormalizeLightbarColor(LightbarColor)
            };
        }

        internal int EffectiveVibration(bool vibrationEnabled)
        {
            return vibrationEnabled || VibrationAlways ? VibrationStrengthPercent : 0;
        }

        internal void SetVibration(int percent, bool vibrationEnabled)
        {
            VibrationStrengthPercent = percent;
            if (!vibrationEnabled) VibrationAlways = percent > 0;
        }
    }

    public class TraySettings
    {
        public bool DualBridgeEnabled { get; set; }
        public bool DualRumbleMirrorEnabled { get; set; }

        public bool AutoDetectGames { get; set; }
        public bool TriggerOnAdaptiveTriggers { get; set; }
        public bool TriggerOnHapticFeedback { get; set; }
        public bool HideRecentGames { get; set; }
        public bool EnableNotifications { get; set; }
        public bool StartBridgeAtStartup { get; set; }
        public bool ManualBridgeWaitForever { get; set; }
        public bool EnableRumble { get; set; }
        public bool SyncLightbar { get; set; }
        public string LightbarColor { get; set; }
        public bool ZoneEmulation { get; set; }
        public bool Apex6Rate2kHz { get; set; }
        public int HapticThresholdPercent { get; set; }
        public int TriggerStrengthPercent { get; set; }
        public int VibrationStrengthPercent { get; set; }
        public string StickTouchpadMode { get; set; }
        public string StickTouchpadButton { get; set; }
        public bool AudioHapticsEnabled { get; set; }
        public int AudioHapticsStrengthPercent { get; set; }
        public int AudioHapticsDelayMs { get; set; }
        public int AudioHapticsHoovesPercent { get; set; }
        public bool AudioHapticsKeepGameVibration { get; set; }
        public Dictionary<string, bool> AudioHapticsGames { get; set; }
        public List<string> XboxPadGames { get; set; }
        public bool SpeakerAudioRoutingEnabled { get; set; }
        public string SpeakerAudioOutputDeviceId { get; set; }
        public int SpeakerAudioGainPercent { get; set; }
        public bool MicrophoneAudioRoutingEnabled { get; set; }
        public string MicrophoneAudioDeviceId { get; set; }
        public int Apex4GyroStrengthPercent { get; set; }
        public int Apex4GyroYawStrengthPercent { get; set; }
        public Dictionary<string, string> GameExecutables { get; set; }
        public int InitializationTimeoutSeconds { get; set; }
        // Manual bridge mode describes the current process session, not a
        // durable preference. Persisting it leaves automatic detection paused
        // after a Tray restart without recreating the manual engine session.
        [ScriptIgnore]
        public string ForcedProfile { get; set; }
        public string Language { get; set; }
        public bool SendVersionStats { get; set; }
        public string InstallId { get; set; }
        public bool? ReceivePreReleases { get; set; }
        public string StatisticsOptOutApplied { get; set; }
        // The support callout is introduced once, then never again.
        public bool SupportHintShown { get; set; }
        public bool ExtendedVibrationAcknowledged { get; set; }
        public List<string> ExcludedGames { get; set; }
        public List<string> ManualFixAllowedGames { get; set; }
        public Dictionary<string, int> ApexProfileSlots { get; set; }
        public Dictionary<string, GameTuning> GameTunings { get; set; }
        public List<string> CustomGameTitles { get; set; }
        // Experimental: looks for the button icons in the running game and turns them into Xbox ones.
        public bool XboxIcons { get; set; }
        public KeyCombination XboxIconsSearchKeys { get; set; }
        public KeyCombination XboxIconsOriginalKeys { get; set; }
        // Legacy scalar preferences remain for migration, not as an active
        // cross-model calibration. Never persist the last connected model.
        public Dictionary<string, ControllerCalibration> ControllerCalibrations { get; set; }
        public string SelectedControllerKey { get; set; }
        public string UpdateAttemptVersion { get; set; }
        public string UpdatePackageFailedVersion { get; set; }

        public static bool IsCalibrationModel(string model)
        {
            return model == "apex4" || model == "apex5" || model == "apex6";
        }

        public int MaxVibrationPercent(string model)
        {
            return model == "apex6" && !ExtendedVibrationAcknowledged ? 100 : 200;
        }

        public int MaxTriggerPercent(string model)
        {
            return model == "apex6" && ExtendedVibrationAcknowledged ? 200 : 100;
        }

        internal static bool CrossesExtendedVibration(string model, double previous, double requested)
        {
            return model == "apex6" && previous <= 100 && requested > 100;
        }

        public ControllerCalibration GetControllerCalibration(string model)
        {
            if (!IsCalibrationModel(model)) return null;
            lock (this)
            {
                if (ControllerCalibrations == null)
                    ControllerCalibrations = new Dictionary<string, ControllerCalibration>();
                ControllerCalibration calibration;
                if (!ControllerCalibrations.TryGetValue(model, out calibration) || calibration == null)
                {
                    // Preserve existing users' strengths/rumble on first migration.
                    // Hardware-specific settings only migrate to their own model.
                    calibration = new ControllerCalibration
                    {
                        TriggerStrengthPercent = TriggerStrengthPercent,
                        VibrationStrengthPercent = VibrationStrengthPercent,
                        HapticThresholdPercent = HapticThresholdPercent,
                        EnableRumble = EnableRumble,
                        SyncLightbar = model == "apex5" && SyncLightbar,
                        GyroStrengthPercent = Apex4GyroStrengthPercent,
                        GyroYawStrengthPercent = Apex4GyroYawStrengthPercent
                    };
                    ControllerCalibrations[model] = calibration;
                }
                calibration.Normalize(model, MaxTriggerPercent(model), MaxVibrationPercent(model));
                return calibration;
            }
        }

        internal string BuildControllerCalibrationArguments(GameTuning gameTuning = null)
        {
            lock (this)
            {
                var result = new System.Text.StringBuilder();
                var tuning = gameTuning != null ? gameTuning.Clone() : null;
                foreach (var model in new[] { "apex4", "apex5", "apex6" })
                {
                    var c = GetControllerCalibration(model);
                    int trigger = c.TriggerStrengthPercent;
                    int vibration = c.VibrationStrengthPercent;
                    int threshold = c.HapticThresholdPercent;
                    if (tuning != null)
                    {
                        trigger = Math.Min(MaxTriggerPercent(model), tuning.TriggerStrengthPercent);
                        vibration = Math.Min(MaxVibrationPercent(model), tuning.VibrationStrengthPercent);
                        if (model != "apex6") threshold = tuning.HapticThresholdPercent;
                    }
                    bool rumble = c.EnableRumble || (tuning != null && tuning.VibrationAlways && vibration > 0);
                    if (!rumble && IsManualMode && HasGameTuning(item => item.VibrationAlways && item.VibrationStrengthPercent > 0))
                    {
                        rumble = true;
                        vibration = 0;
                    }
                    result.AppendFormat(System.Globalization.CultureInfo.InvariantCulture,
                        " --controller-calibration {0}:{1}:{2}:{3}:{4}:{5}:{6}:{7}:{8}",
                        model, trigger, vibration,
                        threshold, rumble ? 1 : 0, c.SyncLightbar ? 1 : 0,
                        c.GyroStrengthPercent, c.GyroYawStrengthPercent, c.LightbarBrightnessPercent);
                }
                return result.ToString();
            }
        }

        private bool IsManualMode
        {
            get { return !string.IsNullOrWhiteSpace(ForcedProfile) && ForcedProfile != "none"; }
        }

        private bool HasGameTuning(Predicate<GameTuning> match)
        {
            lock (this)
            {
                if (GameTunings == null) return false;
                foreach (var item in GameTunings.Values)
                    if (item != null && match(item)) return true;
                return false;
            }
        }

        internal static string NormalizeLightbarColor(string color)
        {
            var text = (color ?? string.Empty).Trim().TrimStart('#');
            uint value;
            return text.Length == 6 && uint.TryParse(text, System.Globalization.NumberStyles.AllowHexSpecifier,
                System.Globalization.CultureInfo.InvariantCulture, out value) ? text.ToUpperInvariant() : null;
        }

        internal string EffectiveLightbarColor(GameTuning tuning)
        {
            return (tuning != null ? NormalizeLightbarColor(tuning.LightbarColor) : null) ?? NormalizeLightbarColor(LightbarColor);
        }

        internal string BuildLightbarColorArguments(GameTuning tuning)
        {
            var color = EffectiveLightbarColor(tuning);
            if (color != null) return " --lightbar-color " + color;
            return IsManualMode && HasGameTuning(item => NormalizeLightbarColor(item.LightbarColor) != null)
                ? " --lightbar-color none" : string.Empty;
        }

        internal SessionTuningChange BuildLiveTuning(string gameTitle, string model)
        {
            if (!IsCalibrationModel(model)) return null;
            var calibration = GetControllerCalibration(model);
            var tuning = GetGameTuning(gameTitle);
            int trigger = tuning != null ? tuning.TriggerStrengthPercent : calibration.TriggerStrengthPercent;
            int vibration = tuning != null ? tuning.EffectiveVibration(calibration.EnableRumble)
                : calibration.EnableRumble ? calibration.VibrationStrengthPercent : 0;
            vibration = Math.Min(MaxVibrationPercent(model), vibration);
            var change = new SessionTuningChange
            {
                TriggerStrengthPercent = (uint)Math.Max(0, Math.Min(MaxTriggerPercent(model), trigger)),
                VibrationStrengthPercent = (uint)Math.Max(0, vibration)
            };
            if (model == "apex6") AddAudioHaptics(change, gameTitle);
            if (model != "apex4") change.LightbarColor = SessionTuningChange.EncodeColor(EffectiveLightbarColor(tuning));
            return change;
        }

        internal const int AudioHapticsDefaultDelayMs = 104;
        internal const int AudioHapticsMinimumDelayMs = 40;
        internal const int AudioHapticsMaximumDelayMs = 304;
        internal const int AudioHapticsDefaultHoovesPercent = 80;

        internal void AddAudioHaptics(SessionTuningChange change, string gameTitle)
        {
            NormalizeAudioHaptics();
            change.AudioHaptics = IsAudioHapticsEnabled(gameTitle);
            change.AudioHapticsStrengthPercent = (uint)AudioHapticsStrengthPercent;
            change.AudioHapticsDelayMs = (uint)AudioHapticsDelayMs;
            change.AudioHapticsHoovesPercent = (uint)AudioHapticsHoovesPercent;
            change.AudioHapticsKeepGameVibration = AudioHapticsKeepGameVibration;
        }

        internal void NormalizeAudioHaptics()
        {
            AudioHapticsStrengthPercent = Math.Max(0, Math.Min(200, AudioHapticsStrengthPercent));
            AudioHapticsDelayMs = Math.Max(AudioHapticsMinimumDelayMs, Math.Min(AudioHapticsMaximumDelayMs, AudioHapticsDelayMs));
            AudioHapticsHoovesPercent = Math.Max(0, Math.Min(100, AudioHapticsHoovesPercent));
        }

        public bool? GetGameAudioHaptics(string normalizedOrTitle)
        {
            if (string.IsNullOrWhiteSpace(normalizedOrTitle)) return null;
            lock (this)
            {
                if (AudioHapticsGames == null) return null;
                foreach (var item in AudioHapticsGames)
                {
                    if (string.Equals(item.Key, normalizedOrTitle.Trim(), StringComparison.OrdinalIgnoreCase)) return item.Value;
                }
                return null;
            }
        }

        public bool IsAudioHapticsEnabled(string normalizedOrTitle)
        {
            return GetGameAudioHaptics(normalizedOrTitle) ?? IsAudioHapticsDefault(normalizedOrTitle);
        }

        internal Func<string, bool> IsSupportedGame { get; set; }
        internal Func<string, bool> IsCertifiedGame { get; set; }

        internal bool IsAudioHapticsDefault(string normalizedOrTitle)
        {
            var supported = IsSupportedGame;
            return AudioHapticsEnabled && (string.IsNullOrWhiteSpace(normalizedOrTitle) ||
                supported == null || !supported(normalizedOrTitle));
        }

        public void SetGameAudioHaptics(string normalized, string title, bool? enabled)
        {
            lock (this)
            {
                var games = new Dictionary<string, bool>(StringComparer.OrdinalIgnoreCase);
                if (AudioHapticsGames != null)
                    foreach (var item in AudioHapticsGames) games[item.Key] = item.Value;
                foreach (var key in new[] { normalized, title })
                {
                    if (string.IsNullOrWhiteSpace(key)) continue;
                    if (enabled.HasValue) games[key.Trim()] = enabled.Value;
                    else games.Remove(key.Trim());
                }
                AudioHapticsGames = games;
            }
        }

        public bool UsesXboxPad(string normalizedOrTitle)
        {
            if (string.IsNullOrWhiteSpace(normalizedOrTitle)) return false;
            lock (this)
            {
                return XboxPadGames != null && XboxPadGames.Exists(item =>
                    string.Equals(item, normalizedOrTitle.Trim(), StringComparison.OrdinalIgnoreCase)) &&
                    FindCustomGame(GetCustomGameTitles(), normalizedOrTitle) >= 0 &&
                    (IsCertifiedGame == null || !IsCertifiedGame(normalizedOrTitle));
            }
        }

        public void SetGameXboxPad(string normalized, string title, bool xbox)
        {
            lock (this)
            {
                var games = XboxPadGames != null ? new List<string>(XboxPadGames) : new List<string>();
                foreach (var key in new[] { normalized, title })
                {
                    if (string.IsNullOrWhiteSpace(key)) continue;
                    var trimmed = key.Trim();
                    games.RemoveAll(item => string.Equals(item, trimmed, StringComparison.OrdinalIgnoreCase));
                    if (xbox) games.Add(trimmed);
                }
                XboxPadGames = games;
            }
        }

        public TraySettings()
        {
            DualBridgeEnabled = true;
            DualRumbleMirrorEnabled = true;
            AutoDetectGames = true;
            TriggerOnAdaptiveTriggers = true;
            TriggerOnHapticFeedback = true;
            EnableNotifications = true;
            StartBridgeAtStartup = false;
            ManualBridgeWaitForever = false;
            EnableRumble = true;
            SyncLightbar = false;
            ZoneEmulation = true;
            Apex6Rate2kHz = true;
            HapticThresholdPercent = 12;
            TriggerStrengthPercent = 100;
            VibrationStrengthPercent = 100;
            StickTouchpadMode = StickTouchpadModes[0];
            StickTouchpadButton = StickTouchpadButtons[0];
            AudioHapticsEnabled = true;
            AudioHapticsStrengthPercent = 100;
            AudioHapticsDelayMs = AudioHapticsDefaultDelayMs;
            AudioHapticsHoovesPercent = AudioHapticsDefaultHoovesPercent;
            AudioHapticsKeepGameVibration = true;
            AudioHapticsGames = new Dictionary<string, bool>();
            XboxPadGames = new List<string>();
            SpeakerAudioRoutingEnabled = false;
            SpeakerAudioOutputDeviceId = string.Empty;
            SpeakerAudioGainPercent = 100;
            MicrophoneAudioRoutingEnabled = false;
            MicrophoneAudioDeviceId = string.Empty;
            Apex4GyroStrengthPercent = 100;
            Apex4GyroYawStrengthPercent = 100;
            GameExecutables = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            InitializationTimeoutSeconds = 20;
            ForcedProfile = "none";
            Language = "auto";
            SendVersionStats = true;
            ExcludedGames = new List<string>();
            ManualFixAllowedGames = new List<string>();
            ApexProfileSlots = new Dictionary<string, int>();
            GameTunings = new Dictionary<string, GameTuning>();
            CustomGameTitles = new List<string>();
            NormalizeXboxIconsKeys();
        }

        internal void NormalizeXboxIconsKeys()
        {
            if (XboxIconsSearchKeys == null || !XboxIconsSearchKeys.IsUsable)
                XboxIconsSearchKeys = KeyCombination.CtrlShift(0x78); // F9
            if (XboxIconsOriginalKeys == null || !XboxIconsOriginalKeys.IsUsable ||
                XboxIconsOriginalKeys.SameAs(XboxIconsSearchKeys))
                XboxIconsOriginalKeys = KeyCombination.CtrlShift(XboxIconsSearchKeys.SameAs(KeyCombination.CtrlShift(0x79)) ? 0x78 : 0x79); // F10
        }

        public GameTuning GetGameTuning(string normalizedOrTitle)
        {
            if (string.IsNullOrWhiteSpace(normalizedOrTitle)) return null;
            lock (this)
            {
                if (GameTunings == null) return null;
                foreach (var item in GameTunings)
                {
                    if (item.Value != null &&
                        string.Equals(item.Key, normalizedOrTitle.Trim(), StringComparison.OrdinalIgnoreCase))
                        return item.Value.Clone();
                }
                return null;
            }
        }

        public void SetGameTuning(string normalized, string title, GameTuning tuning)
        {
            lock (this)
            {
                if (GameTunings == null) GameTunings = new Dictionary<string, GameTuning>();
                foreach (var key in new[] { normalized, title })
                {
                    if (string.IsNullOrWhiteSpace(key)) continue;
                    var trimmed = key.Trim();
                    string existing = null;
                    foreach (var current in GameTunings.Keys)
                    {
                        if (string.Equals(current, trimmed, StringComparison.OrdinalIgnoreCase)) { existing = current; break; }
                    }
                    if (existing != null) GameTunings.Remove(existing);
                    if (tuning != null) GameTunings[trimmed] = tuning.Clone();
                }
            }
        }

        public bool IsGameExcluded(string normalizedOrTitle)
        {
            if (string.IsNullOrWhiteSpace(normalizedOrTitle) || ExcludedGames == null) return false;
            foreach (var item in ExcludedGames)
            {
                if (string.Equals(item, normalizedOrTitle, StringComparison.OrdinalIgnoreCase))
                {
                    return true;
                }
            }
            return false;
        }

        public void SetGameExcluded(string normalizedOrTitle, bool excluded)
        {
            if (string.IsNullOrWhiteSpace(normalizedOrTitle)) return;
            if (ExcludedGames == null) ExcludedGames = new List<string>();

            for (int i = ExcludedGames.Count - 1; i >= 0; i--)
            {
                if (string.Equals(ExcludedGames[i], normalizedOrTitle, StringComparison.OrdinalIgnoreCase))
                {
                    if (!excluded)
                    {
                        ExcludedGames.RemoveAt(i);
                    }
                    else
                    {
                        return;
                    }
                }
            }

            if (excluded)
            {
                ExcludedGames.Add(normalizedOrTitle);
            }
        }

        public bool IsManualFixAllowed(string normalized)
        {
            if (string.IsNullOrWhiteSpace(normalized) || ManualFixAllowedGames == null) return false;
            foreach (var item in ManualFixAllowedGames)
            {
                if (string.Equals(item, normalized, StringComparison.OrdinalIgnoreCase)) return true;
            }
            return false;
        }

        public void SetManualFixAllowed(string normalized, bool allowed)
        {
            if (string.IsNullOrWhiteSpace(normalized)) return;
            if (ManualFixAllowedGames == null) ManualFixAllowedGames = new List<string>();
            ManualFixAllowedGames.RemoveAll(
                item => string.Equals(item, normalized, StringComparison.OrdinalIgnoreCase));
            if (allowed) ManualFixAllowedGames.Add(normalized);
        }

        public void SetGameExcludedAliases(string normalized, string title, bool excluded)
        {
            SetGameExcluded(normalized, excluded);
            SetGameExcluded(title, excluded);
        }

        public int GetApexProfileSlot(string normalizedOrTitle)
        {
            if (string.IsNullOrWhiteSpace(normalizedOrTitle) || ApexProfileSlots == null)
            {
                return 0;
            }

            foreach (var item in ApexProfileSlots)
            {
                if (string.Equals(item.Key, normalizedOrTitle, StringComparison.OrdinalIgnoreCase))
                {
                    return item.Value >= 1 && item.Value <= 4 ? item.Value : 0;
                }
            }
            return 0;
        }

        public void SetApexProfileSlot(string normalizedOrTitle, int slot)
        {
            if (string.IsNullOrWhiteSpace(normalizedOrTitle)) return;
            if (slot < 0 || slot > 4)
            {
                throw new ArgumentOutOfRangeException("slot", "The Apex profile slot must be between 0 and 4.");
            }
            if (ApexProfileSlots == null)
            {
                ApexProfileSlots = new Dictionary<string, int>();
            }

            string existingKey = null;
            foreach (var key in ApexProfileSlots.Keys)
            {
                if (string.Equals(key, normalizedOrTitle, StringComparison.OrdinalIgnoreCase))
                {
                    existingKey = key;
                    break;
                }
            }
            if (existingKey != null) ApexProfileSlots.Remove(existingKey);
            if (slot != 0) ApexProfileSlots[normalizedOrTitle.Trim()] = slot;
        }

        public string EnsureInstallId()
        {
            string id;
            bool created = false;
            lock (this)
            {
                Guid parsed;
                if (string.IsNullOrEmpty(InstallId) || InstallId.Length != 32 ||
                    !Guid.TryParseExact(InstallId, "N", out parsed))
                {
                    InstallId = Guid.NewGuid().ToString("N");
                    created = true;
                }
                id = InstallId;
            }
            if (created) Save();
            return id;
        }

        internal static readonly string[] StickTouchpadModes = { "off", "right", "center", "split" };
        internal static readonly string[] StickTouchpadButtons = { "FN", "LM", "RM", "M1", "M2", "M3", "M4", "TURBO" };

        internal static string[] StickTouchpadButtonsFor(string model)
        {
            return model == "apex5" ? StickTouchpadButtons.Where(button => button != "TURBO").ToArray() : StickTouchpadButtons;
        }

        internal static string NormalizeChoice(string value, string[] choices)
        {
            return choices.FirstOrDefault(choice =>
                string.Equals(choice, (value ?? string.Empty).Trim(), StringComparison.OrdinalIgnoreCase)) ?? choices[0];
        }

        public void SetSendVersionStats(bool enabled)
        {
            lock (this)
            {
                SendVersionStats = enabled;
                if (!enabled) InstallId = null;
            }
        }

        public bool ApplyInstallerStatisticsChoice(string installerToken)
        {
            lock (this)
            {
                if (!InstallerChoices.ShouldApplyStatisticsOptOut(
                        installerToken, StatisticsOptOutApplied))
                {
                    return false;
                }
                SendVersionStats = false;
                InstallId = null;
                StatisticsOptOutApplied = installerToken.Trim();
                return true;
            }
        }

        public bool AcceptsPreReleases(string currentVersion)
        {
            return ReceivePreReleases ?? ApexSenseBridge.Security.ReleaseVersion.IsPreRelease(currentVersion);
        }

        public bool IsUpdatePackageBlocked(string version)
        {
            string normalized = UpdateLaunchPolicy.NormalizeVersion(version);
            lock (this)
            {
                return normalized != null && normalized == UpdateLaunchPolicy.NormalizeVersion(UpdatePackageFailedVersion);
            }
        }

        public void BeginUpdateAttempt(string version)
        {
            lock (this)
            {
                UpdateAttemptVersion = UpdateLaunchPolicy.NormalizeVersion(version);
            }
        }

        public void AbandonUpdateAttempt()
        {
            lock (this)
            {
                UpdateAttemptVersion = null;
            }
        }

        public string ResolveUpdateAttempt(string currentVersion)
        {
            string failed = null;
            lock (this)
            {
                string attempted = UpdateLaunchPolicy.NormalizeVersion(UpdateAttemptVersion);
                if (string.IsNullOrEmpty(UpdateAttemptVersion))
                {
                    return null;
                }
                UpdateAttemptVersion = null;
                if (attempted != null && !UpdateLaunchPolicy.IsSameOrNewer(currentVersion, attempted))
                {
                    UpdatePackageFailedVersion = attempted;
                    failed = attempted;
                }
                else if (attempted != null && IsUpdatePackageBlocked(attempted))
                {
                    UpdatePackageFailedVersion = null;
                }
            }
            return failed;
        }

        internal void ResetTransientState()
        {
            ForcedProfile = "none";
        }

        public string GetGameExecutable(string game)
        {
            var current = GameExecutables;
            if (current == null || string.IsNullOrWhiteSpace(game)) return string.Empty;
            foreach (var entry in current)
                if (string.Equals(entry.Key, game, StringComparison.OrdinalIgnoreCase)) return entry.Value ?? string.Empty;
            return string.Empty;
        }

        public void SetGameExecutable(string game, string executable)
        {
            if (string.IsNullOrWhiteSpace(game)) return;
            var path = string.IsNullOrWhiteSpace(executable) ? string.Empty : NormalizeExecutable(executable);
            if (!string.IsNullOrWhiteSpace(executable) && path == null)
                throw new ArgumentException("Select an absolute .exe path.", "executable");
            var next = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            if (GameExecutables != null)
                foreach (var item in GameExecutables) next[item.Key] = item.Value;
            next.Remove(game);
            if (path.Length > 0) next[game] = path;
            GameExecutables = next;
        }

        public bool TryGetGameForExecutable(string executable, out string game)
        {
            game = null;
            var path = NormalizeExecutable(executable);
            var current = GameExecutables;
            if (path == null || current == null) return false;
            foreach (var item in current)
            {
                if (!string.Equals(path, NormalizeExecutable(item.Value), StringComparison.OrdinalIgnoreCase)) continue;
                // A path assigned to several games is ambiguous.
                if (game != null) { game = null; return false; }
                game = item.Key;
            }
            return game != null;
        }

        internal bool IsExecutableUsedByOther(string executable, string game)
        {
            var path = NormalizeExecutable(executable);
            var current = GameExecutables;
            return path != null && current != null && current.Any(item =>
                !string.Equals(item.Key, game, StringComparison.OrdinalIgnoreCase) &&
                string.Equals(path, NormalizeExecutable(item.Value), StringComparison.OrdinalIgnoreCase));
        }

        public List<string> GetCustomGameTitles()
        {
            lock (this)
            {
                var titles = new List<string>();
                var keys = new HashSet<string>();
                foreach (var item in CustomGameTitles ?? new List<string>())
                {
                    var title = (item ?? string.Empty).Trim();
                    var key = CloudGameListService.Normalize(title);
                    if (key.Length > 0 && keys.Add(key)) titles.Add(title);
                }
                return titles;
            }
        }

        public bool SaveCustomGame(string previousTitle, string title, string executable)
        {
            title = (title ?? string.Empty).Trim();
            var key = CloudGameListService.Normalize(title);
            var path = NormalizeExecutable(executable);
            if (key.Length == 0 || path == null) return false;
            lock (this)
            {
                var titles = GetCustomGameTitles();
                int index = FindCustomGame(titles, previousTitle);
                int existing = FindCustomGame(titles, title);
                if (index < 0 && !string.IsNullOrWhiteSpace(previousTitle)) return false;
                if (existing >= 0 && existing != index) return false;
                var previous = index >= 0 ? titles[index] : title;
                var previousKey = CloudGameListService.Normalize(previous);
                if (IsExecutableUsedByOther(path, previousKey)) return false;

                if (index < 0) titles.Add(title);
                else if (!string.Equals(previous, title, StringComparison.Ordinal))
                {
                    var tuning = GetGameTuning(previousKey);
                    var audioHaptics = GetGameAudioHaptics(previousKey);
                    bool xboxPad = UsesXboxPad(previousKey);
                    int slot = GetApexProfileSlot(previousKey);
                    bool excluded = IsGameExcluded(previousKey);
                    ClearGameSettings(previousKey, previous);
                    titles[index] = title;
                    SetGameTuning(key, title, tuning);
                    SetGameAudioHaptics(key, title, audioHaptics);
                    SetGameXboxPad(key, title, xboxPad);
                    SetApexProfileSlot(key, slot);
                    SetGameExcludedAliases(key, title, excluded);
                }
                CustomGameTitles = titles;
                SetGameExecutable(key, path);
                return true;
            }
        }

        public bool RemoveCustomGame(string title)
        {
            lock (this)
            {
                var titles = GetCustomGameTitles();
                int index = FindCustomGame(titles, title);
                if (index < 0) return false;
                ClearGameSettings(CloudGameListService.Normalize(titles[index]), titles[index]);
                titles.RemoveAt(index);
                CustomGameTitles = titles;
                return true;
            }
        }

        private static int FindCustomGame(List<string> titles, string title)
        {
            var key = CloudGameListService.Normalize(title);
            return titles.FindIndex(item => CloudGameListService.Normalize(item) == key);
        }

        private void ClearGameSettings(string normalized, string title)
        {
            SetGameExecutable(normalized, null);
            SetGameTuning(normalized, title, null);
            SetGameAudioHaptics(normalized, title, null);
            SetGameXboxPad(normalized, title, false);
            SetApexProfileSlot(normalized, 0);
            SetGameExcludedAliases(normalized, title, false);
            SetManualFixAllowed(normalized, false);
        }

        internal static string NormalizeExecutable(string path)
        {
            try
            {
                if (string.IsNullOrWhiteSpace(path) || !Path.IsPathRooted(path) ||
                    !string.Equals(Path.GetExtension(path), ".exe", StringComparison.OrdinalIgnoreCase)) return null;
                return Path.GetFullPath(path.Trim());
            }
            catch { return null; }
        }

        private static string SettingsFilePath
        {
            get
            {
                return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                                    "ApexSenseBridge", "tray_settings.json");
            }
        }

        public static TraySettings Load()
        {
            try
            {
                var path = SettingsFilePath;
                if (File.Exists(path))
                {
                    var json = File.ReadAllText(path);
                    var serializer = new JavaScriptSerializer();
                    var settings = serializer.Deserialize<TraySettings>(json);
                    if (settings != null)
                    {
                        settings.ResetTransientState();
                        settings.TriggerStrengthPercent = Math.Max(0, Math.Min(100, settings.TriggerStrengthPercent));
                        settings.VibrationStrengthPercent = Math.Max(0, Math.Min(200, settings.VibrationStrengthPercent));
                        settings.Apex4GyroStrengthPercent = Math.Max(25, Math.Min(400, settings.Apex4GyroStrengthPercent));
                        settings.Apex4GyroYawStrengthPercent = Math.Max(25, Math.Min(400, settings.Apex4GyroYawStrengthPercent));
                        settings.HapticThresholdPercent = Math.Max(0, Math.Min(95, settings.HapticThresholdPercent));
                        settings.SpeakerAudioGainPercent = Math.Max(0, Math.Min(200, settings.SpeakerAudioGainPercent));
                        if (settings.SpeakerAudioOutputDeviceId == null) settings.SpeakerAudioOutputDeviceId = string.Empty;
                        if (settings.MicrophoneAudioDeviceId == null) settings.MicrophoneAudioDeviceId = string.Empty;
                        if (settings.GameExecutables == null) settings.GameExecutables = new Dictionary<string, string>();
                        if (settings.ExcludedGames == null) settings.ExcludedGames = new List<string>();
                        if (settings.ManualFixAllowedGames == null) settings.ManualFixAllowedGames = new List<string>();
                        if (settings.ApexProfileSlots == null)
                        {
                            settings.ApexProfileSlots = new Dictionary<string, int>();
                        }
                        if (settings.GameTunings == null) settings.GameTunings = new Dictionary<string, GameTuning>();
                        if (settings.AudioHapticsGames == null) settings.AudioHapticsGames = new Dictionary<string, bool>();
                        if (settings.XboxPadGames == null) settings.XboxPadGames = new List<string>();
                        settings.NormalizeAudioHaptics();
                        settings.LightbarColor = NormalizeLightbarColor(settings.LightbarColor);
                        settings.NormalizeXboxIconsKeys();
                        return settings;
                    }
                }
            }
            catch
            {
            }
            return new TraySettings();
        }

        public void Save()
        {
            try
            {
                var path = SettingsFilePath;
                var dir = Path.GetDirectoryName(path);
                if (!Directory.Exists(dir))
                {
                    Directory.CreateDirectory(dir);
                }
                string json;
                lock (this) json = new JavaScriptSerializer().Serialize(this);
                File.WriteAllText(path, json);
            }
            catch
            {
            }
        }
    }

    internal static class UpdateLaunchPolicy
    {
        internal const string UpdaterFileName = "ApexSenseBridgeUpdater.exe";
        internal const long MaxPackageBytes = 200L * 1024 * 1024;

        internal static string NormalizeVersion(string version)
        {
            return ApexSenseBridge.Security.ReleaseVersion.Normalize(version);
        }

        internal static bool IsSameOrNewer(string candidate, string reference)
        {
            int order;
            return ApexSenseBridge.Security.ReleaseVersion.TryCompare(candidate, reference, out order) &&
                   order >= 0;
        }

        internal static bool ShouldTryPackage(string packageUrl, string latestVersion,
            string failedVersion, bool updaterPresent, bool enginePresent)
        {
            string latest = NormalizeVersion(latestVersion);
            return !string.IsNullOrWhiteSpace(packageUrl) &&
                   latest != null &&
                   latest != NormalizeVersion(failedVersion) &&
                   updaterPresent &&
                   enginePresent;
        }

        internal static string BuildUpdaterArguments(string packagePath, string installDirectory,
            string version, int waitProcessId)
        {
            string expected = NormalizeVersion(version);
            if (expected == null || waitProcessId <= 0 ||
                !IsQuotablePath(packagePath) || !IsQuotablePath(installDirectory))
            {
                return null;
            }
            string trimmedDirectory = installDirectory.TrimEnd('\\', '/');
            if (trimmedDirectory.Length < 3)
            {
                return null;
            }
            return string.Format(System.Globalization.CultureInfo.InvariantCulture,
                "--package \"{0}\" --install-dir \"{1}\" --expected-version {2} --wait-pid {3} --relaunch-tray",
                packagePath, trimmedDirectory, expected, waitProcessId);
        }

        private static bool IsQuotablePath(string path)
        {
            if (string.IsNullOrWhiteSpace(path))
            {
                return false;
            }
            foreach (char c in path)
            {
                if (c == '"' || c < ' ')
                {
                    return false;
                }
            }
            try
            {
                return Path.IsPathRooted(path);
            }
            catch (ArgumentException)
            {
                return false;
            }
        }
    }
}
