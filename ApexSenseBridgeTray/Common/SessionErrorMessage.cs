using ApexSenseBridgeTray.Services;
using System;

namespace ApexSenseBridgeTray.Common
{
    internal static class SessionErrorMessage
    {
        public static string Localize(string reason)
        {
            if (string.IsNullOrWhiteSpace(reason)) return reason;
            string text = reason.Trim();
            if (text.StartsWith("Loc_", StringComparison.Ordinal))
                return LocalizationManager.Get(text);

            string hidHide = HidHideBusyMessage.TryLocalize(text);
            if (hidHide != null) return hidHide;

            if (text.IndexOf("Temporary APEX isolation failed:", StringComparison.Ordinal) >= 0)
                return LocalizationManager.Get("Loc_RefusedIsolation");

            const string isolationRefreshPrefix = "controller isolation could not be refreshed: ";
            if (text.StartsWith(isolationRefreshPrefix, StringComparison.Ordinal))
            {
                return LocalizationManager.Format("Loc_ErrIsolationRefreshFailed",
                    Localize(text.Substring(isolationRefreshPrefix.Length).Trim()));
            }
            if (text == "The controller recovery marker no longer belongs to this session; refusing to change HidHide for the reconnected controller.")
                return LocalizationManager.Get("Loc_ErrRecoveryMarkerMismatch");
            if (text == "The controller recovery marker contains invalid values.")
                return LocalizationManager.Get("Loc_ErrRecoveryMarkerInvalid");
            if (text == "Another ApexSenseBridge process owns the active controller isolation.")
                return LocalizationManager.Get("Loc_ErrIsolationOwnedByAnother");
            if (text == "the controller is not visible yet")
                return LocalizationManager.Get("Loc_ErrControllerNotVisibleYet");
            if (text == "the returning controller has a different serial number")
                return LocalizationManager.Get("Loc_ErrReturningControllerDifferentSerial");
            if (text.StartsWith("HidHide is no longer active or was switched to inverse mode during the session;", StringComparison.Ordinal))
                return LocalizationManager.Get("Loc_ErrHidHideInactiveDuringReconnect");

            const string identityPrefix = "APEX identity check failed:";
            if (text.StartsWith(identityPrefix, StringComparison.Ordinal))
            {
                string detail = text.Substring(identityPrefix.Length).Trim();
                if (detail.StartsWith("No APEX 4/5/6 vendor HID interface found", StringComparison.Ordinal))
                    return LocalizationManager.Get("Loc_ErrNoApexHid");
                if (detail == "Selected APEX controller is no longer connected.")
                    return LocalizationManager.Get("Loc_ControllerPickerDisconnected");
                if (detail.StartsWith("Several APEX controllers are connected", StringComparison.Ordinal))
                {
                    int count;
                    if (ControllerDetectionService.TryParseSeveralControllers(detail, out count) && count > 0)
                        return LocalizationManager.Format("Loc_ErrSeveralApexControllers", count);
                    return LocalizationManager.Get("Loc_ErrSeveralApexControllersGeneric");
                }
                if (detail.Length == 0) return LocalizationManager.Get("Loc_ErrBridgeStartFailed");
                return LocalizationManager.Format("Loc_ErrApexIdentity", detail);
            }

            if (text.StartsWith("No APEX 4/5/6 vendor HID interface found", StringComparison.Ordinal))
                return LocalizationManager.Get("Loc_ErrNoApexHid");

            string testKey = ControllerTestErrorKey(text);
            if (testKey != null) return LocalizationManager.Get(testKey);

            if (text == "Manual bridge disabled")
                return LocalizationManager.Get("Loc_ManualBridgeDisabled");
            if (text == "Bridge initialization started.")
                return LocalizationManager.Get("Loc_ErrBridgeStartupInterrupted");
            if (text == "Bridge cleanup in progress.")
                return LocalizationManager.Get("Loc_ErrBridgeCleanupInterrupted");

            return text;
        }

        private static string ControllerTestErrorKey(string text)
        {
            switch (text)
            {
                case "ApexSenseBridge.exe was not found.":
                    return "Loc_ErrEngineMissing";
                case "The bridge could not start.":
                    return "Loc_ErrBridgeStartFailed";
                case "The controller disconnected during the test.":
                    return "Loc_ErrControllerLostDuringTest";
                case "The virtual DualSense controller is not ready yet.":
                case "The virtual DualSense feedback channel is not available.":
                    return "Loc_ErrVirtualControllerNotReady";
                case "No native input sample was collected.":
                case "No virtual DualSense motion reports arrived.":
                case "The bridge did not produce latency telemetry.":
                case "The bridge completed without forwarding input samples.":
                    return "Loc_LatencyNoResult";
            }
            if (text.StartsWith("No XInput controller is available", StringComparison.Ordinal))
                return "Loc_ControllerTestInputXInputOnly";
            if (text.StartsWith("A bridge session is active.", StringComparison.Ordinal) ||
                text.StartsWith("A bridge session is already active.", StringComparison.Ordinal))
                return "Loc_ControllerTestSessionActive";
            if (text.StartsWith("Invalid bridge telemetry:", StringComparison.Ordinal))
                return "Loc_LatencyNoResult";
            if (text.StartsWith("The audio device command ", StringComparison.Ordinal) ||
                text.StartsWith("The audio device response ", StringComparison.Ordinal))
                return "Loc_AudioDevicesFailed";
            return null;
        }
    }
}
