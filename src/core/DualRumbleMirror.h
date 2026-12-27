#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#endif

namespace asb::core {

struct DualRumbleSample {
    std::uint64_t timestampMs = 0;
    std::uint8_t left = 0;
    std::uint8_t right = 0;
};

// Small shared-memory channel used by the two bridge-dual children. Each child
// publishes the rumble it received from its own virtual DualSense; the other
// child mirrors it when its own controller got no rumble (games that send
// rumble only to the primary controller). Mirrored values are never published,
// so the two children cannot echo the same command back and forth.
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
        view_->slots[0] = {};
        view_->slots[1] = {};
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

    void publish(std::uint8_t left, std::uint8_t right) noexcept {
#ifdef _WIN32
        if (view_ == nullptr || slot_ < 0 || slot_ > 1) return;
        auto& slot = view_->slots[slot_];
        const std::uint32_t packed =
            static_cast<std::uint32_t>(left) | (static_cast<std::uint32_t>(right) << 8);
        slot.values = packed;
        slot.timestampMs = GetTickCount64();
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
    static constexpr std::uint64_t kMagic = 0x41534244554D4231ULL; // "ASBDUMB1"
    static constexpr std::uint64_t kVersion = 1;

    struct Slot {
        std::uint64_t timestampMs;
        std::uint32_t values;
        std::uint32_t reserved;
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
        sample.timestampMs = source.timestampMs;
        sample.left = static_cast<std::uint8_t>(source.values & 0xFF);
        sample.right = static_cast<std::uint8_t>((source.values >> 8) & 0xFF);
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
