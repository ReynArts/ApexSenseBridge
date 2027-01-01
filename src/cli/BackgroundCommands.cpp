#include "cli/Commands.h"
#include "cli/CommandSupport.h"
#include "platform/PhysicalControllerIsolation.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace asb::cli {

std::atomic_bool g_stopRequested{false};

#ifdef _WIN32
namespace {
BOOL WINAPI consoleHandler(DWORD event) {
    if (event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT ||
        event == CTRL_CLOSE_EVENT || event == CTRL_LOGOFF_EVENT ||
        event == CTRL_SHUTDOWN_EVENT) {
        g_stopRequested.store(true, std::memory_order_relaxed);
        return TRUE;
    }
    return FALSE;
}
} // namespace
#endif

void installConsoleHandler() {
#ifdef _WIN32
    SetConsoleCtrlHandler(consoleHandler, TRUE);
#endif
}

int commandWatchdog(int argc, char** argv) {
    if (argc != 3 && argc != 4) return 1;
    try {
        const auto processId = std::stoul(argv[2]);
        if (processId == 0 || processId > 0xFFFFFFFFUL) return 1;
        const std::string_view sessionToken = argc == 4 ? argv[3] : "";
        std::string controllerError;
        const int controllerStatus =
            asb::platform::TemporaryPhysicalControllerIsolation::watchAndRecover(
                static_cast<std::uint32_t>(processId), sessionToken,
                controllerError);
        return controllerStatus == 0 ? 0 : 2;
    } catch (...) {
        return 1;
    }
}

} // namespace asb::cli
