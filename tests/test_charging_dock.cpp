#ifdef NDEBUG
#undef NDEBUG
#endif

#include "flydigi/ChargingDock.h"
#include "flydigi/DockPresets.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

int litLedCount(const asb::flydigi::ChargingDockRgb& rgb) {
    int count = 0;
    for (int index = 0; index < asb::flydigi::kChargingDockLedCount; ++index) {
        if (rgb[static_cast<std::size_t>(index) * 3 + 0] != 0 ||
            rgb[static_cast<std::size_t>(index) * 3 + 1] != 0 ||
            rgb[static_cast<std::size_t>(index) * 3 + 2] != 0) {
            ++count;
        }
    }
    return count;
}

} // namespace

int main() {
    using namespace asb::flydigi;

    int rowTotal = 0;
    for (const int length : kChargingDockRowLengths) rowTotal += length;
    assert(rowTotal == kChargingDockLedCount);

    const auto one = renderChargingDockProfileDigit(1);
    const auto two = renderChargingDockProfileDigit(2);
    const auto three = renderChargingDockProfileDigit(3);
    const auto four = renderChargingDockProfileDigit(4);

    // Each digit is a large, distinct figure in the middle of the triangle.
    assert(litLedCount(one) >= 20);
    assert(litLedCount(two) >= 30);
    assert(litLedCount(three) >= 30);
    assert(litLedCount(four) >= 25);
    assert(one != two && two != three && three != four && one != four);

    // The outer top and bottom rows are deliberately empty; the digit occupies
    // the wide centre of the matrix.
    for (int col = 0; col < kChargingDockRowLengths.front(); ++col) {
        assert(one[static_cast<std::size_t>(col) * 3 + 0] == 0);
        assert(two[static_cast<std::size_t>(col) * 3 + 0] == 0);
    }
    for (const auto& rgb : {one, two, three, four}) {
        const auto firstLed = static_cast<std::size_t>(kChargingDockLedCount - 3) * 3;
        assert(rgb[firstLed] == 0 && rgb[firstLed + 1] == 0 && rgb[firstLed + 2] == 0);
        // The top lit LEDs are brighter cyan; the lower ones are deeper blue.
        int topLit = -1;
        int bottomLit = -1;
        for (int index = 0; index < kChargingDockLedCount; ++index) {
            const auto offset = static_cast<std::size_t>(index) * 3;
            if (rgb[offset] == 0 && rgb[offset + 1] == 0 && rgb[offset + 2] == 0) continue;
            if (topLit < 0) topLit = index;
            bottomLit = index;
        }
        assert(topLit >= 0 && bottomLit > topLit);
        assert(rgb[static_cast<std::size_t>(topLit) * 3 + 1] >=
               rgb[static_cast<std::size_t>(bottomLit) * 3 + 1]);
    }

    // Out-of-range digits clamp to the nearest valid profile.
    assert(renderChargingDockProfileDigit(0) == one);
    assert(renderChargingDockProfileDigit(9) == four);

    // The upload blob is a six-byte custom-lighting header and one 162-LED frame.
    const auto blob = buildChargingDockLightingBlob(two, 60, 1);
    assert(blob.size() == 6 + kChargingDockLedCount * 3);
    assert(blob[0] == 1);   // frame count
    assert(blob[1] == 1);   // period (20 ms units)
    assert(blob[2] == 60);  // brightness
    assert(blob[3] == 3);   // custom mode
    assert(blob[4] == 0);   // direction
    assert(blob[5] == 0);   // palette size
    assert(std::equal(two.begin(), two.end(), blob.begin() + 6));

    // Defaults are valid for the dock.
    const auto defaultBlob = buildChargingDockLightingBlob(one);
    assert(defaultBlob[2] == kChargingDockProfileBrightness);
    assert(defaultBlob[2] >= 1 && defaultBlob[2] <= 100);
    assert(buildChargingDockLightingBlob(one, 0)[2] == kChargingDockProfileBrightness);
    assert(buildChargingDockLightingBlob(one, 255)[2] == 100);

    // Multi-frame custom lighting: the dock loops through every 162-LED frame.
    const std::vector<ChargingDockRgb> frames{one, three, two};
    const auto animation = buildChargingDockLightingBlob(frames, 80, 5);
    assert(animation.size() == 6 + frames.size() * kChargingDockLedCount * 3);
    assert(animation[0] == 3); // frame count
    assert(animation[1] == 5); // 100 ms in 20 ms units
    assert(animation[2] == 80);
    assert(animation[3] == 3 && animation[4] == 0 && animation[5] == 0);
    assert(std::equal(one.begin(), one.end(), animation.begin() + 6));
    assert(std::equal(three.begin(), three.end(),
                      animation.begin() + 6 + kChargingDockLedCount * 3));
    assert(std::equal(two.begin(), two.end(),
                      animation.begin() + 6 + 2 * kChargingDockLedCount * 3));
    // An empty frame list still produces a safe single dark frame.
    const auto emptyFrames = buildChargingDockLightingBlob(
        std::vector<ChargingDockRgb>{}, 50, 2);
    assert(emptyFrames.size() == 6 + kChargingDockLedCount * 3);
    assert(emptyFrames[0] == 1 && emptyFrames[1] == 2 && emptyFrames[2] == 50);

    // The fifth profile ("Off") has its own warm power-symbol artwork.
    const auto off = renderChargingDockOffFrame();
    assert(litLedCount(off) >= 20);
    assert(off != one && off != two && off != three && off != four);
    int offTopLit = -1;
    int offBottomLit = -1;
    for (int index = 0; index < kChargingDockLedCount; ++index) {
        const auto offset = static_cast<std::size_t>(index) * 3;
        if (off[offset] == 0 && off[offset + 1] == 0 && off[offset + 2] == 0) continue;
        assert(off[offset] == 255);
        if (offTopLit < 0) offTopLit = index;
        offBottomLit = index;
    }
    assert(offTopLit >= 0 && offBottomLit > offTopLit);
    assert(off[static_cast<std::size_t>(offTopLit) * 3 + 1] >
           off[static_cast<std::size_t>(offBottomLit) * 3 + 1]);

    // Five standard presets: the built-in profile digits and the Off profile.
    const auto defaults = defaultDockPresets();
    assert(defaults.valid());
    assert(defaults.fromFile == false);
    assert(defaults.presets.size() == 5);
    const std::array<std::uint8_t, 5> defaultSlotMap{0, 1, 2, 3, 4};
    assert(defaults.slotMap == defaultSlotMap);
    assert(defaults.presets[0].frames[0] == one);
    assert(defaults.presets[3].frames[0] == four);
    assert(defaults.presets[4].frames[0] == off);
    assert(defaults.presets[4].name == "Off");
    assert(defaults.presets[4].brightness == kChargingDockProfileBrightness);
    assert(defaults.presets[4].frameDelayMs == 100);
    assert(defaults.presets[0].brightness == kChargingDockProfileBrightness);
    assert(defaults.presets[0].frameDelayMs == 100);
    assert(dockPresetForSlot(defaults, 1) == 0);
    assert(dockPresetForSlot(defaults, 4) == 3);
    assert(dockPresetForSlot(defaults, 5) == 4);
    assert(dockPresetForSlot(defaults, 6) == -1);
    assert(dockPresetForSlot(defaults, 0) == -1);
    assert(dockSlotKeepsLastPreset(5, -1));
    assert(!dockSlotKeepsLastPreset(1, -1));
    assert(!dockSlotKeepsLastPreset(5, 4));
    assert(dockPresetPeriod(20) == 1);
    assert(dockPresetPeriod(100) == 5);
    assert(dockPresetPeriod(1000) == 50);
    assert(dockPresetPeriod(0) == 1);

    // Legacy version-1 binary: custom slots, animation frames, an unassigned
    // slot, clamped brightness/delay and a custom preset mapped to profile 4.
    // Loading it migrates to five standard presets: the Off preset is inserted
    // at index 4, custom preset indexes >= 4 shift by one, and the old custom
    // mapping follows its preset. Slot 5 maps to the new Off preset.
    const auto tempPath =
        std::filesystem::current_path() / L"asb_dock_presets_test.bin";
    auto writeBytes = [&](const std::vector<std::uint8_t>& data) {
        std::ofstream output(tempPath.string(),
                             std::ios::out | std::ios::binary | std::ios::trunc);
        assert(output.is_open());
        output.write(reinterpret_cast<const char*>(data.data()),
                     static_cast<std::streamsize>(data.size()));
        assert(output.good());
    };
    std::vector<std::uint8_t> encoded{'A', 'S', 'B', 'D', 'P', 'R', '0', '1', 1, 5,
                                      0, 1, 2, 4};
    auto appendPreset = [&](std::vector<std::uint8_t>& target,
                            const std::string& name, std::uint8_t brightness,
                            std::uint16_t delay, std::uint8_t frameCount,
                            std::uint8_t fill) {
        target.push_back(static_cast<std::uint8_t>(name.size()));
        target.insert(target.end(), name.begin(), name.end());
        target.push_back(brightness);
        target.push_back(static_cast<std::uint8_t>(delay & 0xFF));
        target.push_back(static_cast<std::uint8_t>(delay >> 8));
        target.push_back(frameCount);
        for (std::uint8_t frame = 0; frame < frameCount; ++frame) {
            for (int index = 0; index < 162; ++index) {
                target.push_back(static_cast<std::uint8_t>(fill + frame));
                target.push_back(static_cast<std::uint8_t>(fill + index));
                target.push_back(static_cast<std::uint8_t>(fill ^ index));
            }
        }
    };
    appendPreset(encoded, "Digit 1", 42, 20, 1, 10);
    appendPreset(encoded, "Pulse", 77, 100, 2, 20);
    appendPreset(encoded, "Slow", 0, 2000, 1, 30);
    appendPreset(encoded, "Bright", 200, 1000, 1, 40);
    appendPreset(encoded, "Custom", 60, 150, 1, 50);
    writeBytes(encoded);
    const auto loaded = loadDockPresets(tempPath);
    assert(loaded.fromFile);
    assert(loaded.valid());
    assert(loaded.presets.size() == 6);
    assert(loaded.presets[0].name == "Digit 1");
    assert(loaded.presets[0].brightness == 42);
    assert(loaded.presets[0].frameDelayMs == 20);
    assert(loaded.presets[1].name == "Pulse");
    assert(loaded.presets[1].frames.size() == 2);
    assert(loaded.presets[1].frames[0][0] == 20);
    assert(loaded.presets[1].frames[1][0] == 21);
    assert(loaded.presets[2].brightness == 1);
    assert(loaded.presets[2].frameDelayMs == 1000);
    assert(loaded.presets[3].brightness == 100);
    assert(loaded.presets[3].frameDelayMs == 1000);
    assert(loaded.presets[4].name == "Off");
    assert(loaded.presets[4].frames[0] == off);
    assert(loaded.presets[5].name == "Custom");
    assert(dockPresetForSlot(loaded, 1) == 0);
    assert(dockPresetForSlot(loaded, 2) == 1);
    assert(dockPresetForSlot(loaded, 3) == 2);
    assert(dockPresetForSlot(loaded, 4) == 5);
    assert(dockPresetForSlot(loaded, 5) == 4);
    assert(dockPresetForSlot(loaded, 6) == -1);
    assert(dockPresetsSignature(tempPath) != "defaults");

    // Version-2 binary with five slot-map bytes. Slot 5 can point to any
    // preset or be unassigned; "keep last" is then used for the Off profile.
    std::vector<std::uint8_t> v2{'A', 'S', 'B', 'D', 'P', 'R', '0', '1', 2, 5,
                                 0, 1, 2, 3, 4};
    for (int index = 0; index < 5; ++index) {
        appendPreset(v2, "Std " + std::to_string(index + 1), 60, 100, 1,
                     static_cast<std::uint8_t>(20 + index));
    }
    writeBytes(v2);
    const auto loadedV2 = loadDockPresets(tempPath);
    assert(loadedV2.fromFile && loadedV2.valid());
    assert(loadedV2.presets.size() == 5);
    assert(loadedV2.presets[4].name == "Std 5");
    assert(dockPresetForSlot(loadedV2, 4) == 3);
    assert(dockPresetForSlot(loadedV2, 5) == 4);
    v2[14] = 0xFF; // Off profile unassigned; the dock keeps the last preset.
    writeBytes(v2);
    const auto loadedV2OffUnassigned = loadDockPresets(tempPath);
    assert(loadedV2OffUnassigned.fromFile);
    assert(dockPresetForSlot(loadedV2OffUnassigned, 5) == -1);
    assert(dockSlotKeepsLastPreset(5,
        dockPresetForSlot(loadedV2OffUnassigned, 5)));

    // A broken or truncated file never reaches the helper: it falls back to the
    // five standard presets.
    auto truncated = encoded;
    truncated.resize(truncated.size() - 10);
    writeBytes(truncated);
    const auto fallbackTruncated = loadDockPresets(tempPath);
    assert(!fallbackTruncated.fromFile);
    assert(fallbackTruncated.presets.size() == 5);
    assert(fallbackTruncated.presets[0].frames[0] == one);
    assert(fallbackTruncated.presets[4].frames[0] == off);
    std::vector<std::uint8_t> badMagic = encoded;
    badMagic[0] = 'X';
    writeBytes(badMagic);
    const auto fallbackMagic = loadDockPresets(tempPath);
    assert(!fallbackMagic.fromFile);
    assert(fallbackMagic.presets[0].frames[0] == one);
    std::error_code ignored;
    std::filesystem::remove(tempPath, ignored);
    const auto missing = loadDockPresets(tempPath);
    assert(!missing.fromFile);
    assert(dockPresetsSignature(tempPath) == "defaults");

    // Charging on the dock: pause profile uploads so the dock's charging
    // animation is not replaced by a profile digit. Wired charging/full is not
    // the dock and must not pause the sync.
    assert(shouldPauseDockSyncForCharging(false, true));
    assert(!shouldPauseDockSyncForCharging(true, true));
    assert(!shouldPauseDockSyncForCharging(false, false));
    assert(!shouldPauseDockSyncForCharging(true, false));

    // Content identity + the short-lived editor preview receipt used to avoid
    // re-uploading an animated active preset right after Show on dock/close.
    const auto contentPath = std::filesystem::current_path() / L"asb_dock_content_test.bin";
    auto writeTextFile = [&](const std::filesystem::path& path, const std::string& text) {
        std::ofstream output(path, std::ios::out | std::ios::binary | std::ios::trunc);
        assert(output.is_open());
        output.write(text.data(), static_cast<std::streamsize>(text.size()));
        assert(output.good());
    };
    writeTextFile(contentPath, "abc");
    assert(dockPresetsContentSignature(contentPath) == "e71fa2190541574b");
    writeTextFile(contentPath, "abd");
    assert(dockPresetsContentSignature(contentPath) != "e71fa2190541574b");
    assert(dockPresetsContentSignature(std::filesystem::path(L"asb_missing_content.bin")) == "defaults");

    const auto receiptPath = std::filesystem::current_path() / L"asb_dock_preview_receipt_test.txt";
    const auto nowUnix = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const auto signature = dockPresetsContentSignature(contentPath);
    const auto validReceipt = "preset=2\nsignature=" + signature +
                              "\nwritten=" + std::to_string(nowUnix) + "\n";
    writeTextFile(receiptPath, validReceipt);
    const auto parsedReceipt = readDockEditorPreviewReceipt(receiptPath);
    assert(parsedReceipt && parsedReceipt->presetNumber == 2 &&
           parsedReceipt->contentSignature == signature &&
           parsedReceipt->writtenUnix == nowUnix);
    writeTextFile(receiptPath, "preset=0\nsignature=" + signature +
                               "\nwritten=" + std::to_string(nowUnix) + "\n");
    assert(!readDockEditorPreviewReceipt(receiptPath));
    writeTextFile(receiptPath, "preset=2\nsignature=xyz\nwritten=" +
                               std::to_string(nowUnix) + "\n");
    assert(!readDockEditorPreviewReceipt(receiptPath));
    writeTextFile(receiptPath, "preset=2\nsignature=" + signature +
                               "\nwritten=" + std::to_string(nowUnix - 601) + "\n");
    assert(!readDockEditorPreviewReceipt(receiptPath));
    writeTextFile(receiptPath, validReceipt);
    assert(readDockEditorPreviewReceipt(receiptPath));
    std::error_code cleanupError;
    std::filesystem::remove(receiptPath, cleanupError);
    std::filesystem::remove(contentPath, cleanupError);
    assert(!readDockEditorPreviewReceipt(receiptPath));
    return 0;
}
