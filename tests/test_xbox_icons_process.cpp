#ifdef NDEBUG
#undef NDEBUG
#endif

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "platform/XboxIconsProcess.h"

#include <atomic>
#include <cassert>
#include <cstdint>
#include <string>
#include <string_view>

// This executable plays all parts: startXboxIconsProcess() starts it again with "xbox-icons".
namespace {

constexpr wchar_t kPart[] = L"ASB_TEST_ICONS_PART";

std::wstring aliveName(DWORD owner) {
    return L"Local\\ApexSenseBridge.Test.XboxIcons." + std::to_wstring(owner);
}

std::wstring cleanName(DWORD owner) { return aliveName(owner) + L".Clean"; }

int child(const std::string& ownerText) {
    const auto owner = static_cast<DWORD>(std::stoul(ownerText));
    const HANDLE bridge = OpenProcess(SYNCHRONIZE, FALSE, owner);
    const HANDLE stop = OpenEventW(SYNCHRONIZE, FALSE,
                                   asb::platform::xboxIconsStopEventName(owner).c_str());
    const HANDLE alive = CreateEventW(nullptr, TRUE, FALSE, aliveName(owner).c_str());
    if (!stop || !alive) return 90;
    wchar_t part[32]{};
    GetEnvironmentVariableW(kPart, part, 32);
    const std::wstring_view how = part;
    SetEvent(alive);
    if (how == L"crash") return 7;
    if (how == L"deaf") Sleep(30000);
    const HANDLE either[] = {stop, bridge};
    if (WaitForMultipleObjects(2, either, FALSE, 30000) >= WAIT_OBJECT_0 + 2) return 91;
    Sleep(300); // takes its tests out of the game
    const HANDLE clean = OpenEventW(EVENT_MODIFY_STATE, FALSE, cleanName(owner).c_str());
    if (clean) SetEvent(clean);
    return 0;
}

struct Run {
    explicit Run(const wchar_t* part) {
        SetEnvironmentVariableW(kPart, part);
        std::string error;
        process = asb::platform::startXboxIconsProcess(
            [this](std::uint32_t code) { exitCode = code; ++ends; }, error);
        assert(process && error.empty());
        assert(WaitForSingleObject(alive, 10000) == WAIT_OBJECT_0);
    }
    ~Run() { CloseHandle(alive); }

    HANDLE alive = CreateEventW(nullptr, TRUE, FALSE, aliveName(GetCurrentProcessId()).c_str());
    std::atomic<std::uint32_t> exitCode{1000};
    std::atomic_int ends{0};
    std::unique_ptr<asb::platform::XboxIconsProcess> process;
};

// A bridge that dies without any cleanup.
int dyingOwner() {
    Run run(L"obey");
    TerminateProcess(GetCurrentProcess(), 5);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 4 && std::string_view(argv[1]) == "xbox-icons" &&
        std::string_view(argv[2]) == "--owner-pid") {
        return child(argv[3]);
    }
    if (argc == 2 && std::string_view(argv[1]) == "dying-owner") return dyingOwner();

    {
        Run run(L"obey");
        assert(run.ends == 0);
        run.process->stop();
        assert(run.ends == 1 && run.exitCode == 0);
        run.process->stop();
        run.process.reset();
        assert(run.ends == 1);
    }
    {
        // Gone by itself: known at once, without anybody asking.
        Run run(L"crash");
        for (int i = 0; i < 500 && run.ends == 0; ++i) Sleep(10);
        assert(run.ends == 1 && run.exitCode == 7);
        // And started again, because the other games still need it.
        ResetEvent(run.alive);
        SetEnvironmentVariableW(kPart, L"obey");
        assert(WaitForSingleObject(run.alive, 15000) == WAIT_OBJECT_0);
        assert(run.ends == 1);
        run.process->stop();
        assert(run.ends == 2 && run.exitCode == 0);
    }
    {
        Run run(L"deaf");
        const auto begin = GetTickCount64();
        run.process.reset();
        assert(run.ends == 1 && run.exitCode == 1);
        assert(GetTickCount64() - begin < 8000);
    }
    {
        wchar_t path[1024]{};
        GetModuleFileNameW(nullptr, path, 1024);
        std::wstring command = L"\"" + std::wstring(path) + L"\" dying-owner";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION owner{};
        assert(CreateProcessW(path, command.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED,
                              nullptr, nullptr, &startup, &owner));
        const HANDLE clean = CreateEventW(nullptr, TRUE, FALSE, cleanName(owner.dwProcessId).c_str());
        assert(clean && ResumeThread(owner.hThread) != static_cast<DWORD>(-1));
        assert(WaitForSingleObject(owner.hProcess, 15000) == WAIT_OBJECT_0);
        DWORD code = 0;
        assert(GetExitCodeProcess(owner.hProcess, &code) && code == 5);
        // The event of the child lives exactly as long as the child does.
        bool gone = false;
        for (int i = 0; i < 500 && !gone; ++i) {
            const HANDLE alive = OpenEventW(SYNCHRONIZE, FALSE, aliveName(owner.dwProcessId).c_str());
            gone = alive == nullptr;
            if (alive) CloseHandle(alive);
            Sleep(10);
        }
        assert(gone);
        // It had the time to clean up although the bridge was dead.
        assert(WaitForSingleObject(clean, 0) == WAIT_OBJECT_0);
        CloseHandle(clean);
        CloseHandle(owner.hThread);
        CloseHandle(owner.hProcess);
    }
    return 0;
}
