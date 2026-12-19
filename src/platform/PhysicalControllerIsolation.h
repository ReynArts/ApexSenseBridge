#pragma once

#include "core/DeviceInfo.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace asb::flydigi {
class Apex5Device;
}

namespace asb::platform {

void publishApex6TriggerPark(bool parked) noexcept;

struct ControllerRecoveryReport {
    bool recovered = false;
    bool visibilityRestored = true;
    std::string notice;
};

struct PhysicalControllerReleaseStatus {
    bool helperStarted = false;
    bool helperCompleted = false;
    bool helperSucceeded = false;
    bool stopRequested = false;
    std::string error;
};

// Temporarily hides the selected APEX controller's physical HID collections
// and XInput interface from other processes, including its vendor and auxiliary
// HID collections so Steam/SDL cannot expose it beside the virtual DualSense.
// The bridge remains allowed to read them and restores the complete HidHide
// configuration when it exits.
class TemporaryPhysicalControllerIsolation {
public:
    TemporaryPhysicalControllerIsolation();
    ~TemporaryPhysicalControllerIsolation();

    TemporaryPhysicalControllerIsolation(const TemporaryPhysicalControllerIsolation&) = delete;
    TemporaryPhysicalControllerIsolation& operator=(const TemporaryPhysicalControllerIsolation&) = delete;

    bool activate(const HidDeviceInfo& apexInterface,
                  std::string_view sessionToken,
                  std::optional<std::uint8_t> originalApexProfile,
                  std::string& error,
                  const std::function<bool()>& stopRequested = {});
    bool armApexInputTransportRestore(bool originalControllerData,
                                      bool originalRawData,
                                      std::string& error) noexcept;
    bool confirmApexProfileRestored(std::string& error) noexcept;
    bool refreshTargets(const HidDeviceInfo& apexInterface,
                        std::string& error) noexcept;
    bool restore(std::string& error, bool controllerAbsent = false) noexcept;
    [[nodiscard]] bool active() const noexcept;
    [[nodiscard]] bool recoveredStaleIsolation() const noexcept;

    // Internal recovery entry points used by the same executable from RunOnce
    // and from the crash watchdog.
    static bool recoverPending(ControllerRecoveryReport& report,
                               std::string& error) noexcept;
    static bool applyDeferredApexRestore(flydigi::Apex5Device& device,
                                         std::string& notice,
                                         std::string& error) noexcept;
    static int watchAndRecover(std::uint32_t ownerProcessId,
                               std::string_view sessionToken,
                               std::string& error) noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Experimental dual-bridge owner: hides the physical HID/XInput collections of
// one or more selected APEX controllers (plus Flydigi Space Station's virtual
// gamepad proxies) behind one snapshot of the original HidHide configuration.
// The dual-bridge supervisor uses it before starting its per-controller child
// bridges; the children keep ownership of their own APEX onboard-profile and
// input-transport restores. Recovery is marker based only (no RunOnce entry or
// crash watchdog): a stale marker is restored by the next activate() or
// recoverPending() call.
class TemporaryDualControllerIsolation {
public:
    TemporaryDualControllerIsolation();
    ~TemporaryDualControllerIsolation();

    TemporaryDualControllerIsolation(const TemporaryDualControllerIsolation&) = delete;
    TemporaryDualControllerIsolation& operator=(const TemporaryDualControllerIsolation&) = delete;

    bool activate(const std::vector<HidDeviceInfo>& apexInterfaces,
                  std::string& error,
                  const std::function<bool()>& stopRequested = {});
    bool restore(std::string& error) noexcept;
    [[nodiscard]] bool active() const noexcept;

    // Restores the original HidHide configuration when a previous dual-bridge
    // session left its marker behind and its owner process is gone. Fails when
    // the owner process is still running.
    static bool recoverPending(std::string& error) noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Reconnect the USB port of the physical controller that owns |containerId| so
// Windows, Steam and running games see a real device removal and arrival.
// Applications that already opened the controller lose their handles while
// HidHide keeps the returning interfaces private. For Bluetooth or topologies
// without a cyclable USB hub it falls back to restarting every physical HID
// collection and the XInput node. Requires administrator rights and is intended
// to run in a short-lived elevated helper.
[[nodiscard]] bool restartPhysicalControllerInputs(
    std::wstring_view containerId,
    std::string& error,
    const std::function<bool()>& stopRequested = {});

// Find the currently connected physical Apex controller and reconnect it via
// the same USB-port path as restartPhysicalControllerInputs. Fails when no
// controller is present or several controllers make the target ambiguous. Used
// by the Tray's shutdown helper once a running game returns to the foreground.
[[nodiscard]] bool reconnectConnectedPhysicalController(std::string& error);

// Ask the engine executable to launch the elevated helper above for the
// selected controller and wait for it to finish. The helper is started with
// the "runas" verb and hidden. A failed launch (for example, UAC cancelled)
// leaves the physical controller untouched, so the caller can continue without
// the reconnect. The caller is still responsible for reopening the returning
// controller and refreshing the HidHide target list before creating the
// virtual DualSense.
[[nodiscard]] PhysicalControllerReleaseStatus requestPhysicalControllerRelease(
    std::wstring_view containerId,
    const std::function<bool()>& stopRequested = {});

namespace detail {

// Kept separate from registry enumeration so the third-party application
// identity guard can be unit-tested without changing HidHide state.
[[nodiscard]] bool matchesFlydigiSpaceStationInstall(
    std::wstring_view displayName,
    std::wstring_view publisher) noexcept;

// Requires the complete, vendor-specific PnP topology. Only gamepad HID
// collections rooted in Space Station's verified GeniTech bus match, so its
// DualSense and XInput proxies can be hidden without selecting physical or
// VIIPER devices by VID/PID alone.
[[nodiscard]] bool matchesFlydigiVirtualGamepadTopology(
    std::wstring_view hidInstanceId,
    std::wstring_view parentInstanceId,
    std::wstring_view rootInstanceId,
    std::wstring_view rootService) noexcept;

[[nodiscard]] bool matchesFlydigiVirtualGamepadRoot(
    std::wstring_view rootInstanceId,
    std::wstring_view rootService) noexcept;

enum class FlydigiVirtualGamepadRootState { Verified, Inactive, Unexpected };

[[nodiscard]] FlydigiVirtualGamepadRootState classifyFlydigiVirtualGamepadRoot(
    std::wstring_view rootInstanceId,
    std::wstring_view rootService,
    bool started) noexcept;

inline constexpr std::string_view kSpaceStationProxyUnverifiedMarker =
    "Space Station virtual gamepad unverified: ";

[[nodiscard]] std::string describeUnexpectedFlydigiVirtualGamepadRoot(
    std::wstring_view rootInstanceId,
    std::wstring_view rootService);

[[nodiscard]] bool matchesApexProfileRecoveryDevice(
    const HidDeviceInfo& candidate,
    std::wstring_view originalPath,
    std::wstring_view originalContainerId,
    std::uint16_t vendorId,
    std::uint16_t productId,
    std::uint16_t usagePage) noexcept;

struct ApexSettingsRestore {
    std::wstring vendorPath;
    std::wstring containerId;
    std::uint16_t vendorId = 0;
    std::uint16_t productId = 0;
    std::uint16_t usagePage = 0;
    bool profilePending = false;
    std::uint8_t profileSlot = 0;
    bool inputTransportPending = false;
    bool controllerData = true;
    bool rawData = false;
};

enum class ApexRestoreTarget { Present, Absent, Unknown };

enum class ApexRestoreOutcome { Restored, Absent, Unresponsive, Failed, NotAttempted };

enum class ApexRecoveryMode {
    OwnSession,
    OwnSessionControllerAbsent,
    StaleSession,
    SessionActivation,
};

inline constexpr std::wstring_view kRecoveryRegistryKey =
    L"Software\\ApexSenseBridge\\PhysicalControllerIsolation";
inline constexpr std::wstring_view kDeferredApexRestoreRegistryKey =
    L"Software\\ApexSenseBridge\\DeferredApexRestore";
inline constexpr std::wstring_view kDualRecoveryRegistryKey =
    L"Software\\ApexSenseBridge\\DualIsolation";

[[nodiscard]] ApexRestoreTarget locateApexRestoreTarget(
    const ApexSettingsRestore& settings,
    const std::vector<HidDeviceInfo>& candidates,
    bool enumerationFailed) noexcept;

[[nodiscard]] bool defersApexRestore(ApexRecoveryMode mode,
                                     ApexRestoreOutcome outcome) noexcept;

[[nodiscard]] std::optional<ApexSettingsRestore> remainingDeferredApexRestore(
    const ApexSettingsRestore& deferred,
    bool profileRestored,
    bool inputTransportRestored);

[[nodiscard]] bool recoveryMarkerUnchanged(
    std::optional<std::uint32_t> currentOwnerProcessId,
    std::uint32_t expectedOwnerProcessId) noexcept;

[[nodiscard]] bool mergeDeferredApexRestore(
    std::optional<ApexSettingsRestore>& deferred,
    const ApexSettingsRestore& pending);

[[nodiscard]] bool deferredApexRestoreBlocksSession(
    const ApexSettingsRestore& deferred,
    const HidDeviceInfo& sessionInterface) noexcept;

[[nodiscard]] std::optional<std::vector<std::wstring>> mergeMissingIsolationTargets(
    const std::vector<std::wstring>& current,
    const std::vector<std::wstring>& required);

// HidHide's control device accepts one client at a time, so another
// application that configures HidHide (DSX, DS4Windows, the HidHide
// Configuration Client...) makes every open fail with ERROR_ACCESS_DENIED.
// Returns the canonical names of such known applications found among the
// running executable names, each once, in the known-application order.
[[nodiscard]] std::vector<std::string> findHidHideControlClients(
    const std::vector<std::wstring>& runningExecutables);

// Actionable message for a busy (access-denied or sharing-violation) open of
// the HidHide control device. Always starts with kHidHideBusyMarker.
[[nodiscard]] std::string describeHidHideControlDenied(
    const std::vector<std::string>& runningClients);

inline constexpr std::string_view kHidHideBusyMarker = "HidHide is busy: ";

// Another application (DSX at Windows startup, ...) often releases the control
// device within seconds, so activation waits this long before giving up.
inline constexpr std::chrono::milliseconds kHidHideActivationOpenWindow{10000};
inline constexpr std::chrono::milliseconds kHidHideRecoveryOpenWindow{400};
inline constexpr std::chrono::milliseconds kHidHideRefreshOpenWindow{3000};

// Backoff before the next open attempt (100 ms doubling to 500 ms, clamped to
// the remaining window); zero once the window is spent.
[[nodiscard]] std::chrono::milliseconds nextHidHideOpenDelay(
    int failedAttempts,
    std::chrono::milliseconds elapsed,
    std::chrono::milliseconds window) noexcept;

// Checks whether a device-class UpperFilters REG_MULTI_SZ entry list contains
// "HidHide" (case-insensitive).
[[nodiscard]] bool upperFiltersContainHidHide(
    const std::vector<std::wstring>& filters) noexcept;

// Actionable message when HidHide is running but missing from UpperFilters on
// one or more required device classes (HIDClass / XnaComposite), which causes
// cloaking to silently fail and exposes both the physical and virtual pads.
[[nodiscard]] std::string describeMissingHidHideUpperFilters(
    const std::vector<std::string>& missingClasses);

} // namespace detail

} // namespace asb::platform
