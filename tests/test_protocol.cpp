#ifdef NDEBUG
#undef NDEBUG
#endif

#include "flydigi/Apex4Input.h"
#include "flydigi/Apex4Protocol.h"
#include "flydigi/Apex5Input.h"
#include "flydigi/Apex5Protocol.h"
#include "dualsense/TouchpadStickMapper.h"
#include "platform/RearButtonBindings.h"

#include <array>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <span>
#include <string_view>

int main() {
    using namespace asb;
    using namespace asb::flydigi;

    assert(isControllerProduct(0x2501));
    assert(isControllerProduct(0x2ABC));
    assert(!isControllerProduct(0x6501));

    assert(isApex4Product(0x04B4, 0x2412));
    assert(!isApex4Product(0x04B4, 0x2411));
    assert(!isApex4Product(0x37D7, 0x2412));

    HidDeviceInfo apex4Descriptor{};
    apex4Descriptor.vendorId = kApex4VendorId;
    apex4Descriptor.productId = kApex4ProductId;
    assert(classifyApex4TriggerInterface(apex4Descriptor) ==
           Apex4TriggerInterfaceCapability::Unknown);
    apex4Descriptor.outputReportLength = 32;
    assert(classifyApex4TriggerInterface(apex4Descriptor) ==
           Apex4TriggerInterfaceCapability::Degraded32Byte);
    apex4Descriptor.outputReportLength = 64;
    assert(classifyApex4TriggerInterface(apex4Descriptor) ==
           Apex4TriggerInterfaceCapability::Full64Byte);
    apex4Descriptor.productId = 0x2411;
    assert(classifyApex4TriggerInterface(apex4Descriptor) ==
           Apex4TriggerInterfaceCapability::NotApplicable);

    dualsense::DualSenseInputState tunedGyro{};
    tunedGyro.gyroX = 100;
    tunedGyro.gyroY = -100;
    tunedGyro.gyroZ = 20000;
    tuneApex4Gyroscope(tunedGyro, 200, 150);
    assert(tunedGyro.gyroX == 200);
    assert(tunedGyro.gyroY == -300);
    assert(tunedGyro.gyroZ == 32767);

    const auto apex4Identity = buildApex4IdentityRequest();
    assert(apex4Identity.size() == 12);
    assert(apex4Identity[0] == 0x05);
    assert(apex4Identity[1] == 0xEC);
    for (std::size_t index = 2; index < apex4Identity.size(); ++index) {
        assert(apex4Identity[index] == 0);
    }

    const auto apex4Normal = buildApex4Normal(TriggerSide::Right);
    assert(apex4Normal.size() == 15);
    assert(apex4Normal[0] == 0x05);
    assert(apex4Normal[1] == 0xA0);
    assert(apex4Normal[2] == 1);
    assert(apex4Normal[3] == 0);
    assert(apex4Normal[4] == 2);
    assert(apex4Normal[5] == 0);

    const auto normal = buildNormal(TriggerSide::Right);
    assert(normal[0] == 0x03);
    assert(normal[1] == 0x5A);
    assert(normal[2] == 0xA5);
    assert(normal[3] == 81);
    assert(normal[4] == 3);
    assert(normal[5] == 1);
    assert(normal[6] == 2);
    assert(normal[7] == 0);

    TriggerEffect race{};
    race.side = TriggerSide::Right;
    race.mode = TriggerMode::Race;
    race.start = 70;
    race.p1 = 30;
    race.matchInput = false;
    const auto raceReport = buildForceTrigger(race);
    assert(raceReport[4] == 6);
    assert(raceReport[5] == 1);
    assert(raceReport[6] == 2);
    assert(raceReport[7] == 1);
    assert(raceReport[8] == 70);
    assert(raceReport[9] == 30);
    assert(raceReport[10] == 0);

    const auto apex4Race = buildApex4ForceTrigger(race);
    assert(apex4Race[0] == 0x05);
    assert(apex4Race[1] == 0xA0);
    assert(apex4Race[2] == 1);
    assert(apex4Race[3] == 0);
    assert(apex4Race[4] == 2);
    assert(apex4Race[5] == 1);
    assert(apex4Race[6] == 70);
    assert(apex4Race[7] == 30);
    assert(apex4Race[8] == 0);

    ForceTriggerCommand apex4RawRace{};
    apex4RawRace.side = TriggerSide::Right;
    apex4RawRace.mode = TriggerMode::Race;
    apex4RawRace.params = {0, 30, 1, 0, 0};
    const auto apex4Raw = buildApex4ForceTriggerRaw(apex4RawRace);
    assert(apex4Raw[2] == 1);
    assert(apex4Raw[3] == 0);
    assert(apex4Raw[4] == 2);
    assert(apex4Raw[5] == 1);
    assert(apex4Raw[6] == 0);
    assert(apex4Raw[7] == 30);
    assert(apex4Raw[8] == 0); // Live Race rewrite clears match-at-zero.

    TriggerEffect rattler{};
    rattler.side = TriggerSide::Left;
    rattler.mode = TriggerMode::RecoilRattle;
    rattler.start = 40;
    rattler.p1 = 0; // builder clamps zero to one
    rattler.p2 = 20;
    rattler.p3 = 35;
    rattler.matchInput = true;
    const auto recoilReport = buildForceTrigger(rattler);
    assert(recoilReport[4] == 8);
    assert(recoilReport[6] == 1);
    assert(recoilReport[7] == 2);
    assert(recoilReport[9] == 1);
    assert(recoilReport[12] == 1);

    const auto rumble = buildRumble(0x34, 0x12);
    assert(rumble[0] == 0x03);
    assert(rumble[1] == 0x5A);
    assert(rumble[2] == 0xA5);
    assert(rumble[3] == 0x12);
    assert(rumble[4] == 6);
    assert(rumble[5] == 0x34);
    assert(rumble[6] == 0x12);
    for (std::size_t index = 7; index < rumble.size(); ++index) {
        assert(rumble[index] == 0);
    }

    const auto profileStatusRequest = buildProfileStatusRequest();
    assert(profileStatusRequest[0] == 0x03);
    assert(profileStatusRequest[1] == 0x5A);
    assert(profileStatusRequest[2] == 0xA5);
    assert(profileStatusRequest[3] == 0xA1);
    assert(profileStatusRequest[4] == 2);
    assert(profileStatusRequest[5] == 0xA3);

    const auto applyProfile = buildApplyProfile(2);
    assert(applyProfile);
    assert((*applyProfile)[0] == 0x03);
    assert((*applyProfile)[3] == 0xA2);
    assert((*applyProfile)[4] == 3);
    assert((*applyProfile)[5] == 2);
    assert((*applyProfile)[6] == 0xA7);
    assert(!buildApplyProfile(4));

    const auto readTransport = buildInputTransportStatusRequest();
    assert(readTransport[3] == kCmdReadInputTransport);
    assert(readTransport[4] == 2);
    assert(readTransport[5] == 0x12);
    const auto enableRaw = buildSetInputTransport(false, true);
    assert(enableRaw[3] == kCmdSetInputTransport);
    assert(enableRaw[4] == 7);
    assert(enableRaw[5] == 0);
    assert(enableRaw[6] == 1);
    assert(enableRaw[7] == 0xFF && enableRaw[8] == 0xFF &&
           enableRaw[9] == 0xFF);
    assert(enableRaw[10] == 0x16);
    // Recovery toggles only raw input, never controller output or keyboard,
    // mouse and third-party ownership. The same builder restores saved flags.
    const auto restartRawOff = buildSetInputTransport(true, false);
    const auto restartRawOn = buildSetInputTransport(true, true);
    assert(restartRawOff[5] == 1 && restartRawOff[6] == 0);
    assert(restartRawOn[5] == 1 && restartRawOn[6] == 1);
    for (std::size_t index = 7; index <= 9; ++index) {
        assert(restartRawOff[index] == 0xFF && restartRawOn[index] == 0xFF);
    }

    std::array<std::uint8_t, 32> transportReply{};
    transportReply[0] = kReportIdIn;
    transportReply[1] = kMagic0;
    transportReply[2] = kMagic1;
    transportReply[3] = kCmdReadInputTransport;
    transportReply[6] = 1;
    transportReply[7] = 0;
    transportReply[8] = 1;
    const auto transport = parseInputTransportStatus(transportReply);
    assert(transport);
    assert(transport->controllerData && !transport->rawData &&
           transport->keyboardData.value() == true &&
           transport->mouseData.value() == false &&
           transport->thirdPartyControl.value() == false);
    transportReply[7] = 2;
    assert(!parseInputTransportStatus(transportReply));
    transportReply[7] = 0;
    transportReply[6] = 2;
    assert(!parseInputTransportStatus(transportReply));
    transportReply[6] = 0xFF;
    assert(!parseInputTransportStatus(transportReply));

    const std::array<std::uint8_t, 32> issue47Reply{
        0x04, 0x5A, 0xA5, 0x10, 0x01, 0x00, 0x01, 0x00,
        0x00, 0x00, 0x16, 0x00};
    const auto issue47 = parseInputTransportStatus(issue47Reply);
    assert(issue47);
    assert(issue47->controllerData && !issue47->rawData);
    assert(issue47->keyboardData.value() == false);
    assert(issue47->mouseData.value() == false);
    assert(!issue47->thirdPartyControl.value());
    assert(issue47->thirdPartyControl.raw == 0x16);
    assert(describeInputTransport(*issue47) ==
           "controller_data=1, raw_data=0, keyboard_data=0, mouse_data=0, "
           "third_party_control=unknown(0x16)");

    auto issue47Readback = issue47Reply;
    issue47Readback[7] = 1;
    const auto readback = parseInputTransportStatus(issue47Readback);
    assert(readback);
    assert(readback->controllerData && readback->rawData);
    assert(!readback->thirdPartyControl.value());
    assert(readback->thirdPartyControl.raw == 0x16);
    assert(readback->thirdPartyControl == issue47->thirdPartyControl);

    auto unknownKeyboard = issue47Reply;
    unknownKeyboard[8] = 2;
    unknownKeyboard[9] = 0xFF;
    const auto unknownFlags = parseInputTransportStatus(unknownKeyboard);
    assert(unknownFlags);
    assert(!unknownFlags->keyboardData.value() && unknownFlags->keyboardData.raw == 2);
    assert(!unknownFlags->mouseData.value() && unknownFlags->mouseData.raw == 0xFF);
    assert(unknownFlags->keyboardData != issue47->keyboardData);

    auto knownThirdParty = issue47Reply;
    knownThirdParty[10] = 1;
    const auto owned = parseInputTransportStatus(knownThirdParty);
    assert(owned && owned->thirdPartyControl.value() == true);
    knownThirdParty[10] = 0;
    const auto released = parseInputTransportStatus(knownThirdParty);
    assert(released && released->thirdPartyControl.value() == false);

    auto wrongCommand = issue47Reply;
    wrongCommand[3] = kCmdProfileStatus;
    assert(!parseInputTransportStatus(wrongCommand));
    auto wrongReportId = issue47Reply;
    wrongReportId[0] = kReportIdOut;
    assert(!parseInputTransportStatus(wrongReportId));
    assert(!parseInputTransportStatus(
        std::span<const std::uint8_t>(issue47Reply).first(10)));
    assert(parseInputTransportStatus(
        std::span<const std::uint8_t>(issue47Reply).first(11)));

    std::array<std::uint8_t, 32> profileReply{};
    profileReply[0] = kReportIdIn;
    profileReply[1] = kMagic0;
    profileReply[2] = kMagic1;
    profileReply[3] = kCmdProfileStatus;
    profileReply[6] = 2;
    assert(isProfileCommandReply(profileReply, kCmdProfileStatus));
    const auto xinputProfile = parseProfileStatus(profileReply);
    assert(xinputProfile);
    assert(xinputProfile->rawSlot == 2);
    assert(xinputProfile->slot == 2);
    assert(!xinputProfile->switchBank);

    profileReply[6] = 6;
    const auto switchProfile = parseProfileStatus(profileReply);
    assert(switchProfile);
    assert(switchProfile->rawSlot == 6);
    assert(switchProfile->slot == 2);
    assert(switchProfile->switchBank);
    profileReply[6] = 8;
    assert(!parseProfileStatus(profileReply));

    std::array<std::uint8_t, 32> apex5Input{};
    apex5Input[0] = kReportIdIn;
    apex5Input[1] = kMagic0;
    apex5Input[2] = kMagic1;
    apex5Input[3] = kCmdOperatorData;
    apex5Input[4] = 0x00; apex5Input[5] = 0x80; // LX -32768.
    apex5Input[6] = 0x00; apex5Input[7] = 0x80; // LY -32768.
    apex5Input[8] = 0xFF; apex5Input[9] = 0x7F; // RX +32767.
    apex5Input[10] = 0xFF; apex5Input[11] = 0x7F; // RY +32767.
    apex5Input[12] = 0x01 | 0x02 | 0x10 | 0x80;
    apex5Input[13] = 0x01 | 0x04;
    apex5Input[15] = 0x08;
    apex5Input[16] = 40;
    apex5Input[17] = 255;
    apex5Input[18] = 0x2E; apex5Input[19] = 0xFB; // Gyro X -1234.
    apex5Input[20] = 0x29; apex5Input[21] = 0x09; // Gyro Y +2345.
    apex5Input[22] = 0x00; apex5Input[23] = 0x80; // Gyro Z -32768.
    apex5Input[24] = 0x00; apex5Input[25] = 0x10; // Accel X +1 g.
    apex5Input[26] = 0x00; apex5Input[27] = 0xF0; // Accel Y -1 g.
    apex5Input[28] = 0x20; apex5Input[29] = 0x4E; // Accel Z clamps high.
    const auto decodedApex5 = decodeApex5InputReport(apex5Input);
    assert(decodedApex5);
    assert(decodedApex5->lx == 0 && decodedApex5->ly == 255);
    assert(decodedApex5->rx == 255 && decodedApex5->ry == 0);
    assert(decodedApex5->l2 == 40 && decodedApex5->r2 == 255);
    assert(decodedApex5->dpad == (0x01 | 0x08));
    assert((decodedApex5->buttons & dualsense::button::kPs) != 0);
    assert((decodedApex5->buttons & dualsense::button::kCross) != 0);
    assert((decodedApex5->buttons & dualsense::button::kSquare) != 0);
    assert((decodedApex5->buttons & dualsense::button::kTriangle) != 0);
    assert((decodedApex5->buttons & dualsense::button::kL1) != 0);
    assert((decodedApex5->buttons & dualsense::button::kL2) != 0);
    assert((decodedApex5->buttons & dualsense::button::kR2) != 0);
    assert(decodedApex5->gyroX == -1234);
    assert(decodedApex5->gyroY == -32768);
    assert(decodedApex5->gyroZ == -2345);
    assert(decodedApex5->accelX == 10000);
    assert(decodedApex5->accelY == 32767);
    assert(decodedApex5->accelZ == 10000);
    assert(decodedApex5->batteryPercent == 100);
    assert(decodedApex5->chargeState == 0);

    // APEX 5 exposes the same expansion-button bytes as APEX 6: byte 14 is
    // M1-M4/LM/RM and byte 15 carries FN/TURBO (plus Guide, which must not
    // arm the touchpad). The raw bytes below were observed on APEX 5 hardware.
    auto apex5StickReport = apex5Input;
    apex5StickReport[14] = 0x04; // M1
    apex5StickReport[15] = 0;
    assert(decodeApex5TouchpadStickButtons(apex5StickReport) ==
           dualsense::kTouchpadStickButtonM1);
    apex5StickReport[14] = 0x08; // M2
    assert(decodeApex5TouchpadStickButtons(apex5StickReport) ==
           dualsense::kTouchpadStickButtonM2);
    apex5StickReport[14] = 0x10; // M3
    assert(decodeApex5TouchpadStickButtons(apex5StickReport) ==
           dualsense::kTouchpadStickButtonM3);
    apex5StickReport[14] = 0x20; // M4
    assert(decodeApex5TouchpadStickButtons(apex5StickReport) ==
           dualsense::kTouchpadStickButtonM4);
    apex5StickReport[14] = 0x40; // LM
    assert(decodeApex5TouchpadStickButtons(apex5StickReport) ==
           dualsense::kTouchpadStickButtonLM);
    apex5StickReport[14] = 0x80; // RM
    assert(decodeApex5TouchpadStickButtons(apex5StickReport) ==
           dualsense::kTouchpadStickButtonRM);
    apex5StickReport[14] = 0;
    apex5StickReport[15] = 0x01; // FN
    assert(decodeApex5TouchpadStickButtons(apex5StickReport) ==
           dualsense::kTouchpadStickButtonFn);
    apex5StickReport[15] = 0x02; // TURBO
    assert(decodeApex5TouchpadStickButtons(apex5StickReport) ==
           dualsense::kTouchpadStickButtonTurbo);
    apex5StickReport[15] = 0x08; // Guide is not a touchpad modifier.
    assert(decodeApex5TouchpadStickButtons(apex5StickReport) == 0);
    apex5StickReport[15] = 0;
    apex5StickReport[14] = 0x40;
    apex5StickReport[15] = 0x02;
    assert(decodeApex5TouchpadStickButtons(apex5StickReport) ==
           (dualsense::kTouchpadStickButtonLM | dualsense::kTouchpadStickButtonTurbo));
    apex5StickReport[3] = 0x01;
    assert(!decodeApex5TouchpadStickButtons(apex5StickReport));

    const auto apex5Pose = [&apex5Input](std::array<std::int16_t, 3> gyro,
                                         std::array<std::int16_t, 3> accel) {
        auto report = apex5Input;
        for (std::size_t axis = 0; axis < 3; ++axis) {
            const auto gyroWord = static_cast<std::uint16_t>(gyro[axis]);
            const auto accelWord = static_cast<std::uint16_t>(accel[axis]);
            report[18 + axis * 2] = static_cast<std::uint8_t>(gyroWord & 0xFF);
            report[19 + axis * 2] = static_cast<std::uint8_t>(gyroWord >> 8);
            report[24 + axis * 2] = static_cast<std::uint8_t>(accelWord & 0xFF);
            report[25 + axis * 2] = static_cast<std::uint8_t>(accelWord >> 8);
        }
        const auto decoded = decodeApex5InputReport(report);
        assert(decoded);
        return *decoded;
    };
    const auto lyingFlat = apex5Pose({0, 0, 0}, {0, 0, 4096});
    assert(lyingFlat.accelX == 0 && lyingFlat.accelY == 10000 && lyingFlat.accelZ == 0);
    const auto frontEdgeRaised = apex5Pose({0, 0, 0}, {0, 2048, 3547});
    assert(frontEdgeRaised.accelX == 0 && frontEdgeRaised.accelY == 8659 &&
           frontEdgeRaised.accelZ == -5000);
    const auto rightGripDown = apex5Pose({0, 0, 0}, {-4096, 0, 0});
    assert(rightGripDown.accelX == -10000 && rightGripDown.accelY == 0 &&
           rightGripDown.accelZ == 0);
    const auto pitchMotion = apex5Pose({700, 0, 0}, {0, 0, 4096});
    assert(pitchMotion.gyroX == 700 && pitchMotion.gyroY == 0 && pitchMotion.gyroZ == 0);
    const auto flatTurnMotion = apex5Pose({0, 0, 900}, {0, 0, 4096});
    assert(flatTurnMotion.gyroX == 0 && flatTurnMotion.gyroY == 900 &&
           flatTurnMotion.gyroZ == 0);
    const auto rollMotion = apex5Pose({0, 500, 0}, {0, 0, 4096});
    assert(rollMotion.gyroX == 0 && rollMotion.gyroY == 0 && rollMotion.gyroZ == -500);
    const auto negativeLimit = apex5Pose({0, -32768, 0}, {0, -32768, 0});
    assert(negativeLimit.gyroZ == 32767 && negativeLimit.accelZ == 32767);
    const auto positiveLimit = apex5Pose({0, 32767, 0}, {0, 32767, 0});
    assert(positiveLimit.gyroZ == -32767 && positiveLimit.accelZ == -32767);
    const auto decodedApex5Custom = decodeApex5InputReport(apex5Input, 80, 2);
    assert(decodedApex5Custom);
    assert(decodedApex5Custom->batteryPercent == 80);
    assert(decodedApex5Custom->chargeState == 2);

    // The matching game-controller HID collection contains the complete
    // onboard Space Station mapping. It replaces all standard controls while
    // retaining vendor-only PS, motion and battery data.
    auto mergedVendorState = *decodedApex5Custom;
    dualsense::DualSenseInputState mappedHidState{};
    mappedHidState.lx = 200;
    mappedHidState.l2 = 90;
    mappedHidState.r2 = 91;
    mappedHidState.dpad = 0x04;
    mappedHidState.buttons = dualsense::button::kCircle |
                             dualsense::button::kL2 |
                             dualsense::button::kR2;
    mergeApex5MappedControls(mergedVendorState, mappedHidState);
    assert(mergedVendorState.lx == 200);
    assert(mergedVendorState.l2 == 90);
    assert(mergedVendorState.r2 == 91);
    assert(mergedVendorState.dpad == 0x04);
    assert(mergedVendorState.buttons ==
           (dualsense::button::kCircle | dualsense::button::kL2 |
            dualsense::button::kR2 | dualsense::button::kPs));
    assert(mergedVendorState.gyroX == decodedApex5Custom->gyroX);
    assert(mergedVendorState.batteryPercent == 80);

    // A neutral mapped state is meaningful (for example a physical button
    // mapped only to a keyboard key) and must not leak the raw vendor button
    // into the virtual DualSense.
    auto neutralMappedState = *decodedApex5Custom;
    mergeApex5MappedControls(
        neutralMappedState, dualsense::DualSenseInputState{});
    assert(neutralMappedState.lx == 0x80);
    assert(neutralMappedState.ly == 0x80);
    assert(neutralMappedState.rx == 0x80);
    assert(neutralMappedState.ry == 0x80);
    assert(neutralMappedState.l2 == 0);
    assert(neutralMappedState.r2 == 0);
    assert(neutralMappedState.dpad == 0);
    assert(neutralMappedState.buttons == dualsense::button::kPs);
    assert(neutralMappedState.gyroX == decodedApex5Custom->gyroX);
    assert(neutralMappedState.batteryPercent == 80);

    const auto mappedOnlyState = composeApex5InputState(
        mappedHidState, std::nullopt, 67, 1);
    assert(mappedOnlyState.lx == mappedHidState.lx);
    assert(mappedOnlyState.l2 == mappedHidState.l2);
    assert(mappedOnlyState.r2 == mappedHidState.r2);
    assert(mappedOnlyState.buttons == mappedHidState.buttons);
    assert(mappedOnlyState.gyroX == 0);
    assert(mappedOnlyState.batteryPercent == 67);
    assert(mappedOnlyState.chargeState == 1);

    const auto composedState = composeApex5InputState(
        mappedHidState, decodedApex5Custom, 74, 2);
    assert(composedState.lx == mappedHidState.lx);
    assert(composedState.l2 == decodedApex5Custom->l2);
    assert(composedState.r2 == decodedApex5Custom->r2);
    assert(composedState.buttons ==
           (mappedHidState.buttons | dualsense::button::kPs));
    assert(composedState.gyroX == decodedApex5Custom->gyroX);
    assert(composedState.batteryPercent == 74);
    assert(composedState.chargeState == 2);

    // A single raw vendor trigger must not bypass the mapped Space Station
    // behavior. Only a confirmed simultaneous press uses the independent pair.
    auto vendorLeftOnly = *decodedApex5Custom;
    vendorLeftOnly.l2 = 200;
    vendorLeftOnly.r2 = 0;
    const auto composedLeftOnly = composeApex5InputState(
        mappedHidState, vendorLeftOnly, 74, 2);
    assert(composedLeftOnly.l2 == mappedHidState.l2);
    assert(composedLeftOnly.r2 == mappedHidState.r2);
    assert((composedLeftOnly.buttons & dualsense::button::kL2) != 0);
    assert((composedLeftOnly.buttons & dualsense::button::kR2) != 0);
    assert((composedLeftOnly.buttons & dualsense::button::kCircle) != 0);

    // Reproduce LT held -> RT pressed on a centered HID axis. Mapped controls
    // are neutral when the triggers cancel, but a live operator pair recovers
    // both; releasing RT restores the mapped LT and preserves other mappings.
    dualsense::DualSenseInputState aimMapped{};
    aimMapped.l2 = 220;
    aimMapped.buttons = dualsense::button::kL2 | dualsense::button::kCircle;
    auto aimVendor = vendorLeftOnly;
    aimVendor.l2 = 220;
    const auto aiming = composeApex5InputState(aimMapped, aimVendor, 74, 2);
    assert(aiming.l2 == 220 && aiming.r2 == 0);
    auto canceledMapped = aimMapped;
    canceledMapped.l2 = 0;
    canceledMapped.buttons = dualsense::button::kCircle;
    auto firingVendor = aimVendor;
    firingVendor.r2 = 210;
    const auto aimingAndFiring = composeApex5InputState(canceledMapped, firingVendor, 74, 2);
    assert(aimingAndFiring.l2 == 220 && aimingAndFiring.r2 == 210);
    assert((aimingAndFiring.buttons & dualsense::button::kL2) != 0);
    assert((aimingAndFiring.buttons & dualsense::button::kR2) != 0);
    assert((aimingAndFiring.buttons & dualsense::button::kCircle) != 0);
    // RT starting to move (bow draw in Horizon) already cancels the mapped LT;
    // the held LT must not drop before RT crosses the button threshold.
    auto partialMapped = aimMapped;
    partialMapped.l2 = 200;
    auto partialVendor = aimVendor;
    partialVendor.r2 = 20;
    const auto rtStarting = composeApex5InputState(partialMapped, partialVendor, 74, 2);
    assert(rtStarting.l2 == 220 && rtStarting.r2 == 20);
    assert((rtStarting.buttons & dualsense::button::kL2) != 0);
    assert((rtStarting.buttons & dualsense::button::kR2) == 0);
    auto noiseVendor = aimVendor;
    noiseVendor.r2 = 8;
    const auto rtNoise = composeApex5InputState(aimMapped, noiseVendor, 74, 2);
    assert(rtNoise.l2 == 220 && rtNoise.r2 == 0);
    const auto firingReleased = composeApex5InputState(aimMapped, aimVendor, 74, 2);
    assert(firingReleased.l2 == 220 && firingReleased.r2 == 0);
    assert((firingReleased.buttons & dualsense::button::kR2) == 0);
    const auto stalePairDropped = composeApex5InputState(canceledMapped, std::nullopt, 74, 2);
    assert(stalePairDropped.l2 == 0 && stalePairDropped.r2 == 0);
    assert(stalePairDropped.buttons == dualsense::button::kCircle);

    using namespace std::chrono_literals;
    const auto bowMapped = [](std::uint8_t heldL2, std::uint8_t restingR2) {
        dualsense::DualSenseInputState mapped{};
        mapped.l2 = static_cast<std::uint8_t>(heldL2 > restingR2 ? heldL2 - restingR2 : 0);
        mapped.r2 = static_cast<std::uint8_t>(restingR2 > heldL2 ? restingR2 - heldL2 : 0);
        if (mapped.l2 > 30) mapped.buttons |= dualsense::button::kL2;
        if (mapped.r2 > 30) mapped.buttons |= dualsense::button::kR2;
        return mapped;
    };
    const auto bowVendor = [&aimVendor](std::uint8_t heldL2, std::uint8_t restingR2) {
        auto vendor = aimVendor;
        vendor.l2 = heldL2;
        vendor.r2 = restingR2;
        return vendor;
    };

    Apex5InputComposer hysteresis;
    const auto restingStart = hysteresis.compose(bowMapped(255, 6), bowVendor(255, 6), 1ms, 74, 2);
    assert(!hysteresis.independentTriggers());
    assert(restingStart.l2 == 249 && restingStart.r2 == 0);
    const std::array<std::uint8_t, 9> restingFinger{10, 6, 10, 9, 5, 7, 10, 4, 6};
    std::uint8_t oneShotSwitches = 0;
    bool previousOneShotIndependent = false;
    for (const auto r2 : restingFinger) {
        const auto composed = hysteresis.compose(bowMapped(255, r2), bowVendor(255, r2), 1ms, 74, 2);
        assert(hysteresis.independentTriggers());
        assert(composed.l2 == 255 && composed.r2 == r2);
        assert((composed.buttons & dualsense::button::kL2) != 0);
        assert((composed.buttons & dualsense::button::kR2) == 0);
        const auto oneShot = composeApex5InputState(bowMapped(255, r2), bowVendor(255, r2), 74, 2);
        const bool oneShotIndependent = oneShot.l2 == 255;
        if (oneShotIndependent != previousOneShotIndependent) ++oneShotSwitches;
        previousOneShotIndependent = oneShotIndependent;
    }
    assert(hysteresis.triggerSourceSwitches() == 1);
    assert(oneShotSwitches > 4);
    const auto restingReleased = hysteresis.compose(bowMapped(255, 3), bowVendor(255, 3), 1ms, 74, 2);
    assert(!hysteresis.independentTriggers());
    assert(restingReleased.l2 == 252 && restingReleased.r2 == 0);
    const auto restingAgain = hysteresis.compose(bowMapped(255, 7), bowVendor(255, 7), 1ms, 74, 2);
    assert(!hysteresis.independentTriggers());
    assert(restingAgain.l2 == 248 && restingAgain.r2 == 0);
    const auto rtReleased = hysteresis.compose(bowMapped(255, 0), bowVendor(255, 0), 1ms, 74, 2);
    assert(rtReleased.l2 == 255 && rtReleased.r2 == 0);
    assert(hysteresis.triggerSourceSwitches() == 2);
    const auto drawn = hysteresis.compose(bowMapped(255, 200), bowVendor(255, 200), 1ms, 74, 2);
    assert(hysteresis.independentTriggers());
    assert(drawn.l2 == 255 && drawn.r2 == 200);
    assert((drawn.buttons & dualsense::button::kR2) != 0);
    const auto fired = hysteresis.compose(bowMapped(255, 0), bowVendor(255, 0), 1ms, 74, 2);
    assert(!hysteresis.independentTriggers());
    assert(fired.l2 == 255 && fired.r2 == 0);
    assert((fired.buttons & dualsense::button::kR2) == 0);
    assert(hysteresis.triggerSourceSwitches() == 4);

    Apex5InputComposer staleVendor;
    const auto bothHeld = staleVendor.compose(bowMapped(230, 220), bowVendor(230, 220), 2ms, 74, 2);
    assert(staleVendor.independentTriggers());
    assert(bothHeld.l2 == 230 && bothHeld.r2 == 220);
    const auto stalledButConfirmed =
        staleVendor.compose(bowMapped(230, 220), bowVendor(230, 220), 120ms, 74, 2);
    assert(staleVendor.independentTriggers());
    assert(stalledButConfirmed.l2 == 230 && stalledButConfirmed.r2 == 220);
    const auto rtReleasedDuringStall =
        staleVendor.compose(bowMapped(230, 0), bowVendor(230, 220), 130ms, 74, 2);
    assert(!staleVendor.independentTriggers());
    assert(rtReleasedDuringStall.l2 == 230 && rtReleasedDuringStall.r2 == 0);
    assert((rtReleasedDuringStall.buttons & dualsense::button::kR2) == 0);
    assert(rtReleasedDuringStall.gyroX == aimVendor.gyroX);
    assert((rtReleasedDuringStall.buttons & dualsense::button::kPs) != 0);
    const auto staleCannotEngage =
        staleVendor.compose(bowMapped(230, 220), bowVendor(230, 220), 51ms, 74, 2);
    assert(!staleVendor.independentTriggers());
    assert(staleCannotEngage.l2 == 10 && staleCannotEngage.r2 == 0);
    const auto freshAtBound =
        staleVendor.compose(bowMapped(230, 220), bowVendor(230, 220), 50ms, 74, 2);
    assert(staleVendor.independentTriggers());
    assert(freshAtBound.l2 == 230 && freshAtBound.r2 == 220);
    const auto vendorLost = staleVendor.compose(bowMapped(230, 220), std::nullopt, 300ms, 74, 2);
    assert(!staleVendor.independentTriggers());
    assert(vendorLost.l2 == 10 && vendorLost.r2 == 0);
    assert(staleVendor.triggerSourceSwitches() == 4);

    assert(!decodeApex5InputReport(
        std::span<const std::uint8_t>(apex5Input.data(), 29)));
    apex5Input[3] = 0;
    assert(!decodeApex5InputReport(apex5Input));
    profileReply[0] = 0xEF;
    assert(!isProfileCommandReply(profileReply, kCmdProfileStatus));
    assert(!parseProfileStatus(profileReply));

    const auto apex4Rumble = buildApex4Rumble(0x34, 0x12);
    assert((apex4Rumble == Apex4RumbleReport{0x05, 0x0F, 0x34, 0x12}));

    std::array<std::uint8_t, 32> apex4Input{};
    apex4Input[0] = 0x04;
    apex4Input[1] = 0xFE;
    apex4Input[8] = 0x08;  // Guide.
    apex4Input[9] = 0x01 | 0x02 | 0x10 | 0x80; // Up/right, A, X.
    apex4Input[10] = 0x01 | 0x04; // Y, LB.
    apex4Input[17] = 0x7F;
    apex4Input[19] = 0x20;
    apex4Input[21] = 0xE0;
    apex4Input[22] = 0x7F;
    apex4Input[23] = 40;
    apex4Input[24] = 0;
    // Motion is emitted only when the active Apex 4 profile has gyro mapping
    // enabled. Mouse fields must not override the native 16-bit IMU channels.
    apex4Input[4] = 0x9C;
    apex4Input[5] = 0xF4;
    apex4Input[6] = 0xF1;
    apex4Input[11] = 0x64; // accel X = +100
    apex4Input[12] = 0x00;
    apex4Input[13] = 0x38; // accel Y = -200
    apex4Input[14] = 0xFF;
    apex4Input[15] = 0x20; // accel Z = +800 (approximately 1 g)
    apex4Input[16] = 0x03;
    apex4Input[18] = 0x9C; // yaw=-100, high byte at 20 (19 is a stick).
    apex4Input[20] = 0xFF;
    apex4Input[26] = 0xF4; // pitch=+500
    apex4Input[27] = 0x01;
    apex4Input[29] = 0xD4; // roll = -300
    apex4Input[30] = 0xFE;
    const auto decoded = decodeApex4InputReport(apex4Input);
    assert(decoded);
    assert(decoded->lx == 0x80);
    assert(decoded->ly == 0x20);
    assert(decoded->rx == 0xE0);
    assert(decoded->ry == 0x80);
    assert(decoded->l2 == 40 && decoded->r2 == 0);
    assert(decoded->dpad == (0x01 | 0x08));
    assert((decoded->buttons & dualsense::button::kPs) != 0);
    assert((decoded->buttons & dualsense::button::kCross) != 0);
    assert((decoded->buttons & dualsense::button::kSquare) != 0);
    assert((decoded->buttons & dualsense::button::kTriangle) != 0);
    assert((decoded->buttons & dualsense::button::kL1) != 0);
    assert((decoded->buttons & dualsense::button::kL2) != 0);
    assert(decoded->gyroX == 4500);
    assert(decoded->gyroY == -500);
    assert(decoded->gyroZ == 720);
    assert(decoded->accelX == -1250);
    assert(decoded->accelY == 10000);
    assert(decoded->accelZ == -2500);
    assert(decoded->batteryPercent == 100);
    assert(decoded->chargeState == 0);
    const auto decodedApex4Custom = decodeApex4InputReport(apex4Input, 40, 4);
    assert(decodedApex4Custom);
    assert(decodedApex4Custom->batteryPercent == 40);
    assert(decodedApex4Custom->chargeState == 4);

    // Replay actual reports from the 2026-09-30 captures, including both
    // dongle byte-3 variants. Expected outputs lock the experimental gains.
    struct MotionFixture {
        std::string_view hex;
        std::array<std::int16_t, 6> expected;
    };
    constexpr std::array<MotionFixture, 6> motionFixtures{{
        {"04FE6600000000000000000000000021037F007F007F7F000000000054000000",
         {0, 0, 0, 0, 10012, 0}},
        {"04FE66000050FB0000000025004A002F037E017F007F7F000000960054070000",
         {1350, 5, -16, -462, 10187, 925}},
        {"04FE6600505FFF000000000000DDFF35037F617F017F7F00000016005478FF00",
         {198, 1765, 326, 0, 10262, -437}},
        {"04FE660000000000000000000002001E037F007F007F7F000000000000000000",
         {0, 0, 0, 0, 9975, 25}},
        {"04FE66800140060000000002009DFEEE027FFE7FFF7F7F00000037FF00F6FF00",
         {-1809, -10, 24, -25, 9375, -4437}},
        {"04FE66807FAF01000000005900DCFF2B037F027F017F7F000000CCFF0099FF00",
         {-468, 1290, 247, -1112, 10137, -450}},
    }};
    const auto hexDigit = [](char digit) {
        return digit <= '9' ? digit - '0' : digit - 'A' + 10;
    };
    for (const auto& fixture : motionFixtures) {
        assert(fixture.hex.size() == 64);
        std::array<std::uint8_t, 32> report{};
        for (std::size_t index = 0; index < report.size(); ++index) {
            report[index] = static_cast<std::uint8_t>(
                (hexDigit(fixture.hex[index * 2]) << 4) |
                hexDigit(fixture.hex[index * 2 + 1]));
        }
        const auto result = decodeApex4InputReport(report);
        assert(result);
        const std::array<std::int16_t, 6> actual{
            result->gyroX, result->gyroY, result->gyroZ,
            result->accelX, result->accelY, result->accelZ};
        assert(actual == fixture.expected);
    }

    auto changedControls = apex4Input;
    changedControls[17] = 0;
    changedControls[19] = 255;
    changedControls[4] = changedControls[5] = changedControls[6] = 0;
    const auto unchangedMotion = decodeApex4InputReport(changedControls);
    assert(unchangedMotion);
    assert(unchangedMotion->gyroX == decoded->gyroX);
    assert(unchangedMotion->gyroY == decoded->gyroY);
    assert(unchangedMotion->gyroZ == decoded->gyroZ);

    std::array<std::uint8_t, 32> extremeMotion{};
    extremeMotion[0] = 4;
    extremeMotion[1] = 0xFE;
    extremeMotion[20] = extremeMotion[27] = extremeMotion[30] = 0x80;
    extremeMotion[12] = extremeMotion[14] = extremeMotion[16] = 0x80;
    const auto saturatedMotion = decodeApex4InputReport(extremeMotion);
    assert(saturatedMotion);
    assert(saturatedMotion->gyroX == -32768);
    assert(saturatedMotion->gyroY == -32768);
    assert(saturatedMotion->gyroZ == 32767);
    assert(saturatedMotion->accelX == 32767);
    assert(saturatedMotion->accelY == -32768);
    assert(saturatedMotion->accelZ == -32768);

    extremeMotion.fill(0);
    extremeMotion[0] = 4;
    extremeMotion[1] = 0xFE;
    const auto disabledMotion = decodeApex4InputReport(extremeMotion);
    assert(disabledMotion);
    assert(disabledMotion->gyroX == 0 && disabledMotion->gyroY == 0 &&
           disabledMotion->gyroZ == 0);
    assert(disabledMotion->accelX == 0 && disabledMotion->accelY == 0 &&
           disabledMotion->accelZ == 0);
    assert(!decodeApex4InputReport(
        std::span<const std::uint8_t>(extremeMotion.data(), 31)));
    extremeMotion[1] = 0xFF;
    assert(!decodeApex4InputReport(extremeMotion));

    apex4Input[1] = 0;
    assert(!decodeApex4InputReport(apex4Input));

    constexpr std::string_view apex4IdleHex =
        "04FE660000000000000000000000000000" "7F007F007F7F000000000000000000";
    assert(apex4IdleHex.size() == 64);
    std::array<std::uint8_t, 32> apex4Idle{};
    for (std::size_t index = 0; index < apex4Idle.size(); ++index) {
        apex4Idle[index] = static_cast<std::uint8_t>(
            (hexDigit(apex4IdleHex[index * 2]) << 4) |
            hexDigit(apex4IdleHex[index * 2 + 1]));
    }
    platform::rear::RearButtonBindings issueMap{};
    assert(platform::rear::parseRearMap("M1=R1,M2=L1,M3=R3,M4=L3", issueMap));
    const auto idleState = decodeApex4InputReport(apex4Idle);
    assert(idleState && idleState->buttons == 0 && idleState->dpad == 0);
    assert(decodeApex4RearButtons(apex4Idle) == 0);
    auto idleMapped = *idleState;
    platform::rear::applyRearButtons(decodeApex4RearButtons(apex4Idle), issueMap, idleMapped);
    assert(idleMapped == *idleState);

    struct RearFixture {
        std::uint8_t byte7;
        std::uint16_t expected;
    };
    constexpr std::array<RearFixture, 5> rearFixtures{{
        {0x04, dualsense::button::kR1},
        {0x08, dualsense::button::kL1},
        {0x10, dualsense::button::kR3},
        {0x20, dualsense::button::kL3},
        {0x3C, static_cast<std::uint16_t>(dualsense::button::kR1 | dualsense::button::kL1 |
                                          dualsense::button::kR3 | dualsense::button::kL3)},
    }};
    for (const auto& fixture : rearFixtures) {
        auto pressed = apex4Idle;
        pressed[7] = fixture.byte7;
        const auto raw = decodeApex4InputReport(pressed);
        assert(raw && *raw == *idleState);
        assert(decodeApex4RearButtons(pressed) == fixture.byte7);
        auto mapped = *raw;
        platform::rear::applyRearButtons(decodeApex4RearButtons(pressed), issueMap, mapped);
        assert(mapped.buttons == fixture.expected);
        assert(mapped.dpad == 0 && mapped.l2 == 0 && mapped.r2 == 0);
        assert(mapped.lx == raw->lx && mapped.ry == raw->ry);
    }

    auto foreignBits = apex4Idle;
    foreignBits[7] = 0x01 | 0x02 | 0x40 | 0x80;
    platform::rear::RearButtonBindings everyKey{};
    assert(platform::rear::parseRearMap(
        "M1=Cross,M2=Cross,M3=Cross,M4=Cross,LM=Cross,RM=Cross", everyKey));
    assert(decodeApex4RearButtons(foreignBits) == 0);
    auto foreignMapped = *decodeApex4InputReport(foreignBits);
    platform::rear::applyRearButtons(decodeApex4RearButtons(foreignBits), everyKey, foreignMapped);
    assert(foreignMapped.buttons == 0);

    auto notState = apex4Idle;
    notState[7] = 0x04;
    notState[1] = 0xFF;
    assert(decodeApex4RearButtons(notState) == 0);
    notState[1] = 0xFE;
    assert(decodeApex4RearButtons(std::span<const std::uint8_t>(notState.data(), 31)) == 0);

    auto withControls = apex4Idle;
    withControls[7] = 0x04 | 0x20;
    withControls[9] = 0x04 | 0x10;
    withControls[23] = 20;
    platform::rear::RearButtonBindings analogMap{};
    assert(platform::rear::parseRearMap("m1=l2, M4 = dpadup ,M2=None", analogMap));
    auto combined = *decodeApex4InputReport(withControls);
    assert(combined.dpad == 0x02 && combined.l2 == 20);
    platform::rear::applyRearButtons(decodeApex4RearButtons(withControls), analogMap, combined);
    assert(combined.l2 == 0xFF && combined.r2 == 0);
    assert((combined.buttons & dualsense::button::kL2) != 0);
    assert((combined.buttons & dualsense::button::kCross) != 0);
    assert(combined.dpad == (0x01 | 0x02));

    auto unbound = apex4Idle;
    unbound[7] = 0x08;
    platform::rear::RearButtonBindings onlyM1{};
    assert(platform::rear::parseRearMap("M1=Triangle", onlyM1));
    auto unboundMapped = *decodeApex4InputReport(unbound);
    platform::rear::applyRearButtons(decodeApex4RearButtons(unbound), onlyM1, unboundMapped);
    assert(unboundMapped == *idleState);

    const auto readRgbReport = buildReadRgbConfig(0, 20);
    assert(readRgbReport[0] == kReportIdOut);
    assert(readRgbReport[1] == kMagic0);
    assert(readRgbReport[2] == kMagic1);
    assert(readRgbReport[3] == kCmdReadRgbConfig);
    assert(readRgbReport[4] == 4);
    assert(readRgbReport[5] == 0);
    assert(readRgbReport[6] == 20);
    assert(readRgbReport[7] == static_cast<std::uint8_t>(kCmdReadRgbConfig + 4 + 0 + 20));

    const auto writeRgbStartReport = buildWriteRgbStart(0, 0, 19, 20);
    assert(writeRgbStartReport[0] == kReportIdOut);
    assert(writeRgbStartReport[1] == kMagic0);
    assert(writeRgbStartReport[2] == kMagic1);
    assert(writeRgbStartReport[3] == kCmdWriteRgbStart);
    assert(writeRgbStartReport[4] == 6);
    assert(writeRgbStartReport[5] == 0);
    assert(writeRgbStartReport[6] == 0);
    assert(writeRgbStartReport[7] == 19);
    assert(writeRgbStartReport[8] == 20);
    assert(writeRgbStartReport[9] == static_cast<std::uint8_t>(kCmdWriteRgbStart + 6 + 0 + 0 + 19 + 20));

    const std::array<std::uint8_t, 20> samplePackData{1, 2, 3};
    const auto writeRgbPackReport = buildWriteRgbPack(0, samplePackData);
    assert(writeRgbPackReport[0] == kReportIdOut);
    assert(writeRgbPackReport[1] == kMagic0);
    assert(writeRgbPackReport[2] == kMagic1);
    assert(writeRgbPackReport[3] == kCmdWriteRgbPack);
    assert(writeRgbPackReport[4] == 23);
    assert(writeRgbPackReport[5] == 0);
    assert(writeRgbPackReport[6] == 1);
    assert(writeRgbPackReport[7] == 2);
    assert(writeRgbPackReport[8] == 3);

    const auto staticPayload = buildStaticRgbPayload(255, 128, 64, 100);
    assert(staticPayload[0] == 0x00);
    assert(staticPayload[1] == 0x03);
    assert(staticPayload[6] == 100);
    assert(staticPayload[7] == 12);
    assert(staticPayload[8] == 0x04);
    assert(staticPayload[20] == 255);
    assert(staticPayload[21] == 128);
    assert(staticPayload[22] == 64);

    std::cout << "Protocol tests passed\n";
    return 0;
}
