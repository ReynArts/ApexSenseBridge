#include "dualsense/Apex6TriggerEffect.h"

#include "dualsense/AdaptiveTriggerTranslation.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <string>
#include <vector>

namespace asb::dualsense {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr std::uint8_t kMaximumDrive = kApex6TriggerMaximumDrive;
constexpr std::uint8_t kNativeDrive = kApex6TriggerNativeMaximumDrive;
constexpr unsigned kMaximumBurstDrive = 255;
constexpr unsigned kZoneCount = 10;
constexpr double kZonesPerPosition = 10.0 / 256.0;
constexpr unsigned kAxisRange = 255;
constexpr unsigned kStrokeRange = 192;
constexpr double kDefaultLegacyFrequency = 85.0;

std::uint8_t positionFor(std::uint8_t zone) noexcept {
    return static_cast<std::uint8_t>((static_cast<unsigned>(zone) * 256U + 9U) / 10U);
}

double axisForStroke(unsigned stroke) noexcept {
    return static_cast<double>(
        (std::min)(kAxisRange, stroke * kAxisRange / kStrokeRange));
}

double zoneLevel(const std::array<std::uint8_t, 10>& strengths,
                 double position) noexcept {
    const double coordinate = position * kZonesPerPosition;
    const auto zone = static_cast<unsigned>(
        (std::clamp)(coordinate, 0.0, static_cast<double>(kZoneCount) - 0.001));
    const double level = strengths[zone];
    if (level == 0.0) return 0.0;
    const double offset = coordinate - (static_cast<double>(zone) + 0.5);
    if (offset < 0.0) {
        if (zone == 0) return level;
        const double neighbour = strengths[zone - 1];
        const double edge = neighbour > 0.0 ? (level + neighbour) / 2.0 : 0.0;
        return edge + (level - edge) * (offset + 0.5) / 0.5;
    }
    if (zone + 1 >= kZoneCount) return level;
    const double neighbour = strengths[zone + 1];
    const double edge = neighbour > 0.0 ? (level + neighbour) / 2.0 : 0.0;
    return level + (edge - level) * offset / 0.5;
}


double levelCurve(double level) noexcept {
    return level > 0.0 ? std::pow(level, kApex6TriggerLevelExponent) : 0.0;
}

double onset(double position, double start) noexcept {
    return (std::clamp)((position - start) / kApex6TriggerOnsetWidth, 0.0, 1.0);
}

unsigned burstDriveForForce(unsigned force) noexcept {
    if (force == 0) return 0;
    const double fraction = (std::clamp)(
        (static_cast<double>(force) - kApex6TriggerForcePerStrength) /
            (kApex6TriggerBurstFullForce - kApex6TriggerForcePerStrength), 0.0, 1.0);
    const double drive = kApex6TriggerBurstMinimumDrive +
        (static_cast<double>(kApex6TriggerBurstMaximumDrive) - kApex6TriggerBurstMinimumDrive) * fraction;
    return static_cast<unsigned>(std::lround(drive));
}

double impactLevel(const Apex6ImpactShape& shape, unsigned index) noexcept {
    const unsigned attack = shape.attackSamples;
    const unsigned hold = shape.holdSamples;
    const unsigned body = apex6ImpactBodySamples(shape);
    if (index < attack) {
        return (std::min)(1.0, static_cast<double>(index + 1) / static_cast<double>(attack));
    }
    if (index < attack + hold) return 1.0;
    if (index < body) {
        const double floorLevel = shape.tailSamples > 0 ? shape.tailLevel : 0.0;
        const double progress = static_cast<double>(index - attack - hold + 1) /
                                static_cast<double>(shape.releaseSamples);
        return 1.0 + (floorLevel - 1.0) * progress;
    }
    const unsigned tailIndex = index - body;
    if (tailIndex >= shape.tailSamples) return 0.0;
    const double end = std::exp(-kApex6TriggerTailDecayConstants);
    const double raw = std::exp(-kApex6TriggerTailDecayConstants *
                                static_cast<double>(tailIndex) /
                                static_cast<double>(shape.tailSamples));
    return shape.tailLevel * (raw - end) / (1.0 - end);
}

double segmentValue(const Apex6ImpactSegment& segment, unsigned index) noexcept {
    if (index < segment.startSample ||
        index >= static_cast<unsigned>(segment.startSample) + segment.lengthSamples) {
        return 0.0;
    }
    const double local = static_cast<double>(index - segment.startSample);
    double envelope = segment.riseSamples > 0.0
        ? 1.0 - std::exp(-local / segment.riseSamples) : 1.0;
    if (segment.decaySamples > 0.0 && local > segment.holdSamples) {
        envelope *= std::exp(-(local - segment.holdSamples) / segment.decaySamples);
    }
    return segment.amplitude * envelope *
           std::sin(2.0 * kPi * (segment.frequency * local / 1000.0 + segment.phase));
}

double shapeValue(const Apex6ImpactShape& shape, unsigned index) noexcept {
    if (shape.segmentCount != 0) {
        const auto count = (std::min)(static_cast<std::size_t>(shape.segmentCount),
                                      kApex6ImpactMaximumSegments);
        double value = 0.0;
        for (std::size_t segment = 0; segment < count; ++segment) {
            value += segmentValue(shape.segments[segment], index);
        }
        return (std::clamp)(value, -1.0, 1.0);
    }
    const unsigned body = apex6ImpactBodySamples(shape);
    const bool inTail = index >= body;
    const double frequency = inTail ? shape.tailFrequency : shape.frequency;
    const double local = static_cast<double>(inTail ? index - body : index);
    return std::sin(2.0 * kPi * frequency * local / 1000.0) * impactLevel(shape, index);
}

std::int8_t driveSample(double value) noexcept {
    return static_cast<std::int8_t>(std::clamp<std::int32_t>(
        static_cast<std::int32_t>(std::lround(value)), -kMaximumDrive, kMaximumDrive));
}

// A burst already at the 127 amplitude ceiling cannot get louder. Strengths
// above 100% (drive > 127) therefore extend the click's energy by stretching
// its hold/release timing (up to 2x at 200%): same peak, longer and stronger
// pulse. Strengths <= 100% keep the original shape.
Apex6ImpactShape stretchBurstShape(Apex6ImpactShape shape, double scale) noexcept {
    if (!(scale > 1.0)) return shape;
    const auto scaleSamples = [scale](std::uint16_t value) {
        const auto scaled = std::lround(static_cast<double>(value) * scale);
        return static_cast<std::uint16_t>((std::clamp)(
            scaled, 0L, static_cast<long>(65535U)));
    };
    if (shape.segmentCount == 0) {
        shape.holdSamples = scaleSamples(shape.holdSamples);
        shape.releaseSamples = scaleSamples(shape.releaseSamples);
        shape.tailSamples = scaleSamples(shape.tailSamples);
        return shape;
    }
    const auto count = (std::min)(
        static_cast<std::size_t>(shape.segmentCount), kApex6ImpactMaximumSegments);
    for (std::size_t index = 0; index < count; ++index) {
        auto& segment = shape.segments[index];
        segment.startSample = scaleSamples(segment.startSample);
        segment.lengthSamples = scaleSamples(segment.lengthSamples);
        segment.riseSamples *= scale;
        segment.holdSamples *= scale;
        segment.decaySamples *= scale;
    }
    return shape;
}

void startBurst(Apex6TriggerRenderState& state, const Apex6ImpactShape& shape,
                unsigned drive, double from = 0, double to = kAxisRange) noexcept {
    const unsigned total = apex6ImpactTotalSamples(shape);
    if (drive == 0 || total == 0) return;
    state.burstShape = shape;
    state.burstFrom = from;
    state.burstTo = to;
    state.burstDrive = static_cast<std::uint8_t>((std::min)(drive, kMaximumBurstDrive));
    state.burstElapsed = 0;
    state.burstLength = static_cast<std::uint16_t>((std::min)(total, 65535U));
    ++state.burstsStarted;
}

// Custom user-edited click strengths span 0..200%. Values above 100% already
// peak at the 127 amplitude limit, so they extend the click time instead.
void startCustomClickBurst(Apex6TriggerRenderState& state,
                           const Apex6ImpactShape& shape,
                           unsigned drive, double from = 0, double to = kAxisRange) noexcept {
    Apex6ImpactShape burstShape = shape;
    if (drive > kMaximumDrive) {
        const double scale = (std::min)(
            2.0, static_cast<double>(drive) / static_cast<double>(kMaximumDrive));
        burstShape = stretchBurstShape(shape, scale);
    }
    startBurst(state, burstShape, drive, from, to);
}

bool crossedBreakPoint(Apex6TriggerRenderState& state, double position,
                       double rearm, double trigger) noexcept {
    if (position <= rearm) state.armed = true;
    if (!state.hasPreviousPosition || !state.armed ||
        static_cast<double>(state.previousPosition) >= trigger || position < trigger) {
        return false;
    }
    state.armed = false;
    return true;
}

struct Envelope {
    double amplitude = 0.0;
    double frequency = kApex6TriggerCarrierFrequency;
    bool continuous = false;
};

std::int8_t sample(double& phase, double frequency, double amplitude) noexcept {
    const auto value = static_cast<std::int32_t>(
        std::lround(std::sin(phase * 2.0 * kPi) * amplitude));
    phase += frequency / 1000.0;
    phase -= std::floor(phase);
    return static_cast<std::int8_t>(std::clamp<std::int32_t>(
        value, -kMaximumDrive, kMaximumDrive));
}

// A pure sine below the trigger actuator's usable range (for example 11 Hz)
// moves too slowly to be felt strongly. Render low "vibration frequency"
// instead as amplitude modulation of the 85 Hz carrier: the trigger still
// receives full-strength carrier pulses at the selected rate (slower frequency
// = slower pulsing, not weaker vibration). At >= 85 Hz the plain sine is kept.
std::int8_t carrierModulatedSample(double& phase, double& carrierPhase,
                                    double frequency, double carrierFrequency,
                                    double amplitude) noexcept {
    const double modulation = 0.5 - 0.5 * std::cos(phase * 2.0 * kPi);
    const auto value = static_cast<std::int32_t>(std::lround(
        std::sin(carrierPhase * 2.0 * kPi) * amplitude * modulation));
    phase += frequency / 1000.0;
    phase -= std::floor(phase);
    carrierPhase += carrierFrequency / 1000.0;
    carrierPhase -= std::floor(carrierPhase);
    return static_cast<std::int8_t>(std::clamp<std::int32_t>(
        value, -kMaximumDrive, kMaximumDrive));
}

std::int8_t burstSample(Apex6TriggerRenderState& state) noexcept {
    const auto& shape = state.burstShape;
    const unsigned index = state.burstElapsed;
    const double value = shapeValue(shape, index) * state.burstDrive;
    if (index < apex6ImpactBodySamples(shape)) state.burstInFrame = true;
    ++state.burstElapsed;
    if (state.burstElapsed >= state.burstLength) {
        state.burstElapsed = 0;
        state.burstLength = 0;
    }
    return driveSample(value);
}

double pulseTrainDrive(double level) noexcept {
    if (level <= 1.0) return kApex6TriggerPulseTrainBaseDrive * level;
    return (std::min)(static_cast<double>(kMaximumDrive), kApex6TriggerPulseTrainBaseDrive +
                      kApex6TriggerPulseTrainDriveStep * (level - 1.0));
}

std::int8_t rhythmSample(const Apex6RhythmShape& shape, std::uint32_t elapsed,
                         double pulseDrive) noexcept {
    if (shape.periodSamples == 0) return 0;
    const unsigned cycle = elapsed % shape.periodSamples;
    double value = 0.0;
    if (shape.modulated) {
        const double mix = 0.5 - 0.5 * std::cos(
            2.0 * kPi * static_cast<double>(cycle) / static_cast<double>(shape.periodSamples));
        const double drive = shape.levelA + (shape.levelB - shape.levelA) * mix;
        value = std::sin(2.0 * kPi * shape.pulse.frequency *
                         static_cast<double>(elapsed % 1000000U) / 1000.0) * drive;
    } else {
        const unsigned total = apex6ImpactTotalSamples(shape.pulse);
        if (cycle >= shape.firstPulseOffset && cycle - shape.firstPulseOffset < total) {
            value = shapeValue(shape.pulse, cycle - shape.firstPulseOffset) * pulseDrive;
        }
        if (shape.secondPulseOffset != 0xFFFF && cycle >= shape.secondPulseOffset &&
            cycle - shape.secondPulseOffset < total) {
            value = shapeValue(shape.pulse, cycle - shape.secondPulseOffset) * pulseDrive;
        }
    }
    return driveSample(value);
}

Apex6TriggerEffect rhythmFromPeriodic(const PeriodicEmulation& periodic) noexcept {
    Apex6TriggerEffect result{};
    result.type = Apex6TriggerType::Rhythm;
    auto& rhythm = result.rhythm;
    rhythm.activeFrom = positionFor(static_cast<std::uint8_t>(periodic.firstZone));
    rhythm.activeTo = periodic.lastZone + 1U >= kZoneCount
        ? static_cast<std::uint8_t>(kAxisRange)
        : static_cast<std::uint8_t>(
              positionFor(static_cast<std::uint8_t>(periodic.lastZone + 1U)) - 1U);
    if (periodic.kind == PeriodicEmulation::Kind::Galloping) {
        const unsigned period = (std::max)(
            1U, static_cast<unsigned>(std::lround(1000.0 / periodic.frequency)));
        const unsigned slot = period / kApex6TriggerGallopSlots;
        rhythm.periodSamples = static_cast<std::uint16_t>(period);
        rhythm.firstPulseOffset = static_cast<std::uint16_t>(periodic.firstFoot * slot);
        rhythm.secondPulseOffset = static_cast<std::uint16_t>(periodic.secondFoot * slot);
        rhythm.pulse.holdSamples = kApex6TriggerGallopHoldSamples;
        rhythm.pulse.releaseSamples = kApex6TriggerGallopReleaseSamples;
        rhythm.drive = static_cast<std::uint8_t>(kApex6TriggerGallopDrive);
        return result;
    }
    rhythm.modulated = true;
    rhythm.periodSamples = static_cast<std::uint16_t>(
        (std::min)(periodic.periodTenths * 100U, 65535U));
    rhythm.pulse.frequency = periodic.frequency;
    rhythm.levelA = periodic.amplitudeA * kApex6TriggerMachineDrivePerLevel;
    rhythm.levelB = periodic.amplitudeB * kApex6TriggerMachineDrivePerLevel;
    return result;
}

} // namespace

std::optional<Apex6TriggerEffect> decodeApex6TriggerEffect(
    TriggerSide side, const std::array<std::uint8_t, 11>& bytes,
    std::uint8_t fallbackMotor, Apex6TriggerDecodeError* error) noexcept {
    if (error) *error = Apex6TriggerDecodeError::None;
    Apex6TriggerEffect result{};
    if (bytes[0] == 0 || bytes[0] == 0x05) return result;

    if (bytes[0] == 0x21 || bytes[0] == 0x26 || bytes[0] == 0x25 || bytes[0] == 0x22) {
        const auto mask = static_cast<std::uint16_t>(bytes[1]) |
                          (static_cast<std::uint16_t>(bytes[2]) << 8U);
        if ((mask & ~std::uint16_t{0x03FF}) != 0) {
            if (error) *error = Apex6TriggerDecodeError::InvalidParameters;
            return std::nullopt;
        }
        if (mask == 0 || (bytes[0] == 0x26 && bytes[9] == 0)) return result;
        auto first = 10U;
        auto last = 0U;
        auto active = 0U;
        for (unsigned zone = 0; zone < 10; ++zone) {
            if ((mask & (std::uint16_t{1} << zone)) == 0) continue;
            first = (std::min)(first, zone);
            last = zone;
            ++active;
        }
        result.startZone = static_cast<std::uint8_t>(first);
        result.endZone = static_cast<std::uint8_t>(last);
        if (bytes[0] == 0x25 || bytes[0] == 0x22) {
            const bool bow = bytes[0] == 0x22;
            const auto forcePair = static_cast<unsigned>(bytes[3]) |
                                   (static_cast<unsigned>(bytes[4]) << 8U);
            if (active != 2 || first >= last ||
                (bow && (last > 8 || (forcePair & ~0x3FU) != 0))) {
                if (error) *error = Apex6TriggerDecodeError::InvalidParameters;
                return std::nullopt;
            }
            result.type = bow ? Apex6TriggerType::Bow : Apex6TriggerType::Weapon;
            result.strength = static_cast<std::uint8_t>((bytes[3] & 0x07U) + 1U);
            if (bow) result.snapStrength = static_cast<std::uint8_t>(
                ((forcePair >> 3U) & 0x07U) + 1U);
            return result;
        }

        const auto packed = static_cast<std::uint32_t>(bytes[3]) |
                            (static_cast<std::uint32_t>(bytes[4]) << 8U) |
                            (static_cast<std::uint32_t>(bytes[5]) << 16U) |
                            (static_cast<std::uint32_t>(bytes[6]) << 24U);
        for (unsigned zone = 0; zone < 10; ++zone) {
            if ((mask & (std::uint16_t{1} << zone)) != 0) {
                result.zoneStrengths[zone] = static_cast<std::uint8_t>(
                    ((packed >> (zone * 3U)) & 0x07U) + 1U);
            }
        }
        if (bytes[0] == 0x26 && bytes[9] <= kApex6TriggerPulseTrainMaximumFrequency) {
            unsigned strongest = 0;
            for (const auto strength : result.zoneStrengths) {
                strongest = (std::max)(strongest, static_cast<unsigned>(strength));
            }
            result.type = Apex6TriggerType::Rhythm;
            auto& rhythm = result.rhythm;
            const unsigned period = (std::max)(
                1U, static_cast<unsigned>(std::lround(1000.0 / bytes[9])));
            Apex6ImpactShape pulse{};
            const unsigned fit = period * 7U / 10U;
            if (apex6ImpactTotalSamples(pulse) > fit) {
                const unsigned tail = pulse.attackSamples + pulse.releaseSamples;
                pulse.holdSamples = static_cast<std::uint16_t>(fit > tail + 4U ? fit - tail : 4U);
            }
            rhythm.pulse = pulse;
            rhythm.periodSamples = static_cast<std::uint16_t>(
                (std::max)(period, apex6ImpactTotalSamples(pulse)));
            rhythm.drive = static_cast<std::uint8_t>(std::lround(pulseTrainDrive(strongest)));
            rhythm.activeFrom = positionFor(result.startZone);
            rhythm.activeTo = last + 1U == kZoneCount ? kAxisRange
                : positionFor(static_cast<std::uint8_t>(last + 1U)) - 1U;
            rhythm.zoned = true;
            return result;
        }
        result.type = bytes[0] == 0x21
            ? Apex6TriggerType::Feedback : Apex6TriggerType::Vibration;
        result.frequency = bytes[0] == 0x26 ? bytes[9] : 0;
        return result;
    }

    if (bytes[0] == 0x23 || bytes[0] == 0x27) {
        if (const auto periodic = describePeriodicEmulation(bytes)) {
            return rhythmFromPeriodic(*periodic);
        }
    }

    const auto translated = translateAdaptiveTrigger(side, bytes, fallbackMotor);
    if (!translated) {
        if (error) *error = Apex6TriggerDecodeError::UnsupportedType;
        return std::nullopt;
    }
    if (translated->mode == TriggerMode::Normal) return result;
    result.type = Apex6TriggerType::Legacy;
    result.legacy = *translated;
    return result;
}

Apex6ImpactShape apex6KickdownClickShape() noexcept {
    Apex6ImpactShape shape{};
    shape.segmentCount = 3;
    // Crisp switch contact: a high-frequency tick with a very fast decay.
    shape.segments[0] = {
        160.0, 0.0, 2.2, 0.3, 3.5, 3.5, 0, 14,
    };
    // Button bottom-out and spring: a lower "thock" a few milliseconds later.
    shape.segments[1] = {
        82.0, 0.06, 2.2, 0.6, 11.0, 11.0, 5, 40,
    };
    // Short body resonance, like the switch housing settling.
    shape.segments[2] = {
        50.0, 0.0, 1.6, 0.8, 7.0, 14.0, 16, 36,
    };
    return shape;
}

Apex6ImpactShape apex6KickdownClickShapeForId(std::uint8_t shape) noexcept {
    switch (shape) {
    case 1:
        return Apex6ImpactShape{};
    case 2: {
        Apex6ImpactShape tick{};
        tick.frequency = 175.0;
        tick.attackSamples = 1;
        tick.holdSamples = 8;
        tick.releaseSamples = 5;
        return tick;
    }
    case 3: {
        Apex6ImpactShape soft{};
        soft.frequency = 58.0;
        soft.attackSamples = 2;
        soft.holdSamples = 32;
        soft.releaseSamples = 18;
        return soft;
    }
    case 4: {
        Apex6ImpactShape crisp{};
        crisp.frequency = 235.0;
        crisp.attackSamples = 1;
        crisp.holdSamples = 4;
        crisp.releaseSamples = 3;
        return crisp;
    }
    case 5: {
        Apex6ImpactShape thock{};
        thock.frequency = 66.0;
        thock.attackSamples = 2;
        thock.holdSamples = 24;
        thock.releaseSamples = 14;
        return thock;
    }
    case 6: {
        Apex6ImpactShape twice{};
        twice.segmentCount = 2;
        twice.segments[0] = {150.0, 0.0, 2.0, 0.2, 2.5, 2.5, 0, 12};
        twice.segments[1] = {88.0, 0.0, 2.4, 0.5, 8.0, 10.0, 14, 28};
        return twice;
    }
    case 7: {
        Apex6ImpactShape snap{};
        snap.frequency = 290.0;
        snap.attackSamples = 1;
        snap.holdSamples = 2;
        snap.releaseSamples = 2;
        return snap;
    }
    case 8: {
        Apex6ImpactShape knock{};
        knock.frequency = 104.0;
        knock.attackSamples = 1;
        knock.holdSamples = 14;
        knock.releaseSamples = 8;
        return knock;
    }
    case 9: {
        Apex6ImpactShape press{};
        press.frequency = 72.0;
        press.attackSamples = 4;
        press.holdSamples = 28;
        press.releaseSamples = 20;
        return press;
    }
    case 10: {
        Apex6ImpactShape clack{};
        clack.segmentCount = 2;
        clack.segments[0] = {195.0, 0.0, 2.0, 0.3, 4.0, 5.0, 0, 10};
        clack.segments[1] = {118.0, 0.0, 1.8, 0.8, 7.5, 11.0, 12, 28};
        return clack;
    }
    case 11: {
        Apex6ImpactShape pop{};
        pop.frequency = 132.0;
        pop.attackSamples = 1;
        pop.holdSamples = 7;
        pop.releaseSamples = 6;
        return pop;
    }
    default:
        return apex6KickdownClickShape();
    }
}

Apex6TriggerEffect makeApex6CustomFeedbackEffect(
    const Apex6KickdownCustomization& customization) noexcept {
    Apex6TriggerEffect effect{};
    effect.type = Apex6TriggerType::Feedback;
    effect.custom = customization;
    effect.restoreNativeFeedback = customization.restoreNative;
    effect.custom.enabled = !customization.restoreNative;
    return effect;
}

Apex6TriggerEffect makeApex6CustomTriggerProfileEffect(
    const Apex6TriggerCustomProfile& profile) noexcept {
    const auto& customization = profile.customization;
    if (customization.restoreNative) {
        Apex6TriggerEffect effect{};
        effect.custom = customization;
        effect.restoreNativeFeedback = true;
        effect.custom.enabled = false;
        return effect;
    }
    // Vibration boost is a plain multiplicative gain (100% = unchanged,
    // 1000% = x10) over the profile's medium band and click drives. Keeping it
    // multiplicative preserves the "Medium vibration" slider as a real strength
    // control even at high boost; the Feedback medium baseline is doubled
    // below so 35% + 1000% is already strong (70/96), while 80% reaches 96/96.
    // Low frequencies are handled separately in the renderer by an 85 Hz
    // carrier, so lowering the frequency no longer weakens the vibration.
    const auto applyVibrationBoost = [](Apex6KickdownCustomization custom) {
        const double boost = (std::clamp)(custom.vibrationBoost, 1.0, 10.0);
        if (boost <= 1.0) return custom;
        if (!custom.normalizedPower) custom.mediumDrive = (std::max)(0.0, custom.mediumDrive) * boost;
        custom.clickDrive = (std::max)(0.0, custom.clickDrive) * boost;
        for (auto& effect : custom.effects) {
            effect.drive = (std::max)(0.0, effect.drive) * boost;
        }
        for (auto& band : custom.vibrationBands) {
            if (!band.normalizedPower) band.mediumDrive = (std::max)(0.0, band.mediumDrive) * boost;
        }
        return custom;
    };
    if (profile.mode == 0x25) {
        // A recorded Weapon (shot) effect keeps its one-shot character: no
        // vibration band, only bursts at the configured positions.
        auto custom = applyVibrationBoost(customization);
        custom.startPercent = 0.0;
        custom.clickPercent = 100.0;
        custom.mediumDrive = 0.0;
        custom.frequency = kApex6TriggerCarrierFrequency;
        custom.restoreNative = false;
        custom.effectsSpecified = true;
        if (custom.effects.empty() && custom.clickDrive > 0.0) {
            Apex6CustomEffect shot{};
            shot.positionPercent = (std::clamp)(customization.clickPercent, 1.0, 100.0);
            shot.drive = custom.clickDrive;
            shot.shape = customization.shape;
            custom.effects.push_back(shot);
        }
        custom.clickDrive = 0.0;
        custom.shape = 0;
        Apex6TriggerEffect effect{};
        effect.type = Apex6TriggerType::Feedback;
        effect.custom = custom;
        effect.custom.enabled = true;
        return effect;
    }
    if (profile.mode == 0x22) {
        // Bow: preserve the native draw ramp + release burst, with the band,
        // draw strength and release character taken from the profile.
        auto custom = applyVibrationBoost(customization);
        custom.startPercent = (std::clamp)(custom.startPercent, 0.0, 99.0);
        custom.clickPercent = (std::clamp)(
            custom.clickPercent, custom.startPercent + 1.0, 100.0);
        const double mediumPercent = (std::clamp)(custom.mediumDrive * 10.0, 0.0, 300.0);
        const unsigned level = static_cast<unsigned>((std::clamp)(
            std::lround(mediumPercent / 300.0 * 8.0), 1L, 8L));
        if (!custom.normalizedPower) custom.mediumDrive = static_cast<double>(level) * kApex6TriggerBowDrivePerLevel;
        custom.frequency = (std::clamp)(custom.frequency, 1.0, 255.0);
        custom.restoreNative = false;
        custom.clickDrive = (std::clamp)(custom.clickDrive, 0.0, 255.0);
        Apex6TriggerEffect effect{};
        effect.type = Apex6TriggerType::Bow;
        effect.custom = custom;
        effect.custom.enabled = true;
        return effect;
    }
    if (profile.mode == 0x26) {
        // Vibration / Rhythm: keep the native effect type and only adjust the
        // active zone range, strength level and frequency. Editing the start
        // moves the range instead of replacing the recorded character.
        const auto custom = applyVibrationBoost(customization);
        const double startPercent = (std::clamp)(custom.startPercent, 0.0, 100.0);
        const double endPercent = (std::clamp)(custom.clickPercent, 0.0, 100.0);
        const double startPosition = startPercent * static_cast<double>(kAxisRange) / 100.0;
        const double endPosition = endPercent * static_cast<double>(kAxisRange) / 100.0;
        const double mediumPercent = (std::clamp)(custom.mediumDrive * 10.0, 0.0, 300.0);
        const unsigned level = custom.normalizedPower ? 8U : static_cast<unsigned>((std::clamp)(
            std::lround(mediumPercent / 300.0 * 8.0), 1L, 8L));
        std::array<std::uint8_t, kZoneCount> strengths{};
        unsigned first = kZoneCount;
        unsigned last = 0;
        bool any = false;
        for (unsigned zone = 0; zone < kZoneCount; ++zone) {
            const double center = (static_cast<double>(zone) + 0.5) *
                                  static_cast<double>(kAxisRange) / static_cast<double>(kZoneCount);
            if (center < startPosition || center > endPosition) continue;
            strengths[zone] = static_cast<std::uint8_t>(level);
            first = (std::min)(first, zone);
            last = zone;
            any = true;
        }
        if (!any) {
            const auto zone = static_cast<unsigned>((std::clamp)(
                static_cast<int>((startPosition + endPosition) * 0.5 /
                                 (static_cast<double>(kAxisRange) / static_cast<double>(kZoneCount))),
                0, static_cast<int>(kZoneCount) - 1));
            strengths[zone] = static_cast<std::uint8_t>(level);
            first = last = zone;
        }
        const double frequency = (std::clamp)(custom.frequency, 1.0, 255.0);
        Apex6TriggerEffect effect{};
        effect.zoneStrengths = strengths;
        // Keep the native zone edges and pulse waveform. Only override their peak.
        if (custom.normalizedPower) {
            effect.custom.normalizedPower = custom.normalizedPower;
            effect.custom.mediumDrive = custom.mediumDrive / level;
        }
        effect.startZone = static_cast<std::uint8_t>(first);
        effect.endZone = static_cast<std::uint8_t>(last);
        if (frequency <= static_cast<double>(kApex6TriggerPulseTrainMaximumFrequency)) {
            effect.type = Apex6TriggerType::Rhythm;
            auto& rhythm = effect.rhythm;
            const unsigned period = (std::max)(
                1U, static_cast<unsigned>(std::lround(1000.0 / frequency)));
            Apex6ImpactShape pulse{};
            const unsigned fit = period * 7U / 10U;
            if (apex6ImpactTotalSamples(pulse) > fit) {
                const unsigned tail = pulse.attackSamples + pulse.releaseSamples;
                pulse.holdSamples = static_cast<std::uint16_t>(
                    fit > tail + 4U ? fit - tail : 4U);
            }
            rhythm.pulse = pulse;
            rhythm.periodSamples = static_cast<std::uint16_t>((std::max)(
                period, apex6ImpactTotalSamples(pulse)));
            rhythm.drive = static_cast<std::uint8_t>(
                std::lround(pulseTrainDrive(static_cast<double>(level))));
            rhythm.activeFrom = positionFor(static_cast<std::uint8_t>(first));
            rhythm.activeTo = last + 1U >= kZoneCount ? kAxisRange
                : positionFor(static_cast<std::uint8_t>(last + 1U)) - 1U;
            rhythm.zoned = true;
            return effect;
        }
        effect.type = Apex6TriggerType::Vibration;
        effect.frequency = frequency;
        return effect;
    }
    // Feedback (0x21) and other recorded types use the custom kickdown
    // rendering (band + optional click effects).
    Apex6TriggerEffect effect{};
    effect.type = Apex6TriggerType::Feedback;
    effect.custom = applyVibrationBoost(customization);
    // Integer values keep the historical doubled baseline and boost. Explicit
    // percentages already refer to the full continuous drive, before step levels.
    auto& custom = effect.custom;
    if (!custom.normalizedPower) custom.mediumDrive *= 2.0;
    for (auto& band : custom.vibrationBands) {
        if (!band.normalizedPower) band.mediumDrive *= 2.0;
    }
    effect.restoreNativeFeedback = false;
    effect.custom.enabled = true;
    effect.custom.restoreNative = false;
    return effect;
}

bool applyApex6TriggerCustomProfiles(
    TriggerSide side, const std::array<std::uint8_t, 11>& bytes,
    Apex6TriggerEffect& effect,
    const std::vector<Apex6TriggerCustomProfile>& profiles) noexcept {
    if (profiles.empty()) return false;
    const auto mask = static_cast<std::uint16_t>(bytes[1]) |
                      (static_cast<std::uint16_t>(bytes[2]) << 8U);
    const auto packed = static_cast<std::uint32_t>(bytes[3]) |
                        (static_cast<std::uint32_t>(bytes[4]) << 8U) |
                        (static_cast<std::uint32_t>(bytes[5]) << 16U) |
                        (static_cast<std::uint32_t>(bytes[6]) << 24U);
    // A game's exact and catch-all mappings take priority. Global mappings
    // always match the complete recorded command, including the frequency.
    for (unsigned pass = 0; pass < 3; ++pass) {
        for (const auto& profile : profiles) {
            if (profile.globalEffect) {
                if (pass != 2 || *profile.globalEffect != bytes) continue;
            } else {
                if (pass != (profile.matchAnyFeedback ? 1U : 0U)) continue;
                if (profile.mode != bytes[0]) continue;
                if (!profile.matchAnyFeedback &&
                    (profile.mask != mask || profile.packed != packed)) continue;
            }
            if (!profile.matchAnyFeedback && profile.side && *profile.side != side) continue;
            if (profile.customization.restoreNative) {
                effect.custom = profile.customization;
                effect.restoreNativeFeedback = true;
                effect.custom.enabled = false;
                return true;
            }
            effect = makeApex6CustomTriggerProfileEffect(profile);
            return true;
        }
    }
    return false;
}

namespace {

std::string trimTriggerProfileValue(std::string value) {
    const auto first = std::find_if(value.begin(), value.end(), [](unsigned char ch) {
        return !std::isspace(ch);
    });
    const auto last = std::find_if(value.rbegin(), value.rend(), [](unsigned char ch) {
        return !std::isspace(ch);
    }).base();
    if (first >= last) return {};
    return std::string(first, last);
}

std::string lowerTriggerProfileKey(std::string key) {
    std::transform(key.begin(), key.end(), key.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return key;
}

bool parseTriggerProfileUnsigned(const std::string& value, unsigned long& result) {
    try {
        std::size_t parsed = 0;
        const auto number = std::stoul(value, &parsed, 0);
        if (parsed != value.size()) return false;
        result = number;
        return true;
    } catch (...) {
        return false;
    }
}

std::optional<std::uint8_t> triggerShapeFromName(std::string name) {
    name = lowerTriggerProfileKey(std::move(name));
    if (name == "button" || name == "0") return 0;
    if (name == "shot" || name == "weapon" || name == "1") return 1;
    if (name == "tick" || name == "2") return 2;
    if (name == "soft" || name == "3") return 3;
    if (name == "crisp" || name == "4") return 4;
    if (name == "thock" || name == "5") return 5;
    if (name == "double" || name == "6") return 6;
    if (name == "snap" || name == "7") return 7;
    if (name == "knock" || name == "8") return 8;
    if (name == "press" || name == "9") return 9;
    if (name == "clack" || name == "10") return 10;
    if (name == "pop" || name == "11") return 11;
    return std::nullopt;
}

bool parseTriggerEffectList(const std::string& value,
                            std::vector<Apex6CustomEffect>& effects,
                            std::string& error) {
    effects.clear();
    const auto trimmed = trimTriggerProfileValue(value);
    if (trimmed.empty()) return true;
    std::size_t offset = 0;
    while (offset <= trimmed.size()) {
        const auto separator = trimmed.find(';', offset);
        const auto item = trimTriggerProfileValue(trimmed.substr(
            offset, separator == std::string::npos ? std::string::npos : separator - offset));
        if (!item.empty()) {
            if (effects.size() >= kApex6CustomEffectMaximum) {
                error = "too many effects (maximum " +
                        std::to_string(kApex6CustomEffectMaximum) + ")";
                return false;
            }
            std::vector<std::string> parts;
            std::size_t partOffset = 0;
            while (partOffset <= item.size()) {
                const auto partSeparator = item.find(':', partOffset);
                parts.push_back(trimTriggerProfileValue(item.substr(
                    partOffset, partSeparator == std::string::npos
                        ? std::string::npos : partSeparator - partOffset)));
                if (partSeparator == std::string::npos) break;
                partOffset = partSeparator + 1;
            }
            const bool pressOnly = !parts.empty() && parts.back() == "down";
            if (pressOnly) parts.pop_back();
            if (parts.size() < 2 || parts.size() > 4) {
                error = "effect must be position:shape[:strength[:end]]";
                return false;
            }
            unsigned long position = 0;
            if (!parseTriggerProfileUnsigned(parts[0], position) || position > 100) {
                error = "invalid effect position";
                return false;
            }
            const auto shape = triggerShapeFromName(parts[1]);
            if (!shape) {
                error = "invalid effect shape";
                return false;
            }
            unsigned long strength = 100;
            if (parts.size() >= 3 &&
                (!parseTriggerProfileUnsigned(parts[2], strength) || strength > 200)) {
                error = "invalid effect strength";
                return false;
            }
            Apex6CustomEffect effect{};
            unsigned long end = 100;
            if (parts.size() == 4 && (!parseTriggerProfileUnsigned(parts[3], end) ||
                                      end > 100 || end <= position)) {
                error = "invalid effect end";
                return false;
            }
            effect.pressOnly = pressOnly;
            effect.endPercent = static_cast<double>(end);
            effect.positionPercent = (std::clamp)(position, 1UL, 100UL);
            effect.shape = *shape;
            effect.drive = (std::clamp)(strength, 0UL, 200UL) / 100.0 *
                           kApex6TriggerFeedbackKickdownBurstDrive;
            effects.push_back(effect);
        }
        if (separator == std::string::npos) break;
        offset = separator + 1;
    }
    return true;
}

// step duration (ms):loop:smooth;level (%):Hz;...  Each render block is 8 ms.
bool parseVibrationRhythm(const std::string& value, Apex6VibrationRhythm& result) {
    Apex6VibrationRhythm rhythm;
    std::istringstream input(value);
    char separator;
    unsigned loop, smooth;
    if (!(input >> rhythm.stepMs >> separator) || separator != ':' ||
        !(input >> loop >> separator) || separator != ':' || !(input >> smooth) ||
        rhythm.stepMs < 24 || rhythm.stepMs > 480 || rhythm.stepMs % 8 != 0 ||
        loop > 1 || smooth > 1) return false;
    rhythm.loop = loop != 0;
    rhythm.smooth = smooth != 0;
    while (input >> separator) {
        Apex6VibrationRhythm::Step step{};
        if (separator != ';' || rhythm.steps.size() >= 16 ||
            !(input >> step.level >> separator) || separator != ':' ||
            !(input >> step.frequency) || step.level > 100 ||
            step.frequency < 1 || step.frequency > 180) return false;
        rhythm.steps.push_back(step);
    }
    if (!input.eof() || rhythm.steps.size() < 2) return false;
    result = std::move(rhythm);
    return true;
}

bool parseVibrationStrength(const std::string& value, double& drive,
                            bool& normalizedPower) {
    unsigned long number = 0;
    if (!value.empty() && value.back() == '%') {
        if (!parseTriggerProfileUnsigned(value.substr(0, value.size() - 1), number) || number > 100)
            return false;
        normalizedPower = true;
        drive = number * kApex6TriggerNativeMaximumDrive / 100.0;
    } else {
        if (!parseTriggerProfileUnsigned(value, number) || number > 400) return false;
        normalizedPower = false;
        drive = number / 100.0 * kApex6TriggerFeedbackKickdownMediumDrive;
    }
    return true;
}

bool parseVibrationBandList(const std::string& value,
                            std::vector<Apex6VibrationBand>& bands,
                            std::string& error) {
    bands.clear();
    const auto trimmed = trimTriggerProfileValue(value);
    if (trimmed.empty()) return true;
    std::size_t offset = 0;
    while (offset <= trimmed.size()) {
        const auto separator = trimmed.find(';', offset);
        auto item = trimTriggerProfileValue(trimmed.substr(
            offset, separator == std::string::npos ? std::string::npos : separator - offset));
        if (!item.empty()) {
            if (bands.size() >= 16) {
                error = "too many vibration segments (maximum 16)";
                return false;
            }
            Apex6VibrationBand band{};
            // Optional per-zone sequence. Pipes protect the outer list's semicolons.
            const auto marker = item.find('@');
            if (marker != std::string::npos) {
                auto encoded = item.substr(marker + 1);
                item.resize(marker);
                std::replace(encoded.begin(), encoded.end(), '|', ';');
                if (!parseVibrationRhythm(encoded, band.rhythm)) {
                    error = "invalid vibration segment rhythm";
                    return false;
                }
            }
            std::vector<std::string> parts;
            std::size_t partOffset = 0;
            while (partOffset <= item.size()) {
                const auto partSeparator = item.find(':', partOffset);
                parts.push_back(trimTriggerProfileValue(item.substr(
                    partOffset, partSeparator == std::string::npos
                        ? std::string::npos : partSeparator - partOffset)));
                if (partSeparator == std::string::npos) break;
                partOffset = partSeparator + 1;
            }
            const bool pressOnly = !parts.empty() && parts.back() == "down";
            if (pressOnly) parts.pop_back();
            if (parts.size() != 4 && parts.size() != 5) {
                error = "vibration segment must be start:end:medium:frequency[:curve]";
                return false;
            }
            unsigned long start = 0, end = 0, frequency = 0;
            if (!parseTriggerProfileUnsigned(parts[0], start) || start > 99 ||
                !parseTriggerProfileUnsigned(parts[1], end) || end < 1 || end > 100 ||
                start >= end ||
                !parseVibrationStrength(parts[2], band.mediumDrive, band.normalizedPower) ||
                !parseTriggerProfileUnsigned(parts[3], frequency) ||
                frequency < 1 || frequency > 255) {
                error = "invalid vibration segment";
                return false;
            }
            if (parts.size() == 5) {
                if (parts[4] == "resistance") band.curve = Apex6VibrationBand::Curve::Resistance;
                else if (parts[4] == "bow") band.curve = Apex6VibrationBand::Curve::Bow;
                else if (parts[4] == "pulsation") band.curve = Apex6VibrationBand::Curve::Pulse;
                else { error = "invalid vibration curve"; return false; }
            }
            band.pressOnly = pressOnly;
            band.startPercent = static_cast<double>(start);
            band.endPercent = static_cast<double>(end);
            band.frequency = static_cast<double>(frequency);
            bands.push_back(band);
        }
        if (separator == std::string::npos) break;
        offset = separator + 1;
    }
    return true;
}

bool parseWeaponPresetList(const std::string& value,
                           std::vector<Apex6WeaponPresetSetting>& presets,
                           std::string& error) {
    presets.clear();
    const auto trimmed = trimTriggerProfileValue(value);
    if (trimmed.empty()) return true;
    std::size_t offset = 0;
    while (offset <= trimmed.size()) {
        const auto separator = trimmed.find(';', offset);
        const auto item = trimTriggerProfileValue(trimmed.substr(
            offset, separator == std::string::npos ? std::string::npos : separator - offset));
        if (!item.empty()) {
            if (presets.size() >= 8) {
                error = "too many weapon presets (maximum 8)";
                return false;
            }
            std::vector<std::string> parts;
            std::size_t partOffset = 0;
            while (partOffset <= item.size()) {
                const auto partSeparator = item.find(':', partOffset);
                parts.push_back(trimTriggerProfileValue(item.substr(
                    partOffset, partSeparator == std::string::npos
                        ? std::string::npos : partSeparator - partOffset)));
                if (partSeparator == std::string::npos) break;
                partOffset = partSeparator + 1;
            }
            const bool pressOnly = !parts.empty() && parts.back() == "down";
            if (pressOnly) parts.pop_back();
            if (parts.size() < 3 || parts.size() > 6) {
                error = "weapon preset must be name:level:start[:strength:period[:end]]";
                return false;
            }
            const auto preset = apex6WeaponPresetFromName(parts[0]);
            unsigned long level = 0, start = 0, strength = 0, period = 0, end = 255;
            if (!preset ||
                !parseTriggerProfileUnsigned(parts[1], level) || level < 1 || level > 4 ||
                !parseTriggerProfileUnsigned(parts[2], start) || start > 255 ||
                (parts.size() == 6 && (!parseTriggerProfileUnsigned(parts[5], end) ||
                                       end <= start || end > 255)) ||
                (parts.size() >= 4 &&
                 (!parseTriggerProfileUnsigned(parts[3], strength) ||
                  strength > 200)) ||
                (parts.size() >= 5 &&
                 (!parseTriggerProfileUnsigned(parts[4], period) ||
                  period > 200))) {
                error = "invalid weapon preset";
                return false;
            }
            Apex6WeaponPresetSetting setting{};
            setting.pressOnly = pressOnly;
            setting.preset = static_cast<std::uint8_t>(*preset);
            setting.level = static_cast<std::uint8_t>(level);
            setting.start = static_cast<std::uint8_t>(start);
            setting.end = static_cast<std::uint8_t>(end);
            setting.strengthPercent = static_cast<std::uint8_t>(strength);
            setting.periodPercent = static_cast<std::uint8_t>(period);
            presets.push_back(setting);
        }
        if (separator == std::string::npos) break;
        offset = separator + 1;
    }
    return true;
}

} // namespace

std::vector<Apex6TriggerCustomProfile> loadApex6TriggerProfiles(
    const std::string& path, std::string& error) {
    error.clear();
    std::vector<Apex6TriggerCustomProfile> profiles;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return profiles;
    std::ifstream input(path);
    if (!input) {
        error = "Cannot open trigger profile file: " + path;
        return profiles;
    }

    Apex6TriggerCustomProfile current{};
    std::string effectId;
    bool inSection = false;
    bool hasData = false;
    std::string line;
    unsigned long lineNumber = 0;
    std::string pendingError;
    const auto finish = [&]() {
        if (!hasData) return;
        if (current.mode != 0x21 && current.mode != 0x22 && current.mode != 0x23 &&
            current.mode != 0x25 && current.mode != 0x26 && current.mode != 0x27) {
            if (pendingError.empty()) pendingError = "mode must be a supported trigger effect type";
        }
        if (current.globalEffect) {
            std::istringstream inputId(effectId);
            for (auto& byte : *current.globalEffect) {
                unsigned value;
                if (!(inputId >> std::hex >> value) || value > 255) {
                    pendingError = "invalid global effect ID";
                    break;
                }
                byte = static_cast<std::uint8_t>(value);
            }
            std::string extra;
            if (inputId >> extra || current.globalEffect->front() != current.mode)
                pendingError = "invalid global effect ID";
        }
        effectId.clear();
        if (current.mask == 0 && !current.matchAnyFeedback) {
            if (pendingError.empty()) pendingError = "mask is required";
        }
        if (current.customization.startPercent >= current.customization.clickPercent) {
            if (pendingError.empty()) pendingError = "start must be below click";
        }
        if (pendingError.empty()) {
            profiles.push_back(current);
        }
        current = {};
        hasData = false;
    };

    while (std::getline(input, line)) {
        ++lineNumber;
        if (lineNumber == 1 && line.size() >= 3 &&
            static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB &&
            static_cast<unsigned char>(line[2]) == 0xBF) {
            line.erase(0, 3);
        }
        const auto trimmed = trimTriggerProfileValue(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') continue;
        if (trimmed == "[profile]") {
            finish();
            inSection = true;
            continue;
        }
        if (!inSection) continue;
        const auto separator = trimmed.find('=');
        if (separator == std::string::npos) {
            if (pendingError.empty()) pendingError = "invalid line " + std::to_string(lineNumber);
            continue;
        }
        const auto key = lowerTriggerProfileKey(trimTriggerProfileValue(trimmed.substr(0, separator)));
        const auto value = trimTriggerProfileValue(trimmed.substr(separator + 1));
        unsigned long number = 0;
        hasData = true;
        if (key == "side") {
            const auto lower = lowerTriggerProfileKey(value);
            if (lower == "rt" || lower == "right" || lower == "r2") {
                current.side = TriggerSide::Right;
            } else if (lower == "lt" || lower == "left" || lower == "l2") {
                current.side = TriggerSide::Left;
            } else if (lower == "any" || lower.empty()) {
                current.side.reset();
            } else if (pendingError.empty()) {
                pendingError = "invalid side on line " + std::to_string(lineNumber);
            }
        } else if (key == "mode") {
            if (!parseTriggerProfileUnsigned(value, number) || number > 0xFF) {
                if (pendingError.empty()) pendingError = "invalid mode on line " + std::to_string(lineNumber);
            } else {
                current.mode = static_cast<std::uint8_t>(number);
            }
        } else if (key == "mask") {
            if (!parseTriggerProfileUnsigned(value, number) || number > 0x3FF) {
                if (pendingError.empty()) pendingError = "invalid mask on line " + std::to_string(lineNumber);
            } else {
                current.mask = static_cast<std::uint16_t>(number);
            }
        } else if (key == "packed") {
            if (!parseTriggerProfileUnsigned(value, number) || number > 0xFFFFFFFFUL) {
                if (pendingError.empty()) pendingError = "invalid packed mask on line " + std::to_string(lineNumber);
            } else {
                current.packed = static_cast<std::uint32_t>(number);
            }
        } else if (key == "game") {
            current.game = value;
        } else if (key == "name") {
            current.name = value;
        } else if (key == "effect_id") {
            effectId = value;
        } else if (key == "global") {
            if (value == "1") current.globalEffect.emplace();
            else if (value == "0") current.globalEffect.reset();
            else pendingError = "invalid global flag";
        } else if (key == "match") {
            const auto lower = lowerTriggerProfileKey(value);
            if (lower == "any" || lower == "all" || lower == "both" || lower == "feedback") {
                current.matchAnyFeedback = true;
            } else if (lower == "exact" || lower == "raw" || lower == "trigger") {
                current.matchAnyFeedback = false;
            } else if (pendingError.empty()) {
                pendingError = "invalid match on line " + std::to_string(lineNumber);
            }
        } else if (key == "effects") {
            std::string effectsError;
            if (!parseTriggerEffectList(value, current.customization.effects,
                                        effectsError)) {
                if (pendingError.empty()) {
                    pendingError = effectsError + " on line " + std::to_string(lineNumber);
                }
            } else {
                current.customization.effectsSpecified = true;
            }
        } else if (key == "restore") {
            const auto lower = lowerTriggerProfileKey(value);
            if (lower == "native" || lower == "original" || lower == "game") {
                current.customization.restoreNative = true;
                current.matchAnyFeedback = true;
            } else if (lower == "custom" || lower == "off" || lower == "none") {
                current.customization.restoreNative = false;
            } else if (pendingError.empty()) {
                pendingError = "invalid restore on line " + std::to_string(lineNumber);
            }
        } else if (key == "vibration_boost" || key == "vibration_gain") {
            if (!parseTriggerProfileUnsigned(value, number) || number < 100 || number > 1000) {
                if (pendingError.empty())
                    pendingError = "invalid vibration_boost on line " + std::to_string(lineNumber);
            } else {
                current.customization.vibrationBoost = static_cast<double>(number) / 100.0;
            }
        } else if (key == "vibration_rhythm") {
            if (!parseVibrationRhythm(value, current.customization.vibrationRhythm) &&
                pendingError.empty())
                pendingError = "invalid vibration_rhythm on line " + std::to_string(lineNumber);
        } else if (key == "vibration_segments" || key == "vibration_bands") {
            std::string bandError;
            if (!parseVibrationBandList(value, current.customization.vibrationBands,
                                        bandError)) {
                if (pendingError.empty())
                    pendingError = bandError + " on line " + std::to_string(lineNumber);
            }
            current.customization.vibrationBandsSpecified = true;
        } else if (key == "weapon_presets" || key == "weapon_effects") {
            std::string presetError;
            if (!parseWeaponPresetList(value, current.customization.weaponPresets,
                                       presetError)) {
                if (pendingError.empty())
                    pendingError = presetError + " on line " + std::to_string(lineNumber);
            }
        } else if (key == "medium") {
            if (!parseVibrationStrength(value, current.customization.mediumDrive,
                                       current.customization.normalizedPower) && pendingError.empty())
                pendingError = "invalid medium on line " + std::to_string(lineNumber);
        } else if (key == "start" || key == "click" || key == "end" ||
                   key == "burst" || key == "frequency") {
            if (!parseTriggerProfileUnsigned(value, number)) {
                if (pendingError.empty()) pendingError = "invalid " + key + " on line " + std::to_string(lineNumber);
                continue;
            }
            if (key == "start") {
                current.customization.startPercent = (std::clamp)(number, 0UL, 99UL);
            } else if (key == "click" || key == "end") {
                current.customization.clickPercent = (std::clamp)(number, 1UL, 100UL);
            } else if (key == "burst") {
                current.customization.clickDrive = (std::clamp)(number, 0UL, 200UL) / 100.0 *
                                                   kApex6TriggerFeedbackKickdownBurstDrive;
            } else {
                current.customization.frequency = (std::clamp)(number, 1UL, 255UL);
            }
        } else if (key == "shape") {
            const auto shape = triggerShapeFromName(value);
            if (!shape) {
                if (pendingError.empty()) pendingError = "invalid shape on line " + std::to_string(lineNumber);
            } else {
                current.customization.shape = *shape;
            }
        }
    }
    finish();
    if (!pendingError.empty()) {
        error = pendingError + " (" + path + ")";
    }
    return profiles;
}

std::array<std::int8_t, 8> renderApex6TriggerEffect(
    const Apex6TriggerEffect& effect, std::uint8_t position,
    Apex6TriggerRenderState& state,
    std::optional<std::uint64_t> sampleOffset, int peakLimit) noexcept {
    std::array<std::int8_t, 8> output{};
    Envelope envelope;
    const auto* rhythm = &effect.custom.vibrationRhythm;
    unsigned vibrationSlot = 0;
    double rhythmDrive = effect.rhythm.drive;
    // Detailed native weapon presets overlaid on a custom Feedback profile:
    // Impact presets use the shared burst state (incl. multi-segment waveforms
    // and the sniper tail); train presets drive the Rhythm renderer state.
    Apex6RhythmShape nativeTrainShape{};
    const Apex6RhythmShape* nativeTrain = nullptr;
    double nativeTrainDrive = 0.0;
    state.burstInFrame = false;
    const double current = position;
    // Ignore sensor jitter while holding. Once released, a partial squeeze
    // cannot retrigger a down-only layer until the trigger reaches rest.
    const bool atRest = current < kApex6TriggerContinuousReleasePosition;
    if (atRest) {
        state.pressPeak = 0;
        state.returning = false;
    } else {
        state.pressPeak = (std::max)(state.pressPeak, position);
        if (position + 4 <= state.pressPeak) state.returning = true;
    }
    if (state.burstLength && (current < state.burstFrom || current > state.burstTo))
        state.burstLength = 0;

    switch (effect.type) {
    case Apex6TriggerType::Off:
        break;
    case Apex6TriggerType::Feedback:
    {
        if (effect.custom.enabled) {
            const double click = (std::clamp)(effect.custom.clickPercent, 0.0, 100.0) *
                                 static_cast<double>(kAxisRange) / 100.0;
            const double start = (std::clamp)(effect.custom.startPercent, 0.0, 100.0) *
                                 static_cast<double>(kAxisRange) / 100.0;
            envelope.continuous = true;
            if (!effect.custom.vibrationBands.empty()) {
                // Multi-section vibration: each section owns its start/end,
                // strength and frequency. Adjacent sections meet at their
                // boundary; if two overlap, the stronger one is heard.
                double bandAmplitude = 0.0;
                double bandFrequency = effect.custom.frequency;
                unsigned bandIndex = 0;
                for (const auto& band : effect.custom.vibrationBands) {
                    if (bandIndex >= 16) break;
                    const auto bowBit = 1U << (16 + bandIndex++);
                    const double bandStart =
                        (std::clamp)(band.startPercent, 0.0, 100.0) *
                        static_cast<double>(kAxisRange) / 100.0;
                    const double bandEnd =
                        (std::clamp)(band.endPercent, 0.0, 100.0) *
                        static_cast<double>(kAxisRange) / 100.0;
                    if (band.pressOnly) {
                        if (atRest) state.customEffectArmed |= bowBit;
                        if (state.returning || (bandEnd < kAxisRange &&
                            current < bandEnd && state.pressPeak >= bandEnd)) continue;
                    }
                    // "End vibration" at 100% includes the fully pressed 255;
                    // sections ending below 100% stop before the end.
                    const bool inside = current >= bandStart &&
                        (current < bandEnd ||
                         (bandEnd >= static_cast<double>(kAxisRange) &&
                          current <= static_cast<double>(kAxisRange)));
                    using Curve = Apex6VibrationBand::Curve;
                    if (band.curve == Curve::Bow) {
                        if (current <= (std::max)(bandStart, bandEnd - kApex6TriggerFeedbackKickdownRearmMargin))
                            state.customEffectArmed |= bowBit;
                        if (state.hasPreviousPosition && state.previousPosition < bandEnd &&
                            current >= bandEnd && (state.customEffectArmed & bowBit)) {
                            state.customEffectArmed &= ~bowBit;
                            startCustomClickBurst(state, apex6KickdownClickShapeForId(1),
                                static_cast<unsigned>((std::clamp)(band.mediumDrive * 127.0 / 48.0, 0.0, 255.0)));
                        }
                    }
                    if (!inside || bandEnd <= bandStart) continue;
                    double amplitude = (std::max)(0.0, band.mediumDrive);
                    const double travel = (current - bandStart) / (bandEnd - bandStart);
                    if (band.curve == Curve::Resistance)
                        amplitude *= (std::min)(1.0, (1.0 + std::floor(travel * 9.0)) / 9.0);
                    if (band.curve == Curve::Bow)
                        amplitude *= travel;
                    if (amplitude > bandAmplitude) {
                        bandAmplitude = amplitude;
                        bandFrequency = band.frequency;
                        // Built-in modes have their own rate. Only ordinary
                        // vibration zones follow a user-drawn sequence.
                        const bool ownRhythm = !band.rhythm.steps.empty();
                        vibrationSlot = ownRhythm ? bandIndex : 0;
                        rhythm = band.curve != Curve::Flat ? nullptr :
                            (ownRhythm ? &band.rhythm : &effect.custom.vibrationRhythm);
                    }
                }
                envelope.amplitude = bandAmplitude;
                if (bandAmplitude > 0.0) {
                    envelope.frequency =
                        (std::clamp)(bandFrequency, 1.0, 255.0);
                }
            } else if (effect.custom.vibrationBandsSpecified) {
                // The editor saved an explicitly empty vibration section list:
                // no band at all (weapon presets / click effects may still play).
                envelope.amplitude = 0.0;
            } else {
                // "End vibration" at 100% must include the fully pressed position
                // (255): otherwise the band switches off exactly when the trigger
                // bottoms out. A band ending below 100% still stops before the end.
                const bool insideBand = current >= start &&
                    (current < click ||
                     (click >= static_cast<double>(kAxisRange) && current <= static_cast<double>(kAxisRange)));
                envelope.amplitude = insideBand
                    ? (std::max)(0.0, effect.custom.mediumDrive) : 0.0;
                if (effect.custom.frequency > 0.0) {
                    envelope.frequency = (std::clamp)(effect.custom.frequency, 1.0, 255.0);
                }
            }
            if (effect.custom.effectsSpecified) {
                const auto count = (std::min)(
                    effect.custom.effects.size(), kApex6CustomEffectMaximum);
                double earliest = start;
                for (std::size_t index = 0; index < count; ++index) {
                    const auto position = (std::clamp)(
                        effect.custom.effects[index].positionPercent, 0.0, 100.0) *
                        static_cast<double>(kAxisRange) / 100.0;
                    if (position > 0.0) earliest = (std::min)(earliest, position);
                }
                const double effectRearm =
                    (std::max)(0.0, earliest - kApex6TriggerFeedbackKickdownRearmMargin);
                if (current <= effectRearm) state.customEffectArmed |= 0xFFU;
                for (std::size_t index = 0; index < count; ++index) {
                    const auto& item = effect.custom.effects[index];
                    const double trigger = (std::clamp)(item.positionPercent, 0.0, 100.0) *
                                           static_cast<double>(kAxisRange) / 100.0;
                    if (trigger <= 0.0 || (item.pressOnly && state.returning)) continue;
                    const std::uint32_t bit = 1U << index;
                    if (item.pressOnly && atRest) state.customEffectArmed |= bit;
                    const double limit = item.endPercent * kAxisRange / 100.0;
                    if (limit < kAxisRange && current <= (std::max)(0.0,
                            trigger - kApex6TriggerFeedbackKickdownRearmMargin))
                        state.customEffectArmed |= bit;
                    if (!state.hasPreviousPosition ||
                        (state.customEffectArmed & bit) == 0 ||
                        static_cast<double>(state.previousPosition) >= trigger ||
                        current < trigger || current > limit) {
                        continue;
                    }
                    state.customEffectArmed &= ~bit;
                    startCustomClickBurst(state, apex6KickdownClickShapeForId(item.shape),
                                          static_cast<unsigned>((std::clamp)(item.drive, 0.0, 255.0)),
                                          limit < kAxisRange ? trigger : 0.0, limit);
                }
            } else {
                const double rearm =
                    (std::max)(0.0, start - kApex6TriggerFeedbackKickdownRearmMargin);
                if (crossedBreakPoint(state, current, rearm, click)) {
                    startCustomClickBurst(state, apex6KickdownClickShapeForId(effect.custom.shape),
                                          static_cast<unsigned>((std::clamp)(
                                              effect.custom.clickDrive, 0.0, 255.0)));
                }
            }
            // Detailed native APEX 6 weapon presets from Controller Test:
            // same makeApex6WeaponPreset table/waveforms/drives. Impact presets
            // (pistol, shotgun, sniper echo, sword...) use the shared burst
            // path; train presets (machinegun/rifle/smg/lmg) use Rhythm state.
            unsigned slot = 0, playingSlot = 0;
            for (const auto& setting : effect.custom.weaponPresets) {
                if (slot >= 8) break;
                ++slot;
                const auto bit = 1U << (7 + slot);
                if (setting.pressOnly) {
                    if (atRest) state.customEffectArmed |= bit;
                    if (state.returning || state.pressPeak > setting.end) continue;
                }
                auto native = makeApex6WeaponPreset(
                    static_cast<Apex6WeaponPreset>(setting.preset),
                    setting.level, setting.start);
                if (setting.strengthPercent > 0) {
                    // Strength slider: relative to the native fullDrive (level 4
                    // waveform/scale), e.g. 50/70/85/100% equals levels 1..4.
                    const auto full = makeApex6WeaponPreset(
                        static_cast<Apex6WeaponPreset>(setting.preset), 4, setting.start);
                    const unsigned fullDrive = full.type == Apex6TriggerType::Rhythm
                        ? full.rhythm.drive : full.impactDrive;
                    const unsigned scaled = (std::min)(255U, static_cast<unsigned>(
                        std::lround(static_cast<double>(fullDrive) *
                            (std::clamp)(static_cast<unsigned>(setting.strengthPercent), 25U, 200U) / 100.0)));
                    native = full;
                    if (native.type == Apex6TriggerType::Rhythm) native.rhythm.drive = static_cast<std::uint8_t>(scaled);
                    else native.impactDrive = static_cast<std::uint8_t>(scaled);
                }
                if (native.type == Apex6TriggerType::Rhythm && setting.periodPercent > 0) {
                    const unsigned minPeriod = apex6ImpactTotalSamples(native.rhythm.pulse);
                    const unsigned scaledPeriod = static_cast<unsigned>(std::lround(
                        static_cast<double>(native.rhythm.periodSamples) *
                        (std::clamp)(static_cast<unsigned>(setting.periodPercent), 25U, 200U) / 100.0));
                    native.rhythm.periodSamples = static_cast<std::uint16_t>(
                        (std::max)(minPeriod, (std::min)(scaledPeriod, 65535U)));
                }
                if (native.type == Apex6TriggerType::Rhythm) {
                    if (setting.pressOnly && atRest) continue;
                    const double from = native.rhythm.activeFrom;
                    const bool legacyMargin = setting.end == kAxisRange && state.trainSlot == slot &&
                        current + kApex6TriggerRhythmReleaseMargin >= from;
                    if ((current >= from || legacyMargin) && current <= setting.end) {
                        playingSlot = slot;
                        nativeTrainShape = native.rhythm;
                        nativeTrain = &nativeTrainShape;
                        nativeTrainDrive = native.rhythm.drive;
                    }
                } else if (native.type == Apex6TriggerType::Impact) {
                    const auto trigger = (std::max)(1U, static_cast<unsigned>(native.triggerPosition));
                    if (current <= native.rearmPosition) state.customEffectArmed |= bit;
                    if (state.hasPreviousPosition && (state.customEffectArmed & bit) &&
                        state.previousPosition < trigger && current >= trigger && current <= setting.end) {
                        state.customEffectArmed &= ~bit;
                        startBurst(state, native.impact, native.impactDrive,
                                   setting.end < kAxisRange ? trigger : 0, setting.end);
                    }
                }
            }
            if (state.trainSlot != playingSlot) state.trainElapsed = 0;
            state.trainSlot = playingSlot;
            state.trainActive = playingSlot != 0;
            break;
        }
        // Baseline is the game's own Feedback effect: zone strength drives the
        // carrier, with no synthetic vibration band or click. Custom profiles
        // (saved per game and trigger) are what opt into the kickdown rendering.
        envelope.amplitude = kApex6TriggerFeedbackDrivePerLevel * levelCurve(
                             zoneLevel(effect.zoneStrengths, current));
    }
        envelope.continuous = true;
        break;
    case Apex6TriggerType::Vibration:
        envelope.continuous = true;
        if (effect.detent) {
            const double detentStart = (std::max)(
                kApex6TriggerDetentMinimumPosition, static_cast<double>(positionFor(effect.startZone)));
            const bool installedWhilePressed =
                state.detentPending && current >= kApex6TriggerDetentMinimumPosition;
            if (installedWhilePressed) state.detentPending = false;
            if (crossedBreakPoint(
                    state, current, (std::max)(0.0, detentStart - kApex6TriggerDetentRearmMargin),
                    detentStart) || installedWhilePressed) {
                unsigned strongest = 0;
                for (const auto strength : effect.zoneStrengths) {
                    strongest = (std::max)(strongest, static_cast<unsigned>(strength));
                }
                Apex6ImpactShape shape{};
                shape.holdSamples = kApex6TriggerDetentHoldSamples;
                shape.releaseSamples = kApex6TriggerDetentReleaseSamples;
                startBurst(state, shape, (std::min)(
                    kApex6TriggerDetentMaximumDrive,
                    kApex6TriggerDetentBaseDrive + kApex6TriggerDetentDrivePerStrength * strongest));
            }
        }
        if (effect.frequency == 0) break;
        envelope.amplitude = (effect.custom.normalizedPower ? effect.custom.mediumDrive :
            kApex6TriggerVibrationDrivePerLevel) * levelCurve(zoneLevel(effect.zoneStrengths, current));
        envelope.frequency = effect.frequency;
        break;
    case Apex6TriggerType::Weapon: {
        const double start = positionFor(effect.startZone);
        const double end = positionFor(effect.endZone);
        if (crossedBreakPoint(state, current, start + kApex6TriggerRearmMargin, end)) {
            startBurst(state, Apex6ImpactShape{}, burstDriveForForce(
                static_cast<unsigned>(effect.strength) * kApex6TriggerForcePerStrength));
        }
        break;
    }
    case Apex6TriggerType::Bow: {
        if (effect.custom.enabled) {
            const auto& custom = effect.custom;
            const double start = (std::clamp)(custom.startPercent, 0.0, 100.0) *
                                 static_cast<double>(kAxisRange) / 100.0;
            const double end = (std::max)(
                start + 1.0,
                (std::clamp)(custom.clickPercent, 0.0, 100.0) *
                    static_cast<double>(kAxisRange) / 100.0);
            double snapPosition = end;
            double snapDrive = custom.clickDrive;
            std::uint8_t snapShape = custom.shape;
            if (!custom.effects.empty()) {
                const auto& snap = custom.effects.front();
                snapPosition = (std::clamp)(snap.positionPercent, 0.0, 100.0) *
                               static_cast<double>(kAxisRange) / 100.0;
                snapDrive = snap.drive;
                snapShape = snap.shape;
            }
            if (snapDrive > 0.0 && crossedBreakPoint(
                    state, current, start + kApex6TriggerRearmMargin, snapPosition)) {
                startCustomClickBurst(state, apex6KickdownClickShapeForId(snapShape),
                                      static_cast<unsigned>((std::clamp)(snapDrive, 0.0, 255.0)));
            }
            const bool insideDraw = end > start &&
                (current < end ||
                 (end >= static_cast<double>(kAxisRange) && current <= static_cast<double>(kAxisRange)));
            if (state.armed && insideDraw) {
                const double draw = (std::clamp)(
                    (current - start) / (end - start), 0.0, 1.0);
                envelope.amplitude = (std::max)(0.0, custom.mediumDrive) *
                                     std::pow(draw, kApex6TriggerBowRampExponent);
            }
            envelope.frequency = (std::clamp)(custom.frequency, 1.0, 255.0);
            break;
        }
        const double start = positionFor(effect.startZone);
        const double end = positionFor(effect.endZone);
        if (crossedBreakPoint(state, current, start + kApex6TriggerRearmMargin, end)) {
            startBurst(state, Apex6ImpactShape{}, burstDriveForForce(
                static_cast<unsigned>(effect.snapStrength) * kApex6TriggerForcePerStrength));
        }
        if (state.armed && current < end && end > start) {
            const double draw = (std::clamp)((current - start) / (end - start), 0.0, 1.0);
            envelope.amplitude = static_cast<double>(effect.strength) *
                                 kApex6TriggerBowDrivePerLevel *
                                 std::pow(draw, kApex6TriggerBowRampExponent);
        }
        break;
    }
    case Apex6TriggerType::Impact:
        if (crossedBreakPoint(state, current, effect.rearmPosition, effect.triggerPosition)) {
            startBurst(state, effect.impact, effect.impactDrive);
        }
        break;
    case Apex6TriggerType::Rhythm: {
        const double from = effect.rhythm.activeFrom;
        const double to = effect.rhythm.activeTo;
        bool inside = current >= from && current <= to;
        bool staying = current + kApex6TriggerRhythmReleaseMargin >= from &&
                       current <= to + kApex6TriggerRhythmReleaseMargin;
        if (effect.rhythm.zoned) {
            const double margin = kApex6TriggerRhythmReleaseMargin;
            const double level = zoneLevel(effect.zoneStrengths, current);
            staying = current + margin >= kApex6TriggerContinuousReleasePosition &&
                      (level > 0.0 || zoneLevel(effect.zoneStrengths, current - margin) > 0.0 ||
                       zoneLevel(effect.zoneStrengths, current + margin) > 0.0);
            inside = level > 0.0 && current >= kApex6TriggerContinuousReleasePosition;
            const double drive = effect.custom.normalizedPower
                ? effect.custom.mediumDrive * level : pulseTrainDrive(level);
            rhythmDrive = inside || (state.trainActive && staying) ? drive : 0.0;
        }
        if (!state.trainActive && inside) {
            state.trainActive = true;
            state.trainElapsed = 0;
        } else if (state.trainActive && !staying) {
            state.trainActive = false;
        }
        break;
    }
    case Apex6TriggerType::Legacy: {
        const auto& command = effect.legacy;
        const double start = axisForStroke(command.params[0]);
        switch (command.mode) {
        case TriggerMode::Race:
            envelope.amplitude = static_cast<double>(
                (std::min)(command.params[1], kNativeDrive)) * onset(current, start);
            break;
        case TriggerMode::SniperBreak: {
            const double end = (std::max)(
                axisForStroke(static_cast<unsigned>(command.params[0]) + command.params[1]),
                start + 1.0);
            if (crossedBreakPoint(state, current, start + kApex6TriggerRearmMargin, end)) {
                startBurst(state, Apex6ImpactShape{}, burstDriveForForce(command.params[2]));
            }
            break;
        }
        case TriggerMode::RecoilRattle:
        case TriggerMode::Vibration:
            envelope.amplitude = static_cast<double>(
                (std::min)(command.params[2], kNativeDrive)) * onset(current, start);
            envelope.frequency = command.params[3] == 0
                ? kDefaultLegacyFrequency : static_cast<double>(command.params[3]);
            break;
        case TriggerMode::Lock: {
            const double rearm = start > kApex6TriggerLockRearmMargin
                ? start - kApex6TriggerLockRearmMargin : 0.0;
            if (crossedBreakPoint(state, current, rearm, start)) {
                startBurst(state, Apex6ImpactShape{}, kNativeDrive);
            }
            break;
        }
        case TriggerMode::Normal:
            break;
        }
        break;
    }
    }

    state.previousPosition = position;
    state.hasPreviousPosition = true;
    // The local clock runs while the trigger is in an active vibration zone,
    // including silent steps. Leaving the zone rearms one-shot patterns.
    if (state.vibrationSlot != vibrationSlot) {
        state.vibrationSlot = vibrationSlot;
        state.vibrationElapsed = 0;
    }
    const bool sequenced = rhythm && effect.custom.enabled && effect.type == Apex6TriggerType::Feedback &&
                           !rhythm->steps.empty() && rhythm->stepMs > 0;
    if (!sequenced || envelope.amplitude <= 0.0 ||
        current < kApex6TriggerContinuousReleasePosition) {
        state.vibrationElapsed = 0;
    } else {
        const auto& sequence = *rhythm;
        const auto duration = sequence.stepMs * sequence.steps.size();
        if (state.vibrationElapsed >= duration) {
            envelope.amplitude = 0.0;
        } else {
            const auto index = state.vibrationElapsed / sequence.stepMs;
            const auto& a = sequence.steps[index];
            const auto& b = index + 1 < sequence.steps.size() ? sequence.steps[index + 1]
                : sequence.loop ? sequence.steps.front() : a;
            const double fraction = sequence.smooth
                ? static_cast<double>(state.vibrationElapsed % sequence.stepMs) / sequence.stepMs : 0.0;
            envelope.amplitude *= ((1.0 - fraction) * a.level + fraction * b.level) / 100.0;
            envelope.frequency = (1.0 - fraction) * a.frequency + fraction * b.frequency;
            state.vibrationElapsed += static_cast<unsigned>(output.size());
            if (sequence.loop && state.vibrationElapsed >= duration) state.vibrationElapsed = 0;
        }
    }
    const bool useLowFrequencyCarrier =
        effect.custom.enabled &&
        (effect.type == Apex6TriggerType::Feedback ||
         effect.type == Apex6TriggerType::Bow) &&
        envelope.frequency > 0.0 &&
        envelope.frequency < kApex6TriggerCarrierFrequency;
    if (envelope.continuous && sampleOffset && !sequenced) {
        state.phase = std::fmod(static_cast<double>(*sampleOffset % 1000U) *
                               envelope.frequency / 1000.0, 1.0);
        if (useLowFrequencyCarrier) {
            state.carrierPhase = std::fmod(
                static_cast<double>(*sampleOffset % 1000U) *
                    kApex6TriggerCarrierFrequency / 1000.0, 1.0);
        }
    }
    if (envelope.continuous && current < kApex6TriggerContinuousReleasePosition) {
        envelope.amplitude = 0.0;
    }
    // Cap the envelope before synthesis to keep the carrier sinusoidal.
    const double maximum = std::clamp(peakLimit, 0, static_cast<int>(kNativeDrive));
    const double target = std::isfinite(envelope.amplitude)
        ? (std::clamp)(envelope.amplitude, 0.0, maximum) : 0.0;
    double rampStart = state.hasAmplitude ? (std::min)(state.amplitude, maximum) : target;
    for (std::size_t index = 0; index < output.size(); ++index) {
        if (state.burstLength != 0) {
            output[index] = burstSample(state);
            rampStart = 0.0;
            continue;
        }
        if (nativeTrain != nullptr && state.trainActive) {
            output[index] = rhythmSample(*nativeTrain, state.trainElapsed++,
                                         nativeTrainDrive);
            rampStart = 0.0;
            continue;
        }
        if (effect.type == Apex6TriggerType::Rhythm && state.trainActive) {
            output[index] = rhythmSample(effect.rhythm, state.trainElapsed++, rhythmDrive);
            rampStart = 0.0;
            continue;
        }
        const double amplitude = rampStart + (target - rampStart) *
            static_cast<double>(index + 1) / static_cast<double>(output.size());
        if (useLowFrequencyCarrier) {
            output[index] = carrierModulatedSample(
                state.phase, state.carrierPhase, envelope.frequency,
                kApex6TriggerCarrierFrequency, amplitude);
        } else {
            output[index] = sample(state.phase, envelope.frequency, amplitude);
        }
    }
    state.amplitude = state.burstInFrame ? 0.0 : target;
    state.hasAmplitude = true;
    return output;
}

namespace {

constexpr unsigned kTestMinimumLevel = 1;
constexpr unsigned kTestMaximumLevel = 4;
constexpr std::array<unsigned, 4> kTestStrengthByLevel{2, 4, 6, 8};
constexpr unsigned kTestSnapStrengthOffset = 3;
constexpr unsigned kTestMaximumStrength = 8;
constexpr unsigned kTestVibrationFrequency = 130;
constexpr unsigned kTestStrokeRange = 192;
constexpr unsigned kTestZoneCount = 10;
constexpr unsigned kTestForceStep = 32;
constexpr unsigned kTestResistanceDefaultZone = 1;
constexpr unsigned kTestWeaponDefaultStartZone = 2;
constexpr unsigned kTestWeaponDefaultEndZone = 6;
constexpr unsigned kTestWeaponMaximumStartZone = 7;
constexpr unsigned kTestWeaponMaximumEndZone = 8;
constexpr unsigned kTestWeaponSpan = 4;
constexpr unsigned kTestVibrationDefaultZone = 1;
constexpr unsigned kTestBowDefaultStartZone = 1;
constexpr unsigned kTestBowDefaultEndZone = 7;
constexpr unsigned kTestBowMaximumStartZone = 6;
constexpr unsigned kTestBowMaximumEndZone = 8;
constexpr unsigned kTestBowSpan = 6;
constexpr unsigned kTestSweepFullScale = 255;

void packZoneStrengths(std::array<std::uint8_t, 11>& bytes,
                       const std::array<unsigned, 10>& strengths) noexcept {
    std::uint32_t packed = 0;
    for (unsigned zone = 0; zone < kTestZoneCount; ++zone) {
        if (strengths[zone] == 0) continue;
        packed |= static_cast<std::uint32_t>(strengths[zone] - 1U) << (zone * 3U);
    }
    bytes[3] = static_cast<std::uint8_t>(packed);
    bytes[4] = static_cast<std::uint8_t>(packed >> 8U);
    bytes[5] = static_cast<std::uint8_t>(packed >> 16U);
    bytes[6] = static_cast<std::uint8_t>(packed >> 24U);
}

void setZoneMask(std::array<std::uint8_t, 11>& bytes, unsigned mask) noexcept {
    bytes[1] = static_cast<std::uint8_t>(mask);
    bytes[2] = static_cast<std::uint8_t>(mask >> 8U);
}

} // namespace

std::array<std::uint8_t, 11> makeApex6TestTriggerEffect(
    Apex6TestEffect effect, unsigned level,
    std::optional<std::uint8_t> start,
    std::optional<std::uint8_t> force) noexcept {
    std::array<std::uint8_t, 11> bytes{};
    if (effect == Apex6TestEffect::Off) return bytes;
    const auto index = (std::clamp)(level, kTestMinimumLevel, kTestMaximumLevel) - 1U;
    auto strength = kTestStrengthByLevel[index];
    if (force) {
        strength = (std::clamp)(
            (static_cast<unsigned>(*force) + kTestForceStep / 2U) / kTestForceStep,
            1U, kTestMaximumStrength);
    }
    const auto customZone = start
        ? (std::min)(kTestZoneCount - 1U,
                     static_cast<unsigned>(*start) * kTestZoneCount / kTestStrokeRange)
        : 0U;

    switch (effect) {
    case Apex6TestEffect::Off:
        break;
    case Apex6TestEffect::Resistance: {
        const auto first = start ? (std::min)(customZone, kTestZoneCount - 2U)
                                 : kTestResistanceDefaultZone;
        const auto last = kTestZoneCount - 1U;
        std::array<unsigned, 10> strengths{};
        unsigned mask = 0;
        for (unsigned zone = first; zone <= last; ++zone) {
            const auto span = last - first;
            strengths[zone] = 1U + ((strength - 1U) * (zone - first) + span / 2U) / span;
            mask |= 1U << zone;
        }
        bytes[0] = 0x21;
        setZoneMask(bytes, mask);
        packZoneStrengths(bytes, strengths);
        break;
    }
    case Apex6TestEffect::Weapon: {
        const auto first = start ? (std::clamp)(customZone, kTestWeaponDefaultStartZone,
                                                kTestWeaponMaximumStartZone)
                                 : kTestWeaponDefaultStartZone;
        const auto last = start ? (std::min)(kTestWeaponMaximumEndZone, first + kTestWeaponSpan)
                                : kTestWeaponDefaultEndZone;
        bytes[0] = 0x25;
        setZoneMask(bytes, (1U << first) | (1U << last));
        bytes[3] = static_cast<std::uint8_t>(strength - 1U);
        break;
    }
    case Apex6TestEffect::Vibration: {
        const auto first = start ? (std::min)(customZone, kTestZoneCount - 2U)
                                 : kTestVibrationDefaultZone;
        std::array<unsigned, 10> strengths{};
        unsigned mask = 0;
        for (unsigned zone = first; zone < kTestZoneCount; ++zone) {
            strengths[zone] = strength;
            mask |= 1U << zone;
        }
        bytes[0] = 0x26;
        setZoneMask(bytes, mask);
        packZoneStrengths(bytes, strengths);
        bytes[9] = static_cast<std::uint8_t>(kTestVibrationFrequency);
        break;
    }
    case Apex6TestEffect::Bow: {
        const auto first = start ? (std::min)(customZone, kTestBowMaximumStartZone)
                                 : kTestBowDefaultStartZone;
        const auto last = start ? (std::min)(kTestBowMaximumEndZone, first + kTestBowSpan)
                                : kTestBowDefaultEndZone;
        const auto snap = (std::min)(kTestMaximumStrength, strength + kTestSnapStrengthOffset);
        bytes[0] = 0x22;
        setZoneMask(bytes, (1U << first) | (1U << last));
        bytes[3] = static_cast<std::uint8_t>((strength - 1U) | ((snap - 1U) << 3U));
        break;
    }
    }
    return bytes;
}

std::uint8_t apex6TestSweepPosition(std::uint64_t elapsedMilliseconds) noexcept {
    const auto t = static_cast<std::uint32_t>(
        elapsedMilliseconds % kApex6TestSweepPeriodMilliseconds);
    if (t < kApex6TestSweepRiseMilliseconds) {
        return static_cast<std::uint8_t>(
            kTestSweepFullScale * t / kApex6TestSweepRiseMilliseconds);
    }
    if (t < kApex6TestSweepRiseMilliseconds + kApex6TestSweepHoldMilliseconds) {
        return static_cast<std::uint8_t>(kTestSweepFullScale);
    }
    const auto fall = t - kApex6TestSweepRiseMilliseconds - kApex6TestSweepHoldMilliseconds;
    if (fall < kApex6TestSweepFallMilliseconds) {
        return static_cast<std::uint8_t>(
            kTestSweepFullScale - kTestSweepFullScale * fall / kApex6TestSweepFallMilliseconds);
    }
    return 0;
}

namespace {

struct PresetRow {
    std::string_view name;
    bool train = false;
    std::uint8_t start = 0;
    double fullDrive = 0.0;
    std::uint16_t periodSamples = 0;
    Apex6ImpactShape shape{};
};

constexpr std::array<double, 4> kPresetLevelScale{0.5, 0.7, 0.85, 1.0};
constexpr double kTrainDrive = 150.0;

constexpr double sceneDrive(unsigned gain) noexcept {
    return static_cast<double>(gain) * kApex6TriggerPresetDrivePerGain;
}

constexpr Apex6ImpactSegment segment(std::uint16_t start, std::uint16_t length,
                                     double frequency, double phase, double amplitude,
                                     double rise, double hold, double decay) noexcept {
    return Apex6ImpactSegment{.frequency = frequency, .phase = phase, .amplitude = amplitude,
                              .riseSamples = rise, .holdSamples = hold,
                              .decaySamples = decay, .startSample = start,
                              .lengthSamples = length};
}

constexpr Apex6ImpactShape waveform(std::initializer_list<Apex6ImpactSegment> segments) noexcept {
    Apex6ImpactShape shape{};
    shape.attackSamples = 0;
    shape.holdSamples = 0;
    shape.releaseSamples = 0;
    for (const auto& item : segments) shape.segments[shape.segmentCount++] = item;
    return shape;
}

constexpr Apex6ImpactShape kSniperShape{
    .frequency = 100.0, .tailFrequency = 80.0, .tailLevel = 0.30, .attackSamples = 1,
    .holdSamples = 60, .releaseSamples = 20, .tailSamples = 1000};

constexpr std::array<PresetRow, kApex6WeaponPresetCount> kPresetTable{{
    {.name = "machinegun", .train = true, .start = 80, .fullDrive = kTrainDrive,
     .periodSamples = 94,
     .shape = waveform({segment(0, 48, kApex6TriggerBurstFrequency, 0.07, 1.01, 2.4, 18.6, 13.0)})},
    {.name = "rifle", .train = true, .start = 80, .fullDrive = kTrainDrive,
     .periodSamples = 84,
     .shape = waveform({segment(0, 49, kApex6TriggerBurstFrequency, 0.07, 1.03, 2.3, 16.8, 9.7)})},
    {.name = "smg", .train = true, .start = 80, .fullDrive = kTrainDrive,
     .periodSamples = 60,
     .shape = waveform({segment(0, 35, kApex6TriggerBurstFrequency, 0.07, 1.02, 1.4, 13.6, 8.5)})},
    {.name = "lmg", .train = true, .start = 80, .fullDrive = kTrainDrive,
     .periodSamples = 94,
     .shape = waveform({segment(0, 90, kApex6TriggerBurstFrequency, 0.06, 0.94, 3.4, 37.8, 14.4)})},
    {.name = "pistol", .start = 50, .fullDrive = sceneDrive(28),
     .shape = waveform({segment(0, 53, 92.1, 0.95, 1.02, 0.1, 9.2, 11.7),
                        segment(37, 47, 159.8, 0.04, 0.46, 3.4, 31.3, 4.3),
                        segment(79, 99, 69.9, 0.55, 1.30, 4.9, 8.0, 21.1)})},
    {.name = "shotgun", .start = 50, .fullDrive = sceneDrive(28),
     .shape = waveform({segment(0, 54, 72.0, 0.99, 1.15, 3.5, 12.4, 12.6),
                        segment(47, 61, 128.2, 0.12, 0.56, 3.4, 39.0, 4.3),
                        segment(98, 152, 56.0, 0.50, 1.43, 7.7, 11.0, 25.3)})},
    {.name = "sniperrifle", .start = 178, .fullDrive = kApex6TriggerSniperDrive, .shape = kSniperShape},
    {.name = "sword", .start = 80, .fullDrive = sceneDrive(36),
     .shape = waveform({segment(0, 53, 233.7, 0.97, 0.76, 4.1, 39.0, 51.6),
                        segment(51, 40, 222.2, 0.90, 0.41, 2.1, 17.0, 37.5),
                        segment(68, 39, 236.4, 0.71, 1.89, 16.3, 18.0, 6.6),
                        segment(131, 14, 231.6, 0.77, 0.19, 0.2, 2.0, 3.7)})},
    {.name = "blade", .start = 80, .fullDrive = sceneDrive(40),
     .shape = waveform({segment(0, 47, 217.7, 0.00, 0.53, 2.2, 46.0, 102.6),
                        segment(41, 19, 97.7, 0.91, 0.82, 0.3, 2.0, 6.5),
                        segment(46, 32, 219.6, 0.01, 0.47, 0.0, 14.5, 6.2),
                        segment(88, 18, 228.4, 0.01, 0.21, 0.6, 1.0, 4.0)})},
    {.name = "dagger", .start = 50, .fullDrive = sceneDrive(40),
     .shape = waveform({segment(1, 10, 20.0, 0.41, 2.26, 0.0, 0.8, 7.6),
                        segment(5, 35, 163.3, 0.18, 0.26, 0.0, 6.8, 0.5),
                        segment(36, 45, 238.2, 0.47, 0.30, 1.5, 34.5, 3.2)})},
    {.name = "axe", .start = 80, .fullDrive = sceneDrive(40),
     .shape = waveform({segment(0, 67, 69.9, 0.06, 1.00, 3.2, 49.0, 22.1),
                        segment(65, 205, 70.0, 0.61, 0.99, 8.2, 57.2, 26.2)})},
    {.name = "club", .start = 80, .fullDrive = sceneDrive(36),
     .shape = waveform({segment(0, 161, 68.0, 0.06, 0.96, 3.2, 86.6, 46.3)})},
}};

std::string normalisedPresetName(std::string_view name) {
    std::string result;
    for (const char character : name) {
        if (character >= 'A' && character <= 'Z') {
            result.push_back(static_cast<char>(character - 'A' + 'a'));
        } else if ((character >= 'a' && character <= 'z') ||
                   (character >= '0' && character <= '9')) {
            result.push_back(character);
        }
    }
    return result;
}

} // namespace

std::optional<Apex6WeaponPreset> apex6WeaponPresetFromName(
    std::string_view name) noexcept {
    std::string normalised;
    try {
        normalised = normalisedPresetName(name);
    } catch (...) {
        return std::nullopt;
    }
    if (normalised == "submachinegun") normalised = "smg";
    if (normalised == "lightmachinegun") normalised = "lmg";
    for (std::size_t index = 0; index < kPresetTable.size(); ++index) {
        if (kPresetTable[index].name == normalised) {
            return static_cast<Apex6WeaponPreset>(index);
        }
    }
    return std::nullopt;
}

std::string_view apex6WeaponPresetName(Apex6WeaponPreset preset) noexcept {
    return kPresetTable[static_cast<std::size_t>(preset)].name;
}

bool apex6WeaponPresetIsTrain(Apex6WeaponPreset preset) noexcept {
    return kPresetTable[static_cast<std::size_t>(preset)].train;
}

Apex6TriggerEffect makeApex6WeaponPreset(
    Apex6WeaponPreset preset, unsigned level,
    std::optional<std::uint8_t> startPosition) noexcept {
    const auto& row = kPresetTable[static_cast<std::size_t>(preset)];
    const double scale = kPresetLevelScale[(std::clamp)(level, 1U, 4U) - 1U];
    const unsigned start = startPosition ? *startPosition : row.start;
    const auto drive = static_cast<std::uint8_t>((std::min)(
        static_cast<long>(kMaximumBurstDrive), std::lround(row.fullDrive * scale)));
    const auto& shape = row.shape;

    Apex6TriggerEffect effect{};
    if (row.train) {
        effect.type = Apex6TriggerType::Rhythm;
        effect.rhythm.pulse = shape;
        effect.rhythm.drive = drive;
        effect.rhythm.periodSamples = static_cast<std::uint16_t>((std::max)(
            static_cast<unsigned>(row.periodSamples), apex6ImpactTotalSamples(shape)));
        effect.rhythm.activeFrom = static_cast<std::uint8_t>(start);
        effect.rhythm.activeTo = static_cast<std::uint8_t>(kAxisRange);
        return effect;
    }
    effect.type = Apex6TriggerType::Impact;
    effect.impact = shape;
    effect.impactDrive = drive;
    effect.triggerPosition = static_cast<std::uint8_t>(start);
    effect.rearmPosition = static_cast<std::uint8_t>(
        start > kApex6TriggerPresetRearmMargin ? start - kApex6TriggerPresetRearmMargin : 0U);
    return effect;
}

} // namespace asb::dualsense
