#ifdef NDEBUG
#undef NDEBUG
#endif

#include "flydigi/ChargingDock.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

int litLedCount(const asb::flydigi::ChargingDockRgb& rgb) {
    int count = 0;
    for (int index = 0; index < asb::flydigi::kChargingDockLedCount; ++index) {
        if (rgb[static_cast<std::size_t>(index) * 3 + 0] != 0 ||
            rgb[static_cast<std::size_t>(index) * 3 + 1] != 0 ||
            rgb[static_cast<std::size_t>(index) * 3 + 2] != 0) {
            ++count;
        }
    }
    return count;
}

} // namespace

int main() {
    using namespace asb::flydigi;

    int rowTotal = 0;
    for (const int length : kChargingDockRowLengths) rowTotal += length;
    assert(rowTotal == kChargingDockLedCount);

    const auto one = renderChargingDockProfileDigit(1);
    const auto two = renderChargingDockProfileDigit(2);
    const auto three = renderChargingDockProfileDigit(3);
    const auto four = renderChargingDockProfileDigit(4);

    // Each digit is a large, distinct figure in the middle of the triangle.
    assert(litLedCount(one) >= 20);
    assert(litLedCount(two) >= 30);
    assert(litLedCount(three) >= 30);
    assert(litLedCount(four) >= 25);
    assert(one != two && two != three && three != four && one != four);

    // The outer top and bottom rows are deliberately empty; the digit occupies
    // the wide centre of the matrix.
    for (int col = 0; col < kChargingDockRowLengths.front(); ++col) {
        assert(one[static_cast<std::size_t>(col) * 3 + 0] == 0);
        assert(two[static_cast<std::size_t>(col) * 3 + 0] == 0);
    }
    for (const auto& rgb : {one, two, three, four}) {
        const auto firstLed = static_cast<std::size_t>(kChargingDockLedCount - 3) * 3;
        assert(rgb[firstLed] == 0 && rgb[firstLed + 1] == 0 && rgb[firstLed + 2] == 0);
        // The top lit LEDs are brighter cyan; the lower ones are deeper blue.
        int topLit = -1;
        int bottomLit = -1;
        for (int index = 0; index < kChargingDockLedCount; ++index) {
            const auto offset = static_cast<std::size_t>(index) * 3;
            if (rgb[offset] == 0 && rgb[offset + 1] == 0 && rgb[offset + 2] == 0) continue;
            if (topLit < 0) topLit = index;
            bottomLit = index;
        }
        assert(topLit >= 0 && bottomLit > topLit);
        assert(rgb[static_cast<std::size_t>(topLit) * 3 + 1] >=
               rgb[static_cast<std::size_t>(bottomLit) * 3 + 1]);
    }

    // Out-of-range digits clamp to the nearest valid profile.
    assert(renderChargingDockProfileDigit(0) == one);
    assert(renderChargingDockProfileDigit(9) == four);

    // The upload blob is a six-byte custom-lighting header and one 162-LED frame.
    const auto blob = buildChargingDockLightingBlob(two, 60, 1);
    assert(blob.size() == 6 + kChargingDockLedCount * 3);
    assert(blob[0] == 1);   // frame count
    assert(blob[1] == 1);   // period (20 ms units)
    assert(blob[2] == 60);  // brightness
    assert(blob[3] == 3);   // custom mode
    assert(blob[4] == 0);   // direction
    assert(blob[5] == 0);   // palette size
    assert(std::equal(two.begin(), two.end(), blob.begin() + 6));

    // Defaults are valid for the dock.
    const auto defaultBlob = buildChargingDockLightingBlob(one);
    assert(defaultBlob[2] == kChargingDockProfileBrightness);
    assert(defaultBlob[2] >= 1 && defaultBlob[2] <= 100);
    assert(buildChargingDockLightingBlob(one, 0)[2] == kChargingDockProfileBrightness);
    assert(buildChargingDockLightingBlob(one, 255)[2] == 100);
    return 0;
}
