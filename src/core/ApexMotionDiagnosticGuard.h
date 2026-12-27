#pragma once

#include "flydigi/Apex5Device.h"
#include "flydigi/Apex5Protocol.h"
#include "flydigi/Apex6Imu.h"

#include <chrono>
#include <optional>
#include <string>
#include <thread>

namespace asb {

// Enable the IMU stream for a diagnostic without changing the controller's
// ordinary output or saved profile. Arm before writing: a lost ACK does not
// imply that the firmware ignored the command.
class ApexMotionDiagnosticGuard {
public:
    explicit ApexMotionDiagnosticGuard(flydigi::Apex5Device& device) : device_(device) {}
    ApexMotionDiagnosticGuard(const ApexMotionDiagnosticGuard&) = delete;
    ApexMotionDiagnosticGuard& operator=(const ApexMotionDiagnosticGuard&) = delete;
    ~ApexMotionDiagnosticGuard() {
        std::string ignored;
        (void)restore(ignored);
    }

    static constexpr int kApex6StartAttempts = 3;

    bool enable(std::string& error, int apex6Attempts = kApex6StartAttempts) {
        if (device_.identity() && device_.identity()->isApex6()) {
            return enableApex6(error, apex6Attempts);
        }
        if (!device_.identity() || !device_.identity()->isApex5()) return true;
        flydigi::InputTransportStatus original{};
        if (!device_.readInputTransportStatus(original, error)) return false;
        if (original.rawData) return true;
        if (original.thirdPartyControl.value().value_or(false)) {
            error = "Another application owns the Apex 5 input transport.";
            return false;
        }
        original_ = original;
        return device_.setInputTransport(original.controllerData, true, error);
    }

    bool restore(std::string& error) noexcept {
        if (apex6Armed_) return restoreApex6(error);
        if (!original_) return true;
        try {
            for (int attempt = 0; attempt < 3; ++attempt) {
                if (device_.setInputTransport(original_->controllerData,
                                              original_->rawData, error)) {
                    original_.reset();
                    return true;
                }
            }
        } catch (...) {
            error = "Unexpected failure restoring the Apex 5 motion routing.";
        }
        return false;
    }

private:
    static constexpr auto kApex6ExistingStreamWindow = std::chrono::milliseconds(150);
    static constexpr auto kApex6StartWindow = std::chrono::milliseconds(1500);
    static constexpr auto kApex6RetryDelay = std::chrono::milliseconds(100);

    enum class Apex6Attempt { Enabled, Retry, Refused };

    bool enableApex6(std::string& error, int maximumAttempts) {
        if (!flydigi::apex6::hasImu(device_.identity()->features())) {
            error = "This Apex 6 does not advertise an IMU (GetInfo capability bit 0 is clear)";
            return false;
        }
        for (int attempt = 1;; ++attempt) {
            const auto outcome = tryEnableApex6(error);
            if (outcome == Apex6Attempt::Enabled) {
                error.clear();
                return true;
            }
            if (outcome == Apex6Attempt::Refused || attempt >= maximumAttempts) return false;
            std::this_thread::sleep_for(kApex6RetryDelay);
        }
    }

    Apex6Attempt tryEnableApex6(std::string& error) {
        flydigi::apex6::TransportStatus status{};
        if (!device_.readApex6TransportStatus(status, error)) return Apex6Attempt::Retry;
        if (status.takeoverActive()) {
            error = "Another application owns the Apex 6 input transport.";
            return Apex6Attempt::Refused;
        }
        std::string streamError;
        if (device_.apex6OperatorStreamActive(kApex6ExistingStreamWindow, streamError)) {
            return Apex6Attempt::Enabled;
        }
        apex6Armed_ = true;
        if (!device_.setApex6RawDataRouting(true, error)) return Apex6Attempt::Retry;
        if (!device_.apex6OperatorStreamActive(kApex6StartWindow, streamError)) {
            error = streamError.empty()
                ? "The Apex 6 accepted the raw-data routing command but produced no "
                  "operator report within 1.5 s."
                : streamError;
            return Apex6Attempt::Retry;
        }
        return Apex6Attempt::Enabled;
    }

    bool restoreApex6(std::string& error) noexcept {
        try {
            for (int attempt = 0; attempt < 3; ++attempt) {
                if (device_.setApex6RawDataRouting(false, error)) {
                    apex6Armed_ = false;
                    return true;
                }
            }
        } catch (...) {
            error = "Unexpected failure restoring the Apex 6 motion routing.";
        }
        return false;
    }

    flydigi::Apex5Device& device_;
    std::optional<flydigi::InputTransportStatus> original_;
    bool apex6Armed_ = false;
};

} // namespace asb
