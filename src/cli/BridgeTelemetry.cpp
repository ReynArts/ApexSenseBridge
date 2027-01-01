#include "cli/BridgeTelemetry.h"

#include "cli/JsonSupport.h"

#include <fstream>
#include <iomanip>
#include <ostream>

namespace asb::cli {
namespace {

void writeTriggerEntry(std::ostream& output,
                       const asb::dualsense::Apex6TriggerTraceEntry& entry) {
    output << "{\"ms\": " << entry.elapsedMilliseconds
           << ", \"side\": \"" << (entry.side == TriggerSide::Left ? "lt" : "rt")
           << "\", \"status\": \"" << asb::dualsense::apex6TriggerTraceStatusName(entry.status)
           << "\", \"position\": " << static_cast<unsigned>(entry.position)
           << ", \"enable_bits\": " << static_cast<unsigned>(entry.enableBits)
           << ", \"bytes\": [";
    for (std::size_t index = 0; index < entry.bytes.size(); ++index) {
        if (index != 0) output << ',';
        output << static_cast<unsigned>(entry.bytes[index]);
    }
    output << "]}";
}

void writeOptionalTriggerEntry(std::ostream& output,
    const std::optional<asb::dualsense::Apex6TriggerTraceEntry>& entry) {
    if (entry) writeTriggerEntry(output, *entry);
    else output << "null";
}

void writeVirtualStartupProbes(
    std::ostream& output,
    const std::vector<asb::dualsense::VirtualDualSenseProbeReport>& probes) {
    output << "  \"virtual_startup_probes\": [";
    for (std::size_t index = 0; index < probes.size(); ++index) {
        const auto& probe = probes[index];
        output << (index == 0 ? "\n" : ",\n")
               << "    {\"attempt\": " << probe.attempt
               << ", \"outcome\": \""
               << asb::dualsense::virtualDualSenseProbeOutcomeName(probe.outcome)
               << "\", \"elapsed_ms\": " << probe.elapsedMilliseconds
               << ", \"deadline_ms\": " << probe.deadlineMilliseconds
               << ", \"extended\": " << (probe.extended ? "true" : "false")
               << ", \"first_new_ms\": " << probe.firstNewInterfaceMilliseconds
               << ", \"enumerations\": " << probe.enumerations
               << ", \"enumeration_failures\": " << probe.enumerationFailures
               << ", \"baseline\": " << probe.baselineInterfaces
               << ", \"baseline_vanished\": " << probe.baselineVanished
               << ", \"baseline_reappeared\": " << probe.baselineReappeared
               << ", \"new_gamepad\": " << probe.newGamepadInterfaces
               << ", \"new_unreadable\": " << probe.newUnreadableInterfaces
               << ", \"new_other\": " << probe.newOtherInterfaces
               << ", \"candidate_failures\": " << probe.candidateFailures
               << ", \"last_error\": \"" << jsonEscape(probe.lastError)
               << "\", \"interfaces\": [";
        for (std::size_t entryIndex = 0; entryIndex < probe.interfaces.size(); ++entryIndex) {
            const auto& entry = probe.interfaces[entryIndex];
            output << (entryIndex == 0 ? "" : ", ")
                   << "{\"state\": \"" << jsonEscape(entry.state)
                   << "\", \"interface\": \"" << jsonEscape(entry.interfaceNumber)
                   << "\", \"usage_page\": " << entry.usagePage
                   << ", \"usage\": " << entry.usage
                   << ", \"input_report_length\": " << entry.inputReportLength
                   << ", \"feature_report_length\": " << entry.featureReportLength
                   << ", \"first_seen_ms\": " << entry.firstSeenMilliseconds
                   << ", \"detail\": \"" << jsonEscape(entry.detail)
                   << "\", \"path\": \"" << jsonEscape(entry.path) << "\"}";
        }
        output << "]}";
    }
    output << (probes.empty() ? "],\n" : "\n  ],\n");
}

} // namespace

void writeApex6TriggerEventLine(
    std::ostream& output,
    const asb::dualsense::Apex6TriggerTraceEntry& entry) {
    writeTriggerEntry(output, entry);
    output << '\n';
}

void writeAdaptiveTriggerDiagnostics(std::ostream& output,
                                     const asb::dualsense::AdaptiveTriggerBridgeStats& stats) {
    output << "last_unsupported_lt_ds_type="
           << static_cast<unsigned>(stats.lastUnsupportedLeftDualSenseType) << '\n'
           << "last_unsupported_rt_ds_type="
           << static_cast<unsigned>(stats.lastUnsupportedRightDualSenseType) << '\n'
           << "unsupported_by_type=";
    for (std::size_t index = 0; index < stats.unsupportedByType.size(); ++index) {
        const auto& [type, count] = stats.unsupportedByType[index];
        output << (index == 0 ? "" : ",") << "0x" << std::hex << static_cast<unsigned>(type)
               << std::dec << ':' << count;
    }
    output << '\n'
           << "zone_profiles=" << stats.zoneProfiles << '\n'
           << "zone_transitions=" << stats.zoneTransitions << '\n'
           << "periodic_profiles=" << stats.periodicProfiles << '\n'
           << "periodic_transitions=" << stats.periodicTransitions << '\n'
           << "zone_latency_samples=" << stats.zoneLatencySamples << '\n'
           << "zone_latency_avg_us="
           << (stats.zoneLatencySamples != 0 ? stats.zoneLatencyTotalUs / stats.zoneLatencySamples : 0) << '\n'
           << "zone_latency_max_us=" << stats.zoneLatencyMaxUs << '\n'
           << "periodic_lateness_samples=" << stats.periodicLatenessSamples << '\n'
           << "periodic_lateness_avg_us="
           << (stats.periodicLatenessSamples != 0
                   ? stats.periodicLatenessTotalUs / stats.periodicLatenessSamples : 0) << '\n'
           << "periodic_lateness_max_us=" << stats.periodicLatenessMaxUs << '\n';
    for (std::size_t index = 0; index < stats.leftBlocks.size(); ++index) {
        output << "trigger_block_lt_" << index << '=' << stats.leftBlocks[index] << '\n';
    }
    for (std::size_t index = 0; index < stats.rightBlocks.size(); ++index) {
        output << "trigger_block_rt_" << index << '=' << stats.rightBlocks[index] << '\n';
    }
}

void writeApex6TriggerTrace(std::ostream& output,
                           const asb::dualsense::Apex6HapticBridgeStats& stats) {
    const auto print = [&output](std::string_view key,
        const std::optional<asb::dualsense::Apex6TriggerTraceEntry>& entry) {
        output << key << '=';
        if (entry) writeTriggerEntry(output, *entry);
        else output << "none";
        output << '\n';
    };
    print("apex6_last_active_lt", stats.lastActiveLeft);
    print("apex6_last_active_rt", stats.lastActiveRight);
    print("apex6_last_vibration_lt", stats.lastVibrationLeft);
    print("apex6_last_vibration_rt", stats.lastVibrationRight);
    print("apex6_last_rejected_lt", stats.lastRejectedLeft);
    print("apex6_last_rejected_rt", stats.lastRejectedRight);
    output << "apex6_report_signature_overflow=" << stats.reportSignatureOverflow << '\n';
    for (std::size_t index = 0; index < stats.reportSignatureCount; ++index) {
        const auto& entry = stats.reportSignatures[index];
        output << "apex6_report_signature_" << index << "={\"flags\": ["
               << static_cast<unsigned>(entry.enableBits1) << ", "
               << static_cast<unsigned>(entry.enableBits2) << ", "
               << static_cast<unsigned>(entry.enableBits3) << "], \"left_mode\": "
               << static_cast<unsigned>(entry.leftMode) << ", \"right_mode\": "
               << static_cast<unsigned>(entry.rightMode) << ", \"rumble\": "
               << (entry.rumble ? "true" : "false") << ", \"count\": " << entry.count
               << ", \"first_ms\": " << entry.firstMilliseconds
               << ", \"last_ms\": " << entry.lastMilliseconds << "}\n";
    }
    output << "apex6_trigger_trace_overwritten=" << stats.triggerTraceOverwritten << '\n';
    for (std::size_t index = 0; index < stats.triggerTraceCount; ++index) {
        output << "apex6_trigger_trace_" << index << '=';
        writeTriggerEntry(output, stats.triggerTrace[index]);
        output << '\n';
    }
}

void writeBridgeTelemetry(std::ostream& output, const BridgeTelemetry& telemetry) {
    const auto& virtualStats = telemetry.virtualStats;
    const auto& physicalStats = telemetry.physicalStats;
    output << std::fixed << std::setprecision(3)
           << "{\n"
           << "  \"schema\": 1,\n"
           << "  \"virtual_backend\": \""
           << jsonEscape(virtualStats.backendVersion) << "\",\n"
           << "  \"input_mode\": \"mandatory-full-proxy\",\n"
           << "  \"input_backend\": \"" << jsonEscape(telemetry.inputBackend) << "\",\n"
           << "  \"independent_trigger_startup_recoveries\": "
           << telemetry.independentTriggerStartupRecoveries << ",\n"
           << "  \"independent_trigger_runtime_recoveries\": "
           << telemetry.independentTriggerRuntimeRecoveries << ",\n"
           << "  \"physical_reattaches\": " << telemetry.physicalReattaches << ",\n"
           << "  \"physical_lost_ms\": " << telemetry.physicalLostMilliseconds << ",\n"
           << "  \"virtual_input_monitor\": \""
           << (telemetry.virtualInputMonitorEnabled ? "enabled" : "disabled")
           << "\",\n"
           << "  \"virtual_startup_attempts\": " << telemetry.startupAttempts << ",\n";
    writeVirtualStartupProbes(output, telemetry.virtualStartupProbes);
    output << "  \"initialization_ms\": " << telemetry.initializationMilliseconds << ",\n"
           << "  \"initialization_physical_input_ms\": "
           << telemetry.physicalInputInitializationMilliseconds << ",\n"
           << "  \"initialization_virtual_input_ms\": "
           << telemetry.virtualInputInitializationMilliseconds << ",\n"
           << "  \"initialization_firmware_ms\": "
           << telemetry.firmwareInitializationMilliseconds << ",\n"
           << "  \"initialization_isolation_ms\": "
           << telemetry.isolationInitializationMilliseconds << ",\n"
           << "  \"backend_initialization_bootstrap_us\": "
           << virtualStats.initializationBootstrapUs << ",\n"
           << "  \"backend_initialization_server_us\": "
           << virtualStats.initializationServerUs << ",\n"
           << "  \"backend_initialization_bus_us\": "
           << virtualStats.initializationBusUs << ",\n"
           << "  \"backend_initialization_device_us\": "
           << virtualStats.initializationDeviceUs << ",\n"
           << "  \"backend_initialization_feedback_us\": "
           << virtualStats.initializationFeedbackUs << ",\n"
           << "  \"backend_initialization_input_us\": "
           << virtualStats.initializationInputUs << ",\n"
           << "  \"runtime_ms\": " << telemetry.runtimeMilliseconds << ",\n"
           << "  \"forward_latency_us_p50\": " << telemetry.latencyP50Us << ",\n"
           << "  \"forward_latency_us_p95\": " << telemetry.latencyP95Us << ",\n"
           << "  \"forward_latency_us_p99\": " << telemetry.latencyP99Us << ",\n"
           << "  \"forward_latency_samples\": " << telemetry.latencySamples << ",\n"
           << "  \"physical_report_rate_hz\": " << telemetry.physicalReportRateHz << ",\n"
           << "  \"virtual_report_rate_hz\": " << telemetry.virtualReportRateHz << ",\n"
           << "  \"physical_reports\": " << physicalStats.reports << ",\n"
           << "  \"physical_vendor_reports\": " << physicalStats.vendorReports << ",\n"
           << "  \"physical_vendor_states\": " << physicalStats.vendorStates << ",\n"
           << "  \"physical_vendor_parse_failures\": "
           << physicalStats.vendorParseFailures << ",\n"
           << "  \"physical_vendor_read_failures\": "
           << physicalStats.vendorReadFailures << ",\n"
           << "  \"physical_vendor_max_gap_ms\": "
           << physicalStats.vendorMaximumGapMs << ",\n"
           << "  \"physical_vendor_stale_trigger_gaps\": "
           << physicalStats.vendorStaleTriggerGaps << ",\n"
           << "  \"physical_trigger_source_switches\": "
           << physicalStats.triggerSourceSwitches << ",\n"
           << "  \"physical_trigger_max_xinput\": ["
           << static_cast<unsigned>(physicalStats.triggerSources.xinputMaxL2) << ", "
           << static_cast<unsigned>(physicalStats.triggerSources.xinputMaxR2) << "],\n"
           << "  \"physical_trigger_max_mapped_hid\": ["
           << static_cast<unsigned>(physicalStats.triggerSources.mappedMaxL2) << ", "
           << static_cast<unsigned>(physicalStats.triggerSources.mappedMaxR2) << "],\n"
           << "  \"physical_trigger_max_vendor\": ["
           << static_cast<unsigned>(physicalStats.triggerSources.vendorMaxL2) << ", "
           << static_cast<unsigned>(physicalStats.triggerSources.vendorMaxR2) << "],\n"
           << "  \"physical_trigger_fallback_used\": "
           << (physicalStats.triggerSources.fallbackUsed ? "true" : "false") << ",\n"
           << "  \"physical_trigger_fallback_reports\": "
           << physicalStats.triggerSources.fallbackReports << ",\n"
           << "  \"physical_changes_sticks\": " << physicalStats.activity.stickChanges << ",\n"
           << "  \"physical_changes_l2\": " << physicalStats.activity.l2Changes << ",\n"
           << "  \"physical_changes_r2\": " << physicalStats.activity.r2Changes << ",\n"
           << "  \"physical_changes_buttons\": " << physicalStats.activity.buttonChanges << ",\n"
           << "  \"physical_changes_dpad\": " << physicalStats.activity.dpadChanges << ",\n"
           << "  \"physical_changes_imu\": " << physicalStats.activity.imuChanges << ",\n"
           << "  \"physical_l2_oscillations\": " << physicalStats.activity.l2Oscillations << ",\n"
           << "  \"physical_r2_oscillations\": " << physicalStats.activity.r2Oscillations << ",\n"
           << "  \"physical_button_bounces\": " << physicalStats.activity.buttonBounces << ",\n"
           << "  \"physical_trigger_button_bounces\": "
           << physicalStats.activity.triggerButtonBounces << ",\n"
           << "  \"physical_bounced_buttons\": " << physicalStats.activity.bouncedButtons << ",\n"
           << "  \"physical_bounced_dpad\": "
           << static_cast<unsigned>(physicalStats.activity.bouncedDpad) << ",\n"
           << "  \"forwarded_physical_reports\": "
           << telemetry.forwardedPhysicalReports << ",\n"
           << "  \"keepalive_reports\": " << telemetry.keepaliveReports << ",\n"
           << "  \"lost_reports\": " << telemetry.lostReports << ",\n"
           << "  \"coalesced_reports\": " << telemetry.coalescedReports << ",\n"
           << "  \"maximum_simultaneous_triggers\": "
           << static_cast<unsigned>(telemetry.maximumSimultaneousTriggers) << ",\n"
           << "  \"simultaneous_trigger_reports\": "
           << telemetry.simultaneousTriggerReports << ",\n"
           << "  \"virtual_maximum_simultaneous_triggers\": "
           << static_cast<unsigned>(telemetry.virtualMaximumSimultaneousTriggers) << ",\n"
           << "  \"virtual_simultaneous_trigger_reports\": "
           << telemetry.virtualSimultaneousTriggerReports << ",\n"
           << "  \"battery_percent\": "
           << static_cast<unsigned>(telemetry.batteryPercent) << ",\n"
           << "  \"charge_state\": " << static_cast<unsigned>(telemetry.chargeState) << ",\n"
           << "  \"battery_known\": " << (telemetry.batteryKnown ? "true" : "false") << ",\n"
           << "  \"battery_source\": \"" << telemetry.batterySource << "\",\n"
           << "  \"battery_refreshes\": " << telemetry.batteryRefreshes << ",\n"
           << "  \"battery_refresh_failures\": " << telemetry.batteryRefreshFailures << ",\n"
           << "  \"battery_refresh_slow_calls\": " << telemetry.batteryRefreshSlowCalls << ",\n"
           << "  \"battery_refresh_max_call_us\": " << telemetry.batteryRefreshMaxCallMicroseconds << ",\n"
           << "  \"battery_refresh_disabled\": " << (telemetry.batteryRefreshDisabled ? "true" : "false") << ",\n"
           << "  \"cpu_percent_total\": " << telemetry.cpuPercent << ",\n"
           << "  \"working_set_mib\": "
           << static_cast<double>(telemetry.processUsage.workingSetBytes) /
                  (1024.0 * 1024.0) << ",\n"
           << "  \"peak_working_set_mib\": "
           << static_cast<double>(telemetry.processUsage.peakWorkingSetBytes) /
                  (1024.0 * 1024.0) << ",\n"
           << "  \"audio_haptics_received\": " << virtualStats.audioHapticsFrames << ",\n"
           << "  \"dualsense_output_reports\": " << virtualStats.outputReports << ",\n"
           << "  \"dualsense_trigger_reports\": " << virtualStats.triggerReports << ",\n"
           << "  \"dualsense_rumble_reports\": " << virtualStats.rumbleReports << ",\n"
           << "  \"dualsense_malformed_feedback_frames\": "
           << virtualStats.malformedFrames << ",\n"
           << "  \"dualsense_unknown_feedback_frames\": "
           << virtualStats.unknownFrames << ",\n"
           << "  \"audio_haptics_delivered\": " << virtualStats.audioHapticsDelivered << ",\n"
           << "  \"audio_haptics_coalesced\": " << virtualStats.audioHapticsCoalesced;
    if (telemetry.apex6Stats) {
        const auto& stats = *telemetry.apex6Stats;
        const auto audio = telemetry.apex6AudioFormat.value_or(asb::platform::HapticAudioFormat{});
        output << ",\n  \"apex6\": {\n"
               << "    \"audio_format\": \""
               << asb::platform::hapticAudioFormatStatusName(audio.status) << "\",\n"
               << "    \"audio_mix_channels\": " << audio.channels << ",\n"
               << "    \"audio_channel_mask\": " << audio.channelMask << ",\n"
               << "    \"audio_physical_speaker_mask\": " << audio.physicalSpeakerMask << ",\n"
               << "    \"hid_reports\": " << stats.hidReports << ",\n"
               << "    \"trigger_left_updates\": " << stats.triggerLeftUpdates << ",\n"
               << "    \"trigger_right_updates\": " << stats.triggerRightUpdates << ",\n"
               << "    \"trigger_active_updates\": " << stats.triggerActiveUpdates << ",\n"
               << "    \"trigger_stops\": " << stats.triggerStops << ",\n"
               << "    \"trigger_unsupported\": " << stats.triggerUnsupported << ",\n"
               << "    \"trigger_malformed\": " << stats.triggerMalformed << ",\n"
               << "    \"trigger_rejected_stops\": " << stats.triggerRejectedStops << ",\n"
               << "    \"weapon_breaks\": " << stats.weaponBreaks << ",\n"
               << "    \"bow_breaks\": " << stats.bowBreaks << ",\n"
               << "    \"waveform_threshold_policy\": \"native-pcm-preserved\",\n"
               << "    \"pcm_gain_percent\": " << stats.pcmGainPercent << ",\n"
               << "    \"pcm_gain_policy\": \"bounded-companding-opt-in\",\n"
               << "    \"grip_duck_percent\": " << stats.gripDuckPercent << ",\n"
               << "    \"grip_ducked_blocks\": " << stats.gripDuckedBlocks << ",\n"
               << "    \"trigger_ceiling_percent\": " << stats.triggerCeilingPercent << ",\n"
               << "    \"trigger_limited_samples\": " << stats.triggerLimitedSamples << ",\n"
               << "    \"haptic_threshold_percent\": 0,\n"
               << "    \"pcm_output_left_peak\": " << stats.pcmOutputLeftPeak << ",\n"
               << "    \"pcm_output_right_peak\": " << stats.pcmOutputRightPeak << ",\n"
               << "    \"rumble_updates\": " << stats.rumbleUpdates << ",\n"
               << "    \"rumble_active_updates\": " << stats.rumbleActiveUpdates << ",\n"
               << "    \"rumble_ignored_reports\": " << stats.rumbleIgnoredReports << ",\n"
               << "    \"rumble_ignored_last_flags\": "
               << static_cast<unsigned>(stats.lastIgnoredRumbleEnableBits) << ",\n"
               << "    \"grip_rumble_frames\": " << stats.gripRumbleFrames << ",\n"
               << "    \"grip_rumble_masked_frames\": " << stats.gripRumbleMaskedFrames << ",\n"
               << "    \"grip_envelope_frames\": " << stats.gripEnvelopeFrames << ",\n"
               << "    \"audio_envelope_reports\": " << stats.audioEnvelopeReports << ",\n"
               << "    \"waveform_blocks\": " << stats.waveformBlocks << ",\n"
               << "    \"waveform_left_active\": " << stats.waveformLeftActiveBlocks << ",\n"
               << "    \"waveform_right_active\": " << stats.waveformRightActiveBlocks << ",\n"
               << "    \"waveform_active_rendered\": " << stats.waveformActiveRendered << ",\n"
               << "    \"waveform_rendered\": " << stats.waveformBlocksRendered << ",\n"
               << "    \"waveform_stale_drops\": " << stats.waveformStaleDrops << ",\n"
               << "    \"waveform_maximum_age_us\": " << stats.waveformMaximumAgeUs << ",\n"
               << "    \"waveform_left_peak\": " << stats.waveformLeftPeak << ",\n"
               << "    \"waveform_right_peak\": " << stats.waveformRightPeak << ",\n"
               << "    \"waveform_silent_blocks\": " << stats.waveformSilentBlocks << ",\n"
               << "    \"waveform_left_thresholded\": " << stats.waveformLeftThresholded << ",\n"
               << "    \"waveform_right_thresholded\": " << stats.waveformRightThresholded << ",\n"
               << "    \"waveform_active_drops\": " << stats.waveformActiveDrops << ",\n"
               << "    \"waveform_left_active_rms\": " << stats.waveformLeftActiveRms << ",\n"
               << "    \"waveform_right_active_rms\": " << stats.waveformRightActiveRms << ",\n"
               << "    \"raw_audio_measured_blocks\": " << stats.rawAudioMeasuredBlocks << ",\n"
               << "    \"raw_audio_frames\": " << stats.rawAudioFrames << ",\n"
               << "    \"raw_speaker_left_peak\": " << stats.rawAudioPeaks[0] << ",\n"
               << "    \"raw_speaker_right_peak\": " << stats.rawAudioPeaks[1] << ",\n"
               << "    \"raw_haptic_left_peak\": " << stats.rawAudioPeaks[2] << ",\n"
               << "    \"raw_haptic_right_peak\": " << stats.rawAudioPeaks[3] << ",\n"
               << "    \"raw_haptic_left_rms\": " << stats.rawHapticLeftRms << ",\n"
               << "    \"raw_haptic_right_rms\": " << stats.rawHapticRightRms << ",\n"
               << "    \"haptic_frames\": " << stats.framesWritten << ",\n"
               << "    \"haptic_enables\": " << stats.hapticEnables << ",\n"
               << "    \"haptic_disables\": " << stats.hapticDisables << ",\n"
               << "    \"write_failures\": " << stats.writeFailures << ",\n"
               << "    \"last_active_lt\": ";
        writeOptionalTriggerEntry(output, stats.lastActiveLeft);
        output << ",\n    \"last_active_rt\": ";
        writeOptionalTriggerEntry(output, stats.lastActiveRight);
        output << ",\n    \"last_rejected_lt\": ";
        writeOptionalTriggerEntry(output, stats.lastRejectedLeft);
        output << ",\n    \"last_rejected_rt\": ";
        writeOptionalTriggerEntry(output, stats.lastRejectedRight);
        output << ",\n    \"trigger_trace_overwritten\": " << stats.triggerTraceOverwritten
               << ",\n    \"trigger_trace\": [";
        for (std::size_t index = 0; index < stats.triggerTraceCount; ++index) {
            if (index != 0) output << ',';
            writeTriggerEntry(output, stats.triggerTrace[index]);
        }
        output << "]\n  }";
    }
    output << "\n}\n";
}

bool writeBridgeTelemetryFile(
    const std::filesystem::path& path,
    const BridgeTelemetry& telemetry,
    std::string& error) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        error = "Could not create telemetry JSON file: " + path.string();
        return false;
    }
    writeBridgeTelemetry(output, telemetry);
    if (!output) {
        error = "Could not write telemetry JSON file: " + path.string();
        return false;
    }
    error.clear();
    return true;
}

} // namespace asb::cli
