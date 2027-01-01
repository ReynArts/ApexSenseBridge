#include "cli/Commands.h"

#include <string_view>

// Keep the same argument format as the single-executable CLI fallback.
int main(int argc, char** argv) {
    if (argc < 2) return 1;
    const std::string_view command(argv[1]);
#if defined(ASB_ROLE_DOCK)
    if (command == "dock-profile-sync") return asb::cli::commandDockProfileSync(argc, argv);
#elif defined(ASB_ROLE_RGB)
    if (command == "lightbar-idle") return asb::cli::commandLightbarIdle(argc, argv);
#elif defined(ASB_ROLE_RECOVERY)
    if (command == "hidhide-watchdog") return asb::cli::commandWatchdog(argc, argv);
#endif
    return 1;
}
