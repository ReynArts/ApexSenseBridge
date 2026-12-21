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

    // The diagnostic chime uses exact stream time: left C5, right E5, then
    // both G5, followed by silence. It must never jump at WASAPI buffer
    // boundaries (960 frames at 48 kHz).
    auto frame = audioTestToneFrame(50.0, 2000.0);
    assert(std::fabs(frame.left) < 0.2f && frame.right == 0.0f);
    frame = audioTestToneFrame(400.0, 2000.0);
    assert(frame.left == 0.0f && std::fabs(frame.right) < 0.2f);
    frame = audioTestToneFrame(900.0, 2000.0);
    assert(std::fabs(frame.left) > 0.01f && frame.left == frame.right);
    frame = audioTestToneFrame(1300.0, 2000.0);
    assert(frame.left == 0.0f && frame.right == 0.0f);
    frame = audioTestToneFrame(1600.0, 2000.0);
    assert(frame.left == 0.0f && frame.right == 0.0f);
    frame = audioTestToneFrame(1999.0, 2000.0);
    assert(frame.left == 0.0f && frame.right == 0.0f);
    frame = audioTestToneFrame(2000.0, 2000.0);
    assert(frame.left == 0.0f && frame.right == 0.0f);

    AudioTestToneFrame previous;
    float maximumStep = 0.0f;
    for (int index = 0; index < 96000; ++index) {
        const auto current = audioTestToneFrame(
            static_cast<double>(index) * 1000.0 / 48000.0, 2000.0);
        const float stepLeft = std::fabs(current.left - previous.left);
        const float stepRight = std::fabs(current.right - previous.right);
        if (stepLeft > maximumStep) maximumStep = stepLeft;
        if (stepRight > maximumStep) maximumStep = stepRight;
        previous = current;
    }
    assert(maximumStep < 0.035f);

    // A duration ending in the middle of a note fades out instead of clicking.
    frame = audioTestToneFrame(995.0, 1000.0);
    assert(std::fabs(frame.left) < 0.02f && std::fabs(frame.right) < 0.02f);

    return 0;
}
