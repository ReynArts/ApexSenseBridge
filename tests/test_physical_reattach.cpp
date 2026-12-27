#ifdef NDEBUG
#undef NDEBUG
#endif

#include "cli/PhysicalReattach.h"
#include "platform/SessionControl.h"

#include <cassert>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace std::chrono_literals;
using asb::HidDeviceInfo;
using asb::cli::PhysicalReattachBudget;
using asb::cli::PhysicalReattachSteps;
using asb::cli::apexModelFamily;
using asb::cli::ApexModelFamily;
using asb::cli::differentIdentityModelFamily;
using asb::cli::differentModelReattachCandidates;
using asb::cli::planPhysicalReattach;
using asb::cli::sameControllerFamily;
using asb::cli::sameIdentityModelFamily;
using asb::cli::selectReturningController;

HidDeviceInfo makeInterface(std::wstring path, std::wstring serial = L"",
                            std::wstring container = L"", std::uint16_t product = 0x2501,
                            std::uint16_t vendor = 0x37D7) {
    HidDeviceInfo info;
    info.path = std::move(path);
    info.serial = std::move(serial);
    info.containerId = std::move(container);
    info.vendorId = vendor;
    info.productId = product;
    info.usagePage = 0xFF00;
    return info;
}

void testBudgetAllowsSixLossesPerWindow() {
    PhysicalReattachBudget budget;
    const auto start = std::chrono::steady_clock::now();
    for (int index = 0; index < 6; ++index) {
        assert(budget.allows(start + std::chrono::seconds(index)));
        budget.record(start + std::chrono::seconds(index));
    }
    assert(budget.recent(start + 10s) == 6);
    assert(!budget.allows(start + 10s));
    assert(!budget.allows(start + 9min));
    assert(budget.allows(start + 10min + 1s));
    assert(budget.recent(start + 10min + 1s) == 4);
    assert(budget.allows(start + 11min));
}

void testSamePathWins() {
    const auto original = makeInterface(L"\\\\?\\HID#VID_37D7&PID_2501&MI_02#A");
    const std::vector<HidDeviceInfo> candidates{
        makeInterface(L"\\\\?\\HID#VID_37D7&PID_2501&MI_02#B"),
        makeInterface(L"\\\\?\\hid#vid_37d7&pid_2501&mi_02#a"),
    };
    assert(selectReturningController(original, candidates, false) == std::size_t{1});
    assert(selectReturningController(original, candidates, true) == std::size_t{1});
}

void testSerialAndContainerFallbacks() {
    const auto original = makeInterface(L"old", L"SER-1", L"{CONTAINER-A}");
    const std::vector<HidDeviceInfo> bySerial{
        makeInterface(L"new-a", L"SER-2", L"{CONTAINER-B}"),
        makeInterface(L"new-b", L"SER-1", L"{CONTAINER-C}"),
    };
    assert(selectReturningController(original, bySerial, false) == std::size_t{1});

    const std::vector<HidDeviceInfo> byContainer{
        makeInterface(L"new-a", L"SER-2", L"{container-b}"),
        makeInterface(L"new-b", L"SER-3", L"{container-a}"),
    };
    assert(selectReturningController(original, byContainer, false) == std::size_t{1});

    const std::vector<HidDeviceInfo> differentModel{
        makeInterface(L"new-a", L"SER-1", L"{CONTAINER-A}", 0x2503),
    };
    assert(!selectReturningController(original, differentModel, false));
}

void testSingleModelFallbackNeedsASingleController() {
    const auto original = makeInterface(L"old");
    const std::vector<HidDeviceInfo> single{makeInterface(L"new")};
    assert(selectReturningController(original, single, true) == std::size_t{0});
    assert(!selectReturningController(original, single, false));

    const std::vector<HidDeviceInfo> twoOfTheSameModel{makeInterface(L"new-a"), makeInterface(L"new-b")};
    assert(!selectReturningController(original, twoOfTheSameModel, true));

    const std::vector<HidDeviceInfo> otherModelOnly{makeInterface(L"new", L"", L"", 0x2503)};
    assert(!selectReturningController(original, otherModelOnly, true));
    assert(!selectReturningController(original, {}, true));
}

void testAnotherPadDoesNotStealTheSession() {
    const auto original = makeInterface(L"old", L"SER-1", L"{CONTAINER-A}");
    const std::vector<HidDeviceInfo> otherPad{makeInterface(L"other", L"SER-9", L"{CONTAINER-Z}")};
    assert(!selectReturningController(original, otherPad, false));
}

void testModelFamilyClassification() {
    // Apex 5 receiver and cable PID both belong to the APEX 5 family.
    assert(apexModelFamily(makeInterface(L"apex5-receiver", L"", L"", 0x2501)) ==
           ApexModelFamily::Apex5);
    assert(apexModelFamily(makeInterface(L"apex5-cable", L"", L"", 0x2503)) ==
           ApexModelFamily::Apex5);
    assert(apexModelFamily(makeInterface(L"apex6", L"", L"", 0x2502)) ==
           ApexModelFamily::Apex6);
    assert(apexModelFamily(makeInterface(L"apex4", L"", L"", 0x2412, 0x04B4)) ==
           ApexModelFamily::Apex4);
    // Wrong vendor / unrelated products never look like a supported model.
    assert(apexModelFamily(makeInterface(L"apex4-wrong-vendor", L"", L"", 0x2412, 0x37D7)) ==
           ApexModelFamily::Unknown);
    assert(apexModelFamily(makeInterface(L"apex6-wrong-vendor", L"", L"", 0x2502, 0x04B4)) ==
           ApexModelFamily::Unknown);
    assert(apexModelFamily(makeInterface(L"unrelated", L"", L"", 0x0001)) ==
           ApexModelFamily::Unknown);
    assert(apexModelFamily(makeInterface(L"unrelated-vendor", L"", L"", 0x2501, 0x054C)) ==
           ApexModelFamily::Unknown);
}

void testSameModelReattachStillWins() {
    // The replacement-model path must never pre-empt the existing same-model
    // resume (serial re-enumeration for an Apex 6 Pro, single-model fallback
    // for an Apex 5).
    const auto apex6 = makeInterface(L"old-apex6", L"SER-6", L"{CONTAINER-6}", 0x2502);
    const auto returnedApex6 = makeInterface(L"new-apex6", L"SER-6", L"{CONTAINER-6}", 0x2502);
    assert(selectReturningController(apex6, {returnedApex6}, false) == std::size_t{0});
    assert(differentModelReattachCandidates(apex6, {returnedApex6}).empty());

    const auto apex5 = makeInterface(L"old-apex5", L"SER-5", L"{CONTAINER-5}", 0x2501);
    const auto returnedApex5 = makeInterface(L"new-apex5", L"", L"", 0x2501);
    assert(selectReturningController(apex5, {returnedApex5}, true) == std::size_t{0});
    assert(differentModelReattachCandidates(apex5, {returnedApex5}).empty());
}

void testDifferentModelReplacementCandidates() {
    const auto apex6 = makeInterface(L"old-apex6", L"SER-6", L"{CONTAINER-6}", 0x2502);
    const auto apex5 = makeInterface(L"new-apex5", L"", L"", 0x2501);
    const auto wiredApex5 = makeInterface(L"new-apex5-cable", L"", L"", 0x2503);
    const auto apex4 = makeInterface(L"new-apex4", L"", L"", 0x2412, 0x04B4);
    const auto otherApex6 = makeInterface(L"other-apex6", L"SER-7", L"{CONTAINER-7}", 0x2502);

    // Apex 6 Pro -> Apex 5 is the reported incident. A receiver and a cable
    // interface may both enumerate for the replacement; either may be probed.
    assert((differentModelReattachCandidates(apex6, {apex5}) ==
            std::vector<std::size_t>{0}));
    assert((differentModelReattachCandidates(apex6, {apex5, wiredApex5}) ==
            std::vector<std::size_t>{0, 1}));
    assert((differentModelReattachCandidates(apex6, {apex4}) ==
            std::vector<std::size_t>{0}));

    // A same-model controller still enumerated means the original may yet
    // return: never treat that as a model replacement.
    assert(differentModelReattachCandidates(apex6, {otherApex6}).empty());
    assert(differentModelReattachCandidates(apex6, {otherApex6, apex5}).empty());
    assert(differentModelReattachCandidates(apex6, {}).empty());

    // Both directions of the common families.
    assert((differentModelReattachCandidates(apex5, {apex6}) ==
            std::vector<std::size_t>{0}));
    assert((differentModelReattachCandidates(apex5, {apex4}) ==
            std::vector<std::size_t>{0}));
    assert(differentModelReattachCandidates(apex5, {apex5}).empty());
    assert(differentModelReattachCandidates(apex5, {wiredApex5}).empty());
    assert((differentModelReattachCandidates(apex4, {apex5}) ==
            std::vector<std::size_t>{0}));
    assert((differentModelReattachCandidates(apex4, {apex6}) ==
            std::vector<std::size_t>{0}));
    assert(differentModelReattachCandidates(apex4, {apex4}).empty());

    // An unknown / unrelated candidate keeps the wait in charge.
    const auto unrelated = makeInterface(L"unrelated", L"", L"", 0x0001);
    assert(differentModelReattachCandidates(apex6, {apex5, unrelated}).empty());
    assert(differentModelReattachCandidates(unrelated, {apex5}).empty());
}

void testIdentityModelFamilyComparison() {
    // Identity family flags: (isApex4, isApex5, isApex6). Unlike
    // sameControllerFamily(), the Apex 6 flag is compared too so an Apex 6
    // session is never mistaken for an Apex 5 one.
    assert(sameIdentityModelFamily(false, true, false, false, true, false));
    assert(sameIdentityModelFamily(true, false, false, true, false, false));
    assert(sameIdentityModelFamily(false, false, true, false, false, true));
    assert(differentIdentityModelFamily(false, false, true, false, true, false));
    assert(differentIdentityModelFamily(false, true, false, false, false, true));
    assert(differentIdentityModelFamily(false, true, false, true, false, false));
    assert(differentIdentityModelFamily(true, false, false, false, true, false));
    assert(differentIdentityModelFamily(true, false, false, false, false, true));
    assert(differentIdentityModelFamily(false, false, true, true, false, false));
}

void testModelChangedInterruptionContract() {
    using asb::platform::SessionInterruption;
    // Keep the numeric contract shared with BridgeSession.ModelChangedInterruption
    // and SessionRecoveryState.Offer (which only offers recovery for 1..4).
    static_assert(static_cast<std::uint32_t>(SessionInterruption::None) == 0);
    static_assert(static_cast<std::uint32_t>(SessionInterruption::PhysicalDisconnected) == 1);
    static_assert(static_cast<std::uint32_t>(SessionInterruption::ModelChanged) == 5);
    assert(static_cast<std::uint32_t>(SessionInterruption::ModelChanged) == 5);
}

void testPlanAfterPowerCycle() {
    using asb::flydigi::InputTransportStatus;
    using asb::flydigi::ProfileStatus;
    const std::optional<ProfileStatus> slotTwo{ProfileStatus{1, 1, false}};
    const std::optional<ProfileStatus> slotThree{ProfileStatus{2, 2, false}};
    const std::optional<ProfileStatus> switchBank{ProfileStatus{5, 1, true}};
    InputTransportStatus rawOn;
    rawOn.controllerData = true;
    rawOn.rawData = true;
    InputTransportStatus rawOff;
    rawOff.controllerData = true;
    rawOff.rawData = false;
    InputTransportStatus controllerOff;
    controllerOff.controllerData = false;
    controllerOff.rawData = true;

    assert((planPhysicalReattach(std::nullopt, slotTwo, rawOn) == PhysicalReattachSteps{false, false}));
    assert((planPhysicalReattach(std::uint8_t{1}, slotTwo, rawOn) == PhysicalReattachSteps{false, false}));
    assert((planPhysicalReattach(std::uint8_t{1}, slotThree, rawOn) == PhysicalReattachSteps{true, false}));
    assert((planPhysicalReattach(std::uint8_t{1}, switchBank, rawOn) == PhysicalReattachSteps{true, false}));
    assert((planPhysicalReattach(std::uint8_t{1}, std::nullopt, rawOn) == PhysicalReattachSteps{true, false}));
    assert((planPhysicalReattach(std::nullopt, std::nullopt, rawOff) == PhysicalReattachSteps{false, true}));
    assert((planPhysicalReattach(std::nullopt, std::nullopt, controllerOff) == PhysicalReattachSteps{false, true}));
    assert((planPhysicalReattach(std::nullopt, std::nullopt, std::nullopt) == PhysicalReattachSteps{false, true}));
    assert((planPhysicalReattach(std::uint8_t{2}, slotTwo, rawOff) == PhysicalReattachSteps{true, true}));
}

void testFamilyCheck() {
    assert(sameControllerFamily(false, true, false, true));
    assert(sameControllerFamily(true, false, true, false));
    assert(!sameControllerFamily(true, false, false, true));
    assert(!sameControllerFamily(false, true, false, false));
}

void testApex6BackendCompatibility() {
    using asb::cli::compatibleApex6ReattachBackend;
    using asb::cli::hasApex6VendorImu;
    constexpr auto withXInput = "apex6-hid+xinput-triggers+vendor-imu";
    constexpr auto vendorOnly = "apex6-hid+vendor-triggers+vendor-imu";
    static_assert(hasApex6VendorImu(withXInput) && hasApex6VendorImu(vendorOnly));
    static_assert(!hasApex6VendorImu("apex6-hid+xinput-triggers"));
    static_assert(compatibleApex6ReattachBackend(withXInput, vendorOnly));
    static_assert(compatibleApex6ReattachBackend(vendorOnly, withXInput));
    static_assert(compatibleApex6ReattachBackend("apex6-hid+xinput-triggers",
                                                 "apex6-hid+xinput-triggers"));
    static_assert(!compatibleApex6ReattachBackend(vendorOnly, "xinput-fallback"));
    static_assert(!compatibleApex6ReattachBackend(withXInput, "apex6-hid+xinput-triggers"));
    static_assert(!compatibleApex6ReattachBackend("apex6-hid+xinput-triggers", withXInput));
}

void testLossCauseNames() {
    using asb::cli::PhysicalLossCause;
    using asb::cli::describePhysicalLossCause;
    assert(!describePhysicalLossCause(PhysicalLossCause::InputDisconnected).empty());
    assert(describePhysicalLossCause(PhysicalLossCause::InputDisconnected) !=
           describePhysicalLossCause(PhysicalLossCause::InputStale));
    assert(describePhysicalLossCause(PhysicalLossCause::FeedbackFailed) !=
           describePhysicalLossCause(PhysicalLossCause::InputFailed));
}

}

int main() {
    testBudgetAllowsSixLossesPerWindow();
    testSamePathWins();
    testSerialAndContainerFallbacks();
    testSingleModelFallbackNeedsASingleController();
    testAnotherPadDoesNotStealTheSession();
    testModelFamilyClassification();
    testSameModelReattachStillWins();
    testDifferentModelReplacementCandidates();
    testIdentityModelFamilyComparison();
    testModelChangedInterruptionContract();
    testPlanAfterPowerCycle();
    testFamilyCheck();
    testApex6BackendCompatibility();
    testLossCauseNames();
    std::cout << "Physical reattach tests passed\n";
    return 0;
}
