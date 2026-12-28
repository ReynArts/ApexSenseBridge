#include "dualsense/Apex6AudioHapticSession.h"

#include <algorithm>
#include <utility>

namespace asb::dualsense {
namespace {

constexpr auto kPollInterval = std::chrono::milliseconds(250);

} // namespace

Apex6RecognizedHapticsConfig apex6AudioHapticConfig(const Apex6AudioHapticSettings& settings) {
    Apex6RecognizedHapticsConfig config;
    config.haptics.translator.eventFocus = 5.0;
    config.haptics.translator.eventReleaseFocus = 2.0;
    config.haptics.makeup.initialGain = 4.0;
    config.haptics.makeup.maximumGain = 12.0;
    config.haptics.makeup.targetRms = 0.4;
    config.gate.delayMs = static_cast<double>(settings.delayMs);
    config.gate.floor = 0.0;
    config.gate.rhythmStrength = static_cast<double>(settings.hoovesPercent) / 100.0;
    config.gate.rhythmScore = 0.6;
    return config;
}

Apex6AudioHapticSession::Apex6AudioHapticSession(
    Apex6HapticArbiter::Sink sink, std::vector<std::uint8_t> model, SourceFactory factory,
    Log log, std::chrono::milliseconds retryDelay)
    : arbiter_(std::move(sink)), model_(std::move(model)), factory_(std::move(factory)),
      log_(std::move(log)), retryDelay_(retryDelay) {
    if (model_.empty()) return;
    Apex6RecognizedHaptics probe;
    std::string error;
    if (probe.parse(model_, error)) return;
    model_.clear();
    if (log_) log_("the sound recognition model was refused: " + error);
}

Apex6AudioHapticSession::~Apex6AudioHapticSession() { stop(); }

void Apex6AudioHapticSession::update(const Apex6AudioHapticSettings& settings) {
    auto bounded = settings;
    bounded.strengthPercent = (std::min)(bounded.strengthPercent, Apex6AudioHapticSettings::kMaximumStrengthPercent);
    bounded.delayMs = (std::min)(bounded.delayMs, Apex6AudioHapticSettings::kMaximumDelayMs);
    bounded.hoovesPercent = (std::min)(bounded.hoovesPercent, Apex6AudioHapticSettings::kMaximumHoovesPercent);
    std::lock_guard lock(mutex_);
    if (stopping_ || bounded == settings_) return;
    settings_ = bounded;
    strengthPercent_.store(bounded.strengthPercent, std::memory_order_relaxed);
    keepGameVibration_.store(bounded.keepGameVibration, std::memory_order_relaxed);
    if (model_.empty()) {
        status_.state = bounded.enabled ? Apex6AudioHapticState::ModelMissing : Apex6AudioHapticState::Off;
        return;
    }
    dirty_ = true;
    if (!worker_.joinable()) {
        if (!bounded.enabled) return;
        worker_ = std::thread([this] { run(); });
    }
    changed_.notify_all();
}

void Apex6AudioHapticSession::stop() noexcept {
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    changed_.notify_all();
    if (worker_.joinable()) worker_.join();
}

Apex6AudioHapticStatus Apex6AudioHapticSession::status() const {
    std::lock_guard lock(mutex_);
    return status_;
}

void Apex6AudioHapticSession::setState(Apex6AudioHapticState state, std::uint32_t processId) {
    std::lock_guard lock(mutex_);
    status_.state = state;
    status_.processId = processId;
}

void Apex6AudioHapticSession::rebuild(const Apex6AudioHapticSettings& settings) {
    auto pipeline = std::make_unique<Apex6FusedHaptics>(apex6AudioHapticConfig(settings));
    std::string ignored;
    (void)pipeline->parse(model_, ignored);
    std::lock_guard lock(pipelineMutex_);
    pipeline_ = std::move(pipeline);
}

void Apex6AudioHapticSession::native(const DualSenseFeedback& feedback) {
    if (feedback.requestsRumbleUpdate()) {
        const Apex6GameRumble rumble{feedback.rumbleLeft, feedback.rumbleRight};
        std::lock_guard lock(rumbleMutex_);
        if (rumble != latestRumble_) {
            latestRumble_ = rumble;
            if (rumbleQueue_.size() == kLongestRumbleQueue) rumbleQueue_.pop_front();
            rumbleQueue_.push_back({Clock::now(), rumble});
        }
    }
    arbiter_.native(feedback);
}

void Apex6AudioHapticSession::process(const float* interleavedStereo, std::size_t frames) {
    std::lock_guard lock(pipelineMutex_);
    const auto now = Clock::now();
    {
        std::lock_guard rumbleLock(rumbleMutex_);
        heardRumble_.insert(heardRumble_.end(), rumbleQueue_.begin(), rumbleQueue_.end());
        rumbleQueue_.clear();
    }
    const bool keep = keepGameVibration_.load(std::memory_order_relaxed);
    pipeline_->setStrength(static_cast<double>(strengthPercent_.load(std::memory_order_relaxed)) / 100.0);
    pipeline_->process(
        interleavedStereo, frames,
        [&](unsigned millisecondsAgo) {
            const auto at = now - std::chrono::milliseconds(millisecondsAgo);
            while (!heardRumble_.empty() && heardRumble_.front().at <= at) {
                playedRumble_ = heardRumble_.front().rumble;
                heardRumble_.pop_front();
            }
            return keep ? playedRumble_ : Apex6GameRumble{};
        },
        [this](const DualSenseFeedback& feedback) { arbiter_.translated(feedback); });
}

void Apex6AudioHapticSession::run() {
    std::unique_ptr<GameAudioSource> source;
    std::uint32_t capturedProcess = 0;
    std::uint32_t finishedProcess = 0;
    std::uint32_t yieldedProcess = 0;
    std::pair<unsigned, unsigned> built;
    auto retryAt = std::chrono::steady_clock::time_point{};
    std::string lastError;

    const auto release = [&] {
        if (source) source->stop();
        source.reset();
        arbiter_.endTranslation();
        capturedProcess = 0;
    };
    const auto fail = [&](const std::string& error, std::uint32_t processId) {
        if (log_ && error != lastError) log_(error);
        lastError = error;
        retryAt = std::chrono::steady_clock::now() + retryDelay_;
        setState(Apex6AudioHapticState::Failed, processId);
    };

    for (;;) {
        Apex6AudioHapticSettings wanted;
        {
            std::unique_lock lock(mutex_);
            changed_.wait_for(lock, kPollInterval, [this] { return stopping_ || dirty_; });
            if (stopping_) break;
            dirty_ = false;
            wanted = settings_;
        }

        if (!wanted.enabled) {
            release();
            finishedProcess = 0;
            yieldedProcess = 0;
            retryAt = {};
            setState(Apex6AudioHapticState::Off, 0);
            continue;
        }

        if (source && capturedProcess != wanted.processId) {
            release();
            retryAt = {};
        }
        if (source && arbiter_.gameOwnsHaptics()) {
            yieldedProcess = capturedProcess;
            release();
            if (log_) {
                log_("the game plays its own haptics (peak " + std::to_string(arbiter_.gameHapticPeak()) +
                     " of 32767); the translation of its sound is paused");
            }
        }
        if (source && !source->running()) {
            const bool exited = source->processExited();
            const auto error = source->error();
            const auto process = capturedProcess;
            release();
            if (exited) finishedProcess = process;
            else fail(error.empty() ? "the sound capture stopped" : error, process);
        }

        arbiter_.refresh();
        const std::pair<unsigned, unsigned> shape{wanted.delayMs, wanted.hoovesPercent};
        if (source) {
            if (shape != built) rebuild(wanted);
            built = shape;
            continue;
        }
        if (wanted.processId == 0 || wanted.processId == finishedProcess) {
            setState(Apex6AudioHapticState::WaitingForGame, 0);
            continue;
        }
        finishedProcess = 0;
        if (wanted.processId == yieldedProcess) {
            if (arbiter_.gameOwnsHaptics()) {
                setState(Apex6AudioHapticState::GameHaptics, wanted.processId);
                continue;
            }
            if (log_) log_("the game has stopped playing its own haptics; the translation resumes");
        }
        yieldedProcess = 0;
        if (std::chrono::steady_clock::now() < retryAt) continue;

        source = factory_ ? factory_() : nullptr;
        if (!source) {
            fail("sound capture is not available on this system", wanted.processId);
            continue;
        }
        rebuild(wanted);
        built = shape;
        arbiter_.beginTranslation();
        std::string error;
        if (!source->start(wanted.processId,
                           [this](const float* samples, std::size_t frames) { process(samples, frames); },
                           error)) {
            release();
            fail(error, wanted.processId);
            continue;
        }
        capturedProcess = wanted.processId;
        lastError.clear();
        setState(Apex6AudioHapticState::Listening, capturedProcess);
        if (log_) log_("listening to process " + std::to_string(capturedProcess));
    }
    release();
    setState(Apex6AudioHapticState::Off, 0);
}

} // namespace asb::dualsense
