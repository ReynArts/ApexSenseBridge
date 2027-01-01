#ifdef NDEBUG
#undef NDEBUG
#endif

#include "dualsense/Apex6RecognizedHaptics.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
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
    assert(highest(thumps(beats, 1.0F, 8000)) <= highest(thumps(std::vector<float>(beats.size(), 0.0F), 1.0F, 8000)) + 1);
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

constexpr std::uint32_t kEffectOutputs = 9;

std::vector<std::uint8_t> effectModel(const std::array<float, kEffectOutputs>& biases, std::uint32_t lastEffect = 6,
                                      std::optional<std::uint32_t> secondAction = std::nullopt) {
    std::vector<std::uint8_t> bytes{'A', 'S', 'B', 'E'};
    for (const std::uint32_t value : {secondAction ? 4U : 3U, 128U, static_cast<std::uint32_t>(kProjection),
                                      static_cast<std::uint32_t>(kHidden), kEffectOutputs}) {
        word(bytes, value);
    }
    real(bytes, -3.0F);
    real(bytes, 2.0F);
    word(bytes, 0);
    for (std::uint32_t effect = 1; effect < 6; ++effect) word(bytes, effect);
    word(bytes, lastEffect);
    if (secondAction) word(bytes, *secondAction);
    const std::size_t weights = kProjection * 128 + kProjection + 3 * kHidden * kProjection + 3 * kHidden * kHidden +
                                6 * kHidden + kEffectOutputs * kHidden;
    for (std::size_t index = 0; index < weights; ++index) real(bytes, 0.0F);
    for (const float bias : biases) real(bytes, bias);
    return bytes;
}

void testSecondActionOutputAlsoOpens() {
    const auto sound = noise(4800);
    const auto action = [&](float first, float second) {
        Apex6EventRecognizer recognizer;
        std::string error;
        assert(recognizer.parse(effectModel({-9, -9, -9, -9, -9, -9, -9, second, first}, 6, 7), error));
        assert(recognizer.hasRhythm() && recognizer.hasEffects());
        std::vector<float> scores;
        recognizer.process(sound.data(), 4800, scores);
        assert(!scores.empty());
        return scores[0];
    };
    assert(action(-9, -9) < 0.01F);
    assert(action(9, -9) > 0.99F);
    assert(action(-9, 9) > 0.99F);

    Apex6EventRecognizer broken;
    std::string error;
    assert(!broken.parse(effectModel({}, 6, kEffectOutputs - 1), error));
    auto cut = effectModel({}, 6, 7);
    cut.resize(62);
    assert(!broken.parse(cut, error));
    auto unknown = effectModel({}, 6, 7);
    unknown[4] = 6;
    assert(!broken.parse(unknown, error));
    assert(!broken.loaded());
}

void testReadsTheEffectOutputs() {
    Apex6EventRecognizer recognizer;
    std::string error;
    assert(recognizer.parse(effectModel({-9, 9, -9, -9, -9, -9, 0, 5, -9}), error));
    assert(recognizer.hasRhythm());
    assert(recognizer.hasEffects());
    std::vector<float> scores;
    std::vector<float> rhythm;
    std::vector<Apex6EffectScores> effects;
    const auto sound = noise(4800);
    recognizer.process(sound.data(), 4800, scores, &rhythm, &effects);
    assert(!scores.empty() && scores.size() == effects.size() && scores.size() == rhythm.size());
    assert(effects[0][0] > 0.99F && effects[0][1] < 0.01F && std::fabs(effects[0][5] - 0.5F) < 0.001F);
    assert(scores[0] < 0.01F && rhythm[0] < 0.01F);

    Apex6EventRecognizer broken;
    assert(!broken.parse(effectModel({}, kEffectOutputs - 1), error));
    auto cut = effectModel({});
    cut.resize(40);
    assert(!broken.parse(cut, error));
    assert(!broken.loaded());
    assert(recognizer.parse(rhythmModel(0.0F, 0.0F), error));
    assert(!recognizer.hasEffects());
}

Apex6EffectScores only(Apex6Effect effect, float score = 1.0F) {
    Apex6EffectScores scores{};
    scores[static_cast<std::size_t>(effect)] = score;
    return scores;
}

std::vector<Apex6Effect> heard(Apex6EffectVoices& voices, const Apex6EffectScores& scores, std::size_t loud,
                               std::size_t quiet, double opening = 0.0, bool hooves = false) {
    std::vector<Apex6Effect> effects;
    for (std::size_t index = 0; index < loud + quiet; ++index) {
        if (const auto effect = voices.add(index < loud ? scores : Apex6EffectScores{}, opening, hooves && index == 0)) {
            effects.push_back(*effect);
        }
    }
    return effects;
}

void testEachEffectPlaysOnce() {
    for (const auto effect : {Apex6Effect::Clash, Apex6Effect::Strike, Apex6Effect::Swing, Apex6Effect::Shot,
                              Apex6Effect::Step}) {
        Apex6EffectVoices voices;
        assert(heard(voices, {}, 0, 20).empty());
        const auto effects = heard(voices, only(effect), 3, 20);
        assert(effects.size() == 1 && effects[0] == effect);
    }
}

void testActionHidesTheSmallEffects() {
    for (const auto effect : {Apex6Effect::Strike, Apex6Effect::Swing, Apex6Effect::Shot, Apex6Effect::Step}) {
        Apex6EffectVoices voices;
        assert(heard(voices, {}, 0, 5).empty());
        assert(heard(voices, only(effect), 3, 20, 1.0).empty());
    }
    Apex6EffectVoices voices;
    assert(heard(voices, {}, 0, 5).empty());
    assert(heard(voices, only(Apex6Effect::Clash), 3, 20, 0.9).size() == 1);
    assert(heard(voices, only(Apex6Effect::Clash), 3, 20, 1.0).empty());
}

void testHoovesHideStepsStrikesAndShots() {
    for (const auto effect : {Apex6Effect::Step, Apex6Effect::Strike, Apex6Effect::Shot}) {
        Apex6EffectVoices voices;
        assert(heard(voices, {}, 0, 5).empty());
        assert(heard(voices, only(effect), 3, 20, 0.0, true).empty());
        assert(heard(voices, {}, 0, 200).empty());
        assert(heard(voices, only(effect), 3, 20).size() == 1);
    }
    Apex6EffectVoices voices;
    assert(heard(voices, {}, 0, 5).empty());
    assert(heard(voices, only(Apex6Effect::Clash), 3, 20, 0.0, true).size() == 1);
}

void testFaintStepsCountOnlyWhileWalking() {
    for (const bool walking : {false, true}) {
        Apex6EffectVoices voices;
        assert(heard(voices, {}, 0, 5).empty());
        if (walking) {
            assert(heard(voices, only(Apex6Effect::Step), 3, 25).size() == 1);
            assert(heard(voices, only(Apex6Effect::Step), 3, 25).size() == 1);
        }
        assert(heard(voices, only(Apex6Effect::Step, 0.25F), 3, 25).size() == (walking ? 1U : 0U));
        assert(heard(voices, only(Apex6Effect::Step, 0.05F), 3, 25).empty());
        assert(heard(voices, {}, 0, 250).empty());
        assert(heard(voices, only(Apex6Effect::Step, 0.25F), 3, 25).empty());
    }
}

void testFaintHitsCountOnlyInAFight() {
    constexpr float kFaint = 0.3F;
    const auto fight = [](Apex6EffectVoices& voices, Apex6Effect effect, int hits) {
        assert(heard(voices, {}, 0, 5).empty());
        for (int hit = 0; hit < hits; ++hit) assert(heard(voices, only(effect), 3, 20).size() == 1);
    };
    for (const auto effect : {Apex6Effect::Clash, Apex6Effect::Strike}) {
        for (const int hits : {0, 5, 6}) {
            Apex6EffectVoices voices;
            fight(voices, effect, hits);
            assert(heard(voices, only(effect, kFaint), 3, 20).size() == (hits == 6 ? 1U : 0U));
            assert(heard(voices, only(effect, 0.1F), 3, 20).empty());
        }
        Apex6EffectVoices voices;
        fight(voices, effect, 6);
        assert(heard(voices, only(effect, kFaint), 3, 20, 0.6).empty());
        assert(heard(voices, only(effect, kFaint), 3, 20, 0.0, true).empty());
        assert(heard(voices, {}, 0, 1100).empty());
        assert(heard(voices, only(effect, kFaint), 3, 20).empty());
    }
    Apex6EffectVoices car;
    fight(car, Apex6Effect::Strike, 6);
    auto bump = only(Apex6Effect::Strike, kFaint);
    bump[static_cast<std::size_t>(Apex6Effect::Engine)] = 1.0F;
    for (int score = 0; score < 420; ++score) (void)car.add(only(Apex6Effect::Engine), 0.0, false);
    assert(car.driving());
    for (int score = 0; score < 3; ++score) assert(!car.add(bump, 0.0, false));
    for (int score = 0; score < 20; ++score) assert(!car.add(only(Apex6Effect::Engine), 0.0, false));
}

void testFaintHitsAreSofter() {
    const auto felt = [](float score) {
        Apex6EffectVoices voices;
        for (int index = 0; index < 5; ++index) (void)voices.add({}, 0.0, false);
        for (int hit = 0; hit < 6; ++hit) (void)heard(voices, only(Apex6Effect::Clash), 3, 20);
        for (int index = 0; index < 23; ++index) {
            const auto effect = voices.add(index < 3 ? only(Apex6Effect::Clash, score) : Apex6EffectScores{}, 0.0, false);
            if (effect) voices.play(*effect, 20.0, 20.0);
        }
        double highest = 0.0;
        for (int sample = 0; sample < 240; ++sample) highest = (std::max)(highest, std::fabs(voices.next()[0]));
        return highest;
    };
    const double faint = felt(0.25F);
    const double clearer = felt(0.45F);
    const double sure = felt(1.0F);
    assert(faint > 8.0 && clearer > faint * 1.2 && sure > clearer * 1.2);
}

void testQuietSoundsAreSofterThanTheGame() {
    using asb::dualsense::Apex6UsualLoudness;
    const auto sound = [](double level) { return std::deque<std::array<double, 2>>(100, {level, level}); };
    for (const double volume : {1.0, 0.1}) {
        Apex6UsualLoudness usual;
        assert(usual.force(sound(0.001 * volume)) == 1.0);
        for (int sample = 0; sample < 60000; ++sample) usual.add(0.1 * volume, 0.1 * volume);
        assert(usual.force(sound(0.1 * volume)) == 1.0);
        assert(usual.force(sound(0.05 * volume)) == 1.0);
        const double between = usual.force(sound(0.025 * volume));
        assert(between > 0.4 && between < 0.95);
        const double click = usual.force(sound(0.01 * volume));
        assert(click > 0.3 && click < 0.4);
        for (int sample = 0; sample < 120000; ++sample) usual.add(0.01 * volume, 0.01 * volume);
        assert(usual.force(sound(0.01 * volume)) < 0.45);
        assert(usual.force({}) == 1.0);
        usual.reset();
        assert(usual.force(sound(0.01 * volume)) == 1.0);
    }
}

void testRumbleAfterABangIsAnExplosion() {
    const auto last = [](double bang, float before, float after) {
        Apex6EffectVoices voices;
        for (int score = 0; score < 200; ++score) (void)voices.add(only(Apex6Effect::Engine, before), 0.0, false);
        for (int score = 0; score < 10; ++score) (void)voices.add(only(Apex6Effect::Engine, before), bang, false);
        int open = 0;
        for (int score = 0; score < 120; ++score) {
            (void)voices.add(only(Apex6Effect::Engine, after), 0.0, false);
            if (voices.blasting()) ++open;
        }
        for (int score = 0; score < 5; ++score) (void)voices.add({}, 0.0, false);
        assert(!voices.blasting());
        return open;
    };
    assert(last(0.6, 0.1F, 0.8F) > 100);
    assert(last(0.2, 0.1F, 0.8F) == 0);
    assert(last(0.6, 0.1F, 0.3F) == 0);
    assert(last(0.6, 0.7F, 0.8F) == 0);
}

void testSwordFightsHaveNoEngine() {
    for (const int clashes : {2, 3, 4}) {
        Apex6EffectVoices voices;
        assert(heard(voices, {}, 0, 5).empty());
        for (int clash = 0; clash < clashes; ++clash) {
            assert(heard(voices, only(Apex6Effect::Clash), 3, 20).size() == 1);
        }
        for (int score = 0; score < 350; ++score) (void)voices.add(only(Apex6Effect::Engine), 0.0, false);
        assert(voices.driving() == (clashes < 4));
        for (int score = 0; score < 100; ++score) (void)voices.add(only(Apex6Effect::Engine), 0.0, false);
        assert(voices.driving());
    }
    Apex6EffectVoices fight;
    assert(heard(fight, {}, 0, 5).empty());
    auto blade = only(Apex6Effect::Clash);
    blade[static_cast<std::size_t>(Apex6Effect::Engine)] = 1.0F;
    for (int clash = 0; clash < 4; ++clash) (void)heard(fight, only(Apex6Effect::Clash), 3, 20);
    for (int clash = 0; clash < 8; ++clash) {
        for (int score = 0; score < 3; ++score) (void)fight.add(blade, 0.0, false);
        for (int score = 0; score < 300; ++score) {
            (void)fight.add(only(Apex6Effect::Engine), 0.0, false);
            assert(!fight.driving());
        }
    }
}

double loudest(Apex6EffectVoices& voices, std::size_t samples, std::size_t side = 0) {
    double highest = 0.0;
    for (std::size_t index = 0; index < samples; ++index) highest = (std::max)(highest, std::fabs(voices.next()[side]));
    return highest;
}

void testEffectsKeepTheirOrderOfStrength() {
    std::array<double, 3> strength{};
    const std::array<Apex6Effect, 3> order{Apex6Effect::Step, Apex6Effect::Swing, Apex6Effect::Clash};
    for (std::size_t index = 0; index < order.size(); ++index) {
        Apex6EffectVoices voices;
        voices.play(order[index], 40.0, 40.0);
        strength[index] = loudest(voices, 360);
        assert(loudest(voices, 100) == 0.0);
    }
    assert(strength[0] >= 11.0 && strength[0] <= 21.5);
    assert(strength[1] > strength[0] && strength[1] <= 34.5);
    assert(strength[2] > 2.0 * strength[1] && strength[2] <= 105.5);
}

void testARunKeepsItsPace() {
    const auto run = [](int paces, bool rattles, float faint) {
        Apex6EffectVoices voices;
        std::vector<int> steps;
        int score = 0;
        const auto feel = [&](float value) {
            if (voices.add(only(Apex6Effect::Step, value), 0.0, false) == Apex6Effect::Step) steps.push_back(score);
            ++score;
        };
        for (int pace = 0; pace < paces; ++pace) {
            const float value = pace == 8 ? faint : 0.9F;
            for (int at = 0; at < 26; ++at) {
                const bool rattle = rattles && pace >= 5 && pace % 3 == 0 && at >= 12 && at < 15;
                feel(at < 3 ? value : rattle ? 0.6F : 0.0F);
            }
        }
        return steps;
    };
    const auto clean = run(12, false, 0.9F);
    assert(clean.size() == 12);
    assert(run(12, true, 0.9F) == clean);
    assert(run(12, false, 0.08F).size() == 12);

    Apex6EffectVoices voices;
    int steps = 0;
    for (int score = 0; score < 6 * 60 + 10 * 26; ++score) {
        const int at = score < 6 * 60 ? score % 60 : (score - 6 * 60) % 26;
        if (voices.add(only(Apex6Effect::Step, at < 3 ? 0.9F : 0.0F), 0.0, false) == Apex6Effect::Step) ++steps;
    }
    assert(steps >= 14);
}

void testStepsAlternateBetweenTheGrips() {
    Apex6EffectVoices voices;
    for (int step = 0; step < 4; ++step) {
        voices.play(Apex6Effect::Step, 10.0, 10.0);
        double left = 0.0;
        double right = 0.0;
        for (int sample = 0; sample < 240; ++sample) {
            const auto output = voices.next();
            left = (std::max)(left, std::fabs(output[0]));
            right = (std::max)(right, std::fabs(output[1]));
        }
        assert(step % 2 == 0 ? left > right : right > left);
    }
}

void testEngineResumesSooner() {
    const auto drive = [](Apex6EffectVoices& voices, float score, int count) {
        int first = -1;
        for (int index = 0; index < count; ++index) {
            (void)voices.add(only(Apex6Effect::Engine, score), 0.0, false);
            if (first < 0 && voices.driving()) first = index;
        }
        return first;
    };
    Apex6EffectVoices fresh;
    const int cold = drive(fresh, 0.8F, 500);
    assert(cold > 300);
    Apex6EffectVoices back;
    (void)drive(back, 1.0F, 400);
    (void)drive(back, 0.0F, 500);
    assert(!back.driving());
    const int warm = drive(back, 0.8F, 500);
    assert(warm > 40 && warm < 80);
    Apex6EffectVoices late;
    (void)drive(late, 1.0F, 400);
    (void)drive(late, 0.0F, 2200);
    assert(drive(late, 0.8F, 500) == cold);
    Apex6EffectVoices glimpse;
    (void)drive(glimpse, 1.0F, 100);
    (void)drive(glimpse, 0.0F, 500);
    assert(!glimpse.driving());
    assert(drive(glimpse, 0.8F, 500) > 300);
}

void testEngineNeedsToLast() {
    Apex6EffectVoices voices;
    double brief = 0.0;
    for (int score = 0; score < 80; ++score) {
        assert(!voices.add(only(Apex6Effect::Engine), 0.0, false));
        brief = (std::max)(brief, loudest(voices, 10));
    }
    assert(!voices.driving() && brief == 0.0);
    for (int score = 0; score < 20; ++score) (void)voices.add(only(Apex6Effect::Engine), 0.0, false);
    assert(voices.driving());
    Apex6EffectVoices doubtful;
    for (int score = 0; score < 300; ++score) (void)doubtful.add(only(Apex6Effect::Engine, 0.8F), 0.0, false);
    assert(!doubtful.driving());
    for (int score = 0; score < 100; ++score) (void)doubtful.add(only(Apex6Effect::Engine, 0.8F), 0.0, false);
    assert(doubtful.driving());
    for (int score = 0; score < 300; ++score) {
        assert(!voices.add(only(Apex6Effect::Engine), 0.0, false));
        (void)loudest(voices, 10);
    }
    assert(voices.driving());
    const double running = loudest(voices, 100);
    assert(running > 15.0 && running < 40.0);
    assert(heard(voices, only(Apex6Effect::Step), 3, 0).empty());
    for (int score = 0; score < 400; ++score) {
        assert(!voices.add({}, 0.0, false));
        (void)loudest(voices, 10);
    }
    assert(!voices.driving());
    (void)loudest(voices, 1000);
    assert(loudest(voices, 100) == 0.0);
}

void testEngineHoldsThroughLoudMusic() {
    const auto held = [](int driven, float after, float during = 1.0F) {
        Apex6EffectVoices voices;
        for (int score = 0; score < driven; ++score) (void)voices.add(only(Apex6Effect::Engine, during), 0.0, false);
        assert(voices.driving() && !voices.holdingEngine());
        int count = 0;
        for (int score = 0; score < 3000; ++score) {
            (void)voices.add(only(Apex6Effect::Engine, after), 0.0, false);
            assert(!(voices.driving() && voices.holdingEngine()));
            if (voices.holdingEngine()) ++count;
        }
        assert(!voices.driving() && !voices.holdingEngine());
        return count;
    };
    assert(held(2000, 0.25F) == 1000);
    assert(held(2000, 0.0F) < 200);
    assert(held(600, 0.25F) == 0);
    assert(held(2000, 0.25F, 0.88F) == 0);

    Apex6EffectVoices walking;
    for (int score = 0; score < 2000; ++score) (void)walking.add(only(Apex6Effect::Engine), 0.0, false);
    for (int score = 0; score < 400; ++score) (void)walking.add(only(Apex6Effect::Engine, 0.25F), 0.0, false);
    assert(walking.holdingEngine());
    (void)loudest(walking, 1000);
    const double kept = loudest(walking, 100);
    assert(kept > 8.0 && kept < 40.0);
    auto steps = only(Apex6Effect::Step);
    steps[static_cast<std::size_t>(Apex6Effect::Engine)] = 0.25F;
    bool stepped = false;
    for (int score = 0; score < 20; ++score) stepped = walking.add(steps, 0.0, false) == Apex6Effect::Step || stepped;
    assert(stepped && walking.holdingEngine());
    walking.reset();
    assert(!walking.holdingEngine());
}

void testEngineFollowsItsSound() {
    const auto feel = [](double hertz, double loud, bool engine) {
        Apex6EffectVoices voices;
        double sum = 0.0;
        double highest = 0.0;
        int crossings = 0;
        double before = 0.0;
        for (int sample = 0; sample < 8000; ++sample) {
            if (sample % 10 == 0) (void)voices.add(engine ? only(Apex6Effect::Engine) : Apex6EffectScores{}, 0.0, false);
            const double value = loud * std::sin(2.0 * 3.14159265358979323846 * hertz * sample / 1000.0);
            const std::array<double, 2> sound{value, 0.0};
            const auto output = voices.next(&sound);
            assert(std::fabs(output[1]) < 1e-9);
            highest = (std::max)(highest, std::fabs(output[0]));
            if (sample < 5000) continue;
            sum += output[0] * output[0];
            if (before < 0.0 && output[0] >= 0.0) ++crossings;
            before = output[0];
        }
        assert(highest <= 58.0);
        return std::pair{std::sqrt(sum / 3000.0), crossings};
    };
    const auto low = feel(60.0, 0.05, true);
    const auto high = feel(120.0, 0.05, true);
    const auto louder = feel(60.0, 0.4, true);
    assert(low.first > 20.0 && low.first < 36.0 && std::fabs(low.first - louder.first) < 0.5);
    assert(std::abs(low.second - 180) <= 1 && std::abs(high.second - 360) <= 1);
    assert(feel(8.0, 0.01, true).first < 1.0);
    assert(feel(60.0, 0.0002, true).first < 3.0);
    assert(feel(60.0, 0.05, false).first == 0.0);
}

void testAVoiceDoesNotRideOnTheEngine() {
    Apex6EffectVoices voices;
    double alone = 0.0;
    double together = 0.0;
    for (int sample = 0; sample < 8000; ++sample) {
        if (sample % 10 == 0) (void)voices.add(only(Apex6Effect::Engine), 0.0, false);
        const double turn = 2.0 * 3.14159265358979323846 * sample / 1000.0;
        const bool speaking = sample >= 5000 && (sample / 200) % 2 == 0;
        const double value = 0.05 * std::sin(60.0 * turn) + (speaking ? 0.15 * std::sin(115.0 * turn) : 0.0);
        const std::array<double, 2> sound{value, value};
        const auto output = voices.next(&sound);
        if (sample < 5000 || sample % 200 < 40) continue;
        (speaking ? together : alone) += output[0] * output[0];
    }
    assert(std::sqrt(together / alone) < 1.35);
}

void testEngineSoundStaysInStep() {
    Apex6EventGateConfig config;
    config.delayMs = 104.0;
    Apex6EventGate gate(config);
    int time = 0;
    int felt = -1;
    int released = 0;
    for (std::uint32_t index = 0; index < 700; ++index) {
        std::vector<float> scores(index % 4 == 3 ? 2 : 1, 0.0F);
        gate.addScores(scores, {}, std::vector<Apex6EffectScores>(scores.size(), only(Apex6Effect::Engine)));
        for (int sample = 0; sample < 8; ++sample, ++time) gate.addSound(time == 4000 ? 1.0 : 0.0, 0.0);
        const auto message = block(index, 0);
        gate.handle(message, [&](const DualSenseFeedback& feedback) {
            for (const auto value : feedback.leftHapticSamples) {
                if (felt < 0 && std::abs(static_cast<int>(value)) > 1500) felt = released;
                ++released;
            }
        }, &message);
    }
    assert(felt >= 4000 && felt <= 4004);
}

std::vector<std::uint64_t> gearShiftsHeard(double ratio, bool driving, std::size_t packet = 480) {
    constexpr double pi = 3.14159265358979323846;
    std::vector<float> audio(2 * 48000 * 4);
    double phase = 0.0;
    for (std::size_t frame = 0; frame < audio.size() / 2; ++frame) {
        const double time = static_cast<double>(frame) / 48000.0;
        phase += 2.0 * pi * 140.0 * (1.0 + 0.02 * time) * (time < 2.0 ? 1.0 : ratio) / 48000.0;
        double value = 0.0;
        for (int harmonic = 1; harmonic <= 8; ++harmonic) value += std::sin(harmonic * phase) / harmonic;
        audio[2 * frame] = audio[2 * frame + 1] = static_cast<float>(0.1 * value);
    }
    asb::dualsense::Apex6GearShiftDetector detector;
    std::vector<std::uint64_t> shifts;
    for (std::size_t frame = 0; frame < audio.size() / 2; frame += packet)
        detector.process(audio.data() + 2 * frame, (std::min)(packet, audio.size() / 2 - frame), driving, shifts);
    return shifts;
}

void testHearsAGearShift() {
    const auto shifts = gearShiftsHeard(std::exp2(-2.6 / 12.0), true);
    assert(shifts.size() == 1 && shifts[0] >= 1920 && shifts[0] <= 2080);
    assert(gearShiftsHeard(std::exp2(-2.6 / 12.0), true, 137) == shifts);
    assert(gearShiftsHeard(1.0, true).empty());
    assert(gearShiftsHeard(std::exp2(-0.5 / 12.0), true).empty());
    assert(gearShiftsHeard(std::exp2(-7.0 / 12.0), true).empty());
    assert(gearShiftsHeard(std::exp2(2.6 / 12.0), true).empty());
    assert(gearShiftsHeard(std::exp2(-2.6 / 12.0), false).empty());
}

void testAGearShiftCutsThenKicks() {
    const auto play = [](bool engine) {
        Apex6EffectVoices voices;
        std::vector<double> output;
        for (int sample = 0; sample < 6000; ++sample) {
            if (sample % 10 == 0) (void)voices.add(engine ? only(Apex6Effect::Engine) : Apex6EffectScores{}, 0.0, false);
            if (sample == 5000) voices.shiftGear(0);
            const double value = 0.05 * std::sin(2.0 * 3.14159265358979323846 * 60.0 * sample / 1000.0);
            const std::array<double, 2> sound{value, value};
            output.push_back(voices.next(&sound)[0]);
        }
        const auto highest = [&](int first, int last) {
            double peak = 0.0;
            for (int at = first; at < last; ++at) peak = (std::max)(peak, std::fabs(output[static_cast<std::size_t>(at)]));
            return peak;
        };
        return std::tuple{voices.gearShifts(), highest(4900, 5000), highest(5020, 5096), highest(5098, 5140), highest(5400, 6000)};
    };
    const auto [shifts, before, cut, kick, after] = play(true);
    assert(shifts == 1 && before > 25.0 && cut < 0.5 && kick > 75.0 && kick <= 110.0);
    assert(after > 0.8 * before && after <= 58.0);
    const auto [none, quiet, still, silent, end] = play(false);
    assert(none == 0 && quiet + still + silent + end == 0.0);
}

void testEffectsReachTheGate() {
    const auto run = [](double strength) {
        Apex6EventGateConfig config;
        config.delayMs = 104.0;
        config.effectStrength = strength;
        Apex6EventGate gate(config);
        int highest = 0;
        for (std::uint32_t index = 0; index < 125; ++index) {
            std::vector<float> scores(index % 4 == 3 ? 2 : 1, 0.0F);
            std::vector<Apex6EffectScores> effects(scores.size());
            if (index == 40 || index == 41) effects[0] = only(Apex6Effect::Clash);
            gate.addScores(scores, {}, effects);
            const auto message = block(index, 3000);
            gate.handle(message, [&](const DualSenseFeedback& feedback) {
                for (const auto sample : feedback.leftHapticSamples) highest = (std::max)(highest, std::abs(static_cast<int>(sample)));
            }, &message);
        }
        assert(gate.voices().played(Apex6Effect::Clash) == 1);
        return highest;
    };
    assert(run(1.0) > 8000);
    assert(run(0.0) == 0);
}

void testACertainEventIsNeverSilent() {
    const auto last = [](float score, std::int16_t strict, std::int16_t soft) {
        Apex6EventGateConfig config;
        config.delayMs = 104.0;
        Apex6EventGate gate(config);
        gate.addScores(std::vector<float>(200, score));
        int sample = 0;
        for (std::uint32_t index = 0; index < 120; ++index) {
            const auto softer = block(index, soft);
            gate.handle(block(index, strict), [&](const DualSenseFeedback& feedback) {
                sample = feedback.leftHapticSamples.back();
            }, &softer);
        }
        return sample;
    };
    assert(last(0.9F, 0, 6000) > 5900);
    assert(last(0.2F, 0, 6000) == 0);
    assert(last(0.0F, 0, 6000) == 0);
    assert(last(0.9F, 9000, 6000) > 8900);
}

void testASecondEventFollowsALoudOne() {
    Apex6EventGateConfig config;
    config.delayMs = 104.0;
    Apex6EventGate gate(config);
    gate.addScores(std::vector<float>(200, 0.9F));
    std::vector<int> output;
    for (std::uint32_t index = 0; index < 120; ++index) {
        const auto softer = block(index, 6000);
        gate.handle(block(index, index < 40 ? 25000 : 0), [&](const DualSenseFeedback& feedback) {
            for (const auto sample : feedback.leftHapticSamples) output.push_back(sample);
        }, &softer);
    }
    const auto at = [&](std::size_t sample) { return output[sample]; };
    assert(at(300) > 24000 && at(330) < 1500 && at(460) > 3000);
}

void testLonelyBeatsAreSteps() {
    const auto run = [](std::uint32_t gap, bool expressive) {
        Apex6EventGateConfig config;
        config.delayMs = 104.0;
        Apex6EventGate gate(config);
        std::uint32_t score = 0;
        for (std::uint32_t index = 0; index < 1250; ++index) {
            std::vector<float> scores(index % 4 == 3 ? 2 : 1, 0.0F);
            std::vector<float> rhythm(scores.size(), 0.0F);
            for (auto& value : rhythm) {
                value = score % gap < 3 && score > 20 ? 1.0F : 0.0F;
                ++score;
            }
            gate.addScores(scores, rhythm, expressive ? std::vector<Apex6EffectScores>(scores.size())
                                                      : std::vector<Apex6EffectScores>{});
            const auto message = block(index, 3000);
            gate.handle(message, {}, &message);
        }
        return std::pair{gate.beatsPerSecond(), gate.voices().played(Apex6Effect::Step)};
    };
    const auto [walkBeats, walkSteps] = run(200, true);
    assert(walkBeats == 0.0 && walkSteps >= 4);
    const auto [rideBeats, rideSteps] = run(18, true);
    assert(rideBeats > 4.0 && rideSteps <= 4);
    const auto [runBeats, runSteps] = run(25, true);
    assert(runBeats == 0.0 && runSteps >= 35);
    const auto [olderBeats, olderSteps] = run(200, false);
    assert(olderBeats > 0.4 && olderSteps == 0);
}

struct Network {
    std::size_t projection = 0;
    std::size_t hidden = 0;
    std::vector<float> projectionWeights, projectionBias, inputWeights, stateWeights, inputBias, stateBias,
        outputWeights;
};

Network network(std::size_t projection, std::size_t hidden, float seed) {
    Network made{projection, hidden, {}, {}, {}, {}, {}, {}, {}};
    float index = seed;
    const auto fill = [&](std::vector<float>& values, std::size_t count) {
        for (std::size_t at = 0; at < count; ++at) values.push_back(0.4F * std::sin(index += 0.7F));
    };
    fill(made.projectionWeights, projection * 128);
    fill(made.projectionBias, projection);
    fill(made.inputWeights, 3 * hidden * projection);
    fill(made.stateWeights, 3 * hidden * hidden);
    fill(made.inputBias, 3 * hidden);
    fill(made.stateBias, 3 * hidden);
    fill(made.outputWeights, hidden);
    return made;
}

Network joined(const Network& a, const Network& b, bool interleaved, bool answerOfSecond) {
    const auto order = [&](std::size_t first, std::size_t second) {
        std::vector<std::pair<bool, std::size_t>> units;
        if (!interleaved) {
            for (std::size_t unit = 0; unit < first; ++unit) units.emplace_back(false, unit);
            for (std::size_t unit = 0; unit < second; ++unit) units.emplace_back(true, unit);
            return units;
        }
        for (std::size_t unit = 0; unit < (std::max)(first, second); ++unit) {
            if (unit < second) units.emplace_back(true, unit);
            if (unit < first) units.emplace_back(false, unit);
        }
        return units;
    };
    const auto projections = order(a.projection, b.projection);
    const auto hidden = order(a.hidden, b.hidden);
    Network made{projections.size(), hidden.size(), {}, {}, {}, {}, {}, {}, {}};
    for (const auto& [second, unit] : projections) {
        const auto& source = second ? b : a;
        const auto start = source.projectionWeights.begin() + static_cast<std::ptrdiff_t>(unit * 128);
        made.projectionWeights.insert(made.projectionWeights.end(), start, start + 128);
        made.projectionBias.push_back(source.projectionBias[unit]);
    }
    for (std::size_t part = 0; part < 3; ++part) {
        for (const auto& [second, unit] : hidden) {
            const auto& source = second ? b : a;
            const std::size_t row = part * source.hidden + unit;
            for (const auto& [other, column] : projections) {
                made.inputWeights.push_back(
                    other == second ? source.inputWeights[row * source.projection + column] : 0.0F);
            }
            for (const auto& [other, column] : hidden) {
                made.stateWeights.push_back(other == second ? source.stateWeights[row * source.hidden + column] : 0.0F);
            }
            made.inputBias.push_back(source.inputBias[row]);
            made.stateBias.push_back(source.stateBias[row]);
        }
    }
    for (const auto& [second, unit] : hidden) {
        made.outputWeights.push_back(second == answerOfSecond ? (second ? b : a).outputWeights[unit] : 0.0F);
    }
    return made;
}

std::vector<float> answers(const Network& network, const std::vector<float>& input) {
    std::vector<std::uint8_t> bytes{'A', 'S', 'B', 'E'};
    for (const std::size_t value : {std::size_t{1}, std::size_t{128}, network.projection, network.hidden,
                                    std::size_t{1}}) {
        word(bytes, static_cast<std::uint32_t>(value));
    }
    real(bytes, -3.0F);
    real(bytes, 2.0F);
    for (const auto* values : {&network.projectionWeights, &network.projectionBias, &network.inputWeights,
                               &network.stateWeights, &network.inputBias, &network.stateBias,
                               &network.outputWeights}) {
        for (const float value : *values) real(bytes, value);
    }
    real(bytes, 0.1F);
    Apex6EventRecognizer recognizer;
    std::string error;
    assert(recognizer.parse(bytes, error));
    std::vector<float> scores;
    recognizer.process(input.data(), input.size() / 2, scores);
    return scores;
}

void testJoinedNetworksAnswerLikeEachOne() {
    const auto input = noise(24000);
    const auto first = network(9, 7, 0.0F);
    const auto second = network(6, 13, 50.0F);
    const auto firstAnswers = answers(first, input);
    const auto secondAnswers = answers(second, input);
    assert(firstAnswers.size() > 40 && firstAnswers != secondAnswers);
    assert(*std::max_element(firstAnswers.begin(), firstAnswers.end()) >
           *std::min_element(firstAnswers.begin(), firstAnswers.end()) + 0.01F);
    for (const bool interleaved : {false, true}) {
        assert(answers(joined(first, second, interleaved, false), input) == firstAnswers);
        assert(answers(joined(first, second, interleaved, true), input) == secondAnswers);
    }
}

std::vector<std::uint8_t> votingModel(const std::vector<Network>& networks, std::size_t heard) {
    std::size_t projection = 0;
    std::size_t hidden = 0;
    for (const auto& network : networks) {
        projection += network.projection;
        hidden += network.hidden;
    }
    std::vector<std::uint8_t> bytes{'A', 'S', 'B', 'E'};
    for (const std::size_t value : {std::size_t{6}, std::size_t{128}, projection, hidden, std::size_t{2}}) {
        word(bytes, static_cast<std::uint32_t>(value));
    }
    real(bytes, -3.0F);
    real(bytes, 2.0F);
    for (int index = 0; index < 9; ++index) word(bytes, 0);
    word(bytes, static_cast<std::uint32_t>(networks.size()));
    for (const auto& network : networks) {
        word(bytes, static_cast<std::uint32_t>(network.projection));
        word(bytes, static_cast<std::uint32_t>(network.hidden));
    }
    for (const auto& network : networks) {
        for (const auto* values : {&network.projectionWeights, &network.projectionBias, &network.inputWeights,
                                   &network.stateWeights, &network.inputBias, &network.stateBias}) {
            for (const float value : *values) real(bytes, value);
        }
    }
    for (std::size_t unit = 0; unit < hidden; ++unit) real(bytes, 0.0F);
    for (std::size_t index = 0; index < networks.size(); ++index) {
        for (const float value : networks[index].outputWeights) real(bytes, index == heard ? value : 0.0F);
    }
    real(bytes, -50.0F);
    real(bytes, 0.1F);
    return bytes;
}

void testNetworksInOneFileStayApart() {
    const auto input = noise(24000);
    const std::vector<Network> networks{network(9, 7, 0.0F), network(6, 13, 50.0F), network(5, 4, 90.0F)};
    for (std::size_t heard = 0; heard < networks.size(); ++heard) {
        Apex6EventRecognizer recognizer;
        std::string error;
        assert(recognizer.parse(votingModel(networks, heard), error));
        const auto expected = answers(networks[heard], input);
        for (int pass = 0; pass < 2; ++pass) {
            std::vector<float> scores;
            recognizer.process(input.data(), input.size() / 2, scores);
            assert(scores == expected);
            recognizer.reset();
        }
    }
    const auto good = votingModel(networks, 0);
    auto none = good;
    none[68] = 0;
    auto many = good;
    many[68] = 200;
    auto unbalanced = good;
    unbalanced[72] = 8;
    auto truncated = good;
    truncated.pop_back();
    const std::vector<std::uint8_t> headerOnly(good.begin(), good.begin() + 70);
    for (const auto& bytes : {none, many, unbalanced, truncated, headerOnly}) {
        Apex6EventRecognizer recognizer;
        std::string error;
        assert(!recognizer.parse(bytes, error));
        assert(!error.empty() && !recognizer.loaded());
    }
}

void halve(std::vector<std::uint8_t>& bytes, std::size_t header) {
    std::vector<std::uint8_t> halves(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(header));
    halves[4] = 7;
    for (std::size_t at = header; at < bytes.size(); at += sizeof(float)) {
        float value = 0.0F;
        std::memcpy(&value, bytes.data() + at, sizeof(value));
        int exponent = 0;
        const float fraction = std::frexp(std::abs(value), &exponent);
        const long scaled = value == 0.0F || exponent < -13 ? std::lround(std::ldexp(std::abs(value), 24))
                                           : std::lround(std::ldexp(fraction, 11)) + (exponent + 13) * 1024L;
        const auto bits = static_cast<std::uint16_t>(scaled | (std::signbit(value) ? 0x8000L : 0L));
        halves.push_back(static_cast<std::uint8_t>(bits & 0xFF));
        halves.push_back(static_cast<std::uint8_t>(bits >> 8));
    }
    bytes = std::move(halves);
}

void testHalfWeightsAnswerAlike() {
    const auto input = noise(24000);
    const std::vector<Network> networks{network(9, 7, 0.0F), network(6, 13, 50.0F)};
    const std::size_t header = 68 + 4 + 8 * networks.size();
    const auto whole = votingModel(networks, 0);
    auto half = whole;
    halve(half, header);
    assert(half.size() - header == (whole.size() - header) / 2);
    std::vector<std::vector<float>> scores;
    for (const auto& bytes : {whole, half}) {
        Apex6EventRecognizer recognizer;
        std::string error;
        assert(recognizer.parse(bytes, error));
        recognizer.process(input.data(), input.size() / 2, scores.emplace_back());
    }
    assert(scores[0].size() > 40 && scores[0].size() == scores[1].size());
    for (std::size_t index = 0; index < scores[0].size(); ++index) {
        assert(std::abs(scores[0][index] - scores[1][index]) < 0.005F);
    }
    auto truncated = half;
    truncated.pop_back();
    auto invalid = half;
    invalid[header] = 0x00;
    invalid[header + 1] = 0x7C;
    for (const auto& bytes : {truncated, invalid}) {
        Apex6EventRecognizer recognizer;
        std::string error;
        assert(!recognizer.parse(bytes, error));
        assert(!error.empty() && !recognizer.loaded());
    }
}

void testRainPatters() {
    Apex6EventRecognizer recognizer;
    std::string error;
    auto bytes = effectModel({-9, -9, -9, -9, -9, -9, -9, 9, -9}, 6, 6);
    bytes[4] = 5;
    std::vector<std::uint8_t> index;
    word(index, 7);
    bytes.insert(bytes.begin() + 64, index.begin(), index.end());
    assert(recognizer.parse(bytes, error));
    std::vector<float> scores;
    std::vector<Apex6EffectScores> heardEffects;
    const auto sound = noise(4800);
    recognizer.process(sound.data(), 4800, scores, nullptr, &heardEffects);
    assert(!heardEffects.empty());
    assert(heardEffects[0][static_cast<std::size_t>(Apex6Effect::Rain)] > 0.99F);
    assert(heardEffects[0][static_cast<std::size_t>(Apex6Effect::Engine)] < 0.01F);
    assert(scores[0] < 0.01F);
    bytes[64] = static_cast<std::uint8_t>(kEffectOutputs - 1);
    assert(!recognizer.parse(bytes, error));

    const auto fall = [](float rain, double opening, double strength) {
        Apex6EffectVoicesConfig config;
        config.strength[static_cast<std::size_t>(Apex6Effect::Rain)] = strength;
        Apex6EffectVoices voices(config);
        double peak = 0.0;
        double left = 0.0;
        double right = 0.0;
        for (int score = 0; score < 1000; ++score) {
            assert(!voices.add(only(Apex6Effect::Rain, rain), opening, false));
            for (int sample = 0; sample < 10; ++sample) {
                const auto value = voices.next();
                peak = (std::max)({peak, std::fabs(value[0]), std::fabs(value[1])});
                left += std::fabs(value[0]);
                right += std::fabs(value[1]);
            }
        }
        return std::array{peak, left, right};
    };
    const auto [peak, left, right] = fall(0.9F, 0.0, 1.0);
    assert(peak > 3.0 && peak <= 7.0 && left > 100.0 && right > 100.0 && left != right);
    assert(fall(0.2F, 0.0, 1.0)[0] == 0.0);
    assert(fall(0.9F, 0.8, 1.0)[0] == 0.0);
    assert(fall(0.9F, 0.0, 0.0)[0] == 0.0);
}

void testTheEngineIsGrainy() {
    const auto roughness = [](double loud) {
        Apex6EffectVoices voices;
        double fine = 0.0;
        double whole = 0.0;
        std::array<double, 2> before{};
        for (int sample = 0; sample < 8000; ++sample) {
            if (sample % 10 == 0) (void)voices.add(only(Apex6Effect::Engine), 0.0, false);
            const double value = loud * std::sin(2.0 * 3.14159265358979323846 * 40.0 * sample / 1000.0);
            const std::array<double, 2> sound{value, value};
            const double output = voices.next(&sound)[0];
            const double bend = output - 2.0 * std::cos(2.0 * 3.14159265358979323846 * 40.0 / 1000.0) * before[0] + before[1];
            before = {output, before[0]};
            if (sample < 5000) continue;
            fine += bend * bend;
            whole += output * output;
        }
        return std::sqrt(fine / whole);
    };
    assert(roughness(0.05) > 0.2 && roughness(0.05) < 1.5);
}

void testStepsAreNotAllTheSame() {
    const auto step = [](Apex6EffectVoices& voices, double crisp) {
        voices.play(Apex6Effect::Step, 40.0, 40.0, 1.0, {.crisp = crisp});
        std::vector<double> output;
        for (int sample = 0; sample < 400; ++sample) {
            const auto value = voices.next();
            output.push_back((std::fabs(value[0]) > std::fabs(value[1]) ? value[0] : value[1]));
        }
        return output;
    };
    Apex6EffectVoices voices;
    const auto first = step(voices, 0.5);
    const auto second = step(voices, 0.5);
    assert(first != second);
    Apex6EffectVoices again;
    assert(step(again, 0.5) == first);
    Apex6EffectVoices soft;
    Apex6EffectVoices hard;
    const auto grass = step(soft, 0.0);
    const auto metal = step(hard, 1.0);
    double quiet = 0.0;
    double crisp = 0.0;
    for (std::size_t at = 25; at < 60; ++at) {
        quiet += grass[at] * grass[at];
        crisp += metal[at] * metal[at];
    }
    assert(crisp > quiet);
}

void testALongSoundRingsLonger() {
    const auto late = [](double tail) {
        Apex6EffectVoices voices;
        voices.play(Apex6Effect::Strike, 60.0, 60.0, 1.0, {.crisp = 0.5, .tail = tail});
        double power = 0.0;
        for (int sample = 0; sample < 300; ++sample) {
            const double value = voices.next()[0];
            if (sample >= 60) power += value * value;
        }
        return power;
    };
    assert(late(1.0) > 1.5 * late(0.5));
    assert(late(0.5) > late(0.0));
}

void testAnExplosionRumblesOn() {
    const auto felt = [](int bang, double tail, int from, int to, double deep = 0.2) {
        Apex6EventGateConfig config;
        config.delayMs = 104.0;
        config.floor = 0.0;
        Apex6EventGate gate(config);
        int time = 0;
        int released = 0;
        int scored = 0;
        double power = 0.0;
        for (std::uint32_t index = 0; index < 700; ++index) {
            for (; scored <= time; scored += 10) {
                gate.addScores({scored >= 2000 && scored < 2000 + bang ? 1.0F : 0.0F}, {}, {Apex6EffectScores{}});
            }
            for (int sample = 0; sample < 8; ++sample, ++time) {
                const double level = time >= 2000 && time < 2400 ? 0.04 : time >= 2400 && time < 3200 ? tail : 1e-5;
                const double low = time >= 2000 && time < 2400 ? deep : 0.0;
                gate.addSound(0.0, 0.0);
                gate.addTexture({{(level + low) / 2.0, (level + low) / 2.0}, low, level, {level / 2.0, level / 2.0}});
            }
            const auto silent = block(index, 0);
            gate.handle(silent, [&](const DualSenseFeedback& feedback) {
                for (const auto sample : feedback.leftHapticSamples) {
                    if (released >= from && released < to) power += static_cast<double>(sample) * sample;
                    ++released;
                }
            }, &silent);
        }
        return std::sqrt(power / (to - from));
    };
    const double early = felt(400, 0.01, 2500, 2800);
    const double late = felt(400, 0.01, 2900, 3150);
    assert(early > 800.0 && late > 500.0);
    assert(felt(400, 0.0045, 2500, 2800) < 0.8 * early);
    assert(felt(400, 0.01, 2500, 2800, 0.02) < 50.0);
    assert(felt(400, 0.01, 3900, 4400) < 5.0);
    assert(felt(400, 1e-5, 2900, 3150) < 50.0);
    assert(felt(150, 0.01, 2500, 2800) < 50.0);
    assert(felt(0, 0.01, 2500, 2800) < 1.0);
}

void testTheFarHandIsSofter() {
    const auto felt = [](double level, std::array<double, 2> power, std::array<double, 2> crisp, std::uint32_t hitAt,
                         int walkingFrom = -1) {
        Apex6EventGateConfig config;
        config.delayMs = 104.0;
        config.farHandLevel = level;
        Apex6EventGate gate(config);
        std::array<int, 2> highest{};
        int time = 0;
        std::uint32_t released = 0;
        for (std::uint32_t index = 0; index < 2200; ++index) {
            gate.addScores(std::vector<float>(index % 4 == 3 ? 2 : 1, 1.0F), {},
                           std::vector<Apex6EffectScores>(index % 4 == 3 ? 2 : 1));
            for (int sample = 0; sample < 8; ++sample, ++time) {
                const bool loud = time >= 2000 && time < 2300;
                gate.addSound(0.0, 0.0);
                gate.addTexture({{loud ? power[0] : 1e-5, loud ? power[1] : 1e-5}, 0.0, 0.0,
                                 time >= walkingFrom ? crisp : std::array<double, 2>{}});
            }
            auto message = block(index, 0);
            for (std::size_t at = 0; at < message.leftHapticSamples.size(); ++at) {
                message.leftHapticSamples[at] = message.rightHapticSamples[at] = 10000;
            }
            gate.handle(message, [&](const DualSenseFeedback& feedback) {
                for (std::size_t at = 0; at < feedback.leftHapticSamples.size(); ++at, ++released) {
                    if (released != hitAt) continue;
                    highest = {feedback.leftHapticSamples[at], feedback.rightHapticSamples[at]};
                }
            });
        }
        return highest;
    };
    const std::array<double, 2> still{1e-5, 1e-5};
    const auto left = felt(0.25, {0.04, 0.0004}, {}, 2150);
    assert(left[0] > 13000 && left[1] > 3000 && left[1] < 4000);
    const auto right = felt(0.25, {0.0004, 0.04}, {}, 2150);
    assert(std::abs(right[1] - left[0]) <= 2 && std::abs(right[0] - left[1]) <= 2);
    const auto middle = felt(0.25, {0.04, 0.04}, {}, 2150);
    assert(middle[0] == middle[1] && std::abs(middle[0] - 10000) < 10);
    const auto off = felt(1.0, {0.04, 0.0004}, {}, 2150);
    assert(off[0] == off[1]);
    const auto passing = felt(0.25, still, {1e-6, 1e-4}, 4000, 3000);
    assert(passing[1] > 13000 && passing[0] < 4000);
    const auto around = felt(0.25, still, {1e-4, 1.2e-4}, 4000, 3000);
    assert(around[0] == around[1]);
    const auto staying = felt(0.25, still, {1e-6, 1e-4}, 7500, 3000);
    assert(staying[1] > 13000 && staying[0] < 4000);
    std::array<int, 2> before{14000, 0};
    for (std::uint32_t at = 6500; at <= 12500; at += 500) {
        const auto now = felt(0.25, still, {1e-6, 1e-4}, at, 1000);
        assert(now[1] <= before[0] + 2 && now[0] >= before[1] - 2 && now[0] - before[1] < (before[1] == 0 ? 6000 : 1500));
        before = {now[1], now[0]};
    }
    const auto settled = felt(0.25, still, {1e-6, 1e-4}, 13000, 1000);
    assert(settled[0] > 9000 && settled[1] < 11000);
}

} // namespace

int main() {
    testTheEngineIsGrainy();
    testStepsAreNotAllTheSame();
    testALongSoundRingsLonger();
    testTheFarHandIsSofter();
    testJoinedNetworksAnswerLikeEachOne();
    testNetworksInOneFileStayApart();
    testHalfWeightsAnswerAlike();
    testReadsTheEffectOutputs();
    testSecondActionOutputAlsoOpens();
    testEachEffectPlaysOnce();
    testActionHidesTheSmallEffects();
    testHoovesHideStepsStrikesAndShots();
    testEffectsKeepTheirOrderOfStrength();
    testStepsAlternateBetweenTheGrips();
    testEngineNeedsToLast();
    testEngineResumesSooner();
    testSwordFightsHaveNoEngine();
    testFaintStepsCountOnlyWhileWalking();
    testARunKeepsItsPace();
    testFaintHitsCountOnlyInAFight();
    testFaintHitsAreSofter();
    testQuietSoundsAreSofterThanTheGame();
    testRumbleAfterABangIsAnExplosion();
    testEngineHoldsThroughLoudMusic();
    testEngineFollowsItsSound();
    testAVoiceDoesNotRideOnTheEngine();
    testEngineSoundStaysInStep();
    testHearsAGearShift();
    testAGearShiftCutsThenKicks();
    testEffectsReachTheGate();
    testACertainEventIsNeverSilent();
    testAnExplosionRumblesOn();
    testASecondEventFollowsALoudOne();
    testLonelyBeatsAreSteps();
    testRainPatters();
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
