#pragma once

#include "core/DeviceInfo.h"
#include "core/TriggerEffect.h"
#include "flydigi/Apex4WritePacing.h"
#include "flydigi/Apex5Identity.h"
#include "flydigi/Apex6Imu.h"
#include "flydigi/Apex6Protocol.h"
#include "flydigi/Apex6TriggerPark.h"
#include "platform/HidTransport.h"

#include <array>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <thread>
#include <utility>
#include <vector>

namespace asb::flydigi {

struct TransportDeleter {
    void operator()(platform::HidTransport* transport) const noexcept;
};
using TransportPtr = std::unique_ptr<platform::HidTransport, TransportDeleter>;

struct AsyncWriteStats {
    std::uint64_t writes = 0;
    std::uint64_t coalesced = 0;
    std::uint64_t slowWrites = 0;
    std::uint64_t maximumQueueUs = 0;
    std::uint64_t maximumWriteUs = 0;
};

inline constexpr std::chrono::milliseconds kApex5RumbleWriteSpacing{50};

struct AsyncWritePolicy {
    std::chrono::milliseconds spacing{};
    std::chrono::milliseconds rumbleHoldoffAfterTrigger{};
    bool rumbleStopFirst = false;
    std::chrono::milliseconds rumbleSpacing{};
};

struct FeedbackWriteStats {
    std::uint64_t writes = 0;
    std::uint64_t slowWrites = 0;
    std::uint64_t maximumWriteUs = 0;
};

enum class Apex6InfoPoll {
    Pending,
    Reply,
    Failed,
};

class Apex5Device {
public:
    // Historical API name retained for source compatibility. This transport
    // now supports Apex 4 (V1/DInput), Apex 5 (V2), and Apex 6 Pro (V3).
    Apex5Device() = default;
    explicit Apex5Device(TransportPtr transport);

    Apex5Device(const Apex5Device&) = delete;
    Apex5Device& operator=(const Apex5Device&) = delete;
    ~Apex5Device();
    Apex5Device(Apex5Device&& other) noexcept;
    Apex5Device& operator=(Apex5Device&& other) noexcept;

    [[nodiscard]] static std::vector<HidDeviceInfo> findCandidates(std::string& error);
    [[nodiscard]] static std::optional<Apex5Device> open(const HidDeviceInfo& info, std::string& error);

    [[nodiscard]] bool isOpen() const noexcept;
    bool reopen(const HidDeviceInfo& info, std::string& error);
    void closeTransport() noexcept;
    [[nodiscard]] const HidDeviceInfo& info() const;
    [[nodiscard]] const std::optional<Apex5Identity>& identity() const noexcept;

    bool verifyIdentity(std::string& error,
                        const std::function<bool()>& shouldStop = {});
    [[nodiscard]] bool identityUnanswered() const noexcept { return identityUnanswered_; }

    bool setTrigger(const TriggerEffect& effect, std::string& error);
    bool setTriggerRaw(const ForceTriggerCommand& command, std::string& error);
    bool clearTrigger(TriggerSide side, std::string& error);
    bool clearAll(std::string& error);
    bool setRumble(std::uint8_t lowFrequencyMotor,
                   std::uint8_t highFrequencyMotor,
                   std::string& error);
    bool stopRumble(std::string& error);
    bool enableApex6Haptics(std::string& error, bool realtimeGrips = true,
                            apex6::TriggerRoute triggerSide = apex6::TriggerRoute::Both);
    bool setApex6TriggerSide(apex6::TriggerRoute side, std::string& error);
    bool writeApex6TriggerEnable(apex6::TriggerRoute side, bool enable, std::string& error);
    bool writeApex6TriggerFirmwareEffect(apex6::TriggerRoute side,
                                         const apex6::TriggerFirmwareEffect& effect,
                                         std::string& error);
    bool writeApex6Haptics(const apex6::MotorBlock& block,
                           apex6::TriggerRoute route,
                           bool enableTrigger,
                           bool enableGrips,
                           std::string& error,
                           bool interpolate = true);
    bool disableApex6Haptics(std::string& error);
    void setApex6ParkingEnabled(bool enabled) noexcept;
    [[nodiscard]] apex6::ParkedTrigger apex6ParkedTrigger() const noexcept;
    bool readRgbConfig(std::uint8_t slot,
                       std::array<std::uint8_t, kRgbConfigSize>& outConfig,
                       std::string& error);
    bool writeRgbConfig(std::uint8_t slot,
                        std::span<const std::uint8_t> payload,
                        std::string& error);
    bool writeRgbConfigRange(std::uint8_t slot,
                             std::uint8_t firstPacket,
                             std::uint8_t packetCount,
                             std::span<const std::uint8_t> payload,
                             std::string& error);
    bool readApex6Ram(std::uint8_t ramId, std::vector<std::uint8_t>& data,
                      std::string& error);
    bool writeApex6Ram(std::uint8_t ramId, std::span<const std::uint8_t> data,
                       std::string& error);
    bool readProfileStatus(ProfileStatus& status, std::string& error);
    bool applyProfile(std::uint8_t slot, std::string& error);
    bool readInputTransportStatus(InputTransportStatus& status,
                                  std::string& error);
    bool setInputTransport(bool controllerData, bool rawData,
                           std::string& error);
    bool readApex6TransportStatus(apex6::TransportStatus& status,
                                  std::string& error);
    bool setApex6RawDataRouting(bool enable, std::string& error);
    bool apex6OperatorStreamActive(std::chrono::milliseconds window,
                                   std::string& error);
    bool requestBatteryRefresh(std::string& error);
    bool requestApex6Info(std::string& error);
    Apex6InfoPoll pollApex6Info(std::size_t maximumReads,
                                std::optional<Apex5Identity>& reading,
                                std::string& error);

    // Support diagnostic only. Reads the verified vendor HID stream without
    // interpreting or modifying controller state/profile configuration.
    platform::HidReadStatus readRawInputReport(
        std::span<std::uint8_t> report,
        std::chrono::milliseconds timeout,
        std::size_t& bytesRead,
        std::string& error);

    // The Apex 4 receiver needs paced vendor writes. The bridge queues the
    // newest value per output so its feedback callback never blocks and stale
    // effects are coalesced instead of replayed later.
    bool startAsyncWrites(std::string& error);
    void stopAsyncWrites() noexcept;
    bool queueTriggerRaw(const ForceTriggerCommand& command, std::string& error);
    bool queueRumble(std::uint8_t lowFrequencyMotor,
                     std::uint8_t highFrequencyMotor,
                     std::string& error);
    [[nodiscard]] std::uint64_t asyncWriteRetries() const noexcept;
    [[nodiscard]] AsyncWriteStats asyncWriteStats() const noexcept;
    [[nodiscard]] std::optional<AsyncWritePolicy> asyncWritePolicy() const noexcept;
    [[nodiscard]] bool asyncWritesRunning() const noexcept;
    [[nodiscard]] FeedbackWriteStats triggerWriteStats() const noexcept;
    [[nodiscard]] FeedbackWriteStats rumbleWriteStats() const noexcept;
    bool takeAsyncWriteError(std::string& error);

private:
    [[nodiscard]] bool mayWriteEffects(std::string& error) const;
    [[nodiscard]] bool mayWriteApex6Haptics(std::string& error) const;
    [[nodiscard]] bool mayControlProfiles(std::string& error) const;
    [[nodiscard]] bool mayControlProfileSlots(std::string& error) const;
    [[nodiscard]] bool usesApex4Protocol() const noexcept;
    [[nodiscard]] bool usesApex6Protocol() const noexcept;
    [[nodiscard]] bool apex6ParkingAllowed() const noexcept;
    bool syncApex6Park(apex6::TriggerRoute route, bool enableTrigger, std::string& error);
    bool releaseApex6Park(std::string& error);
    void forgetApex6Park() noexcept;
    [[nodiscard]] std::unique_lock<std::recursive_mutex> acquireWriteLock() const noexcept;
    [[nodiscard]] bool writeSpacedOutputReport(std::span<const std::uint8_t> report,
                                               Apex4WriteKind kind,
                                               std::string& error);
    [[nodiscard]] bool writeFeedbackReport(std::span<const std::uint8_t> report,
                                           bool trigger,
                                           std::string& error);
    void waitForAsyncWriteSpacing() const;
    void pauseForApex6ProfileSpacing() const;
    void recordVendorWrite() noexcept;
    [[nodiscard]] std::optional<std::vector<std::uint8_t>> apex6RamExchange(
        const apex6::Report& request, std::uint8_t command, std::uint8_t mode,
        std::string& error);
    void writerLoop();

    TransportPtr transport_{};
    HidDeviceInfo lastInfo_{};
    std::optional<Apex5Identity> identity_{};
    bool identityUnanswered_ = false;
    mutable std::unique_ptr<std::recursive_mutex> writeMutex_{std::make_unique<std::recursive_mutex>()};
    std::chrono::steady_clock::time_point lastVendorWriteAt_{};
    std::chrono::steady_clock::time_point lastTriggerWriteAt_{};
    std::chrono::steady_clock::time_point lastRumbleWriteAt_{};
    std::chrono::steady_clock::time_point lastApex6ProfileExchangeAt_{};
    bool apex6ParkingEnabled_ = false;
    apex6::ParkedTrigger apex6Parked_ = apex6::ParkedTrigger::None;
    std::chrono::steady_clock::time_point lastParkedTriggerFrameAt_{};
    Apex4WritePacer apex4Pacer_{configuredApex4RumbleSpacing().spacing};
    AsyncWritePolicy asyncPolicy_{};
    std::thread writer_{};
    std::atomic<bool> asyncWritesRunning_{false};
    std::mutex queueMutex_{};
    std::condition_variable queueSignal_{};
    std::optional<ForceTriggerCommand> pendingLeftTrigger_{};
    std::optional<ForceTriggerCommand> pendingRightTrigger_{};
    std::optional<std::pair<std::uint8_t, std::uint8_t>> pendingRumble_{};
    std::pair<std::uint8_t, std::uint8_t> latestRumble_{};
    std::pair<std::uint8_t, std::uint8_t> sentRumble_{};
    std::array<std::chrono::steady_clock::time_point, 3> pendingAt_{};
    std::chrono::steady_clock::time_point rumblePendingSince_{};
    unsigned nextSlot_ = 0;
    bool writerStopping_ = false;
    std::atomic<bool> asyncWriteFailed_{false};
    std::atomic<std::uint64_t> asyncWriteRetries_{0};
    mutable std::mutex asyncStatsMutex_{};
    AsyncWriteStats asyncStats_{};
    mutable std::mutex feedbackStatsMutex_{};
    FeedbackWriteStats triggerWriteStats_{};
    FeedbackWriteStats rumbleWriteStats_{};
    std::mutex asyncErrorMutex_{};
    std::string asyncError_{};
};

} // namespace asb::flydigi
