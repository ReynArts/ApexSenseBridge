#ifdef NDEBUG
#undef NDEBUG
#endif

#include "dualsense/PadRouterControl.h"

#include <cassert>

int main() {
    using namespace asb::dualsense;

    // The router plugs pads by `unplug` alone: this keeps the Xbox pad off the bus.
    const auto start = padRouterStart();
    assert(start.magic == 0); // the router writes it last
    assert(start.side == 1 && start.passthrough == 1);
    assert(start.unplug == kUnplugXbox && start.xboxReady == 0);
    assert(start.dualSenseReady == 1);

    // The worst moment for the tool to die: the real controller is shut off, the DualSense is
    // unplugged and a button is held.
    auto left = padRouterStart();
    left.magic = kPadRouterMagic;
    left.side = 0;
    left.passthrough = 0;
    left.unplug = kUnplugDualSense;
    left.buttons = 0x80;
    left.lx = left.ly = left.rx = left.ry = 24000;
    left.lt = left.rt = 255;
    left.heartbeat = 42;
    left.xboxReady = 1;
    takeBackPadRouter(left);
    assert(left.side == 1 && left.passthrough == 1);
    assert(left.unplug == kUnplugXbox);
    assert(left.buttons == 0 && left.lt == 0 && left.rt == 0);
    assert(left.lx == 0 && left.ly == 0 && left.rx == 0 && left.ry == 0);
    // What the router reports stays its own.
    assert(left.magic == kPadRouterMagic && left.heartbeat == 42 && left.xboxReady == 1);
    return 0;
}
