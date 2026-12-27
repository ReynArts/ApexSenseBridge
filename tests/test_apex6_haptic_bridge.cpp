#ifdef NDEBUG
#undef NDEBUG
#endif

#include "dualsense/Apex6HapticBridge.h"
#include "dualsense/Apex6HapticShaping.h"
#include "dualsense/Apex6PcmGain.h"
#include "dualsense/Apex6TriggerEffect.h"
#include "dualsense/EffectStrength.h"
#include "dualsense/FeedbackRouter.h"
#include "flydigi/Apex6Protocol.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace {

int peak(const std::array<std::int8_t, 8>& samples) {
    int result = 0;
    for (const auto sample : samples) result = (std::max)(result, std::abs(static_cast<int>(sample)));
    return result;
}

constexpr unsigned kBurstFrames = asb::dualsense::apex6ImpactFrames(asb::dualsense::Apex6ImpactShape{});

void testNativeTriggerEffects() {
    using namespace asb::dualsense;
    std::array<std::uint8_t, 11> bytes{};
    bytes[0] = 0x21;
    bytes[1] = static_cast<std::uint8_t>((1U << 2U) | (1U << 3U));
    const auto packed = (1U << 6U) | (7U << 9U);
    bytes[3] = static_cast<std::uint8_t>(packed);
    bytes[4] = static_cast<std::uint8_t>(packed >> 8U);
    const auto feedback = decodeApex6TriggerEffect(asb::TriggerSide::Left, bytes, 0);
    assert(feedback && feedback->type == Apex6TriggerType::Feedback);
    assert(feedback->zoneStrengths[2] == 2 && feedback->zoneStrengths[3] == 8);
    Apex6TriggerRenderState weakState{};
    Apex6TriggerRenderState strongState{};
    assert(peak(renderApex6TriggerEffect(*feedback, 60, weakState)) <= 16);
    assert(peak(renderApex6TriggerEffect(*feedback, 90, strongState)) > 40);

    bytes[0] = 0x26;
    bytes[1] = 1U << 3U;
    bytes[3] = bytes[4] = 0;
    bytes[9] = 180;
    bytes[10] = 7;
    const auto vibration = decodeApex6TriggerEffect(asb::TriggerSide::Right, bytes, 0);
    assert(vibration && vibration->frequency == 180);
    Apex6TriggerRenderState vibrationState{};
    // A high requested frequency must never become high motor amplitude.
    assert(peak(renderApex6TriggerEffect(*vibration, 90, vibrationState)) <= 10);
    bytes[9] = 0;
    const auto silentVibration = decodeApex6TriggerEffect(
        asb::TriggerSide::Right, bytes, 0);
    assert(silentVibration);
    Apex6TriggerRenderState silentState{};
    assert(peak(renderApex6TriggerEffect(*silentVibration, 90, silentState)) == 0);

    const std::array<std::uint8_t, 11> referenceVibration{
        0x26, 0xFF, 0x03, 0xFF, 0xFF, 0xFF, 0x3F, 0, 0, 150, 0};
    const auto reference = decodeApex6TriggerEffect(
        asb::TriggerSide::Left, referenceVibration, 0);
    assert(reference && reference->frequency == 150);
    assert(reference->zoneStrengths[0] == 8 && reference->zoneStrengths[9] == 8);
    Apex6TriggerRenderState referenceState{};
    assert(peak(renderApex6TriggerEffect(*reference, 255, referenceState)) > 60);
    for (const auto type : {0x21, 0x25, 0x26}) {
        std::array<std::uint8_t, 11> empty{};
        empty[0] = static_cast<std::uint8_t>(type);
        empty[9] = 150;
        Apex6TriggerDecodeError error{};
        const auto decoded = decodeApex6TriggerEffect(
            asb::TriggerSide::Left, empty, 0, &error);
        assert(decoded && decoded->type == Apex6TriggerType::Off);
        assert(error == Apex6TriggerDecodeError::None);
    }

    bytes = {};
    bytes[0] = 0x25;
    bytes[1] = static_cast<std::uint8_t>((1U << 2U) | (1U << 7U));
    bytes[3] = 7;
    const auto weapon = decodeApex6TriggerEffect(asb::TriggerSide::Right, bytes, 0);
    assert(weapon && weapon->type == Apex6TriggerType::Weapon);
    assert(weapon->startZone == 2 && weapon->endZone == 7 && weapon->strength == 8);
    Apex6TriggerRenderState weaponState{};
    assert(peak(renderApex6TriggerEffect(*weapon, 0, weaponState)) == 0);
    assert(peak(renderApex6TriggerEffect(*weapon, 100, weaponState)) == 0);
    for (unsigned frame = 0; frame < kBurstFrames; ++frame) {
        assert(peak(renderApex6TriggerEffect(*weapon, 200, weaponState)) > 0);
    }
    assert(peak(renderApex6TriggerEffect(*weapon, 200, weaponState)) == 0);
    assert(peak(renderApex6TriggerEffect(*weapon, 0, weaponState)) == 0);
    assert(peak(renderApex6TriggerEffect(*weapon, 200, weaponState)) > 0);

    bytes[0] = 0x05;
    const auto off = decodeApex6TriggerEffect(asb::TriggerSide::Right, bytes, 0);
    assert(off && off->type == Apex6TriggerType::Off);
    bytes[0] = 0;
    assert(decodeApex6TriggerEffect(asb::TriggerSide::Right, bytes, 0)->type ==
           Apex6TriggerType::Off);
    bytes[0] = 0x25;
    bytes[2] = 0x80;
    Apex6TriggerDecodeError error{};
    assert(!decodeApex6TriggerEffect(asb::TriggerSide::Right, bytes, 0, &error));
    assert(error == Apex6TriggerDecodeError::InvalidParameters);
    bytes[0] = 0x7F;
    assert(!decodeApex6TriggerEffect(asb::TriggerSide::Right, bytes, 0, &error));
    assert(error == Apex6TriggerDecodeError::UnsupportedType);
}

void testBowEffect() {
    using namespace asb::dualsense;
    std::array<std::uint8_t, 11> bytes{0x22, 1, 1, 55}; // Endfield: zones 0/8, force 8, snap 7.
    Apex6TriggerDecodeError error{};
    const auto bow = decodeApex6TriggerEffect(asb::TriggerSide::Left, bytes, 0, &error);
    assert(bow && bow->type == Apex6TriggerType::Bow);
    assert(error == Apex6TriggerDecodeError::None);
    assert(bow->startZone == 0 && bow->endZone == 8);
    assert(bow->strength == 8 && bow->snapStrength == 7);
    Apex6TriggerRenderState state{};
    for (unsigned cycle = 0; cycle < 20; ++cycle) {
        assert(peak(renderApex6TriggerEffect(*bow, 0, state)) == 0);
        assert(peak(renderApex6TriggerEffect(*bow, 100, state)) > 0);
        for (unsigned frame = 0; frame < kBurstFrames; ++frame) {
            assert(peak(renderApex6TriggerEffect(*bow, 220, state)) > 0);
        }
        assert(peak(renderApex6TriggerEffect(*bow, 220, state)) == 0);
        assert(peak(renderApex6TriggerEffect(*bow, 255, state)) == 0);
    }
    // Receiving Bow while already held must not invent a crossing/snap.
    state.reset();
    assert(peak(renderApex6TriggerEffect(*bow, 255, state)) == 0);
    for (const auto mask : {0x001U, 0x103U, 0x201U, 0x801U}) {
        bytes[1] = static_cast<std::uint8_t>(mask);
        bytes[2] = static_cast<std::uint8_t>(mask >> 8U);
        assert(!decodeApex6TriggerEffect(asb::TriggerSide::Left, bytes, 0, &error));
        assert(error == Apex6TriggerDecodeError::InvalidParameters);
    }
    bytes = {0x22, 1, 1, 0x40};
    assert(!decodeApex6TriggerEffect(asb::TriggerSide::Left, bytes, 0, &error));
    bytes = {0x22};
    assert(decodeApex6TriggerEffect(asb::TriggerSide::Left, bytes, 0)->type == Apex6TriggerType::Off);
}

void testContinuousCarrierClock() {
    using namespace asb::dualsense;
    for (const auto type : {Apex6TriggerType::Feedback, Apex6TriggerType::Vibration}) {
        for (const auto frequency : {1, 30, 85, 150, 180, 255}) {
            Apex6TriggerEffect effect{};
            effect.type = type;
            effect.frequency = static_cast<std::uint8_t>(frequency);
            effect.zoneStrengths[9] = 8;
            Apex6TriggerRenderState left{}, right{};
            for (std::uint64_t block = 0; block < 250; ++block) {
                // Different press/release timing and independently installed effects.
                if (block % 19 == 0) right.reset();
                (void)renderApex6TriggerEffect(effect, 255, left, block * 8);
                (void)renderApex6TriggerEffect(effect, block % 3 == 0 ? 0 : 255,
                                               right, block * 8);
                (void)renderApex6TriggerEffect(effect, 255, left, block * 8 + 8);
                (void)renderApex6TriggerEffect(effect, 255, right, block * 8 + 8);
                const auto lt = renderApex6TriggerEffect(effect, 255, left, block * 8 + 16);
                const auto rt = renderApex6TriggerEffect(effect, 255, right, block * 8 + 16);
                assert(lt == rt); // Identical effects remain eligible for Both, at full duty.
            }
        }
    }
}

using Frame = std::array<std::int8_t, 8>;

std::vector<int> hold(int position, int frames) {
    return std::vector<int>(static_cast<std::size_t>(frames), position);
}

std::vector<int> ramp(int from, int to, int frames) {
    std::vector<int> result;
    for (int index = 0; index < frames; ++index) {
        result.push_back(from + (to - from) * (index + 1) / frames);
    }
    return result;
}

void append(std::vector<int>& target, const std::vector<int>& more) {
    target.insert(target.end(), more.begin(), more.end());
}

struct Player {
    asb::dualsense::Apex6TriggerEffect effect;
    asb::dualsense::Apex6TriggerRenderState state{};
    std::uint64_t offset = 0;

    Frame next(int position) {
        const auto frame = asb::dualsense::renderApex6TriggerEffect(
            effect, static_cast<std::uint8_t>(position), state, offset);
        offset += 8;
        return frame;
    }

    std::vector<Frame> play(const std::vector<int>& positions) {
        std::vector<Frame> frames;
        for (const auto position : positions) frames.push_back(next(position));
        return frames;
    }
};

asb::dualsense::Apex6TriggerEffect decodeNative(
    const std::array<std::uint8_t, 11>& bytes) {
    const auto decoded = asb::dualsense::decodeApex6TriggerEffect(
        asb::TriggerSide::Right, bytes, 0);
    assert(decoded);
    return *decoded;
}

asb::dualsense::Apex6TriggerEffect legacyEffect(
    asb::TriggerMode mode, std::array<std::uint8_t, 5> params) {
    asb::dualsense::Apex6TriggerEffect effect{};
    effect.type = asb::dualsense::Apex6TriggerType::Legacy;
    effect.legacy = asb::ForceTriggerCommand{asb::TriggerSide::Right, mode, params};
    return effect;
}

std::array<std::uint8_t, 11> zoneBytes(
    std::uint8_t type, unsigned mask, const std::array<unsigned, 10>& strengths,
    std::uint8_t frequency = 0) {
    std::array<std::uint8_t, 11> bytes{};
    bytes[0] = type;
    bytes[1] = static_cast<std::uint8_t>(mask);
    bytes[2] = static_cast<std::uint8_t>(mask >> 8U);
    std::uint32_t packed = 0;
    for (unsigned zone = 0; zone < 10; ++zone) {
        if ((mask & (1U << zone)) != 0) {
            packed |= static_cast<std::uint32_t>(strengths[zone] - 1U) << (zone * 3U);
        }
    }
    bytes[3] = static_cast<std::uint8_t>(packed);
    bytes[4] = static_cast<std::uint8_t>(packed >> 8U);
    bytes[5] = static_cast<std::uint8_t>(packed >> 16U);
    bytes[6] = static_cast<std::uint8_t>(packed >> 24U);
    bytes[9] = frequency;
    return bytes;
}

int settledPeak(const asb::dualsense::Apex6TriggerEffect& effect, int position) {
    Player player{effect};
    int result = 0;
    for (int frame = 0; frame < 12; ++frame) {
        const auto samples = player.next(position);
        if (frame >= 4) result = (std::max)(result, peak(samples));
    }
    return result;
}

std::vector<std::vector<int>> burstPeaks(const std::vector<Frame>& frames) {
    std::vector<std::vector<int>> bursts;
    std::vector<int> current;
    for (const auto& frame : frames) {
        const auto framePeak = peak(frame);
        if (framePeak > 0) {
            current.push_back(framePeak);
        } else if (!current.empty()) {
            bursts.push_back(current);
            current.clear();
        }
    }
    if (!current.empty()) bursts.push_back(current);
    return bursts;
}

std::vector<int> breakSequence() {
    std::vector<int> positions;
    append(positions, hold(0, 10));
    append(positions, ramp(0, 255, 100));
    append(positions, hold(255, 40));
    for (int index = 0; index < 20; ++index) append(positions, {175, 200});
    append(positions, ramp(255, 60, 50));
    append(positions, ramp(60, 255, 60));
    append(positions, ramp(255, 0, 50));
    append(positions, hold(0, 5));
    append(positions, ramp(0, 255, 100));
    append(positions, hold(255, 20));
    return positions;
}

int expectedBurstDrive(unsigned force) {
    using namespace asb::dualsense;
    const double fraction = (std::clamp)(
        (double(force) - kApex6TriggerForcePerStrength) /
            (kApex6TriggerBurstFullForce - kApex6TriggerForcePerStrength), 0.0, 1.0);
    return static_cast<int>(std::lround(
        kApex6TriggerBurstMinimumDrive +
        (kApex6TriggerBurstMaximumDrive - kApex6TriggerBurstMinimumDrive) * fraction));
}

void checkOneShotBursts(const std::vector<std::vector<int>>& bursts, int drive) {
    using namespace asb::dualsense;
    assert(bursts.size() == 2);
    for (const auto& burst : bursts) {
        assert(burst.size() == kBurstFrames);
        assert(burst[0] > burst.back());
        assert(burst[0] <= kApex6TriggerBurstMaximumDrive);
        assert(burst[0] <= drive && burst[0] >= drive * 9 / 10);
    }
}

void testSnapIsOneShotBurst() {
    using namespace asb::dualsense;
    for (const unsigned strength : {1U, 4U, 8U}) {
        const auto weapon = decodeNative(
            {0x25, 0x84, 0x00, static_cast<std::uint8_t>(strength - 1U)});
        Player player{weapon};
        const auto frames = player.play(breakSequence());
        checkOneShotBursts(burstPeaks(frames), expectedBurstDrive(strength * 8U));
        assert(player.state.burstsStarted == 2);
        for (const auto& frame : frames) assert(peak(frame) <= kApex6TriggerBurstMaximumDrive);
    }

    const auto weak = decodeNative({0x25, 0x84, 0x00, 0});
    const auto strong = decodeNative({0x25, 0x84, 0x00, 7});
    Player weakPlayer{weak};
    Player strongPlayer{strong};
    const auto weakPeaks = burstPeaks(weakPlayer.play(breakSequence()));
    const auto strongPeaks = burstPeaks(strongPlayer.play(breakSequence()));
    assert(strongPeaks[0][0] > weakPeaks[0][0]);
    assert(weakPeaks[0][0] >= 50);
}

void testLegacyBreakAndLockAreBursts() {
    using namespace asb::dualsense;
    for (const unsigned force : {8U, 64U, 130U}) {
        Player player{legacyEffect(asb::TriggerMode::SniperBreak,
                                   {38, 96, static_cast<std::uint8_t>(force), 0, 0})};
        const auto frames = player.play(breakSequence());
        checkOneShotBursts(burstPeaks(frames), expectedBurstDrive(force));
        assert(player.state.burstsStarted == 2);
    }
    Player noForce{legacyEffect(asb::TriggerMode::SniperBreak, {38, 96, 0, 0, 0})};
    for (const auto& frame : noForce.play(breakSequence())) assert(peak(frame) == 0);

    Player lock{legacyEffect(asb::TriggerMode::Lock, {100, 0, 0, 0, 0})};
    std::vector<int> positions;
    append(positions, hold(0, 10));
    append(positions, ramp(0, 255, 60));
    append(positions, hold(255, 40));
    append(positions, ramp(255, 128, 20));
    append(positions, ramp(128, 255, 20));
    append(positions, ramp(255, 60, 40));
    append(positions, ramp(60, 255, 60));
    append(positions, hold(255, 20));
    const auto frames = lock.play(positions);
    const auto bursts = burstPeaks(frames);
    assert(bursts.size() == 2);
    for (const auto& burst : bursts) {
        assert(burst.size() == kBurstFrames);
        assert(burst[0] >= kApex6TriggerNativeMaximumDrive * 9 / 10);
        assert(burst[0] <= kApex6TriggerNativeMaximumDrive);
    }
    assert(lock.state.burstsStarted == 2);
}

void testLegacyContinuousModesStartSmoothly() {
    using namespace asb::dualsense;
    const auto race = legacyEffect(asb::TriggerMode::Race, {20, 160, 0, 0, 0});
    int previous = 0;
    for (int position = 0; position <= 255; ++position) {
        const auto level = settledPeak(race, position);
        assert(level + 1 >= previous);
        assert(level <= kApex6TriggerNativeMaximumDrive);
        previous = level;
    }
    assert(settledPeak(race, 20) == 0);
    assert(settledPeak(race, 255) >= kApex6TriggerNativeMaximumDrive - 2);
    assert(settledPeak(race, 33) > 0 && settledPeak(race, 33) < kApex6TriggerNativeMaximumDrive - 10);

    for (const auto mode : {asb::TriggerMode::RecoilRattle, asb::TriggerMode::Vibration}) {
        const auto rattle = legacyEffect(mode, {50, 1, 60, 45, 0});
        assert(settledPeak(rattle, 60) == 0);
        assert(settledPeak(rattle, 255) >= 57 && settledPeak(rattle, 255) <= 60);
    }
}

void testProgressiveFeedbackFollowsProfile() {
    using namespace asb::dualsense;
    std::array<unsigned, 10> slope{};
    for (unsigned zone = 0; zone < 10; ++zone) slope[zone] = 1 + zone * 7 / 9;
    const auto progressive = decodeNative(zoneBytes(0x21, 0x3FF, slope));
    int previous = 0;
    int largestStep = 0;
    int first = -1;
    for (int position = 8; position <= 255; ++position) {
        const auto level = settledPeak(progressive, position);
        if (first < 0) {
            first = level;
            previous = level;
        }
        assert(level + 1 >= previous);
        largestStep = (std::max)(largestStep, std::abs(level - previous));
        previous = level;
    }
    assert(largestStep <= 2);
    assert(first >= 7 && first <= 8);
    assert(settledPeak(progressive, 255) >= 62);
    assert(settledPeak(progressive, 13) >= 6 && settledPeak(progressive, 13) <= 9);
    assert(settledPeak(progressive, 128) > settledPeak(progressive, 64));
    assert(settledPeak(progressive, 192) > settledPeak(progressive, 128));

    std::array<unsigned, 10> sparse{};
    sparse[1] = sparse[2] = 8;
    sparse[6] = sparse[7] = 4;
    const auto gapped = decodeNative(zoneBytes(
        0x21, (1U << 1) | (1U << 2) | (1U << 6) | (1U << 7), sparse));
    int sparseStep = 0;
    int sparsePrevious = 0;
    for (int position = 0; position <= 255; ++position) {
        const auto level = settledPeak(gapped, position);
        sparseStep = (std::max)(sparseStep, std::abs(level - sparsePrevious));
        sparsePrevious = level;
        if (position < 25 || (position > 78 && position < 153) || position > 205) {
            assert(level == 0);
        }
    }
    assert(sparseStep <= 8);
    assert(settledPeak(gapped, 38) >= 62);
    assert(settledPeak(gapped, 166) >= 30 && settledPeak(gapped, 166) <= 33);

    std::array<unsigned, 10> flat{};
    for (auto& value : flat) value = 6;
    const auto uniform = decodeNative(zoneBytes(0x21, 0x3F8, flat));
    assert(settledPeak(uniform, 76) == 0);
    assert(settledPeak(uniform, 200) >= 47 && settledPeak(uniform, 200) <= 48);
    assert(settledPeak(uniform, 83) > 10 && settledPeak(uniform, 83) < 40);
    assert(settledPeak(uniform, 95) >= 47);
}

int zeroCrossings(const std::vector<Frame>& frames) {
    int crossings = 0;
    int previous = 0;
    for (const auto& frame : frames) {
        for (const auto sample : frame) {
            if (sample == 0) continue;
            if (previous != 0 && (sample > 0) != (previous > 0)) ++crossings;
            previous = sample;
        }
    }
    return crossings;
}

void testVibrationHonoursZoneStrengthsAndFrequency() {
    using namespace asb::dualsense;
    std::array<unsigned, 10> strengths{};
    strengths[2] = 2;
    strengths[3] = 8;
    strengths[4] = 4;
    const auto vibration = decodeNative(zoneBytes(0x26, 0x1C, strengths, 60));
    assert(settledPeak(vibration, 64) >= 19 && settledPeak(vibration, 64) <= 20);
    assert(settledPeak(vibration, 90) >= 77 && settledPeak(vibration, 90) <= 80);
    assert(settledPeak(vibration, 115) >= 39 && settledPeak(vibration, 115) <= 41);
    assert(settledPeak(vibration, 77) >= 47 && settledPeak(vibration, 77) <= 53);
    int previous = 0;
    for (int position = 64; position <= 90; ++position) {
        const auto level = settledPeak(vibration, position);
        assert(level + 1 >= previous);
        previous = level;
    }
    assert(settledPeak(vibration, 20) == 0 && settledPeak(vibration, 200) == 0);

    std::array<unsigned, 10> flat{};
    for (auto& value : flat) value = 5;
    for (const unsigned frequency : {40U, 50U, 100U, 160U}) {
        const auto effect = decodeNative(zoneBytes(0x26, 0x3FF, flat, static_cast<std::uint8_t>(frequency)));
        Player player{effect};
        const auto frames = player.play(hold(200, 120));
        const auto expected = static_cast<int>(2 * frequency * 960 / 1000);
        assert(std::abs(zeroCrossings(frames) - expected) <= 4);
        assert(settledPeak(effect, 200) >= 48 && settledPeak(effect, 200) <= 50);
    }
}

void testBowRampsThenBurstsThenStaysSilent() {
    using namespace asb::dualsense;
    const auto bow = decodeNative({0x22, 0x82, 0x00, 55});
    assert(bow.startZone == 1 && bow.endZone == 7);
    int previous = 0;
    for (int position = 0; position < 180; ++position) {
        const auto level = settledPeak(bow, position);
        assert(level + 1 >= previous);
        previous = level;
    }
    assert(previous >= 44 && previous <= 48);
    assert(settledPeak(bow, 10) == 0);

    std::vector<int> positions;
    append(positions, hold(0, 10));
    append(positions, ramp(0, 255, 100));
    const auto crossIndex = static_cast<std::size_t>(
        std::find_if(positions.begin(), positions.end(),
                     [](int position) { return position >= 180; }) - positions.begin());
    append(positions, hold(255, 30));
    const auto releaseStart = positions.size();
    append(positions, ramp(255, 0, 60));
    const auto releaseEnd = positions.size();
    append(positions, hold(0, 5));
    const auto secondStart = positions.size();
    append(positions, ramp(0, 255, 100));

    Player player{bow};
    const auto frames = player.play(positions);
    int rampPeak = 0;
    for (std::size_t index = 0; index < crossIndex; ++index) {
        rampPeak = (std::max)(rampPeak, peak(frames[index]));
    }
    const auto burstFrames = kBurstFrames;
    assert(peak(frames[crossIndex]) > rampPeak);
    assert(peak(frames[crossIndex]) >= expectedBurstDrive(7U * 8U) * 9 / 10);
    for (std::size_t offset = 0; offset < burstFrames; ++offset) {
        assert(peak(frames[crossIndex + offset]) > 0);
    }
    assert(peak(frames[crossIndex]) > peak(frames[crossIndex + burstFrames - 1]));
    for (std::size_t index = crossIndex + burstFrames; index < releaseEnd; ++index) {
        if (index >= releaseStart && positions[index] <= 30) break;
        assert(peak(frames[index]) == 0);
    }
    int secondRamp = 0;
    std::size_t secondBurst = 0;
    for (std::size_t index = secondStart; index < frames.size(); ++index) {
        if (positions[index] < 180) secondRamp = (std::max)(secondRamp, peak(frames[index]));
        else if (secondBurst == 0) secondBurst = index;
    }
    assert(secondRamp > 40);
    assert(peak(frames[secondBurst]) > secondRamp);
    assert(player.state.burstsStarted == 2);
}

void testRetargetKeepsBurstWithoutRetrigger() {
    using namespace asb::dualsense;
    Player player{decodeNative({0x25, 0x84, 0x00, 7})};
    assert(peak(player.next(0)) == 0);
    assert(peak(player.next(200)) > 0);
    player.state.retarget();
    for (unsigned frame = 1; frame < kBurstFrames; ++frame) {
        assert(peak(player.next(200)) > 0);
    }
    assert(peak(player.next(200)) == 0);
    assert(player.state.burstsStarted == 1);

    Player cut{decodeNative({0x25, 0x84, 0x00, 7})};
    assert(peak(cut.next(0)) == 0);
    assert(peak(cut.next(200)) > 0);
    cut.effect = Apex6TriggerEffect{};
    for (unsigned frame = 1; frame < kBurstFrames; ++frame) {
        assert(peak(cut.next(200)) > 0);
    }
    assert(peak(cut.next(200)) == 0);
    assert(peak(cut.next(200)) == 0);
}

std::uint32_t nextRandom(std::uint32_t& seed) {
    seed = seed * 1664525U + 1013904223U;
    return seed >> 8U;
}

void testRendererBoundsAndContinuity() {
    using namespace asb::dualsense;
    std::array<unsigned, 10> slope{};
    std::array<unsigned, 10> reversed{};
    for (unsigned zone = 0; zone < 10; ++zone) {
        slope[zone] = 1 + zone * 7 / 9;
        reversed[zone] = 8 - zone * 7 / 9;
    }
    const std::vector<std::pair<Apex6TriggerEffect, Apex6TriggerEffect>> continuous{
        {decodeNative(zoneBytes(0x21, 0x3FF, slope)),
         decodeNative(zoneBytes(0x21, 0x3FF, reversed))},
        {decodeNative(zoneBytes(0x26, 0x3FF, slope, 90)),
         decodeNative(zoneBytes(0x26, 0x3FF, reversed, 90))},
    };
    for (const auto& [first, second] : continuous) {
        const double frequency = first.type == Apex6TriggerType::Feedback
            ? kApex6TriggerCarrierFrequency : 90.0;
        const double drive = first.type == Apex6TriggerType::Feedback
            ? 8.0 * kApex6TriggerFeedbackDrivePerLevel : 8.0 * kApex6TriggerVibrationDrivePerLevel;
        const int bound = static_cast<int>(
            drive * 2.0 * 3.14159265358979 * frequency / 1000.0 + drive / 8.0 + 2.0);
        Player player{first};
        std::uint32_t seed = 12345;
        int position = 0;
        int previousSample = 0;
        for (int frame = 0; frame < 4000; ++frame) {
            if (nextRandom(seed) % 41 == 0) position = static_cast<int>(nextRandom(seed) % 256);
            else position = (std::clamp)(position + static_cast<int>(nextRandom(seed) % 41) - 20, 0, 255);
            if (frame % 53 == 0) {
                player.effect = (frame / 53) % 2 == 0 ? first : second;
                player.state.retarget();
            }
            for (const auto sample : player.next(position)) {
                assert(std::abs(int(sample)) <= kApex6TriggerNativeMaximumDrive);
                assert(std::abs(int(sample) - previousSample) <= bound);
                previousSample = sample;
            }
        }
    }

    const std::vector<Apex6TriggerEffect> all{
        decodeNative({0x25, 0x84, 0x00, 7}),
        decodeNative({0x22, 0x82, 0x00, 55}),
        decodeNative(zoneBytes(0x21, 0x3FF, slope)),
        decodeNative(zoneBytes(0x26, 0x3FF, reversed, 130)),
        legacyEffect(asb::TriggerMode::Race, {0, 255, 0, 0, 0}),
        legacyEffect(asb::TriggerMode::SniperBreak, {0, 255, 255, 0, 0}),
        legacyEffect(asb::TriggerMode::RecoilRattle, {255, 255, 255, 255, 0}),
        legacyEffect(asb::TriggerMode::Vibration, {0, 1, 255, 0, 0}),
        legacyEffect(asb::TriggerMode::Lock, {255, 255, 255, 255, 255}),
        Apex6TriggerEffect{},
    };
    for (const auto& effect : all) {
        Player player{effect};
        std::uint32_t seed = 987;
        for (int frame = 0; frame < 4000; ++frame) {
            if (frame % 29 == 0) player.state.retarget();
            if (frame % 997 == 0) player.state.reset();
            const auto position = static_cast<int>(nextRandom(seed) % 256);
            for (const auto sample : player.next(position)) {
                assert(std::abs(int(sample)) <= kApex6TriggerMaximumDrive);
            }
        }
    }
}

std::vector<int> pressReleasePress() {
    std::vector<int> positions;
    append(positions, hold(0, 10));
    append(positions, ramp(0, 255, 60));
    append(positions, hold(255, 200));
    append(positions, ramp(255, 0, 40));
    append(positions, hold(0, 10));
    append(positions, ramp(0, 255, 60));
    append(positions, hold(255, 200));
    return positions;
}

struct SceneFacts {
    asb::dualsense::Apex6WeaponPreset preset;
    double gain;
    unsigned waveMilliseconds;
    unsigned carrierFrom;
    unsigned carrierTo;
    double carrierLow;
    double carrierHigh;
};

constexpr std::array<SceneFacts, 11> kSceneFacts{{
    {asb::dualsense::Apex6WeaponPreset::MachineGun, 37.5, 94, 0, 40, 88.0, 102.0},
    {asb::dualsense::Apex6WeaponPreset::Rifle, 37.5, 84, 0, 40, 88.0, 102.0},
    {asb::dualsense::Apex6WeaponPreset::SubmachineGun, 37.5, 60, 0, 30, 85.0, 105.0},
    {asb::dualsense::Apex6WeaponPreset::LightMachineGun, 37.5, 94, 0, 60, 88.0, 102.0},
    {asb::dualsense::Apex6WeaponPreset::Pistol, 28, 200, 82, 150, 60.0, 80.0},
    {asb::dualsense::Apex6WeaponPreset::Shotgun, 28, 320, 100, 200, 48.0, 64.0},
    {asb::dualsense::Apex6WeaponPreset::Sword, 36, 185, 0, 50, 205.0, 250.0},
    {asb::dualsense::Apex6WeaponPreset::Blade, 40, 155, 0, 40, 200.0, 240.0},
    {asb::dualsense::Apex6WeaponPreset::Dagger, 40, 125, 40, 75, 205.0, 255.0},
    {asb::dualsense::Apex6WeaponPreset::Axe, 40, 270, 0, 200, 64.0, 76.0},
    {asb::dualsense::Apex6WeaponPreset::Club, 36, 180, 0, 140, 62.0, 74.0},
}};

constexpr std::array<double, 4> kPresetLevels{0.5, 0.7, 0.85, 1.0};

int presetDrive(const asb::dualsense::Apex6TriggerEffect& effect) {
    return effect.type == asb::dualsense::Apex6TriggerType::Rhythm ? effect.rhythm.drive
                                                                   : effect.impactDrive;
}

int expectedPresetPeak(const asb::dualsense::Apex6TriggerEffect& effect) {
    return (std::min)(presetDrive(effect), int(asb::dualsense::kApex6TriggerMaximumDrive));
}

std::vector<int> presetSamples(const asb::dualsense::Apex6TriggerEffect& effect,
                               std::size_t count) {
    Player player{effect};
    (void)player.next(0);
    std::vector<int> samples;
    while (samples.size() < count) {
        for (const auto sample : player.next(255)) samples.push_back(sample);
    }
    samples.resize(count);
    return samples;
}

double zeroCrossingFrequency(const std::vector<int>& samples, unsigned from, unsigned to) {
    std::vector<double> crossings;
    std::size_t last = to;
    for (std::size_t index = from; index < to; ++index) {
        if (samples[index] == 0) continue;
        if (last != to && (samples[index] > 0) != (samples[last] > 0)) {
            const double a = samples[last];
            const double b = samples[index];
            crossings.push_back(double(last) + (double(index) - double(last)) * a / (a - b));
        }
        last = index;
    }
    assert(crossings.size() >= 3);
    return 1000.0 * double(crossings.size() - 1) / (2.0 * (crossings.back() - crossings.front()));
}

double rootMeanSquare(const std::vector<int>& samples, std::size_t from, std::size_t to) {
    double sum = 0.0;
    for (std::size_t index = from; index < to; ++index) sum += double(samples[index]) * samples[index];
    return std::sqrt(sum / static_cast<double>(to - from));
}

void testPresetTable() {
    using namespace asb::dualsense;
    for (std::size_t index = 0; index < kApex6WeaponPresetCount; ++index) {
        const auto preset = static_cast<Apex6WeaponPreset>(index);
        const auto name = apex6WeaponPresetName(preset);
        assert(apex6WeaponPresetFromName(name) == preset);
        int previousDrive = 0;
        for (unsigned level = 1; level <= 4; ++level) {
            const auto effect = makeApex6WeaponPreset(preset, level);
            const int drive = presetDrive(effect);
            assert(drive >= 40 && drive <= 160);
            assert(drive >= previousDrive);
            previousDrive = drive;
            assert(effect.type == (apex6WeaponPresetIsTrain(preset) ? Apex6TriggerType::Rhythm
                                                                   : Apex6TriggerType::Impact));
            if (apex6WeaponPresetIsTrain(preset)) {
                assert(apex6ImpactTotalSamples(effect.rhythm.pulse) <= effect.rhythm.periodSamples);
                assert(effect.rhythm.activeFrom == 80 && effect.rhythm.activeTo == 255);
                assert(effect.rhythm.pulse.tailSamples == 0);
            } else {
                assert(effect.rearmPosition < effect.triggerPosition || effect.triggerPosition == 0);
                assert(effect.impact.tailSamples == (preset == Apex6WeaponPreset::SniperRifle ? 1000 : 0));
            }
        }
        assert(makeApex6WeaponPreset(preset, 0) == makeApex6WeaponPreset(preset, 1));
        assert(makeApex6WeaponPreset(preset, 77) == makeApex6WeaponPreset(preset, 4));
    }
    for (const auto* alias : {"Machine Gun", "machine-gun", "MACHINEGUN", "machine_gun"}) {
        assert(apex6WeaponPresetFromName(alias) == Apex6WeaponPreset::MachineGun);
    }
    assert(apex6WeaponPresetFromName("Submachine Gun") == Apex6WeaponPreset::SubmachineGun);
    assert(apex6WeaponPresetFromName("light machine gun") == Apex6WeaponPreset::LightMachineGun);
    assert(apex6WeaponPresetFromName("Sniper Rifle") == Apex6WeaponPreset::SniperRifle);
    for (const auto* rejected : {"", "sniper", "weapon", "bow", "resistance", "vibration", "gun"}) {
        assert(!apex6WeaponPresetFromName(rejected));
    }

    const auto pistol = makeApex6WeaponPreset(Apex6WeaponPreset::Pistol, 4);
    const auto sniper = makeApex6WeaponPreset(Apex6WeaponPreset::SniperRifle, 4);
    assert(pistol.triggerPosition == 50 && sniper.triggerPosition == 178);
    assert(makeApex6WeaponPreset(Apex6WeaponPreset::Pistol, 4, std::uint8_t{80}).triggerPosition == 80);
    assert(makeApex6WeaponPreset(Apex6WeaponPreset::Axe, 4).triggerPosition == 80);
    for (const auto preset : {Apex6WeaponPreset::Sword, Apex6WeaponPreset::Blade,
                              Apex6WeaponPreset::Axe, Apex6WeaponPreset::Club}) {
        assert(makeApex6WeaponPreset(preset, 4).triggerPosition == 80);
    }
    assert(makeApex6WeaponPreset(Apex6WeaponPreset::Shotgun, 4).triggerPosition == 50);
    assert(makeApex6WeaponPreset(Apex6WeaponPreset::Dagger, 4).triggerPosition == 50);
    const auto shotgun = makeApex6WeaponPreset(Apex6WeaponPreset::Shotgun, 4);
    assert(apex6ImpactTotalSamples(shotgun.impact) > apex6ImpactTotalSamples(pistol.impact));
    assert(shotgun.impactDrive == pistol.impactDrive);
    for (unsigned level = 1; level <= 4; ++level) {
        const auto rendered = makeApex6WeaponPreset(Apex6WeaponPreset::SniperRifle, level);
        assert(rendered.impactDrive == std::lround(kApex6TriggerSniperDrive * kPresetLevels[level - 1]));
        assert(rendered.impact.segmentCount == 0 && rendered.impact.frequency == 100.0);
        assert(apex6ImpactBodySamples(rendered.impact) == 81);
    }

    for (std::size_t index = 0; index < kApex6WeaponPresetCount; ++index) {
        for (unsigned level = 1; level <= 4; ++level) {
            Player player{makeApex6WeaponPreset(static_cast<Apex6WeaponPreset>(index), level)};
            std::uint32_t seed = 4242U + static_cast<std::uint32_t>(index);
            for (int frame = 0; frame < 2500; ++frame) {
                if (frame % 61 == 0) player.state.retarget();
                for (const auto sample : player.next(static_cast<int>(nextRandom(seed) % 256))) {
                    assert(std::abs(int(sample)) <= kApex6TriggerMaximumDrive);
                }
            }
        }
    }
}

void testPositionOneShotPlaysOncePerPress() {
    using namespace asb::dualsense;
    for (const auto preset : {Apex6WeaponPreset::Pistol, Apex6WeaponPreset::Shotgun,
                              Apex6WeaponPreset::Sword, Apex6WeaponPreset::Blade,
                              Apex6WeaponPreset::Dagger, Apex6WeaponPreset::Axe,
                              Apex6WeaponPreset::Club}) {
        const auto effect = makeApex6WeaponPreset(preset, 4);
        Player player{effect};
        std::vector<Frame> frames;
        std::vector<std::size_t> starts;
        for (const auto position : pressReleasePress()) {
            const auto before = player.state.burstsStarted;
            frames.push_back(player.next(position));
            if (player.state.burstsStarted > before) starts.push_back(frames.size() - 1);
        }
        assert(starts.size() == 2 && player.state.burstsStarted == 2);
        const auto length = apex6ImpactFrames(effect.impact);
        for (const auto start : starts) {
            int bodyPeak = 0;
            for (std::size_t index = start; index < start + length; ++index) {
                bodyPeak = (std::max)(bodyPeak, peak(frames[index]));
            }
            assert(peak(frames[start]) > 0);
            assert(bodyPeak <= expectedPresetPeak(effect));
            assert(bodyPeak >= expectedPresetPeak(effect) * 9 / 10);
            for (std::size_t index = start + length; index < start + length + 20; ++index) {
                assert(peak(frames[index]) == 0);
            }
        }
    }

    Player jitter{makeApex6WeaponPreset(Apex6WeaponPreset::Pistol, 4)};
    std::vector<int> positions;
    append(positions, hold(0, 5));
    append(positions, ramp(0, 120, 20));
    for (int index = 0; index < 60; ++index) append(positions, {52, 120, 49, 90});
    const auto bursts = burstPeaks(jitter.play(positions));
    assert(bursts.size() == 1 && jitter.state.burstsStarted == 1);

    Player rearm{makeApex6WeaponPreset(Apex6WeaponPreset::Pistol, 4)};
    positions.clear();
    append(positions, hold(0, 5));
    append(positions, ramp(0, 120, 20));
    append(positions, hold(120, 20));
    append(positions, ramp(120, 46, 10));
    append(positions, ramp(46, 120, 10));
    append(positions, hold(120, 20));
    append(positions, ramp(120, 20, 10));
    append(positions, ramp(20, 120, 10));
    append(positions, hold(120, 20));
    (void)rearm.play(positions);
    assert(rearm.state.burstsStarted == 2);
}

void testPresetsFollowTheSceneShapes() {
    using namespace asb::dualsense;
    for (const auto& facts : kSceneFacts) {
        const bool train = apex6WeaponPresetIsTrain(facts.preset);
        for (unsigned level = 1; level <= 4; ++level) {
            const auto effect = makeApex6WeaponPreset(facts.preset, level);
            assert(presetDrive(effect) ==
                   std::lround(facts.gain * kApex6TriggerPresetDrivePerGain * kPresetLevels[level - 1]));
            const auto& shape = train ? effect.rhythm.pulse : effect.impact;
            const auto length = apex6ImpactTotalSamples(shape);
            const auto samples = presetSamples(effect, length);
            int samplePeak = 0;
            for (const auto sample : samples) samplePeak = (std::max)(samplePeak, std::abs(sample));
            assert(samplePeak <= expectedPresetPeak(effect));
            assert(samplePeak >= expectedPresetPeak(effect) * 9 / 10);
        }
        const auto effect = makeApex6WeaponPreset(facts.preset, 4);
        const auto& shape = train ? effect.rhythm.pulse : effect.impact;
        assert(shape.segmentCount >= 1 && shape.segmentCount <= kApex6ImpactMaximumSegments);
        assert(shape.tailSamples == 0);
        const auto length = apex6ImpactTotalSamples(shape);
        assert(length <= facts.waveMilliseconds && length * 2 >= facts.waveMilliseconds);
        const auto samples = presetSamples(effect, length);
        const double carrier = zeroCrossingFrequency(samples, facts.carrierFrom, facts.carrierTo);
        assert(carrier >= facts.carrierLow && carrier <= facts.carrierHigh);
        int samplePeak = 0;
        for (const auto sample : samples) samplePeak = (std::max)(samplePeak, std::abs(sample));
        std::size_t attack = 0;
        while (std::abs(samples[attack]) * 2 < samplePeak) ++attack;
        assert(attack <= 8);
        assert(rootMeanSquare(samples, length - length / 4, length) <
               0.5 * rootMeanSquare(samples, 0, length / 4));
        int finalPeak = 0;
        for (std::size_t index = length - length / 10; index < length; ++index) {
            finalPeak = (std::max)(finalPeak, std::abs(samples[index]));
        }
        assert(finalPeak * 3 < samplePeak);
    }
}

void testSniperTailDecaysForAboutASecond() {
    using namespace asb::dualsense;
    const auto effect = makeApex6WeaponPreset(Apex6WeaponPreset::SniperRifle, 4);
    Player player{effect};
    std::vector<int> positions;
    append(positions, hold(0, 10));
    append(positions, ramp(0, 255, 40));
    append(positions, hold(255, 200));
    std::vector<Frame> frames;
    std::vector<bool> priority;
    for (const auto position : positions) {
        frames.push_back(player.next(position));
        priority.push_back(player.state.burstInFrame);
    }
    assert(player.state.burstsStarted == 1);
    std::size_t first = 0;
    while (peak(frames[first]) == 0) ++first;
    const auto body = apex6ImpactBodySamples(effect.impact);
    assert(peak(frames[first]) >= effect.impactDrive * 9 / 10);
    const auto bodyFrames = (body + 7U) / 8U;
    for (std::size_t index = first; index < first + bodyFrames - 1; ++index) {
        assert(priority[index]);
    }
    for (std::size_t index = first + bodyFrames + 1; index < first + apex6ImpactFrames(effect.impact); ++index) {
        assert(!priority[index]);
    }
    int previousWindow = 1000;
    int lastWindow = 0;
    for (std::size_t window = 0; window < 8; ++window) {
        int windowPeak = 0;
        for (std::size_t index = 0; index < 12; ++index) {
            const auto frame = first + bodyFrames + 2 + window * 12 + index;
            windowPeak = (std::max)(windowPeak, peak(frames[frame]));
        }
        assert(windowPeak <= previousWindow);
        assert(windowPeak <= static_cast<int>(effect.impactDrive * effect.impact.tailLevel) + 2);
        if (window == 0) assert(windowPeak >= 20);
        if (window < 6) assert(windowPeak > 0);
        previousWindow = windowPeak;
        lastWindow = windowPeak;
    }
    assert(lastWindow <= 5);
    const auto totalFrames = apex6ImpactFrames(effect.impact);
    assert(totalFrames >= 130 && totalFrames <= 140);
    assert(peak(frames[first + totalFrames]) == 0);
}

std::vector<std::int8_t> flatten(const std::vector<Frame>& frames) {
    std::vector<std::int8_t> samples;
    for (const auto& frame : frames) samples.insert(samples.end(), frame.begin(), frame.end());
    return samples;
}


void testRhythmTrainFollowsTheSceneCadence() {
    using namespace asb::dualsense;
    for (const auto& facts : kSceneFacts) {
        if (!apex6WeaponPresetIsTrain(facts.preset)) continue;
        const auto effect = makeApex6WeaponPreset(facts.preset, 4);
        const int kContinuityBound = static_cast<int>(
            effect.rhythm.drive * 1.05 * 2.0 * 3.14159265358979 * kApex6TriggerBurstFrequency / 1000.0) + 3;
        const auto period = effect.rhythm.periodSamples;
        assert(period == facts.waveMilliseconds);
        assert(apex6ImpactTotalSamples(effect.rhythm.pulse) <= period);
        Player player{effect};
        std::vector<int> positions;
        append(positions, hold(0, 10));
        append(positions, hold(79, 10));
        const auto pressAt = positions.size();
        for (int index = 0; index < 300; ++index) positions.push_back(100 + (index * 37) % 156);
        const auto releaseAt = positions.size();
        append(positions, hold(0, 20));
        const auto frames = player.play(positions);
        const auto samples = flatten(frames);
        for (std::size_t index = 0; index < pressAt * 8; ++index) assert(samples[index] == 0);
        const std::vector<int> held(samples.begin() + pressAt * 8, samples.begin() + releaseAt * 8);
        assert(held[0] == 0);
        for (std::size_t index = period; index < held.size(); ++index) {
            assert(held[index] == held[index - period]);
        }
        int pulsePeak = 0;
        for (std::size_t index = 0; index < period; ++index) {
            pulsePeak = (std::max)(pulsePeak, std::abs(held[index]));
        }
        assert(pulsePeak <= expectedPresetPeak(effect));
        assert(pulsePeak >= expectedPresetPeak(effect) * 9 / 10);
        for (std::size_t index = 1; index < held.size(); ++index) {
            assert(std::abs(held[index] - held[index - 1]) <= kContinuityBound);
        }
        const auto tail = flatten(std::vector<Frame>(frames.end() - 3, frames.end()));
        for (const auto sample : tail) assert(sample == 0);
    }
    const auto cadence = [](Apex6WeaponPreset preset) {
        return 1000.0 / makeApex6WeaponPreset(preset, 4).rhythm.periodSamples;
    };
    assert(std::abs(cadence(Apex6WeaponPreset::MachineGun) - 10.6) < 0.1);
    assert(std::abs(cadence(Apex6WeaponPreset::Rifle) - 11.9) < 0.1);
    assert(std::abs(cadence(Apex6WeaponPreset::SubmachineGun) - 16.7) < 0.1);
    assert(std::abs(cadence(Apex6WeaponPreset::LightMachineGun) - 10.6) < 0.1);

    Player restart{makeApex6WeaponPreset(Apex6WeaponPreset::MachineGun, 4)};
    std::vector<int> positions;
    append(positions, hold(200, 20));
    append(positions, hold(0, 4));
    append(positions, hold(200, 20));
    const auto frames = restart.play(positions);
    assert(peak(frames[20]) == 0 && peak(frames[23]) == 0);
    assert(peak(frames[24]) > 0);
    assert(frames[24][0] == 0 && frames[24][1] != 0);
}

void testMachineAndGallopingDecodeToRhythm() {
    using namespace asb::dualsense;
    const auto machine = decodeNative({0x27, 0x84, 0x00, 7 | (2 << 3), 60, 12});
    assert(machine.type == Apex6TriggerType::Rhythm && machine.rhythm.modulated);
    assert(machine.rhythm.periodSamples == 1200 && machine.rhythm.pulse.frequency == 60.0);
    assert(machine.rhythm.levelA == 84.0 && machine.rhythm.levelB == 24.0);
    assert(machine.rhythm.activeFrom == 52 && machine.rhythm.activeTo == 204);
    Player player{machine};
    std::vector<int> positions;
    append(positions, hold(30, 10));
    append(positions, hold(120, 160));
    append(positions, hold(230, 10));
    const auto samples = flatten(player.play(positions));
    for (std::size_t index = 0; index < 80; ++index) assert(samples[index] == 0);
    const auto window = [&samples](std::size_t from, std::size_t length) {
        int result = 0;
        for (std::size_t index = from; index < from + length; ++index) {
            result = (std::max)(result, std::abs(int(samples[80 + index])));
        }
        return result;
    };
    assert(window(0, 50) >= 70 && window(0, 50) <= 84);
    assert(window(575, 50) >= 20 && window(575, 50) <= 30);
    assert(window(1150, 50) >= 70);
    for (std::size_t index = 1360; index < samples.size(); ++index) assert(samples[index] == 0);

    assert(decodeNative({0x27, 0x84, 0x00, 5 | (5 << 3), 60, 12}).type == Apex6TriggerType::Legacy);
    assert(decodeNative({0x27, 0x84, 0x00, 7, 60, 3}).type == Apex6TriggerType::Legacy);
    assert(decodeNative({0x23, 0x84, 0x00, (3 << 3) | 1, 4}).type == Apex6TriggerType::Legacy);
    assert(decodeNative({0x23, 0x84, 0x00, (1 << 3) | 3, 9}).type == Apex6TriggerType::Legacy);
    Apex6TriggerDecodeError error{};
    assert(!decodeApex6TriggerEffect(asb::TriggerSide::Left, {0x27, 0x00, 0x80, 7, 60, 12}, 0, &error));
    assert(error == Apex6TriggerDecodeError::UnsupportedType);

    const auto gallop = decodeNative({0x23, 0x84, 0x00, (1 << 3) | 3, 4});
    assert(gallop.type == Apex6TriggerType::Rhythm && !gallop.rhythm.modulated);
    assert(gallop.rhythm.periodSamples == 250);
    assert(gallop.rhythm.firstPulseOffset == 31 && gallop.rhythm.secondPulseOffset == 93);
    Player galloper{gallop};
    const auto gallopSamples = flatten(galloper.play(hold(120, 125)));
    const auto pulse = apex6ImpactTotalSamples(gallop.rhythm.pulse);
    for (std::size_t index = 0; index < gallopSamples.size(); ++index) {
        const auto cycle = index % 250;
        const bool inFirst = cycle >= 31 && cycle < 31 + pulse;
        const bool inSecond = cycle >= 93 && cycle < 93 + pulse;
        if (!inFirst && !inSecond) assert(gallopSamples[index] == 0);
    }
    int firstPeak = 0;
    int secondPeak = 0;
    for (std::size_t index = 0; index < 250; ++index) {
        if (index >= 31 && index < 31 + pulse) firstPeak = (std::max)(firstPeak, std::abs(int(gallopSamples[index])));
        if (index >= 93 && index < 93 + pulse) secondPeak = (std::max)(secondPeak, std::abs(int(gallopSamples[index])));
    }
    assert(firstPeak >= 55 && firstPeak <= 64 && secondPeak >= 55 && secondPeak <= 64);
}

void testLowFrequencyVibrationIsAPulseTrain() {
    using namespace asb::dualsense;
    const auto effect = decodeNative({0x26, 0xF0, 0x03, 0x00, 0xB0, 0x6D, 0x1B, 0, 0, 12, 0});
    assert(effect.type == Apex6TriggerType::Rhythm && !effect.rhythm.modulated);
    assert(effect.rhythm.periodSamples == 83 && effect.rhythm.drive == 89);
    assert(effect.rhythm.activeFrom >= 100 && effect.rhythm.activeFrom <= 110);
    Player player{effect};
    std::vector<int> positions;
    append(positions, hold(0, 5));
    append(positions, hold(200, 60));
    const auto samples = flatten(player.play(positions));
    int pulsePeak = 0;
    unsigned pulses = 0;
    unsigned zeros = 100;
    for (const auto sample : samples) {
        pulsePeak = (std::max)(pulsePeak, std::abs(int(sample)));
        if (sample == 0) {
            ++zeros;
        } else {
            if (zeros >= 15) ++pulses;
            zeros = 0;
        }
    }
    assert(pulsePeak >= 70 && pulsePeak <= 89);
    assert(pulses >= 5 && pulses <= 6);

    const auto slow = decodeNative({0x26, 0xF0, 0x03, 0x00, 0xB0, 0x6D, 0x1B, 0, 0, 31, 0});
    assert(slow.type == Apex6TriggerType::Vibration && slow.frequency == 31);

    const auto gapped = decodeNative(zoneBytes(0x26, (1U << 2) | (1U << 7),
        {0, 0, 2, 0, 0, 0, 0, 4, 0, 0}, 12));
    assert(gapped.rhythm.zoned && gapped.rhythm.activeTo == 204);
    assert(settledPeak(gapped, 64) > 0);
    assert(settledPeak(gapped, 192) > settledPeak(gapped, 64));
    Player playGapped{gapped};
    (void)playGapped.play(hold(64, 4));
    assert(peak(playGapped.next(120)) == 0);
    const auto nextZone = playGapped.next(192);
    assert(nextZone[0] == 0 && peak(nextZone) > 0);
    assert(peak(playGapped.next(225)) == 0);
}

void testZonedPulseTrainKeepsItsCadenceNearEdges() {
    using namespace asb::dualsense;
    const auto jitter = [](const Apex6TriggerEffect& effect, int low, int high) {
        Player player{effect};
        std::vector<int> positions;
        for (int frame = 0; frame < 64; ++frame) positions.push_back(frame % 2 ? low : high);
        unsigned active = 0;
        for (const auto& frame : player.play(positions)) {
            if (peak(frame) > 0) ++active;
        }
        assert(player.state.trainActive && player.state.trainElapsed == 64U * 8U);
        return active;
    };
    const auto fromRest = decodeNative(zoneBytes(0x26, 0x3FF, {8, 8, 8, 8, 8, 8, 8, 8, 8, 8}, 4));
    assert(fromRest.rhythm.zoned);
    const auto steady = jitter(fromRest, 9, 9);
    assert(steady > 0 && steady < 32);
    assert(jitter(fromRest, 7, 9) == steady);
    const auto fromZone3 = decodeNative(zoneBytes(0x26, 0x3F8, {0, 0, 0, 8, 8, 8, 8, 8, 8, 8}, 4));
    assert(jitter(fromZone3, 76, 79) <= steady);
    assert(jitter(fromZone3, 74, 82) <= steady);

    Player repress{fromRest};
    (void)repress.play(hold(200, 10));
    assert(peak(repress.next(0)) == 0 && !repress.state.trainActive);
    assert(settledPeak(fromRest, 4) == 0);
    const auto again = repress.next(200);
    assert(again[0] == 0 && peak(again) > 0);
}

void testVibrationStartPlaysADetent() {
    using namespace asb::dualsense;
    auto effect = decodeNative({0x26, 0xFF, 0x03, 73, 146, 36, 9, 0, 0, 180, 0});
    assert(effect.type == Apex6TriggerType::Vibration && !effect.detent);
    Player plain{effect};
    (void)plain.play(hold(100, 20));
    std::vector<int> crossing;
    append(crossing, hold(0, 5));
    append(crossing, hold(100, 10));
    Player withoutDetent{effect};
    (void)withoutDetent.play(crossing);
    assert(withoutDetent.state.burstsStarted == 0);

    effect.detent = true;
    Player player{effect};
    std::vector<int> positions;
    append(positions, hold(0, 5));
    append(positions, hold(100, 10));
    append(positions, hold(0, 10));
    append(positions, hold(100, 10));
    const auto frames = player.play(positions);
    assert(player.state.burstsStarted == 2);
    assert(peak(frames[5]) > 30 && peak(frames[5]) <= kApex6TriggerDetentMaximumDrive);
    Player held{effect};
    (void)held.play(hold(100, 20));
    assert(held.state.burstsStarted == 0);

    Player installed{effect};
    installed.state.detentPending = true;
    (void)installed.play(hold(200, 10));
    assert(installed.state.burstsStarted == 1 && !installed.state.detentPending);
}

void testSingleZoneFeedbackUsesGameZone() {
    using namespace asb::dualsense;
    std::array<unsigned, 10> strengths{};
    strengths[7] = 1;
    // The gas trigger in the tested game: Feedback on zone 7 only (70-80%).
    const auto effect = decodeNative(zoneBytes(0x21, 1U << 7, strengths));
    assert(effect.type == Apex6TriggerType::Feedback);
    assert(effect.startZone == 7 && effect.endZone == 7);

    // Baseline behaviour is the game's own Feedback: only zone 7 (about
    // 70-80% of the travel) drives the motor; no synthetic band or click.
    for (const int position : {0, 64, 128, 160, 170, 210, 220, 255}) {
        assert(settledPeak(effect, position) == 0);
    }
    for (const int position : {185, 190, 195, 200}) {
        const int level = settledPeak(effect, position);
        assert(level > 0 && level <= 10);
    }
    assert(settledPeak(effect, 192) >= 7);

    // The button character remains available for custom profiles and keeps
    // its three distinct segments.
    const auto clickShape = apex6KickdownClickShape();
    assert(clickShape.segmentCount == 3);
    assert(clickShape.segments[0].frequency > clickShape.segments[1].frequency);
    assert(clickShape.segments[1].frequency > clickShape.segments[2].frequency);
    assert(clickShape.segments[1].startSample > clickShape.segments[0].startSample);
    assert(clickShape.segments[2].startSample > clickShape.segments[1].startSample);
    assert(apex6ImpactBodySamples(clickShape) >= 44);
    assert(apex6ImpactBodySamples(clickShape) <= 60);
    Player player{effect};
    for (int position = 0; position <= 255; ++position) (void)player.next(position);
    assert(player.state.burstsStarted == 0);
}

void testCustomTriggerProfileKickdown() {
    using namespace asb::dualsense;
    const auto path = std::filesystem::current_path() /
                      "asb-apex6-trigger-profile-test.ini";
    {
        std::ofstream file(path, std::ios::out | std::ios::trunc);
        file << "[profile]\n"
                "side=rt\n"
                "mode=0x21\n"
                "mask=128\n"
                "packed=0\n"
                "start=50\n"
                "click=90\n"
                "medium=150\n"
                "burst=75\n"
                "shape=soft\n"
                "frequency=120\n"
                "vibration_boost=400\n";
    }
    std::string error;
    const auto profiles = loadApex6TriggerProfiles(path.string(), error);
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    assert(error.empty());
    assert(profiles.size() == 1);
    const auto& profile = profiles.front();
    assert(profile.side && *profile.side == asb::TriggerSide::Right);
    assert(profile.mode == 0x21 && profile.mask == 128 && profile.packed == 0);
    assert(profile.customization.startPercent == 50.0);
    assert(profile.customization.clickPercent == 90.0);
    assert(profile.customization.mediumDrive == 15.0);
    assert(profile.customization.clickDrive > 90.0 &&
           profile.customization.clickDrive < 100.0);
    assert(profile.customization.shape == 3);
    assert(profile.customization.frequency == 120.0);
    assert(profile.customization.vibrationBoost == 4.0);

    const auto custom = makeApex6CustomFeedbackEffect(profile.customization);
    assert(custom.type == Apex6TriggerType::Feedback);
    assert(custom.custom.enabled);
    // The medium band follows the profile, not the game's original zone.
    assert(settledPeak(custom, 120) == 0);
    assert(settledPeak(custom, 130) >= 13 && settledPeak(custom, 130) <= 15);
    assert(settledPeak(custom, 225) >= 13 && settledPeak(custom, 225) <= 15);
    assert(settledPeak(custom, 235) == 0);

    // 90% is position 230; crossing it plays the selected click character.
    Player player{custom};
    for (int position = 0; position <= 229; ++position) (void)player.next(position);
    assert(player.state.burstsStarted == 0);
    int burstPeak = 0;
    const unsigned frames = apex6ImpactFrames(apex6KickdownClickShapeForId(3));
    for (unsigned frame = 0; frame < frames; ++frame) {
        burstPeak = (std::max)(burstPeak, peak(player.next(230)));
    }
    assert(player.state.burstsStarted == 1);
    assert(burstPeak >= 70);
    for (unsigned frame = 0; frame < 8; ++frame) assert(peak(player.next(255)) == 0);

    // "Сила, %" of a click: 100% (drive 127) already reaches the 127 actuator
    // amplitude ceiling, so 200% (drive 254) cannot get taller. It now extends
    // the hold/release up to 2x instead, adding real pulse energy; 200% used to
    // be clamped to exactly the same 100% waveform.
    const auto measureClick = [&](double drive) {
        auto candidate = profile;
        candidate.customization.clickDrive = drive;
        candidate.customization.vibrationBoost = 1.0;
        const auto effect = makeApex6CustomTriggerProfileEffect(candidate);
        Player burstPlayer{effect};
        for (int position = 0; position <= 229; ++position) (void)burstPlayer.next(position);
        int peakValue = 0;
        int energy = 0;
        int activeFrames = 0;
        const unsigned maxFrames = apex6ImpactFrames(apex6KickdownClickShapeForId(3)) * 4;
        for (unsigned frame = 0; frame < maxFrames; ++frame) {
            const int framePeak = peak(burstPlayer.next(230));
            peakValue = (std::max)(peakValue, framePeak);
            if (framePeak > 0) {
                ++activeFrames;
                energy += framePeak;
            }
        }
        return std::tuple{peakValue, energy, activeFrames};
    };
    const auto [peak100, energy100, frames100] = measureClick(127.0);
    const auto [peak200, energy200, frames200] = measureClick(254.0);
    assert(peak100 >= 120 && peak100 <= 127);
    assert(peak200 >= 120 && peak200 <= 127);
    assert(frames200 >= frames100 + 4);
    assert(energy200 >= energy100 * 3 / 2);

    // "Vibration boost" is a plain multiplier; Feedback doubles its medium
    // baseline (medium 150 -> 30) so 400% reaches the native ceiling (120 raw,
    // clamped to 96). Click drive grows multiplicatively as well but is
    // already clamped by the actuator ceiling.
    const auto boosted = makeApex6CustomTriggerProfileEffect(profile);
    assert(boosted.type == Apex6TriggerType::Feedback && boosted.custom.enabled);
    assert(boosted.custom.mediumDrive == 120.0);
    assert(boosted.custom.clickDrive > 300.0);
    assert(settledPeak(boosted, 120) == 0);
    assert(settledPeak(boosted, 130) >= 88 && settledPeak(boosted, 130) <= 96);
    assert(settledPeak(boosted, 225) >= 88 && settledPeak(boosted, 225) <= 96);
    assert(settledPeak(boosted, 235) == 0);

    // The reported weak case: medium 35% and frequency 11 Hz at boost 1000%.
    // Feedback doubles medium baseline (3.5 -> 7); boost x10 gives 70 (was 35).
    // The low frequency is rendered as 85 Hz carrier pulses, so 11 Hz keeps
    // full carrier strength instead of fading with a slow sine. Medium 80%
    // still gives a stronger 96/96, preserving the medium slider's control.
    Apex6TriggerCustomProfile low{};
    low.mode = 0x21;
    low.customization.startPercent = 54.0;
    low.customization.clickPercent = 80.0;
    low.customization.mediumDrive = 3.5;
    low.customization.frequency = 11.0;
    low.customization.vibrationBoost = 10.0;
    low.customization.effectsSpecified = true;
    const auto lowBoosted = makeApex6CustomTriggerProfileEffect(low);
    assert(lowBoosted.type == Apex6TriggerType::Feedback && lowBoosted.custom.enabled);
    assert(lowBoosted.custom.mediumDrive == 70.0);
    Player lowPlayer{lowBoosted};
    int lowPeak = 0;
    for (int frame = 0; frame < 200; ++frame) {
        lowPeak = (std::max)(lowPeak, peak(lowPlayer.next(180)));
    }
    assert(lowPeak >= 60);

    auto louder = low;
    louder.customization.mediumDrive = 8.0; // 80% medium
    const auto louderEff = makeApex6CustomTriggerProfileEffect(louder);
    assert(louderEff.custom.mediumDrive == 160.0); // clamped to 96 in the renderer
    Player louderPlayer{louderEff};
    int louderPeak = 0;
    for (int frame = 0; frame < 200; ++frame) {
        louderPeak = (std::max)(louderPeak, peak(louderPlayer.next(180)));
    }
    assert(louderPeak >= 88 && louderPeak > lowPeak);

    // Shape ids map to distinct click characters.
    assert(apex6ImpactBodySamples(apex6KickdownClickShapeForId(2)) <
           apex6ImpactBodySamples(apex6KickdownClickShape()));
    assert(apex6KickdownClickShapeForId(1).frequency == 95.0);
    assert(apex6KickdownClickShapeForId(3).frequency == 58.0);

    // The bridge's live matching uses the raw game bytes, side, mode, mask and
    // packed strengths recorded by the Tray.
    std::array<unsigned, 10> strengths{};
    strengths[7] = 1;
    const auto rawBytes = zoneBytes(0x21, 1U << 7, strengths);
    Apex6TriggerEffect rawEffect{};
    rawEffect.type = Apex6TriggerType::Feedback;
    std::vector<Apex6TriggerCustomProfile> matchProfiles{profile};
    assert(applyApex6TriggerCustomProfiles(asb::TriggerSide::Right, rawBytes,
                                           rawEffect, matchProfiles));
    assert(rawEffect.custom.enabled && rawEffect.custom.startPercent == 50.0);
    Apex6TriggerEffect wrongSide{};
    wrongSide.type = Apex6TriggerType::Feedback;
    assert(!applyApex6TriggerCustomProfiles(asb::TriggerSide::Left, rawBytes,
                                            wrongSide, matchProfiles));
    assert(!wrongSide.custom.enabled);

    // A malformed profile is reported instead of silently becoming a click at 0%.
    {
        std::ofstream file(path, std::ios::out | std::ios::trunc);
        file << "[profile]\nside=rt\nmode=0x99\nmask=128\nstart=80\nclick=90\n";
    }
    const auto invalid = loadApex6TriggerProfiles(path.string(), error);
    std::filesystem::remove(path, ignored);
    assert(!error.empty());
    assert(invalid.empty());

    // A recorded Vibration effect keeps its type: editing the start range,
    // strength level or frequency does not turn it into another effect.
    {
        std::ofstream file(path, std::ios::out | std::ios::trunc);
        file << "[profile]\n"
                "game=afop.exe\n"
                "name=Bow draw\n"
                "side=rt\n"
                "mode=0x26\n"
                "match=exact\n"
                "mask=128\n"
                "packed=0\n"
                "start=30\n"
                "click=80\n"
                "medium=100\n"
                "frequency=120\n"
                "effects=80:tick:80\n";
    }
    error.clear();
    const auto vibrationProfiles = loadApex6TriggerProfiles(path.string(), error);
    std::filesystem::remove(path, ignored);
    assert(error.empty());
    assert(vibrationProfiles.size() == 1);
    assert(vibrationProfiles.front().mode == 0x26);
    std::array<std::uint8_t, 11> vibrationBytes{0x26, 0x80, 0, 0, 0, 0, 0, 0, 0, 45, 0};
    auto vibration = decodeNative(vibrationBytes);
    assert(vibration.type == Apex6TriggerType::Vibration);
    assert(applyApex6TriggerCustomProfiles(asb::TriggerSide::Right, vibrationBytes,
                                           vibration, vibrationProfiles));
    assert(vibration.type == Apex6TriggerType::Vibration);
    assert(!vibration.custom.enabled);
    assert(vibration.frequency == 120.0);
    assert(vibration.zoneStrengths[3] == 3 && vibration.zoneStrengths[7] == 3);
    assert(vibration.zoneStrengths[2] == 0 && vibration.zoneStrengths[8] == 0);
    assert(settledPeak(vibration, 100) >= 28 && settledPeak(vibration, 100) <= 32);
    assert(settledPeak(vibration, 230) == 0);
    auto boostedVibrationProfile = vibrationProfiles.front();
    boostedVibrationProfile.customization.vibrationBoost = 4.0;
    const auto boostedVibration = makeApex6CustomTriggerProfileEffect(boostedVibrationProfile);
    assert(boostedVibration.type == Apex6TriggerType::Vibration);
    assert(boostedVibration.zoneStrengths[3] == 8 && boostedVibration.zoneStrengths[7] == 8);
    assert(settledPeak(boostedVibration, 100) > settledPeak(vibration, 100));

    // A recorded Rhythm effect keeps its pulse train when edited.
    {
        std::ofstream file(path, std::ios::out | std::ios::trunc);
        file << "[profile]\n"
                "game=afop.exe\n"
                "name=Bow rhythm\n"
                "side=rt\n"
                "mode=0x26\n"
                "match=any\n"
                "start=71\n"
                "click=100\n"
                "medium=100\n"
                "frequency=12\n"
                "effects=\n";
    }
    error.clear();
    const auto rhythmProfiles = loadApex6TriggerProfiles(path.string(), error);
    std::filesystem::remove(path, ignored);
    assert(error.empty());
    assert(rhythmProfiles.size() == 1);
    const std::array<std::uint8_t, 11> rhythmBytes{
        0x26, 0x80, 0x03, 0x00, 0x00, 0xE0, 0x3F, 0, 0, 12, 0};
    auto rhythm = decodeNative(rhythmBytes);
    assert(rhythm.type == Apex6TriggerType::Rhythm);
    assert(applyApex6TriggerCustomProfiles(asb::TriggerSide::Left, rhythmBytes,
                                           rhythm, rhythmProfiles));
    assert(rhythm.type == Apex6TriggerType::Rhythm);
    assert(!rhythm.custom.enabled);
    assert(rhythm.rhythm.zoned);
    assert(rhythm.zoneStrengths[7] == 3 && rhythm.zoneStrengths[9] == 3);
    assert(rhythm.zoneStrengths[6] == 0);
    assert(settledPeak(rhythm, 50) == 0);
    Player rhythmPlayer{rhythm};
    for (int position = 0; position <= 200; ++position) (void)rhythmPlayer.next(position);
    assert(rhythmPlayer.state.trainActive);

    // A recorded Bow keeps its draw ramp and release burst.
    {
        std::ofstream file(path, std::ios::out | std::ios::trunc);
        file << "[profile]\n"
                "game=afop.exe\n"
                "name=Bow\n"
                "side=rt\n"
                "mode=0x22\n"
                "match=any\n"
                "start=20\n"
                "click=50\n"
                "medium=100\n"
                "frequency=85\n"
                "effects=50:shot:100\n";
    }
    error.clear();
    const auto bowProfiles = loadApex6TriggerProfiles(path.string(), error);
    std::filesystem::remove(path, ignored);
    assert(error.empty());
    assert(bowProfiles.size() == 1);
    const std::array<std::uint8_t, 11> bowBytes{
        0x22, 0x06, 0x00, 0x0D, 0, 0, 0, 0, 0, 0, 0};
    auto bow = decodeNative(bowBytes);
    assert(bow.type == Apex6TriggerType::Bow);
    assert(applyApex6TriggerCustomProfiles(asb::TriggerSide::Right, bowBytes,
                                           bow, bowProfiles));
    assert(bow.type == Apex6TriggerType::Bow);
    assert(bow.custom.enabled);
    assert(bow.custom.mediumDrive == 18.0);
    assert(bow.custom.startPercent == 20.0 && bow.custom.clickPercent == 50.0);
    assert(settledPeak(bow, 100) >= 8 && settledPeak(bow, 100) <= 13);
    auto boostedBowProfile = bowProfiles.front();
    boostedBowProfile.customization.vibrationBoost = 4.0;
    const auto boostedBow = makeApex6CustomTriggerProfileEffect(boostedBowProfile);
    assert(boostedBow.type == Apex6TriggerType::Bow && boostedBow.custom.enabled);
    assert(boostedBow.custom.mediumDrive == 48.0);
    assert(settledPeak(boostedBow, 100) >= 20 && settledPeak(boostedBow, 100) > settledPeak(bow, 100));
    Player bowPlayer{bow};
    for (int position = 0; position <= 127; ++position) (void)bowPlayer.next(position);
    assert(bowPlayer.state.burstsStarted == 0);
    for (unsigned frame = 0; frame < 8; ++frame) (void)bowPlayer.next(128);
    assert(bowPlayer.state.burstsStarted == 1);

    // A Weapon/shot effect keeps its one-shot character: a burst at the
    // configured trigger position with no vibration band.
    {
        std::ofstream file(path, std::ios::out | std::ios::trunc);
        file << "[profile]\n"
                "game=afop.exe\n"
                "name=Shotgun\n"
                "effect_id=25 0C 00 05 00 00 00 00 00 00 00\n"
                "side=rt\n"
                "mode=0x25\n"
                "match=exact\n"
                "mask=12\n"
                "packed=5\n"
                "start=0\n"
                "click=100\n"
                "medium=0\n"
                "frequency=85\n"
                "effects=30:shot:100\n";
    }
    error.clear();
    const auto weaponProfiles = loadApex6TriggerProfiles(path.string(), error);
    std::filesystem::remove(path, ignored);
    assert(error.empty());
    assert(weaponProfiles.size() == 1);
    assert(weaponProfiles.front().mode == 0x25);
    const std::array<std::uint8_t, 11> shotgunBytes{
        0x25, 0x0C, 0x00, 0x05, 0, 0, 0, 0, 0, 0, 0};
    auto shotgun = decodeNative(shotgunBytes);
    assert(shotgun.type == Apex6TriggerType::Weapon);
    assert(applyApex6TriggerCustomProfiles(asb::TriggerSide::Right, shotgunBytes,
                                           shotgun, weaponProfiles));
    assert(shotgun.type == Apex6TriggerType::Feedback && shotgun.custom.enabled);
    assert(shotgun.custom.mediumDrive == 0.0);
    assert(shotgun.custom.effects.size() == 1);
    assert(shotgun.custom.effects[0].positionPercent == 30.0);
    assert(shotgun.custom.effects[0].drive > 120.0);
    assert(settledPeak(shotgun, 100) == 0);
    assert(settledPeak(shotgun, 150) == 0);
    Player shotPlayer{shotgun};
    for (int position = 0; position <= 76; ++position) (void)shotPlayer.next(position);
    assert(shotPlayer.state.burstsStarted == 0);
    for (unsigned frame = 0; frame < 8; ++frame) (void)shotPlayer.next(77);
    assert(shotPlayer.state.burstsStarted == 1);
}




void testCustomTriggerBandAtFullPress() {
    using namespace asb::dualsense;
    Apex6TriggerCustomProfile profile{};
    profile.mode = 0x21;
    profile.customization.startPercent = 60.0;
    profile.customization.clickPercent = 100.0;
    profile.customization.mediumDrive = 24.0;
    profile.customization.frequency = 85.0;
    profile.customization.effectsSpecified = true;
    const auto band = makeApex6CustomTriggerProfileEffect(profile);
    assert(band.type == Apex6TriggerType::Feedback && band.custom.enabled);
    const int nearFull = settledPeak(band, 250);
    const int atFull = settledPeak(band, 255);
    assert(nearFull >= 42 && nearFull <= 54);
    assert(atFull >= 42 && atFull <= 54);
    assert(atFull * 10 >= nearFull * 8);
    assert(settledPeak(band, 5) == 0);

    // A band whose "end vibration" is below 100% still stops before the end.
    auto shorter = profile;
    shorter.customization.clickPercent = 90.0;
    const auto shortBand = makeApex6CustomTriggerProfileEffect(shorter);
    assert(settledPeak(shortBand, 225) > 0);
    assert(settledPeak(shortBand, 255) == 0);

    // Bow draw (braking) must not drop its band at the fully pressed stop.
    Apex6TriggerCustomProfile bow{};
    bow.mode = 0x22;
    bow.customization.startPercent = 60.0;
    bow.customization.clickPercent = 100.0;
    bow.customization.mediumDrive = 24.0;
    bow.customization.clickDrive = 0.0;
    bow.customization.frequency = 85.0;
    const auto bowBand = makeApex6CustomTriggerProfileEffect(bow);
    assert(bowBand.type == Apex6TriggerType::Bow && bowBand.custom.enabled);
    assert(settledPeak(bowBand, 250) > 0);
    assert(settledPeak(bowBand, 255) > 0);
}

void testPresetRanges() {
    using namespace asb::dualsense;
    const auto path = std::filesystem::current_path() / "asb-ranges-test.ini";
    const auto load = [&](const std::string& line) {
        std::ofstream file(path);
        file << "[profile]\ngame=test.exe\nmode=0x21\nmask=128\n"
                "start=0\nclick=100\nmedium=0\nburst=0\neffects=\n" << line << "\n";
        file.close();
        std::string error;
        const auto profiles = loadApex6TriggerProfiles(path.string(), error);
        std::filesystem::remove(path);
        assert(error.empty() && profiles.size() == 1);
        return makeApex6CustomTriggerProfileEffect(profiles.front());
    };
    const auto trains = load("weapon_presets=rifle:4:50:100:100:100;smg:4:130:100:100:220");
    Apex6TriggerRenderState state{};
    for (int p : {0, 49, 50, 80, 100, 101, 105, 129, 130, 220, 221, 130, 125, 80, 48}) {
        const auto samples = renderApex6TriggerEffect(trains, static_cast<std::uint8_t>(p), state);
        assert(state.trainActive == ((p >= 50 && p <= 100) || (p >= 130 && p <= 220)));
        if (!state.trainActive) assert(peak(samples) == 0);
    }
    for (const auto& shot : {load("weapon_presets=sniperrifle:4:60:100:100:110"),
                             load("effects=25:1:100:43")}) {
        state.reset();
        (void)renderApex6TriggerEffect(shot, 0, state);
        (void)renderApex6TriggerEffect(shot, 75, state);
        assert(state.burstsStarted == 1);
        assert(peak(renderApex6TriggerEffect(shot, 145, state)) == 0);
        (void)renderApex6TriggerEffect(shot, 85, state);
        assert(state.burstsStarted == 1);
        (void)renderApex6TriggerEffect(shot, 0, state);
        (void)renderApex6TriggerEffect(shot, 200, state);
        assert(state.burstsStarted == 1);
    }
    const auto bands = load("vibration_segments=10:30:320:85:resistance;40:60:120:130:pulsation;65:90:240:85:bow");
    assert(settledPeak(bands, 30) < settledPeak(bands, 70));
    assert(settledPeak(bands, 95) == 0 && settledPeak(bands, 130) > 0);
    auto mixed = bands;
    mixed.custom.vibrationRhythm.steps = {{0, 40}, {0, 80}};
    assert(settledPeak(mixed, 130) == settledPeak(bands, 130));
    state.reset();
    (void)renderApex6TriggerEffect(bands, 180, state);
    (void)renderApex6TriggerEffect(bands, 229, state);
    assert(state.burstsStarted == 0);
    (void)renderApex6TriggerEffect(bands, 230, state);
    assert(state.burstsStarted == 1);
}

void testVibrationRhythm() {
    using namespace asb::dualsense;
    const auto path = std::filesystem::current_path() / "asb-rhythm-test.ini";
    std::string error;
    const auto load = [&](const std::string& rhythm) {
        std::ofstream file(path);
        file << "[profile]\ngame=test.exe\nside=lt\nmode=0x21\nmask=128\n"
                "start=20\nclick=100\nmedium=100\neffects=\nvibration_rhythm=" << rhythm << "\n";
        file.close();
        error.clear();
        auto result = loadApex6TriggerProfiles(path.string(), error);
        std::filesystem::remove(path);
        return result;
    };
    const auto profiles = load("32:1:0;100:100;0:120;50:150");
    assert(error.empty() && profiles.size() == 1);
    auto effect = makeApex6CustomTriggerProfileEffect(profiles.front());
    Apex6TriggerRenderState state{};
    for (unsigned frame = 0; frame < 24; ++frame) {
        const auto samples = renderApex6TriggerEffect(effect, 255, state, frame * 8);
        const unsigned step = frame % 12 / 4;
        assert(state.amplitude == (step == 0 ? 20.0 : step == 1 ? 0.0 : 10.0));
        if (step == 1 && frame % 4 != 0) assert(peak(samples) == 0);
        if (step == 0 && frame % 4 != 0) assert(peak(samples) >= 17);
    }
    effect.custom.vibrationRhythm.loop = false;
    effect.custom.vibrationRhythm.smooth = true;
    (void)renderApex6TriggerEffect(effect, 255, state);
    (void)renderApex6TriggerEffect(effect, 255, state);
    assert(state.amplitude == 15.0);
    for (int i = 0; i < 20; ++i) (void)renderApex6TriggerEffect(effect, 255, state);
    assert(state.amplitude == 0.0);
    (void)renderApex6TriggerEffect(effect, 5, state);
    (void)renderApex6TriggerEffect(effect, 180, state);
    assert(state.amplitude == 20.0);
    for (const auto* invalid : {"0:1:0;100:90;50:85", "32:1:0;101:90;50:85",
                               "32:1:0;50:85", "32:1:0;50:0;50:85"}) {
        load(invalid);
        assert(!error.empty());
    }
}

void testNormalizedVibrationPower() {
    using namespace asb::dualsense;
    const auto path = std::filesystem::current_path() / "asb-apex6-power.ini";
    const auto load = [&](const char* power, const char* extra = "", const char* mode = "0x21") {
        {
            std::ofstream file(path);
            file << "[profile]\ngame=test.exe\nside=rt\nmode=" << mode
                 << "\nmask=128\npacked=0\nstart=0\nclick=100\nfrequency=100\neffects=\nmedium="
                 << power << '\n' << extra;
        }
        std::string error;
        const auto profiles = loadApex6TriggerProfiles(path.string(), error);
        std::filesystem::remove(path);
        assert(error.empty() && profiles.size() == 1);
        return makeApex6CustomTriggerProfileEffect(profiles[0]);
    };
    const auto amplitude = [](const auto& effect, std::uint8_t position) {
        Apex6TriggerRenderState state{};
        (void)renderApex6TriggerEffect(effect, position, state);
        return state.amplitude;
    };
    const auto limited = [&](const char* power, unsigned percent) {
        Apex6TriggerRenderState state{};
        return renderApex6TriggerEffect(load(power), 125, state, std::nullopt, apex6TriggerPeakLimit(percent));
    };
    assert(limited("40%", 50) == limited("40%", 100));
    assert(limited("90%", 50) == limited("50%", 100));
    assert(limited("100%", 0) == limited("0%", 100));
    assert(limited("100", 50) == limited("100", 100));
    assert(amplitude(load("100"), 125) == 20.0);
    assert(amplitude(load("400"), 125) == 80.0);
    assert(amplitude(load("165", "vibration_boost=200\n"), 125) == 66.0);
    assert(amplitude(load("0%"), 125) == 0.0);
    assert(amplitude(load("100%"), 125) == kApex6TriggerNativeMaximumDrive);
    assert(amplitude(load("50%", "vibration_boost=200\n"), 125) == 48.0);
    const auto bands = load("100%", "vibration_boost=200\n"
        "vibration_segments=0:25:165:85;25:50:0%:85;50:75:50%:85:down;75:100:100%:85\n");
    assert(amplitude(bands, 30) == 66.0);
    assert(amplitude(bands, 90) == 0.0);
    assert(amplitude(bands, 150) == 48.0);
    assert(amplitude(bands, 250) == 96.0);
    assert(amplitude(load("100%", "vibration_rhythm=64:1:0;25:60;100:80\n"), 125) == 24.0);
    assert(amplitude(load("100%", "", "0x26"), 125) == 96.0);
    assert(amplitude(load("0%", "", "0x26"), 125) == 0.0);
    assert(load("100%", "", "0x22").custom.mediumDrive == 96.0);
}

void testIndependentZoneRhythms() {
    using namespace asb::dualsense;
    const auto path = std::filesystem::current_path() / "asb-apex6-zone-rhythms.ini";
    {
        std::ofstream file(path);
        file << "[profile]\ngame=test.exe\nside=rt\nmode=0x21\nmask=128\npacked=0\neffects=\n"
                "vibration_segments=10:40:100:85@24:0:0|100:80|0:90;"
                "40:75:100:85:down@40:1:0|0:60|100:70;75:100:100:85\n";
    }
    std::string error;
    const auto profiles = loadApex6TriggerProfiles(path.string(), error);
    std::filesystem::remove(path);
    assert(error.empty() && profiles.size() == 1);
    const auto effect = makeApex6CustomTriggerProfileEffect(profiles[0]);
    const auto& bands = effect.custom.vibrationBands;
    assert(bands.size() == 3 && !bands[0].rhythm.loop && bands[1].pressOnly);
    assert(bands[1].rhythm.steps[1].frequency == 70 && bands[2].rhythm.steps.empty());
    Apex6TriggerRenderState state{};
    const auto move = [&](std::uint8_t pos) { (void)renderApex6TriggerEffect(effect, pos, state); };
    move(0);
    move(55);
    assert(state.amplitude > 0);
    for (int i = 0; i < 9; ++i) move(55);
    assert(state.amplitude == 0);
    move(130);
    assert(state.amplitude == 0 && state.vibrationElapsed == 8);
    for (int i = 0; i < 5; ++i) move(130);
    assert(state.amplitude > 0);
    move(250);
    assert(state.amplitude > 0 && state.vibrationElapsed == 0);
    move(130);
    assert(state.amplitude == 0);
    move(55);
    assert(state.amplitude > 0 && state.vibrationElapsed == 8);
}

void testPressOnlyAndGlobalTriggerMapping() {
    using namespace asb::dualsense;
    const auto path = std::filesystem::current_path() / "asb-apex6-press-only.ini";
    {
        std::ofstream file(path);
        file << "[profile]\ngame=test.exe\nside=rt\nmode=0x21\nmask=128\npacked=0\n"
                "global=1\neffect_id=21 80 00 00 00 00 00 00 00 00 00\n"
                "vibration_segments=20:60:100:100:down;65:80:100:90:pulsation\n"
                "weapon_presets=lmg:4:80:100:100:150:down\n"
                "effects=40:snap:100:60:down\n";
    }
    std::string error;
    auto profiles = loadApex6TriggerProfiles(path.string(), error);
    std::filesystem::remove(path);
    assert(error.empty() && profiles.size() == 1);
    auto& p = profiles.front();
    assert(p.globalEffect && p.customization.vibrationBands[0].pressOnly);
    assert(!p.customization.vibrationBands[1].pressOnly);
    assert(p.customization.effects[0].pressOnly && p.customization.weaponPresets[0].pressOnly);
    Apex6TriggerEffect effect{};
    std::array<std::uint8_t, 11> command{0x21, 0x80};
    const auto match = [&](asb::TriggerSide side) {
        return applyApex6TriggerCustomProfiles(side, command, effect, profiles);
    };
    assert(!match(asb::TriggerSide::Left));
    assert(match(asb::TriggerSide::Right));
    p.matchAnyFeedback = true;
    assert(match(asb::TriggerSide::Left));
    command[9] = 85;
    assert(!match(asb::TriggerSide::Right));
    command[9] = 0;
    auto local = p;
    local.globalEffect.reset();
    local.customization.vibrationBands.clear();
    profiles.push_back(local);
    assert(match(asb::TriggerSide::Right) && effect.custom.vibrationBands.empty());
    profiles.pop_back();
    assert(match(asb::TriggerSide::Right));

    Apex6TriggerRenderState state{};
    const auto move = [&](std::uint8_t pos) { (void)renderApex6TriggerEffect(effect, pos, state); };
    move(0);
    move(70);
    assert(state.amplitude > 0);
    move(120);
    assert(state.trainActive && state.burstsStarted == 1);
    move(119);
    assert(state.trainActive && !state.returning);
    move(255);
    move(185);
    assert(state.amplitude > 0); // unmarked layer on the way back
    state.retarget();
    move(120);
    assert(!state.trainActive && state.amplitude == 0);
    move(50);
    move(120);
    assert(!state.trainActive && state.burstsStarted == 1);
    move(0);
    move(120);
    assert(state.trainActive && state.burstsStarted == 2);
    move(151);
    move(150);
    assert(!state.trainActive);

    // Direct full strokes without intermediate frames must rearm impact layers.
    for (bool bow : {false, true}) {
        state.reset();
        auto& custom = effect.custom;
        custom.effects.clear();
        custom.vibrationBands.resize(1);
        auto& band = custom.vibrationBands.front();
        band.endPercent = 100;
        if (bow) {
            band.curve = Apex6VibrationBand::Curve::Bow;
            custom.weaponPresets.clear();
        } else {
            auto& weapon = custom.weaponPresets.front();
            weapon.preset = static_cast<std::uint8_t>(Apex6WeaponPreset::Pistol);
            weapon.end = 255;
        }
        move(0);
        move(255);
        assert(state.burstsStarted == 1);
        move(20);
        move(255);
        assert(state.burstsStarted == 1);
        move(0);
        move(255);
        assert(state.burstsStarted == 2);
    }
}

void testCustomTriggerMultipleVibrationBands() {
    using namespace asb::dualsense;
    const auto path = std::filesystem::current_path() /
                      "asb-apex6-multiband-test.ini";
    {
        std::ofstream file(path, std::ios::out | std::ios::trunc);
        file << "[profile]\n"
                "game=vodka.exe\n"
                "name=Two bands\n"
                "side=rt\n"
                "mode=0x21\n"
                "match=exact\n"
                "mask=128\n"
                "packed=0\n"
                "start=30\n"
                "click=60\n"
                "medium=100\n"
                "frequency=100\n"
                "vibration_segments=30:60:100:100;60:100:180:130\n"
                "burst=0\n"
                "effects=\n";
    }
    std::string error;
    const auto loaded = loadApex6TriggerProfiles(path.string(), error);
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    assert(error.empty() && loaded.size() == 1);
    const auto& profile = loaded.front();
    assert(profile.customization.vibrationBands.size() == 2);
    assert(profile.customization.vibrationBands[0].startPercent == 30.0 &&
           profile.customization.vibrationBands[0].endPercent == 60.0 &&
           profile.customization.vibrationBands[0].mediumDrive == 10.0 &&
           profile.customization.vibrationBands[0].frequency == 100.0);
    assert(profile.customization.vibrationBands[1].startPercent == 60.0 &&
           profile.customization.vibrationBands[1].endPercent == 100.0 &&
           profile.customization.vibrationBands[1].mediumDrive == 18.0 &&
           profile.customization.vibrationBands[1].frequency == 130.0);
    const auto effect = makeApex6CustomTriggerProfileEffect(profile);
    assert(effect.type == Apex6TriggerType::Feedback && effect.custom.enabled);
    assert(effect.custom.vibrationBands.size() == 2);
    assert(settledPeak(effect, 20) == 0);
    // Band 1: 30-60%, medium 100% -> 10 raw, doubled Feedback baseline -> ~20.
    const int first = settledPeak(effect, 100);
    assert(first >= 17 && first <= 21);
    // Band 2: 60-100%, medium 180% -> 18 raw -> ~36 (different vibration).
    const int second = settledPeak(effect, 200);
    assert(second >= 32 && second <= 37);
    assert(second > first + 10);
    assert(settledPeak(effect, 150) >= 17 && settledPeak(effect, 150) <= 21);
    assert(settledPeak(effect, 153) >= 32 && settledPeak(effect, 153) <= 37);
    assert(settledPeak(effect, 255) >= 32 && settledPeak(effect, 255) <= 37);

    // Up to 16 sections are supported; each keeps its own strength/frequency.
    const auto sixteenPath = std::filesystem::current_path() /
                             "asb-apex6-multiband16-test.ini";
    std::string sixteenSegments;
    for (unsigned index = 0; index < 16; ++index) {
        if (!sixteenSegments.empty()) sixteenSegments += ";";
        sixteenSegments += std::to_string(index * 100 / 16) + ":" +
                           std::to_string((index + 1) * 100 / 16) + ":" +
                           std::to_string(50 + index * 5) + ":" +
                           std::to_string(90 + index);
    }
    {
        std::ofstream file(sixteenPath, std::ios::out | std::ios::trunc);
        file << "[profile]\ngame=vodka.exe\nname=Sixteen\nside=rt\nmode=0x21\n"
                "match=exact\nmask=128\npacked=0\nstart=0\nclick=6\n"
                "medium=50\nfrequency=90\nburst=0\neffects=\n"
                "vibration_segments=" << sixteenSegments << "\n";
    }
    error.clear();
    const auto sixteen = loadApex6TriggerProfiles(sixteenPath.string(), error);
    assert(error.empty() && sixteen.size() == 1);
    assert(sixteen.front().customization.vibrationBands.size() == 16);
    const auto many = makeApex6CustomTriggerProfileEffect(sixteen.front());
    // Position 3 is below the continuous release gate; section 2 (6-12%,
    // medium 55% -> 11 after the doubled Feedback baseline) is audible at 10.
    assert(settledPeak(many, 3) == 0);
    assert(settledPeak(many, 10) >= 9 && settledPeak(many, 10) <= 12);
    // Raw position 50 is ~20% -> section 4 (18-25%, medium 65% -> 13).
    assert(settledPeak(many, 50) >= 11 && settledPeak(many, 50) <= 15);
    // Raw 135 is ~53% -> section 9 (50-56%, medium 90% -> 18).
    assert(settledPeak(many, 135) >= 15 && settledPeak(many, 135) <= 20);
    assert(settledPeak(many, 255) >= 22 && settledPeak(many, 255) <= 27);

    // The 17th section is rejected cleanly.
    {
        std::ofstream file(sixteenPath, std::ios::out | std::ios::trunc);
        file << "[profile]\ngame=vodka.exe\nname=Seventeen\nside=rt\nmode=0x21\n"
                "match=exact\nmask=128\npacked=0\nstart=0\nclick=5\n"
                "medium=50\nfrequency=90\nburst=0\neffects=\n"
                "vibration_segments=" << sixteenSegments << ";0:4:50:90\n";
    }
    error.clear();
    const auto rejected = loadApex6TriggerProfiles(sixteenPath.string(), error);
    assert(rejected.empty());
    assert(error.find("maximum 16") != std::string::npos);

    // Native-matched vibration level 4 needs medium 400% (raw drive 40, doubled
    // Feedback baseline -> 80, equal to the native 130 Hz amplitude 10*8).
    {
        std::ofstream file(sixteenPath, std::ios::out | std::ios::trunc);
        file << "[profile]\ngame=vodka.exe\nname=Level4\nside=rt\nmode=0x21\n"
                "match=exact\nmask=128\npacked=0\nstart=10\nclick=100\n"
                "medium=100\nfrequency=130\nburst=0\neffects=\n"
                "vibration_segments=10:100:400:130\n";
    }
    error.clear();
    const auto high = loadApex6TriggerProfiles(sixteenPath.string(), error);
    assert(error.empty() && high.size() == 1);
    assert(high.front().customization.vibrationBands.size() == 1);
    assert(high.front().customization.vibrationBands[0].mediumDrive == 40.0);
    const auto highEffect = makeApex6CustomTriggerProfileEffect(high.front());
    assert(highEffect.custom.vibrationBands[0].mediumDrive == 80.0);
    assert(settledPeak(highEffect, 180) >= 72);

    // Explicitly empty vibration_segments= means "no band" (the editor allows
    // deleting the last section); legacy medium/start/click must not revive it.
    {
        std::ofstream file(sixteenPath, std::ios::out | std::ios::trunc);
        file << "[profile]\ngame=vodka.exe\nname=NoBands\nside=rt\nmode=0x21\n"
                "match=exact\nmask=128\npacked=0\nstart=10\nclick=100\n"
                "medium=100\nfrequency=85\nburst=0\neffects=\n"
                "vibration_segments=\n";
    }
    error.clear();
    const auto emptyBands = loadApex6TriggerProfiles(sixteenPath.string(), error);
    assert(error.empty() && emptyBands.size() == 1);
    assert(emptyBands.front().customization.vibrationBands.empty());
    assert(emptyBands.front().customization.vibrationBandsSpecified);
    const auto emptyEffect = makeApex6CustomTriggerProfileEffect(emptyBands.front());
    Player emptyPlayer{emptyEffect};
    for (int position = 0; position <= 255; ++position) {
        const auto frame = emptyPlayer.next(position);
        for (auto sample : frame) assert(sample == 0);
    }
    std::filesystem::remove(sixteenPath, ignored);
}

void testCustomTriggerNativeWeaponPresetIsOneToOne() {
    using namespace asb::dualsense;
    struct Case { const char* name; Apex6WeaponPreset preset; unsigned level; unsigned start; };
    const Case cases[] = {
        {"machinegun", Apex6WeaponPreset::MachineGun, 2, 80},
        {"rifle", Apex6WeaponPreset::Rifle, 3, 80},
        {"smg", Apex6WeaponPreset::SubmachineGun, 2, 80},
        {"lmg", Apex6WeaponPreset::LightMachineGun, 4, 80},
        {"pistol", Apex6WeaponPreset::Pistol, 2, 50},
        {"shotgun", Apex6WeaponPreset::Shotgun, 4, 50},
        {"sniperrifle", Apex6WeaponPreset::SniperRifle, 2, 178},
        {"sword", Apex6WeaponPreset::Sword, 3, 70},
        {"blade", Apex6WeaponPreset::Blade, 4, 80},
        {"dagger", Apex6WeaponPreset::Dagger, 2, 50},
        {"axe", Apex6WeaponPreset::Axe, 4, 80},
        {"club", Apex6WeaponPreset::Club, 2, 80},
    };
    std::vector<int> positions;
    for (int position = 0; position <= 255; ++position) positions.push_back(position);
    for (int frame = 0; frame < 90; ++frame) positions.push_back(255);
    for (int position = 255; position >= 0; --position) positions.push_back(position);
    for (int frame = 0; frame < 20; ++frame) positions.push_back(0);
    for (int position = 0; position <= 255; ++position) positions.push_back(position);

    const auto path = std::filesystem::current_path() /
                      "asb-apex6-native-weapon-preset-test.ini";
    for (const auto& item : cases) {
        {
            std::ofstream file(path, std::ios::out | std::ios::trunc);
            file << "[profile]\ngame=vodka.exe\nname=Native preset\nside=rt\n"
                    "mode=0x21\nmatch=exact\nmask=128\npacked=0\nstart=0\n"
                    "click=100\nmedium=0\nfrequency=85\nburst=0\neffects=\n"
                    "weapon_presets=" << item.name << ":" << item.level << ":"
                 << item.start << "\n";
        }
        std::string error;
        const auto loaded = loadApex6TriggerProfiles(path.string(), error);
        assert(error.empty() && loaded.size() == 1);
        assert(loaded.front().customization.weaponPresets.size() == 1);
        const auto custom = makeApex6CustomTriggerProfileEffect(loaded.front());
        const auto native = makeApex6WeaponPreset(
            item.preset, item.level, static_cast<std::uint8_t>(item.start));
        Player customPlayer{custom};
        Player nativePlayer{native};
        for (std::size_t frame = 0; frame < positions.size(); ++frame) {
            const auto customFrame = customPlayer.next(positions[frame]);
            const auto nativeFrame = nativePlayer.next(positions[frame]);
            if (customFrame != nativeFrame) {
                std::fprintf(stderr,
                    "native preset mismatch %s frame=%zu pos=%d\n",
                    item.name, frame, positions[frame]);
                assert(customFrame == nativeFrame);
            }
        }
    }
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
}

void testCustomTriggerNativeWeaponPresetStrengthFrequency() {
    using namespace asb::dualsense;
    struct Case {
        const char* name; Apex6WeaponPreset preset; unsigned start;
        unsigned strength; unsigned period; unsigned expectedStrength; unsigned expectedPeriod;
    };
    const Case cases[] = {
        {"machinegun", Apex6WeaponPreset::MachineGun, 80, 70, 150, 105, 141},
        {"rifle", Apex6WeaponPreset::Rifle, 80, 50, 125, 75, 105},
        {"smg", Apex6WeaponPreset::SubmachineGun, 80, 120, 150, 180, 90},
        {"lmg", Apex6WeaponPreset::LightMachineGun, 80, 85, 100, 128, 94},
        {"lmg", Apex6WeaponPreset::LightMachineGun, 80, 50, 125, 75, 118},
        {"lmg", Apex6WeaponPreset::LightMachineGun, 80, 50, 150, 75, 141},
        {"shotgun", Apex6WeaponPreset::Shotgun, 50, 120, 100, 0, 100},
    };
    std::vector<int> positions;
    for (int position = 0; position <= 255; ++position) positions.push_back(position);
    for (int frame = 0; frame < 100; ++frame) positions.push_back(255);
    for (int position = 255; position >= 0; --position) positions.push_back(position);
    const auto path = std::filesystem::current_path() /
                      "asb-apex6-native-preset-override-test.ini";
    for (const auto& item : cases) {
        {
            std::ofstream file(path, std::ios::out | std::ios::trunc);
            file << "[profile]\ngame=vodka.exe\nname=Override\nside=rt\n"
                    "mode=0x21\nmatch=exact\nmask=128\npacked=0\nstart=0\n"
                    "click=100\nmedium=0\nfrequency=85\nburst=0\neffects=\n"
                    "weapon_presets=" << item.name << ":4:" << item.start << ":"
                 << item.strength << ":" << item.period << "\n";
        }
        std::string error;
        const auto loaded = loadApex6TriggerProfiles(path.string(), error);
        assert(error.empty() && loaded.size() == 1);
        const auto custom = makeApex6CustomTriggerProfileEffect(loaded.front());
        auto expected = makeApex6WeaponPreset(
            item.preset, 4, static_cast<std::uint8_t>(item.start));
        if (expected.type == Apex6TriggerType::Rhythm) {
            expected.rhythm.drive = static_cast<std::uint8_t>(item.expectedStrength);
            expected.rhythm.periodSamples = static_cast<std::uint16_t>(item.expectedPeriod);
        } else {
            const unsigned drive = item.expectedStrength != 0 ? item.expectedStrength
                : static_cast<unsigned>(std::lround(expected.impactDrive * item.strength / 100.0));
            expected.impactDrive = static_cast<std::uint8_t>(drive);
        }
        Player customPlayer{custom};
        Player expectedPlayer{expected};
        for (std::size_t frame = 0; frame < positions.size(); ++frame) {
            const auto lhs = customPlayer.next(positions[frame]);
            const auto rhs = expectedPlayer.next(positions[frame]);
            if (lhs != rhs) {
                std::fprintf(stderr, "override mismatch %s frame=%zu pos=%d\n",
                             item.name, frame, positions[frame]);
                assert(lhs == rhs);
            }
        }
    }
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
}

void testCustomTriggerMultiEffectProfile() {
    using namespace asb::dualsense;
    const auto path = std::filesystem::current_path() /
                      "asb-apex6-trigger-effects-test.ini";
    {
        std::ofstream file(path, std::ios::out | std::ios::trunc);
        file << "[profile]\n"
                "game=vodka.exe\n"
                "name=Brake\n"
                "effect_id=21 80 00 00 00 00 00 00 00 00 00\n"
                "side=any\n"
                "mode=0x21\n"
                "match=any\n"
                "mask=0\n"
                "packed=0\n"
                "start=20\n"
                "click=90\n"
                "medium=100\n"
                "frequency=85\n"
                "effects=40:button:100;70:thock:50\n";
    }
    std::string error;
    auto profiles = loadApex6TriggerProfiles(path.string(), error);
    assert(error.empty());
    assert(profiles.size() == 1);
    const auto& profile = profiles.front();
    assert(profile.game == "vodka.exe");
    assert(profile.name == "Brake");
    assert(profile.matchAnyFeedback);
    assert(profile.customization.effectsSpecified);
    assert(profile.customization.effects.size() == 2);
    assert(profile.customization.effects[0].positionPercent == 40.0);
    assert(profile.customization.effects[0].shape == 0);
    assert(profile.customization.effects[0].drive == 127.0);
    assert(profile.customization.effects[1].positionPercent == 70.0);
    assert(profile.customization.effects[1].shape == 5);
    assert(profile.customization.effects[1].drive > 60.0 &&
           profile.customization.effects[1].drive < 67.0);

    // A match=any profile replaces Feedback on either trigger, regardless of
    // the game's original mask and packed strengths.
    std::array<unsigned, 10> leftStrengths{};
    leftStrengths[7] = 2;
    leftStrengths[8] = 1;
    const auto leftBytes = zoneBytes(0x21, (1U << 7) | (1U << 8), leftStrengths);
    Apex6TriggerEffect left{};
    left.type = Apex6TriggerType::Feedback;
    assert(applyApex6TriggerCustomProfiles(asb::TriggerSide::Left, leftBytes, left,
                                           profiles));
    assert(left.custom.enabled && left.custom.effects.size() == 2);
    Apex6TriggerEffect right{};
    right.type = Apex6TriggerType::Feedback;
    assert(applyApex6TriggerCustomProfiles(asb::TriggerSide::Right, leftBytes, right,
                                           profiles));
    assert(right.custom.enabled);

    const auto custom = makeApex6CustomFeedbackEffect(profile.customization);
    assert(settledPeak(custom, 100) >= 8 && settledPeak(custom, 100) <= 12);
    assert(settledPeak(custom, 230) == 0);
    assert(settledPeak(custom, 255) == 0);

    // Two separately placed bursts: 40% and 70%, with the second at half drive.
    Player player{custom};
    for (int position = 0; position < 102; ++position) (void)player.next(position);
    assert(player.state.burstsStarted == 0);
    int firstPeak = 0;
    for (unsigned frame = 0; frame < 8; ++frame) {
        firstPeak = (std::max)(firstPeak, peak(player.next(102)));
    }
    assert(player.state.burstsStarted == 1);
    assert(firstPeak >= 80);
    for (int position = 103; position < 179; ++position) (void)player.next(position);
    int secondPeak = 0;
    for (unsigned frame = 0; frame < 8; ++frame) {
        secondPeak = (std::max)(secondPeak, peak(player.next(179)));
    }
    assert(player.state.burstsStarted == 2);
    assert(secondPeak >= 25 && secondPeak < firstPeak);
    // The old single-click threshold (90%) must not add a third burst.
    for (int position = 180; position <= 255; ++position) (void)player.next(position);
    assert(player.state.burstsStarted == 2);
    // Releasing below the band re-arms both effects.
    for (int position = 255; position >= 0; --position) (void)player.next(position);
    (void)player.next(102);
    assert(player.state.burstsStarted == 3);
    for (int position = 103; position < 179; ++position) (void)player.next(position);
    (void)player.next(179);
    assert(player.state.burstsStarted == 4);

    // An explicit empty effects list keeps the vibration band but removes every
    // effect, even when legacy burst/shape fields are present.
    {
        std::ofstream file(path, std::ios::out | std::ios::trunc);
        file << "[profile]\n"
                "side=any\n"
                "mode=0x21\n"
                "match=any\n"
                "mask=0\n"
                "packed=0\n"
                "start=20\n"
                "click=90\n"
                "medium=100\n"
                "burst=100\n"
                "shape=button\n"
                "frequency=85\n"
                "effects=\n";
    }
    error.clear();
    const auto noEffects = loadApex6TriggerProfiles(path.string(), error);
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    assert(error.empty());
    assert(noEffects.size() == 1);
    assert(noEffects.front().customization.effectsSpecified);
    assert(noEffects.front().customization.effects.empty());
    const auto bandOnly = makeApex6CustomFeedbackEffect(
        noEffects.front().customization);
    assert(settledPeak(bandOnly, 100) >= 8 && settledPeak(bandOnly, 100) <= 12);
    Player quiet{bandOnly};
    for (int position = 0; position <= 255; ++position) (void)quiet.next(position);
    assert(quiet.state.burstsStarted == 0);

    // restore=native returns both triggers to the game's own Feedback effect:
    // no kickdown band and no synthetic click.
    {
        std::ofstream file(path, std::ios::out | std::ios::trunc);
        file << "[profile]\n"
                "side=any\n"
                "mode=0x21\n"
                "match=any\n"
                "restore=native\n";
    }
    error.clear();
    const auto restored = loadApex6TriggerProfiles(path.string(), error);
    std::filesystem::remove(path, ignored);
    assert(error.empty());
    assert(restored.size() == 1);
    assert(restored.front().customization.restoreNative);
    assert(restored.front().matchAnyFeedback);
    std::array<unsigned, 10> gasStrengths{};
    gasStrengths[7] = 1;
    auto gasEffect = decodeNative(zoneBytes(0x21, 1U << 7, gasStrengths));
    std::vector<Apex6TriggerCustomProfile> restoreProfiles{restored.front()};
    assert(applyApex6TriggerCustomProfiles(asb::TriggerSide::Right,
                                           zoneBytes(0x21, 1U << 7, gasStrengths),
                                           gasEffect, restoreProfiles));
    assert(gasEffect.restoreNativeFeedback);
    assert(!gasEffect.custom.enabled);
    Player nativePlayer{gasEffect};
    for (int position = 0; position <= 100; ++position) (void)nativePlayer.next(position);
    for (int position = 101; position <= 255; ++position) (void)nativePlayer.next(position);
    assert(nativePlayer.state.burstsStarted == 0);
    assert(settledPeak(gasEffect, 100) == 0);
    assert(settledPeak(gasEffect, 190) > 0 && settledPeak(gasEffect, 190) <= 16);
    assert(settledPeak(gasEffect, 230) == 0);

    // The preset catalogue has distinct characters.
    assert(apex6KickdownClickShapeForId(4).frequency == 235.0);
    assert(apex6KickdownClickShapeForId(5).frequency == 66.0);
    assert(apex6KickdownClickShapeForId(6).segmentCount == 2);
    assert(apex6KickdownClickShapeForId(7).frequency == 290.0);
    assert(apex6KickdownClickShapeForId(8).frequency == 104.0);
    assert(apex6KickdownClickShapeForId(9).frequency == 72.0);
    assert(apex6KickdownClickShapeForId(10).segmentCount == 2);
    assert(apex6KickdownClickShapeForId(11).frequency == 132.0);
}

void testDiagnosticEffectsDecodeAsNativeEffects() {
    using namespace asb::dualsense;
    for (unsigned level = 1; level <= 4; ++level) {
        const auto strength = static_cast<std::uint8_t>(level * 2);
        const auto resistance = decodeNative(
            makeApex6TestTriggerEffect(Apex6TestEffect::Resistance, level));
        assert(resistance.type == Apex6TriggerType::Feedback);
        assert(resistance.startZone == 1 && resistance.endZone == 9);
        assert(resistance.zoneStrengths[0] == 0 && resistance.zoneStrengths[1] == 1);
        assert(resistance.zoneStrengths[9] == strength);
        for (unsigned zone = 2; zone < 10; ++zone) {
            assert(resistance.zoneStrengths[zone] >= resistance.zoneStrengths[zone - 1]);
        }
        const auto weapon = decodeNative(makeApex6TestTriggerEffect(Apex6TestEffect::Weapon, level));
        assert(weapon.type == Apex6TriggerType::Weapon);
        assert(weapon.startZone == 2 && weapon.endZone == 6 && weapon.strength == strength);
        const auto vibration = decodeNative(
            makeApex6TestTriggerEffect(Apex6TestEffect::Vibration, level));
        assert(vibration.type == Apex6TriggerType::Vibration && vibration.frequency == 130);
        assert(vibration.zoneStrengths[0] == 0);
        for (unsigned zone = 1; zone < 10; ++zone) assert(vibration.zoneStrengths[zone] == strength);
        const auto bow = decodeNative(makeApex6TestTriggerEffect(Apex6TestEffect::Bow, level));
        assert(bow.type == Apex6TriggerType::Bow);
        assert(bow.startZone == 1 && bow.endZone == 7 && bow.strength == strength);
        assert(bow.snapStrength == (std::min)(8, strength + 3));
    }
    const auto off = decodeNative(makeApex6TestTriggerEffect(Apex6TestEffect::Off, 2));
    assert(off.type == Apex6TriggerType::Off);

    const std::array<std::pair<Apex6TestEffect, Apex6TriggerType>, 4> kinds{{
        {Apex6TestEffect::Resistance, Apex6TriggerType::Feedback},
        {Apex6TestEffect::Weapon, Apex6TriggerType::Weapon},
        {Apex6TestEffect::Vibration, Apex6TriggerType::Vibration},
        {Apex6TestEffect::Bow, Apex6TriggerType::Bow},
    }};
    for (const auto& [kind, type] : kinds) {
        for (unsigned start = 0; start <= 255; ++start) {
            for (unsigned force = 0; force <= 255; force += 5) {
                Apex6TriggerDecodeError error{};
                const auto decoded = decodeApex6TriggerEffect(
                    asb::TriggerSide::Left,
                    makeApex6TestTriggerEffect(kind, 2, static_cast<std::uint8_t>(start),
                                               static_cast<std::uint8_t>(force)),
                    0, &error);
                assert(decoded && decoded->type == type);
                assert(error == Apex6TriggerDecodeError::None);
            }
        }
        assert(makeApex6TestTriggerEffect(kind, 0) == makeApex6TestTriggerEffect(kind, 1));
        assert(makeApex6TestTriggerEffect(kind, 99) == makeApex6TestTriggerEffect(kind, 4));
    }
}

void testDiagnosticSweepPosition() {
    using namespace asb::dualsense;
    assert(apex6TestSweepPosition(0) == 0);
    int previous = 0;
    for (std::uint64_t time = 0; time < kApex6TestSweepRiseMilliseconds; ++time) {
        const int position = apex6TestSweepPosition(time);
        assert(position >= previous);
        previous = position;
    }
    assert(previous >= 254);
    for (std::uint64_t time = kApex6TestSweepRiseMilliseconds;
         time < kApex6TestSweepRiseMilliseconds + kApex6TestSweepHoldMilliseconds; ++time) {
        assert(apex6TestSweepPosition(time) == 255);
    }
    previous = 255;
    const auto fallStart = kApex6TestSweepRiseMilliseconds + kApex6TestSweepHoldMilliseconds;
    for (std::uint64_t time = fallStart; time < fallStart + kApex6TestSweepFallMilliseconds; ++time) {
        const int position = apex6TestSweepPosition(time);
        assert(position <= previous);
        previous = position;
    }
    assert(previous <= 1);
    for (std::uint64_t time = fallStart + kApex6TestSweepFallMilliseconds;
         time < kApex6TestSweepPeriodMilliseconds; ++time) {
        assert(apex6TestSweepPosition(time) == 0);
    }
    for (std::uint64_t time = 0; time < 3 * kApex6TestSweepPeriodMilliseconds; time += 7) {
        assert(apex6TestSweepPosition(time) ==
               apex6TestSweepPosition(time + kApex6TestSweepPeriodMilliseconds));
    }
}

class FakeApex6Transport final : public asb::platform::HidTransport {
public:
    FakeApex6Transport() {
        info_.vendorId = asb::flydigi::apex6::kVendorId;
        info_.productId = asb::flydigi::apex6::kProductId;
        info_.usagePage = asb::flydigi::apex6::kUsagePage;
        info_.inputReportLength = 33;
        info_.outputReportLength = 33;
    }

    bool isOpen() const noexcept override { return true; }
    const asb::HidDeviceInfo& info() const noexcept override { return info_; }

    bool writeOutputReport(std::span<const std::uint8_t> report,
                           std::string& error) override {
        if (disconnected.load()) {
            error = "simulated receiver power loss";
            return false;
        }
        writes.emplace_back(report.begin(), report.end());
        if (report.size() == 33 &&
            report[3] == asb::flydigi::apex6::kCmdGetInfo) {
            std::vector<std::uint8_t> reply(33, 0);
            reply[1] = asb::flydigi::apex6::kMagic0;
            reply[2] = asb::flydigi::apex6::kMagic1;
            reply[3] = asb::flydigi::apex6::kCmdGetInfo;
            reply[4] = 1;
            reply[6] = asb::flydigi::apex6::kDeviceType;
            reply[30] = 0x9F;
            reply[32] = asb::flydigi::apex6::checksum(
                std::span<const std::uint8_t>(reply).subspan(1));
            replies.push_back(std::move(reply));
        }
        return true;
    }

    asb::platform::HidReadStatus readInputReport(
        std::span<std::uint8_t> report,
        std::chrono::milliseconds,
        std::size_t& bytesRead,
        std::string&) override {
        bytesRead = 0;
        if (replies.empty()) return asb::platform::HidReadStatus::Timeout;
        const auto reply = std::move(replies.front());
        replies.pop_front();
        std::copy(reply.begin(), reply.end(), report.begin());
        bytesRead = reply.size();
        return asb::platform::HidReadStatus::Data;
    }

    asb::HidDeviceInfo info_{};
    std::deque<std::vector<std::uint8_t>> replies;
    std::atomic<bool> disconnected{false};
    std::vector<std::vector<std::uint8_t>> writes;
};

} // namespace

void testTriggerDiagnostics() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    Apex6HapticBridge bridge(device, {}, true);
    bridge.updateTriggerPositions(200, 200);
    DualSenseFeedback feedback{};
    feedback.enableBits1 = 0x08;
    feedback.leftTriggerEffect = {0x26, 0xFF, 0x03, 0, 0, 0, 0, 0, 0, 90, 0};
    bridge.handle(feedback);
    feedback.leftTriggerEffect[2] = 0x80;
    bridge.handle(feedback);
    bridge.handle(feedback);
    feedback.leftTriggerEffect[0] = 0x7F;
    bridge.handle(feedback);
    auto stats = bridge.stats();
    assert(stats.triggerUnsupported == 3 && stats.triggerMalformed == 2);
    assert(stats.triggerRejectedStops == 1 && stats.triggerStops == 0);
    assert(stats.triggerTraceCount == 3);
    assert(stats.lastActiveLeft && stats.lastActiveLeft->bytes[9] == 90);
    assert(stats.lastRejectedLeft && stats.lastRejectedLeft->bytes[0] == 0x7F);
    assert(stats.triggerTrace[1].status == Apex6TriggerTraceStatus::Malformed);
    assert(stats.triggerTrace[1].position == 200);

    feedback.leftTriggerEffect = {0x26, 0xFF, 0x03, 0, 0, 0, 0, 0, 0, 1, 0};
    for (unsigned frequency = 1; frequency <= 70; ++frequency) {
        feedback.leftTriggerEffect[9] = static_cast<std::uint8_t>(frequency);
        bridge.handle(feedback);
    }
    feedback.leftTriggerEffect = {0x26};
    bridge.handle(feedback);
    stats = bridge.stats();
    assert(stats.triggerTraceCount == 64 && stats.triggerTraceOverwritten == 10);
    assert(stats.triggerTrace[63].status == Apex6TriggerTraceStatus::Off);
    assert(stats.lastActiveLeft->bytes[9] == 70);
    assert(stats.lastRejectedLeft->bytes[0] == 0x7F);
    assert(stats.triggerUnsupported == 3 && stats.triggerStops == 1);

    DualSenseFeedback audio{};
    audio.kind = FeedbackKind::AudioHapticWaveform;
    audio.audioSequence = 1;
    audio.leftHapticSamples.fill(4000);
    audio.rightHapticSamples.fill(-8000);
    bridge.handle(audio);
    audio.audioSequence = 2;
    audio.leftHapticSamples.fill(0);
    audio.rightHapticSamples.fill(0);
    bridge.handle(audio);
    stats = bridge.stats();
    assert(stats.waveformSilentBlocks == 1);
    assert(stats.waveformLeftActiveRms == 4000.0);
    assert(stats.waveformRightActiveRms == 8000.0);
    assert(stats.waveformLeftThresholded == 0 && stats.waveformRightThresholded == 0);
    assert(stats.rawAudioMeasuredBlocks == 0 && stats.rawAudioFrames == 0);
    audio.audioSequence = 3;
    audio.hasRawAudioMeasurements = true;
    audio.rawAudioFrames = 384;
    audio.rawAudioPeaks = {1234, 5678, 10000, 32768};
    audio.rawHapticLeftSumSquares = 384ULL * 10000 * 10000;
    audio.rawHapticRightSumSquares = 384ULL * 32768 * 32768;
    bridge.handle(audio);
    stats = bridge.stats();
    assert(stats.rawAudioMeasuredBlocks == 1 && stats.rawAudioFrames == 384);
    assert(stats.rawAudioPeaks[0] == 1234 && stats.rawAudioPeaks[3] == 32768);
    assert(stats.rawHapticLeftRms == 10000.0 && stats.rawHapticRightRms == 32768.0);
    assert(stats.waveformSilentBlocks == 2);
}

void testPcmGainCurve() {
    using asb::dualsense::scaleApex6Pcm;
    using asb::dualsense::scaleApex6GripPcm;
    for (int sample = -32768; sample <= 32767; ++sample) {
        const auto pcm = static_cast<std::int16_t>(sample);
        const auto baseline = sample * 127 / (sample >= 0 ? 32767 : 32768);
        assert(scaleApex6Pcm(pcm) == baseline);
        assert(scaleApex6GripPcm(pcm, 100, 100) == baseline);
        const int medium = std::abs(int(scaleApex6GripPcm(pcm, 150, 100)));
        const int high = std::abs(int(scaleApex6GripPcm(pcm, 200, 100)));
        assert(std::abs(baseline) <= medium && medium <= high && high <= 127);
        for (const auto gain : {100U, 125U, 150U, 200U}) {
            const auto value = int(scaleApex6Pcm(pcm, gain));
            assert(value >= -127 && value <= 127);
            assert(std::abs(value) >= std::abs(baseline));
            if (sample > -32768) {
                assert(value >= scaleApex6Pcm(static_cast<std::int16_t>(sample - 1), gain));
            }
            assert(sample >= 0 ? value >= 0 : value <= 0);
        }
    }
    assert(scaleApex6Pcm(0, 200) == 0);
    assert(scaleApex6Pcm(32767, 200) == 127);
    assert(scaleApex6Pcm(-32768, 200) == -127);
    assert(scaleApex6Pcm(1000, 200) > scaleApex6Pcm(1000));
    assert(scaleApex6Pcm(10028, 200) == 59); // ZZZ capture peak, not a linear 2x/clipping boost.
    assert(scaleApex6Pcm(1000, 999) == scaleApex6Pcm(1000, 200));
    assert(scaleApex6Pcm(1000, 0) == scaleApex6Pcm(1000));
    // ZZZ capture peak from APEX6_DUALSENSE_VALIDATION.md.
    assert(scaleApex6GripPcm(10028, 150, 100) == 58);
    assert(scaleApex6GripPcm(10028, 200, 100) == 77);
    assert(scaleApex6GripPcm(10028, 200, 150) == 77);
    assert(scaleApex6GripPcm(-32768, 200, 100) == -127);
    assert(scaleApex6GripPcm(32767, 200, 100) == 127);
}

void testApex6EnvelopeThresholdPolicy() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    asb::haptics::HapticConfig config{};
    config.activationThreshold = 0.95; // Shared setting may be high for APEX 4/5.
    Apex6HapticBridge bridge(device, config, true);
    DualSenseFeedback feedback{};
    feedback.kind = FeedbackKind::AudioHaptics;
    feedback.leftPeak = 5000; // Suppressed by the default APEX 4/5 processor.
    bridge.handle(feedback);
    assert(bridge.stats().audioEnvelopeActive == 1);
    // The caller's config and conventional-motor behavior remain unchanged.
    assert(config.activationThreshold == 0.95);
    assert(asb::haptics::HapticProcessor(config).process(feedback).lowFrequency == 0);
}

void testStrength(unsigned strength, double threshold, int pcmAmplitude = 30000,
                  unsigned gain = 100, bool leftOnly = false) {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    asb::haptics::HapticConfig config{};
    config.activationThreshold = threshold;
    Apex6HapticBridge bridge(device, config, true, strength, strength, gain);
    bridge.updateTriggerPositions(200, 200);
    assert(bridge.start(error));
    DualSenseFeedback trigger{};
    trigger.enableBits1 = 0x0C;
    trigger.leftTriggerEffect = {1, 0, 100};
    trigger.rightTriggerEffect = trigger.leftTriggerEffect;
    bridge.handle(trigger);
    DualSenseFeedback waveform{};
    waveform.kind = FeedbackKind::AudioHapticWaveform;
    waveform.leftHapticSamples.fill(static_cast<std::int16_t>(pcmAmplitude));
    waveform.rightHapticSamples.fill(leftOnly ? 0 : static_cast<std::int16_t>(-pcmAmplitude));
    for (unsigned sequence = 1; sequence <= 4; ++sequence) {
        waveform.audioSequence = sequence;
        bridge.handle(waveform);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(bridge.stop(error));
    int maximumGrip = 0;
    int maximumTrigger = 0;
    for (const auto& report : transport->writes) {
        if (report[3] != apex6::kCmdRealtimeMotor) continue;
        for (std::size_t sample = 0; sample < 8; ++sample) {
            maximumGrip = (std::max)(maximumGrip, std::abs(int(report[7 + sample * 3]) - 128));
            maximumGrip = (std::max)(maximumGrip, std::abs(int(report[8 + sample * 3]) - 128));
            if (leftOnly) assert(report[8 + sample * 3] == 128);
            maximumTrigger = (std::max)(maximumTrigger, std::abs(int(report[6 + sample * 3]) - 128));
        }
    }
    if (strength == 0) assert(maximumGrip == 0);
    else assert(maximumGrip == int(scaleApex6GripPcm(
        static_cast<std::int16_t>(pcmAmplitude), strength, gain)));
    if (strength == 0) assert(maximumTrigger == 0);
    else assert(maximumTrigger > 0 && maximumTrigger <= 127);
    const auto stats = bridge.stats();
    if (strength == 0) assert(stats.waveformActiveRendered == 0);
    else assert(stats.waveformActiveRendered > 0);
    assert(stats.waveformLeftThresholded == 0 && stats.waveformRightThresholded == 0);
    assert(stats.pcmGainPercent == gain);
    assert(stats.pcmOutputLeftPeak == static_cast<unsigned>(maximumGrip));
    const auto expectedRight = leftOnly ? 0 :
        std::abs(int(scaleApex6GripPcm(static_cast<std::int16_t>(-pcmAmplitude), strength, gain)));
    assert(stats.pcmOutputRightPeak == static_cast<unsigned>(expectedRight));
}

void testSubQuantizationPcmDoesNotCountRumbleAsRenderedPcm() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    asb::haptics::HapticConfig config{};
    config.activationThreshold = 0;
    Apex6HapticBridge bridge(device, config, true);
    assert(bridge.start(error));
    DualSenseFeedback rumble{};
    rumble.enableBits1 = 0x01;
    rumble.rumbleRight = 100;
    bridge.handle(rumble);
    DualSenseFeedback waveform{};
    waveform.kind = FeedbackKind::AudioHapticWaveform;
    waveform.leftHapticSamples.fill(1); // Nonzero, but below 8-bit output resolution.
    for (unsigned sequence = 1; sequence <= 4; ++sequence) {
        waveform.audioSequence = sequence;
        bridge.handle(waveform);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(bridge.stop(error));
    const auto stats = bridge.stats();
    assert(stats.waveformLeftActiveBlocks == 4 && stats.waveformActiveRendered == 0);
    assert(stats.gripRumbleFrames != 0);
    assert(stats.pcmOutputLeftPeak == 0 && stats.pcmOutputRightPeak == 0);
}

int testCompanionReportsAndSilentAudioKeepGameRumble(unsigned gripStrength) {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    Apex6HapticBridge bridge(device, {}, true, 100, gripStrength);
    assert(bridge.start(error));
    DualSenseFeedback game{};
    game.enableBits1 = 0x03;
    game.rumbleLeft = 180;
    game.rumbleRight = 90;
    bridge.handle(game);
    DualSenseFeedback companion{};
    companion.leftTriggerEffect = {0x05};
    companion.rightTriggerEffect = {0x05};
    DualSenseFeedback silence{};
    silence.kind = FeedbackKind::AudioHapticWaveform;
    for (unsigned step = 1; step <= 25; ++step) {
        companion.enableBits1 = (step % 2) != 0 ? 0x0E : 0x0C;
        bridge.handle(companion);
        silence.audioSequence = step;
        bridge.handle(silence);
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
    assert(bridge.stop(error));
    int leftGrip = 0;
    int rightGrip = 0;
    for (const auto& report : transport->writes) {
        if (report[3] != apex6::kCmdRealtimeMotor) continue;
        for (std::size_t sample = 0; sample < 8; ++sample) {
            leftGrip = (std::max)(leftGrip, std::abs(int(report[7 + sample * 3]) - 128));
            rightGrip = (std::max)(rightGrip, std::abs(int(report[8 + sample * 3]) - 128));
        }
    }
    assert(leftGrip > 0 && rightGrip > 0);
    const auto stats = bridge.stats();
    assert(stats.hidReports == 26 && stats.rumbleUpdates == 1);
    assert(stats.rumbleIgnoredReports == 0);
    assert(stats.waveformSilentBlocks == 25);
    assert(stats.gripRumbleFrames >= 5);
    assert(stats.gripRumbleMaskedFrames == 0);
    return (std::max)(leftGrip, rightGrip);
}

void testIgnoredMotorBytesAreCounted() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    Apex6HapticBridge bridge(device, {}, true);
    DualSenseFeedback zeroMotors{};
    zeroMotors.enableBits1 = 0x0E;
    bridge.handle(zeroMotors);
    DualSenseFeedback hapticsSelectOnly{};
    hapticsSelectOnly.enableBits1 = 0x02;
    hapticsSelectOnly.rumbleLeft = 200;
    bridge.handle(hapticsSelectOnly);
    auto stats = bridge.stats();
    assert(stats.rumbleUpdates == 0);
    assert(stats.rumbleIgnoredReports == 1);
    assert(stats.lastIgnoredRumbleEnableBits == 0x02);
    DualSenseFeedback compatible = hapticsSelectOnly;
    compatible.enableBits1 = 0x03;
    bridge.handle(compatible);
    stats = bridge.stats();
    assert(stats.rumbleUpdates == 1 && stats.rumbleIgnoredReports == 1);
}

void testPcmOnSameSideCountsMaskedRumble() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    Apex6HapticBridge bridge(device, {}, true);
    assert(bridge.start(error));
    DualSenseFeedback rumble{};
    rumble.enableBits1 = 0x01;
    rumble.rumbleLeft = 150;
    bridge.handle(rumble);
    DualSenseFeedback waveform{};
    waveform.kind = FeedbackKind::AudioHapticWaveform;
    waveform.leftHapticSamples.fill(1);
    for (unsigned sequence = 1; sequence <= 4; ++sequence) {
        waveform.audioSequence = sequence;
        bridge.handle(waveform);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(bridge.stop(error));
    const auto stats = bridge.stats();
    assert(stats.waveformLeftActiveBlocks == 4);
    assert(stats.gripRumbleMaskedFrames > 0);
    assert(stats.pcmOutputLeftPeak == 0);
}

void testIdleSkipsFramesAndWakesImmediately() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;

    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    Apex6HapticBridge bridge(device, {}, true);
    assert(bridge.start(error));
    std::this_thread::sleep_for(std::chrono::milliseconds(800));
    const auto idle = bridge.stats();
    assert(idle.framesWritten < 40); // 100 ticks without idle suppression
    assert(idle.idleFramesSkipped > 30);
    assert(idle.idleKeepalives > 0);

    DualSenseFeedback silent{};
    silent.kind = FeedbackKind::AudioHapticWaveform;
    // A keepalive briefly clears the idle flag. Allow the renderer to enter
    // idle again before retrying instead of relying on the wake-up phase.
    for (unsigned attempt = 0; attempt < 5; ++attempt) {
        ++silent.audioSequence;
        bridge.handle(silent);
        if (bridge.stats().silentWaveformSkipped != 0) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(70 + 11 * attempt));
        if (bridge.stats().silentWaveformSkipped != 0) break;
    }
    assert(bridge.stats().silentWaveformSkipped == 1);

    const auto framesBefore = bridge.stats().framesWritten;
    DualSenseFeedback active = silent;
    active.audioSequence = silent.audioSequence + 1;
    active.leftHapticSamples.fill(12000);
    bridge.handle(active);
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    assert(bridge.stats().framesWritten > framesBefore);
    assert(bridge.stats().waveformActiveRendered > 0);

    DualSenseFeedback rumble{};
    rumble.enableBits1 = 0x01;
    rumble.rumbleLeft = 200;
    bridge.handle(rumble);
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    assert(bridge.stats().gripRumbleFrames > 0);
    assert(bridge.stop(error));
    assert(!bridge.failed());
}

void testTriggerReleaseSendsExplicitZeroFrames() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;

    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    Apex6HapticBridge bridge(device, {}, true);
    assert(bridge.start(error));
    bridge.updateTriggerPositions(0, 200);

    DualSenseFeedback press{};
    press.enableBits1 = 0x04;
    press.rightTriggerEffect = {0x26, 0xFF, 0x03, 0xFF, 0xFF, 0xFF, 0x3F, 0, 0, 150, 0};
    bridge.handle(press);
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    DualSenseFeedback release{};
    release.enableBits1 = 0x04;
    bridge.handle(release);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    assert(bridge.stop(error));

    constexpr std::uint8_t kTriggerEnable = 0x04;
    constexpr std::size_t kFlags = 5;
    std::size_t lastActive = transport->writes.size();
    for (std::size_t index = 0; index < transport->writes.size(); ++index) {
        const auto& report = transport->writes[index];
        if (report.size() != 33 || report[3] != apex6::kCmdRealtimeMotor) continue;
        bool nonZeroTrigger = false;
        for (std::size_t sample = 0; sample < 8; ++sample) {
            nonZeroTrigger = nonZeroTrigger || report[kFlags + 1 + sample * 3] != 0x80;
        }
        if ((report[kFlags] & kTriggerEnable) != 0 && nonZeroTrigger) lastActive = index;
    }
    assert(lastActive < transport->writes.size());
    std::size_t zeroFrames = 0;
    for (std::size_t index = lastActive + 1; index < transport->writes.size(); ++index) {
        const auto& report = transport->writes[index];
        if (report.size() != 33 || report[3] != apex6::kCmdRealtimeMotor) continue;
        if ((report[kFlags] & kTriggerEnable) == 0) break;
        ++zeroFrames;
    }
    assert(zeroFrames >= 3);
}

void testRepeatedTriggerOffStillClearsEffect() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;

    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    Apex6HapticBridge bridge(device, {}, true);
    assert(bridge.start(error));
    bridge.updateTriggerPositions(255, 0);

    DualSenseFeedback kick{};
    kick.enableBits1 = 0x08;
    kick.leftTriggerEffect = {0x26, 0xFF, 0x03, 0xFF, 0xFF, 0xFF, 0x3F, 0, 0, 4, 0};
    bridge.handle(kick);
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    DualSenseFeedback off{};
    off.enableBits1 = 0x08;
    off.leftTriggerEffect[0] = 0x05;
    std::uint64_t framesAfterClear = 0;
    for (unsigned repeat = 0; repeat < 30; ++repeat) {
        bridge.handle(off);
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        if (repeat == 14) framesAfterClear = bridge.stats().leftTriggerFrames;
    }
    const auto stats = bridge.stats();
    assert(bridge.stop(error));
    assert(framesAfterClear > 0);
    assert(stats.leftTriggerFrames == framesAfterClear);
    assert(stats.triggerStops == 1);
}

struct TriggerFrame {
    unsigned route = 0;
    bool enabled = false;
    int peak = 0;
};

std::vector<TriggerFrame> triggerFrames(const FakeApex6Transport& transport) {
    using namespace asb::flydigi;
    std::vector<TriggerFrame> frames;
    for (const auto& report : transport.writes) {
        if (report.size() != 33 || report[3] != apex6::kCmdRealtimeMotor) continue;
        TriggerFrame frame;
        frame.enabled = (report[5] & 0x04U) != 0;
        frame.route = report[5] & 0x03U;
        for (std::size_t sample = 0; sample < 8; ++sample) {
            frame.peak = (std::max)(frame.peak, std::abs(int(report[6 + sample * 3]) - 128));
        }
        frames.push_back(frame);
    }
    return frames;
}

void testBridgeSnapPlaysOneBurstPerPress() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    Apex6HapticBridge bridge(device, {}, false);
    bridge.updateTriggerPositions(0, 0);
    DualSenseFeedback feedback{};
    feedback.enableBits1 = 0x04;
    feedback.rightTriggerEffect = {0x25, 0x84, 0x00, 7};
    bridge.handle(feedback);
    assert(bridge.start(error));
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    bridge.updateTriggerPositions(0, 255);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    bridge.updateTriggerPositions(0, 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    bridge.updateTriggerPositions(0, 255);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    assert(bridge.stop(error));
    const auto stats = bridge.stats();
    assert(stats.weaponBreaks == 2 && stats.bowBreaks == 0);
    assert(stats.writeFailures == 0);
    unsigned audible = 0;
    for (const auto& frame : triggerFrames(*transport)) {
        if (frame.peak == 0) continue;
        ++audible;
        assert(frame.enabled && frame.route == static_cast<unsigned>(apex6::TriggerRoute::Right));
        assert(frame.peak <= kApex6TriggerBurstMaximumDrive);
    }
    assert(audible == 2 * (kBurstFrames));
}

struct TargetWrites {
    unsigned rightEnables = 0;
    unsigned leftEnables = 0;
    unsigned bothEnables = 0;
    unsigned disables = 0;
};

TargetWrites countTargetWrites(const FakeApex6Transport& transport) {
    TargetWrites counts;
    for (const auto& report : transport.writes) {
        if (report.size() != 33 || report[3] != asb::flydigi::apex6::kCmdMotorRoute) continue;
        if (report[5] != 0x01 || report[6] > 0x02) continue;
        if (report[7] == 0x03) {
            if (report[6] == 0x01) ++counts.rightEnables;
            if (report[6] == 0x00) ++counts.leftEnables;
            if (report[6] == 0x02) ++counts.bothEnables;
        } else if (report[7] == 0x00 && report[6] <= 0x01) {
            ++counts.disables;
        }
    }
    return counts;
}

void testBridgeIsolatesTheActiveTriggerSide() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    const auto run = [](std::uint8_t enableBits, bool leftEffect, bool rightEffect,
                        std::uint8_t leftPosition, std::uint8_t rightPosition,
                        TargetWrites& counts, std::uint64_t& retargets) {
        auto* transport = new FakeApex6Transport();
        Apex5Device device{TransportPtr(transport)};
        std::string error;
        assert(device.verifyIdentity(error));
        Apex6HapticBridge bridge(device, {}, false);
        bridge.updateTriggerPositions(0, 0);
        DualSenseFeedback feedback{};
        feedback.enableBits1 = enableBits;
        if (leftEffect) feedback.leftTriggerEffect = {0x25, 0x84, 0x00, 7};
        if (rightEffect) feedback.rightTriggerEffect = {0x25, 0x84, 0x00, 7};
        bridge.handle(feedback);
        assert(bridge.start(error));
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        bridge.updateTriggerPositions(leftPosition, rightPosition);
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        assert(bridge.stop(error));
        assert(bridge.stats().writeFailures == 0);
        retargets = bridge.stats().triggerRetargets;
        counts = countTargetWrites(*transport);
    };

    TargetWrites counts;
    std::uint64_t retargets = 0;
    run(0x04, false, true, 0, 255, counts, retargets);
    assert(retargets == 1 && counts.rightEnables == 1 && counts.disables >= 1);
    assert(counts.leftEnables == 0);

    run(0x08, true, false, 255, 0, counts, retargets);
    assert(retargets == 1 && counts.leftEnables == 1 && counts.disables >= 1);
    assert(counts.rightEnables == 0);

    run(0x0C, true, true, 255, 255, counts, retargets);
    assert(retargets == 0 && counts.leftEnables == 0 && counts.rightEnables == 0);
}

void testBridgeDiagnosticPresetPlaysThroughTheRenderer() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    Apex6HapticBridge bridge(device, {}, false);
    bridge.updateTriggerPositions(0, 0);
    const auto pistol = makeApex6WeaponPreset(Apex6WeaponPreset::Pistol, 4);
    bridge.setDiagnosticEffect(asb::TriggerSide::Right, pistol);
    assert(bridge.start(error));
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    bridge.updateTriggerPositions(0, 255);
    std::this_thread::sleep_for(std::chrono::milliseconds(320));
    assert(bridge.stop(error));
    assert(bridge.stats().weaponBreaks == 1);
    unsigned audible = 0;
    for (const auto& frame : triggerFrames(*transport)) {
        if (frame.peak == 0) continue;
        ++audible;
        assert(frame.route == static_cast<unsigned>(apex6::TriggerRoute::Right));
        assert(frame.peak <= pistol.impactDrive);
    }
    assert(audible == apex6ImpactFrames(pistol.impact));
}

void testBridgeAppliesGlobalCustomProfileToBothTriggers() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    Apex6HapticBridge bridge(device, {}, false);
    bridge.updateTriggerPositions(0, 0);
    Apex6TriggerCustomProfile profile{};
    profile.mode = 0x21;
    profile.matchAnyFeedback = true;
    profile.customization.startPercent = 65.0;
    profile.customization.clickPercent = 80.0;
    profile.customization.mediumDrive = 10.0;
    profile.customization.frequency = 85.0;
    profile.customization.effectsSpecified = true;
    profile.customization.effects.push_back(Apex6CustomEffect{80.0, 127.0, 0});
    bridge.setTriggerCustomProfiles({profile});
    DualSenseFeedback feedback{};
    feedback.enableBits1 = 0x0C;
    feedback.leftTriggerEffect = {0x21, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    feedback.rightTriggerEffect = {0x21, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    bridge.handle(feedback);
    assert(bridge.start(error));
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    // Both triggers start below the vibration band, then cross the effect at 80%.
    bridge.updateTriggerPositions(60, 60);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    bridge.updateTriggerPositions(204, 204);
    std::this_thread::sleep_for(std::chrono::milliseconds(220));
    bridge.updateTriggerPositions(255, 255);
    std::this_thread::sleep_for(std::chrono::milliseconds(160));
    assert(bridge.stop(error));
    assert(bridge.stats().writeFailures == 0);
    assert(bridge.stats().weaponBreaks == 2);
}

void testBridgeBurstTakesTheRouteFromASustainedTrigger() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    Apex6HapticBridge bridge(device, {}, false);
    bridge.setDualPolicy(Apex6DualPolicy::Priority);
    bridge.updateTriggerPositions(255, 0);
    DualSenseFeedback feedback{};
    feedback.enableBits1 = 0x0C;
    feedback.leftTriggerEffect = {0x26, 0xFF, 0x03, 0xFF, 0xFF, 0xFF, 0x3F, 0, 0, 90, 0};
    feedback.rightTriggerEffect = {0x25, 0x84, 0x00, 7};
    bridge.handle(feedback);
    assert(bridge.start(error));
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    bridge.updateTriggerPositions(255, 255);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    assert(bridge.stop(error));
    assert(bridge.stats().weaponBreaks == 1);
    unsigned rightFrames = 0;
    unsigned leftFrames = 0;
    for (const auto& frame : triggerFrames(*transport)) {
        if (frame.peak == 0) continue;
        if (frame.route == static_cast<unsigned>(apex6::TriggerRoute::Right)) ++rightFrames;
        if (frame.route == static_cast<unsigned>(apex6::TriggerRoute::Left)) ++leftFrames;
    }
    assert(rightFrames == kBurstFrames);
    assert(leftFrames > 0);
}

void testShapingHelpers() {
    using namespace asb::dualsense;
    assert(apex6TriggerPeakLimit(0) == 0);
    assert(apex6TriggerPeakLimit(50) == 48);
    assert(apex6TriggerPeakLimit(100) == 96);
    assert(apex6TriggerPeakLimit(150) == 112);
    assert(apex6TriggerPeakLimit(200) == 127);
    for (unsigned i = 1; i <= 201; ++i) {
        assert(apex6TriggerPeakLimit(i) >= apex6TriggerPeakLimit(i - 1));
        assert(apex6TriggerPeakLimit(i) <= 127);
    }
    for (int raw = -128; raw <= 127; ++raw) {
        const auto sample = static_cast<std::int8_t>(raw);
        assert(limitApex6TriggerSample(sample, 100) == sample);
        assert(applyApex6GripDuck(sample, 1000) == sample);
        assert(applyApex6GripDuck(sample, 0) == 0);
    }
    for (unsigned ceiling = 20; ceiling < 100; ceiling += 5) {
        const int bound = static_cast<int>(127.0 * ceiling / 100.0 + 0.5);
        const int knee = static_cast<int>(127.0 * ceiling / 200.0);
        int previous = 0;
        for (int magnitude = 0; magnitude <= 127; ++magnitude) {
            const int positive = limitApex6TriggerSample(static_cast<std::int8_t>(magnitude), ceiling);
            const int negative = limitApex6TriggerSample(static_cast<std::int8_t>(-magnitude), ceiling);
            assert(positive == -negative);
            assert(positive >= previous && positive <= bound);
            if (magnitude <= knee) assert(positive == magnitude);
            previous = positive;
        }
        assert(std::abs(int(limitApex6TriggerSample(-128, ceiling))) <= bound);
    }
    assert(limitApex6TriggerSample(100, 5) == limitApex6TriggerSample(100, 20));
    assert(limitApex6TriggerSample(100, 999) == 100);

    assert(apex6GripDuckGainPermille(255, 255, 0) == 1000);
    assert(apex6GripDuckGainPermille(0, 0, 100) == 1000);
    assert(apex6GripDuckGainPermille(20, 20, 100) == 1000);
    assert(apex6GripDuckGainPermille(100, 0, 100) == 0);
    assert(apex6GripDuckGainPermille(0, 255, 100) == 0);
    assert(apex6GripDuckGainPermille(255, 255, 50) == 500);
    assert(apex6GripDuckGainPermille(60, 0, 100) == 500);
    assert(apex6GripDuckGainPermille(255, 255, 500) == 0);
    unsigned previousGain = 1000;
    for (unsigned position = 0; position <= 255; ++position) {
        const auto gain = apex6GripDuckGainPermille(
            static_cast<std::uint8_t>(position), 0, 80);
        assert(gain <= previousGain);
        previousGain = gain;
    }
    assert(applyApex6GripDuck(127, 500) == 63);
    assert(applyApex6GripDuck(-127, 500) == -63);
}

struct ShapingRun {
    int maximumGrip = 0;
    int maximumTrigger = 0;
    asb::dualsense::Apex6HapticBridgeStats stats;
};

ShapingRun runShaping(unsigned duck, unsigned ceiling, std::uint8_t position,
                      unsigned triggerStrength = 100, std::uint8_t triggerDrive = 100) {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    Apex6HapticBridge bridge(device, {}, true, triggerStrength, 100, 100, duck, ceiling);
    bridge.updateTriggerPositions(position, position);
    assert(bridge.start(error));
    DualSenseFeedback trigger{};
    trigger.enableBits1 = 0x0C;
    trigger.leftTriggerEffect = {1, 0, triggerDrive};
    trigger.rightTriggerEffect = trigger.leftTriggerEffect;
    bridge.handle(trigger);
    DualSenseFeedback waveform{};
    waveform.kind = FeedbackKind::AudioHapticWaveform;
    waveform.leftHapticSamples.fill(30000);
    waveform.rightHapticSamples.fill(-30000);
    for (unsigned sequence = 1; sequence <= 4; ++sequence) {
        waveform.audioSequence = sequence;
        bridge.handle(waveform);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(bridge.stop(error));
    ShapingRun run;
    for (const auto& report : transport->writes) {
        if (report[3] != apex6::kCmdRealtimeMotor) continue;
        for (std::size_t sample = 0; sample < 8; ++sample) {
            run.maximumGrip = (std::max)(run.maximumGrip, std::abs(int(report[7 + sample * 3]) - 128));
            run.maximumGrip = (std::max)(run.maximumGrip, std::abs(int(report[8 + sample * 3]) - 128));
            run.maximumTrigger = (std::max)(run.maximumTrigger, std::abs(int(report[6 + sample * 3]) - 128));
        }
    }
    run.stats = bridge.stats();
    return run;
}

void testShapingBridge() {
    const auto baseline = runShaping(0, 100, 200);
    assert(baseline.maximumGrip > 0 && baseline.maximumTrigger > 0);
    assert(baseline.stats.gripDuckPercent == 0 && baseline.stats.triggerCeilingPercent == 100);
    assert(baseline.stats.gripDuckedBlocks == 0 && baseline.stats.triggerLimitedSamples == 0);

    const auto pressed = runShaping(100, 100, 200);
    assert(pressed.maximumGrip == 0);
    assert(pressed.maximumTrigger == baseline.maximumTrigger);
    assert(pressed.stats.gripDuckPercent == 100 && pressed.stats.gripDuckedBlocks > 0);

    const auto released = runShaping(100, 100, 0);
    assert(released.maximumGrip == baseline.maximumGrip);
    assert(released.stats.gripDuckedBlocks == 0);

    const auto half = runShaping(50, 100, 200);
    assert(half.maximumGrip == baseline.maximumGrip * 500 / 1000);

    const auto limited = runShaping(0, 50, 200);
    assert(limited.maximumGrip == baseline.maximumGrip);
    assert(limited.maximumTrigger > 0 && limited.maximumTrigger <= 64);
    assert(limited.maximumTrigger <= baseline.maximumTrigger);
    if (baseline.maximumTrigger > 32) assert(limited.stats.triggerLimitedSamples > 0);
    assert(limited.stats.triggerCeilingPercent == 50);

    const auto clamped = runShaping(500, 5, 0);
    assert(clamped.stats.gripDuckPercent == 100 && clamped.stats.triggerCeilingPercent == 20);

    const auto weakTrigger = runShaping(0, 100, 200, 100, 35);
    const auto weakLimited = runShaping(0, 100, 200, 50, 35);
    const auto highLimited = runShaping(0, 100, 200, 50, 90);
    const auto legacyGain = runShaping(0, 100, 200, 200, 35);
    assert(weakTrigger.maximumTrigger > 0 && weakLimited.maximumTrigger == weakTrigger.maximumTrigger);
    assert(legacyGain.maximumTrigger == 2 * weakTrigger.maximumTrigger);
    assert(runShaping(0, 100, 200, 150, 100).maximumTrigger == 112);
    assert(runShaping(0, 100, 200, 200, 100).maximumTrigger == 127);
    assert(highLimited.maximumTrigger == 48 && highLimited.maximumGrip == baseline.maximumGrip);
}

std::vector<std::vector<std::uint8_t>> realtimeReports(const FakeApex6Transport& transport) {
    std::vector<std::vector<std::uint8_t>> result;
    for (const auto& report : transport.writes) {
        if (report.size() == 33 && report[3] == asb::flydigi::apex6::kCmdRealtimeMotor) {
            result.push_back(report);
        }
    }
    return result;
}

int decodedSample(const std::vector<std::uint8_t>& report, std::size_t sample, std::size_t channel) {
    return static_cast<int>(report[6 + sample * 3 + channel]) - 128;
}

bool reportIsSilent(const std::vector<std::uint8_t>& report) {
    for (std::size_t sample = 0; sample < 8; ++sample) {
        for (std::size_t channel = 0; channel < 3; ++channel) {
            if (decodedSample(report, sample, channel) != 0) return false;
        }
    }
    return true;
}

void testIdleKeepalivesLeaveMotorChannelsOff() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    constexpr std::uint8_t kMotorChannelBits = 0x1C;
    for (const unsigned rate : {1000U, 2000U}) {
        auto* transport = new FakeApex6Transport();
        Apex5Device device{TransportPtr(transport)};
        std::string error;
        assert(device.verifyIdentity(error));
        Apex6HapticBridge bridge(device, {}, true, 100, 100, 100, 0, 100, rate);
        assert(bridge.start(error));
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        assert(bridge.stop(error));
        const auto keepalives = bridge.stats().idleKeepalives;
        assert(keepalives > 0);
        const auto reports = realtimeReports(*transport);
        const auto disable = reports.end() - 3;
        const auto first = std::find_if(reports.begin(), disable, [](const auto& report) {
            return (report[5] & kMotorChannelBits) == 0;
        });
        assert(static_cast<std::uint64_t>(std::distance(first, disable)) == keepalives);
        for (auto report = first; report != disable; ++report) {
            assert(((*report)[5] & kMotorChannelBits) == 0 && reportIsSilent(*report));
        }
        for (auto report = reports.begin(); report != first; ++report) {
            assert(((*report)[5] & 0x18) == 0x18);
        }
    }
}

void testApex6TwoKilohertzNativePcm() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    Apex6HapticBridge bridge(device, {}, true, 100, 100, 100, 0, 100, 2000);
    assert(bridge.start(error));
    const auto leftSample = [](std::size_t index) {
        return static_cast<std::int16_t>(2000 + index * 1800);
    };
    DualSenseFeedback waveform{};
    waveform.kind = FeedbackKind::AudioHapticWaveform2k;
    for (std::size_t index = 0; index < 16; ++index) {
        waveform.leftHapticSamples2k[index] = leftSample(index);
        waveform.rightHapticSamples2k[index] = static_cast<std::int16_t>(-leftSample(index));
    }
    for (unsigned sequence = 1; sequence <= 6; ++sequence) {
        waveform.audioSequence = sequence;
        bridge.handle(waveform);
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    assert(bridge.stop(error));

    const auto reports = realtimeReports(*transport);
    assert(reports.size() > 3 + 4);
    const auto streamed = reports.size() - 3;
    for (std::size_t index = 0; index < streamed; ++index) {
        assert((reports[index][5] & 0x80) == 0);
        assert(reports[index][5] == 0x1B);
    }
    for (std::size_t index = 0; index < 4; ++index) assert(reportIsSilent(reports[index]));
    assert((reports[streamed][5] & 0x80) != 0);

    const auto expected = [&](std::size_t index) {
        return static_cast<int>(scaleApex6Pcm(leftSample(index), 100));
    };
    bool foundBlock = false;
    for (std::size_t index = 0; index + 1 < streamed && !foundBlock; ++index) {
        bool match = true;
        for (std::size_t sample = 0; sample < 8 && match; ++sample) {
            match = decodedSample(reports[index], sample, 1) == expected(sample) &&
                    decodedSample(reports[index], sample, 2) == -expected(sample) &&
                    decodedSample(reports[index + 1], sample, 1) == expected(sample + 8) &&
                    decodedSample(reports[index + 1], sample, 2) == -expected(sample + 8);
        }
        foundBlock = match;
    }
    assert(foundBlock);

    const auto stats = bridge.stats();
    assert(stats.sampleRateHz == 2000);
    assert(stats.waveform2kBlocks == 6);
    assert(stats.waveformUpsampledBlocks == 0);
    assert(stats.primeReports == 4);
    assert(stats.framesWritten >= reports.size() - 3);
}

void testApex6TwoKilohertzUpsamplesNarrowBlocks() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    Apex6HapticBridge bridge(device, {}, true, 100, 100, 100, 0, 100, 2000);
    assert(bridge.start(error));
    DualSenseFeedback waveform{};
    waveform.kind = FeedbackKind::AudioHapticWaveform;
    waveform.leftHapticSamples.fill(12000);
    waveform.rightHapticSamples.fill(-12000);
    for (unsigned sequence = 1; sequence <= 5; ++sequence) {
        waveform.audioSequence = sequence;
        bridge.handle(waveform);
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    assert(bridge.stop(error));

    const auto reports = realtimeReports(*transport);
    assert(reports.size() > 3);
    const auto streamed = reports.size() - 3;
    std::size_t first = streamed;
    for (std::size_t index = 0; index < streamed; ++index) {
        assert((reports[index][5] & 0x80) == 0);
        if (first == streamed && !reportIsSilent(reports[index])) first = index;
    }
    assert(first + 1 < streamed);
    const int full = static_cast<int>(scaleApex6Pcm(12000, 100));
    const int half = static_cast<int>(scaleApex6Pcm(6000, 100));
    assert(decodedSample(reports[first], 0, 1) == half);
    for (std::size_t sample = 1; sample < 8; ++sample) {
        assert(decodedSample(reports[first], sample, 1) == full);
        assert(decodedSample(reports[first], sample, 2) == -full);
    }
    for (std::size_t sample = 0; sample < 8; ++sample) {
        assert(decodedSample(reports[first + 1], sample, 1) == full);
    }
    const auto stats = bridge.stats();
    assert(stats.waveformUpsampledBlocks >= 1);
    assert(stats.waveform2kBlocks == 0);
}

void testApex6OneKilohertzIgnoresWideBlocksAndKeepsInterpolation() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    Apex6HapticBridge bridge(device, {}, true);
    assert(bridge.start(error));
    DualSenseFeedback wide{};
    wide.kind = FeedbackKind::AudioHapticWaveform2k;
    wide.leftHapticSamples2k.fill(20000);
    DualSenseFeedback narrow{};
    narrow.kind = FeedbackKind::AudioHapticWaveform;
    narrow.leftHapticSamples.fill(20000);
    for (unsigned sequence = 1; sequence <= 4; ++sequence) {
        wide.audioSequence = sequence;
        narrow.audioSequence = sequence;
        bridge.handle(wide);
        bridge.handle(narrow);
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
    assert(bridge.stop(error));
    const auto reports = realtimeReports(*transport);
    assert(reports.size() > 3);
    for (std::size_t index = 0; index + 3 < reports.size(); ++index) {
        assert((reports[index][5] & 0x80) != 0);
    }
    const auto stats = bridge.stats();
    assert(stats.sampleRateHz == 1000);
    assert(stats.waveformBlocks == 4);
    assert(stats.waveform2kBlocks == 0 && stats.primeReports == 0);
    assert(stats.waveformUpsampledBlocks == 0);
}

void testApex6SampleRateIsSanitised() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    Apex6HapticBridge odd(device, {}, true, 100, 100, 100, 0, 100, 1500);
    assert(odd.stats().sampleRateHz == 1000);
    Apex6HapticBridge fast(device, {}, true, 100, 100, 100, 0, 100, 2000);
    assert(fast.stats().sampleRateHz == 2000);
    Apex6HapticBridge normal(device, {}, true);
    assert(normal.stats().sampleRateHz == 1000);
}

void testLiveGripStrengthAndMute() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    asb::haptics::HapticConfig config{};
    config.activationThreshold = 0.0;
    Apex6HapticBridge bridge(device, config, true, 100, 100, 100);
    bridge.updateTriggerPositions(200, 200);
    assert(bridge.start(error));
    DualSenseFeedback waveform{};
    waveform.kind = FeedbackKind::AudioHapticWaveform;
    waveform.leftHapticSamples.fill(static_cast<std::int16_t>(30000));
    waveform.rightHapticSamples.fill(static_cast<std::int16_t>(-30000));
    unsigned sequence = 0;
    const auto feed = [&](unsigned blocks) {
        for (unsigned index = 0; index < blocks; ++index) {
            waveform.audioSequence = ++sequence;
            bridge.handle(waveform);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    };
    const auto rendered = [&] { return bridge.stats().waveformActiveRendered; };
    const auto settle = [] { std::this_thread::sleep_for(std::chrono::milliseconds(80)); };

    feed(6);
    settle();
    assert(rendered() > 0);

    bridge.setGripMute(true);
    settle();
    const auto muted = rendered();
    feed(6);
    settle();
    assert(rendered() == muted);

    bridge.setGripMute(false);
    bridge.setVibrationStrengthPercent(0);
    settle();
    const auto silenced = rendered();
    feed(6);
    settle();
    assert(rendered() == silenced);

    bridge.setVibrationStrengthPercent(100);
    feed(6);
    settle();
    assert(rendered() > silenced);
    assert(bridge.stop(error));
}

void testLiveTriggerEffectsOffKeepsGrips() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    const auto run = [](bool effectsOff, unsigned strength) {
        auto* transport = new FakeApex6Transport();
        Apex5Device device{TransportPtr(transport)};
        std::string error;
        assert(device.verifyIdentity(error));
        asb::haptics::HapticConfig config{};
        config.activationThreshold = 0.0;
        Apex6HapticBridge bridge(device, config, true, 100, 100, 100);
        bridge.setTriggerEffectsOff(effectsOff);
        bridge.setTriggerStrengthPercent(strength);
        bridge.updateTriggerPositions(200, 200);
        assert(bridge.start(error));
        DualSenseFeedback trigger{};
        trigger.enableBits1 = 0x0C;
        trigger.leftTriggerEffect = {1, 0, 100};
        trigger.rightTriggerEffect = trigger.leftTriggerEffect;
        bridge.handle(trigger);
        DualSenseFeedback waveform{};
        waveform.kind = FeedbackKind::AudioHapticWaveform;
        waveform.leftHapticSamples.fill(static_cast<std::int16_t>(30000));
        waveform.rightHapticSamples.fill(static_cast<std::int16_t>(-30000));
        for (unsigned sequence = 1; sequence <= 6; ++sequence) {
            waveform.audioSequence = sequence;
            bridge.handle(waveform);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        assert(bridge.stop(error));
        int maximumGrip = 0;
        int maximumTrigger = 0;
        for (const auto& report : transport->writes) {
            if (report[3] != apex6::kCmdRealtimeMotor) continue;
            for (std::size_t sample = 0; sample < 8; ++sample) {
                maximumGrip = (std::max)(maximumGrip, std::abs(int(report[7 + sample * 3]) - 128));
                maximumTrigger = (std::max)(maximumTrigger, std::abs(int(report[6 + sample * 3]) - 128));
            }
        }
        return std::pair{maximumGrip, maximumTrigger};
    };
    const auto reference = run(false, 100);
    assert(reference.first > 0 && reference.second > 0);
    const auto off = run(true, 100);
    assert(off.first == reference.first && off.second == 0);
    const auto zero = run(false, 0);
    assert(zero.first == reference.first && zero.second == 0);
    const auto half = run(false, 50);
    assert(half.second > 0 && half.second < reference.second);
}

void testExtendedGripStrengthCurve() {
    using namespace asb::dualsense;
    for (int value = -128; value <= 127; ++value) {
        const auto sample = static_cast<std::int8_t>(value);
        int previous = int(scaleApex6GripStrength(sample, 0));
        for (unsigned percent = 0; percent <= 200; ++percent) {
            const int scaled = int(scaleApex6GripStrength(sample, percent));
            if (percent <= 100) assert(scaled == int(scaleEffectStrength(sample, percent)));
            else assert(std::abs(scaled) <= 127);
            if (value >= 0) assert(scaled >= previous);
            else if (value > -128) assert(scaled <= previous);
            previous = scaled;
        }
        assert(scaleApex6GripStrength(sample, 201) == scaleApex6GripStrength(sample, 200));
        assert(scaleApex6GripStrength(sample, 5000) == scaleApex6GripStrength(sample, 200));
        if (value > 0) {
            for (unsigned percent = 0; percent <= 200; ++percent) {
                assert(scaleApex6GripStrength(static_cast<std::int8_t>(-value), percent) ==
                       -scaleApex6GripStrength(sample, percent));
            }
        }
    }
    assert(scaleApex6GripStrength(std::int8_t{-128}, 200) == -127);
    assert(scaleApex6GripStrength(std::int8_t{10}, 200) == 20);
    assert(scaleApex6GripStrength(std::int8_t{10}, 150) == 15);
    assert(scaleApex6GripStrength(std::int8_t{100}, 150) == 127);
    assert(scaleApex6GripStrength(std::int8_t{127}, 101) == 127);
}

void testExtendedGripStrengthOnRumble() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    const auto peak = [](unsigned strength, bool live) {
        auto* transport = new FakeApex6Transport();
        Apex5Device device{TransportPtr(transport)};
        std::string error;
        assert(device.verifyIdentity(error));
        asb::haptics::HapticConfig config{};
        config.activationThreshold = 0.0;
        Apex6HapticBridge bridge(device, config, true, 100, live ? 100 : strength, 100);
        if (live) bridge.setVibrationStrengthPercent(strength);
        bridge.updateTriggerPositions(200, 200);
        assert(bridge.start(error));
        DualSenseFeedback rumble{};
        rumble.enableBits1 = 0x03;
        rumble.rumbleLeft = 255;
        rumble.rumbleRight = 255;
        bridge.handle(rumble);
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        assert(bridge.stop(error));
        int maximum = 0;
        for (const auto& report : transport->writes) {
            if (report[3] != apex6::kCmdRealtimeMotor) continue;
            for (std::size_t sample = 0; sample < 8; ++sample) {
                maximum = (std::max)(maximum, std::abs(int(report[7 + sample * 3]) - 128));
                maximum = (std::max)(maximum, std::abs(int(report[8 + sample * 3]) - 128));
            }
        }
        return maximum;
    };
    const int atHundred = peak(100, false);
    assert(atHundred > 0 && atHundred <= 112);
    const int atHalf = peak(50, false);
    assert(atHalf > 0 && atHalf < atHundred);
    const int atOneFifty = peak(150, false);
    assert(atOneFifty > atHundred && atOneFifty <= 127);
    const int atTwoHundred = peak(200, false);
    assert(atTwoHundred == 127);
    assert(peak(200, true) == atTwoHundred);
    assert(peak(201, true) == atTwoHundred);
    assert(peak(150, true) == atOneFifty);
    assert(peak(0, true) == 0);
}

// A failed motor writer must be retired; reconnecting must not replay its output.
void testPowerCycleRetiresTheFailedWriterWithoutReplay() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;
    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    const auto waitUntil = [](auto done) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (!done() && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        assert(done());
    };
    FeedbackRouter router;
    auto writer = std::make_unique<Apex6HapticBridge>(device, asb::haptics::HapticConfig{}, true);
    assert(writer->start(error));
    const auto sink = [&writer](const DualSenseFeedback& feedback) { writer->handle(feedback); };
    router.attach(sink);
    DualSenseFeedback rumble{};
    rumble.enableBits1 = 0x01;
    rumble.rumbleLeft = 170;
    router.route(rumble);
    waitUntil([&] { return writer->stats().gripRumbleFrames > 0; });

    transport->disconnected = true;
    waitUntil([&] { return writer->failed(); });
    router.detach();
    writer.reset(); // joins failed worker while the old transport is still owned
    DualSenseFeedback trigger{};
    trigger.enableBits1 = 0x04;
    trigger.rightTriggerEffect = {0x26, 0xFF, 3, 0, 0, 0, 0, 0, 0, 90, 0};
    router.route(trigger);
    router.route(rumble);

    transport->disconnected = false;
    writer = std::make_unique<Apex6HapticBridge>(device, asb::haptics::HapticConfig{}, true);
    assert(writer->start(error));
    router.attach(sink, false);
    assert(writer->stats().triggerActiveUpdates == 0);
    assert(writer->stats().gripRumbleFrames == 0);
    router.route(rumble);
    waitUntil([&] { return writer->stats().gripRumbleFrames > 0; });
    router.detach();
    assert(writer->stop(error));
}

int main() {
    using namespace asb::dualsense;
    using namespace asb::flydigi;

    testLiveGripStrengthAndMute();
    testLiveTriggerEffectsOffKeepsGrips();
    testApex6SampleRateIsSanitised();
    testApex6TwoKilohertzNativePcm();
    testApex6TwoKilohertzUpsamplesNarrowBlocks();
    testApex6OneKilohertzIgnoresWideBlocksAndKeepsInterpolation();
    testShapingHelpers();
    testShapingBridge();
    testTriggerReleaseSendsExplicitZeroFrames();
    testRepeatedTriggerOffStillClearsEffect();
    testIdleSkipsFramesAndWakesImmediately();
    testIdleKeepalivesLeaveMotorChannelsOff();
    testNativeTriggerEffects();
    testPcmGainCurve();
    testApex6EnvelopeThresholdPolicy();
    testBowEffect();
    testContinuousCarrierClock();
    testSnapIsOneShotBurst();
    testLegacyBreakAndLockAreBursts();
    testLegacyContinuousModesStartSmoothly();
    testProgressiveFeedbackFollowsProfile();
    testVibrationHonoursZoneStrengthsAndFrequency();
    testBowRampsThenBurstsThenStaysSilent();
    testRetargetKeepsBurstWithoutRetrigger();
    testRendererBoundsAndContinuity();
    testPresetTable();
    testPositionOneShotPlaysOncePerPress();
    testPresetsFollowTheSceneShapes();
    testSniperTailDecaysForAboutASecond();
    testRhythmTrainFollowsTheSceneCadence();
    testMachineAndGallopingDecodeToRhythm();
    testLowFrequencyVibrationIsAPulseTrain();
    testZonedPulseTrainKeepsItsCadenceNearEdges();
    testVibrationStartPlaysADetent();
    testSingleZoneFeedbackUsesGameZone();
    testCustomTriggerProfileKickdown();
    testCustomTriggerBandAtFullPress();
    testPresetRanges();
    testVibrationRhythm();
    testNormalizedVibrationPower();
    testIndependentZoneRhythms();
    testPressOnlyAndGlobalTriggerMapping();
    testCustomTriggerMultipleVibrationBands();
    testCustomTriggerNativeWeaponPresetIsOneToOne();
    testCustomTriggerNativeWeaponPresetStrengthFrequency();
    testCustomTriggerMultiEffectProfile();
    testDiagnosticEffectsDecodeAsNativeEffects();
    testDiagnosticSweepPosition();
    testBridgeDiagnosticPresetPlaysThroughTheRenderer();
    testBridgeAppliesGlobalCustomProfileToBothTriggers();
    testBridgeSnapPlaysOneBurstPerPress();
    testBridgeIsolatesTheActiveTriggerSide();
    testBridgeBurstTakesTheRouteFromASustainedTrigger();
    testTriggerDiagnostics();
    testSubQuantizationPcmDoesNotCountRumbleAsRenderedPcm();
    const int fallbackGrip = testCompanionReportsAndSilentAudioKeepGameRumble(100);
    const int mediumFallbackGrip = testCompanionReportsAndSilentAudioKeepGameRumble(150);
    const int boostedFallbackGrip = testCompanionReportsAndSilentAudioKeepGameRumble(200);
    assert(mediumFallbackGrip > fallbackGrip && boostedFallbackGrip > mediumFallbackGrip);
    // Non-PCM grip carriers use the extended 200% curve, capped at the int8 ceiling.
    assert(boostedFallbackGrip <= 127);
    testIgnoredMotorBytesAreCounted();
    testPcmOnSameSideCountsMaskedRumble();
    testStrength(100, 0.0);
    testStrength(50, 0.0);
    testStrength(0, 0.0);
    testStrength(100, 0.95);
    testStrength(100, 0.12, 1000); // Quiet native texture must survive the default threshold.
    testStrength(100, 0.95, 1000);
    testStrength(100, 0.12, 10028, 200);
    testStrength(50, 0.12, 1000, 150, true);
    testStrength(0, 0.12, 10028, 200);
    testStrength(100, 0.12, 32767, 200);
    testStrength(150, 0.12, 10028);
    testStrength(200, 0.12, 10028);
    testStrength(200, 0.12, 10028, 150);
    testStrength(150, 0.0, 10028);
    testStrength(200, 0.0, 30000);
    testStrength(200, 0.0, 1000, 150, true);
    testExtendedGripStrengthCurve();
    testExtendedGripStrengthOnRumble();
    testPowerCycleRetiresTheFailedWriterWithoutReplay();

    auto* transport = new FakeApex6Transport();
    Apex5Device device{TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    assert(device.identity() && device.identity()->isApex6());

    Apex6HapticBridge bridge(device, {}, true);
    bridge.updateTriggerPositions(200, 0);

    DualSenseFeedback trigger{};
    trigger.enableBits1 = 0x08;
    trigger.leftTriggerEffect[0] = 0x21;
    trigger.leftTriggerEffect[1] = 0xFC; // active from zone 2 to the end of travel
    trigger.leftTriggerEffect[2] = 0x03;
    trigger.leftTriggerEffect[3] = 60;
    bridge.handle(trigger);

    DualSenseFeedback waveform{};
    waveform.kind = FeedbackKind::AudioHapticWaveform;
    waveform.audioSequence = 1;
    waveform.leftHapticSamples.fill(12000);
    waveform.rightHapticSamples.fill(-12000);
    assert(bridge.start(error));
    bridge.handle(waveform);
    bridge.handle(waveform); // duplicate sequence 1
    waveform.audioSequence = 0;
    bridge.handle(waveform); // older than sequence 1
    waveform.audioSequence = 3; // sequence 2 was lost upstream
    bridge.handle(waveform);
    waveform.audioSequence = 4;
    bridge.handle(waveform);
    waveform.audioSequence = 5; // bounded queue evicts sequence 1
    bridge.handle(waveform);

    std::this_thread::sleep_for(std::chrono::milliseconds(42));
    DualSenseFeedback rumble{};
    rumble.enableBits1 = 0x01;
    rumble.rumbleLeft = 120;
    bridge.handle(rumble);
    waveform.audioSequence = 6;
    waveform.leftHapticSamples.fill(0);
    waveform.rightHapticSamples.fill(0);
    bridge.handle(waveform);
    std::this_thread::sleep_for(std::chrono::milliseconds(24));
    trigger.leftTriggerEffect[0] = 0x05;
    bridge.handle(trigger);
    bridge.updateTriggerPositions(200, 200);
    DualSenseFeedback both{};
    both.enableBits1 = 0x0C;
    both.leftTriggerEffect[0] = both.rightTriggerEffect[0] = 0x26;
    both.leftTriggerEffect[1] = both.rightTriggerEffect[1] = 0xFC;
    both.leftTriggerEffect[2] = both.rightTriggerEffect[2] = 0x03;
    both.leftTriggerEffect[9] = both.rightTriggerEffect[9] = 90;
    bridge.handle(both);
    std::this_thread::sleep_for(std::chrono::milliseconds(24));
    both.enableBits1 = 0x04;
    both.rightTriggerEffect[9] = 140;
    bridge.handle(both);
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    assert(bridge.stop(error));
    assert(!bridge.failed());
    waveform.audioSequence = 7;
    waveform.leftHapticSamples.fill(12000);
    bridge.handle(waveform); // stale by the time the next enable delay completes
    const auto restartWriteStart = transport->writes.size();
    assert(bridge.start(error));
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
    assert(bridge.stop(error));
    for (std::size_t index = restartWriteStart; index < transport->writes.size(); ++index) {
        const auto& report = transport->writes[index];
        if (report[3] == apex6::kCmdRealtimeMotor) {
            assert((report[5] & 0x04U) == 0); // no previous trigger effect survives restart
        }
    }

    bool foundRealtime = false;
    bool foundWaveform = false;
    bool foundLeftTrigger = false;
    bool foundBipolarTrigger = false;
    for (const auto& report : transport->writes) {
        assert(report.size() == apex6::kReportSize);
        assert(report[0] == apex6::kReportId);
        assert(report[3] != kCmdSetRumble);
        assert(report[3] != kCmdSetForceTrigger);
        if (report[3] != apex6::kCmdRealtimeMotor) continue;
        foundRealtime = true;
        if (report[7] != 0x80 || report[8] != 0x80) foundWaveform = true;
        if ((report[5] & 0x07) == 0x04) {
            bool positive = false;
            bool negative = false;
            for (std::size_t sample = 0; sample < 8; ++sample) {
                const auto encoded = report[6 + sample * 3];
                positive = positive || encoded > 0x80;
                negative = negative || encoded < 0x80;
            }
            foundLeftTrigger = foundLeftTrigger || positive || negative;
            foundBipolarTrigger = foundBipolarTrigger || (positive && negative);
        }
    }
    assert(foundRealtime);
    assert(foundWaveform);
    assert(foundLeftTrigger);
    assert(foundBipolarTrigger);
    const auto stats = bridge.stats();
    assert(stats.framesWritten >= 2);
    assert(stats.waveformBlocks == 8);
    assert(stats.waveformBlocksRendered == 4);
    assert(stats.waveformBlocksDropped == 4);
    assert(stats.waveformQueueMaxDepth == 3);
    assert(stats.waveformSequenceGaps == 1);
    assert(stats.waveformDuplicates == 1);
    assert(stats.waveformOutOfOrder == 1);
    assert(stats.waveformOverflowDrops == 1);
    assert(stats.waveformStaleDrops == 1);
    assert(stats.hidReports == 5);
    assert(stats.triggerLeftUpdates == 3);
    assert(stats.triggerRightUpdates == 2);
    assert(stats.triggerActiveUpdates == 4);
    assert(stats.triggerStops == 1);
    assert(stats.lastLeftTriggerType == 0x26);
    assert(stats.lastRightTriggerType == 0x26);
    assert(stats.bothTriggerFrames > 0 || stats.dualMixFrames > 0);
    assert(stats.dualMixFrames > 0);
    assert(stats.waveformLeftActiveBlocks == 7);
    assert(stats.waveformRightActiveBlocks == 6);
    assert(stats.waveformLeftPeak == 12000);
    assert(stats.waveformRightPeak == 12000);
    assert(stats.waveformActiveRendered == 3);
    assert(stats.gripRumbleFrames > 0); // silent PCM must not mask HID rumble
    assert(stats.hapticEnables == 2 && stats.hapticDisables == 2);
    assert(stats.writeFailures == 0);
    return 0;
}
