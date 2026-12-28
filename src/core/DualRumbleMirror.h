#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#endif

namespace asb::core {

struct DualRumbleSample {
    std::uint64_t timestampMs = 0;
    std::uint64_t lastActiveMs = 0;
    std::uint8_t left = 0;
    std::uint8_t right = 0;
};

inline constexpr std::uint64_t kOwnRumbleMemoryMs = 300000;
inline constexpr std::uint64_t kMirroredRumbleTimeoutMs = 5000;

[[nodiscard]] inline DualRumbleSample mirroredRumble(
    const DualRumbleSample& own, const DualRumbleSample& other, std::uint64_t nowMs) noexcept {
    if (own.lastActiveMs != 0 && nowMs - own.lastActiveMs <= kOwnRumbleMemoryMs) return {};
    if (other.timestampMs == 0 || nowMs - other.timestampMs > kMirroredRumbleTimeoutMs) return {};
    return other;
}

class DualRumbleMirror {
public:
    DualRumbleMirror() = default;
    ~DualRumbleMirror() { close(); }
    DualRumbleMirror(const DualRumbleMirror&) = delete;
    DualRumbleMirror& operator=(const DualRumbleMirror&) = delete;

    bool create(std::string_view name) noexcept {
#ifdef _WIN32
        close();
        const std::wstring wide(name.begin(), name.end());
        mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                      0, sizeof(Shared), wide.c_str());
        if (mapping_ == nullptr) return false;
        view_ = static_cast<Shared*>(MapViewOfFile(mapping_, FILE_MAP_ALL_ACCESS, 0, 0,
                                                  sizeof(Shared)));
        if (view_ == nullptr) {
            close();
            return false;
        }
        view_->magic = kMagic;
        view_->version = kVersion;
        return true;
#else
        (void)name;
        return false;
#endif
    }

    bool open(std::string_view name, int slot) noexcept {
#ifdef _WIN32
        close();
        if (slot < 0 || slot > 1) return false;
        const std::wstring wide(name.begin(), name.end());
        mapping_ = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, wide.c_str());
        if (mapping_ == nullptr) return false;
        view_ = static_cast<Shared*>(MapViewOfFile(mapping_, FILE_MAP_ALL_ACCESS, 0, 0,
                                                  sizeof(Shared)));
        if (view_ == nullptr) {
            close();
            return false;
        }
        if (view_->magic != kMagic || view_->version != kVersion) {
            close();
            return false;
        }
        slot_ = slot;
        return true;
#else
        (void)name;
        (void)slot;
        return false;
#endif
    }

    [[nodiscard]] bool active() const noexcept { return view_ != nullptr; }

    void clear(int slot) noexcept {
#ifdef _WIN32
        if (view_ == nullptr || slot < 0 || slot > 1) return;
        view_->slots[slot].values.store(0, std::memory_order_relaxed);
        view_->slots[slot].timestampMs.store(0, std::memory_order_release);
#else
        (void)slot;
#endif
    }

    void publish(std::uint8_t left, std::uint8_t right) noexcept {
#ifdef _WIN32
        if (view_ == nullptr || slot_ < 0 || slot_ > 1) return;
        auto& slot = view_->slots[slot_];
        const std::uint32_t packed =
            static_cast<std::uint32_t>(left) | (static_cast<std::uint32_t>(right) << 8);
        const auto now = GetTickCount64();
        slot.values.store(packed, std::memory_order_relaxed);
        if (packed != 0) slot.lastActiveMs.store(now, std::memory_order_relaxed);
        slot.timestampMs.store(now, std::memory_order_release);
#else
        (void)left;
        (void)right;
#endif
    }

    [[nodiscard]] DualRumbleSample own() const noexcept {
        return read(slot_);
    }

    [[nodiscard]] DualRumbleSample other() const noexcept {
        return read(slot_ == 0 ? 1 : 0);
    }

    [[nodiscard]] static std::uint64_t nowMs() noexcept {
#ifdef _WIN32
        return GetTickCount64();
#else
        return 0;
#endif
    }

    void close() noexcept {
#ifdef _WIN32
        if (view_ != nullptr) {
            UnmapViewOfFile(view_);
            view_ = nullptr;
        }
        if (mapping_ != nullptr) {
            CloseHandle(mapping_);
            mapping_ = nullptr;
        }
        slot_ = -1;
#endif
    }

private:
    static constexpr std::uint64_t kMagic = 0x41534244554D4231ULL;
    static constexpr std::uint64_t kVersion = 1;

    struct Slot {
        std::atomic<std::uint64_t> timestampMs;
        std::atomic<std::uint64_t> lastActiveMs;
        std::atomic<std::uint32_t> values;
    };
    struct Shared {
        std::uint64_t magic;
        std::uint64_t version;
        Slot slots[2];
    };

    [[nodiscard]] DualRumbleSample read(int slot) const noexcept {
        DualRumbleSample sample{};
#ifdef _WIN32
        if (view_ == nullptr || slot < 0 || slot > 1) return sample;
        const auto& source = view_->slots[slot];
        sample.timestampMs = source.timestampMs.load(std::memory_order_acquire);
        sample.lastActiveMs = source.lastActiveMs.load(std::memory_order_relaxed);
        const auto values = source.values.load(std::memory_order_relaxed);
        sample.left = static_cast<std::uint8_t>(values & 0xFF);
        sample.right = static_cast<std::uint8_t>((values >> 8) & 0xFF);
#else
        (void)slot;
#endif
        return sample;
    }

#ifdef _WIN32
    HANDLE mapping_ = nullptr;
    Shared* view_ = nullptr;
#endif
    int slot_ = -1;
};

} // namespace asb::core
