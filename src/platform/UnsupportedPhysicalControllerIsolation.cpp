#include "platform/PhysicalControllerIsolation.h"

namespace asb::platform {

void publishApex6TriggerPark(bool) noexcept {}

struct TemporaryPhysicalControllerIsolation::Impl {};

TemporaryPhysicalControllerIsolation::TemporaryPhysicalControllerIsolation()
    : impl_(std::make_unique<Impl>()) {}
TemporaryPhysicalControllerIsolation::~TemporaryPhysicalControllerIsolation() = default;

bool TemporaryPhysicalControllerIsolation::activate(
    const HidDeviceInfo&, std::string_view, std::optional<std::uint8_t>,
    std::string& error, const std::function<bool()>&) {
    error = "Physical controller isolation is only available on Windows.";
    return false;
}

bool TemporaryPhysicalControllerIsolation::armApexInputTransportRestore(
    bool, bool, std::string& error) noexcept {
    error = "Apex input-transport recovery is only available on Windows.";
    return false;
}

bool TemporaryPhysicalControllerIsolation::confirmApexProfileRestored(
    std::string&) noexcept { return true; }
bool TemporaryPhysicalControllerIsolation::refreshTargets(
    const HidDeviceInfo&, std::string&) noexcept { return true; }
bool TemporaryPhysicalControllerIsolation::restore(std::string&, bool) noexcept { return true; }
bool TemporaryPhysicalControllerIsolation::active() const noexcept { return false; }
bool TemporaryPhysicalControllerIsolation::recoveredStaleIsolation() const noexcept { return false; }

bool TemporaryPhysicalControllerIsolation::recoverPending(
    ControllerRecoveryReport& report, std::string&) noexcept {
    report = ControllerRecoveryReport{};
    return true;
}

bool TemporaryPhysicalControllerIsolation::applyDeferredApexRestore(
    flydigi::Apex5Device&, std::string&, std::string&) noexcept {
    return true;
}

int TemporaryPhysicalControllerIsolation::watchAndRecover(
    std::uint32_t, std::string_view, std::string& error) noexcept {
    error = "The HidHide recovery watchdog is only available on Windows.";
    return 1;
}

struct TemporaryDualControllerIsolation::Impl {};

TemporaryDualControllerIsolation::TemporaryDualControllerIsolation()
    : impl_(std::make_unique<Impl>()) {}
TemporaryDualControllerIsolation::~TemporaryDualControllerIsolation() = default;

bool TemporaryDualControllerIsolation::activate(
    const std::vector<HidDeviceInfo>&, std::string& error,
    const std::function<bool()>&) {
    error = "Dual-controller isolation is only available on Windows.";
    return false;
}

bool TemporaryDualControllerIsolation::restore(std::string&) noexcept { return true; }
bool TemporaryDualControllerIsolation::active() const noexcept { return false; }
bool TemporaryDualControllerIsolation::recoverPending(std::string&) noexcept { return true; }

bool restartPhysicalControllerInputs(
    std::wstring_view, std::string& error, const std::function<bool()>&) {
    error = "Releasing an already-open physical controller is only available on Windows.";
    return false;
}

bool reconnectConnectedPhysicalController(std::string& error) {
    error = "Reconnecting a physical controller is only available on Windows.";
    return false;
}

PhysicalControllerReleaseStatus requestPhysicalControllerRelease(
    std::wstring_view, const std::function<bool()>&) {
    PhysicalControllerReleaseStatus status;
    status.error =
        "Releasing an already-open physical controller is only available on Windows.";
    return status;
}

} // namespace asb::platform
