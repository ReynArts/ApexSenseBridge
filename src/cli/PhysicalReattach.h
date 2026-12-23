#pragma once

#include "core/DeviceInfo.h"
#include "flydigi/Apex4Protocol.h"
#include "flydigi/Apex5Protocol.h"
#include "flydigi/Apex6Protocol.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace asb::cli {

inline constexpr std::chrono::milliseconds kReattachPollInterval{500};
inline constexpr std::chrono::milliseconds kReattachNeutralKeepalive{100};

enum class PhysicalLossCause {
    InputDisconnected,
    InputStale,
    InputFailed,
    FeedbackFailed,
};

[[nodiscard]] constexpr std::string_view describePhysicalLossCause(
    PhysicalLossCause cause) noexcept {
    switch (cause) {
    case PhysicalLossCause::InputDisconnected: return "physical input disconnected";
    case PhysicalLossCause::InputStale: return "physical input silent";
    case PhysicalLossCause::InputFailed: return "physical input failed";
    case PhysicalLossCause::FeedbackFailed: return "feedback write failed";
    }
    return "unknown";
}

class PhysicalReattachBudget {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr auto kWindow = std::chrono::minutes(10);
    static constexpr std::size_t kMaximumPerWindow = 6;

    [[nodiscard]] bool allows(Clock::time_point now = Clock::now()) const noexcept {
        return recent(now) < kMaximumPerWindow;
    }

    void record(Clock::time_point now = Clock::now()) noexcept {
        losses_[next_] = now;
        next_ = (next_ + 1) % kMaximumPerWindow;
    }

    [[nodiscard]] std::size_t recent(Clock::time_point now = Clock::now()) const noexcept {
        std::size_t count = 0;
        for (const auto& at : losses_) {
            if (at && now - *at < kWindow) ++count;
        }
        return count;
    }

private:
    std::array<std::optional<Clock::time_point>, kMaximumPerWindow> losses_{};
    std::size_t next_ = 0;
};

namespace detail {

[[nodiscard]] inline bool equalsIgnoreCase(const std::wstring& left,
                                           const std::wstring& right) noexcept {
    if (left.size() != right.size()) return false;
    for (std::size_t index = 0; index < left.size(); ++index) {
        const auto a = left[index];
        const auto b = right[index];
        if (a == b) continue;
        if (a < 128 && b < 128 &&
            std::tolower(static_cast<unsigned char>(a)) ==
                std::tolower(static_cast<unsigned char>(b))) {
            continue;
        }
        return false;
    }
    return true;
}

[[nodiscard]] inline bool sameModel(const HidDeviceInfo& original,
                                    const HidDeviceInfo& candidate) noexcept {
    return candidate.vendorId == original.vendorId &&
           candidate.productId == original.productId &&
           candidate.usagePage == original.usagePage;
}

}

[[nodiscard]] inline std::optional<std::size_t> selectReturningController(
    const HidDeviceInfo& original,
    const std::vector<HidDeviceInfo>& candidates,
    bool allowSingleModelFallback) {
    for (std::size_t index = 0; index < candidates.size(); ++index) {
        if (!original.path.empty() &&
            detail::equalsIgnoreCase(candidates[index].path, original.path)) {
            return index;
        }
    }
    if (!original.serial.empty()) {
        for (std::size_t index = 0; index < candidates.size(); ++index) {
            if (detail::sameModel(original, candidates[index]) &&
                candidates[index].serial == original.serial) {
                return index;
            }
        }
    }
    if (!original.containerId.empty()) {
        for (std::size_t index = 0; index < candidates.size(); ++index) {
            if (detail::sameModel(original, candidates[index]) &&
                detail::equalsIgnoreCase(candidates[index].containerId, original.containerId)) {
                return index;
            }
        }
    }
    if (!allowSingleModelFallback) return std::nullopt;
    std::optional<std::size_t> only;
    for (std::size_t index = 0; index < candidates.size(); ++index) {
        if (!detail::sameModel(original, candidates[index])) continue;
        if (only) return std::nullopt;
        only = index;
    }
    return only;
}

// The bridge session is built from one verified model: its trigger protocol,
// haptics routing and calibration cannot be re-pointed at another controller
// in place. These helpers only pre-classify the supported vendor interfaces by
// their product ID; the caller must still ask the candidate for its identity
// before it may treat the controller as a supported replacement.
enum class ApexModelFamily {
    Unknown,
    Apex4,
    Apex5,
    Apex6,
};

[[nodiscard]] constexpr ApexModelFamily apexModelFamily(
    const HidDeviceInfo& info) noexcept {
    if (info.vendorId == flydigi::apex6::kVendorId &&
        info.productId == flydigi::apex6::kProductId) {
        return ApexModelFamily::Apex6;
    }
    if (info.vendorId == flydigi::kApex4VendorId &&
        info.productId == flydigi::kApex4ProductId) {
        return ApexModelFamily::Apex4;
    }
    // Apex 5 receiver/cable use the 0x25xx product range (0x2501 / 0x2503).
    // Do not reuse the broad >>12 family check here: it also classifies the
    // Apex 4 PID 0x2412 as Apex 5 when it is paired with a foreign vendor.
    if (info.vendorId == flydigi::kVendorId &&
        (info.productId & 0xFF00U) == 0x2500U) {
        return ApexModelFamily::Apex5;
    }
    return ApexModelFamily::Unknown;
}

[[nodiscard]] constexpr bool sameControllerFamily(bool originalApex4, bool originalApex5,
                                                   bool returnedApex4, bool returnedApex5) noexcept {
    return originalApex4 == returnedApex4 && originalApex5 == returnedApex5;
}

// Apex 4, Apex 5 and Apex 6 are separate bridge families: Apex 4/5 use the
// adaptive-trigger protocol while Apex 6 uses realtime voice coils. The
// existing sameControllerFamily() only receives the Apex 4/5 flags, so two
// Apex 6 variants would compare equal even against an Apex 5; include the
// Apex 6 flag explicitly for the runtime reattach check.
[[nodiscard]] constexpr bool sameIdentityModelFamily(
    bool originalApex4, bool originalApex5, bool originalApex6,
    bool returnedApex4, bool returnedApex5, bool returnedApex6) noexcept {
    return sameControllerFamily(originalApex4, originalApex5, returnedApex4,
                                returnedApex5) &&
           originalApex6 == returnedApex6;
}

[[nodiscard]] constexpr bool differentIdentityModelFamily(
    bool originalApex4, bool originalApex5, bool originalApex6,
    bool returnedApex4, bool returnedApex5, bool returnedApex6) noexcept {
    return !sameIdentityModelFamily(originalApex4, originalApex5, originalApex6,
                                    returnedApex4, returnedApex5, returnedApex6);
}

// Candidate indexes that may be a different supported APEX model which
// replaced the original controller during the runtime wait. The list is empty
// while a same-model controller is still enumerated (the original may yet
// return; keep using selectReturningController) or when the candidate set
// contains anything unknown or ambiguous. Each returned candidate must be
// identified over the wire before a model change is accepted.
[[nodiscard]] inline std::vector<std::size_t> differentModelReattachCandidates(
    const HidDeviceInfo& original,
    const std::vector<HidDeviceInfo>& candidates) noexcept {
    const auto originalFamily = apexModelFamily(original);
    if (originalFamily == ApexModelFamily::Unknown) return {};
    std::vector<std::size_t> replacement;
    for (std::size_t index = 0; index < candidates.size(); ++index) {
        const auto family = apexModelFamily(candidates[index]);
        if (family == ApexModelFamily::Unknown || family == originalFamily) return {};
        replacement.push_back(index);
    }
    return replacement;
}

// With the vendor IMU live, dev can recover independent LT/RT even when Windows
// has not assigned the returning controller an XInput slot.
[[nodiscard]] constexpr bool hasApex6VendorImu(std::string_view backend) noexcept {
    return backend == "apex6-hid+xinput-triggers+vendor-imu" ||
           backend == "apex6-hid+vendor-triggers+vendor-imu";
}

[[nodiscard]] constexpr bool compatibleApex6ReattachBackend(
    std::string_view previous, std::string_view returned) noexcept {
    return previous == returned || (hasApex6VendorImu(previous) && hasApex6VendorImu(returned));
}

struct PhysicalReattachSteps {
    bool applyProfile = false;
    bool setInputTransport = false;

    bool operator==(const PhysicalReattachSteps&) const = default;
};

[[nodiscard]] inline PhysicalReattachSteps planPhysicalReattach(
    std::optional<std::uint8_t> requestedProfileSlot,
    const std::optional<flydigi::ProfileStatus>& profile,
    const std::optional<flydigi::InputTransportStatus>& transport) noexcept {
    PhysicalReattachSteps steps;
    steps.applyProfile = requestedProfileSlot &&
        (!profile || profile->switchBank || profile->slot != *requestedProfileSlot);
    steps.setInputTransport = !transport || !transport->controllerData || !transport->rawData;
    return steps;
}

}
