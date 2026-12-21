#ifdef NDEBUG
#undef NDEBUG
#endif

#include "platform/AudioRouting.h"

#include <cassert>
#include <cmath>

int main() {
    using namespace asb::platform;

    AudioTestMeter empty;
    assert(empty.samples == 0);
    assert(empty.rms() == 0.0f);
    assert(empty.peak == 0.0f);

    AudioTestMeter meter;
    meter.observe(0.25f);
    meter.observe(-0.5f);
    meter.observe(0.0f);
    meter.observe(-0.25f);
    assert(meter.samples == 4);
    assert(std::fabs(meter.peak - 0.5f) < 1e-6f);
    const float expectedRms = static_cast<float>(
        std::sqrt((0.0625 + 0.25 + 0.0 + 0.0625) / 4.0));
    assert(std::fabs(meter.rms() - expectedRms) < 1e-6f);

    AudioTestMeter silent;
    for (int index = 0; index < 16; ++index) silent.observe(0.0f);
    assert(silent.rms() == 0.0f);
    assert(silent.peak == 0.0f);

    AudioTestMeter fullScale;
    fullScale.observe(1.0f);
    fullScale.observe(-1.0f);
    assert(fullScale.peak == 1.0f);
    assert(std::fabs(fullScale.rms() - 1.0f) < 1e-6f);

    return 0;
}
