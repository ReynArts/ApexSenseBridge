#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace asb::cli {

struct XboxIconsOptions {
    std::filesystem::path folder;       // empty: the default folder
    std::uint32_t ownerProcessId = 0;   // the bridge that started the command; 0: started by hand
};

[[nodiscard]] inline bool parseXboxIconsOptions(int argc, char** argv, XboxIconsOptions& options,
                                                std::string& error) {
    for (int i = 2; i < argc; ++i) {
        const std::string_view value = argv[i];
        if (value == "--folder") {
            if (++i >= argc || argv[i][0] == '\0') {
                error = "--folder requires a path.";
                return false;
            }
            options.folder = argv[i];
        } else if (value == "--owner-pid") {
            error = "--owner-pid requires a process id.";
            const std::string text = ++i < argc ? argv[i] : "";
            if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos) return false;
            try {
                const auto parsed = std::stoull(text);
                if (parsed == 0 || parsed > 0xFFFFFFFFULL) return false;
                options.ownerProcessId = static_cast<std::uint32_t>(parsed);
            } catch (...) { return false; }
        } else {
            error = "Unknown xbox-icons option: " + std::string(value);
            return false;
        }
    }
    error.clear();
    return true;
}

} // namespace asb::cli
