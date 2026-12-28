#ifdef NDEBUG
#undef NDEBUG
#endif

#include "dualsense/Apex6AudioHapticPipeline.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <vector>

namespace {

using namespace asb::dualsense;

constexpr double kPi = 3.14159265358979323846;
constexpr std::size_t kRate = 48000;

std::vector<float> stereoTone(double frequency, double left, double right, double seconds) {
    const auto frames = static_cast<std::size_t>(seconds * kRate);
    std::vector<float> result(frames * 2);
    for (std::size_t frame = 0; frame < frames; ++frame) {
        const double value = std::sin(2.0 * kPi * frequency * static_cast<double>(frame) / kRate);
        result[frame * 2] = static_cast<float>(left * value);
        result[frame * 2 + 1] = static_cast<float>(right * value);
    }
    return result;
}

struct Output {
    std::vector<std::int16_t> left;
    std::vector<std::int16_t> right;
    std::vector<std::uint32_t> sequences;
    std::size_t awake = 0;
};

Output feed(Apex6AudioHapticPipeline& pipeline, const std::vector<float>& input, std::size_t chunk = 480) {
    Output output;
    const std::size_t frames = input.size() / 2;
    for (std::size_t position = 0; position < frames; position += chunk) {
        pipeline.process(input.data() + position * 2, (std::min)(chunk, frames - position),
                         [&](const DualSenseFeedback& feedback) {
                             if (feedback.kind == FeedbackKind::AudioHaptics) {
                                 assert(feedback.leftEnergy == 0 && feedback.rightEnergy == 0);
                                 ++output.awake;
                                 return;
                             }
                             assert(feedback.kind == FeedbackKind::AudioHapticWaveform);
                             output.sequences.push_back(feedback.audioSequence);
                             output.left.insert(output.left.end(), feedback.leftHapticSamples.begin(),
                                                feedback.leftHapticSamples.end());
                             output.right.insert(output.right.end(), feedback.rightHapticSamples.begin(),
                                                 feedback.rightHapticSamples.end());
                         });
    }
    return output;
}

double rms(const std::vector<std::int16_t>& values, std::size_t first, std::size_t last) {
    double sum = 0.0;
    for (std::size_t index = first; index < last; ++index) {
        const double value = values[index] * 127.0 / 32767.0;
        sum += value * value;
    }
    return std::sqrt(sum / static_cast<double>(last - first));
}

int peak(const std::vector<std::int16_t>& values) {
    int result = 0;
    for (const auto value : values) result = (std::max)(result, std::abs(static_cast<int>(value)));
    return result;
}

void testOneBlockPerEightMilliseconds() {
    Apex6AudioHapticPipeline pipeline;
    assert(pipeline.valid());
    const auto output = feed(pipeline, stereoTone(80.0, 0.3, 0.3, 1.0));
    assert(output.sequences.size() == 125);
    for (std::size_t index = 0; index < output.sequences.size(); ++index) {
        assert(output.sequences[index] == index + 1);
    }
    assert(pipeline.stats().blocks == 125 && pipeline.stats().inputFrames == kRate);
}

void testPacketSizeDoesNotChangeTheOutput() {
    const auto input = stereoTone(90.0, 0.2, 0.1, 2.0);
    Apex6AudioHapticPipeline reference;
    const auto expected = feed(reference, input, input.size() / 2);
    for (const std::size_t chunk : {std::size_t{1}, std::size_t{441}, std::size_t{480}, std::size_t{1056}}) {
        Apex6AudioHapticPipeline pipeline;
        const auto output = feed(pipeline, input, chunk);
        assert(output.left == expected.left && output.right == expected.right);
    }
}

void testSilenceStaysSilentAndKeepsTheGain() {
    Apex6AudioHapticPipeline pipeline;
    const auto output = feed(pipeline, std::vector<float>(kRate * 2 * 10, 0.0F));
    assert(peak(output.left) == 0 && peak(output.right) == 0);
    assert(pipeline.stats().silentBlocks == pipeline.stats().blocks);
    assert(pipeline.stats().gain == 2.0);
}

void testQuietNoiseFloorIsNotPumpedUp() {
    Apex6AudioHapticPipeline pipeline;
    (void)feed(pipeline, stereoTone(80.0, 0.008, 0.008, 20.0));
    assert(pipeline.stats().gain == 2.0);
}

void testMakeupBringsQuietAndLoudSoundTogether() {
    Apex6AudioHapticPipeline quiet;
    Apex6AudioHapticPipeline loud;
    const auto quietOutput = feed(quiet, stereoTone(80.0, 0.05, 0.05, 30.0));
    const auto loudOutput = feed(loud, stereoTone(80.0, 0.25, 0.25, 30.0));
    const double quietLevel = rms(quietOutput.left, 28000, 30000);
    const double loudLevel = rms(loudOutput.left, 28000, 30000);
    assert(quietLevel > 18.0 && quietLevel < 25.0);
    assert(loudLevel > 18.0 && loudLevel < 25.0);
    assert(quiet.stats().gain > 5.0 && quiet.stats().gain < 6.5);
    assert(loud.stats().gain < 1.3);
}

void testGainStaysWithinItsLimits() {
    Apex6AudioHapticPipeline faint;
    (void)feed(faint, stereoTone(80.0, 0.02, 0.02, 60.0));
    assert(faint.stats().maximumGain <= 8.0 && faint.stats().gain > 7.9);
    Apex6AudioHapticPipeline full;
    (void)feed(full, stereoTone(80.0, 1.0, 1.0, 10.0));
    assert(full.stats().minimumGain >= 1.0 && full.stats().gain < 1.01);
}

void testGainRisesSlowlyAndFallsQuickly() {
    Apex6MakeupGain rising;
    double previous = rising.gain();
    for (int block = 0; block < 125; ++block) {
        const double gain = rising.update(0.03 * 0.03, 8.0);
        assert(gain >= previous);
        previous = gain;
    }
    assert(previous > 2.0 && previous < 3.0);
    Apex6MakeupGain falling;
    for (int block = 0; block < 125; ++block) (void)falling.update(0.5 * 0.5, 8.0);
    assert(falling.gain() < 1.05);
}

void testSidesShareOneGain() {
    Apex6AudioHapticPipeline pipeline;
    const auto output = feed(pipeline, stereoTone(80.0, 0.08, 0.04, 20.0));
    const double ratio = rms(output.left, 18000, 20000) / rms(output.right, 18000, 20000);
    assert(ratio > 1.85 && ratio < 2.1);
    Apex6AudioHapticPipeline oneSided;
    const auto single = feed(oneSided, stereoTone(80.0, 0.2, 0.0, 2.0));
    assert(peak(single.left) > 0 && peak(single.right) == 0);
}

void testOutputIsBounded() {
    Apex6AudioHapticConfig config;
    config.makeup.enabled = false;
    config.makeup.initialGain = 50.0;
    Apex6AudioHapticPipeline pipeline(config);
    const auto output = feed(pipeline, stereoTone(80.0, 1.0, -1.0, 1.0));
    const int limit = static_cast<int>(std::lround(112.0 / 127.0 * 32767.0));
    assert(peak(output.left) <= limit && peak(output.right) <= limit);
    assert(peak(output.left) > limit * 9 / 10);
    assert(pipeline.stats().limitedSamples > 0 && pipeline.stats().gain == 50.0);
}

void testInvalidSamplesDoNotPoisonTheFilters() {
    Apex6AudioHapticPipeline pipeline;
    auto input = stereoTone(80.0, 0.2, 0.2, 1.0);
    input[1000] = std::numeric_limits<float>::quiet_NaN();
    input[2001] = std::numeric_limits<float>::infinity();
    const auto output = feed(pipeline, input);
    assert(pipeline.stats().replacedSamples == 2);
    assert(rms(output.left, 500, 1000) > 5.0 && rms(output.right, 500, 1000) > 5.0);
}

void testGainMovesWithinABlock() {
    Apex6AudioHapticConfig config;
    config.translator.drive = 0.05;
    config.makeup.fallMs = 1.0;
    config.makeup.measureMs = 1.0;
    Apex6AudioHapticPipeline pipeline(config);
    Apex6AudioHapticConfig flat = config;
    flat.makeup.enabled = false;
    Apex6AudioHapticPipeline reference(flat);
    std::vector<float> input(kRate * 2, 0.05F);
    input.resize(kRate * 4, 0.9F);
    const auto output = feed(pipeline, input);
    const auto plain = feed(reference, input);
    double previous = 0.0;
    double largestStep = 0.0;
    double lowest = 1.0e9;
    double highest = 0.0;
    for (std::size_t index = 900; index < output.left.size(); ++index) {
        if (std::abs(static_cast<int>(plain.left[index])) < 60) continue;
        const double ratio = static_cast<double>(output.left[index]) / plain.left[index];
        if (previous > 0.0) largestStep = (std::max)(largestStep, std::fabs(ratio - previous));
        previous = ratio;
        lowest = (std::min)(lowest, ratio);
        highest = (std::max)(highest, ratio);
    }
    assert(highest - lowest > 0.4);
    assert(largestStep < 0.45 * (highest - lowest));
}

void testBridgeStaysAwakeBetweenEventsThenRests() {
    Apex6AudioHapticPipeline silent;
    assert(feed(silent, std::vector<float>(kRate * 2, 0.0F)).awake == 0);
    Apex6AudioHapticPipeline pipeline;
    auto input = stereoTone(80.0, 0.3, 0.3, 1.0);
    input.resize(kRate * 2 * 10, 0.0F);
    const auto output = feed(pipeline, input);
    assert(output.sequences.size() == 1250);
    assert(output.awake >= 750 && output.awake < 800);
}

void testResetStartsOver() {
    Apex6AudioHapticPipeline pipeline;
    auto input = stereoTone(80.0, 0.05, 0.05, 5.0);
    input.resize(input.size() + 100 * 2, 0.05F);
    const auto first = feed(pipeline, input);
    pipeline.reset();
    const auto second = feed(pipeline, input);
    assert(first.left == second.left && first.right == second.right);
    assert(second.sequences.front() == first.sequences.back() + 1);
}

void testSharedListeningChangesNothing() {
    Apex6AudioHapticConfig calm;
    calm.translator.eventFocus = 2.0;
    calm.translator.eventReleaseFocus = 1.2;
    Apex6AudioHapticConfig sharp;
    sharp.translator.eventFocus = 5.0;
    sharp.translator.eventReleaseFocus = 2.0;
    auto input = stereoTone(90.0, 0.3, 0.1, 0.6);
    const auto bright = stereoTone(2200.0, 0.2, 0.5, 0.6);
    for (std::size_t index = 0; index < input.size(); ++index) {
        if (index / 9600 % 2 == 1) input[index] += bright[index];
    }
    input[1001] = std::numeric_limits<float>::quiet_NaN();
    Apex6AudioHapticPipeline source(calm);
    Apex6AudioHapticPipeline alone(sharp);
    Apex6AudioHapticPipeline shared(sharp);
    std::vector<std::int16_t> expected;
    std::vector<std::int16_t> played;
    const auto store = [](std::vector<std::int16_t>& output) {
        return [&output](const DualSenseFeedback& feedback) {
            output.push_back(static_cast<std::int16_t>(feedback.kind));
            output.insert(output.end(), feedback.leftHapticSamples.begin(), feedback.leftHapticSamples.end());
            output.insert(output.end(), feedback.rightHapticSamples.begin(), feedback.rightHapticSamples.end());
        };
    };
    std::size_t chunk = 1;
    for (std::size_t position = 0; position < input.size() / 2;) {
        const std::size_t frames = (std::min)(chunk, input.size() / 2 - position);
        source.process(input.data() + position * 2, frames, {});
        alone.process(input.data() + position * 2, frames, store(expected));
        shared.processLike(source, store(played));
        position += frames;
        chunk = chunk * 7 % 991;
    }
    assert(std::count_if(expected.begin(), expected.end(), [](std::int16_t value) { return value > 100; }) > 100);
    assert(played == expected);
    assert(shared.stats().inputFrames == alone.stats().inputFrames);
    assert(shared.stats().replacedSamples == 1 && alone.stats().replacedSamples == 1);
    assert(shared.stats().outputRms == alone.stats().outputRms);
}

} // namespace

int main() {
    testSharedListeningChangesNothing();
    testOneBlockPerEightMilliseconds();
    testPacketSizeDoesNotChangeTheOutput();
    testSilenceStaysSilentAndKeepsTheGain();
    testQuietNoiseFloorIsNotPumpedUp();
    testMakeupBringsQuietAndLoudSoundTogether();
    testGainStaysWithinItsLimits();
    testGainRisesSlowlyAndFallsQuickly();
    testSidesShareOneGain();
    testOutputIsBounded();
    testInvalidSamplesDoNotPoisonTheFilters();
    testGainMovesWithinABlock();
    testBridgeStaysAwakeBetweenEventsThenRests();
    testResetStartsOver();
    std::puts("apex6 audio haptic pipeline tests passed");
    return 0;
}
