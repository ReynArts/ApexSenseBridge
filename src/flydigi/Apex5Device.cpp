#include "flydigi/Apex5Device.h"
#include "flydigi/Apex6Lighting.h"

#include "flydigi/Apex4Protocol.h"
#include "flydigi/Apex5Protocol.h"
#include "flydigi/Apex6Protocol.h"
#include "platform/PhysicalControllerIsolation.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace asb::flydigi {
namespace {

constexpr std::string_view kApex5UnresponsiveHint =
    "The APEX 5 vendor interface did not answer. Wake the controller and close "
    "Flydigi Space Station, then retry; if it persists in XInput mode, switch "
    "the controller to DInput/Switch mode";

constexpr auto kApex4IdentityRequestSpacing = std::chrono::milliseconds(1500);
std::atomic<std::chrono::steady_clock::rep> gLastUnansweredApex4IdentityRequest{0};

bool waitForApex4IdentitySlot(std::chrono::steady_clock::time_point nextRequest,
                              const std::function<bool()>& shouldStop) {
    for (;;) {
        if (shouldStop && shouldStop()) return false;
        const auto now = std::chrono::steady_clock::now();
        if (now >= nextRequest) return true;
        std::this_thread::sleep_for((std::min)(
            nextRequest - now,
            std::chrono::steady_clock::duration(std::chrono::milliseconds(25))));
    }
}

bool isApex4Candidate(const HidDeviceInfo& info) noexcept {
    return isApex4Product(info.vendorId, info.productId) &&
           info.usagePage == kApex4VendorUsagePage &&
           (info.interfaceNumber.empty() || info.interfaceNumber == L"MI_02");
}

std::string hexPreview(std::span<const std::uint8_t> report) {
    std::ostringstream output;
    output << '[' << report.size() << "]";
    for (const auto byte : report) {
        output << ' ' << std::hex << std::uppercase << std::setw(2)
               << std::setfill('0') << static_cast<unsigned int>(byte);
    }
    return output.str();
}

struct Apex4IdentityObservation {
    void record(std::span<const std::uint8_t> report) {
        ++reports;
        if (!report.empty()) ++reportIds[report.front()];

        const bool stateReport = report.size() >= 2 &&
                                 report[0] == kApex4InputReportId &&
                                 report[1] == kApex4StateMarker;
        if (stateReport) ++stateReports;

        const bool containsIdentityCommand =
            std::find(report.begin(), report.end(), kApex4CmdGetInfo) != report.end();
        if ((stateReport && !containsIdentityCommand) || samples.size() >= 4) return;

        const auto preview = hexPreview(report);
        if (std::find(samples.begin(), samples.end(), preview) == samples.end()) {
            samples.push_back(preview);
        }
    }

    [[nodiscard]] std::string describe() const {
        std::ostringstream output;
        output << " observed_reports=" << reports
               << ", state_reports=" << stateReports << ", report_ids=";
        bool first = true;
        for (std::size_t id = 0; id < reportIds.size(); ++id) {
            if (reportIds[id] == 0) continue;
            if (!first) output << '/';
            output << "0x" << std::hex << std::uppercase << std::setw(2)
                   << std::setfill('0') << id << std::dec << ':' << reportIds[id];
            first = false;
        }
        if (first) output << "none";
        if (!samples.empty()) {
            output << ", non_state_or_0xEC_samples=";
            for (std::size_t index = 0; index < samples.size(); ++index) {
                if (index != 0) output << " | ";
                output << samples[index];
            }
        }
        return output.str();
    }

    std::size_t reports = 0;
    std::size_t stateReports = 0;
    std::array<std::size_t, 256> reportIds{};
    std::vector<std::string> samples;
};

using ReplyMatcher = bool (*)(std::span<const std::uint8_t>, std::uint8_t) noexcept;

std::optional<std::vector<std::uint8_t>> exchangeCommand(
    platform::HidTransport& transport,
    std::span<const std::uint8_t> request,
    std::uint8_t command,
    std::string& error,
    ReplyMatcher isReply = isProfileCommandReply) {
    const auto bufferSize = std::max<std::size_t>(
        kReportSize, transport.info().inputReportLength);
    std::vector<std::uint8_t> input(bufferSize, 0);

    constexpr std::size_t kMaximumDrainReports = 128;
    for (std::size_t count = 0; count < kMaximumDrainReports; ++count) {
        std::size_t bytesRead = 0;
        std::string readError;
        const auto status = transport.readInputReport(
            input, std::chrono::milliseconds(0), bytesRead, readError);
        if (status == platform::HidReadStatus::Timeout) break;
        if (status == platform::HidReadStatus::Error) {
            error = "Could not drain stale HID input before Flydigi command: " +
                    readError;
            return std::nullopt;
        }
    }

    std::string writeError;
    if (!transport.writeOutputReport(request, writeError)) {
        error = "Could not send Flydigi command 0x";
        std::ostringstream commandText;
        commandText << std::hex << std::uppercase
                    << static_cast<unsigned int>(command);
        error += commandText.str() + ": " + writeError;
        return std::nullopt;
    }

    constexpr auto kReplyTimeout = std::chrono::milliseconds(750);
    constexpr std::size_t kMaximumReplies = 4096;
    const auto deadline = std::chrono::steady_clock::now() + kReplyTimeout;
    for (std::size_t count = 0; count < kMaximumReplies; ++count) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) break;
        auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - now);
        if (remaining.count() == 0) remaining = std::chrono::milliseconds(1);

        std::size_t bytesRead = 0;
        std::string readError;
        const auto status = transport.readInputReport(
            input, remaining, bytesRead, readError);
        if (status == platform::HidReadStatus::Timeout) break;
        if (status == platform::HidReadStatus::Error) {
            error = "Could not read the Flydigi command reply: " + readError;
            return std::nullopt;
        }
        const auto bytes = std::span<const std::uint8_t>(input.data(), bytesRead);
        if (isReply(bytes, command)) {
            return std::vector<std::uint8_t>(bytes.begin(), bytes.end());
        }
    }

    std::ostringstream commandText;
    commandText << std::hex << std::uppercase
                << static_cast<unsigned int>(command);
    error = "No Flydigi command 0x" + commandText.str() +
            " reply arrived within 750 ms; wake the controller and close "
            "Flydigi Space Station before retrying";
    return std::nullopt;
}

} // namespace

void TransportDeleter::operator()(platform::HidTransport* transport) const noexcept {
    platform::destroyHidTransport(transport);
}

Apex5Device::Apex5Device(TransportPtr transport)
    : transport_(std::move(transport)) {
    if (transport_) lastInfo_ = transport_->info();
}

Apex5Device::~Apex5Device() {
    stopAsyncWrites();
}

Apex5Device::Apex5Device(Apex5Device&& other) noexcept {
    *this = std::move(other);
}

Apex5Device& Apex5Device::operator=(Apex5Device&& other) noexcept {
    if (this == &other) return *this;
    stopAsyncWrites();
    other.stopAsyncWrites();
    transport_ = std::move(other.transport_);
    lastInfo_ = std::move(other.lastInfo_);
    identity_ = std::move(other.identity_);
    identityUnanswered_ = other.identityUnanswered_;
    writeMutex_ = std::move(other.writeMutex_);
    if (!writeMutex_) writeMutex_ = std::make_unique<std::recursive_mutex>();
    lastVendorWriteAt_ = other.lastVendorWriteAt_;
    lastTriggerWriteAt_ = other.lastTriggerWriteAt_;
    lastRumbleWriteAt_ = other.lastRumbleWriteAt_;
    apex6ParkingEnabled_ = other.apex6ParkingEnabled_;
    apex6Parked_ = other.apex6Parked_;
    lastParkedTriggerFrameAt_ = other.lastParkedTriggerFrameAt_;
    apex4Pacer_ = other.apex4Pacer_;
    asyncPolicy_ = other.asyncPolicy_;
    {
        std::scoped_lock statsLock(feedbackStatsMutex_, other.feedbackStatsMutex_);
        triggerWriteStats_ = other.triggerWriteStats_;
        rumbleWriteStats_ = other.rumbleWriteStats_;
    }
    return *this;
}

std::vector<HidDeviceInfo> Apex5Device::findCandidates(std::string& error) {
    auto all = platform::enumerateHidDevices(error);
    std::vector<HidDeviceInfo> candidates;

    std::copy_if(all.begin(), all.end(), std::back_inserter(candidates), [](const HidDeviceInfo& info) {
        const bool apex6Pro = apex6::isProduct(info.vendorId, info.productId) &&
                              info.usagePage == apex6::kUsagePage;
        const bool apex5 = info.vendorId == kVendorId &&
                           isControllerProduct(info.productId) &&
                           info.usagePage == kVendorUsagePage && !apex6Pro;
        return apex5 || apex6Pro || isApex4Candidate(info);
    });

    return candidates;
}

std::optional<Apex5Device> Apex5Device::open(const HidDeviceInfo& info, std::string& error) {
    TransportPtr transport(platform::createHidTransport(info, error));
    if (!transport || !transport->isOpen()) {
        return std::nullopt;
    }
    return Apex5Device(std::move(transport));
}

bool Apex5Device::isOpen() const noexcept {
    return transport_ && transport_->isOpen();
}

bool Apex5Device::reopen(const HidDeviceInfo& info, std::string& error) {
    stopAsyncWrites();
    TransportPtr transport(platform::createHidTransport(info, error));
    if (!transport || !transport->isOpen()) return false;
    const auto lock = acquireWriteLock();
    transport_ = std::move(transport);
    lastInfo_ = transport_->info();
    identity_.reset();
    identityUnanswered_ = false;
    lastVendorWriteAt_ = {};
    lastTriggerWriteAt_ = {};
    forgetApex6Park();
    apex4Pacer_ = Apex4WritePacer{configuredApex4RumbleSpacing().spacing};
    return true;
}

void Apex5Device::closeTransport() noexcept {
    stopAsyncWrites();
    const auto lock = acquireWriteLock();
    if (transport_) lastInfo_ = transport_->info();
    transport_.reset();
}

const HidDeviceInfo& Apex5Device::info() const {
    return transport_ ? transport_->info() : lastInfo_;
}

const std::optional<Apex5Identity>& Apex5Device::identity() const noexcept {
    return identity_;
}

bool Apex5Device::usesApex4Protocol() const noexcept {
    return isOpen() && isApex4Product(
        transport_->info().vendorId, transport_->info().productId);
}

bool Apex5Device::verifyIdentity(std::string& error,
                                const std::function<bool()>& shouldStop) {
    if (!isOpen()) {
        error = "APEX device is not open";
        return false;
    }
    identityUnanswered_ = false;
    if (identity_) {
        return true;
    }
    if (transport_->info().inputReportLength == 0) {
        error = "The candidate HID interface declares no input report for identity replies";
        return false;
    }

    const bool apex4 = usesApex4Protocol();
    const bool apex6Pro = usesApex6Protocol();
    const auto protocolInputSize = apex6Pro ? apex6::kReportSize
                                           : (apex4 ? std::size_t{32} : kReportSize);
    const auto bufferSize = std::max<std::size_t>(
        protocolInputSize, transport_->info().inputReportLength);
    std::vector<std::uint8_t> input(bufferSize, 0);

    // Discard a bounded amount of input queued before this exchange. Motion
    // reports can arrive continuously, so the bound prevents a live stream
    // from postponing the identity request forever.
    constexpr std::size_t kMaximumDrainReports = 128;
    for (std::size_t count = 0; count < kMaximumDrainReports; ++count) {
        std::size_t bytesRead = 0;
        std::string readError;
        const auto status = transport_->readInputReport(
            input, std::chrono::milliseconds(0), bytesRead, readError);
        if (status == platform::HidReadStatus::Timeout) {
            break;
        }
        if (status == platform::HidReadStatus::Error) {
            error = "Could not drain stale HID input before identity read: " + readError;
            return false;
        }
    }

    // V1 controllers can occasionally miss a successful command write while
    // streaming input, especially over the 2.4 GHz receiver. SDL retries this
    // read-only request up to 30 times; keep the same roughly three-second
    // retry window so a second process opening the dongle is reliable too.
    constexpr auto kApex4AttemptTimeout = std::chrono::milliseconds(100);
    constexpr auto kApex5AttemptTimeout = std::chrono::milliseconds(600);
    constexpr std::size_t kMaximumReplies = 4096;
    // During controller wake, another short-lived detector can consume the
    // first shared vendor-interface reply. Retry Apex 5 identity exchanges so
    // that this benign race does not abort a bridge session. Apex 6 uses a
    // different dedicated interface and retains its single exchange.
    const std::size_t maximumAttempts = apex6Pro ? 1 : 3;
    Apex4IdentityObservation apex4Observation;
    std::chrono::steady_clock::time_point lastApex4Request{
        std::chrono::steady_clock::duration(
            gLastUnansweredApex4IdentityRequest.load(std::memory_order_acquire))};
    for (std::size_t attempt = 0; attempt < maximumAttempts; ++attempt) {
        if (apex4 && lastApex4Request.time_since_epoch().count() != 0 &&
            !waitForApex4IdentitySlot(lastApex4Request + kApex4IdentityRequestSpacing,
                                      shouldStop)) {
            error = "Identity check cancelled by a stop request";
            return false;
        }
        if (shouldStop && shouldStop()) {
            error = "Identity check cancelled by a stop request";
            return false;
        }
        const bool requestWritten = apex4
            ? transport_->writeOutputReport(buildApex4IdentityRequest(), error)
            : (apex6Pro
                   ? transport_->writeOutputReport(apex6::buildGetInfo(), error)
                   : transport_->writeOutputReport(Apex5Identity::buildRequest(), error));
        if (!requestWritten) {
            error = "Could not send the read-only Flydigi identity request: " + error;
            if (!apex4 && !apex6Pro) error += "; " + std::string(kApex5UnresponsiveHint);
            return false;
        }
        if (apex4) lastApex4Request = std::chrono::steady_clock::now();

        const auto deadline = std::chrono::steady_clock::now() +
            (apex4 ? kApex4AttemptTimeout : kApex5AttemptTimeout);
        for (std::size_t count = 0; count < kMaximumReplies; ++count) {
            const auto now = std::chrono::steady_clock::now();
            if (now >= deadline) break;
            auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
            if (remaining.count() == 0) remaining = std::chrono::milliseconds(1);

            std::size_t bytesRead = 0;
            std::string readError;
            const auto status = transport_->readInputReport(
                input, remaining, bytesRead, readError);
            if (status == platform::HidReadStatus::Timeout) break;
            if (shouldStop && shouldStop()) {
                error = "Identity check cancelled by a stop request";
                return false;
            }
            if (status == platform::HidReadStatus::Error) {
                error = "Could not read the Flydigi identity reply: " + readError;
                return false;
            }

            const auto bytes = std::span<const std::uint8_t>(input.data(), bytesRead);
            if (apex4) apex4Observation.record(bytes);
            if (apex6Pro) {
                const auto info = apex6::parseDeviceInfo(bytes);
                if (info && !apex6::isProDeviceType(info->deviceType)) {
                    std::ostringstream message;
                    message << "Identity refused: valid command 0x01 reply received with unsupported "
                            << "APEX 6 DeviceType 0x" << std::hex << std::uppercase
                            << static_cast<unsigned>(info->deviceType)
                            << ", features 0x" << static_cast<unsigned>(info->features)
                            << "; only verified Apex 6 Pro variants 0x96/0x98/0x99 may receive haptic writes.";
                    error = message.str();
                    return false;
                }
            }
            const auto parsed = apex4
                ? Apex5Identity::parseApex4Reply(bytes)
                : (apex6Pro ? Apex5Identity::parseApex6Reply(bytes)
                            : Apex5Identity::parseReply(bytes));
            if (!parsed) continue;

            const bool expectedModel = apex4 ? parsed->isApex4()
                : (apex6Pro ? parsed->isApex6() : parsed->isApex5());
            const bool expectedCapabilities = apex6Pro
                ? parsed->supportsRealtimeHaptics()
                : parsed->supportsAdaptiveTriggers();
            if (!expectedModel || !expectedCapabilities) {
                error = "Identity refused: found " + parsed->describe() +
                        (apex6Pro
                             ? "; realtime haptics require an Apex 6 Pro with grip and trigger haptics."
                             : "; adaptive-trigger writes require an Apex 4 (k2) or Apex 5 (k5).");
                return false;
            }
            identity_ = *parsed;
            if (apex4) gLastUnansweredApex4IdentityRequest.store(0, std::memory_order_release);
            return true;
        }
    }

    identityUnanswered_ = true;
    if (apex4) {
        gLastUnansweredApex4IdentityRequest.store(
            lastApex4Request.time_since_epoch().count(), std::memory_order_release);
        error = "No valid command 0xEC Apex 4 identity reply arrived after 3 attempts spaced 1.5 s apart;" +
                apex4Observation.describe() +
                "; use USB/dongle DInput mode and close Flydigi Space Station before retrying";
    } else if (apex6Pro) {
        error = "No valid command 0x01 Apex 6 identity reply arrived within 600 ms; "
                "wake the controller and close Flydigi Space Station before retrying";
    } else {
        error = "No valid command 0x01 Apex 5 identity reply arrived after three attempts; " +
                std::string(kApex5UnresponsiveHint);
    }
    return false;
}

bool Apex5Device::mayWriteEffects(std::string& error) const {
    if (!identity_) {
        error = "Effect write refused: device identity was not verified";
        return false;
    }
    if (!identity_->supportsAdaptiveTriggers()) {
        error = "Effect write refused: " + identity_->describe() +
                " is not a verified Apex 4 or Apex 5";
        return false;
    }
    return true;
}

bool Apex5Device::mayControlProfiles(std::string& error) const {
    if (!isOpen()) {
        error = "APEX device is not open";
        return false;
    }
    if (!identity_) {
        error = "Profile command refused: device identity was not verified";
        return false;
    }
    if (!identity_->isApex5()) {
        error = "Profile command refused: this diagnostic currently supports only "
                "a verified Apex 5";
        return false;
    }
    return true;
}

bool Apex5Device::mayControlProfileSlots(std::string& error) const {
    if (!isOpen()) {
        error = "APEX device is not open";
        return false;
    }
    if (!identity_) {
        error = "Profile command refused: device identity was not verified";
        return false;
    }
    if (!identity_->supportsProfileSlots()) {
        error = "Profile command refused: this diagnostic currently supports only "
                "a verified Apex 5 or Apex 6 Pro";
        return false;
    }
    return true;
}

std::unique_lock<std::recursive_mutex> Apex5Device::acquireWriteLock() const noexcept {
    return writeMutex_ ? std::unique_lock(*writeMutex_) : std::unique_lock<std::recursive_mutex>();
}

bool Apex5Device::mayWriteApex6Haptics(std::string& error) const {
    if (!isOpen()) {
        error = "APEX device is not open";
        return false;
    }
    if (!identity_) {
        error = "Apex 6 haptic write refused: device identity was not verified";
        return false;
    }
    if (!identity_->supportsRealtimeHaptics()) {
        error = "Apex 6 haptic write refused: " + identity_->describe() +
                " does not advertise grip and trigger haptics";
        return false;
    }
    return true;
}

bool Apex5Device::usesApex6Protocol() const noexcept {
    return isOpen() && apex6::isProduct(
        transport_->info().vendorId, transport_->info().productId);
}

bool Apex5Device::writeSpacedOutputReport(
    std::span<const std::uint8_t> report, Apex4WriteKind kind, std::string& error) {
    const auto lock = acquireWriteLock();
    const auto readyAt = apex4Pacer_.earliest(kind);
    const auto now = std::chrono::steady_clock::now();
    if (now < readyAt) std::this_thread::sleep_for(readyAt - now);
    const bool ok = transport_->writeOutputReport(report, error);
    lastVendorWriteAt_ = std::chrono::steady_clock::now();
    apex4Pacer_.record(kind, lastVendorWriteAt_);
    return ok;
}

void Apex5Device::waitForAsyncWriteSpacing() const {
    if (usesApex4Protocol() || !asyncWritesRunning_.load(std::memory_order_acquire) ||
        lastVendorWriteAt_.time_since_epoch().count() == 0) {
        return;
    }
    const auto since = std::chrono::steady_clock::now() - lastVendorWriteAt_;
    if (since < asyncPolicy_.spacing) {
        std::this_thread::sleep_for(asyncPolicy_.spacing - since);
    }
}

void Apex5Device::pauseForApex6ProfileSpacing() const {
    constexpr auto kMinimumSpacing = std::chrono::milliseconds(200);
    if (lastApex6ProfileExchangeAt_.time_since_epoch().count() == 0) return;
    const auto since = std::chrono::steady_clock::now() - lastApex6ProfileExchangeAt_;
    if (since < kMinimumSpacing) {
        std::this_thread::sleep_for(kMinimumSpacing - since);
    }
}

void Apex5Device::recordVendorWrite() noexcept {
    if (!usesApex4Protocol()) lastVendorWriteAt_ = std::chrono::steady_clock::now();
}

bool Apex5Device::writeFeedbackReport(
    std::span<const std::uint8_t> report, bool trigger, std::string& error) {
    constexpr auto kSlowFeedbackWrite = std::chrono::milliseconds(20);
    const auto startedAt = std::chrono::steady_clock::now();
    const bool ok = transport_->writeOutputReport(report, error);
    const auto finishedAt = std::chrono::steady_clock::now();
    lastVendorWriteAt_ = finishedAt;
    (trigger ? lastTriggerWriteAt_ : lastRumbleWriteAt_) = finishedAt;
    const auto duration = finishedAt - startedAt;
    std::lock_guard statsLock(feedbackStatsMutex_);
    auto& stats = trigger ? triggerWriteStats_ : rumbleWriteStats_;
    ++stats.writes;
    if (duration >= kSlowFeedbackWrite) ++stats.slowWrites;
    stats.maximumWriteUs = (std::max)(stats.maximumWriteUs, static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(duration).count()));
    return ok;
}

bool Apex5Device::setTrigger(const TriggerEffect& effect, std::string& error) {
    if (!isOpen()) {
        error = "APEX device is not open";
        return false;
    }
    if (!mayWriteEffects(error)) {
        return false;
    }
    const auto lock = acquireWriteLock();
    if (identity_->isApex4()) {
        return writeSpacedOutputReport(buildApex4ForceTrigger(effect), Apex4WriteKind::Trigger,
                                       error);
    }
    const auto report = buildForceTrigger(effect, true);
    return writeFeedbackReport(report, true, error);
}

bool Apex5Device::setTriggerRaw(const ForceTriggerCommand& command, std::string& error) {
    if (!isOpen()) {
        error = "APEX device is not open";
        return false;
    }
    if (!mayWriteEffects(error)) {
        return false;
    }
    const auto lock = acquireWriteLock();
    return identity_->isApex4()
        ? writeSpacedOutputReport(buildApex4ForceTriggerRaw(command), Apex4WriteKind::Trigger,
                                  error)
        : writeFeedbackReport(buildForceTriggerRaw(command, true), true, error);
}

bool Apex5Device::clearTrigger(TriggerSide side, std::string& error) {
    if (!isOpen()) {
        error = "APEX device is not open";
        return false;
    }
    if (!mayWriteEffects(error)) {
        return false;
    }
    const auto lock = acquireWriteLock();
    return identity_->isApex4()
        ? writeSpacedOutputReport(buildApex4Normal(side), Apex4WriteKind::Trigger, error)
        : writeFeedbackReport(buildNormal(side), true, error);
}

bool Apex5Device::clearAll(std::string& error) {
    if (!mayWriteEffects(error)) {
        return false;
    }
    const auto lock = acquireWriteLock();
    std::string leftError;
    std::string rightError;
    const bool leftOk = clearTrigger(TriggerSide::Left, leftError);
    const bool rightOk = clearTrigger(TriggerSide::Right, rightError);

    if (!leftOk || !rightOk) {
        error = "Failed to clear triggers:";
        if (!leftOk) {
            error += " LT=" + leftError;
        }
        if (!rightOk) {
            error += " RT=" + rightError;
        }
        return false;
    }
    return true;
}

bool Apex5Device::setRumble(std::uint8_t lowFrequencyMotor,
                            std::uint8_t highFrequencyMotor,
                            std::string& error) {
    if (!isOpen()) {
        error = "APEX device is not open";
        return false;
    }
    if (!mayWriteEffects(error)) {
        return false;
    }
    const auto lock = acquireWriteLock();
    return identity_->isApex4()
        ? writeSpacedOutputReport(
              buildApex4Rumble(lowFrequencyMotor, highFrequencyMotor),
              Apex4WriteKind::Rumble, error)
        : writeFeedbackReport(
              buildRumble(lowFrequencyMotor, highFrequencyMotor), false, error);
}

bool Apex5Device::stopRumble(std::string& error) {
    return setRumble(0, 0, error);
}

bool Apex5Device::enableApex6Haptics(std::string& error, bool realtimeGrips,
                                     apex6::TriggerRoute triggerSide) {
    if (!mayWriteApex6Haptics(error)) return false;
    const auto lock = acquireWriteLock();
    forgetApex6Park();
    bool wroteAny = false;
    auto enableReports = std::vector<apex6::Report>{};
    const auto base = apex6::buildMotorEnable(realtimeGrips);
    if (triggerSide == apex6::TriggerRoute::Left || triggerSide == apex6::TriggerRoute::Right) {
        const auto side = apex6::buildTriggerSideEnable(triggerSide);
        enableReports = {side[0], side[1], base[1]};
    } else {
        enableReports = {base[0], base[1]};
    }
    for (const auto& report : enableReports) {
        if (!transport_->writeOutputReport(report, error)) {
            if (wroteAny) {
                std::string ignored;
                for (const auto& disable : apex6::buildMotorDisable()) {
                    (void)transport_->writeOutputReport(disable, ignored);
                }
            }
            return false;
        }
        wroteAny = true;
    }
    return true;
}

bool Apex5Device::setApex6TriggerSide(apex6::TriggerRoute side, std::string& error) {
    if (!mayWriteApex6Haptics(error)) return false;
    const auto lock = acquireWriteLock();
    forgetApex6Park();
    if (side == apex6::TriggerRoute::Left || side == apex6::TriggerRoute::Right) {
        for (const auto& report : apex6::buildTriggerSideEnable(side)) {
            if (!transport_->writeOutputReport(report, error)) return false;
        }
        return true;
    }
    return transport_->writeOutputReport(apex6::buildMotorEnable(true)[0], error);
}

bool Apex5Device::writeApex6TriggerEnable(apex6::TriggerRoute side, bool enable,
                                          std::string& error) {
    if (!mayWriteApex6Haptics(error)) return false;
    if (side == apex6::TriggerRoute::Mute) {
        error = "APEX 6 trigger enable needs a side";
        return false;
    }
    const auto lock = acquireWriteLock();
    forgetApex6Park();
    return transport_->writeOutputReport(
        enable ? apex6::buildTriggerEnable(side) : apex6::buildTriggerDisable(side), error);
}

bool Apex5Device::writeApex6TriggerFirmwareEffect(apex6::TriggerRoute side,
                                                  const apex6::TriggerFirmwareEffect& effect,
                                                  std::string& error) {
    if (!mayWriteApex6Haptics(error)) return false;
    const auto report = apex6::buildTriggerFirmwareEffect(side, effect);
    if (!report) {
        error = "APEX 6 firmware trigger effect needs one side";
        return false;
    }
    const auto lock = acquireWriteLock();
    forgetApex6Park();
    return transport_->writeOutputReport(*report, error);
}

bool Apex5Device::writeApex6Haptics(const apex6::MotorBlock& block,
                                    apex6::TriggerRoute route,
                                    bool enableTrigger,
                                    bool enableGrips,
                                    std::string& error,
                                    bool interpolate) {
    if (!mayWriteApex6Haptics(error)) return false;
    const auto lock = acquireWriteLock();
    if (apex6ParkingAllowed() && !syncApex6Park(route, enableTrigger, error)) return false;
    return transport_->writeOutputReport(
        apex6::buildRealtimeMotor(
            block, route, enableTrigger, enableGrips, enableGrips, interpolate),
        error);
}

bool Apex5Device::disableApex6Haptics(std::string& error) {
    if (!mayWriteApex6Haptics(error)) return false;
    const auto lock = acquireWriteLock();
    apex6::MotorBlock neutral{};
    bool ok = true;
    std::string firstError;
    for (unsigned count = 0; count < 3; ++count) {
        std::string writeError;
        if (!transport_->writeOutputReport(
                apex6::buildRealtimeMotor(
                    neutral, apex6::TriggerRoute::Mute, false, true, true),
                writeError)) {
            ok = false;
            if (firstError.empty()) firstError = std::move(writeError);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
    for (const auto& report : apex6::buildMotorDisable()) {
        std::string writeError;
        if (!transport_->writeOutputReport(report, writeError)) {
            ok = false;
            if (firstError.empty()) firstError = std::move(writeError);
        }
    }
    forgetApex6Park();
    if (!ok) error = std::move(firstError);
    return ok;
}

void Apex5Device::setApex6ParkingEnabled(bool enabled) noexcept {
    const auto lock = acquireWriteLock();
    apex6ParkingEnabled_ = enabled;
    if (!enabled) forgetApex6Park();
}

apex6::ParkedTrigger Apex5Device::apex6ParkedTrigger() const noexcept {
    return apex6Parked_;
}

bool Apex5Device::apex6ParkingAllowed() const noexcept {
    return apex6ParkingEnabled_ && identity_ &&
           identity_->apex6Firmware().main >= apex6::kFirmwareReenablesTriggers;
}

void Apex5Device::forgetApex6Park() noexcept {
    const bool wasParked = apex6Parked_ != apex6::ParkedTrigger::None;
    apex6Parked_ = apex6::ParkedTrigger::None;
    apex6::setParkedTrigger(apex6::ParkedTrigger::None);
    if (wasParked) platform::publishApex6TriggerPark(false);
}

bool Apex5Device::syncApex6Park(apex6::TriggerRoute route, bool enableTrigger, std::string& error) {
    constexpr auto kParkReleaseDelay = std::chrono::milliseconds(400);
    const auto now = std::chrono::steady_clock::now();
    if (enableTrigger) {
        lastParkedTriggerFrameAt_ = now;
        if (!apex6::vendorTriggersLive(now)) return releaseApex6Park(error);
        if (route != apex6::TriggerRoute::Left && route != apex6::TriggerRoute::Right) return true;
        const auto parkedRoute = route == apex6::TriggerRoute::Left ? apex6::TriggerRoute::Right
                                                                    : apex6::TriggerRoute::Left;
        const auto wanted = parkedRoute == apex6::TriggerRoute::Left ? apex6::ParkedTrigger::Left
                                                                     : apex6::ParkedTrigger::Right;
        if (apex6Parked_ == wanted) return true;
        apex6Parked_ = wanted;
        apex6::setParkedTrigger(wanted);
        platform::publishApex6TriggerPark(true);
        return transport_->writeOutputReport(apex6::buildTriggerPark(parkedRoute), error);
    }
    if (now - lastParkedTriggerFrameAt_ < kParkReleaseDelay) return true;
    return releaseApex6Park(error);
}

bool Apex5Device::releaseApex6Park(std::string& error) {
    if (apex6Parked_ == apex6::ParkedTrigger::None) return true;
    const auto parkedRoute = apex6Parked_ == apex6::ParkedTrigger::Left ? apex6::TriggerRoute::Left
                                                                        : apex6::TriggerRoute::Right;
    forgetApex6Park();
    return transport_->writeOutputReport(apex6::buildTriggerDisable(parkedRoute), error);
}

bool Apex5Device::readProfileStatus(ProfileStatus& status, std::string& error) {
    if (!mayControlProfileSlots(error)) return false;
    if (identity_->isApex6()) {
        const auto lock = acquireWriteLock();
        pauseForApex6ProfileSpacing();
        const auto reply = exchangeCommand(
            *transport_, apex6::buildProfileStatusRequest(),
            apex6::kCmdProfileStatus, error, apex6::isValidFrame);
        lastApex6ProfileExchangeAt_ = std::chrono::steady_clock::now();
        if (!reply) return false;
        const auto parsed = apex6::parseProfileState(*reply, apex6::kCmdProfileStatus);
        if (!parsed) {
            error = "The Apex 6 Pro returned a malformed or unknown profile status";
            return false;
        }
        const bool switchBank = parsed->rawSlot >= kProfileSlotCount;
        status = ProfileStatus{
            parsed->rawSlot,
            static_cast<std::uint8_t>(
                switchBank ? parsed->rawSlot - kProfileSlotCount : parsed->rawSlot),
            switchBank,
            ProfileChecksums{parsed->slotChecksums, parsed->globalChecksum},
        };
        return true;
    }
    const auto reply = exchangeCommand(
        *transport_, buildProfileStatusRequest(), kCmdProfileStatus, error);
    if (!reply) return false;
    const auto parsed = parseProfileStatus(*reply);
    if (!parsed) {
        error = "The Apex 5 returned a malformed or unknown profile status";
        return false;
    }
    status = *parsed;
    return true;
}

bool Apex5Device::applyProfile(std::uint8_t slot, std::string& error) {
    if (!mayControlProfileSlots(error)) return false;
    if (identity_->isApex6()) {
        const auto apex6Request = apex6::buildApplyProfile(slot);
        if (!apex6Request) {
            error = "Profile slot must be in the range 1..4";
            return false;
        }
        const auto lock = acquireWriteLock();
        pauseForApex6ProfileSpacing();
        const auto reply = exchangeCommand(
            *transport_, *apex6Request, apex6::kCmdApplyProfile, error,
            apex6::isValidFrame);
        lastApex6ProfileExchangeAt_ = std::chrono::steady_clock::now();
        if (!reply) return false;
        const auto parsed = apex6::parseProfileState(*reply, apex6::kCmdApplyProfile);
        if (!parsed) {
            error = "The Apex 6 Pro returned an error or malformed reply to the profile command";
            return false;
        }
        if (parsed->rawSlot != slot) {
            error = "The Apex 6 Pro acknowledged the profile command but reported raw slot " +
                    std::to_string(parsed->rawSlot);
            return false;
        }
        return true;
    }
    const auto request = buildApplyProfile(slot);
    if (!request) {
        error = "Profile slot must be in the range 1..4";
        return false;
    }
    return exchangeCommand(
        *transport_, *request, kCmdApplyProfile, error).has_value();
}

bool Apex5Device::readInputTransportStatus(InputTransportStatus& status,
                                           std::string& error) {
    if (!mayControlProfiles(error)) return false;
    const auto lock = acquireWriteLock();
    const auto reply = exchangeCommand(
        *transport_, buildInputTransportStatusRequest(),
        kCmdReadInputTransport, error);
    if (!reply) return false;
    const auto parsed = parseInputTransportStatus(*reply);
    if (!parsed) {
        error = "The Apex 5 returned a malformed input-transport status";
        return false;
    }
    status = *parsed;
    return true;
}

bool Apex5Device::setInputTransport(bool controllerData, bool rawData,
                                    std::string& error) {
    if (!mayControlProfiles(error)) return false;
    // Runtime recovery shares this transport with feedback writes. Keep the
    // request, ACK and readback atomic with respect to that callback.
    const auto lock = acquireWriteLock();
    if (!exchangeCommand(
            *transport_, buildSetInputTransport(controllerData, rawData),
            kCmdSetInputTransport, error)) {
        return false;
    }

    InputTransportStatus effective{};
    if (!readInputTransportStatus(effective, error)) return false;
    if (effective.controllerData != controllerData ||
        effective.rawData != rawData) {
        error = "The Apex 5 did not retain the requested physical-input routing "
                "(requested controller_data=" + std::to_string(controllerData ? 1 : 0) +
                ", raw_data=" + std::to_string(rawData ? 1 : 0) +
                "; controller reported " + describeInputTransport(effective) + ")";
        return false;
    }
    return true;
}

namespace {

std::optional<std::vector<std::uint8_t>> exchangeApex6Command(
    platform::HidTransport& transport,
    const apex6::Report& request,
    std::uint8_t command,
    std::string& error) {
    std::vector<std::uint8_t> input(
        std::max<std::size_t>(apex6::kReportSize, transport.info().inputReportLength), 0);

    constexpr std::size_t kMaximumDrainReports = 128;
    for (std::size_t count = 0; count < kMaximumDrainReports; ++count) {
        std::size_t bytesRead = 0;
        std::string readError;
        const auto status = transport.readInputReport(
            input, std::chrono::milliseconds(0), bytesRead, readError);
        if (status == platform::HidReadStatus::Timeout) break;
        if (status == platform::HidReadStatus::Error) {
            error = "Could not drain stale HID input before Apex 6 command: " + readError;
            return std::nullopt;
        }
    }

    std::string writeError;
    if (!transport.writeOutputReport(request, writeError)) {
        std::ostringstream text;
        text << "Could not send Apex 6 command 0x" << std::hex << std::uppercase
             << static_cast<unsigned int>(command) << ": " << writeError;
        error = text.str();
        return std::nullopt;
    }

    constexpr auto kReplyTimeout = std::chrono::milliseconds(750);
    constexpr std::size_t kMaximumReplies = 4096;
    const auto deadline = std::chrono::steady_clock::now() + kReplyTimeout;
    for (std::size_t count = 0; count < kMaximumReplies; ++count) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) break;
        auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - now);
        if (remaining.count() == 0) remaining = std::chrono::milliseconds(1);

        std::size_t bytesRead = 0;
        std::string readError;
        const auto status = transport.readInputReport(
            input, remaining, bytesRead, readError);
        if (status == platform::HidReadStatus::Timeout) break;
        if (status == platform::HidReadStatus::Error) {
            error = "Could not read the Apex 6 command reply: " + readError;
            return std::nullopt;
        }
        const auto bytes = std::span<const std::uint8_t>(input.data(), bytesRead);
        if (apex6::isValidFrame(bytes, command)) {
            return std::vector<std::uint8_t>(bytes.begin(), bytes.end());
        }
    }

    std::ostringstream text;
    text << "No Apex 6 command 0x" << std::hex << std::uppercase
         << static_cast<unsigned int>(command)
         << " reply arrived within 750 ms; wake the controller and close "
            "Flydigi Space Station before retrying";
    error = text.str();
    return std::nullopt;
}

} // namespace

bool Apex5Device::readApex6TransportStatus(apex6::TransportStatus& status,
                                           std::string& error) {
    if (!isOpen()) {
        error = "APEX device is not open";
        return false;
    }
    if (!identity_ || !identity_->isApex6()) {
        error = "Transport status is supported on a verified Apex 6 only";
        return false;
    }
    const auto lock = acquireWriteLock();
    const auto reply = exchangeApex6Command(
        *transport_, apex6::buildReadTransport(), apex6::kCmdReadTransport, error);
    if (!reply) return false;
    const auto parsed = apex6::parseTransportStatus(*reply);
    if (!parsed) {
        error = "The Apex 6 returned a malformed transport status";
        return false;
    }
    status = *parsed;
    return true;
}

bool Apex5Device::setApex6RawDataRouting(bool enable, std::string& error) {
    if (!isOpen()) {
        error = "APEX device is not open";
        return false;
    }
    if (!identity_ || !identity_->isApex6()) {
        error = "Raw motion routing is supported on a verified Apex 6 only";
        return false;
    }
    if (!apex6::hasImu(identity_->features())) {
        error = "This Apex 6 does not advertise an IMU (GetInfo capability bit 0 is clear)";
        return false;
    }
    const auto lock = acquireWriteLock();
    waitForAsyncWriteSpacing();
    const bool written = transport_->writeOutputReport(
        apex6::buildSetRawDataRouting(enable), error);
    recordVendorWrite();
    return written;
}

bool Apex5Device::apex6OperatorStreamActive(std::chrono::milliseconds window,
                                            std::string& error) {
    if (!isOpen()) {
        error = "APEX device is not open";
        return false;
    }
    std::vector<std::uint8_t> input(
        std::max<std::size_t>(apex6::kReportSize, transport_->info().inputReportLength), 0);
    const auto deadline = std::chrono::steady_clock::now() + window;
    for (std::size_t count = 0; count < 4096; ++count) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) return false;
        auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - now);
        if (remaining.count() == 0) remaining = std::chrono::milliseconds(1);
        std::size_t bytesRead = 0;
        std::string readError;
        const auto status = transport_->readInputReport(
            input, remaining, bytesRead, readError);
        if (status == platform::HidReadStatus::Timeout) return false;
        if (status == platform::HidReadStatus::Error) {
            error = "Could not read the Apex 6 operator stream: " + readError;
            return false;
        }
        apex6::RawMotion motion{};
        if (apex6::parseOperatorReport(
                std::span<const std::uint8_t>(input.data(), bytesRead), motion) ==
            apex6::OperatorParse::Motion) {
            return true;
        }
    }
    return false;
}

platform::HidReadStatus Apex5Device::readRawInputReport(
    std::span<std::uint8_t> report,
    std::chrono::milliseconds timeout,
    std::size_t& bytesRead,
    std::string& error) {
    bytesRead = 0;
    if (!isOpen()) {
        error = "APEX device is not open";
        return platform::HidReadStatus::Error;
    }
    return transport_->readInputReport(report, timeout, bytesRead, error);
}

bool Apex5Device::readRgbConfig(
    std::uint8_t slot,
    std::array<std::uint8_t, kRgbConfigSize>& outConfig,
    std::string& error) {
    if (!isOpen()) {
        error = "APEX device is not open";
        return false;
    }
    if (!mayControlProfiles(error)) {
        return false;
    }

    const auto lock = acquireWriteLock();
    const auto bufferSize = std::max<std::size_t>(
        kReportSize, transport_->info().inputReportLength);
    std::vector<std::uint8_t> input(bufferSize, 0);

    constexpr std::size_t kMaximumDrainReports = 64;
    for (std::size_t count = 0; count < kMaximumDrainReports; ++count) {
        std::size_t bytesRead = 0;
        std::string drainError;
        const auto status = transport_->readInputReport(
            input, std::chrono::milliseconds(0), bytesRead, drainError);
        if (status == platform::HidReadStatus::Timeout) break;
        if (status == platform::HidReadStatus::Error) {
            error = "Could not drain stale input before reading RGB: " + drainError;
            return false;
        }
    }

    waitForAsyncWriteSpacing();
    const bool requested = transport_->writeOutputReport(
        buildReadRgbConfig(slot, kRgbPacketSize), error);
    recordVendorWrite();
    if (!requested) return false;

    std::size_t packetsReceived = 0;
    std::vector<bool> received(kRgbPacketCount, false);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);

    while (packetsReceived < kRgbPacketCount) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) break;
        auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
        if (remaining.count() <= 0) remaining = std::chrono::milliseconds(1);

        std::size_t bytesRead = 0;
        std::string readErr;
        const auto status = transport_->readInputReport(input, remaining, bytesRead, readErr);
        if (status == platform::HidReadStatus::Timeout) break;
        if (status == platform::HidReadStatus::Error) {
            error = "Error reading RGB config packet: " + readErr;
            return false;
        }

        const auto bytes = std::span<const std::uint8_t>(input.data(), bytesRead);
        std::size_t headerOffset = 0;
        bool foundHeader = false;
        for (std::size_t i = 0; i + 3 < bytes.size(); ++i) {
            if (bytes[i] == kMagic0 && bytes[i + 1] == kMagic1 && bytes[i + 2] == kCmdReadRgbConfig) {
                headerOffset = i;
                foundHeader = true;
                break;
            }
        }
        if (!foundHeader || headerOffset + 6 + kRgbPacketSize > bytes.size()) continue;

        const auto packIndex = bytes[headerOffset + 4];
        if (packIndex < kRgbPacketCount && !received[packIndex]) {
            received[packIndex] = true;
            ++packetsReceived;
            const auto destOffset = static_cast<std::size_t>(packIndex) * kRgbPacketSize;
            std::copy_n(bytes.begin() + headerOffset + 6, kRgbPacketSize, outConfig.begin() + destOffset);
        }
    }

    if (packetsReceived < kRgbPacketCount) {
        error = "Timed out waiting for RGB config packets (received " +
                std::to_string(packetsReceived) + "/" + std::to_string(kRgbPacketCount) + ")";
        return false;
    }
    return true;
}

bool Apex5Device::writeRgbConfig(
    std::uint8_t slot,
    std::span<const std::uint8_t> payload,
    std::string& error) {
    return writeRgbConfigRange(slot, 0, kRgbPacketCount, payload, error);
}

bool Apex5Device::writeRgbConfigRange(
    std::uint8_t slot,
    std::uint8_t firstPacket,
    std::uint8_t packetCount,
    std::span<const std::uint8_t> payload,
    std::string& error) {
    if (!isOpen()) {
        error = "APEX device is not open";
        return false;
    }
    if (!mayWriteEffects(error)) {
        return false;
    }
    if (payload.size() < kRgbConfigSize) {
        error = "RGB payload too small";
        return false;
    }
    const auto endPacket = static_cast<std::size_t>(firstPacket) + packetCount;
    if (packetCount == 0 || firstPacket >= kRgbPacketCount ||
        endPacket > kRgbPacketCount) {
        error = "RGB packet range is invalid";
        return false;
    }

    const auto lock = acquireWriteLock();
    waitForAsyncWriteSpacing();
    const auto startReport = buildWriteRgbStart(
        slot, firstPacket, packetCount, kRgbPacketSize);
    bool ok = exchangeCommand(*transport_, startReport, kCmdWriteRgbStart, error).has_value();
    for (std::size_t packet = firstPacket; ok && packet < endPacket; ++packet) {
        const auto packIndex = static_cast<std::uint8_t>(packet - firstPacket);
        const auto offset = packet * kRgbPacketSize;
        const auto chunk = std::span<const std::uint8_t>(payload.data() + offset, kRgbPacketSize);
        const auto packReport = buildWriteRgbPack(packIndex, chunk);
        ok = exchangeCommand(*transport_, packReport, kCmdWriteRgbPack, error).has_value();
    }
    recordVendorWrite();
    return ok;
}

bool Apex5Device::requestBatteryRefresh(std::string& error) {
    if (!isOpen()) {
        error = "APEX device is not open";
        return false;
    }
    if (!identity_ || !identity_->isApex5()) {
        error = "Battery refresh is supported on a verified Apex 5 only";
        return false;
    }
    const auto lock = acquireWriteLock();
    waitForAsyncWriteSpacing();
    const bool ok = transport_->writeOutputReport(Apex5Identity::buildRequest(), error);
    recordVendorWrite();
    return ok;
}

bool Apex5Device::requestApex6Info(std::string& error) {
    if (!isOpen()) {
        error = "APEX device is not open";
        return false;
    }
    if (!identity_ || !identity_->isApex6()) {
        error = "Identity refresh is supported on a verified Apex 6 only";
        return false;
    }
    const auto lock = acquireWriteLock();
    waitForAsyncWriteSpacing();
    const bool written = transport_->writeOutputReport(apex6::buildGetInfo(), error);
    recordVendorWrite();
    return written;
}

Apex6InfoPoll Apex5Device::pollApex6Info(std::size_t maximumReads,
                                         std::optional<Apex5Identity>& reading,
                                         std::string& error) {
    reading.reset();
    if (!isOpen()) {
        error = "APEX device is not open";
        return Apex6InfoPoll::Failed;
    }
    if (!identity_ || !identity_->isApex6()) {
        error = "Identity refresh is supported on a verified Apex 6 only";
        return Apex6InfoPoll::Failed;
    }
    std::vector<std::uint8_t> input(
        std::max<std::size_t>(apex6::kReportSize, transport_->info().inputReportLength), 0);
    constexpr std::size_t kMaximumStreamReports = 512;
    std::size_t streamReports = 0;
    for (std::size_t count = 0; count < maximumReads; ++count) {
        std::size_t bytesRead = 0;
        std::string readError;
        const auto status = transport_->readInputReport(
            input, std::chrono::milliseconds(0), bytesRead, readError);
        if (status == platform::HidReadStatus::Timeout) return Apex6InfoPoll::Pending;
        if (status == platform::HidReadStatus::Error) {
            error = "Could not read the Apex 6 identity refresh: " + readError;
            return Apex6InfoPoll::Failed;
        }
        apex6::RawMotion streamMotion{};
        if (apex6::parseOperatorReport(
                std::span<const std::uint8_t>(input.data(), bytesRead), streamMotion) !=
                apex6::OperatorParse::NotOperatorFrame &&
            streamReports++ < kMaximumStreamReports) {
            --count;
            continue;
        }
        const auto parsed = Apex5Identity::parseApex6Reply(
            std::span<const std::uint8_t>(input.data(), bytesRead));
        if (!parsed || parsed->deviceType() != identity_->deviceType()) continue;
        reading = *parsed;
        return Apex6InfoPoll::Reply;
    }
    return Apex6InfoPoll::Pending;
}

std::optional<AsyncWritePolicy> Apex5Device::asyncWritePolicy() const noexcept {
    if (!identity_) return std::nullopt;
    if (identity_->isApex4()) {
        return AsyncWritePolicy{(std::min)(apex4Pacer_.rumbleSpacing(), kApex4TriggerWriteSpacing),
                                std::chrono::milliseconds(0), true};
    }
    if (identity_->isApex5()) {
        return AsyncWritePolicy{std::chrono::milliseconds(10), std::chrono::milliseconds(30), false,
                                kApex5RumbleWriteSpacing};
    }
    return std::nullopt;
}

bool Apex5Device::asyncWritesRunning() const noexcept {
    return asyncWritesRunning_.load(std::memory_order_acquire);
}

FeedbackWriteStats Apex5Device::triggerWriteStats() const noexcept {
    std::lock_guard lock(feedbackStatsMutex_);
    return triggerWriteStats_;
}

FeedbackWriteStats Apex5Device::rumbleWriteStats() const noexcept {
    std::lock_guard lock(feedbackStatsMutex_);
    return rumbleWriteStats_;
}

bool Apex5Device::startAsyncWrites(std::string& error) {
    const auto policy = asyncWritePolicy();
    if (writer_.joinable() || (identity_ && !policy)) return true;
    if (!isOpen() || !mayWriteEffects(error)) return false;
    asyncPolicy_ = *policy;
    {
        std::lock_guard lock(queueMutex_);
        writerStopping_ = false;
        pendingLeftTrigger_.reset();
        pendingRightTrigger_.reset();
        pendingRumble_.reset();
        latestRumble_ = {};
        sentRumble_ = {};
        nextSlot_ = 0;
    }
    asyncWriteFailed_.store(false, std::memory_order_relaxed);
    asyncWriteRetries_.store(0, std::memory_order_relaxed);
    {
        std::lock_guard lock(asyncStatsMutex_);
        asyncStats_ = {};
    }
    writer_ = std::thread([this] { writerLoop(); });
    asyncWritesRunning_.store(true, std::memory_order_release);
    return true;
}

void Apex5Device::stopAsyncWrites() noexcept {
    if (!writer_.joinable()) return;
    asyncWritesRunning_.store(false, std::memory_order_release);
    {
        std::lock_guard lock(queueMutex_);
        writerStopping_ = true;
    }
    queueSignal_.notify_all();
    writer_.join();
}

bool Apex5Device::queueTriggerRaw(const ForceTriggerCommand& command,
                                  std::string& error) {
    if (!asyncWritesRunning_.load(std::memory_order_acquire)) {
        return setTriggerRaw(command, error);
    }
    {
        std::lock_guard lock(queueMutex_);
        auto& pending = command.side == TriggerSide::Left ? pendingLeftTrigger_
                                                         : pendingRightTrigger_;
        if (pending) {
            std::lock_guard statsLock(asyncStatsMutex_);
            ++asyncStats_.coalesced;
        }
        pending = command;
        pendingAt_[command.side == TriggerSide::Left ? 0 : 1] =
            std::chrono::steady_clock::now();
    }
    queueSignal_.notify_one();
    return true;
}

bool Apex5Device::queueRumble(std::uint8_t lowFrequencyMotor,
                              std::uint8_t highFrequencyMotor,
                              std::string& error) {
    if (!asyncWritesRunning_.load(std::memory_order_acquire)) {
        return setRumble(lowFrequencyMotor, highFrequencyMotor, error);
    }
    {
        std::lock_guard lock(queueMutex_);
        if (pendingRumble_) {
            std::lock_guard statsLock(asyncStatsMutex_);
            ++asyncStats_.coalesced;
        }
        pendingAt_[2] = std::chrono::steady_clock::now();
        if (!pendingRumble_) rumblePendingSince_ = pendingAt_[2];
        const std::pair next{lowFrequencyMotor, highFrequencyMotor};
        const auto keepPeak = [](std::uint8_t held, std::uint8_t latest, std::uint8_t sent) {
            return held > latest && held > sent ? held : latest;
        };
        pendingRumble_ = pendingRumble_ && asyncPolicy_.rumbleSpacing.count() > 0
            ? std::pair{keepPeak(pendingRumble_->first, next.first, sentRumble_.first),
                        keepPeak(pendingRumble_->second, next.second, sentRumble_.second)}
            : next;
        latestRumble_ = next;
    }
    queueSignal_.notify_one();
    return true;
}

std::uint64_t Apex5Device::asyncWriteRetries() const noexcept {
    return asyncWriteRetries_.load(std::memory_order_relaxed);
}

AsyncWriteStats Apex5Device::asyncWriteStats() const noexcept {
    std::lock_guard lock(asyncStatsMutex_);
    return asyncStats_;
}

bool Apex5Device::takeAsyncWriteError(std::string& error) {
    if (!asyncWriteFailed_.exchange(false, std::memory_order_acq_rel)) return false;
    std::lock_guard lock(asyncErrorMutex_);
    error = asyncError_;
    return true;
}

void Apex5Device::writerLoop() {
    constexpr unsigned kMaximumConsecutiveFailures = 10;
    unsigned consecutiveFailures = 0;
    for (;;) {
        {
            std::unique_lock lock(queueMutex_);
            queueSignal_.wait(lock, [this] {
                return writerStopping_ || pendingLeftTrigger_ ||
                       pendingRightTrigger_ || pendingRumble_;
            });
            if (writerStopping_) return;
        }

        // Coalesce updates that arrive while the receiver's pacing window is
        // open, then choose the newest value rather than an obsolete one.
        // Also serialize the pacing check with synchronous vendor commands.
        auto writeLock = acquireWriteLock();
        if (lastVendorWriteAt_.time_since_epoch().count() != 0) {
            const auto since = std::chrono::steady_clock::now() - lastVendorWriteAt_;
            if (since < asyncPolicy_.spacing) {
                std::this_thread::sleep_for(asyncPolicy_.spacing - since);
            }
        }

        std::optional<ForceTriggerCommand> trigger;
        std::optional<std::pair<std::uint8_t, std::uint8_t>> rumble;
        auto queuedAt = std::chrono::steady_clock::time_point{};
        auto rumbleHeldUntil = std::chrono::steady_clock::time_point{};
        auto pacedUntil = std::chrono::steady_clock::time_point{};
        bool pacedStop = false;
        {
            std::lock_guard lock(queueMutex_);
            if (writerStopping_) return;
            // Triggers go ahead of rumble unless rumble has waited too long.
            constexpr auto kRumbleMaximumWait = std::chrono::milliseconds(100);
            const auto now = std::chrono::steady_clock::now();
            const bool rumbleStop = asyncPolicy_.rumbleStopFirst && pendingRumble_ &&
                pendingRumble_->first == 0 && pendingRumble_->second == 0;
            const bool rumbleFirst = rumbleStop ||
                !(pendingLeftTrigger_ || pendingRightTrigger_) ||
                now - rumblePendingSince_ > kRumbleMaximumWait;
            const auto holdoffEnds = (std::min)(
                lastTriggerWriteAt_ + asyncPolicy_.rumbleHoldoffAfterTrigger,
                rumblePendingSince_ + kRumbleMaximumWait);
            if (pendingRumble_ && now < holdoffEnds) rumbleHeldUntil = holdoffEnds;
            const auto rumbleSpacingEnds = lastRumbleWriteAt_ + asyncPolicy_.rumbleSpacing;
            if (pendingRumble_ && asyncPolicy_.rumbleSpacing.count() > 0 && now < rumbleSpacingEnds) {
                rumbleHeldUntil = (std::max)(rumbleHeldUntil, rumbleSpacingEnds);
            }
            const unsigned firstSlot =
                rumbleStop && rumbleHeldUntil == std::chrono::steady_clock::time_point{}
                    ? 2u : nextSlot_;
            const bool apex4 = identity_ && identity_->isApex4();
            const auto pacingHolds = [&](Apex4WriteKind kind, bool stop) {
                if (!apex4) return false;
                const auto readyAt = apex4Pacer_.earliest(kind);
                if (now >= readyAt) return false;
                pacedUntil = readyAt;
                pacedStop = stop;
                return true;
            };
            for (unsigned attempt = 0; attempt < 3; ++attempt) {
                const unsigned slot = (firstSlot + attempt) % 3;
                if (slot == 0 && pendingLeftTrigger_) {
                    if (pacingHolds(Apex4WriteKind::Trigger, false)) break;
                    trigger = std::exchange(pendingLeftTrigger_, std::nullopt);
                } else if (slot == 1 && pendingRightTrigger_) {
                    if (pacingHolds(Apex4WriteKind::Trigger, false)) break;
                    trigger = std::exchange(pendingRightTrigger_, std::nullopt);
                } else if (slot == 2 && pendingRumble_ && rumbleFirst &&
                           rumbleHeldUntil == std::chrono::steady_clock::time_point{}) {
                    if (pacingHolds(Apex4WriteKind::Rumble, rumbleStop)) break;
                    rumble = std::exchange(pendingRumble_, std::nullopt);
                } else {
                    continue;
                }
                nextSlot_ = (slot + 1) % 3;
                queuedAt = pendingAt_[slot];
                if (rumble) {
                    sentRumble_ = *rumble;
                    if (asyncPolicy_.rumbleSpacing.count() > 0 && latestRumble_ != *rumble) {
                        pendingRumble_ = latestRumble_;
                        pendingAt_[2] = rumblePendingSince_ = now;
                    }
                }
                break;
            }
        }
        if (!trigger && !rumble) {
            if (writeLock.owns_lock()) writeLock.unlock();
            std::unique_lock lock(queueMutex_);
            if (pacedUntil != std::chrono::steady_clock::time_point{}) {
                queueSignal_.wait_until(lock, pacedUntil, [this, pacedStop] {
                    return writerStopping_ ||
                           (!pacedStop && asyncPolicy_.rumbleStopFirst && pendingRumble_ &&
                            pendingRumble_->first == 0 && pendingRumble_->second == 0);
                });
                continue;
            }
            queueSignal_.wait_until(lock, rumbleHeldUntil, [this] {
                return writerStopping_ || pendingLeftTrigger_ || pendingRightTrigger_;
            });
            continue;
        }

        std::string error;
        const auto startedAt = std::chrono::steady_clock::now();
        const bool ok = trigger ? setTriggerRaw(*trigger, error)
                                : setRumble(rumble->first, rumble->second, error);
        const auto elapsedUs = [](auto duration) {
            return static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(duration).count());
        };
        const auto writeUs = elapsedUs(std::chrono::steady_clock::now() - startedAt);
        {
            std::lock_guard lock(asyncStatsMutex_);
            ++asyncStats_.writes;
            if (writeUs >= 100000) ++asyncStats_.slowWrites;
            asyncStats_.maximumWriteUs = (std::max)(asyncStats_.maximumWriteUs, writeUs);
            asyncStats_.maximumQueueUs = (std::max)(asyncStats_.maximumQueueUs,
                                                   elapsedUs(startedAt - queuedAt));
        }
        if (ok) {
            consecutiveFailures = 0;
            continue;
        }

        {
            std::lock_guard lock(queueMutex_);
            if (trigger) {
                auto& pending = trigger->side == TriggerSide::Left
                    ? pendingLeftTrigger_ : pendingRightTrigger_;
                if (!pending) {
                    pending = trigger;
                    pendingAt_[trigger->side == TriggerSide::Left ? 0 : 1] = queuedAt;
                }
            } else if (!pendingRumble_) {
                pendingRumble_ = rumble;
                pendingAt_[2] = queuedAt;
            }
        }
        asyncWriteRetries_.fetch_add(1, std::memory_order_relaxed);
        if (++consecutiveFailures < kMaximumConsecutiveFailures) continue;
        {
            std::lock_guard lock(asyncErrorMutex_);
            asyncError_ = std::move(error);
        }
        asyncWriteFailed_.store(true, std::memory_order_release);
        consecutiveFailures = 0;
    }
}

std::optional<std::vector<std::uint8_t>> Apex5Device::apex6RamExchange(
    const apex6::Report& request, std::uint8_t command, std::uint8_t mode,
    std::string& error) {
    constexpr auto kSpacing = std::chrono::milliseconds(220);
    std::chrono::steady_clock::time_point last;
    {
        const auto lock = acquireWriteLock();
        last = lastApex6ProfileExchangeAt_;
    }
    if (last.time_since_epoch().count() != 0) {
        const auto since = std::chrono::steady_clock::now() - last;
        if (since < kSpacing) std::this_thread::sleep_for(kSpacing - since);
    }

    const auto lock = acquireWriteLock();
    const auto bufferSize = std::max<std::size_t>(
        kReportSize, transport_->info().inputReportLength);
    std::vector<std::uint8_t> input(bufferSize, 0);
    constexpr std::size_t kMaximumDrainReports = 128;
    for (std::size_t count = 0; count < kMaximumDrainReports; ++count) {
        std::size_t bytesRead = 0;
        std::string drainError;
        const auto status = transport_->readInputReport(
            input, std::chrono::milliseconds(0), bytesRead, drainError);
        if (status == platform::HidReadStatus::Timeout) break;
        if (status == platform::HidReadStatus::Error) {
            error = "Could not drain stale HID input before an Apex 6 RAM request: " + drainError;
            return std::nullopt;
        }
    }

    waitForAsyncWriteSpacing();
    const bool sent = transport_->writeOutputReport(request, error);
    recordVendorWrite();
    lastApex6ProfileExchangeAt_ = std::chrono::steady_clock::now();
    if (!sent) return std::nullopt;

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(750);
    for (std::size_t count = 0; count < 4096; ++count) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) break;
        auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
        if (remaining.count() == 0) remaining = std::chrono::milliseconds(1);
        std::size_t bytesRead = 0;
        std::string readError;
        const auto status = transport_->readInputReport(input, remaining, bytesRead, readError);
        if (status == platform::HidReadStatus::Timeout) break;
        if (status == platform::HidReadStatus::Error) {
            error = "Could not read the Apex 6 RAM reply: " + readError;
            return std::nullopt;
        }
        if (auto payload = apex6::ramReplyPayload(
                std::span<const std::uint8_t>(input.data(), bytesRead), command, mode)) {
            lastApex6ProfileExchangeAt_ = std::chrono::steady_clock::now();
            return payload;
        }
    }
    error = "No Apex 6 RAM reply arrived within 750 ms";
    return std::nullopt;
}

bool Apex5Device::readApex6Ram(std::uint8_t ramId, std::vector<std::uint8_t>& data,
                               std::string& error) {
    if (!isOpen()) {
        error = "APEX device is not open";
        return false;
    }
    if (!identity_ || !identity_->isApex6()) {
        error = "RAM access is only available on a verified Apex 6 Pro";
        return false;
    }
    const auto infoReply = apex6RamExchange(
        apex6::buildRamInfoRequest(ramId), apex6::kCmdRamRead, 1, error);
    if (!infoReply) return false;
    const auto info = apex6::parseRamInfo(*infoReply);
    if (!info || info->status != 0 || info->ramId != ramId || info->length == 0 ||
        info->length > apex6::kRamMaximumSize) {
        error = "The Apex 6 Pro refused the RAM " + std::to_string(ramId) + " information request";
        return false;
    }
    std::vector<std::uint8_t> collected;
    collected.reserve(info->length);
    for (std::size_t index = 0; collected.size() < info->length; ++index) {
        if (index > 255) {
            error = "The Apex 6 Pro RAM block count exceeded the protocol limit";
            return false;
        }
        const auto reply = apex6RamExchange(
            apex6::buildRamReadRequest(ramId, static_cast<std::uint8_t>(index)),
            apex6::kCmdRamRead, 0, error);
        if (!reply) return false;
        const auto block = apex6::parseRamBlock(*reply);
        if (!block || block->status != 0 || block->ramId != ramId ||
            block->index != index || block->data.empty()) {
            error = "The Apex 6 Pro returned an invalid RAM block " + std::to_string(index);
            return false;
        }
        const auto wanted = std::min<std::size_t>(block->data.size(), info->length - collected.size());
        collected.insert(collected.end(), block->data.begin(), block->data.begin() + wanted);
    }
    if (apex6::crc32(collected) != info->crc32) {
        error = "The Apex 6 Pro RAM " + std::to_string(ramId) + " content failed its CRC32 check";
        return false;
    }
    data = std::move(collected);
    return true;
}

bool Apex5Device::writeApex6Ram(std::uint8_t ramId, std::span<const std::uint8_t> data,
                                std::string& error) {
    if (!isOpen()) {
        error = "APEX device is not open";
        return false;
    }
    if (!identity_ || !identity_->isApex6()) {
        error = "RAM access is only available on a verified Apex 6 Pro";
        return false;
    }
    if (data.empty() || data.size() > apex6::kRamMaximumSize) {
        error = "The Apex 6 Pro RAM payload size is not valid";
        return false;
    }
    const auto length = static_cast<std::uint16_t>(data.size());
    const auto crc = apex6::crc32(data);
    const auto abortWrite = [this] {
        const auto lock = acquireWriteLock();
        std::string ignored;
        (void)transport_->writeOutputReport(apex6::buildRamWriteAbort(), ignored);
        recordVendorWrite();
    };
    const auto accepted = [](const std::optional<std::vector<std::uint8_t>>& reply) {
        return reply && reply->size() > 1 && (*reply)[1] == 0;
    };

    if (!accepted(apex6RamExchange(apex6::buildRamWriteBegin(ramId, length, crc),
                                   apex6::kCmdRamWrite, 0, error))) {
        if (error.empty()) error = "The Apex 6 Pro refused to start the RAM write";
        abortWrite();
        return false;
    }
    for (std::size_t offset = 0; offset < data.size(); offset += apex6::kRamChunkSize) {
        const auto size = std::min<std::size_t>(apex6::kRamChunkSize, data.size() - offset);
        if (!accepted(apex6RamExchange(
                apex6::buildRamWriteChunk(static_cast<std::uint16_t>(offset),
                                          data.subspan(offset, size)),
                apex6::kCmdRamWrite, 1, error))) {
            if (error.empty()) error = "The Apex 6 Pro refused a RAM write block";
            abortWrite();
            return false;
        }
    }
    const auto reply = apex6RamExchange(apex6::buildRamWriteCommit(length, crc),
                                        apex6::kCmdRamWrite, 2, error);
    const auto commit = reply ? apex6::parseRamCommit(*reply) : std::nullopt;
    if (!commit || commit->length != length || commit->crc32 != crc) {
        if (error.empty()) error = "The Apex 6 Pro RAM write commit did not match the data sent";
        abortWrite();
        return false;
    }
    return true;
}

} // namespace asb::flydigi
