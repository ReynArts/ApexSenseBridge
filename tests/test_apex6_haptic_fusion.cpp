#include "dualsense/Apex6HapticFusion.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {

using namespace asb::dualsense;

constexpr int kDelay = 104;
constexpr int kHit = 1000;

struct Scene {
    std::vector<Apex6FusionInput> input;

    explicit Scene(int milliseconds) : input(static_cast<std::size_t>(milliseconds)) {}

    void rumble(int at, int length, std::uint8_t low, std::uint8_t high) {
        for (int index = at; index < at + length; ++index) {
            input[static_cast<std::size_t>(index)].low = low;
            input[static_cast<std::size_t>(index)].high = high;
        }
    }

    void sound(int at, double decayMs, double amplitude, bool recognized = false) {
        for (int index = at + kDelay; index < static_cast<int>(input.size()); ++index) {
            const double time = index - at - kDelay;
            const double value = amplitude * std::exp(-time / decayMs) * std::cos(6.283185307 * 0.06 * time);
            auto& frame = input[static_cast<std::size_t>(index)];
            for (std::size_t side = 0; side < 2; ++side) {
                frame.sound[side] += value;
                frame.foreground[side] += value;
                if (recognized) frame.recognized[side] += value;
            }
        }
    }
};

struct Result {
    std::vector<Apex6FusionSample> samples;
    Apex6FusionStats stats;
};

Result play(const Scene& scene, bool immediate = false) {
    Apex6FusionConfig config;
    config.immediateShock = immediate;
    Apex6HapticFusion fusion(config);
    Result result;
    for (const auto& frame : scene.input) result.samples.push_back(fusion.next(frame));
    result.stats = fusion.stats();
    return result;
}

double rms(const Result& result, int first, int last) {
    double sum = 0.0;
    for (int index = first; index < last; ++index) {
        const double value = result.samples[static_cast<std::size_t>(index)].left;
        sum += value * value;
    }
    return std::sqrt(sum / (last - first));
}

double peak(const Result& result, int first, int last) {
    double highest = 0.0;
    for (int index = first; index < last; ++index) {
        const auto& sample = result.samples[static_cast<std::size_t>(index)];
        highest = (std::max)({highest, std::abs(sample.left), std::abs(sample.right)});
    }
    return highest;
}

void testSilenceStaysSilent() {
    const auto result = play(Scene(2000));
    assert(peak(result, 0, 2000) == 0.0);
    assert(result.stats.rumbleOnsets == 0);
}

void testRumbleAndSoundBecomeOneEvent() {
    Scene scene(5000);
    scene.rumble(kHit, 200, 220, 160);
    scene.sound(kHit, 300.0, 60.0);
    const auto result = play(scene);
    assert(result.stats.rumbleOnsets == 1);
    assert(result.stats.matched == 1);
    assert(result.stats.unmatched == 0);
    assert(peak(result, 0, kHit + kDelay) == 0);
    assert(rms(result, kHit + kDelay, kHit + kDelay + 100) > 25.0);
    assert(rms(result, kHit + kDelay + 250, kHit + kDelay + 350) > 8.0);
    assert(peak(result, 4000, 5000) < 0.01);
}

void testImmediateShockStartsWithTheRumble() {
    Scene scene(3000);
    scene.rumble(kHit, 90, 200, 140);
    scene.sound(kHit, 150.0, 60.0);
    const auto shock = play(scene, true);
    assert(peak(shock, 0, kHit) == 0);
    assert(peak(shock, kHit, kHit + 20) > 25);
    assert(rms(shock, kHit + kDelay, kHit + kDelay + 60) > 20.0);
    assert(shock.stats.matched == 1);
}

void testRumbleWithoutSoundKeepsTheTexture() {
    Scene scene(2000);
    scene.rumble(kHit, 200, 220, 160);
    const auto result = play(scene);
    assert(result.stats.matched == 0);
    assert(result.stats.unmatched == 1);
    Apex6RumbleTexture texture(apex6RumbleTextureConfig(Apex6RumbleStyle::Textured), 1000);
    for (int index = 0; index + kDelay < 2000; ++index) {
        const auto& frame = scene.input[static_cast<std::size_t>(index)];
        const auto expected = texture.next(frame.low, frame.high);
        const auto& actual = result.samples[static_cast<std::size_t>(index + kDelay)];
        assert(std::abs(expected.left - actual.left) <= 7.0);
        assert(std::abs(expected.right - actual.right) <= 7.0);
    }
}

void testSoundAloneNeedsRecognition() {
    Scene unknown(3000);
    unknown.sound(kHit, 200.0, 60.0);
    const auto ignored = play(unknown);
    assert(ignored.stats.matched == 0);
    assert(peak(ignored, 0, 3000) == 0);

    Scene known(3000);
    known.sound(kHit, 200.0, 60.0, true);
    const auto heard = play(known);
    assert(heard.stats.matched == 0);
    for (int index = 0; index < 3000; ++index) {
        assert(heard.samples[static_cast<std::size_t>(index)].left == known.input[static_cast<std::size_t>(index)].recognized[0]);
    }

    Scene later(12000);
    later.rumble(kHit, 100, 200, 100);
    later.sound(9000, 200.0, 60.0, true);
    const auto quieter = play(later);
    const double highest = peak(quieter, 9000, 12000);
    assert(highest > 35.0 && highest < 37.0);
}

void testForceFollowsTheRumble() {
    const auto level = [](std::uint8_t low) {
        Scene scene(3000);
        scene.rumble(kHit, 150, low, 0);
        scene.sound(kHit, 250.0, 60.0);
        return rms(play(scene), kHit + kDelay, kHit + kDelay + 150);
    };
    const double weak = level(60);
    const double medium = level(130);
    const double strong = level(255);
    assert(weak > 5.0);
    assert(medium > weak * 1.2);
    assert(strong > medium * 1.2);
}

void testSoundLevelDoesNotChangeTheForce() {
    const auto level = [](double amplitude) {
        Scene scene(3000);
        scene.rumble(kHit, 150, 200, 0);
        scene.sound(kHit, 250.0, amplitude);
        return rms(play(scene), kHit + kDelay, kHit + kDelay + 150);
    };
    const double quiet = level(25.0);
    const double loud = level(100.0);
    assert(loud < quiet * 1.25 && loud > quiet * 0.8);
}

void testSoundStrength() {
    Scene scene(3000);
    scene.rumble(kHit, 200, 220, 160);
    scene.sound(kHit, 300.0, 60.0, true);
    const auto level = [&](double strength) {
        Apex6HapticFusion fusion;
        fusion.setSoundStrength(strength);
        Result result;
        for (const auto& frame : scene.input) result.samples.push_back(fusion.next(frame));
        return result;
    };
    const auto none = level(0.0);
    Apex6RumbleTexture texture(apex6RumbleTextureConfig(Apex6RumbleStyle::Textured), 1000);
    for (int index = 0; index + kDelay < 3000; ++index) {
        const auto& frame = scene.input[static_cast<std::size_t>(index)];
        const auto expected = texture.next(frame.low, frame.high);
        const double actual = none.samples[static_cast<std::size_t>(index + kDelay)].left;
        assert(std::abs(actual - expected.left) <= 7.0);
    }
    const int late = kHit + kDelay + 250;
    assert(rms(level(0.5), late, late + 100) < rms(level(1.0), late, late + 100) * 0.7);
    assert(rms(level(2.0), late, late + 100) > rms(level(1.0), late, late + 100) * 1.4);
}

void testEveryShotCountsOnce() {
    Scene scene(6000);
    for (int shot = 0; shot < 6; ++shot) {
        scene.rumble(kHit + shot * 500, 90, 170, 130);
        scene.sound(kHit + shot * 500, 80.0, 60.0);
    }
    const auto result = play(scene);
    assert(result.stats.rumbleOnsets == 6);
    assert(result.stats.matched == 6);
    assert(result.stats.unmatched == 0);
    for (int shot = 0; shot < 6; ++shot) {
        const int at = kHit + kDelay + shot * 500;
        assert(rms(result, at, at + 60) > 20.0);
        assert(rms(result, at + 350, at + 480) < rms(result, at, at + 60) * 0.25);
    }
}

void testOutputStaysInRange() {
    Scene scene(6000);
    for (std::size_t index = 0; index < scene.input.size(); ++index) {
        auto& frame = scene.input[index];
        const double value = index / 37 % 2 ? 400.0 : -400.0;
        frame.sound = {value, -value};
        frame.foreground = frame.recognized = frame.sound;
        frame.low = index / 90 % 2 ? 255 : 0;
        frame.high = index / 70 % 2 ? 255 : 0;
    }
    assert(peak(play(scene), 0, 6000) <= 127.0);
    assert(peak(play(scene, true), 0, 6000) <= 127.0);
}

} // namespace

int main() {
    testSilenceStaysSilent();
    testRumbleAndSoundBecomeOneEvent();
    testImmediateShockStartsWithTheRumble();
    testRumbleWithoutSoundKeepsTheTexture();
    testSoundAloneNeedsRecognition();
    testForceFollowsTheRumble();
    testSoundLevelDoesNotChangeTheForce();
    testSoundStrength();
    testEveryShotCountsOnce();
    testOutputStaysInRange();
    std::cout << "APEX 6 haptic fusion tests passed\n";
    return 0;
}
