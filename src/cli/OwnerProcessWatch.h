#pragma once

#include <cstdint>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace asb::cli {

// Keep one handle for the helper lifetime, even if Windows reuses the owner's PID.
#ifdef _WIN32
class OwnerProcessWatch {
public:
    explicit OwnerProcessWatch(std::uint32_t processId) {
        if (processId == 0) return;
        handle_ = OpenProcess(SYNCHRONIZE, FALSE, processId);
        if (handle_ == nullptr) exited_ = true;
    }
    ~OwnerProcessWatch() {
        if (handle_ != nullptr) CloseHandle(handle_);
    }
    OwnerProcessWatch(const OwnerProcessWatch&) = delete;
    OwnerProcessWatch& operator=(const OwnerProcessWatch&) = delete;

    [[nodiscard]] bool exited() const {
        if (exited_) return true;
        if (handle_ == nullptr) return false;
        return WaitForSingleObject(handle_, 0) != WAIT_TIMEOUT;
    }

private:
    HANDLE handle_ = nullptr;
    bool exited_ = false;
};

#else
struct OwnerProcessWatch {
    explicit OwnerProcessWatch(std::uint32_t) {}
    bool exited() const { return false; }
};
#endif
} // namespace asb::cli
