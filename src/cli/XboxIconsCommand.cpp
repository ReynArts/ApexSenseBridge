#include "cli/CommandSupport.h"
#include "cli/Commands.h"
#include "cli/XboxIconsOptions.h"
#include "platform/XboxIconsProcess.h"

#include "xbox_icons/IconWatch.h"
#include "xbox_icons/PadRouter.h"
#include "xbox_icons/Toast.h"

#include <windows.h>

#include <cstdio>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace asb::cli {
namespace {

constexpr std::uintmax_t kLogLimit = 1 << 20;

std::filesystem::path defaultFolder() {
    std::wstring base(32768, L'\0');
    base.resize(GetEnvironmentVariableW(L"LOCALAPPDATA", base.data(), static_cast<DWORD>(base.size())));
    return base.empty() ? std::filesystem::path{}
                        : std::filesystem::path(base) / L"ApexSenseBridge" / L"xbox-icons";
}

// The list of games that are searched by themselves comes with the program.
void bringGameList(const std::filesystem::path& folder) {
    std::wstring executable(32768, L'\0');
    executable.resize(GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size())));
    std::error_code ignored;
    std::filesystem::copy_file(std::filesystem::path(executable).replace_filename(L"xbox_icon_games.json"),
                               folder / L"games.json",
                               std::filesystem::copy_options::update_existing, ignored);
}

// Ctrl+C sets g_stopRequested by itself; this does the same when the named event is signalled
// or the bridge that started the command is gone.
class StopWatcher {
public:
    explicit StopWatcher(DWORD owner) {
        const DWORD who = owner ? owner : GetCurrentProcessId();
        handles_[count_++] = done_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        handles_[count_++] = CreateEventW(nullptr, TRUE, FALSE,
                                          asb::platform::xboxIconsStopEventName(who).c_str());
        if (owner) handles_[count_++] = OpenProcess(SYNCHRONIZE, FALSE, owner);
        for (DWORD i = 0; i < count_; ++i) {
            if (handles_[i]) continue;
            closeHandles();
            throw std::runtime_error("the bridge that started this command is not there any more");
        }
        thread_ = std::thread([this] {
            const DWORD which = WaitForMultipleObjects(count_, handles_, FALSE, INFINITE);
            g_stopRequested.store(true);
            // The bridge is gone, so nobody else would end a cleanup that hangs.
            if (which == WAIT_OBJECT_0 + 2 && WaitForSingleObject(done_, 10000) == WAIT_TIMEOUT) {
                TerminateProcess(GetCurrentProcess(), 1);
            }
        });
    }
    ~StopWatcher() {
        SetEvent(done_);
        thread_.join();
        closeHandles();
    }
    StopWatcher(const StopWatcher&) = delete;
    StopWatcher& operator=(const StopWatcher&) = delete;

private:
    void closeHandles() noexcept {
        for (DWORD i = 0; i < count_; ++i) if (handles_[i]) CloseHandle(handles_[i]);
    }

    HANDLE handles_[3]{};
    DWORD count_ = 0;
    HANDLE done_ = nullptr;
    std::thread thread_;
};

} // namespace

int commandXboxIcons(int argc, char** argv) {
    g_stopRequested.store(false, std::memory_order_relaxed);
    XboxIconsOptions options{};
    std::string error;
    if (!parseXboxIconsOptions(argc, argv, options, error)) {
        std::cerr << error << "\nUsage: ApexSenseBridge xbox-icons [--folder PATH]\n";
        return 1;
    }
    if (options.folder.empty()) options.folder = defaultFolder();
    if (options.folder.empty()) {
        std::cerr << "LOCALAPPDATA is not set; use --folder PATH.\n";
        return 1;
    }
    // After a crash the process has to be gone at once: the bridge gives the controller back at
    // that moment, and the error window of Windows would keep it waiting.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); // the pictures of a game in its own pixels

    std::error_code ignored;
    std::filesystem::create_directories(options.folder, ignored);
    bringGameList(options.folder);
    const auto logPath = options.folder / L"xbox-icons.log";
    const auto logSize = std::filesystem::file_size(logPath, ignored);
    std::ofstream file(logPath, std::ios::binary |
                                    (!ignored && logSize > kLogLimit ? std::ios::trunc : std::ios::app));
    std::mutex logMutex;
    const asb::icons::Log log = [&](const std::string& text) {
        SYSTEMTIME now{};
        GetLocalTime(&now);
        const auto line = std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02} {}\n", now.wYear, now.wMonth,
                                      now.wDay, now.wHour, now.wMinute, now.wSecond, text);
        const std::lock_guard lock(logMutex);
        std::cout << line << std::flush;
        file << line << std::flush;
    };

    try {
        const StopWatcher stopWatcher(options.ownerProcessId);
        asb::icons::PadRouter pads;
        asb::icons::Toast toast; // says over the game that a search runs, and how it has ended
        asb::icons::WatchOptions watch;
        watch.folder = options.folder;
        // The bridge keeps both virtual pads for its own lifetime, also while the controller
        // sleeps: false means that there is no bridge, or that the Xbox pad does not come.
        watch.twoPads = [&pads] {
            if (!pads.ready()) return false;
            asb::icons::arrive(pads);
            if (pads.plugged().xbox) return true;
            pads.plug(true, false);
            return false;
        };
        watch.onePad = [&pads] { pads.plug(true, false); };
        watch.notify = [&toast](const asb::icons::Notice& notice) { toast.show(notice); };
        log("xbox-icons begins");
        asb::icons::IconWatch(std::move(watch), log).run(g_stopRequested);
        log("xbox-icons ends");
        return 0;
    } catch (const std::exception& failure) {
        log(std::string("xbox-icons failed: ") + failure.what());
        return 1;
    }
}

} // namespace asb::cli
