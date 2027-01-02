cmake_minimum_required(VERSION 3.20)
project(ApexSenseBridge VERSION 1.3.0 LANGUAGES CXX)
set(ASB_RELEASE_LABEL "${PROJECT_VERSION}-beta.2")
add_compile_definitions(ASB_RELEASE_LABEL="${ASB_RELEASE_LABEL}")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    # Ship a self-contained native runtime and let the linker discard unused
    # code across the static core library. End users no longer need the VC++
    # redistributable solely for ApexSenseBridge.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
endif()

# Xbox button icons in games that keep using the virtual DualSense (src/xbox_icons/README.md).
# The search works inside other x64 processes and has a part in MASM, so it needs MSVC for x64.
include(CMakeDependentOption)
cmake_dependent_option(ASB_XBOX_ICONS "Build the xbox-icons command" ON
    "WIN32;MSVC;CMAKE_SIZEOF_VOID_P EQUAL 8" OFF)

add_library(asb_core STATIC
    src/core/ApexProfileRestoreGuard.cpp
    src/diagnostics/Apex4GyroCapture.cpp
    src/diagnostics/HidDiagnostics.cpp
    src/dualsense/DualSenseFeedback.cpp
    src/dualsense/DualSenseFirmware.cpp
    src/dualsense/DualSenseInput.cpp
    src/dualsense/VirtualDualSenseStartup.cpp
    src/dualsense/TouchpadGestureProfile.cpp
    src/dualsense/TouchpadStickMapper.cpp
    src/dualsense/ViewTouchpadGesture.cpp
    src/dualsense/AdaptiveTriggerTranslation.cpp
    src/dualsense/AdaptiveTriggerBridge.cpp
    src/dualsense/Apex6TriggerEffect.cpp
    src/dualsense/Apex6HapticBridge.cpp
    src/dualsense/Apex6AudioTranslator.cpp
    src/dualsense/Apex6AudioHapticPipeline.cpp
    src/dualsense/Apex6EffectVoices.cpp
    src/dualsense/Apex6EventRecognizer.cpp
    src/dualsense/Apex6RecognizedHaptics.cpp
    src/dualsense/Apex6HapticArbiter.cpp
    src/dualsense/Apex6AudioHapticSession.cpp
    src/dualsense/Apex6FusedHaptics.cpp
    src/dualsense/Apex6HapticFusion.cpp
    src/dualsense/Apex6RumbleTexture.cpp
    src/dualsense/RumbleBridge.cpp
    src/dualsense/LightbarBridge.cpp
    src/dualsense/ViiperProtocol.cpp
    src/haptics/HapticProcessor.cpp
    src/platform/Apex6InputFusion.cpp
    src/platform/AudioEndpointProtection.cpp
    src/platform/CompetingHapticsEngines.cpp
    src/platform/HidHideClassFilters.cpp
    src/platform/HidTransport.cpp
    src/platform/PhysicalInputSource.h
    src/platform/SessionControl.cpp
    src/platform/SessionTuning.cpp
    src/platform/XInputMapping.cpp
    src/dualsense/XboxPadState.cpp
    src/flydigi/Apex4Input.cpp
    src/flydigi/Apex4Protocol.cpp
    src/flydigi/Apex4WritePacing.cpp
    src/flydigi/Apex5Identity.cpp
    src/flydigi/Apex5Input.cpp
    src/flydigi/Apex5Protocol.cpp
    src/flydigi/Apex6BatteryRefresher.cpp
    src/flydigi/Apex6Imu.cpp
    src/flydigi/Apex6Lighting.cpp
    src/flydigi/Apex6Protocol.cpp
    src/flydigi/Apex5Device.cpp
)
target_include_directories(asb_core PUBLIC src)

if(WIN32)
    target_sources(asb_core PRIVATE
        src/platform/windows/WindowsHidTransport.cpp
        src/platform/windows/WindowsAudioEndpointProtection.cpp
        src/platform/windows/WindowsAudioRouting.cpp
        src/platform/windows/WindowsLibViiperVirtualDualSense.cpp
        src/platform/windows/WindowsLibViiperVirtualXbox360.cpp
        src/platform/windows/WindowsVirtualDualSense.cpp
        src/platform/windows/WindowsXInputGamepad.cpp
        src/platform/windows/WindowsPhysicalControllerIsolation.cpp
        src/platform/windows/WindowsPhysicalInputSource.cpp
        src/platform/windows/WindowsRunningProcesses.cpp
        src/platform/windows/WindowsSessionControl.cpp
        src/platform/windows/WindowsSessionTuning.cpp
        src/platform/windows/WindowsProcessAudioCapture.cpp
    )
    target_link_libraries(asb_core PRIVATE setupapi hid cfgmgr32 ws2_32 xinput ole32 avrt mmdevapi)
else()
    target_sources(asb_core PRIVATE
        src/platform/UnsupportedHidTransport.cpp
        src/platform/UnsupportedAudioEndpointProtection.cpp
        src/platform/UnsupportedAudioRouting.cpp
        src/platform/UnsupportedVirtualDualSense.cpp
        src/platform/UnsupportedXInputGamepad.cpp
        src/platform/UnsupportedPhysicalControllerIsolation.cpp
        src/platform/UnsupportedPhysicalInputSource.cpp
        src/platform/UnsupportedRunningProcesses.cpp
        src/platform/UnsupportedSessionControl.cpp
        src/platform/UnsupportedSessionTuning.cpp
        src/platform/UnsupportedProcessAudioCapture.cpp
    )
endif()

if(WIN32)
    set(ASB_RC_FILE src/platform/windows/ApexSenseBridge.rc)
endif()

add_executable(ApexSenseBridge
    src/main.cpp
    src/cli/BridgeOptions.cpp
    src/cli/BridgeRuntimeSupport.cpp
    src/cli/BridgeTelemetry.cpp
    src/cli/CliApplication.cpp
    src/cli/CommandSupport.cpp
    src/cli/JsonSupport.cpp
    src/cli/DeviceCommands.cpp
    src/cli/VirtualDualSenseCommand.cpp
    src/cli/AudioHapticTestCommand.cpp
    src/cli/BridgeCommand.cpp
    src/cli/DualBridgeCommand.cpp
    ${ASB_RC_FILE}
)
target_link_libraries(ApexSenseBridge PRIVATE asb_core)
add_custom_command(TARGET ApexSenseBridge POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:ApexSenseBridge>/Data"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/data/haptic-sound-model.asbe"
        "$<TARGET_FILE_DIR:ApexSenseBridge>/Data/haptic-sound-model.asbe"
    VERBATIM)
if(WIN32)
    target_link_libraries(ApexSenseBridge PRIVATE psapi)
    target_compile_definitions(ApexSenseBridge PRIVATE
        ASB_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
        ASB_VERSION_MINOR=${PROJECT_VERSION_MINOR}
        ASB_VERSION_PATCH=${PROJECT_VERSION_PATCH}
        ASB_VERSION_STRING=\"${PROJECT_VERSION}\"
    )
endif()

if(ASB_XBOX_ICONS)
    enable_language(ASM_MASM)
    set(ASB_CAPSTONE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/capstone")
    add_library(asb_xbox_icons STATIC
        src/xbox_icons/Answers.cpp
        src/xbox_icons/CardTexts.cpp
        src/xbox_icons/Caves.cpp
        src/xbox_icons/Disassembler.cpp
        src/xbox_icons/GameCode.cpp
        src/xbox_icons/GameProcess.cpp
        src/xbox_icons/IconWatch.cpp
        src/xbox_icons/Json.cpp
        src/xbox_icons/Menu.cpp
        src/xbox_icons/PadRouter.cpp
        src/xbox_icons/Replug.cpp
        src/xbox_icons/Screen.cpp
        src/xbox_icons/Search.cpp
        src/xbox_icons/Toast.cpp
        src/xbox_icons/TrapHandler.asm
        src/xbox_icons/Traps.cpp
        src/xbox_icons/Values.cpp
        src/xbox_icons/Words.cpp
    )
    target_include_directories(asb_xbox_icons PUBLIC src/xbox_icons "${ASB_CAPSTONE_DIR}/include")
    target_compile_definitions(asb_xbox_icons PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    target_compile_options(asb_xbox_icons PUBLIC $<$<COMPILE_LANGUAGE:CXX>:/W4 /utf-8 /permissive- /EHsc>)
    target_link_libraries(asb_xbox_icons PUBLIC
        user32 psapi windowsapp d2d1 dwrite dwmapi gdi32 advapi32 windowscodecs)
    # A library of its own: the definitions above must not reach the sources of the bridge.
    add_library(asb_xbox_icons_command STATIC src/cli/XboxIconsCommand.cpp)
    target_include_directories(asb_xbox_icons_command PRIVATE src)
    target_link_libraries(asb_xbox_icons_command PRIVATE asb_xbox_icons)
    target_compile_options(asb_xbox_icons_command PRIVATE /Gy)
    target_sources(ApexSenseBridge PRIVATE src/platform/windows/WindowsXboxIconsProcess.cpp)
    target_link_libraries(ApexSenseBridge PRIVATE asb_xbox_icons_command)
    target_compile_definitions(ApexSenseBridge PRIVATE ASB_XBOX_ICONS)
    # The Tray shows its switch when the list of games lies beside it.
    add_custom_command(TARGET ApexSenseBridge POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${ASB_CAPSTONE_DIR}/capstone.dll"
                "${CMAKE_CURRENT_SOURCE_DIR}/data/xbox_icon_games.json"
                "$<TARGET_FILE_DIR:ApexSenseBridge>")
endif()

if(WIN32)
    add_executable(ApexSenseBridgeControl WIN32 src/control/ControlPanel.cpp ${ASB_RC_FILE})
    target_link_libraries(ApexSenseBridgeControl PRIVATE user32 shell32 advapi32)
    target_compile_definitions(ApexSenseBridgeControl PRIVATE
        ASB_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
        ASB_VERSION_MINOR=${PROJECT_VERSION_MINOR}
        ASB_VERSION_PATCH=${PROJECT_VERSION_PATCH}
        ASB_VERSION_STRING=\"${PROJECT_VERSION}\"
    )

    # Support-only diagnostic: build explicitly with
    # --target Apex5IsolationProbe. Never include it in normal/release builds.
    add_executable(Apex45TriggerCapture EXCLUDE_FROM_ALL
        src/tools/Apex45TriggerCapture.cpp src/cli/JsonSupport.cpp)
    target_link_libraries(Apex45TriggerCapture PRIVATE asb_core)

    add_executable(Apex5IsolationProbe EXCLUDE_FROM_ALL
        src/tools/Apex5IsolationProbe.cpp
        src/tools/Apex5IsolationProbe.rc
        ${ASB_RC_FILE}
    )
    target_link_libraries(Apex5IsolationProbe PRIVATE asb_core)
    target_compile_definitions(Apex5IsolationProbe PRIVATE
        ASB_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
        ASB_VERSION_MINOR=${PROJECT_VERSION_MINOR}
        ASB_VERSION_PATCH=${PROJECT_VERSION_PATCH}
        ASB_VERSION_STRING=\"${PROJECT_VERSION}\"
    )
endif()

if(MSVC)
    target_compile_options(asb_core PRIVATE /W4 /permissive- /EHsc /Gy $<$<CONFIG:Release>:/O2>)
    target_compile_options(ApexSenseBridge PRIVATE /W4 /permissive- /EHsc /Gy $<$<CONFIG:Release>:/O2>)
    target_compile_options(ApexSenseBridge PRIVATE /utf-8)
    if(WIN32)
        target_compile_options(ApexSenseBridgeControl PRIVATE /W4 /permissive- /EHsc /Gy /utf-8 $<$<CONFIG:Release>:/O2>)
        target_compile_options(Apex5IsolationProbe PRIVATE /W4 /permissive- /EHsc /Gy /utf-8 $<$<CONFIG:Release>:/O2>)
        # The probe embeds its requireAdministrator manifest as a resource.
        # Disable the linker's generated default manifest to avoid duplicate
        # RT_MANIFEST/1 resources.
        target_link_options(Apex5IsolationProbe PRIVATE /MANIFEST:NO)
    endif()
else()
    target_compile_options(asb_core PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(ApexSenseBridge PRIVATE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(ApexSenseBridgeTriggerPositionMarkersTests tests/test_trigger_position_markers.cpp)
    target_include_directories(ApexSenseBridgeTriggerPositionMarkersTests PRIVATE src)
    add_test(NAME trigger_position_markers COMMAND ApexSenseBridgeTriggerPositionMarkersTests)
    add_executable(ApexSenseBridgeTests
        tests/test_protocol.cpp
        src/dualsense/TouchpadStickMapper.cpp
        src/flydigi/Apex4Input.cpp
        src/flydigi/Apex4Protocol.cpp
        src/flydigi/Apex5Input.cpp
        src/flydigi/Apex5Protocol.cpp
        src/platform/XInputMapping.cpp
    )
    target_include_directories(ApexSenseBridgeTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME protocol COMMAND ApexSenseBridgeTests)

    add_executable(ApexSenseBridgeApex6ProtocolTests
        tests/test_apex6_protocol.cpp
        src/flydigi/Apex6Protocol.cpp
    )
    target_include_directories(ApexSenseBridgeApex6ProtocolTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex6ProtocolTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex6ProtocolTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex6_protocol COMMAND ApexSenseBridgeApex6ProtocolTests)

    add_executable(ApexSenseBridgeApex6ImuTests
        tests/test_apex6_imu.cpp
        src/flydigi/Apex6Imu.cpp
        src/flydigi/Apex6Protocol.cpp
    )
    target_include_directories(ApexSenseBridgeApex6ImuTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex6ImuTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex6ImuTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex6_imu COMMAND ApexSenseBridgeApex6ImuTests)

    add_executable(ApexSenseBridgeApex6LightingTests
        tests/test_apex6_lighting.cpp
        src/flydigi/Apex6Lighting.cpp
        src/flydigi/Apex6Protocol.cpp
    )
    target_include_directories(ApexSenseBridgeApex6LightingTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex6LightingTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex6LightingTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex6_lighting COMMAND ApexSenseBridgeApex6LightingTests)

    add_executable(ApexSenseBridgeMotionTiltTests
        tests/test_motion_tilt.cpp
    )
    target_include_directories(ApexSenseBridgeMotionTiltTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeMotionTiltTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeMotionTiltTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME motion_tilt COMMAND ApexSenseBridgeMotionTiltTests)

    add_executable(ApexSenseBridgeCompetingHapticsEnginesTests
        tests/test_competing_haptics_engines.cpp
        src/platform/CompetingHapticsEngines.cpp
    )
    target_include_directories(ApexSenseBridgeCompetingHapticsEnginesTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeCompetingHapticsEnginesTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeCompetingHapticsEnginesTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME competing_haptics_engines COMMAND ApexSenseBridgeCompetingHapticsEnginesTests)

    add_executable(ApexSenseBridgeDiagnosticTests
        tests/test_hid_diagnostics.cpp
        src/diagnostics/HidDiagnostics.cpp
    )
    target_include_directories(ApexSenseBridgeDiagnosticTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeDiagnosticTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeDiagnosticTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME hid_diagnostics COMMAND ApexSenseBridgeDiagnosticTests)

    add_executable(ApexSenseBridgeApex4GyroCaptureTests
        tests/test_apex4_gyro_capture.cpp
        src/diagnostics/Apex4GyroCapture.cpp
    )
    target_include_directories(ApexSenseBridgeApex4GyroCaptureTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex4GyroCaptureTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex4GyroCaptureTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex4_gyro_capture COMMAND ApexSenseBridgeApex4GyroCaptureTests)

    add_executable(ApexSenseBridgeApex4GyroWarningTests tests/test_apex4_gyro_warning.cpp)
    target_include_directories(ApexSenseBridgeApex4GyroWarningTests PRIVATE src)
    target_link_libraries(ApexSenseBridgeApex4GyroWarningTests PRIVATE asb_core)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex4GyroWarningTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex4GyroWarningTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex4_gyro_warning COMMAND ApexSenseBridgeApex4GyroWarningTests)

    add_executable(ApexSenseBridgeIdentityTests tests/test_identity.cpp)
    target_link_libraries(ApexSenseBridgeIdentityTests PRIVATE asb_core)
    if(MSVC)
        target_compile_options(ApexSenseBridgeIdentityTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeIdentityTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME identity_guard COMMAND ApexSenseBridgeIdentityTests)

    add_executable(ApexSenseBridgeApex6MotionGuardTests tests/test_apex6_motion_guard.cpp)
    target_link_libraries(ApexSenseBridgeApex6MotionGuardTests PRIVATE asb_core)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex6MotionGuardTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex6MotionGuardTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex6_motion_guard COMMAND ApexSenseBridgeApex6MotionGuardTests)

    add_executable(ApexSenseBridgeApex6ProfileTests tests/test_apex6_profile.cpp)
    target_link_libraries(ApexSenseBridgeApex6ProfileTests PRIVATE asb_core)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex6ProfileTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex6ProfileTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex6_profile COMMAND ApexSenseBridgeApex6ProfileTests)

    add_executable(ApexSenseBridgeVirtualDualSenseTests
        tests/test_virtual_dualsense.cpp
        src/dualsense/DualSenseFeedback.cpp
        src/dualsense/DualSenseFirmware.cpp
        src/dualsense/DualSenseInput.cpp
        src/dualsense/VirtualDualSenseStartup.cpp
        src/dualsense/ViiperProtocol.cpp
    )
    target_include_directories(ApexSenseBridgeVirtualDualSenseTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeVirtualDualSenseTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeVirtualDualSenseTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME virtual_dualsense_protocol COMMAND ApexSenseBridgeVirtualDualSenseTests)

    add_executable(ApexSenseBridgeTriggerTranslationTests
        tests/test_adaptive_trigger_translation.cpp
        src/dualsense/AdaptiveTriggerTranslation.cpp
    )
    target_include_directories(ApexSenseBridgeTriggerTranslationTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeTriggerTranslationTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeTriggerTranslationTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME adaptive_trigger_translation COMMAND ApexSenseBridgeTriggerTranslationTests)

    add_executable(ApexSenseBridgeTriggerBridgeTests tests/test_adaptive_trigger_bridge.cpp)
    target_link_libraries(ApexSenseBridgeTriggerBridgeTests PRIVATE asb_core)
    if(MSVC)
        target_compile_options(ApexSenseBridgeTriggerBridgeTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeTriggerBridgeTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME adaptive_trigger_bridge COMMAND ApexSenseBridgeTriggerBridgeTests)

    add_executable(ApexSenseBridgeFeedbackWriterTests tests/test_apex_feedback_writer.cpp)
    target_link_libraries(ApexSenseBridgeFeedbackWriterTests PRIVATE asb_core)
    if(MSVC)
        target_compile_options(ApexSenseBridgeFeedbackWriterTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeFeedbackWriterTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex_feedback_writer COMMAND ApexSenseBridgeFeedbackWriterTests)

    add_executable(ApexSenseBridgeApex4WritePacingTests tests/test_apex4_write_pacing.cpp)
    target_link_libraries(ApexSenseBridgeApex4WritePacingTests PRIVATE asb_core)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex4WritePacingTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex4WritePacingTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex4_write_pacing COMMAND ApexSenseBridgeApex4WritePacingTests)

    add_executable(ApexSenseBridgeRumbleTests tests/test_rumble_bridge.cpp)
    target_link_libraries(ApexSenseBridgeRumbleTests PRIVATE asb_core)
    if(MSVC)
        target_compile_options(ApexSenseBridgeRumbleTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeRumbleTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME rumble_bridge COMMAND ApexSenseBridgeRumbleTests)

    add_executable(ApexSenseBridgeApex6HapticTests
        tests/test_apex6_haptic_bridge.cpp
    )
    target_link_libraries(ApexSenseBridgeApex6HapticTests PRIVATE asb_core)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex6HapticTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex6HapticTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex6_haptic_bridge COMMAND ApexSenseBridgeApex6HapticTests)
    add_executable(ApexSenseBridgeApex6RumbleTextureTests
        tests/test_apex6_rumble_texture.cpp
        src/dualsense/Apex6RumbleTexture.cpp
    )
    target_include_directories(ApexSenseBridgeApex6RumbleTextureTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex6RumbleTextureTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex6RumbleTextureTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex6_rumble_texture COMMAND ApexSenseBridgeApex6RumbleTextureTests)
    add_executable(ApexSenseBridgeApex6HapticFusionTests
        tests/test_apex6_haptic_fusion.cpp
        src/dualsense/Apex6HapticFusion.cpp
        src/dualsense/Apex6RumbleTexture.cpp
    )
    target_include_directories(ApexSenseBridgeApex6HapticFusionTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex6HapticFusionTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex6HapticFusionTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex6_haptic_fusion COMMAND ApexSenseBridgeApex6HapticFusionTests)
    add_executable(ApexSenseBridgeApex6AudioTranslatorTests
        tests/test_apex6_audio_translator.cpp
        src/dualsense/Apex6AudioTranslator.cpp
    )
    target_include_directories(ApexSenseBridgeApex6AudioTranslatorTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex6AudioTranslatorTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex6AudioTranslatorTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex6_audio_translator COMMAND ApexSenseBridgeApex6AudioTranslatorTests)

    add_executable(ApexSenseBridgeApex6AudioHapticPipelineTests
        tests/test_apex6_audio_haptic_pipeline.cpp
        src/dualsense/Apex6AudioHapticPipeline.cpp
        src/dualsense/Apex6AudioTranslator.cpp
    )
    target_include_directories(ApexSenseBridgeApex6AudioHapticPipelineTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex6AudioHapticPipelineTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex6AudioHapticPipelineTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex6_audio_haptic_pipeline COMMAND ApexSenseBridgeApex6AudioHapticPipelineTests)

    add_executable(ApexSenseBridgeApex6EventRecognizerTests
        tests/test_apex6_event_recognizer.cpp
        src/dualsense/Apex6AudioHapticPipeline.cpp
        src/dualsense/Apex6AudioTranslator.cpp
        src/dualsense/Apex6EffectVoices.cpp
        src/dualsense/Apex6EventRecognizer.cpp
        src/dualsense/Apex6RecognizedHaptics.cpp
    )
    target_include_directories(ApexSenseBridgeApex6EventRecognizerTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex6EventRecognizerTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex6EventRecognizerTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex6_event_recognizer COMMAND ApexSenseBridgeApex6EventRecognizerTests)

    add_executable(ApexSenseBridgeApex6AudioHapticSessionTests
        tests/test_apex6_audio_haptic_session.cpp
        src/dualsense/Apex6AudioHapticPipeline.cpp
        src/dualsense/Apex6AudioTranslator.cpp
        src/dualsense/Apex6EffectVoices.cpp
        src/dualsense/Apex6EventRecognizer.cpp
        src/dualsense/Apex6RecognizedHaptics.cpp
        src/dualsense/Apex6FusedHaptics.cpp
        src/dualsense/Apex6HapticFusion.cpp
        src/dualsense/Apex6RumbleTexture.cpp
        src/dualsense/DualSenseFeedback.cpp
        src/dualsense/Apex6HapticArbiter.cpp
        src/dualsense/Apex6AudioHapticSession.cpp
    )
    target_include_directories(ApexSenseBridgeApex6AudioHapticSessionTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex6AudioHapticSessionTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex6AudioHapticSessionTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex6_audio_haptic_session COMMAND ApexSenseBridgeApex6AudioHapticSessionTests)

    if(WIN32)
        add_executable(ApexSenseBridgeHapticPlay EXCLUDE_FROM_ALL tools/haptic-play/main.cpp)
        target_include_directories(ApexSenseBridgeHapticPlay PRIVATE src)
        target_link_libraries(ApexSenseBridgeHapticPlay PRIVATE asb_core winmm)
        if(MSVC)
            target_compile_options(ApexSenseBridgeHapticPlay PRIVATE /W4 /permissive- /EHsc /utf-8)
        endif()
    endif()
    if(WIN32)
        set(ASB_VOICE_GATE_DIR "" CACHE PATH "Directory holding voice_gate.h for the haptic tools (optional)")
        add_executable(ApexSenseBridgeHapticLive EXCLUDE_FROM_ALL tools/haptic-live/main.cpp)
        target_include_directories(ApexSenseBridgeHapticLive PRIVATE src)
        target_link_libraries(ApexSenseBridgeHapticLive PRIVATE asb_core avrt mmdevapi ole32 winmm)
        if(ASB_VOICE_GATE_DIR)
            target_include_directories(ApexSenseBridgeHapticLive PRIVATE "${ASB_VOICE_GATE_DIR}")
            target_compile_definitions(ApexSenseBridgeHapticLive PRIVATE ASB_LIVE_VOICE_GATE=1)
        endif()
        if(MSVC)
            target_compile_options(ApexSenseBridgeHapticLive PRIVATE /W4 /permissive- /EHsc /utf-8)
        endif()

        add_executable(ApexSenseBridgeHapticTranslateBench EXCLUDE_FROM_ALL
            tools/haptic-translate-bench/main.cpp
            src/dualsense/Apex6AudioTranslator.cpp
        )
        target_include_directories(ApexSenseBridgeHapticTranslateBench PRIVATE src)
        if(ASB_VOICE_GATE_DIR)
            target_include_directories(ApexSenseBridgeHapticTranslateBench PRIVATE "${ASB_VOICE_GATE_DIR}")
            target_compile_definitions(ApexSenseBridgeHapticTranslateBench PRIVATE ASB_BENCH_VOICE_GATE=1)
        endif()
        if(MSVC)
            target_compile_options(ApexSenseBridgeHapticTranslateBench PRIVATE /W4 /permissive- /EHsc)
        endif()
    endif()

    add_executable(ApexSenseBridgeApex6DualTriggerTests
        tests/test_apex6_dual_trigger.cpp
    )
    target_link_libraries(ApexSenseBridgeApex6DualTriggerTests PRIVATE asb_core)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex6DualTriggerTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex6DualTriggerTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex6_dual_trigger COMMAND ApexSenseBridgeApex6DualTriggerTests)

    add_executable(ApexSenseBridgeHapticProcessorTests
        tests/test_haptic_processor.cpp
        src/haptics/HapticProcessor.cpp
    )
    target_include_directories(ApexSenseBridgeHapticProcessorTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeHapticProcessorTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeHapticProcessorTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME haptic_processor COMMAND ApexSenseBridgeHapticProcessorTests)

    add_executable(ApexSenseBridgeXInputMappingTests
        tests/test_xinput_mapping.cpp
        src/platform/XInputMapping.cpp
    )
    target_include_directories(ApexSenseBridgeXInputMappingTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeXInputMappingTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeXInputMappingTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME xinput_mapping COMMAND ApexSenseBridgeXInputMappingTests)

    add_executable(ApexSenseBridgeApex6InputFusionTests
        tests/test_apex6_input_fusion.cpp
    )
    target_link_libraries(ApexSenseBridgeApex6InputFusionTests PRIVATE asb_core)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex6InputFusionTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex6InputFusionTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex6_input_fusion COMMAND ApexSenseBridgeApex6InputFusionTests)

    add_executable(ApexSenseBridgePhysicalInputFreshnessTests
        tests/test_physical_input_freshness.cpp
    )
    target_include_directories(ApexSenseBridgePhysicalInputFreshnessTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgePhysicalInputFreshnessTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgePhysicalInputFreshnessTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME physical_input_freshness
             COMMAND ApexSenseBridgePhysicalInputFreshnessTests)

    add_executable(ApexSenseBridgeAudioFloodDetectorTests
        tests/test_audio_flood_detector.cpp
    )
    target_include_directories(ApexSenseBridgeAudioFloodDetectorTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeAudioFloodDetectorTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeAudioFloodDetectorTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME audio_flood_detector
             COMMAND ApexSenseBridgeAudioFloodDetectorTests)

    add_executable(ApexSenseBridgeStrengthChangeLogTests
        tests/test_strength_change_log.cpp
    )
    target_include_directories(ApexSenseBridgeStrengthChangeLogTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeStrengthChangeLogTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeStrengthChangeLogTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME strength_change_log
             COMMAND ApexSenseBridgeStrengthChangeLogTests)

    add_executable(ApexSenseBridgeApex5TriggerSilenceTests
        tests/test_apex5_trigger_silence.cpp
        src/dualsense/TouchpadStickMapper.cpp
        src/flydigi/Apex5Input.cpp
        src/flydigi/Apex5Protocol.cpp
        src/platform/XInputMapping.cpp
    )
    target_include_directories(ApexSenseBridgeApex5TriggerSilenceTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeApex5TriggerSilenceTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeApex5TriggerSilenceTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME apex5_trigger_silence
             COMMAND ApexSenseBridgeApex5TriggerSilenceTests)

    add_executable(ApexSenseBridgePhysicalInputActivityTests
        tests/test_physical_input_activity.cpp
    )
    target_include_directories(ApexSenseBridgePhysicalInputActivityTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgePhysicalInputActivityTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgePhysicalInputActivityTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME physical_input_activity
             COMMAND ApexSenseBridgePhysicalInputActivityTests)

    add_executable(ApexSenseBridgeViewTouchpadGestureTests
        tests/test_view_touchpad_gesture.cpp
        src/dualsense/ViewTouchpadGesture.cpp
    )
    target_include_directories(ApexSenseBridgeViewTouchpadGestureTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeViewTouchpadGestureTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeViewTouchpadGestureTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME view_touchpad_gesture COMMAND ApexSenseBridgeViewTouchpadGestureTests)

    add_executable(ApexSenseBridgeTouchpadGestureProfileTests
        tests/test_touchpad_gesture_profile.cpp
        src/dualsense/TouchpadGestureProfile.cpp
    )
    target_include_directories(ApexSenseBridgeTouchpadGestureProfileTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeTouchpadGestureProfileTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeTouchpadGestureProfileTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME touchpad_gesture_profiles COMMAND ApexSenseBridgeTouchpadGestureProfileTests)

    add_executable(ApexSenseBridgeTouchpadStickMapperTests
        tests/test_touchpad_stick_mapper.cpp
        src/dualsense/TouchpadStickMapper.cpp
    )
    target_include_directories(ApexSenseBridgeTouchpadStickMapperTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeTouchpadStickMapperTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeTouchpadStickMapperTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME touchpad_stick_mapper COMMAND ApexSenseBridgeTouchpadStickMapperTests)

    add_executable(ApexSenseBridgeXboxPadStateTests
        tests/test_xbox_pad_state.cpp
        src/dualsense/XboxPadState.cpp
        src/dualsense/DualSenseFeedback.cpp
        src/platform/XInputMapping.cpp
    )
    target_include_directories(ApexSenseBridgeXboxPadStateTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeXboxPadStateTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeXboxPadStateTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME xbox_pad_state COMMAND ApexSenseBridgeXboxPadStateTests)

    add_executable(ApexSenseBridgeBridgeOptionsTests
        tests/test_bridge_options.cpp
        src/cli/BridgeOptions.cpp
        src/dualsense/TouchpadGestureProfile.cpp
        src/dualsense/TouchpadStickMapper.cpp
        src/platform/SessionControl.cpp
    )
    target_include_directories(ApexSenseBridgeBridgeOptionsTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeBridgeOptionsTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeBridgeOptionsTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME bridge_options COMMAND ApexSenseBridgeBridgeOptionsTests)

    add_executable(ApexSenseBridgePadRouterTests tests/test_pad_router.cpp)
    target_include_directories(ApexSenseBridgePadRouterTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgePadRouterTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgePadRouterTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME pad_router COMMAND ApexSenseBridgePadRouterTests)

    add_executable(ApexSenseBridgeBridgeRuntimeSupportTests
        tests/test_bridge_runtime_support.cpp
        src/cli/BridgeRuntimeSupport.cpp
    )
    target_include_directories(ApexSenseBridgeBridgeRuntimeSupportTests PRIVATE src)
    if(WIN32)
        target_link_libraries(ApexSenseBridgeBridgeRuntimeSupportTests PRIVATE psapi)
    endif()
    if(MSVC)
        target_compile_options(ApexSenseBridgeBridgeRuntimeSupportTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeBridgeRuntimeSupportTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME bridge_runtime_support COMMAND ApexSenseBridgeBridgeRuntimeSupportTests)

    add_executable(ApexSenseBridgeDeviceOpenRetryTests tests/test_device_open_retry.cpp)
    target_include_directories(ApexSenseBridgeDeviceOpenRetryTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeDeviceOpenRetryTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeDeviceOpenRetryTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME device_open_retry COMMAND ApexSenseBridgeDeviceOpenRetryTests)

    add_executable(ApexSenseBridgeDualBridgeTests tests/test_dual_bridge.cpp)
    target_link_libraries(ApexSenseBridgeDualBridgeTests PRIVATE asb_core)
    if(MSVC)
        target_compile_options(ApexSenseBridgeDualBridgeTests PRIVATE /W4 /permissive-)
    else()
        target_compile_options(ApexSenseBridgeDualBridgeTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME dual_bridge COMMAND ApexSenseBridgeDualBridgeTests)

    add_executable(ApexSenseBridgePhysicalReattachTests tests/test_physical_reattach.cpp)
    target_include_directories(ApexSenseBridgePhysicalReattachTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgePhysicalReattachTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgePhysicalReattachTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME physical_reattach COMMAND ApexSenseBridgePhysicalReattachTests)

    add_executable(ApexSenseBridgeFeedbackRouterTests
        tests/test_feedback_router.cpp
        src/dualsense/DualSenseFeedback.cpp
    )
    target_include_directories(ApexSenseBridgeFeedbackRouterTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeFeedbackRouterTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeFeedbackRouterTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME feedback_router COMMAND ApexSenseBridgeFeedbackRouterTests)

    add_executable(ApexSenseBridgeBridgeTelemetryTests
        tests/test_bridge_telemetry.cpp
        src/cli/BridgeTelemetry.cpp
        src/cli/JsonSupport.cpp
        src/dualsense/VirtualDualSenseStartup.cpp
        src/platform/AudioEndpointProtection.cpp
    )
    target_include_directories(ApexSenseBridgeBridgeTelemetryTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeBridgeTelemetryTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeBridgeTelemetryTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME bridge_telemetry COMMAND ApexSenseBridgeBridgeTelemetryTests)

    add_executable(ApexSenseBridgeAudioEndpointProtectionTests
        tests/test_audio_endpoint_protection.cpp
        src/platform/AudioEndpointProtection.cpp
    )
    target_include_directories(ApexSenseBridgeAudioEndpointProtectionTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeAudioEndpointProtectionTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeAudioEndpointProtectionTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME audio_endpoint_identity_guard
             COMMAND ApexSenseBridgeAudioEndpointProtectionTests)

    add_executable(ApexSenseBridgeAudioTestMeterTests
        tests/test_audio_test_meter.cpp
    )
    target_include_directories(ApexSenseBridgeAudioTestMeterTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeAudioTestMeterTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeAudioTestMeterTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME audio_test_meter
             COMMAND ApexSenseBridgeAudioTestMeterTests)

    add_executable(ApexSenseBridgeHidHideClassFilterTests
        tests/test_hidhide_class_filters.cpp
        src/platform/HidHideClassFilters.cpp
    )
    target_include_directories(ApexSenseBridgeHidHideClassFilterTests PRIVATE src)
    if(MSVC)
        target_compile_options(ApexSenseBridgeHidHideClassFilterTests PRIVATE /W4 /permissive- /EHsc)
    else()
        target_compile_options(ApexSenseBridgeHidHideClassFilterTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME hidhide_class_filters COMMAND ApexSenseBridgeHidHideClassFilterTests)

    if(WIN32)
        add_test(NAME trigger_position_capture_analysis
                 COMMAND powershell -NoProfile -NonInteractive -ExecutionPolicy Bypass
                         -File ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_trigger_position_capture_analysis.ps1)
        add_executable(ApexSenseBridgeSessionControlWindowsTests
            tests/test_session_control.cpp
        )
        target_link_libraries(ApexSenseBridgeSessionControlWindowsTests PRIVATE asb_core)
        if(MSVC)
            target_compile_options(ApexSenseBridgeSessionControlWindowsTests PRIVATE /W4 /permissive- /EHsc)
        else()
            target_compile_options(ApexSenseBridgeSessionControlWindowsTests PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME session_control_windows
                 COMMAND ApexSenseBridgeSessionControlWindowsTests)

        add_executable(ApexSenseBridgeXboxIconsProcessWindowsTests
            tests/test_xbox_icons_process.cpp
            src/platform/windows/WindowsXboxIconsProcess.cpp
        )
        target_include_directories(ApexSenseBridgeXboxIconsProcessWindowsTests PRIVATE src)
        if(MSVC)
            target_compile_options(ApexSenseBridgeXboxIconsProcessWindowsTests PRIVATE /W4 /permissive- /EHsc)
        else()
            target_compile_options(ApexSenseBridgeXboxIconsProcessWindowsTests PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME xbox_icons_process_windows
                 COMMAND ApexSenseBridgeXboxIconsProcessWindowsTests)

        if(ASB_XBOX_ICONS)
            add_executable(ApexSenseBridgeXboxIconWatchTests tests/test_xbox_icon_watch.cpp)
            target_link_libraries(ApexSenseBridgeXboxIconWatchTests PRIVATE asb_xbox_icons)
            add_custom_command(TARGET ApexSenseBridgeXboxIconWatchTests POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ASB_CAPSTONE_DIR}/capstone.dll"
                        "$<TARGET_FILE_DIR:ApexSenseBridgeXboxIconWatchTests>"
                COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/xbox-icon-watch")
            add_test(NAME xbox_icon_watch COMMAND ApexSenseBridgeXboxIconWatchTests loop
                     "${CMAKE_CURRENT_BINARY_DIR}/xbox-icon-watch")
        endif()

        add_executable(ApexSenseBridgeSessionTuningWindowsTests
            tests/test_session_tuning.cpp
        )
        target_link_libraries(ApexSenseBridgeSessionTuningWindowsTests PRIVATE asb_core)
        if(MSVC)
            target_compile_options(ApexSenseBridgeSessionTuningWindowsTests PRIVATE /W4 /permissive- /EHsc)
        else()
            target_compile_options(ApexSenseBridgeSessionTuningWindowsTests PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME session_tuning_windows
                 COMMAND ApexSenseBridgeSessionTuningWindowsTests)

        add_executable(ApexSenseBridgeVirtualDualSenseWindowsTests
            tests/test_windows_virtual_dualsense.cpp
        )
        target_link_libraries(ApexSenseBridgeVirtualDualSenseWindowsTests PRIVATE asb_core ws2_32)
        if(MSVC)
            target_compile_options(ApexSenseBridgeVirtualDualSenseWindowsTests PRIVATE /W4 /permissive- /EHsc)
        else()
            target_compile_options(ApexSenseBridgeVirtualDualSenseWindowsTests PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME virtual_dualsense_windows_lifecycle
                 COMMAND ApexSenseBridgeVirtualDualSenseWindowsTests)

        add_executable(ApexSenseBridgePhysicalIsolationWindowsTests
            tests/test_physical_controller_isolation.cpp
        )
        target_link_libraries(ApexSenseBridgePhysicalIsolationWindowsTests PRIVATE asb_core)
        if(MSVC)
            target_compile_options(ApexSenseBridgePhysicalIsolationWindowsTests PRIVATE /W4 /permissive- /EHsc)
        else()
            target_compile_options(ApexSenseBridgePhysicalIsolationWindowsTests PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME physical_isolation_space_station_guard
                 COMMAND ApexSenseBridgePhysicalIsolationWindowsTests)

        add_executable(ApexSenseBridgeHidTransportWindowsTests
            tests/test_windows_hid_transport.cpp
        )
        target_link_libraries(ApexSenseBridgeHidTransportWindowsTests PRIVATE asb_core)
        if(MSVC)
            target_compile_options(ApexSenseBridgeHidTransportWindowsTests PRIVATE /W4 /permissive- /EHsc)
        else()
            target_compile_options(ApexSenseBridgeHidTransportWindowsTests PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME hid_transport_windows
                 COMMAND ApexSenseBridgeHidTransportWindowsTests)

        add_test(NAME installer_registry_contract
                 COMMAND powershell -NoProfile -NonInteractive
                         -ExecutionPolicy Bypass
                         -File ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_installer_registry_contract.ps1)
        add_test(NAME portable_driver_helper_contract
                 COMMAND powershell -NoProfile -NonInteractive
                         -ExecutionPolicy Bypass
                         -File ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_portable_driver_helper.ps1)
        add_test(NAME updater_identity_contract
                 COMMAND powershell -NoProfile -NonInteractive
                         -ExecutionPolicy Bypass
                         -File ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_updater_identity_contract.ps1)
        add_test(NAME release_version_contract
                 COMMAND powershell -NoProfile -NonInteractive
                         -ExecutionPolicy Bypass
                         -File ${CMAKE_CURRENT_SOURCE_DIR}/scripts/verify-version-consistency.ps1)
    endif()
endif()
