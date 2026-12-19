using ApexSenseBridgeTray.Services;

namespace ApexSenseBridgeTray.Common
{
    internal static class HidHideBusyMessage
    {
        public static string TryLocalize(string reason)
        {
            string[] executables;
            if (!EngineSessionManager.TryParseHidHideBusy(reason, out executables))
            {
                string key = EngineSessionManager.IsolationFailureKey(reason);
                return key == null ? null : LocalizationManager.Get(key);
            }
            return executables.Length == 0
                ? LocalizationManager.Get("Loc_HidHideBusyUnknown")
                : LocalizationManager.Format("Loc_HidHideBusy", string.Join(", ", executables));
        }
    }
}
