#include "dualsense/Apex6RumbleTexture.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {

using namespace asb::dualsense;

constexpr std::array kTextures{Apex6RumbleStyle::Crisp, Apex6RumbleStyle::Textured, Apex6RumbleStyle::Wide};

struct Step {
    std::uint8_t low = 0;
    std::uint8_t high = 0;
    unsigned milliseconds = 0;
};

std::vector<Apex6RumbleSample> play(Apex6RumbleStyle style, const std::vector<Step>& steps, unsigned rate) {
    Apex6RumbleTexture texture(apex6RumbleTextureConfig(style), rate);
    std::vector<Apex6RumbleSample> samples;
    for (const auto& step : steps) {
        for (unsigned index = 0; index < step.milliseconds * rate / 1000U; ++index) {
            samples.push_back(texture.next(step.low, step.high));
        }
    }
    return samples;
}

double rms(const std::vector<Apex6RumbleSample>& samples, std::size_t first, std::size_t last, bool right = false) {
    double sum = 0.0;
    for (std::size_t index = first; index < last; ++index) {
        const double value = right ? samples[index].right : samples[index].left;
        sum += value * value;
    }
    return std::sqrt(sum / static_cast<double>(last - first));
}

void testNames() {
    for (const auto style : kApex6RumbleStyles) {
        assert(apex6RumbleStyleFromName(apex6RumbleStyleName(style)) == style);
    }
    assert(!apex6RumbleStyleFromName("") && !apex6RumbleStyleFromName("Crisp"));
}

void testSilenceStaysSilent() {
    for (const auto style : kTextures) {
        for (const auto& sample : play(style, {{0, 0, 500}}, 1000)) assert(sample.left == 0 && sample.right == 0);
    }
}

void testOnsetStandsOutThenTheHoldSettles() {
    for (const auto style : kTextures) {
        for (const unsigned rate : {1000U, 2000U}) {
            const auto samples = play(style, {{200, 200, 1500}}, rate);
            const std::size_t scale = rate / 1000U;
            for (const bool right : {false, true}) {
                const double start = rms(samples, 0, 40 * scale, right);
                const double held = rms(samples, 1000 * scale, 1500 * scale, right);
                assert(start > held * 1.25);
                assert(held > 12.0);
            }
        }
    }
}

void testReleaseEndsCompletely() {
    for (const auto style : kTextures) {
        const auto samples = play(style, {{255, 255, 300}, {0, 0, 700}}, 1000);
        assert(rms(samples, 300, 330) > 1.0);
        for (std::size_t index = 700; index < samples.size(); ++index) {
            assert(samples[index].left == 0 && samples[index].right == 0);
        }
    }
}

void testEveryPulseOfABurstIsFelt() {
    for (const auto style : kTextures) {
        std::vector<Step> burst;
        for (unsigned shot = 0; shot < 6; ++shot) {
            burst.push_back({std::uint8_t{180}, 0, 48});
            burst.push_back({0, 0, 48});
        }
        const auto samples = play(style, burst, 1000);
        const double first = rms(samples, 0, 40);
        for (std::size_t shot = 1; shot < 6; ++shot) {
            const double current = rms(samples, shot * 96, shot * 96 + 40);
            assert(current > first * 0.75 && current < first * 1.25);
        }
    }
}

void testStrongerRequestsFeelStronger() {
    for (const auto style : kTextures) {
        double previousStart = 0.0;
        double previousHeld = 0.0;
        for (const unsigned level : {30U, 80U, 140U, 200U, 255U}) {
            const auto samples = play(style, {{static_cast<std::uint8_t>(level), 0, 1500}}, 1000);
            const double start = rms(samples, 0, 40);
            const double held = rms(samples, 1000, 1500);
            assert(start > previousStart && held > previousHeld);
            previousStart = start;
            previousHeld = held;
        }
    }
}

void testSmallVariationsDoNotTick() {
    Apex6RumbleTexture texture(apex6RumbleTextureConfig(Apex6RumbleStyle::Crisp), 1000);
    std::vector<int> peaks;
    int peak = 0;
    for (unsigned index = 0; index < 3000; ++index) {
        const auto level = static_cast<std::uint8_t>(120 + ((index / 16) % 2 == 0 ? 6 : -6));
        peak = (std::max)(peak, std::abs(int(texture.next(level, 0).left)));
        if (index % 100 == 99) {
            peaks.push_back(peak);
            peak = 0;
        }
    }
    const auto [least, most] = std::minmax_element(peaks.begin() + 15, peaks.end());
    assert(*most <= *least + 6);
}

void testOnlyWideSharesTheSides() {
    for (const auto style : {Apex6RumbleStyle::Crisp, Apex6RumbleStyle::Textured}) {
        for (const auto& sample : play(style, {{255, 0, 300}}, 1000)) assert(sample.right == 0);
    }
    const auto wide = play(Apex6RumbleStyle::Wide, {{255, 0, 300}}, 1000);
    assert(rms(wide, 0, 300, true) > 10.0);
    assert(rms(wide, 0, 300) > rms(wide, 0, 300, true) * 1.5);
}

void testBounds() {
    std::uint32_t random = 7;
    for (const auto style : kTextures) {
        Apex6RumbleTexture texture(apex6RumbleTextureConfig(style), 2000);
        std::uint8_t low = 0;
        std::uint8_t high = 0;
        for (unsigned index = 0; index < 200000; ++index) {
            if (index % 37 == 0) {
                random = random * 1664525U + 1013904223U;
                low = static_cast<std::uint8_t>(random >> 24U);
                high = static_cast<std::uint8_t>(random >> 16U);
            }
            const auto sample = texture.next(low, high);
            assert(std::abs(int(sample.left)) <= 112 && std::abs(int(sample.right)) <= 112);
        }
    }
}

void testResetRepeatsTheSameOutput() {
    Apex6RumbleTexture texture(apex6RumbleTextureConfig(Apex6RumbleStyle::Textured), 1000);
    std::vector<int> first;
    for (unsigned index = 0; index < 400; ++index) first.push_back(texture.next(150, 90).left);
    texture.reset();
    for (unsigned index = 0; index < 400; ++index) assert(texture.next(150, 90).left == first[index]);
}

} // namespace

int main() {
    testNames();
    testSilenceStaysSilent();
    testOnsetStandsOutThenTheHoldSettles();
    testReleaseEndsCompletely();
    testEveryPulseOfABurstIsFelt();
    testStrongerRequestsFeelStronger();
    testSmallVariationsDoNotTick();
    testOnlyWideSharesTheSides();
    testBounds();
    testResetRepeatsTheSameOutput();
    std::cout << "Apex 6 rumble texture tests passed\n";
}
