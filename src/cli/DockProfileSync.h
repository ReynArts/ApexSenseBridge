#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <string>

namespace asb::flydigi {
class Apex5Device;
}

namespace asb::cli {

// Long-running helper: reads the active onboard profile of the connected Apex
// controller and renders its number (1..4) as one large digit on the Flydigi
// Charging Dock 2 Pro. When the controller is off/absent it shows the fifth
// "Off" profile's preset instead (or keeps the last preset if that profile has
// no preset assigned). Tray starts it when the dock sync setting is enabled;
// it pauses while another ApexSenseBridge engine owns the controller.
int commandDockProfileSync(int argc, char** argv);

// Polls the active profile while the bridge engine owns the controller and
// updates the dock digit when it changes. While the wireless controller is
// charging, the dock's own charging animation (Space Station's "battery
// display" option) belongs on the LEDs, so uploads are paused until charging
// ends. `controllerCharging` is polled by the worker thread.
class BridgeDockProfileSync {
public:
    explicit BridgeDockProfileSync(
        asb::flydigi::Apex5Device& device,
        std::function<bool()> controllerCharging = {},
        std::function<bool()> controllerChargingKnown = {},
        std::function<bool()> controllerOff = {});
    ~BridgeDockProfileSync();
    BridgeDockProfileSync(const BridgeDockProfileSync&) = delete;
    BridgeDockProfileSync& operator=(const BridgeDockProfileSync&) = delete;

    void start();
    void stop();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace asb::cli
