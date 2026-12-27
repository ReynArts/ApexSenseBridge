using ApexSenseBridge.Common;

namespace ApexSenseBridgeTray.Services
{
    internal static class AudioHapticsText
    {
        internal static string StatusKey(bool enabled, bool vibrationEnabled, SessionTuningState session)
        {
            if (!enabled) return null;
            if (!vibrationEnabled) return "Loc_AudioHapticsStateNeedsVibration";
            if (session == null) return "Loc_AudioHapticsStateNoSession";
            if (!session.AudioHapticsSupported) return "Loc_AudioHapticsStateRestart";
            switch (session.AudioHaptics)
            {
                case AudioHapticsState.Listening: return "Loc_AudioHapticsStateListening";
                case AudioHapticsState.GameHaptics: return "Loc_AudioHapticsStateGameHaptics";
                case AudioHapticsState.Failed: return "Loc_AudioHapticsStateFailed";
                case AudioHapticsState.ModelMissing: return "Loc_AudioHapticsStateModelMissing";
                default: return "Loc_AudioHapticsStateWaiting";
            }
        }

        internal static string GameChoiceKey(bool? choice, bool enabledByDefault)
        {
            if (choice.HasValue) return choice.Value ? "Loc_AudioHapticsGameOn" : "Loc_AudioHapticsGameOff";
            return enabledByDefault ? "Loc_AudioHapticsGameDefaultOn" : "Loc_AudioHapticsGameDefaultOff";
        }

        internal static bool? NextGameChoice(bool? choice)
        {
            if (!choice.HasValue) return true;
            return choice.Value ? false : (bool?)null;
        }
    }
}
