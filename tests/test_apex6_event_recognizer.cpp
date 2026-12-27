#ifdef NDEBUG
#undef NDEBUG
#endif

#include "dualsense/Apex6RecognizedHaptics.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace {

using namespace asb::dualsense;

constexpr std::size_t kProjection = 4;
constexpr std::size_t kHidden = 3;
constexpr std::size_t kOutputs = 2;

void word(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) bytes.push_back(static_cast<std::uint8_t>(value >> shift));
}

void real(std::vector<std::uint8_t>& bytes, float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    word(bytes, bits);
}

std::vector<std::uint8_t> model(float weight, float finalBias) {
    std::vector<std::uint8_t> bytes{'A', 'S', 'B', 'E'};
    for (const std::uint32_t value : {1U, 128U, static_cast<std::uint32_t>(kProjection),
                                      static_cast<std::uint32_t>(kHidden), static_cast<std::uint32_t>(kOutputs)}) {
        word(bytes, value);
    }
    real(bytes, -3.0F);
    real(bytes, 2.0F);
    const std::size_t weights = kProjection * 128 + kProjection + 3 * kHidden * kProjection + 3 * kHidden * kHidden +
                                6 * kHidden + kOutputs * kHidden;
    for (std::size_t index = 0; index < weights; ++index) {
        real(bytes, weight * std::sin(static_cast<float>(index) * 0.7F));
    }
    real(bytes, 0.0F);
    real(bytes, finalBias);
    return bytes;
}

std::vector<std::uint8_t> rhythmModel(float rhythmBias, float actionBias, std::uint32_t rhythmOutput = 0) {
    auto bytes = model(0.0F, actionBias);
    bytes[4] = 2;
    std::vector<std::uint8_t> index;
    word(index, rhythmOutput);
    bytes.insert(bytes.begin() + 32, index.begin(), index.end());
    std::memcpy(bytes.data() + bytes.size() - 8, &rhythmBias, sizeof(rhythmBias));
    return bytes;
}

std::vector<float> noise(std::size_t frames) {
    std::vector<float> samples(frames * 2);
    std::uint32_t state = 1;
    for (auto& sample : samples) {
        state = state * 1664525U + 1013904223U;
        sample = (static_cast<float>(state >> 16) / 65535.0F - 0.5F) * 0.4F;
    }
    return samples;
}

DualSenseFeedback block(std::uint32_t sequence, std::int16_t level) {
    DualSenseFeedback feedback{};
    feedback.kind = FeedbackKind::AudioHapticWaveform;
    feedback.audioSequence = sequence;
    feedback.leftHapticSamples.fill(level);
    feedback.rightHapticSamples.fill(static_cast<std::int16_t>(-level));
    return feedback;
}

void testRejectsBrokenModels() {
    Apex6EventRecognizer recognizer;
    std::string error;
    const auto good = model(0.1F, 0.0F);
    auto truncated = good;
    truncated.pop_back();
    auto foreign = good;
    foreign[0] = 'X';
    auto wide = good;
    wide[18] = 0xFF;
    auto invalid = good;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    std::memcpy(invalid.data() + 40, &nan, sizeof(nan));
    for (const auto& bytes : {std::vector<std::uint8_t>{}, truncated, foreign, wide, invalid}) {
        error.clear();
        assert(!recognizer.parse(bytes, error));
        assert(!error.empty());
        assert(!recognizer.loaded());
    }
    assert(recognizer.parse(good, error));
    assert(recognizer.loaded());
    assert(!recognizer.hasRhythm());
}

void testReadsTheRhythmOutput() {
    Apex6EventRecognizer recognizer;
    std::string error;
    assert(!recognizer.parse(rhythmModel(0.0F, 0.0F, kOutputs - 1), error));
    assert(!recognizer.parse(rhythmModel(0.0F, 0.0F, 0xFFFFFFFFU), error));
    assert(recognizer.parse(rhythmModel(3.0F, -3.0F), error));
    assert(recognizer.hasRhythm());
    std::vector<float> scores;
    std::vector<float> rhythm;
    const auto input = noise(4800);
    recognizer.process(input.data(), 4800, scores, &rhythm);
    assert(!scores.empty() && scores.size() == rhythm.size());
    assert(scores.back() < 0.1F && rhythm.back() > 0.9F);
}

std::vector<int> thumps(const std::vector<float>& beats, float action, std::int16_t level, double strength = 0.8) {
    Apex6EventGateConfig config;
    config.delayMs = 104.0;
    config.floor = 0.0;
    config.rhythmStrength = strength;
    Apex6EventGate gate(config);
    gate.addScores(std::vector<float>(beats.size(), action), beats);
    const auto quiet = block(1, 0);
    const auto rhythm = block(1, level);
    std::vector<int> samples;
    for (std::size_t index = 0; index < beats.size() * 10 / 8; ++index) {
        gate.handle(quiet, [&](const DualSenseFeedback& feedback) {
            samples.insert(samples.end(), feedback.leftHapticSamples.begin(), feedback.leftHapticSamples.end());
        }, &rhythm);
    }
    return samples;
}

int highest(const std::vector<int>& samples) {
    int result = 0;
    for (const int sample : samples) result = (std::max)(result, std::abs(sample));
    return result;
}

void testDetectorCountsEachBeatOnce() {
    const auto count = [](const std::vector<double>& scores) {
        Apex6BeatDetector detector;
        int beats = 0;
        for (const double score : scores) beats += detector.add(score) ? 1 : 0;
        return beats;
    };
    std::vector<double> scores(100, 0.0);
    assert(count(scores) == 0);
    for (const int start : {20, 40, 60}) std::fill_n(scores.begin() + start, 3, 0.9);
    assert(count(scores) == 3);
    std::fill(scores.begin(), scores.end(), 0.9);
    assert(count(scores) == 1);
    std::fill(scores.begin(), scores.end(), 0.0);
    scores[50] = 0.9;
    assert(count(scores) == 0);
}

void testEachBeatPlaysAShortThump() {
    std::vector<float> beats(100, 0.0F);
    std::fill_n(beats.begin() + 40, 3, 1.0F);
    const auto samples = thumps(beats, 0.0F, 4000);
    const auto first = static_cast<std::size_t>(
        std::find_if(samples.begin(), samples.end(), [](int sample) { return sample != 0; }) - samples.begin());
    assert(first >= 330 && first <= 345);
    for (std::size_t index = first + 70; index < samples.size(); ++index) assert(samples[index] == 0);
    assert(highest(samples) > 9000 && highest(samples) < 12000);
}

void testThumpFollowsTheLoudnessOfTheSound() {
    std::vector<float> beats(100, 0.0F);
    std::fill_n(beats.begin() + 40, 3, 1.0F);
    assert(highest(thumps(beats, 0.0F, 0)) == 0);
    assert(highest(thumps(beats, 0.0F, 8000)) > highest(thumps(beats, 0.0F, 2000)) + 4000);
    assert(highest(thumps(beats, 0.0F, 32767)) <= 22706);
    assert(highest(thumps(beats, 1.0F, 8000)) < 10);
    assert(highest(thumps(beats, 0.0F, 8000, 0.0)) == 0);
}

void testLoudSoundWithoutBeatStaysSilent() {
    assert(highest(thumps(std::vector<float>(100, 0.0F), 0.0F, 16000)) == 0);
}

std::vector<DualSenseFeedback> translate(const std::vector<std::uint8_t>& model, double strength) {
    Apex6RecognizedHapticsConfig config;
    config.haptics.translator.eventFocus = 5.0;
    config.gate.delayMs = 40.0;
    config.gate.rhythmStrength = strength;
    Apex6RecognizedHaptics haptics(config);
    std::string error;
    assert(haptics.parse(model, error));
    std::vector<float> input(96000 * 2);
    for (std::size_t frame = 0; frame < 96000; ++frame) {
        const std::size_t beat = frame % 12000;
        const double time = static_cast<double>(beat) / 48000.0;
        const double value = 0.5 * std::exp(-time * 40.0) * std::sin(2.0 * 3.14159265 * 90.0 * time);
        input[frame * 2] = input[frame * 2 + 1] = static_cast<float>(value);
    }
    std::vector<DualSenseFeedback> output;
    for (std::size_t position = 0; position < 96000; position += 480) {
        haptics.process(input.data() + position * 2, 480,
                        [&](const DualSenseFeedback& feedback) { output.push_back(feedback); });
    }
    return output;
}

double energy(const std::vector<DualSenseFeedback>& output) {
    double total = 0.0;
    for (const auto& feedback : output) {
        for (const auto sample : feedback.leftHapticSamples) total += static_cast<double>(sample) * sample;
    }
    return total;
}

void testRhythmIsPlayedOnlyWhenAsked() {
    const auto muted = translate(rhythmModel(6.0F, -6.0F), 0.0);
    const auto plain = translate(model(0.0F, -6.0F), 0.5);
    const auto hooves = translate(rhythmModel(6.0F, -6.0F), 0.5);
    const auto silent = translate(rhythmModel(-6.0F, -6.0F), 0.5);
    assert(energy(muted) == energy(plain) && energy(silent) == energy(plain));
    assert(energy(hooves) > 20.0 * energy(plain));
    std::uint32_t expected = 0;
    bool awake = false;
    for (const auto& feedback : hooves) {
        if (feedback.kind == FeedbackKind::AudioHapticWaveform) assert(feedback.audioSequence == ++expected);
        else awake = true;
    }
    assert(awake && expected > 200);
}

void testScoresDoNotDependOnPacketSize() {
    const auto input = noise(48000);
    std::vector<std::vector<float>> results;
    for (const std::size_t chunk : {std::size_t{480}, std::size_t{7}, std::size_t{48000}}) {
        Apex6EventRecognizer recognizer;
        std::string error;
        assert(recognizer.parse(model(0.3F, 0.0F), error));
        std::vector<float> scores;
        for (std::size_t position = 0; position < 48000; position += chunk) {
            recognizer.process(input.data() + position * 2, (std::min)(chunk, 48000 - position), scores);
        }
        results.push_back(scores);
    }
    assert(results[0].size() == 98);
    assert(results[0] == results[1]);
    assert(results[0] == results[2]);
    assert(*std::max_element(results[0].begin(), results[0].end()) >
           *std::min_element(results[0].begin(), results[0].end()));
}

void testScoreIsReadyInTimeForTheGate() {
    Apex6EventRecognizer recognizer;
    std::string error;
    assert(recognizer.parse(model(0.1F, 0.0F), error));
    std::vector<float> scores;
    const auto input = noise(48 * Apex6EventRecognizer::kAvailableAfterMs);
    recognizer.process(input.data(), input.size() / 2, scores);
    assert(scores.size() == 1);
}

void testInvalidSamplesDoNotSpread() {
    Apex6EventRecognizer recognizer;
    std::string error;
    assert(recognizer.parse(model(0.3F, 0.0F), error));
    auto input = noise(4800);
    input[100] = std::numeric_limits<float>::quiet_NaN();
    std::vector<float> scores;
    recognizer.process(input.data(), 4800, scores);
    assert(!scores.empty());
    for (const float score : scores) assert(std::isfinite(score));
}

std::vector<DualSenseFeedback> play(const Apex6EventGateConfig& config, float score, std::size_t blocks) {
    Apex6EventGate gate(config);
    std::vector<DualSenseFeedback> output;
    gate.addScores(std::vector<float>(blocks, score));
    for (std::size_t index = 0; index < blocks; ++index) {
        gate.handle(block(static_cast<std::uint32_t>(index + 1), 16000),
                    [&](const DualSenseFeedback& feedback) { output.push_back(feedback); });
    }
    return output;
}

void testGateDelaysWithoutLosingOrder() {
    Apex6EventGateConfig config;
    config.delayMs = 60.0;
    const auto output = play(config, 1.0F, 40);
    assert(output.size() == 32);
    for (std::size_t index = 0; index < output.size(); ++index) {
        assert(output[index].audioSequence == index + 1);
        assert(output[index].leftHapticSamples[7] >= 15999);
        assert(output[index].rightHapticSamples[7] <= -15999);
    }
}

void testGateMutesUnwantedSounds() {
    const auto silent = play({}, 0.0F, 60);
    assert(!silent.empty());
    for (const auto& feedback : silent) {
        for (const auto sample : feedback.leftHapticSamples) assert(sample == 0);
    }
    Apex6EventGateConfig config;
    config.floor = 0.05;
    for (const auto& feedback : play(config, 0.0F, 60)) {
        for (const auto sample : feedback.leftHapticSamples) assert(sample >= 799 && sample <= 801);
    }
}

void testGateUsesTheScoreHeardDuringTheDelay() {
    Apex6EventGateConfig config;
    config.delayMs = 104.0;
    Apex6EventGate gate(config);
    std::vector<float> scores(40, 0.0F);
    std::fill(scores.begin() + 7, scores.end(), 1.0F);
    gate.addScores(scores);
    std::vector<std::int16_t> samples;
    for (std::uint32_t index = 0; index < 30; ++index) {
        gate.handle(block(index + 1, 16000), [&](const DualSenseFeedback& feedback) {
            samples.insert(samples.end(), feedback.leftHapticSamples.begin(), feedback.leftHapticSamples.end());
        });
    }
    assert(samples.front() >= 15999);

    Apex6EventGate late(config);
    std::fill(scores.begin(), scores.begin() + 8, 0.0F);
    late.addScores(scores);
    samples.clear();
    late.handle(block(1, 16000), nullptr);
    for (std::uint32_t index = 1; index < 30; ++index) {
        late.handle(block(index + 1, 16000), [&](const DualSenseFeedback& feedback) {
            samples.insert(samples.end(), feedback.leftHapticSamples.begin(), feedback.leftHapticSamples.end());
        });
    }
    assert(samples.front() < 1000);
    assert(samples.back() > 15000);
}

void testGateForwardsTheOtherMessages() {
    Apex6EventGateConfig config;
    config.delayMs = 0.0;
    Apex6EventGate gate(config);
    std::size_t awake = 0;
    std::size_t waveforms = 0;
    const auto sink = [&](const DualSenseFeedback& feedback) {
        if (feedback.kind == FeedbackKind::AudioHaptics) ++awake;
        else ++waveforms;
    };
    DualSenseFeedback message{};
    message.kind = FeedbackKind::AudioHaptics;
    for (std::uint32_t index = 0; index < 5; ++index) {
        gate.handle(message, sink);
        gate.handle(block(index + 1, 1000), sink);
    }
    assert(awake == 5 && waveforms == 5);
}

} // namespace

int main() {
    testRejectsBrokenModels();
    testScoresDoNotDependOnPacketSize();
    testScoreIsReadyInTimeForTheGate();
    testInvalidSamplesDoNotSpread();
    testGateDelaysWithoutLosingOrder();
    testGateMutesUnwantedSounds();
    testGateUsesTheScoreHeardDuringTheDelay();
    testGateForwardsTheOtherMessages();
    testReadsTheRhythmOutput();
    testDetectorCountsEachBeatOnce();
    testEachBeatPlaysAShortThump();
    testThumpFollowsTheLoudnessOfTheSound();
    testLoudSoundWithoutBeatStaysSilent();
    testRhythmIsPlayedOnlyWhenAsked();
    std::puts("apex6 event recognizer: ok");
    return 0;
}
