using System;
using System.Collections.Generic;
using System.Globalization;

namespace ApexSenseBridge.Common
{
    internal static class BridgeArguments
    {
        public static string Build(
            string touchpadProfile,
            bool enableRumble,
            int hapticThresholdPercent,
            bool syncLightbar,
            int apexProfileSlot,
            int triggerStrengthPercent = 100,
            int vibrationStrengthPercent = 100,
            int apex4GyroStrengthPercent = 100,
            int apex4GyroYawStrengthPercent = 100,
            bool zoneEmulation = true,
            int lightbarBrightnessPercent = 100,
            bool apex6Rate2k = true,
            bool speakerAudioRouting = false,
            string speakerAudioOutputDeviceId = null,
            int speakerAudioGainPercent = 100,
            bool microphoneAudioRouting = false,
            string microphoneAudioDeviceId = null,
            string stickTouchpadMode = null,
            string stickTouchpadButton = null,
            bool audioHaptics = false,
            int audioHapticsStrengthPercent = 100,
            int audioHapticsDelayMs = 104,
            int audioHapticsHoovesPercent = 80,
            bool audioHapticsKeepGameVibration = true)
        {
            var arguments = new List<string>
            {
                "bridge-triggers",
                "--touchpad-profile",
                NormalizeTouchpadProfile(touchpadProfile)
            };

            arguments.Add("--trigger-strength");
            arguments.Add(Math.Max(0, Math.Min(100, triggerStrengthPercent)).ToString(CultureInfo.InvariantCulture));
            arguments.Add("--vibration-strength");
            arguments.Add(Math.Max(0, Math.Min(200, vibrationStrengthPercent)).ToString(CultureInfo.InvariantCulture));
            arguments.Add("--apex4-gyro-strength");
            arguments.Add(Math.Max(25, Math.Min(400, apex4GyroStrengthPercent)).ToString(CultureInfo.InvariantCulture));
            arguments.Add("--apex4-gyro-yaw-strength");
            arguments.Add(Math.Max(25, Math.Min(400, apex4GyroYawStrengthPercent)).ToString(CultureInfo.InvariantCulture));

            if (enableRumble)
            {
                arguments.Add("--rumble");
                arguments.Add("--haptic-threshold");
                arguments.Add(Math.Max(0, Math.Min(95, hapticThresholdPercent))
                    .ToString(CultureInfo.InvariantCulture));
            }

            if (!apex6Rate2k)
            {
                arguments.Add("--apex6-rate");
                arguments.Add("1000");
            }

            if (syncLightbar)
            {
                arguments.Add("--sync-lightbar");
                var brightness = Math.Max(0, Math.Min(100, lightbarBrightnessPercent));
                if (brightness < 100)
                {
                    arguments.Add("--lightbar-brightness");
                    arguments.Add(brightness.ToString(CultureInfo.InvariantCulture));
                }
            }

            if (!zoneEmulation)
            {
                arguments.Add("--no-zone-emulation");
            }

            if (!string.IsNullOrEmpty(stickTouchpadMode) && stickTouchpadMode != "off")
            {
                arguments.Add("--touchpad-stick-mode");
                arguments.Add(stickTouchpadMode);
                if (!string.IsNullOrEmpty(stickTouchpadButton))
                {
                    arguments.Add("--touchpad-stick-buttons");
                    arguments.Add(stickTouchpadButton);
                }
            }

            if (speakerAudioRouting)
            {
                arguments.Add("--audio-routing");
                var audioOutputDeviceId = NormalizeAudioEndpointId(speakerAudioOutputDeviceId);
                if (audioOutputDeviceId.Length > 0)
                {
                    arguments.Add("--audio-output");
                    arguments.Add(audioOutputDeviceId);
                }
                arguments.Add("--audio-gain");
                arguments.Add(Math.Max(0, Math.Min(200, speakerAudioGainPercent))
                    .ToString(CultureInfo.InvariantCulture));
            }

            if (microphoneAudioRouting)
            {
                arguments.Add("--microphone-routing");
                var microphoneDeviceId = NormalizeAudioEndpointId(microphoneAudioDeviceId);
                if (microphoneDeviceId.Length > 0)
                {
                    arguments.Add("--microphone-device");
                    arguments.Add(microphoneDeviceId);
                }
            }

            if (audioHaptics)
            {
                arguments.Add("--audio-haptics");
                arguments.Add("--audio-haptics-strength");
                arguments.Add(Math.Max(0, Math.Min(200, audioHapticsStrengthPercent)).ToString(CultureInfo.InvariantCulture));
                arguments.Add("--audio-haptics-delay");
                arguments.Add(Math.Max(0, Math.Min(400, audioHapticsDelayMs)).ToString(CultureInfo.InvariantCulture));
                arguments.Add("--audio-haptics-hooves");
                arguments.Add(Math.Max(0, Math.Min(100, audioHapticsHoovesPercent)).ToString(CultureInfo.InvariantCulture));
                if (!audioHapticsKeepGameVibration) arguments.Add("--audio-haptics-replace-vibration");
            }

            if (apexProfileSlot >= 1 && apexProfileSlot <= 4)
            {
                arguments.Add("--apex-profile");
                arguments.Add(apexProfileSlot.ToString(CultureInfo.InvariantCulture));
            }

            return string.Join(" ", arguments.ToArray());
        }

        private static string NormalizeAudioEndpointId(string value)
        {
            var id = (value ?? string.Empty).Trim();
            if (id.Length == 0 || id.Length > 256) return string.Empty;
            foreach (var character in id)
            {
                if (char.IsWhiteSpace(character) || character == '"') return string.Empty;
            }
            return id;
        }

        private static string NormalizeTouchpadProfile(string profile)
        {
            switch ((profile ?? string.Empty).Trim().ToLowerInvariant())
            {
                case "spider-man-2":
                case "miles-morales":
                case "ghost-of-tsushima":
                case "warframe":
                case "death-stranding-2":
                case "alan-wake-2":
                    return profile.Trim().ToLowerInvariant();
                default:
                    return "none";
            }
        }
    }
}
