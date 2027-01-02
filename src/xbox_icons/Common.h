#pragma once

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace asb::icons {

using Address = std::uint64_t;
using Bytes = std::vector<std::uint8_t>;

// Which virtual pad speaks to the game. The same numbers as in PadRouterControl::side.
enum class Pad : std::uint32_t { Xbox = 0, DualSense = 1 };

// The game is gone, or another window is in front.
struct Lost : std::runtime_error {
    explicit Lost(const char* why = "the game is not there any more") : std::runtime_error(why) {}
};

// One register that holds "which pad is this": from = the DualSense value, to = the Xbox value.
struct Exchange {
    int reg = 0; // 0 = rax, 1 = rcx, 2 = rdx, 3 = rbx, 4 = rsp ... 15 = r15
    int width = 8; // bytes that are compared: 8, 4 or 1
    std::uint32_t from = 0;
    std::uint32_t to = 0;
};

} // namespace asb::icons
