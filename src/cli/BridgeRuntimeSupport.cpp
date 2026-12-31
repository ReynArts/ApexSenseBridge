#include "cli/BridgeRuntimeSupport.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#endif

namespace asb::cli {

namespace {

const char* seenDuring(std::uint64_t before, std::uint64_t after) noexcept {
    return after > before ? "yes" : "no";
}

}

bool validateIndependentTriggerStream(
    asb::platform::PhysicalInputSource& input,
    asb::dualsense::DualSenseInputState& latest,
    std::chrono::milliseconds maximumWait,
    std::string& error) {
    error.clear();
    if (!input.requiresIndependentTriggers()) return true;
    const auto before = input.stats();
    const auto deadline = std::chrono::steady_clock::now() + maximumWait;
    while (std::chrono::steady_clock::now() < deadline) {
        asb::dualsense::DualSenseInputState observed{};
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - std::chrono::steady_clock::now());
        const auto status = input.waitForState(
            observed, (std::min)(remaining, std::chrono::milliseconds(25)), error);
        if (status == asb::platform::PhysicalInputStatus::Disconnected ||
            status == asb::platform::PhysicalInputStatus::Error) {
            if (error.empty()) error = "The physical Apex 5 input stream disconnected during LT/RT validation.";
            return false;
        }
        if (status == asb::platform::PhysicalInputStatus::State) {
            latest = observed;
            if (input.independentTriggersReady()) return true;
        }
    }
    const auto after = input.stats();
    error = std::string(
                "The Apex 5 combined HID trigger axis has no live independent LT/RT "
                "stream. Wake the controller and close Flydigi Space Station before "
                "retrying. Seen during the check: mapped input ") +
            seenDuring(before.mappedReports, after.mappedReports) + ", vendor reports " +
            seenDuring(before.vendorReports, after.vendorReports) + ", LT/RT states " +
            seenDuring(before.vendorStates, after.vendorStates) + ".";
    return false;
}

std::optional<AudioHapticTestValues> parseAudioHapticTestValues(std::string_view line) noexcept {
    if (line.starts_with("\xEF\xBB\xBF")) line.remove_prefix(3);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
    const auto separator = line.find(' ');
    if (separator == std::string_view::npos) return std::nullopt;
    AudioHapticTestValues values;
    const auto read = [](std::string_view text, unsigned maximum, unsigned& value) {
        const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
        return result.ec == std::errc{} && result.ptr == text.data() + text.size() && value <= maximum;
    };
    if (!read(line.substr(0, separator), 400, values.delayMs) ||
        !read(line.substr(separator + 1), 200, values.strengthPercent)) {
        return std::nullopt;
    }
    return values;
}

std::vector<std::uint8_t> readAudioHapticModel(
    const std::filesystem::path& requested, std::filesystem::path& found) {
    constexpr std::uintmax_t kLargestModel = 8U * 1024U * 1024U;
    std::vector<std::filesystem::path> candidates;
    if (!requested.empty()) {
        candidates.push_back(requested);
    } else {
#ifdef _WIN32
        constexpr auto kModelName = L"haptic-sound-model.asbe";
        std::vector<wchar_t> text(32768);
        const auto local = GetEnvironmentVariableW(
            L"LOCALAPPDATA", text.data(), static_cast<DWORD>(text.size()));
        if (local != 0 && local < text.size()) {
            candidates.push_back(std::filesystem::path(std::wstring(text.data(), local)) /
                                 L"ApexSenseBridge" / kModelName);
        }
        const auto module = GetModuleFileNameW(nullptr, text.data(), static_cast<DWORD>(text.size()));
        if (module != 0 && module < text.size()) {
            candidates.push_back(std::filesystem::path(std::wstring(text.data(), module)).parent_path() /
                                 L"Data" / kModelName);
        }
#endif
    }
    for (const auto& candidate : candidates) {
        std::error_code failure;
        const auto size = std::filesystem::file_size(candidate, failure);
        if (failure || size == 0 || size > kLargestModel) continue;
        std::ifstream stream(candidate, std::ios::binary);
        std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(stream)),
                                        std::istreambuf_iterator<char>());
        if (bytes.size() != size) continue;
        found = candidate;
        return bytes;
    }
    return {};
}

void accumulatePhysicalInputStats(asb::platform::PhysicalInputSourceStats& total,
                                  const asb::platform::PhysicalInputSourceStats& added) noexcept {
    total.reports += added.reports;
    total.timeouts += added.timeouts;
    total.parseFailures += added.parseFailures;
    total.mappedReports += added.mappedReports;
    total.vendorReports += added.vendorReports;
    total.vendorStates += added.vendorStates;
    total.vendorParseFailures += added.vendorParseFailures;
    total.vendorReadFailures += added.vendorReadFailures;
    total.triggerSourceSwitches += added.triggerSourceSwitches;
    total.triggerSilenceHolds += added.triggerSilenceHolds;
    total.vendorMaximumGapMs = (std::max)(total.vendorMaximumGapMs, added.vendorMaximumGapMs);
    total.vendorStaleTriggerGaps += added.vendorStaleTriggerGaps;
    total.batteryReplies += added.batteryReplies;
    asb::platform::accumulatePhysicalInputActivity(total.activity, added.activity);
    asb::platform::accumulatePhysicalTriggerSourceStats(
        total.triggerSources, added.triggerSources);
}

ProcessUsageSnapshot processUsageSnapshot() noexcept {
    ProcessUsageSnapshot snapshot{};
#ifdef _WIN32
    FILETIME creation{}, exit{}, kernel{}, user{};
    if (GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user)) {
        ULARGE_INTEGER kernelValue{};
        kernelValue.LowPart = kernel.dwLowDateTime;
        kernelValue.HighPart = kernel.dwHighDateTime;
        ULARGE_INTEGER userValue{};
        userValue.LowPart = user.dwLowDateTime;
        userValue.HighPart = user.dwHighDateTime;
        snapshot.cpu100ns = kernelValue.QuadPart + userValue.QuadPart;
    }
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) {
        snapshot.workingSetBytes = counters.WorkingSetSize;
        snapshot.peakWorkingSetBytes = counters.PeakWorkingSetSize;
    }
#endif
    return snapshot;
}

unsigned int logicalProcessorCount() noexcept {
#ifdef _WIN32
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    return (std::max)(1U, static_cast<unsigned int>(info.dwNumberOfProcessors));
#else
    return (std::max)(1U, std::thread::hardware_concurrency());
#endif
}

bool gameplayControlsReleased(
    const asb::dualsense::DualSenseInputState& state) noexcept {
    constexpr std::uint8_t kTriggerReleaseThreshold = 8;
    return state.buttons == 0 && state.dpad == 0 &&
           state.l2 <= kTriggerReleaseThreshold &&
           state.r2 <= kTriggerReleaseThreshold;
}

bool waitForPhysicalControlsReleased(
    asb::platform::PhysicalInputSource& input,
    std::chrono::milliseconds maximumWait) noexcept {
    constexpr auto kStableRelease = std::chrono::milliseconds(120);
    const auto deadline = std::chrono::steady_clock::now() + maximumWait;
    std::optional<std::chrono::steady_clock::time_point> releasedAt;
    while (std::chrono::steady_clock::now() < deadline) {
        asb::dualsense::DualSenseInputState state{};
        std::string error;
        const auto status = input.waitForState(
            state, input.eventDriven() ? std::chrono::milliseconds(25)
                                       : std::chrono::milliseconds(1),
            error);
        const auto now = std::chrono::steady_clock::now();
        if (status == asb::platform::PhysicalInputStatus::State) {
            // A neutral combined axis can also mean LT and RT are both held.
            // Never use it as proof of release when independent input is lost.
            if ((!input.requiresIndependentTriggers() || input.independentTriggersReady()) &&
                gameplayControlsReleased(state)) {
                if (!releasedAt) releasedAt = now;
                if (now - *releasedAt >= kStableRelease) return true;
            } else {
                releasedAt.reset();
            }
        } else if (status == asb::platform::PhysicalInputStatus::Disconnected ||
                   status == asb::platform::PhysicalInputStatus::Error) {
            return false;
        }
    }
    return false;
}

void configureEngineOutput(std::ostream& stream) {
    stream << std::unitbuf;
}

namespace {

long long elapsedMilliseconds(StartupPhaseTracker::Clock::duration duration) noexcept {
    return std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();
}

}

void StartupPhaseTracker::enter(std::string_view phase, Clock::time_point now) {
    const std::lock_guard lock(mutex_);
    record(phase, now);
}

void StartupPhaseTracker::markReady(Clock::time_point now) {
    const std::lock_guard lock(mutex_);
    ready_ = true;
    record("ready", now);
}

void StartupPhaseTracker::record(std::string_view phase, Clock::time_point now) {
    phase_ = phase;
    phaseStartedAt_ = now;
    std::ostringstream line;
    line << "Startup phase: " << phase << " (+" << elapsedMilliseconds(now - startedAt_)
         << " ms)\n";
    trace_ << line.str();
}

std::optional<std::string> StartupPhaseTracker::takeStallWarning(
    Clock::time_point now, Clock::duration threshold) {
    const std::lock_guard lock(mutex_);
    if (ready_ || stallReported_ || now - startedAt_ < threshold) return std::nullopt;
    stallReported_ = true;
    std::ostringstream warning;
    warning << "Warning: bridge startup is still in phase '" << phase_ << "' after "
            << elapsedMilliseconds(now - startedAt_) << " ms (phase entered at +"
            << elapsedMilliseconds(phaseStartedAt_ - startedAt_) << " ms).\n";
    return warning.str();
}

std::string StartupPhaseTracker::phase() const {
    const std::lock_guard lock(mutex_);
    return phase_;
}

bool StartupPhaseTracker::ready() const {
    const std::lock_guard lock(mutex_);
    return ready_;
}

bool StartupPhaseTracker::stallReported() const {
    const std::lock_guard lock(mutex_);
    return stallReported_;
}

StartupStallWatchdog::StartupStallWatchdog(StartupPhaseTracker& tracker,
                                           std::ostream& warnings,
                                           std::chrono::milliseconds threshold)
    : tracker_(tracker), warnings_(warnings) {
    thread_ = std::thread([this, threshold] {
        {
            std::unique_lock lock(mutex_);
            if (wake_.wait_until(lock, tracker_.startedAt() + threshold,
                                 [this] { return stopping_; })) {
                return;
            }
        }
        if (const auto warning = tracker_.takeStallWarning(
                StartupPhaseTracker::Clock::now(), threshold)) {
            warnings_ << *warning << std::flush;
        }
    });
}

StartupStallWatchdog::~StartupStallWatchdog() {
    stop();
}

void StartupStallWatchdog::stop() noexcept {
    {
        const std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
}

} // namespace asb::cli
