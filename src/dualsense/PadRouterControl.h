#pragma once

#include <cstddef>
#include <cstdint>

namespace asb::dualsense {

// Shared memory block of the pad router: an outside tool decides which of the two
// virtual pads (Xbox 360 or DualSense) is the active one and may add its own input.
inline constexpr wchar_t kPadRouterMappingName[] = L"Local\\ApexSenseBridgePadRouter";
inline constexpr std::uint32_t kPadRouterMagic = 0x52444150; // "PADR"

struct PadRouterControl {
    std::uint32_t magic;
    std::uint32_t side;        // in: 0 = Xbox pad, 1 = DualSense
    std::uint32_t passthrough; // in: 1 = the real controller drives the active pad
    std::uint32_t buttons;     // in: XInput button bits added on the active pad
    std::int16_t lx, ly, rx, ry; // in: stick values, used when not zero
    std::uint8_t lt, rt;       // in
    std::uint8_t unplug;       // in: bit 0 = take the DualSense off the bus, bit 1 = the Xbox pad
    std::uint8_t reserved[5];
    std::uint64_t heartbeat;      // out: router loop count
    std::uint64_t triggerReports; // out: DualSense reports that carry trigger data
    std::uint64_t activeReports;  // out: those with a real effect (not "off")
    std::uint8_t effects[22];     // out: last right and left trigger blocks
    std::uint8_t pulled[2];       // out: how far the left and right triggers are pulled now
    std::uint32_t xboxReady;      // out: 1 = the virtual Xbox pad is attached
    std::uint32_t dualSenseReady; // out: 1 = the virtual DualSense is attached
    std::uint64_t userTick;       // out: GetTickCount64 when the real controller was last moved or pressed
};
inline constexpr std::uint8_t kUnplugDualSense = 1;
inline constexpr std::uint8_t kUnplugXbox = 2;
static_assert(offsetof(PadRouterControl, unplug) == 26);
static_assert(offsetof(PadRouterControl, heartbeat) == 32);
static_assert(offsetof(PadRouterControl, effects) == 56);
static_assert(offsetof(PadRouterControl, xboxReady) == 80);
static_assert(offsetof(PadRouterControl, userTick) == 88);

// The block before the tool has asked for anything: the real controller drives the DualSense.
// The Xbox pad stays off the bus until the tool wants it. The magic is written last, by the
// router itself.
[[nodiscard]] constexpr PadRouterControl padRouterStart() noexcept {
    PadRouterControl control{};
    control.side = 1;
    control.passthrough = 1;
    control.unplug = kUnplugXbox;
    control.dualSenseReady = 1;
    return control;
}

// The tool is gone, perhaps in the middle of a test: whatever it has asked for last, the real
// controller drives the DualSense again and the Xbox pad leaves.
inline void takeBackPadRouter(PadRouterControl& control) noexcept {
    control.buttons = 0;
    control.lx = control.ly = control.rx = control.ry = 0;
    control.lt = control.rt = 0;
    control.side = 1;
    control.passthrough = 1;
    control.unplug = kUnplugXbox;
}

} // namespace asb::dualsense
