#ifdef NDEBUG
#undef NDEBUG
#endif

#include "platform/AudioFloodDetector.h"

#include <cassert>
#include <chrono>

int main() {
    using asb::platform::AudioFloodDetector;
    using namespace std::chrono_literals;
    const auto start = AudioFloodDetector::Clock::time_point{} + 1h;

    AudioFloodDetector live(48000);
    auto now = start;
    for (int packet = 0; packet < 6000; ++packet) {
        now += 10ms;
        assert(!live.observe(480, now));
    }
    now += 30s;
    for (int packet = 0; packet < 50; ++packet) assert(!live.observe(480, now));
    for (int packet = 0; packet < 6000; ++packet) {
        now += 10ms;
        assert(!live.observe(480, now));
    }

    AudioFloodDetector ended(48000);
    now = start;
    int packets = 0;
    while (!ended.observe(480, now)) {
        now += 400us;
        ++packets;
        assert(packets < 1000);
    }
    assert(packets >= 100);
    assert(now - start < 100ms);
    return 0;
}
