#pragma once

#include "core/TriggerEffect.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace asb::dualsense {

enum class Apex6TriggerType : std::uint8_t {
    Off,
    Feedback,
    Weapon,
    Vibration,
    Legacy,
    Bow,
    Impact,
    Rhythm,
};

enum class Apex6TriggerDecodeError : std::uint8_t {
    None,
    UnsupportedType,
    InvalidParameters,
};

inline constexpr std::uint8_t kApex6TriggerMaximumDrive = 127;
inline constexpr std::uint8_t kApex6TriggerNativeMaximumDrive = 96;

// 0..100 follows the editor. 100..200 opens the remaining motor headroom.
[[nodiscard]] constexpr int apex6TriggerPeakLimit(unsigned percent) noexcept {
    constexpr unsigned headroom = kApex6TriggerMaximumDrive - kApex6TriggerNativeMaximumDrive;
    if (percent >= 200) return kApex6TriggerMaximumDrive;
    if (percent > 100) return kApex6TriggerNativeMaximumDrive +
        static_cast<int>((headroom * (percent - 100U) + 50U) / 100U);
    return static_cast<int>((kApex6TriggerNativeMaximumDrive * percent + 50U) / 100U);
}

inline constexpr std::uint8_t kApex6TriggerSniperDrive = 96;
inline constexpr double kApex6TriggerPresetDrivePerGain = 4.0;
inline constexpr std::size_t kApex6ImpactMaximumSegments = 4;
inline constexpr double kApex6TriggerCarrierFrequency = 85.0;
inline constexpr double kApex6TriggerBurstFrequency = 95.0;
inline constexpr unsigned kApex6TriggerPulseTrainMaximumFrequency = 30;
inline constexpr unsigned kApex6TriggerDetentBaseDrive = 56;
inline constexpr unsigned kApex6TriggerDetentDrivePerStrength = 8;
inline constexpr unsigned kApex6TriggerDetentMaximumDrive = 100;
inline constexpr unsigned kApex6TriggerDetentHoldSamples = 14;
inline constexpr unsigned kApex6TriggerDetentReleaseSamples = 10;
inline constexpr double kApex6TriggerDetentRearmMargin = 20.0;
inline constexpr double kApex6TriggerDetentMinimumPosition = 10.0;
inline constexpr double kApex6TriggerContinuousReleasePosition = 8.0;
inline constexpr unsigned kApex6TriggerDetentFeedbackWindowMilliseconds = 500;
inline constexpr unsigned kApex6TriggerPulseTrainBaseDrive = 32;
inline constexpr double kApex6TriggerPulseTrainDriveStep = 19.0;
inline constexpr unsigned kApex6TriggerBurstAttackSamples = 1;
inline constexpr unsigned kApex6TriggerBurstHoldSamples = 40;
inline constexpr unsigned kApex6TriggerBurstReleaseSamples = 10;
inline constexpr unsigned kApex6TriggerBurstMinimumDrive = 70;
inline constexpr unsigned kApex6TriggerBurstMaximumDrive = 127;
inline constexpr unsigned kApex6TriggerBurstFullForce = 48;
inline constexpr unsigned kApex6TriggerForcePerStrength = 8;
inline constexpr double kApex6TriggerTailDecayConstants = 4.0;
inline constexpr double kApex6TriggerFeedbackDrivePerLevel = 8.0;
inline constexpr double kApex6TriggerVibrationDrivePerLevel = 10.0;
inline constexpr double kApex6TriggerLevelExponent = 1.0;
// A single localized Feedback zone is a resistance "lock" near the end of the
// trigger travel (the game uses zone 7, about 70-80%). Emulate the kickdown:
// silence before the last ~15% of the travel, a steady medium vibration up to
// the zone end, a strong button-like one-shot click exactly at the zone end,
// then silence. The medium band is deliberately wide so a quick press still
// feels it before the click.
inline constexpr double kApex6TriggerFeedbackKickdownBand = 38.0;
inline constexpr double kApex6TriggerFeedbackKickdownMediumDrive = 10.0;
inline constexpr unsigned kApex6TriggerFeedbackKickdownBurstDrive = 127;
inline constexpr double kApex6TriggerFeedbackKickdownRearmMargin = 4.0;
inline constexpr std::size_t kApex6CustomEffectMaximum = 8;
inline constexpr double kApex6TriggerBowDrivePerLevel = 6.0;
inline constexpr double kApex6TriggerBowRampExponent = 1.0;
inline constexpr double kApex6TriggerMachineDrivePerLevel = 12.0;
inline constexpr double kApex6TriggerGallopDrive = 64.0;
inline constexpr unsigned kApex6TriggerGallopHoldSamples = 20;
inline constexpr unsigned kApex6TriggerGallopReleaseSamples = 8;
inline constexpr unsigned kApex6TriggerGallopSlots = 8;
inline constexpr double kApex6TriggerOnsetWidth = 13.0;
inline constexpr unsigned kApex6TriggerRearmMargin = 4;
inline constexpr unsigned kApex6TriggerLockRearmMargin = 8;
inline constexpr unsigned kApex6TriggerRhythmReleaseMargin = 6;
inline constexpr unsigned kApex6TriggerPresetWindowWidth = 10;
inline constexpr unsigned kApex6TriggerPresetRearmMargin = 6;
inline constexpr unsigned kApex6TriggerPresetTrainStartPosition = 80;


struct Apex6ImpactSegment {
    double frequency = 0.0;
    double phase = 0.0;
    double amplitude = 0.0;
    double riseSamples = 0.0;
    double holdSamples = 0.0;
    double decaySamples = 0.0;
    std::uint16_t startSample = 0;
    std::uint16_t lengthSamples = 0;

    bool operator==(const Apex6ImpactSegment&) const = default;
};

struct Apex6ImpactShape {
    double frequency = kApex6TriggerBurstFrequency;
    double tailFrequency = kApex6TriggerCarrierFrequency;
    double tailLevel = 0.0;
    std::uint16_t attackSamples = kApex6TriggerBurstAttackSamples;
    std::uint16_t holdSamples = kApex6TriggerBurstHoldSamples;
    std::uint16_t releaseSamples = kApex6TriggerBurstReleaseSamples;
    std::uint16_t tailSamples = 0;
    std::array<Apex6ImpactSegment, kApex6ImpactMaximumSegments> segments{};
    std::uint8_t segmentCount = 0;

    bool operator==(const Apex6ImpactShape&) const = default;
};

[[nodiscard]] constexpr unsigned apex6ImpactSegmentSamples(
    const Apex6ImpactShape& shape) noexcept {
    unsigned end = 0;
    const auto count = shape.segmentCount < kApex6ImpactMaximumSegments
        ? static_cast<std::size_t>(shape.segmentCount) : kApex6ImpactMaximumSegments;
    for (std::size_t index = 0; index < count; ++index) {
        const auto& segment = shape.segments[index];
        const unsigned segmentEnd =
            static_cast<unsigned>(segment.startSample) + segment.lengthSamples;
        if (segmentEnd > end) end = segmentEnd;
    }
    return end;
}

[[nodiscard]] constexpr unsigned apex6ImpactBodySamples(
    const Apex6ImpactShape& shape) noexcept {
    if (shape.segmentCount != 0) return apex6ImpactSegmentSamples(shape);
    return static_cast<unsigned>(shape.attackSamples) + shape.holdSamples +
           shape.releaseSamples;
}

[[nodiscard]] constexpr unsigned apex6ImpactTotalSamples(
    const Apex6ImpactShape& shape) noexcept {
    return apex6ImpactBodySamples(shape) + shape.tailSamples;
}

[[nodiscard]] constexpr unsigned apex6ImpactFrames(
    const Apex6ImpactShape& shape) noexcept {
    return (apex6ImpactTotalSamples(shape) + 7U) / 8U;
}

struct Apex6RhythmShape {
    Apex6ImpactShape pulse{};
    double levelA = 0.0;
    double levelB = 0.0;
    std::uint16_t periodSamples = 0;
    std::uint16_t firstPulseOffset = 0;
    std::uint16_t secondPulseOffset = 0xFFFF;
    std::uint8_t drive = 0;
    std::uint8_t activeFrom = 0;
    std::uint8_t activeTo = 255;
    bool modulated = false;
    bool zoned = false;

    bool operator==(const Apex6RhythmShape&) const = default;
};

// One timed effect (a click-like burst) placed on the trigger travel.
struct Apex6CustomEffect {
    double positionPercent = 80.0;
    double drive = 127.0;
    std::uint8_t shape = 0;
    double endPercent = 100.0;

    bool pressOnly = false;

    bool operator==(const Apex6CustomEffect&) const = default;
};

struct Apex6VibrationRhythm {
    struct Step {
        unsigned level;
        unsigned frequency;
        bool operator==(const Step&) const = default;
    };
    unsigned stepMs = 96;
    bool loop = true;
    bool smooth = false;
    std::vector<Step> steps;
    bool operator==(const Apex6VibrationRhythm&) const = default;
};

// One vibration section along the trigger travel (0..100%). A profile may
// contain several non-overlapping sections with their own strength/frequency.
struct Apex6VibrationBand {
    enum class Curve { Flat, Pulse, Resistance, Bow };
    double startPercent = 0.0;
    double endPercent = 100.0;
    double mediumDrive = 0.0;
    double frequency = kApex6TriggerCarrierFrequency;
    Curve curve = Curve::Flat;

    bool pressOnly = false;

    Apex6VibrationRhythm rhythm;
    bool normalizedPower = false;

    bool operator==(const Apex6VibrationBand&) const = default;
};

// A Tray-recorded, user-edited kickdown rendering for one Feedback effect.
// Detailed APEX 6 weapon preset (same table as Controller Test's direct
// --mode name): machinegun/rifle/smg/lmg trains, multi-segment impact
// waveforms including the sniper tail/echo, etc. Stored as preset index/level/
// raw start position (0..255) so the editor can place it on the timeline.
struct Apex6WeaponPresetSetting {
    std::uint8_t preset = 0;
    std::uint8_t level = 2;
    std::uint8_t start = 80;
    // 0 = use native level scale; 25..200 = strength relative to the native
    // fullDrive (level 4) with the level-4 waveform.
    std::uint8_t strengthPercent = 0;
    // 0 = native train period; 25..200 = period scale for train presets
    // (Short=150 slower, Medium=125, Long/High=100 native).
    std::uint8_t periodPercent = 0;
    std::uint8_t end = 255;

    bool pressOnly = false;

    bool operator==(const Apex6WeaponPresetSetting&) const = default;
};

struct Apex6KickdownCustomization {
    bool enabled = false;
    double startPercent = 65.0;
    double clickPercent = 80.0;
    double mediumDrive = 10.0;
    double clickDrive = 127.0;
    double frequency = 85.0;
    std::uint8_t shape = 0;
    std::vector<Apex6CustomEffect> effects;
    // Optional multi-section vibration (Feedback). Empty keeps the legacy
    // single start/click/medium/frequency band above.
    std::vector<Apex6VibrationBand> vibrationBands;
    Apex6VibrationRhythm vibrationRhythm;
    // True when vibration_segments= was present (even empty): an explicitly
    // empty list means "no band", not the legacy start/click/medium fallback.
    bool vibrationBandsSpecified = false;
    // Native detailed weapon presets overlaid on a Feedback/Weapon profile.
    std::vector<Apex6WeaponPresetSetting> weaponPresets;
    bool effectsSpecified = false;
    // Per-profile "Vibration boost" from the Trigger Effect Studio (1.0 = 100%).
    // Multiplies the generated band/click drives so continuous resistance or
    // braking vibration can be made as audible as weapon bursts, without
    // changing the trigger positions or the trigger-strength setting.
    double vibrationBoost = 1.0;
    bool restoreNative = false;
    // Explicit 0..100% of the continuous drive limit. False keeps legacy gain.
    bool normalizedPower = false;

    bool operator==(const Apex6KickdownCustomization&) const = default;
};

// Match profile stored by the Tray. A profile applies to a raw game Feedback
// effect with the same side, mode, zone mask and packed strengths.
struct Apex6TriggerCustomProfile {
    std::optional<TriggerSide> side;
    std::uint8_t mode = 0x21;
    std::uint16_t mask = 0;
    std::uint32_t packed = 0;
    bool matchAnyFeedback = false;
    std::string game;
    std::string name;
    Apex6KickdownCustomization customization;

    std::optional<std::array<std::uint8_t, 11>> globalEffect;

    bool operator==(const Apex6TriggerCustomProfile&) const = default;
};

struct Apex6TriggerEffect {
    Apex6TriggerType type = Apex6TriggerType::Off;
    std::array<std::uint8_t, 10> zoneStrengths{};
    std::uint8_t startZone = 0;
    std::uint8_t endZone = 0;
    std::uint8_t strength = 0;
    std::uint8_t frequency = 0;
    std::uint8_t snapStrength = 0;
    std::uint8_t triggerPosition = 0;
    std::uint8_t rearmPosition = 0;
    std::uint8_t impactDrive = 0;
    Apex6ImpactShape impact{};
    Apex6RhythmShape rhythm{};
    ForceTriggerCommand legacy{};
    bool detent = false;
    Apex6KickdownCustomization custom{};
    bool restoreNativeFeedback = false;

    bool operator==(const Apex6TriggerEffect&) const = default;
};

struct Apex6TriggerRenderState {
    double phase = 0.0;
    // Second phase for the 85 Hz carrier used by low-frequency continuous
    // bands (amplitude-modulated at the selected frequency).
    double carrierPhase = 0.0;
    double amplitude = 0.0;
    Apex6ImpactShape burstShape{};
    std::uint64_t burstsStarted = 0;
    std::uint32_t trainElapsed = 0;
    unsigned trainSlot = 0;
    double burstFrom = 0;
    double burstTo = 255;
    std::uint32_t vibrationElapsed = 0;
    unsigned vibrationSlot = 0;
    std::uint16_t burstElapsed = 0;
    std::uint16_t burstLength = 0;
    std::uint8_t previousPosition = 0;
    std::uint8_t pressPeak = 0;
    bool returning = false;
    std::uint8_t burstDrive = 0;
    std::uint32_t customEffectArmed = 0xFFFFFFFFU;
    bool hasPreviousPosition = false;
    bool hasAmplitude = false;
    bool armed = true;
    bool burstInFrame = false;
    bool trainActive = false;
    bool detentPending = false;

    void reset() noexcept { *this = {}; }

    void retarget() noexcept {
        const Apex6TriggerRenderState kept = *this;
        *this = {};
        phase = kept.phase;
        carrierPhase = kept.carrierPhase;
        amplitude = kept.amplitude;
        hasAmplitude = kept.hasAmplitude && kept.amplitude > 0.0;
        burstShape = kept.burstShape;
        burstElapsed = kept.burstElapsed;
        burstLength = kept.burstLength;
        burstDrive = kept.burstDrive;
        burstFrom = kept.burstFrom;
        burstTo = kept.burstTo;
        burstsStarted = kept.burstsStarted;
        previousPosition = kept.previousPosition;
        pressPeak = kept.pressPeak;
        returning = kept.returning;
        hasPreviousPosition = kept.hasPreviousPosition;
        armed = kept.armed;
        customEffectArmed = kept.customEffectArmed;
    }
};

// Native DualSense zone effects store ten three-bit strengths in bytes 3..6.
// An empty optional means an unsupported or malformed command; Off is explicit.
[[nodiscard]] std::optional<Apex6TriggerEffect> decodeApex6TriggerEffect(
    TriggerSide side, const std::array<std::uint8_t, 11>& effect,
    std::uint8_t fallbackMotor,
    Apex6TriggerDecodeError* error = nullptr) noexcept;

[[nodiscard]] std::array<std::int8_t, 8> renderApex6TriggerEffect(
    const Apex6TriggerEffect& effect, std::uint8_t position,
    Apex6TriggerRenderState& state,
    std::optional<std::uint64_t> sampleOffset = std::nullopt,
    int peakLimit = kApex6TriggerMaximumDrive) noexcept;

enum class Apex6TestEffect : std::uint8_t {
    Off,
    Resistance,
    Weapon,
    Vibration,
    Bow,
};

inline constexpr std::uint32_t kApex6TestSweepRiseMilliseconds = 1000;
inline constexpr std::uint32_t kApex6TestSweepHoldMilliseconds = 250;
inline constexpr std::uint32_t kApex6TestSweepFallMilliseconds = 500;
inline constexpr std::uint32_t kApex6TestSweepRestMilliseconds = 250;
inline constexpr std::uint32_t kApex6TestSweepPeriodMilliseconds =
    kApex6TestSweepRiseMilliseconds + kApex6TestSweepHoldMilliseconds +
    kApex6TestSweepFallMilliseconds + kApex6TestSweepRestMilliseconds;

[[nodiscard]] std::array<std::uint8_t, 11> makeApex6TestTriggerEffect(
    Apex6TestEffect effect, unsigned level,
    std::optional<std::uint8_t> start = std::nullopt,
    std::optional<std::uint8_t> force = std::nullopt) noexcept;

[[nodiscard]] std::uint8_t apex6TestSweepPosition(
    std::uint64_t elapsedMilliseconds) noexcept;

enum class Apex6WeaponPreset : std::uint8_t {
    MachineGun,
    Rifle,
    SubmachineGun,
    LightMachineGun,
    Pistol,
    Shotgun,
    SniperRifle,
    Sword,
    Blade,
    Dagger,
    Axe,
    Club,
};

inline constexpr std::size_t kApex6WeaponPresetCount = 12;

[[nodiscard]] std::optional<Apex6WeaponPreset> apex6WeaponPresetFromName(
    std::string_view name) noexcept;

[[nodiscard]] std::string_view apex6WeaponPresetName(
    Apex6WeaponPreset preset) noexcept;

[[nodiscard]] bool apex6WeaponPresetIsTrain(Apex6WeaponPreset preset) noexcept;

[[nodiscard]] Apex6TriggerEffect makeApex6WeaponPreset(
    Apex6WeaponPreset preset, unsigned level,
    std::optional<std::uint8_t> startPosition = std::nullopt) noexcept;

// A short, two-stage switch click: a crisp high-frequency contact tick followed
// by a lower "thock" and a short body resonance. Used when a localized Feedback
// lock is pressed through.
[[nodiscard]] Apex6ImpactShape apex6KickdownClickShape() noexcept;

// 0: button click, 1: shot, 2: short tick, 3: soft thud.
[[nodiscard]] Apex6ImpactShape apex6KickdownClickShapeForId(std::uint8_t shape) noexcept;
inline constexpr std::size_t kApex6TriggerCustomShapeCount = 4;

// Load the Tray's simple [profile] key=value file. Missing files produce an
// empty list and an empty error; malformed entries are reported in error.
[[nodiscard]] std::vector<Apex6TriggerCustomProfile> loadApex6TriggerProfiles(
    const std::string& path, std::string& error);

[[nodiscard]] Apex6TriggerEffect makeApex6CustomFeedbackEffect(
    const Apex6KickdownCustomization& customization) noexcept;
[[nodiscard]] Apex6TriggerEffect makeApex6CustomTriggerProfileEffect(
    const Apex6TriggerCustomProfile& profile) noexcept;

[[nodiscard]] bool applyApex6TriggerCustomProfiles(
    TriggerSide side, const std::array<std::uint8_t, 11>& bytes,
    Apex6TriggerEffect& effect,
    const std::vector<Apex6TriggerCustomProfile>& profiles) noexcept;

} // namespace asb::dualsense
