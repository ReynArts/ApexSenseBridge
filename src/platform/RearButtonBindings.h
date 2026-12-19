#pragma once

#include "dualsense/DualSenseInput.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace asb::platform::rear {

inline constexpr std::size_t kRearButtonCount = 6;

inline constexpr std::array<std::string_view, kRearButtonCount> kRearButtonNames{
    "M1", "M2", "M3", "M4", "LM", "RM"};

inline constexpr std::array<std::uint8_t, kRearButtonCount> kRearButtonMasks{
    0x04, 0x08, 0x10, 0x20, 0x40, 0x80};

struct RearAction {
    std::uint16_t buttons = 0;
    std::uint8_t dpad = 0;

    bool operator==(const RearAction&) const = default;
};

using RearButtonBindings = std::array<RearAction, kRearButtonCount>;

struct ActionEntry {
    std::string_view name;
    RearAction action;
};

inline constexpr std::array<ActionEntry, 20> kActionTable{{
    {"None", {}},
    {"Cross", {dualsense::button::kCross, 0}},
    {"Circle", {dualsense::button::kCircle, 0}},
    {"Square", {dualsense::button::kSquare, 0}},
    {"Triangle", {dualsense::button::kTriangle, 0}},
    {"L1", {dualsense::button::kL1, 0}},
    {"R1", {dualsense::button::kR1, 0}},
    {"L2", {dualsense::button::kL2, 0}},
    {"R2", {dualsense::button::kR2, 0}},
    {"L3", {dualsense::button::kL3, 0}},
    {"R3", {dualsense::button::kR3, 0}},
    {"Create", {dualsense::button::kCreate, 0}},
    {"Options", {dualsense::button::kOptions, 0}},
    {"PS", {dualsense::button::kPs, 0}},
    {"Touchpad", {dualsense::button::kTouchpadClick, 0}},
    {"Mute", {dualsense::button::kMute, 0}},
    {"DpadUp", {0, 0x01}},
    {"DpadDown", {0, 0x02}},
    {"DpadLeft", {0, 0x04}},
    {"DpadRight", {0, 0x08}},
}};

[[nodiscard]] constexpr bool equalsIgnoreCase(std::string_view left,
                                              std::string_view right) noexcept {
    const auto lower = [](char c) noexcept {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    };
    if (left.size() != right.size()) return false;
    for (std::size_t i = 0; i < left.size(); ++i) {
        if (lower(left[i]) != lower(right[i])) return false;
    }
    return true;
}

[[nodiscard]] constexpr std::string_view trim(std::string_view text) noexcept {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1);
    }
    return text;
}

[[nodiscard]] constexpr bool lookupAction(std::string_view name,
                                          RearAction& action) noexcept {
    for (const auto& entry : kActionTable) {
        if (equalsIgnoreCase(entry.name, name)) {
            action = entry.action;
            return true;
        }
    }
    return false;
}

[[nodiscard]] constexpr std::string_view actionName(const RearAction& action) noexcept {
    for (const auto& entry : kActionTable) {
        if (entry.action == action) return entry.name;
    }
    return "None";
}

[[nodiscard]] constexpr bool hasBindings(const RearButtonBindings& bindings) noexcept {
    for (const auto& action : bindings) {
        if (action != RearAction{}) return true;
    }
    return false;
}

[[nodiscard]] constexpr bool parseRearMap(std::string_view spec,
                                          RearButtonBindings& bindings) noexcept {
    RearButtonBindings parsed{};
    std::array<bool, kRearButtonCount> seen{};
    std::size_t position = 0;
    while (position < spec.size()) {
        auto comma = spec.find(',', position);
        if (comma == std::string_view::npos) comma = spec.size();
        const auto item = trim(spec.substr(position, comma - position));
        position = comma + 1;
        if (item.empty()) continue;

        const auto equals = item.find('=');
        if (equals == std::string_view::npos) return false;
        const auto key = trim(item.substr(0, equals));
        const auto value = trim(item.substr(equals + 1));

        std::size_t index = kRearButtonCount;
        for (std::size_t i = 0; i < kRearButtonCount; ++i) {
            if (equalsIgnoreCase(kRearButtonNames[i], key)) {
                index = i;
                break;
            }
        }
        if (index == kRearButtonCount || seen[index]) return false;
        if (!lookupAction(value, parsed[index])) return false;
        seen[index] = true;
    }
    bindings = parsed;
    return true;
}

[[nodiscard]] inline std::string formatRearMap(const RearButtonBindings& bindings) {
    std::string text;
    for (std::size_t i = 0; i < kRearButtonCount; ++i) {
        if (bindings[i] == RearAction{}) continue;
        if (!text.empty()) text += ',';
        text += kRearButtonNames[i];
        text += '=';
        text += actionName(bindings[i]);
    }
    return text.empty() ? std::string("none") : text;
}

constexpr void applyRearButtons(std::uint8_t pressed,
                                const RearButtonBindings& bindings,
                                dualsense::DualSenseInputState& state) noexcept {
    for (std::size_t i = 0; i < kRearButtonCount; ++i) {
        if ((pressed & kRearButtonMasks[i]) == 0) continue;
        const auto& action = bindings[i];
        state.buttons = static_cast<std::uint16_t>(state.buttons | action.buttons);
        state.dpad = static_cast<std::uint8_t>(state.dpad | action.dpad);
        if ((action.buttons & dualsense::button::kL2) != 0) state.l2 = 0xFF;
        if ((action.buttons & dualsense::button::kR2) != 0) state.r2 = 0xFF;
    }
}

} // namespace asb::platform::rear
