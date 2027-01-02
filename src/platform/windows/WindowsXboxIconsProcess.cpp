#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "platform/XboxIconsProcess.h"

#include <thread>
#include <utility>
#include <vector>

namespace asb::platform {
namespace {

// The bridge has ten seconds for its whole cleanup (requestGlobalSessionStop).
constexpr DWORD kStopPatienceMilliseconds = 4000;
// After a crash the saved answers of all other games are still wanted. Not for ever: a search
// that always crashes must not run in a circle.
constexpr DWORD kRestartDelayMilliseconds = 5000;
constexpr int kRestarts = 3;

std::string windowsError(const char* operation) {
    return std::string(operation) + " failed with Windows error " +
           std::to_string(GetLastError()) + '.';
}

class ScopedHandle {
public:
    explicit ScopedHandle(HANDLE handle = nullptr) noexcept : handle_(handle) {}
    ~ScopedHandle() { if (handle_) CloseHandle(handle_); }
    ScopedHandle(ScopedHandle&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}
    ScopedHandle& operator=(ScopedHandle&&) = delete;
    [[nodiscard]] HANDLE get() const noexcept { return handle_; }
    [[nodiscard]] explicit operator bool() const noexcept { return handle_ != nullptr; }

private:
    HANDLE handle_;
};

// One run of the icon finder, in a job of its own so that it can be ended with everything it started.
// The job does not end it when the bridge dies: it notices that by itself (--owner-pid) and first
// takes its tests out of the running game.
struct Running {
    ScopedHandle job, process;
};

std::unique_ptr<Running> launch(std::string& error) {
    std::vector<wchar_t> executable(32768);
    const DWORD length = GetModuleFileNameW(nullptr, executable.data(),
                                            static_cast<DWORD>(executable.size()));
    if (length == 0 || length >= executable.size()) {
        error = windowsError("GetModuleFileName");
        return {};
    }
    ScopedHandle job(CreateJobObjectW(nullptr, nullptr));
    if (!job) {
        error = windowsError("CreateJobObject(icon finder)");
        return {};
    }
    std::wstring command = L"\"" + std::wstring(executable.data()) +
                           L"\" xbox-icons --owner-pid " + std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION started{};
    if (!CreateProcessW(executable.data(), command.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr,
                        &startup, &started)) {
        error = windowsError("Starting the icon finder");
        return {};
    }
    ScopedHandle process(started.hProcess);
    const ScopedHandle thread(started.hThread);
    if (!AssignProcessToJobObject(job.get(), process.get()) ||
        ResumeThread(thread.get()) == static_cast<DWORD>(-1)) {
        error = windowsError("Putting the icon finder into its job");
        TerminateProcess(process.get(), 1);
        return {};
    }
    return std::make_unique<Running>(std::move(job), std::move(process));
}

class WindowsXboxIconsProcess final : public XboxIconsProcess {
public:
    WindowsXboxIconsProcess(ScopedHandle stopEvent, std::unique_ptr<Running> first,
                            std::function<void(std::uint32_t)> ended)
        : stopEvent_(std::move(stopEvent)),
          watcher_([this, now = std::move(first), ended = std::move(ended)]() mutable {
              for (int restarts = 0; now; ++restarts) {
                  ended(finish(*now));
                  now.reset();
                  if (restarts == kRestarts ||
                      WaitForSingleObject(stopEvent_.get(), kRestartDelayMilliseconds) != WAIT_TIMEOUT) {
                      return;
                  }
                  std::string ignored;
                  now = launch(ignored);
              }
          }) {}

    ~WindowsXboxIconsProcess() override { stop(); }

    void stop() noexcept override {
        if (!watcher_.joinable()) return;
        SetEvent(stopEvent_.get());
        watcher_.join();
    }

private:
    // Waits for its end, which is asked for by the stop event and forced a few seconds later.
    DWORD finish(const Running& run) const noexcept {
        const HANDLE either[] = {run.process.get(), stopEvent_.get()};
        if (WaitForMultipleObjects(2, either, FALSE, INFINITE) != WAIT_OBJECT_0 &&
            WaitForSingleObject(run.process.get(), kStopPatienceMilliseconds) != WAIT_OBJECT_0) {
            TerminateJobObject(run.job.get(), 1);
            WaitForSingleObject(run.process.get(), INFINITE);
        }
        DWORD exitCode = 0;
        GetExitCodeProcess(run.process.get(), &exitCode);
        return exitCode;
    }

    ScopedHandle stopEvent_;
    std::thread watcher_;
};

} // namespace

std::wstring xboxIconsStopEventName(std::uint32_t ownerProcessId) {
    return L"Local\\ApexSenseBridge.XboxIcons." + std::to_wstring(ownerProcessId) + L".Stop";
}

std::unique_ptr<XboxIconsProcess> startXboxIconsProcess(
    std::function<void(std::uint32_t)> ended, std::string& error) {
    ScopedHandle stopEvent(CreateEventW(nullptr, TRUE, FALSE,
                                        xboxIconsStopEventName(GetCurrentProcessId()).c_str()));
    if (!stopEvent) {
        error = windowsError("CreateEvent(icon finder stop)");
        return {};
    }
    auto first = launch(error);
    if (!first) return {};
    error.clear();
    return std::make_unique<WindowsXboxIconsProcess>(std::move(stopEvent), std::move(first),
                                                     std::move(ended));
}

} // namespace asb::platform
