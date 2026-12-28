#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace asb::cli {

namespace detail {

template <std::size_t Size>
[[nodiscard]] bool listed(const std::array<std::string_view, Size>& names, std::string_view value) {
    for (const auto name : names) {
        if (name == value) return true;
    }
    return false;
}

} // namespace detail

[[nodiscard]] inline std::vector<std::string> singleBridgeArguments(
    const std::vector<std::string>& options) {
    std::vector<std::string> result{"bridge-triggers"};
    for (const auto& option : options) {
        if (option != "--no-rumble-mirror") result.push_back(option);
    }
    return result;
}

[[nodiscard]] inline std::vector<std::string> childBridgeArguments(
    const std::vector<std::string>& options, const std::string& devicePath) {
    constexpr std::array<std::string_view, 6> kFlags{
        "--no-rumble-mirror", "--parallel-child", "--audio-routing",
        "--microphone-routing", "--audio-haptics", "--audio-haptics-replace-vibration"};
    constexpr std::array<std::string_view, 19> kValues{
        "--device-path", "--session-token", "--session-owner-pid",
        "--stop-file", "--parent-pid", "--virtual-identity",
        "--rumble-mirror-name", "--rumble-mirror-slot",
        "--audio-output", "--audio-gain", "--microphone-device",
        "--audio-haptics-pid", "--audio-haptics-strength", "--audio-haptics-delay",
        "--audio-haptics-hooves", "--audio-haptics-model",
        "--telemetry-json", "--apex-profile", "--xinput-index"};
    std::vector<std::string> result{"bridge-triggers"};
    for (std::size_t index = 0; index < options.size(); ++index) {
        if (detail::listed(kFlags, options[index])) continue;
        if (detail::listed(kValues, options[index])) {
            ++index;
            continue;
        }
        result.push_back(options[index]);
    }
    result.push_back("--device-path");
    result.push_back(devicePath);
    result.push_back("--parallel-child");
    return result;
}

struct DualBridgeCandidate {
    std::string path;
    std::wstring containerId;
    bool answers = false;
};

[[nodiscard]] inline std::vector<std::size_t> selectDualBridgePair(
    const std::vector<DualBridgeCandidate>& candidates, std::string_view preferredPath) {
    std::vector<std::size_t> order;
    for (std::size_t index = 0; index < candidates.size(); ++index) {
        if (!candidates[index].answers) continue;
        if (!preferredPath.empty() && candidates[index].path == preferredPath) {
            order.insert(order.begin(), index);
        } else {
            order.push_back(index);
        }
    }
    std::vector<std::size_t> pair;
    for (const auto index : order) {
        if (!pair.empty() && !candidates[index].containerId.empty() &&
            candidates[index].containerId == candidates[pair.front()].containerId) {
            continue;
        }
        pair.push_back(index);
        if (pair.size() == 2) return pair;
    }
    return {};
}

} // namespace asb::cli
