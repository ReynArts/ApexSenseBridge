#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace asb::platform {

// "xbox-icons" as a process of its own beside the bridge: it changes code inside running games,
// and a mistake in there must never take the controller away.
class XboxIconsProcess {
public:
    virtual ~XboxIconsProcess() = default;
    // Asks it to undo its tests and to end, and ends it by force after a few seconds.
    virtual void stop() noexcept = 0;
};

// Signalled: the icon finder that the bridge with this process id has started shall end.
[[nodiscard]] std::wstring xboxIconsStopEventName(std::uint32_t ownerProcessId);

// Starts this same executable, and again when it ends although nobody has asked it to (three times
// at most). `ended` is called from another thread each time the process is gone, for whatever reason.
[[nodiscard]] std::unique_ptr<XboxIconsProcess> startXboxIconsProcess(
    std::function<void(std::uint32_t exitCode)> ended, std::string& error);

} // namespace asb::platform
