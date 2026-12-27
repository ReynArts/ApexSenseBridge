using ApexSenseBridgeTray.Services;
using System;

namespace ApexSenseBridgeTray.Common
{
    /// <summary>
    /// Turns raw engine / session-manager errors into localized, user-facing
    /// text. Unknown messages are passed through unchanged so diagnostics are
    /// never lost.
    /// </summary>
    internal static class SessionErrorMessage
    {
        public static string Localize(string reason)
        {
            if (string.IsNullOrWhiteSpace(reason)) return reason;
            string text = reason.Trim();
            if (text.StartsWith("Loc_", StringComparison.Ordinal))
                return LocalizationManager.Get(text);

            if (text.IndexOf("Selected APEX controller is no longer connected.", StringComparison.Ordinal) >= 0)
                return LocalizationManager.Get("Loc_ControllerPickerDisconnected");

            string hidHide = HidHideBusyMessage.TryLocalize(text);
            if (hidHide != null) return hidHide;

            if (text.IndexOf("Temporary APEX isolation failed:", StringComparison.Ordinal) >= 0)
                return LocalizationManager.Get("Loc_RefusedIsolation");

            const string physicalNotReturnedPrefix = "The physical APEX did not return after the reconnect: ";
            if (text.StartsWith(physicalNotReturnedPrefix, StringComparison.Ordinal))
            {
                return LocalizationManager.Format("Loc_ErrPhysicalApexDidNotReturn",
                    Localize(text.Substring(physicalNotReturnedPrefix.Length).Trim()));
            }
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
            if (text == "the returning controller does not match the original Apex model")
                return LocalizationManager.Get("Loc_ErrReturningControllerModelMismatch");
            if (text.StartsWith("HidHide is no longer active or was switched to inverse mode during the session;", StringComparison.Ordinal))
                return LocalizationManager.Get("Loc_ErrHidHideInactiveDuringReconnect");

            const string identityPrefix = "APEX identity check failed:";
            if (text.StartsWith(identityPrefix, StringComparison.Ordinal))
            {
                string detail = text.Substring(identityPrefix.Length).Trim();
                if (detail.StartsWith("No APEX 4/5/6 vendor HID interface found", StringComparison.Ordinal))
                    return LocalizationManager.Get("Loc_ErrNoApexHid");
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
            if (text == "No APEX 4/5/6 controller found for the dual bridge.")
                return LocalizationManager.Get("Loc_ErrNoApexDualBridge");

            const string enumerationPrefix = "APEX enumeration failed:";
            if (text.StartsWith(enumerationPrefix, StringComparison.Ordinal))
            {
                string detail = text.Substring(enumerationPrefix.Length).Trim();
                string localizedDetail = Localize(detail);
                return LocalizationManager.Format("Loc_ErrApexEnumerationFailed", localizedDetail);
            }

            if (text.StartsWith("Dual bridge startup was cancelled", StringComparison.Ordinal))
                return LocalizationManager.Get("Loc_ErrDualStartCancelled");
            if (text == "Manual bridge disabled")
                return LocalizationManager.Get("Loc_ManualBridgeDisabled");
            if (text == "Dual bridge disabled")
                return LocalizationManager.Get("Loc_DualBridgeDisabled");
            if (text == "Restarting manual bridge in dual mode")
                return LocalizationManager.Get("Loc_RestartingManualBridgeDual");
            if (text == "Bridge initialization started.")
                return LocalizationManager.Get("Loc_ErrBridgeStartupInterrupted");
            if (text == "Bridge cleanup in progress.")
                return LocalizationManager.Get("Loc_ErrBridgeCleanupInterrupted");


            const string tooManyPrefix = "bridge-dual supports one or two APEX controllers; found ";
            if (text.StartsWith(tooManyPrefix, StringComparison.Ordinal))
            {
                string count = text.Substring(tooManyPrefix.Length);
                int dot = count.IndexOf('.');
                if (dot >= 0) count = count.Substring(0, dot);
                return LocalizationManager.Format("Loc_ErrDualTooManyControllers", count.Trim());
            }

            if (text.StartsWith("Dual controller isolation failed:", StringComparison.Ordinal))
                return LocalizationManager.Get("Loc_RefusedIsolation");

            return text;
        }
    }
}
