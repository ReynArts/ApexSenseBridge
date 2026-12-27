#include "dualsense/LightbarBridge.h"

#include "flydigi/Apex6Lighting.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string_view>
#include <system_error>
#include <thread>

namespace asb::dualsense {

namespace {

// A stored Apex 6 lighting write itself takes about one second. The old 1.5 s
// extra gap made a color change take up to 2.5 s; a short gap keeps the latest
// color. The old 300-writes-per-session cap was too low for dynamic game
// lightbar effects (for example GTA 6 police red/blue lights: 300 writes were
// reached after about ten minutes), so the safety cap is now 20000 writes per
// session. The 50 ms pacing still limits the write rate; reaching the cap logs
// a clear diagnostic instead of silently freezing the last color.
constexpr auto kApex6MinInterval = std::chrono::milliseconds(50);
constexpr std::uint8_t kApex6GradientSpeed = 100;
constexpr auto kLiveStatePollInterval = std::chrono::milliseconds(500);

std::string_view trimLiveStateText(std::string_view text) noexcept {
    const auto isSpace = [](char ch) {
        return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
    };
    while (!text.empty() && isSpace(text.front())) text.remove_prefix(1);
    while (!text.empty() && isSpace(text.back())) text.remove_suffix(1);
    return text;
}

std::optional<LightbarColor> parseLiveStateColor(std::string_view text) noexcept {
    text = trimLiveStateText(text);
    if (text.size() == 7 && text.front() == '#') text.remove_prefix(1);
    if (text.size() != 6) return std::nullopt;
    const auto nibble = [](char ch) -> int {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
        if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
        return -1;
    };
    std::array<int, 6> values{};
    for (std::size_t index = 0; index < values.size(); ++index) {
        values[index] = nibble(text[index]);
        if (values[index] < 0) return std::nullopt;
    }
    return LightbarColor{
        static_cast<std::uint8_t>((values[0] << 4) | values[1]),
        static_cast<std::uint8_t>((values[2] << 4) | values[3]),
        static_cast<std::uint8_t>((values[4] << 4) | values[5])};
}

std::optional<std::uint8_t> parseLiveStateBrightness(
    std::string_view text) noexcept {
    text = trimLiveStateText(text);
    if (text.empty()) return std::nullopt;
    unsigned value = 0;
    for (const char ch : text) {
        if (ch < '0' || ch > '9') return std::nullopt;
        value = value * 10U + static_cast<unsigned>(ch - '0');
        if (value > 100U) return std::nullopt;
    }
    return static_cast<std::uint8_t>(value);
}

// Reads the live Tray policy snapshot. Returns false without touching `state`
// on a missing/unreadable file or an incomplete/malformed snapshot, so a
// transient read failure never clears the policy currently in effect.
bool readLiveStateFile(const std::filesystem::path& path,
                       LightbarLiveState& state) {
    if (path.empty()) return false;
    std::ifstream input(path, std::ios::binary);
    if (!input) return false;
    const std::string text((std::istreambuf_iterator<char>(input)),
                           std::istreambuf_iterator<char>());
    if (!input.good() && !input.eof()) return false;
    if (text.empty()) return false;

    LightbarLiveState parsed;
    bool recognized = false;
    bool versionUnsupported = false;
    std::size_t position = 0;
    while (position < text.size()) {
        std::size_t lineEnd = text.find('\n', position);
        if (lineEnd == std::string::npos) lineEnd = text.size();
        std::string_view line(text.data() + position, lineEnd - position);
        position = lineEnd + 1;
        line = trimLiveStateText(line);
        if (line.empty() || line.front() == '#') continue;
        const auto separator = line.find('=');
        if (separator == std::string_view::npos) continue;
        const std::string_view key = trimLiveStateText(line.substr(0, separator));
        const std::string_view value = trimLiveStateText(line.substr(separator + 1));
        if (key == "version") {
            if (value != "1") versionUnsupported = true;
        } else if (key == "defaultEnabled") {
            recognized = true;
            if (value == "1") {
                parsed.defaultEnabled = true;
            } else if (value == "0") {
                parsed.defaultEnabled = false;
            } else {
                return false;
            }
        } else if (key == "default") {
            recognized = true;
            if (value.empty()) {
                parsed.defaultColor.reset();
            } else {
                const auto color = parseLiveStateColor(value);
                if (!color) return false;
                parsed.defaultColor = *color;
            }
        } else if (key == "gameRunning") {
            recognized = true;
            if (value == "1") {
                parsed.gameRunning = true;
            } else if (value == "0") {
                parsed.gameRunning = false;
            } else {
                return false;
            }
        } else if (key == "activeGameColor") {
            recognized = true;
            if (value.empty()) {
                parsed.activeGameColor.reset();
            } else {
                const auto color = parseLiveStateColor(value);
                if (!color) return false;
                parsed.activeGameColor = *color;
            }
        } else if (key == "apex5Brightness" || key == "apex6Brightness") {
            recognized = true;
            const auto brightness = parseLiveStateBrightness(value);
            if (!brightness) return false;
            if (key == "apex5Brightness") {
                parsed.apex5Brightness = *brightness;
            } else {
                parsed.apex6Brightness = *brightness;
            }
        }
    }
    if (versionUnsupported || !recognized) return false;
    state = parsed;
    return true;
}

} // namespace

LightbarBridge::LightbarBridge(flydigi::Apex5Device& device, std::uint8_t slot,
                               std::uint8_t maxBrightnessPercent,
                               std::optional<LightbarColor> gameColor,
                               std::optional<LightbarColor> defaultColor,
                               bool syncGameColors,
                               std::filesystem::path liveStateFile)
    : device_(device),
      slot_(slot),
      maxBrightness_((std::min)(maxBrightnessPercent, std::uint8_t{100})),
      gameColor_(gameColor),
      defaultColor_(defaultColor),
      syncGameColors_(syncGameColors),
      liveStateFile_(std::move(liveStateFile)),
      startupGameColor_(gameColor),
      startupDefaultColor_(defaultColor) {
    if (!liveStateFile_.empty()) {
        restoreRequestFile_ =
            liveStateFile_.parent_path() / L"lightbar_restore.request";
    }
    const auto initializeLivePolicy = [this] {
        if (liveStateFile_.empty()) return;
        LightbarLiveState initial;
        if (readLiveStateFile(liveStateFile_, initial)) {
            liveState_ = initial;
            liveStateSeen_ = true;
            const auto& liveBrightness =
                apex6_ ? initial.apex6Brightness : initial.apex5Brightness;
            if (liveBrightness) maxBrightness_ = *liveBrightness;
            // Count the initial snapshot too: the summary then shows that the
            // bridge is actually driven by a live state file.
            livePolicyUpdates_.fetch_add(1, std::memory_order_relaxed);
        }
        // With no readable live snapshot the startup arguments remain the
        // effective policy (auto sessions keep working if Tray misses a tick).
        refreshEffectiveColorsFromLive();
    };
    apex6_ = device_.identity() && device_.identity()->isApex6();
    detectCycles_ = syncGameColors_ && device_.identity() &&
        (device_.identity()->isApex5() || (apex6_ &&
         flydigi::apex6::isProDeviceType(device_.identity()->deviceType())));
    if (apex6_) {
        std::string apex6Error;
        if (!initializeApex6(apex6Error)) {
            recordFailure(std::move(apex6Error));
            return;
        }
        hasBackup_ = true;
        initializeLivePolicy();
        applyInitialColorTarget();
        running_.store(true, std::memory_order_relaxed);
        worker_ = std::thread(&LightbarBridge::workerLoop, this);
        return;
    }
    std::string error;
    if (!device_.readRgbConfig(slot_, backupConfig_, error)) {
        recordFailure(std::move(error));
        return;
    }
    storedBrightness_ = (std::min)(backupConfig_[flydigi::kRgbBrightnessOffset],
                                   std::uint8_t{100});
    workingConfig_ = backupConfig_;
    hasBackup_ = true;
    initializeLivePolicy();
    applyInitialColorTarget();
    running_.store(true, std::memory_order_relaxed);
    worker_ = std::thread(&LightbarBridge::workerLoop, this);
}

void LightbarBridge::applyInitialColorTarget() {
    // A per-game color always wins over the fallback default. Both are written
    // immediately by the worker without waiting for DualSense feedback.
    if (!gameColor_ && !defaultColor_) return;
    const LightbarColor& color = gameColor_ ? *gameColor_ : *defaultColor_;
    targetRed_ = color.red;
    targetGreen_ = color.green;
    targetBlue_ = color.blue;
    hasTarget_ = true;
    hasWritten_ = false;
    protectTarget_ = true;
}

void LightbarBridge::refreshEffectiveColorsFromLive() {
    if (liveStateSeen_) {
        gameColor_ = liveState_.activeGameColor ? liveState_.activeGameColor
                                                : startupGameColor_;
        if (liveState_.defaultEnabled) {
            defaultColor_ = liveState_.defaultColor;
        } else {
            defaultColor_.reset();
        }
    } else {
        gameColor_ = startupGameColor_;
        defaultColor_ = startupDefaultColor_;
    }
}

bool LightbarBridge::applyLiveStateLocked(const LightbarLiveState& state,
                                          bool& restoreOriginal) {
    restoreOriginal = false;
    if (liveStateSeen_ && state == liveState_) return false;

    const auto oldGame = gameColor_;
    const auto oldDefault = defaultColor_;
    const bool oldStatic = oldGame.has_value() || oldDefault.has_value();
    const bool oldGameRunning = liveStateSeen_ && liveState_.gameRunning;
    const std::uint8_t oldBrightness = maxBrightness_;

    liveState_ = state;
    liveStateSeen_ = true;
    refreshEffectiveColorsFromLive();
    const auto& liveBrightness =
        apex6_ ? state.apex6Brightness : state.apex5Brightness;
    if (liveBrightness) maxBrightness_ = *liveBrightness;
    const bool brightnessChanged = maxBrightness_ != oldBrightness;
    const auto queueBrightnessRewrite = [&] {
        if (brightnessChanged && hasTarget_) {
            hasWritten_ = false;
            ++writeRequests_;
        }
    };

    const bool newStatic = gameColor_.has_value() || defaultColor_.has_value();
    const bool gameEnded = oldGameRunning && !state.gameRunning;
    restoreOriginal = !newStatic && (oldStatic || gameEnded);
    livePolicyUpdates_.fetch_add(1, std::memory_order_relaxed);
    if (restoreOriginal) {
        cycle_.reset();
        // The original backup becomes the visible target again. Invalidate the
        // written-target state so a later static policy always writes, even if
        // its color matches the last color written before this restore.
        hasTarget_ = false;
        protectTarget_ = false;
        hasWritten_ = false;
        acknowledgedWriteRequests_ = writeRequests_;
        queueBrightnessRewrite();
        return true;
    }
    if (!newStatic) {
        // Feedback-only mode: keep following DualSense feedback (if enabled),
        // but do not protect a static target.
        protectTarget_ = false;
        queueBrightnessRewrite();
        return true;
    }
    const bool effectiveChanged =
        oldGame != gameColor_ || oldDefault != defaultColor_;
    if (!effectiveChanged && !gameEnded) {
        // A snapshot change that does not touch the static policy (for
        // example gameRunning 0->1 without an active per-game color) must not
        // overwrite a game feedback color that is currently displayed.
        queueBrightnessRewrite();
        return true;
    }
    // A per-game (or default) color is a fallback, not a lock: while the game
    // is actively sending its own non-black RGB feedback, changing the
    // fallback must not overwrite the color the game is transmitting. The new
    // fallback takes effect on the next black/no-color feedback or after the
    // game ends.
    if (hasTarget_ && !protectTarget_ && !gameEnded) {
        queueBrightnessRewrite();
        return true;
    }
    cycle_.reset();
    const LightbarColor& color = gameColor_ ? *gameColor_ : *defaultColor_;
    targetRed_ = color.red;
    targetGreen_ = color.green;
    targetBlue_ = color.blue;
    hasTarget_ = true;
    protectTarget_ = true;
    queueBrightnessRewrite();
    return true;
}

bool LightbarBridge::restoreOriginalLighting(std::string& error) {
    namespace apex6 = flydigi::apex6;
    error.clear();
    if (!hasBackup_) {
        error = "No original lighting backup is available.";
        return false;
    }
    if (apex6_) {
        if (apex6Backup_.empty()) {
            error = "The Apex 6 Pro lighting backup is empty.";
            return false;
        }
        std::string lastError;
        for (int attempt = 0; attempt < 3; ++attempt) {
            lastError.clear();
            std::vector<std::uint8_t> readBack;
            if (device_.writeApex6Ram(apex6::kRamLighting, apex6Backup_,
                                      lastError) &&
                device_.readApex6Ram(apex6::kRamLighting, readBack,
                                     lastError) &&
                readBack == apex6Backup_) {
                apex6Dirty_ = false;
                // Keep apex6BackupFile_ on disk until the final restore() so a
                // crash still restores the original Space Station lighting.
                apex6WrittenRam_.clear();
                return true;
            }
            if (lastError.empty()) {
                lastError = "The restored Apex 6 Pro lighting did not read "
                            "back identically.";
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
        }
        error = lastError;
        return false;
    }
    auto latchedBackup = backupConfig_;
    latchedBackup[2] = 1;
    if (!device_.writeRgbConfig(slot_, latchedBackup, error) ||
        !device_.writeRgbConfigRange(slot_, 0, 1, backupConfig_, error) ||
        !device_.applyProfile(slot_, error)) {
        return false;
    }
    workingConfig_ = backupConfig_;
    return true;
}

bool LightbarBridge::reapplyPolicyAfterTestLocked() {
    cycle_.reset();
    // The controller test sends a temporary RGB color through the virtual
    // DualSense. When it finishes, put the current policy back: replay the
    // configured per-game/default fallback, or return to the original Space
    // Station lighting when there is no fallback. The caller executes the
    // actual original-lighting restore outside the mutex.
    if (gameColor_ || defaultColor_) {
        const LightbarColor& color = gameColor_ ? *gameColor_ : *defaultColor_;
        targetRed_ = color.red;
        targetGreen_ = color.green;
        targetBlue_ = color.blue;
        hasTarget_ = true;
        protectTarget_ = true;
        hasWritten_ = false;
        ++writeRequests_;
        return false;
    }
    hasTarget_ = false;
    protectTarget_ = false;
    hasWritten_ = false;
    acknowledgedWriteRequests_ = writeRequests_;
    return true;
}

LightbarBridge::~LightbarBridge() {
    restore();
}

void LightbarBridge::restore() {
    if (running_.exchange(false, std::memory_order_relaxed)) {
        cv_.notify_all();
    }
    if (worker_.joinable()) {
        worker_.join();
    }
    if (!hasBackup_ || restored_) return;

    restored_ = true;
    if (apex6_) {
        restoreApex6();
        return;
    }
    std::string error;
    auto latchedBackup = backupConfig_;
    latchedBackup[2] = 1;
    if (!device_.writeRgbConfig(slot_, latchedBackup, error) ||
        !device_.writeRgbConfigRange(slot_, 0, 1, backupConfig_, error) ||
        !device_.applyProfile(slot_, error)) {
        recordFailure(std::move(error));
        return;
    }
    workingConfig_ = backupConfig_;
}

void LightbarBridge::suspend() {
    if (running_.exchange(false, std::memory_order_relaxed)) {
        cv_.notify_all();
    }
    if (worker_.joinable()) {
        worker_.join();
    }
}

bool LightbarBridge::resume() {
    if (!hasBackup_ || restored_) return false;
    suspend();
    {
        std::lock_guard lock(mutex_);
        hasWritten_ = false;
        cycle_.reset();
        workingConfig_ = backupConfig_;
    }
    failed_.store(false, std::memory_order_relaxed);
    running_.store(true, std::memory_order_relaxed);
    worker_ = std::thread(&LightbarBridge::workerLoop, this);
    cv_.notify_all();
    return true;
}

void LightbarBridge::handle(const DualSenseFeedback& feedback) {
    if (!feedback.hasLightbarColor() || !running_.load(std::memory_order_relaxed)) {
        return;
    }
    std::uint8_t r = feedback.lightbarRed;
    std::uint8_t g = feedback.lightbarGreen;
    std::uint8_t b = feedback.lightbarBlue;
    const bool nonBlack = r != 0 || g != 0 || b != 0;

    {
        std::lock_guard lock(mutex_);
        // Live policy polling mutates gameColor_/defaultColor_ from the worker
        // thread, so fixed/static checks and fallback semantics are evaluated
        // under the same mutex.
        if (!syncGameColors_) {
            return;
        }
        const int tolerance = apex6_ ? LightbarCycle::tolerance : 3;
        const auto oldPalette = cycle_.palette();
        const bool wasPending = cycle_.pending();
        if (detectCycles_) {
            cycle_.observe({r, g, b}, std::chrono::steady_clock::now());
        }
        const bool modeChanged = oldPalette != cycle_.palette() || wasPending != cycle_.pending();
        const std::optional<LightbarColor>& fallback =
            gameColor_ ? gameColor_ : defaultColor_;
        if (fallback && !nonBlack) {
            // Black means the game is not currently supplying a lightbar
            // color (many games send black before their first color, or clear
            // the bar when they do not support RGB at all). A configured
            // per-game color overrides the default as the fallback; without
            // any fallback, black feedback is followed.
            protectTarget_ = true;
            if (!modeChanged && hasTarget_ &&
                std::abs(static_cast<int>(fallback->red) - static_cast<int>(targetRed_)) < tolerance &&
                std::abs(static_cast<int>(fallback->green) - static_cast<int>(targetGreen_)) < tolerance &&
                std::abs(static_cast<int>(fallback->blue) - static_cast<int>(targetBlue_)) < tolerance) {
                // The fallback is already shown; ignore repeated black feedback.
                return;
            }
            r = fallback->red;
            g = fallback->green;
            b = fallback->blue;
        } else {
            protectTarget_ = false;
        }
        updates_.fetch_add(1, std::memory_order_relaxed);
        if (hasTarget_ && !modeChanged) {
            const int dr = std::abs(static_cast<int>(r) - static_cast<int>(targetRed_));
            const int dg = std::abs(static_cast<int>(g) - static_cast<int>(targetGreen_));
            const int db = std::abs(static_cast<int>(b) - static_cast<int>(targetBlue_));
            if (dr < tolerance && dg < tolerance && db < tolerance) {
                deduplicated_.fetch_add(1, std::memory_order_relaxed);
                return;
            }
        }
        targetRed_ = r;
        targetGreen_ = g;
        targetBlue_ = b;
        hasTarget_ = true;
        if (cycle_.palette() && !modeChanged) {
            // Remember the last game color for timeout without queuing a write.
            deduplicated_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
    }
    cv_.notify_one();
}

void LightbarBridge::setSolidColor(std::uint8_t red, std::uint8_t green,
                                   std::uint8_t blue) {
    {
        std::lock_guard lock(mutex_);
        cycle_.reset();
        targetRed_ = red;
        targetGreen_ = green;
        targetBlue_ = blue;
        hasTarget_ = true;
        protectTarget_ = true;
        // Force a fresh write even when the color equals the previous target.
        hasWritten_ = false;
        ++writeRequests_;
    }
    cv_.notify_one();
}

bool LightbarBridge::needsWriteLocked() const noexcept {
    if (!hasTarget_) return false;
    if (!hasWritten_ || writeRequests_ != acknowledgedWriteRequests_ ||
        cycle_.palette() != writtenPalette_) return true;
    const auto solid = cycle_.solidTarget({targetRed_, targetGreen_, targetBlue_});
    return !cycle_.palette() && solid != LightbarColor{writtenRed_, writtenGreen_, writtenBlue_};
}

void LightbarBridge::workerLoop() noexcept {
    using namespace std::chrono_literals;
    const auto kMinInterval = apex6_
        ? std::chrono::duration_cast<std::chrono::milliseconds>(kApex6MinInterval)
        : std::chrono::milliseconds(80);
    constexpr auto kDriftCheckInterval = std::chrono::milliseconds(3000);
    auto lastSend = std::chrono::steady_clock::now() - kMinInterval;
    auto nextDriftCheck = std::chrono::steady_clock::now() + kDriftCheckInterval;
    auto nextLivePoll = std::chrono::steady_clock::now();

    while (running_.load(std::memory_order_relaxed)) {
        if (!liveStateFile_.empty() &&
            std::chrono::steady_clock::now() >= nextLivePoll) {
            bool restoreRequested = false;
            if (!restoreRequestFile_.empty()) {
                std::string trimmed;
                {
                    std::ifstream requestInput(restoreRequestFile_,
                                               std::ios::binary);
                    if (requestInput) {
                        const std::string token(
                            (std::istreambuf_iterator<char>(requestInput)),
                            std::istreambuf_iterator<char>());
                        trimmed = std::string(trimLiveStateText(token));
                    }
                }
                if (!trimmed.empty()) {
                    if (trimmed != lastRestoreRequestToken_) {
                        lastRestoreRequestToken_ = trimmed;
                        restoreRequested = true;
                    }
                    // Close the input above first: Windows refuses to delete a
                    // file that still has an open handle.
                    std::error_code removeError;
                    std::filesystem::remove(restoreRequestFile_, removeError);
                }
            }
            LightbarLiveState snapshot;
            const bool snapshotRead = readLiveStateFile(liveStateFile_, snapshot);
            nextLivePoll =
                std::chrono::steady_clock::now() + kLiveStatePollInterval;
            bool restoreOriginal = false;
            if (snapshotRead) {
                {
                    std::lock_guard lock(mutex_);
                    applyLiveStateLocked(snapshot, restoreOriginal);
                }
            }
            if (restoreRequested) {
                std::lock_guard lock(mutex_);
                restoreOriginal =
                    reapplyPolicyAfterTestLocked() || restoreOriginal;
            }
            if (restoreOriginal) {
                std::string restoreError;
                if (!restoreOriginalLighting(restoreError)) {
                    recordFailure(std::move(restoreError));
                    running_.store(false, std::memory_order_relaxed);
                    break;
                }
                originalRestores_.fetch_add(
                    1, std::memory_order_release);
            }
        }

        std::uint8_t r = 0;
        std::uint8_t g = 0;
        std::uint8_t b = 0;
        std::optional<LightbarPalette> palette;
        bool shouldWrite = false;
        bool checkDrift = false;

        {
            std::unique_lock lock(mutex_);
            auto waitDeadline = cycle_.deadline();
            if (!liveStateFile_.empty()) {
                waitDeadline = (std::min)(waitDeadline, nextLivePoll);
            }
            if ((protectTarget_ || (!apex6_ && cycle_.palette())) && hasWritten_ && hasTarget_) {
                waitDeadline = (std::min)(waitDeadline, nextDriftCheck);
            }
            // An unconfirmed second color changes the wake time even though
            // the first color is still the correct output.
            const auto ready = [this, waitDeadline] {
                return !running_.load(std::memory_order_relaxed) ||
                    cycle_.deadline() < waitDeadline || needsWriteLocked();
            };
            if (waitDeadline != std::chrono::steady_clock::time_point::max()) {
                cv_.wait_until(lock, waitDeadline, ready);
            } else {
                cv_.wait(lock, ready);
            }

            if (!running_.load(std::memory_order_relaxed)) {
                break;
            }

            if (!liveStateFile_.empty() &&
                std::chrono::steady_clock::now() >= nextLivePoll) {
                // Let the outer loop poll the live state file before taking a
                // target snapshot, so a stale write cannot win over new policy.
                continue;
            }

            const auto nextSend = lastSend + kMinInterval;
            if (std::chrono::steady_clock::now() < nextSend) {
                cv_.wait_until(lock, nextSend, [this] {
                    return !running_.load(std::memory_order_relaxed);
                });
                if (!running_.load(std::memory_order_relaxed)) {
                    break;
                }
            }

            if (!liveStateFile_.empty() &&
                std::chrono::steady_clock::now() >= nextLivePoll) {
                // The live policy deadline passed while waiting for the write
                // pacing interval; poll before writing the stale target.
                continue;
            }

            cycle_.expire(std::chrono::steady_clock::now());
            palette = cycle_.palette();
            const auto solid = cycle_.solidTarget({targetRed_, targetGreen_, targetBlue_});
            r = solid.red;
            g = solid.green;
            b = solid.blue;
            shouldWrite = needsWriteLocked();
            if (writeRequests_ != acknowledgedWriteRequests_) {
                acknowledgedWriteRequests_ = writeRequests_;
            }
            if (shouldWrite) {
                nextDriftCheck =
                    std::chrono::steady_clock::now() + kDriftCheckInterval;
            } else if ((protectTarget_ || (!apex6_ && palette)) && hasWritten_ && hasTarget_ &&
                       std::chrono::steady_clock::now() >= nextDriftCheck) {
                checkDrift = true;
                nextDriftCheck =
                    std::chrono::steady_clock::now() + kDriftCheckInterval;
            }
        }

        if (shouldWrite) {
            if (apex6_ && writes_.load(std::memory_order_relaxed) >= Apex6StoredWriteLimit) {
                std::cerr << "[lightbar] Apex 6 Pro stored write limit reached ("
                          << Apex6StoredWriteLimit
                          << "); keeping the current lightbar color until the session ends."
                          << std::endl;
                running_.store(false, std::memory_order_relaxed);
                break;
            }
            std::string err;
            const auto writeStartedAt = std::chrono::steady_clock::now();
            if (apex6_ ? writeApex6Color(r, g, b, palette, err)
                       : writeApex5Color(r, g, b, palette, err)) {
                const auto writeMilliseconds =
                    std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - writeStartedAt).count();
                std::lock_guard lock(mutex_);
                if (palette != writtenPalette_) {
                    std::cout << "[lightbar] " << (apex6_ ? "Apex 6 Pro" : "Apex 5")
                              << " game gradient " << (palette ? "on" : "off");
                    if (palette) {
                        for (const auto& color : *palette) {
                            std::cout << " RGB(" << unsigned(color.red) << ","
                                      << unsigned(color.green) << ","
                                      << unsigned(color.blue) << ")";
                        }
                    }
                    std::cout << std::endl;
                }
                writtenPalette_ = palette;
                writtenRed_ = r;
                writtenGreen_ = g;
                writtenBlue_ = b;
                hasWritten_ = true;
                lastWriteMilliseconds_ = static_cast<std::uint64_t>((std::max)(0LL, writeMilliseconds));
                maximumWriteMilliseconds_ =
                    (std::max)(maximumWriteMilliseconds_, lastWriteMilliseconds_);
                const auto writeCount =
                    writes_.fetch_add(1, std::memory_order_relaxed) + 1;
                if (apex6_ && (writeCount == 1 || writeCount % 250 == 0)) {
                    std::cerr << "[lightbar] Apex 6 Pro stored writes: "
                              << writeCount << "/" << Apex6StoredWriteLimit
                              << std::endl;
                }
                lastSend = std::chrono::steady_clock::now();
                nextDriftCheck =
                    std::chrono::steady_clock::now() + kDriftCheckInterval;
            } else {
                recordFailure(std::move(err));
                running_.store(false, std::memory_order_relaxed);
                break;
            }
        } else if (checkDrift) {
            // Space Station (or another HID writer) may change the lightbar.
            // Re-assert protected static targets and Apex 5 gradients only
            // when the device actually diverged.
            if (targetDrifted(r, g, b)) {
                std::lock_guard lock(mutex_);
                ++writeRequests_;
                driftRestores_.fetch_add(1, std::memory_order_relaxed);
                if (palette) {
                    std::cout << "[lightbar] Apex 5 game gradient overwritten; restoring"
                              << std::endl;
                }
            }
        }
    }
}

bool LightbarBridge::targetDrifted(std::uint8_t r, std::uint8_t g,
                                   std::uint8_t b) {
    if (writes_.load(std::memory_order_relaxed) == 0) return false;
    std::string error;
    if (apex6_) {
        if (apex6WrittenRam_.empty()) return false;
        std::vector<std::uint8_t> current;
        if (!device_.readApex6Ram(flydigi::apex6::kRamLighting, current,
                                  error)) {
            return false;
        }
        return current != apex6WrittenRam_;
    }
    std::array<std::uint8_t, flydigi::kRgbConfigSize> current{};
    if (!device_.readRgbConfig(slot_, current, error)) return false;
    if (writtenPalette_) return current != workingConfig_;
    if (current[flydigi::kRgbBrightnessOffset] != brightness()) return true;
    if (current[3] != 0 || current[4] != 9 || current[5] != 1) return true;
    for (std::size_t offset = 20; offset + 2 < current.size(); offset += 3) {
        if (current[offset] != r || current[offset + 1] != g ||
            current[offset + 2] != b) {
            return true;
        }
    }
    return false;
}

bool LightbarBridge::writeApex5Color(
    std::uint8_t r, std::uint8_t g, std::uint8_t b,
    const std::optional<LightbarPalette>& palette, std::string& error) {
    constexpr std::size_t kHeaderSize = 20;
    auto loaded = workingConfig_;
    loaded[2] = 1;
    loaded[3] = 0;
    // Eight frames at period 2 give a symmetric 16-tick cycle, the nearest
    // even-length cycle to the requested 15 ticks at this frame period.
    loaded[4] = palette ? 7 : 9;
    loaded[5] = palette ? 2 : 1;
    loaded[flydigi::kRgbBrightnessOffset] = brightness();
    loaded[7] = static_cast<std::uint8_t>(flydigi::kApex5LedCount);
    loaded[8] = palette ? 3 : 4;
    loaded[9] = 0;
    std::fill(loaded.begin() + 10, loaded.begin() + kHeaderSize,
              std::uint8_t{0xFF});
    constexpr std::size_t kFrameCount = 10;
    constexpr std::size_t kFrameSize = flydigi::kApex5LedCount * 3;
    static_assert(kHeaderSize + kFrameCount * kFrameSize == flydigi::kRgbConfigSize);
    for (std::size_t frame = 0; frame < kFrameCount; ++frame) {
        LightbarColor color{r, g, b};
        if (palette) {
            // Fade each color to black before the next color lights up.
            // Never mix the two RGB triples (red + blue would become purple).
            constexpr std::array<unsigned, 8> levels{100, 50, 0, 50, 100, 50, 0, 50};
            const auto phase = frame % levels.size();
            const auto scale = [level = levels[phase]](unsigned channel) {
                return static_cast<std::uint8_t>((channel * level + 50) / 100);
            };
            const auto& base = (*palette)[phase >= 3 && phase <= 6 ? 1 : 0];
            color = {scale(base.red), scale(base.green), scale(base.blue)};
        }
        for (std::size_t led = 0; led < flydigi::kApex5LedCount; ++led) {
            const auto offset = kHeaderSize + frame * kFrameSize + led * 3;
            loaded[offset] = color.red;
            loaded[offset + 1] = color.green;
            loaded[offset + 2] = color.blue;
        }
    }
    if (!device_.writeRgbConfig(slot_, loaded, error)) {
        return false;
    }
    workingConfig_ = loaded;

    auto visible = workingConfig_;
    visible[2] = 0;
    if (!device_.writeRgbConfigRange(slot_, 0, 1, visible, error)) {
        return false;
    }
    workingConfig_ = visible;
    return true;
}

void LightbarBridge::recordFailure(std::string error) noexcept {
    writeFailures_.fetch_add(1, std::memory_order_relaxed);
    failed_.store(true, std::memory_order_relaxed);
    std::lock_guard lock(errorMutex_);
    error_ = std::move(error);
}

bool LightbarBridge::failed() const noexcept {
    return failed_.load(std::memory_order_relaxed);
}

std::string LightbarBridge::error() const {
    std::lock_guard lock(errorMutex_);
    return error_;
}

std::uint8_t LightbarBridge::brightness() const noexcept {
    // The Tray slider is the actual LED brightness. Keeping the Space Station
    // value as a hidden cap made a dimmed profile (for example 28% on an
    // APEX 5) look almost unlit even when the slider was at 100%.
    return maxBrightness_;
}

std::uint8_t LightbarBridge::storedBrightness() const noexcept {
    return storedBrightness_;
}

std::uint8_t LightbarBridge::maxBrightness() const noexcept {
    return maxBrightness_;
}

LightbarBridgeStats LightbarBridge::stats() const noexcept {
    std::lock_guard lock(mutex_);
    LightbarBridgeStats result{};
    result.updates = updates_.load(std::memory_order_relaxed);
    result.writes = writes_.load(std::memory_order_relaxed);
    result.deduplicated = deduplicated_.load(std::memory_order_relaxed);
    result.driftRestores = driftRestores_.load(std::memory_order_relaxed);
    result.originalRestores =
        originalRestores_.load(std::memory_order_acquire);
    result.livePolicyUpdates =
        livePolicyUpdates_.load(std::memory_order_relaxed);
    result.writeFailures = writeFailures_.load(std::memory_order_relaxed);
    result.lastWriteMilliseconds = lastWriteMilliseconds_;
    result.maximumWriteMilliseconds = maximumWriteMilliseconds_;
    return result;
}

std::filesystem::path LightbarBridge::apex6BackupPath() {
    std::filesystem::path base;
#ifdef _WIN32
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, "LOCALAPPDATA") == 0 && value) {
        base = value;
        std::free(value);
    }
#else
    if (const char* home = std::getenv("HOME")) base = std::filesystem::path(home) / ".local" / "share";
#endif
    if (base.empty()) return {};
    return base / "ApexSenseBridge" / "apex6_led_backup.bin";
}

bool LightbarBridge::initializeApex6(std::string& error) {
    namespace apex6 = flydigi::apex6;
    apex6BackupFile_ = apex6BackupPath();
    if (apex6BackupFile_.empty()) {
        error = "Could not locate a folder for the Apex 6 Pro lighting backup.";
        return false;
    }
    std::vector<std::uint8_t> current;
    if (!device_.readApex6Ram(apex6::kRamLighting, current, error)) {
        error = "Could not read the Apex 6 Pro lighting configuration: " + error;
        return false;
    }
    if (!apex6::parseLightingRam(current)) {
        error = "The Apex 6 Pro lighting configuration has an unknown format; it was left untouched.";
        return false;
    }

    std::error_code fileError;
    if (std::filesystem::exists(apex6BackupFile_, fileError)) {
        std::vector<std::uint8_t> stale;
        {
            std::ifstream input(apex6BackupFile_, std::ios::binary);
            stale.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
        }
        if (stale.size() <= apex6::kRamMaximumSize && apex6::parseLightingRam(stale)) {
            if (stale != current) {
                if (!device_.writeApex6Ram(apex6::kRamLighting, stale, error)) {
                    error = "Could not restore the Apex 6 Pro lighting left by a previous session: " + error;
                    return false;
                }
                current = stale;
            }
        }
        std::filesystem::remove(apex6BackupFile_, fileError);
    }

    std::filesystem::create_directories(apex6BackupFile_.parent_path(), fileError);
    {
        std::ofstream output(apex6BackupFile_, std::ios::binary | std::ios::trunc);
        output.write(reinterpret_cast<const char*>(current.data()),
                     static_cast<std::streamsize>(current.size()));
        if (!output) {
            error = "Could not save the Apex 6 Pro lighting backup; the lighting was left untouched.";
            return false;
        }
    }

    const auto config = apex6::parseLightingRam(current);
    apex6Backup_ = std::move(current);
    apex6Vibration_ = config && config->vibration;
    storedBrightness_ = (std::min)(
        static_cast<std::uint8_t>(config && config->brightness ? *config->brightness : 100),
        std::uint8_t{100});
    return true;
}

bool LightbarBridge::writeApex6Color(
    std::uint8_t r, std::uint8_t g, std::uint8_t b,
    const std::optional<LightbarPalette>& palette, std::string& error) {
    namespace apex6 = flydigi::apex6;
    const auto rgb = [](LightbarColor c) {
        return std::array{c.red, c.green, c.blue};
    };
    const auto ram = palette
        ? apex6::buildFadeThroughBlackLightingRam(rgb((*palette)[0]), rgb((*palette)[1]),
                                                 brightness(), kApex6GradientSpeed, apex6Vibration_)
        : apex6::buildSolidLightingRam(r, g, b, brightness(), apex6Vibration_);
    apex6Dirty_ = true;
    if (device_.writeApex6Ram(apex6::kRamLighting, ram, error)) {
        apex6WrittenRam_ = ram;
        return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    error.clear();
    if (device_.writeApex6Ram(apex6::kRamLighting, ram, error)) {
        apex6WrittenRam_ = ram;
        return true;
    }
    return false;
}

void LightbarBridge::restoreApex6() {
    namespace apex6 = flydigi::apex6;
    std::error_code fileError;
    if (!apex6Dirty_) {
        std::filesystem::remove(apex6BackupFile_, fileError);
        return;
    }
    std::string error;
    for (int attempt = 0; attempt < 3; ++attempt) {
        error.clear();
        std::vector<std::uint8_t> readBack;
        if (device_.writeApex6Ram(apex6::kRamLighting, apex6Backup_, error) &&
            device_.readApex6Ram(apex6::kRamLighting, readBack, error) &&
            readBack == apex6Backup_) {
            std::filesystem::remove(apex6BackupFile_, fileError);
            return;
        }
        if (error.empty()) error = "The restored Apex 6 Pro lighting did not read back identically.";
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }
    recordFailure("Could not restore the Apex 6 Pro lighting (the backup stays in " +
                  apex6BackupFile_.string() + " and is restored by the next session): " + error);
}
} // namespace asb::dualsense
