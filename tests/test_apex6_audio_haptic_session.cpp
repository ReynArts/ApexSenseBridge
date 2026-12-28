#ifdef NDEBUG
#undef NDEBUG
#endif

#include "dualsense/Apex6AudioHapticSession.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace asb::dualsense;
using namespace std::chrono_literals;
using Clock = Apex6HapticArbiter::Clock;

DualSenseFeedback waveform(std::uint32_t sequence, std::int16_t value, bool wide = false) {
    DualSenseFeedback feedback{};
    feedback.kind = wide ? FeedbackKind::AudioHapticWaveform2k : FeedbackKind::AudioHapticWaveform;
    feedback.audioSequence = sequence;
    if (wide) feedback.leftHapticSamples2k.fill(value);
    else feedback.leftHapticSamples.fill(value);
    return feedback;
}

struct Output {
    std::mutex mutex;
    std::vector<DualSenseFeedback> received;

    Apex6HapticArbiter::Sink sink() {
        return [this](const DualSenseFeedback& feedback) {
            std::lock_guard lock(mutex);
            received.push_back(feedback);
        };
    }
    std::size_t size() {
        std::lock_guard lock(mutex);
        return received.size();
    }
    DualSenseFeedback last() {
        std::lock_guard lock(mutex);
        return received.back();
    }
};

void testNativePassesUnchanged() {
    Output output;
    Apex6HapticArbiter arbiter(output.sink());
    const auto now = Clock::now();
    for (const std::uint32_t sequence : {0xFFFFFFFEU, 0xFFFFFFFFU, 0U, 0U, 0xFFFFFFFFU, 5U}) {
        arbiter.native(waveform(sequence, 4000), now);
        assert(output.last().audioSequence == sequence);
    }
    arbiter.translated(waveform(1, 4000), now);
    assert(output.size() == 6);
    DualSenseFeedback report{};
    arbiter.native(report, now);
    assert(output.size() == 7 && output.last().kind == FeedbackKind::HidOutput);
}

void testTranslationReplacesSilentStream() {
    Output output;
    Apex6HapticArbiter arbiter(output.sink());
    auto now = Clock::now();
    arbiter.native(waveform(100, 0), now);
    arbiter.beginTranslation();
    arbiter.translated(waveform(1, 9000), now);
    assert(output.size() == 2 && output.last().audioSequence == 101);
    arbiter.native(waveform(101, 0, true), now);
    arbiter.native(waveform(102, 50), now);
    assert(output.size() == 2);
    arbiter.translated(waveform(2, 9000), now);
    assert(output.last().audioSequence == 102);
    now += 300ms;
    arbiter.native(waveform(103, 0), now);
    assert(output.size() == 4 && output.last().audioSequence == 103);
    arbiter.endTranslation();
    arbiter.native(waveform(104, 0), now);
    assert(output.last().audioSequence == 104);
}

void testGameHapticsWin() {
    Output output;
    Apex6HapticArbiter arbiter(output.sink());
    auto now = Clock::now();
    arbiter.beginTranslation();
    arbiter.translated(waveform(1, 9000), now);
    arbiter.native(waveform(500, 6000, true), now);
    assert(output.size() == 2 && output.last().kind == FeedbackKind::AudioHapticWaveform2k);
    assert(output.last().audioSequence == 2);
    arbiter.translated(waveform(2, 9000), now + 1s);
    assert(output.size() == 2);
    assert(!arbiter.gameOwnsHaptics());
    arbiter.translated(waveform(3, 9000), now + 2100ms);
    assert(output.size() == 3 && output.last().audioSequence == 3);
    for (unsigned index = 1; index < Apex6HapticArbiter::kGameHapticBlocks; ++index) {
        arbiter.native(waveform(500 + index, 6000), now + 3s);
    }
    assert(arbiter.gameOwnsHaptics());
    assert(arbiter.gameHapticPeak() == 6000);
    const auto before = output.size();
    arbiter.translated(waveform(4, 9000), now + 22s);
    assert(output.size() == before);
    arbiter.native(waveform(700, 0), now + 22s);
    assert(output.size() == before + 1);
    arbiter.beginTranslation();
    assert(!arbiter.gameOwnsHaptics());
}

void testTheTranslationComesBackAfterGameHaptics() {
    Output output;
    Apex6HapticArbiter arbiter(output.sink());
    auto now = Clock::now();
    std::uint32_t sequence = 0;
    arbiter.beginTranslation();
    const auto play = [&](unsigned blocks) {
        for (unsigned index = 0; index < blocks; ++index) {
            now += 8ms;
            arbiter.native(waveform(++sequence, 6000), now);
        }
    };
    for (unsigned hit = 0; hit < 40; ++hit) {
        play(Apex6HapticArbiter::kGameHapticBlocks / 5);
        assert(!arbiter.gameOwnsHaptics(now));
        now += Apex6HapticArbiter::kGameHapticGap;
    }

    play(Apex6HapticArbiter::kGameHapticBlocks);
    assert(arbiter.gameOwnsHaptics(now));
    arbiter.endTranslation();
    now += Apex6HapticArbiter::kGameHapticSilence - 1s;
    assert(arbiter.gameOwnsHaptics(now));
    play(1);
    now += Apex6HapticArbiter::kGameHapticSilence - 1s;
    assert(arbiter.gameOwnsHaptics(now));
    now += 1s;
    assert(!arbiter.gameOwnsHaptics(now));

    arbiter.beginTranslation();
    const auto before = output.size();
    arbiter.translated(waveform(1, 9000), now);
    assert(output.size() == before + 1);
}

void testRumbleMovesToTheTranslation() {
    Output output;
    Apex6HapticArbiter arbiter(output.sink());
    auto now = Clock::now();
    DualSenseFeedback report{};
    report.enableBits1 = 0x0D;
    report.rumbleLeft = 200;
    report.rumbleRight = 90;
    report.leftTriggerEffect[0] = 0x26;
    arbiter.beginTranslation();
    arbiter.native(report, now);
    assert(output.last().rumbleLeft == 200);
    arbiter.translated(waveform(1, 9000), now);
    assert(output.size() == 3);
    assert(output.received[1].requestsRumbleUpdate() && !output.received[1].hasRumble());
    assert(!output.received[1].hasTriggerEffect() && output.received[1].enableBits1 == 0x01);
    arbiter.native(report, now);
    assert(output.last().rumbleLeft == 0 && output.last().rumbleRight == 0);
    assert(output.last().enableBits1 == 0x0D && output.last().leftTriggerEffect[0] == 0x26);
    arbiter.refresh(now + 100ms);
    assert(output.size() == 4);
    arbiter.refresh(now + 1s);
    assert(output.size() == 5 && output.last().rumbleLeft == 200 && output.last().rumbleRight == 90);
    arbiter.translated(waveform(2, 9000), now + 1s);
    assert(output.size() == 7 && !output.received[5].hasRumble());
    arbiter.native(waveform(900, 6000), now + 1s);
    assert(output.size() == 9 && output.received[7].rumbleLeft == 200);
    arbiter.translated(waveform(3, 9000), now + 4s);
    assert(output.size() == 11 && !output.received[9].hasRumble());
    arbiter.endTranslation();
    assert(output.size() == 12 && output.last().rumbleLeft == 200);
    report.rumbleLeft = report.rumbleRight = 0;
    arbiter.native(report, now + 4s);
    arbiter.beginTranslation();
    arbiter.translated(waveform(4, 9000), now + 4s);
    arbiter.endTranslation();
    assert(output.size() == 14);
}

std::vector<std::uint8_t> openModel() {
    std::vector<std::uint8_t> bytes{'A', 'S', 'B', 'E'};
    const auto word = [&bytes](std::uint32_t value) {
        for (int shift = 0; shift < 32; shift += 8) bytes.push_back(static_cast<std::uint8_t>(value >> shift));
    };
    const auto real = [&word](float value) { word(std::bit_cast<std::uint32_t>(value)); };
    constexpr std::uint32_t kProjection = 2;
    constexpr std::uint32_t kHidden = 2;
    constexpr std::uint32_t kOutputs = 2;
    for (const std::uint32_t value : {1U, 128U, kProjection, kHidden, kOutputs}) word(value);
    real(0.0F);
    real(1.0F);
    constexpr std::size_t kWeights = kProjection * 128 + kProjection + 3 * kHidden * kProjection +
                                     3 * kHidden * kHidden + 6 * kHidden + kOutputs * kHidden;
    for (std::size_t index = 0; index < kWeights; ++index) real(0.0F);
    real(8.0F);
    real(8.0F);
    return bytes;
}

struct FakeAudio {
    std::atomic_bool running{false};
    std::atomic_bool exited{false};
    std::atomic_bool refuse{false};
    std::atomic_uint starts{0};
    std::atomic_uint stops{0};
    std::atomic_uint32_t process{0};
    std::mutex mutex;
    GameAudioSource::Handler handler;

    void play(double seconds, double level) {
        std::vector<float> samples(960);
        const auto packets = static_cast<int>(seconds * 100.0);
        for (int packet = 0; packet < packets; ++packet) {
            for (std::size_t frame = 0; frame < 480; ++frame) {
                const double time = static_cast<double>(packet * 480 + static_cast<int>(frame)) / 48000.0;
                const double beat = std::fmod(time, 0.5);
                const double value = level * std::exp(-beat * 20.0) * std::sin(2.0 * 3.14159265 * 60.0 * time);
                samples[frame * 2] = static_cast<float>(value);
                samples[frame * 2 + 1] = static_cast<float>(value);
            }
            std::lock_guard lock(mutex);
            if (handler) handler(samples.data(), 480);
        }
    }
};

class FakeSource final : public GameAudioSource {
public:
    explicit FakeSource(std::shared_ptr<FakeAudio> audio) : audio_(std::move(audio)) {}
    bool start(std::uint32_t processId, Handler handler, std::string& error) override {
        ++audio_->starts;
        if (audio_->refuse) {
            error = "refused";
            return false;
        }
        std::lock_guard lock(audio_->mutex);
        audio_->handler = std::move(handler);
        audio_->process = processId;
        audio_->exited = false;
        audio_->running = true;
        return true;
    }
    void stop() noexcept override {
        std::lock_guard lock(audio_->mutex);
        audio_->handler = nullptr;
        audio_->running = false;
        ++audio_->stops;
    }
    bool running() const noexcept override { return audio_->running; }
    bool processExited() const noexcept override { return audio_->exited; }
    std::string error() const override { return audio_->exited ? std::string() : std::string("lost"); }

private:
    std::shared_ptr<FakeAudio> audio_;
};

template <typename Condition>
bool eventually(Condition condition) {
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (std::chrono::steady_clock::now() < deadline) {
        if (condition()) return true;
        std::this_thread::sleep_for(2ms);
    }
    return condition();
}

void testSessionFollowsTheGame() {
    Output output;
    auto audio = std::make_shared<FakeAudio>();
    Apex6AudioHapticSession session(output.sink(), openModel(),
                                    [audio] { return std::make_unique<FakeSource>(audio); }, {}, 20ms);
    const auto state = [&](Apex6AudioHapticState wanted) {
        return eventually([&] { return session.status().state == wanted; });
    };
    assert(session.status() == Apex6AudioHapticStatus{});
    Apex6AudioHapticSettings settings;
    settings.processId = 40;
    session.update(settings);
    std::this_thread::sleep_for(20ms);
    assert(audio->starts == 0);

    settings.processId = 0;
    settings.enabled = true;
    session.update(settings);
    assert(state(Apex6AudioHapticState::WaitingForGame));

    settings.processId = 40;
    session.update(settings);
    assert(state(Apex6AudioHapticState::Listening));
    assert(audio->process == 40U && session.status().processId == 40U);
    audio->play(1.2, 0.5);
    const auto felt = [&] {
        std::lock_guard lock(output.mutex);
        for (const auto& feedback : output.received) {
            for (const auto sample : feedback.leftHapticSamples) {
                if (sample != 0) return true;
            }
        }
        return false;
    };
    assert(felt());

    audio->exited = true;
    audio->running = false;
    assert(state(Apex6AudioHapticState::WaitingForGame));
    const auto starts = audio->starts.load();
    std::this_thread::sleep_for(300ms);
    assert(audio->starts == starts);

    settings.processId = 44;
    session.update(settings);
    assert(state(Apex6AudioHapticState::Listening) && audio->process == 44U);
    audio->play(0.1, 0.5);
    for (std::uint32_t index = 0; index <= Apex6HapticArbiter::kGameHapticBlocks; ++index) {
        session.native(waveform(index, 8000));
    }
    assert(state(Apex6AudioHapticState::GameHaptics) && !audio->running);

    settings.processId = 48;
    session.update(settings);
    assert(state(Apex6AudioHapticState::Listening));
    settings.enabled = false;
    session.update(settings);
    assert(state(Apex6AudioHapticState::Off) && !audio->running);

    audio->refuse = true;
    settings.enabled = true;
    session.update(settings);
    assert(state(Apex6AudioHapticState::Failed));
    audio->refuse = false;
    assert(state(Apex6AudioHapticState::Listening));
    audio->running = false;
    assert(eventually([&] { return audio->running.load(); }));
    session.stop();
    assert(!audio->running && session.status().state == Apex6AudioHapticState::Off);
    session.native(waveform(900, 8000));
    session.update({});
}

std::vector<int> renderStrength(unsigned strength, unsigned delayMs) {
    Output output;
    auto audio = std::make_shared<FakeAudio>();
    Apex6AudioHapticSession session(output.sink(), openModel(),
                                    [audio] { return std::make_unique<FakeSource>(audio); });
    Apex6AudioHapticSettings settings;
    settings.enabled = true;
    settings.processId = 8;
    settings.strengthPercent = strength;
    settings.delayMs = delayMs;
    session.update(settings);
    assert(eventually([&] { return session.status().state == Apex6AudioHapticState::Listening; }));
    audio->play(1.5, 0.3);
    session.stop();
    std::vector<int> samples;
    for (const auto& feedback : output.received) {
        if (feedback.kind != FeedbackKind::AudioHapticWaveform) continue;
        for (const auto sample : feedback.leftHapticSamples) samples.push_back(sample);
    }
    return samples;
}

void testStrengthAndDelay() {
    const auto normal = renderStrength(100, 104);
    const auto half = renderStrength(50, 104);
    const auto none = renderStrength(0, 104);
    const auto late = renderStrength(100, 200);
    assert(normal.size() == half.size() && normal.size() == none.size());
    assert(late.size() == normal.size());
    bool active = false;
    for (std::size_t index = 0; index < normal.size(); ++index) {
        assert(std::abs(half[index] * 2 - normal[index]) <= 2 && none[index] == 0);
        if (index < 104) assert(normal[index] == 0);
        if (index + 96 < late.size()) assert(late[index + 96] == normal[index]);
        active = active || normal[index] != 0;
    }
    assert(active);
}

struct Felt {
    std::vector<int> samples;
    unsigned directRumble = 0;
};

Felt playRumble(bool keep, bool rumble) {
    Output output;
    auto audio = std::make_shared<FakeAudio>();
    Apex6AudioHapticSession session(output.sink(), openModel(),
                                    [audio] { return std::make_unique<FakeSource>(audio); });
    Apex6AudioHapticSettings settings;
    settings.enabled = true;
    settings.processId = 8;
    settings.keepGameVibration = keep;
    session.update(settings);
    assert(eventually([&] { return session.status().state == Apex6AudioHapticState::Listening; }));
    DualSenseFeedback report{};
    report.enableBits1 = 0x03;
    audio->play(0.2, 0.0);
    report.rumbleLeft = rumble ? 220 : 0;
    session.native(report);
    std::this_thread::sleep_for(20ms);
    audio->play(0.12, 0.0);
    report.rumbleLeft = 0;
    session.native(report);
    std::this_thread::sleep_for(20ms);
    audio->play(0.5, 0.0);
    session.stop();
    Felt felt;
    for (const auto& feedback : output.received) {
        if (feedback.hasRumble()) ++felt.directRumble;
        if (feedback.kind != FeedbackKind::AudioHapticWaveform) continue;
        for (const auto sample : feedback.leftHapticSamples) felt.samples.push_back(sample);
    }
    return felt;
}

void testGameRumbleIsPlayedWithTheSound() {
    const auto kept = playRumble(true, true);
    assert(kept.directRumble == 0);
    std::size_t first = kept.samples.size();
    std::size_t last = 0;
    int highest = 0;
    for (const auto sample : kept.samples) highest = (std::max)(highest, std::abs(sample));
    for (std::size_t index = 0; index < kept.samples.size(); ++index) {
        if (std::abs(kept.samples[index]) * 5 < highest) continue;
        first = (std::min)(first, index);
        last = index;
    }
    assert(highest > 8000);
    assert(first >= 190 + 104 && first < 230 + 104);
    assert(last > first + 80 && last < first + 220);
    for (const auto& silent : {playRumble(false, true), playRumble(true, false)}) {
        assert(silent.directRumble == 0);
        for (const auto sample : silent.samples) assert(sample == 0);
    }
}

void testMissingModel() {
    for (const auto& model : {std::vector<std::uint8_t>{}, std::vector<std::uint8_t>(64, 7)}) {
        Output output;
        auto audio = std::make_shared<FakeAudio>();
        Apex6AudioHapticSession session(output.sink(), model,
                                        [audio] { return std::make_unique<FakeSource>(audio); });
        Apex6AudioHapticSettings settings;
        settings.enabled = true;
        settings.processId = 8;
        session.update(settings);
        assert(session.status().state == Apex6AudioHapticState::ModelMissing);
        std::this_thread::sleep_for(20ms);
        assert(audio->starts == 0);
        session.native(waveform(7, 8000));
        assert(output.size() == 1 && output.last().audioSequence == 7);
        settings.enabled = false;
        session.update(settings);
        assert(session.status().state == Apex6AudioHapticState::Off);
    }
}

void testFeltSettings() {
    const auto config = apex6AudioHapticConfig({});
    assert(config.haptics.translator.eventFocus == 5.0 && config.haptics.translator.eventReleaseFocus == 2.0);
    assert(config.haptics.makeup.initialGain == 4.0 && config.haptics.makeup.maximumGain == 12.0);
    assert(config.haptics.makeup.targetRms == 0.4 && config.gate.delayMs == 104.0 && config.gate.floor == 0.0);
    assert(config.gate.rhythmStrength == 0.8 && config.gate.rhythmScore == 0.6);
}

} // namespace

int main() {
    testNativePassesUnchanged();
    testTranslationReplacesSilentStream();
    testGameHapticsWin();
    testTheTranslationComesBackAfterGameHaptics();
    testRumbleMovesToTheTranslation();
    testGameRumbleIsPlayedWithTheSound();
    testMissingModel();
    testFeltSettings();
    testStrengthAndDelay();
    testSessionFollowsTheGame();
    return 0;
}
