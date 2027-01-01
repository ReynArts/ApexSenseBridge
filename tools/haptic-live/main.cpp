#include "../common/Apex6ToolDevice.h"

#include <timeapi.h>

#include "dualsense/Apex6AudioHapticPipeline.h"
#include "dualsense/Apex6HapticBridge.h"
#include "dualsense/Apex6RecognizedHaptics.h"
#include "platform/ProcessAudioCapture.h"

#ifdef ASB_LIVE_VOICE_GATE
#include "voice_gate.h"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace apex6 = asb::flydigi::apex6;
using asb::dualsense::Apex6RecognizedHaptics;
using asb::dualsense::DualSenseFeedback;
using asb::platform::ProcessAudioCapture;

using asb::tools::gStop;

class SimulatedApex6 final : public asb::platform::HidTransport {
public:
    SimulatedApex6() {
        info_.vendorId = apex6::kVendorId;
        info_.productId = apex6::kProductId;
        info_.usagePage = apex6::kUsagePage;
        info_.inputReportLength = 33;
        info_.outputReportLength = 33;
    }

    bool isOpen() const noexcept override { return true; }
    const asb::HidDeviceInfo& info() const noexcept override { return info_; }

    bool writeOutputReport(std::span<const std::uint8_t> report, std::string&) override {
        std::lock_guard lock(mutex_);
        if (report.size() == 33 && report[3] == apex6::kCmdGetInfo) {
            std::array<std::uint8_t, 33> reply{};
            reply[1] = apex6::kMagic0;
            reply[2] = apex6::kMagic1;
            reply[3] = apex6::kCmdGetInfo;
            reply[4] = 1;
            reply[6] = apex6::kDeviceType;
            reply[30] = 0x9F;
            reply[32] = apex6::checksum(std::span<const std::uint8_t>(reply).subspan(1));
            replies_.push_back(reply);
        }
        return true;
    }

    asb::platform::HidReadStatus readInputReport(
        std::span<std::uint8_t> report, std::chrono::milliseconds, std::size_t& bytesRead,
        std::string&) override {
        std::lock_guard lock(mutex_);
        bytesRead = 0;
        if (replies_.empty() || report.size() < replies_.front().size()) {
            return asb::platform::HidReadStatus::Timeout;
        }
        std::copy(replies_.front().begin(), replies_.front().end(), report.begin());
        bytesRead = replies_.front().size();
        replies_.pop_front();
        return asb::platform::HidReadStatus::Data;
    }

private:
    asb::HidDeviceInfo info_{};
    std::mutex mutex_;
    std::deque<std::array<std::uint8_t, 33>> replies_;
};

struct Options {
    std::uint32_t processId = 0;
    std::string processName;
    double seconds = 0.0;
    bool pad = false;
    unsigned scalePercent = 100;
    std::string dumpPath;
    std::string wavPath;
    std::string inputPath;
    std::string voiceGatePath;
    std::string modelPath;
    asb::dualsense::Apex6EventGateConfig gate{.rhythmStrength = 0.0};
    double voiceStrength = 1.0;
    asb::dualsense::Apex6AudioHapticConfig haptics{};
};

#ifdef ASB_LIVE_VOICE_GATE
class VoiceFilter {
public:
    ~VoiceFilter() {
        for (auto* gate : gates_) {
            if (gate) destroy_(gate);
        }
    }

    bool open(const std::string& path, double strength, std::string& error) {
        module_ = LoadLibraryA(path.c_str());
        if (!module_) {
            error = "cannot load " + path;
            return false;
        }
        const auto defaults = symbol<VgConfig (*)(std::uint32_t)>("vg_default_config");
        const auto create = symbol<VoiceGate* (*)(const VgConfig*)>("vg_create");
        const auto highBand = symbol<void (*)(VoiceGate*, float)>("vg_set_high_band");
        const auto latency = symbol<std::uint32_t (*)(const VoiceGate*)>("vg_latency_samples");
        destroy_ = symbol<void (*)(VoiceGate*)>("vg_destroy");
        process_ = symbol<int (*)(VoiceGate*, const float*, float*, std::size_t)>("vg_process");
        gate_ = symbol<float (*)(const VoiceGate*)>("vg_gate");
        if (!defaults || !create || !highBand || !latency || !destroy_ || !process_ || !gate_) {
            error = "the voice filter library misses functions (0.2 or later is required)";
            return false;
        }
        auto config = defaults(ProcessAudioCapture::kSampleRate);
        config.mode = VG_MODE_SEPARATE;
        config.strength = static_cast<float>(strength);
        for (auto*& gate : gates_) {
            gate = create(&config);
            if (!gate) {
                error = "the voice filter could not start";
                return false;
            }
            highBand(gate, 1.0F);
        }
        latencySamples_ = latency(gates_[0]);
        return true;
    }

    bool process(std::vector<float>& interleaved) {
        const std::size_t frames = interleaved.size() / 2;
        channel_.resize(frames);
        for (std::size_t side = 0; side < gates_.size(); ++side) {
            for (std::size_t frame = 0; frame < frames; ++frame) channel_[frame] = interleaved[frame * 2 + side];
            if (process_(gates_[side], channel_.data(), channel_.data(), frames) != 0) return false;
            for (std::size_t frame = 0; frame < frames; ++frame) interleaved[frame * 2 + side] = channel_[frame];
        }
        if (gate_(gates_[0]) > 0.5F || gate_(gates_[1]) > 0.5F) openFrames_ += frames;
        totalFrames_ += frames;
        return true;
    }

    [[nodiscard]] double latencyMs() const {
        return 1000.0 * latencySamples_ / ProcessAudioCapture::kSampleRate;
    }
    [[nodiscard]] double openPercent() const {
        const auto total = totalFrames_.load();
        return total == 0 ? 0.0 : 100.0 * static_cast<double>(openFrames_.load()) / static_cast<double>(total);
    }

private:
    template <typename Function>
    Function symbol(const char* name) const {
        return reinterpret_cast<Function>(GetProcAddress(module_, name));
    }

    HMODULE module_ = nullptr;
    std::array<VoiceGate*, 2> gates_{};
    void (*destroy_)(VoiceGate*) = nullptr;
    int (*process_)(VoiceGate*, const float*, float*, std::size_t) = nullptr;
    float (*gate_)(const VoiceGate*) = nullptr;
    std::uint32_t latencySamples_ = 0;
    std::vector<float> channel_;
    std::atomic_uint64_t openFrames_{0};
    std::atomic_uint64_t totalFrames_{0};
};
#endif

void putU16(std::ofstream& stream, std::uint16_t value) {
    stream.put(static_cast<char>(value & 0xFF)).put(static_cast<char>(value >> 8));
}

void putU32(std::ofstream& stream, std::uint32_t value) {
    putU16(stream, static_cast<std::uint16_t>(value & 0xFFFF));
    putU16(stream, static_cast<std::uint16_t>(value >> 16));
}

bool writeWav(const std::string& path, const std::vector<float>& interleaved) {
    std::ofstream stream(path, std::ios::binary);
    const auto bytes = static_cast<std::uint32_t>(interleaved.size() * 2);
    stream.write("RIFF", 4);
    putU32(stream, 36 + bytes);
    stream.write("WAVEfmt ", 8);
    putU32(stream, 16);
    putU16(stream, 1);
    putU16(stream, 2);
    putU32(stream, ProcessAudioCapture::kSampleRate);
    putU32(stream, ProcessAudioCapture::kSampleRate * 4);
    putU16(stream, 4);
    putU16(stream, 16);
    stream.write("data", 4);
    putU32(stream, bytes);
    for (const float value : interleaved) {
        const auto sample = static_cast<std::int16_t>(std::clamp(value, -1.0F, 1.0F) * 32767.0F);
        putU16(stream, static_cast<std::uint16_t>(sample));
    }
    return static_cast<bool>(stream);
}

void appendDump(std::vector<std::int8_t>& dump, const DualSenseFeedback& feedback) {
    if (feedback.kind != asb::dualsense::FeedbackKind::AudioHapticWaveform) return;
    for (std::size_t index = 0; index < feedback.leftHapticSamples.size(); ++index) {
        dump.push_back(static_cast<std::int8_t>(feedback.leftHapticSamples[index] * 127 / 32767));
        dump.push_back(static_cast<std::int8_t>(feedback.rightHapticSamples[index] * 127 / 32767));
    }
}

bool writeDump(const std::string& path, const std::vector<std::int8_t>& dump) {
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(dump.data()), static_cast<std::streamsize>(dump.size()));
    if (!stream) std::fprintf(stderr, "cannot write %s\n", path.c_str());
    return static_cast<bool>(stream);
}

void printHaptics(const asb::dualsense::Apex6AudioHapticStats& haptics) {
    const double blocks = static_cast<double>((std::max)(haptics.blocks, std::uint64_t{1}));
    std::printf("haptics: %llu blocks (%llu silent, vibrating %.0f%% of the time), rms %.1f, peak %.1f, "
                "gain %.2f (%.2f to %.2f), %llu limited samples\n",
                static_cast<unsigned long long>(haptics.blocks),
                static_cast<unsigned long long>(haptics.silentBlocks),
                100.0 * static_cast<double>(haptics.feltBlocks) / blocks, haptics.outputRms, haptics.outputPeak,
                haptics.gain, haptics.minimumGain, haptics.maximumGain,
                static_cast<unsigned long long>(haptics.limitedSamples));
}

bool readRecording(const std::string& path, std::vector<float>& interleaved) {
    std::ifstream stream(path, std::ios::binary);
    std::array<char, 44> header{};
    if (!stream.read(header.data(), header.size())) return false;
    const auto word = [&](std::size_t at) {
        return static_cast<unsigned>(static_cast<unsigned char>(header[at])) |
               static_cast<unsigned>(static_cast<unsigned char>(header[at + 1])) << 8;
    };
    if (std::string(header.data() + 8, 8) != "WAVEfmt " || std::string(header.data() + 36, 4) != "data" ||
        word(20) != 1 || word(22) != 2 || word(34) != 16 ||
        (word(24) | word(26) << 16) != ProcessAudioCapture::kSampleRate) {
        return false;
    }
    std::array<char, 2> bytes{};
    while (stream.read(bytes.data(), bytes.size())) {
        const auto raw = static_cast<std::uint16_t>(static_cast<unsigned char>(bytes[0]) |
                                                    static_cast<unsigned char>(bytes[1]) << 8);
        interleaved.push_back(static_cast<float>(static_cast<std::int16_t>(raw)) / 32767.0F);
    }
    interleaved.resize(interleaved.size() / 2 * 2);
    return !interleaved.empty();
}

void usage() {
    std::puts(
        "usage: ApexSenseBridgeHapticLive (--process <game.exe> | --pid <id>) [options]\n"
        "  The process must be the game itself, not its launcher: the capture ends with it.\n"
        "  --pad                 play on the grips of the APEX 6 Pro (default: simulated pad)\n"
        "  --seconds <n>         stop after n seconds (default: Ctrl+C or the end of the game)\n"
        "  --scale <percent>     vibration strength, 0 to 100\n"
        "  --gain <linear>       starting makeup gain (2)\n"
        "  --max-gain <linear>   highest makeup gain (8)\n"
        "  --level <n>           output level the makeup gain aims for (0.2)\n"
        "  --fixed-gain          keep the starting gain\n"
        "  --focus <n>           keep only what rises above n times the background, 0 = off (0)\n"
        "  --release-focus <n>   an event ends below n times the background (1.5)\n"
        "  --input <in.wav>      translate a recording instead of a process (no pad)\n"
        "  --model <file>        keep only shots, explosions and impacts (sound recognition)\n"
        "  --model-delay <ms>    wait before vibrating, up to the delay of the headphones (180)\n"
        "  --model-floor <n>     share of a refused sound that still plays (0)\n"
        "  --model-low <n>       score under which a sound is muted (0.1)\n"
        "  --model-high <n>      score above which a sound plays in full (0.5)\n"
        "  --hooves <percent>    strength of the hoofbeats, with a model that knows them (0 = off)\n"
        "  --hooves-score <n>    score above which a hoofbeat is played (0.5)\n"
        "  --effects <percent>   strength of the blades, blows, arrows, steps and engines (100)\n"
        "  --steps <percent>     strength of the footsteps alone\n"
        "  --far-hand-level <n>  strength of the hand far from the sound, in percent (25)\n"
        "  --voice-gate <dll>    remove voices first (voice_gate 0.2 or later)\n"
        "  --voice-strength <n>  voice removal strength (1.0)\n"
        "  --dump <out.i8>       write the interleaved 1 kHz stream for the bench and haptic-play\n"
        "  --record <out.wav>    write the captured audio (up to 10 minutes)");
}

bool number(const char* text, double minimum, double maximum, double& value) {
    char* end = nullptr;
    const double parsed = std::strtod(text, &end);
    if (end == text || *end != '\0' || !(parsed >= minimum && parsed <= maximum)) return false;
    value = parsed;
    return true;
}

bool parse(int argc, char** argv, Options& options) {
    double value = 0.0;
    for (int index = 1; index < argc; ++index) {
        const std::string argument = argv[index];
        const bool hasValue = index + 1 < argc;
        if (argument == "--pad") options.pad = true;
        else if (argument == "--fixed-gain") options.haptics.makeup.enabled = false;
        else if (!hasValue) return false;
        else if (argument == "--process") options.processName = argv[++index];
        else if (argument == "--pid") {
            if (!number(argv[++index], 1.0, 4294967295.0, value)) return false;
            options.processId = static_cast<std::uint32_t>(value);
        } else if (argument == "--seconds") {
            if (!number(argv[++index], 0.1, 86400.0, options.seconds)) return false;
        } else if (argument == "--scale") {
            if (!number(argv[++index], 0.0, 100.0, value)) return false;
            options.scalePercent = static_cast<unsigned>(value);
        } else if (argument == "--gain") {
            if (!number(argv[++index], 0.1, 50.0, options.haptics.makeup.initialGain)) return false;
        } else if (argument == "--level") {
            if (!number(argv[++index], 0.01, 2.0, options.haptics.makeup.targetRms)) return false;
        } else if (argument == "--max-gain") {
            if (!number(argv[++index], 0.1, 50.0, options.haptics.makeup.maximumGain)) return false;
        }
        else if (argument == "--focus") {
            if (!number(argv[++index], 0.0, 10.0, options.haptics.translator.eventFocus)) return false;
        } else if (argument == "--release-focus") {
            if (!number(argv[++index], 0.0, 10.0, options.haptics.translator.eventReleaseFocus)) return false;
        } else if (argument == "--input") options.inputPath = argv[++index];
        else if (argument == "--voice-gate") options.voiceGatePath = argv[++index];
        else if (argument == "--voice-strength") {
            if (!number(argv[++index], 0.0, 4.0, options.voiceStrength)) return false;
        }
        else if (argument == "--model") options.modelPath = argv[++index];
        else if (argument == "--model-delay") {
            if (!number(argv[++index], 0.0, 1000.0, options.gate.delayMs)) return false;
        } else if (argument == "--model-floor") {
            if (!number(argv[++index], 0.0, 1.0, options.gate.floor)) return false;
        } else if (argument == "--model-low") {
            if (!number(argv[++index], 0.0, 1.0, options.gate.lowScore)) return false;
        } else if (argument == "--model-high") {
            if (!number(argv[++index], 0.0, 1.0, options.gate.highScore)) return false;
        }
        else if (argument == "--hooves") {
            if (!number(argv[++index], 0.0, 100.0, value)) return false;
            options.gate.rhythmStrength = value / 100.0;
        }
        else if (argument == "--effects") {
            if (!number(argv[++index], 0.0, 200.0, value)) return false;
            options.gate.effectStrength = value / 100.0;
        }
        else if (argument == "--steps") {
            if (!number(argv[++index], 0.0, 200.0, value)) return false;
            options.gate.effects.strength[static_cast<std::size_t>(asb::dualsense::Apex6Effect::Step)] =
                value / 100.0;
        }
        else if (argument == "--far-hand-level") {
            if (!number(argv[++index], 0.0, 100.0, value)) return false;
            options.gate.farHandLevel = value / 100.0;
        }
        else if (argument == "--hooves-score") {
            if (!number(argv[++index], 0.01, 1.0, options.gate.rhythmScore)) return false;
        }
        else if (argument == "--dump") options.dumpPath = argv[++index];
        else if (argument == "--record") options.wavPath = argv[++index];
        else return false;
    }
    if (options.gate.lowScore >= options.gate.highScore) return false;
    if (!options.modelPath.empty() && !options.voiceGatePath.empty()) return false;
    auto& makeup = options.haptics.makeup;
    if (makeup.enabled && makeup.initialGain > makeup.maximumGain) return false;
    makeup.minimumGain = (std::min)(makeup.minimumGain, makeup.initialGain);
    if (!options.inputPath.empty()) {
        return options.processId == 0 && options.processName.empty() && !options.pad && options.wavPath.empty();
    }
    return (options.processId != 0) != !options.processName.empty();
}

class TimerResolution {
public:
    TimerResolution() { timeBeginPeriod(1); }
    ~TimerResolution() { timeEndPeriod(1); }
    TimerResolution(const TimerResolution&) = delete;
    TimerResolution& operator=(const TimerResolution&) = delete;
};

int run(Options options) {
    std::string error;
    if (options.processId == 0 && options.inputPath.empty()) {
        const auto matches = asb::tools::processesNamed(
            std::wstring(options.processName.begin(), options.processName.end()));
        if (matches.empty()) {
            std::fprintf(stderr, "%s is not running\n", options.processName.c_str());
            return 3;
        }
        if (matches.size() > 1) {
            std::fprintf(stderr, "%s runs %zu times, choose one with --pid:", options.processName.c_str(),
                         matches.size());
            for (const auto id : matches) std::fprintf(stderr, " %u", id);
            std::fputc('\n', stderr);
            return 3;
        }
        options.processId = matches.front();
    }

    asb::dualsense::Apex6RecognizedHapticsConfig config;
    config.haptics = options.haptics;
    config.gate = options.gate;
    Apex6RecognizedHaptics pipeline(config);
    if (!options.modelPath.empty()) {
        if (!pipeline.load(options.modelPath, error)) {
            std::fprintf(stderr, "%s\n", error.c_str());
            return 3;
        }
        std::printf("sound recognition: %.0f ms of delay, hooves %s\n", pipeline.gate().delayMs(),
                    pipeline.rhythmic() && options.gate.rhythmStrength > 0.0 ? "on" : "off");
    }
    const auto printRecognition = [&] {
        if (!pipeline.recognizes()) return;
        std::printf("sound recognition: open %.1f%% of the active time", pipeline.gate().openPercent());
        if (pipeline.rhythmic()) std::printf(", %.1f hoofbeats per second", pipeline.gate().beatsPerSecond());
        if (pipeline.expressive()) {
            using asb::dualsense::Apex6Effect;
            const auto played = [&](Apex6Effect effect) {
                return static_cast<unsigned long long>(pipeline.gate().voices().played(effect));
            };
            std::printf(", %llu blade clashes, %llu strikes, %llu swings, %llu bow shots, %llu steps",
                        played(Apex6Effect::Clash), played(Apex6Effect::Strike), played(Apex6Effect::Swing),
                        played(Apex6Effect::Shot), played(Apex6Effect::Step));
        }
        std::printf("\n");
    };

#ifdef ASB_LIVE_VOICE_GATE
    std::unique_ptr<VoiceFilter> voice;
    if (!options.voiceGatePath.empty()) {
        voice = std::make_unique<VoiceFilter>();
        if (!voice->open(options.voiceGatePath, options.voiceStrength, error)) {
            std::fprintf(stderr, "%s\n", error.c_str());
            return 3;
        }
        std::printf("voice filter: %.1f ms of delay\n", voice->latencyMs());
    }
#else
    if (!options.voiceGatePath.empty()) {
        std::fprintf(stderr, "built without ASB_VOICE_GATE_DIR: no voice filter\n");
        return 3;
    }
#endif

    if (!options.inputPath.empty()) {
        std::vector<float> input;
        if (!readRecording(options.inputPath, input)) {
            std::fprintf(stderr, "%s is not a recording of this tool (48 kHz stereo PCM16)\n", options.inputPath.c_str());
            return 3;
        }
        std::vector<std::int8_t> dump;
        std::vector<float> packet;
        constexpr std::size_t kPacket = std::size_t{ProcessAudioCapture::kSampleRate} / 100 * 2;
        for (std::size_t position = 0; position < input.size(); position += kPacket) {
            packet.assign(input.begin() + static_cast<std::ptrdiff_t>(position),
                          input.begin() + static_cast<std::ptrdiff_t>((std::min)(position + kPacket, input.size())));
#ifdef ASB_LIVE_VOICE_GATE
            if (voice && !voice->process(packet)) {
                std::fprintf(stderr, "the voice filter failed\n");
                return 1;
            }
#endif
            pipeline.process(packet.data(), packet.size() / 2,
                             [&](const DualSenseFeedback& feedback) { appendDump(dump, feedback); });
        }
        printHaptics(pipeline.stats());
        printRecognition();
#ifdef ASB_LIVE_VOICE_GATE
        if (voice) std::printf("voice filter: open %.1f%% of the time\n", voice->openPercent());
#endif
        return options.dumpPath.empty() || writeDump(options.dumpPath, dump) ? 0 : 1;
    }

    asb::tools::HardwareLock lock;
    std::unique_ptr<asb::flydigi::Apex5Device> device;
    if (options.pad) {
        const auto writer = asb::tools::runningPadWriter();
        if (!writer.empty()) {
            std::fprintf(stderr, "refusing to run: %ls is running and would also write to the pad\n", writer.c_str());
            return 3;
        }
        if (!lock.acquire(error)) {
            std::fprintf(stderr, "%s\n", error.c_str());
            return 3;
        }
        device = asb::tools::openApex6(error);
    } else {
        device = std::make_unique<asb::flydigi::Apex5Device>(asb::flydigi::TransportPtr(new SimulatedApex6()));
        if (!device->verifyIdentity(error)) device.reset();
    }
    if (!device) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 3;
    }
    std::printf("output: %s\n", options.pad ? device->identity()->describe().c_str() : "simulated pad");

    asb::dualsense::Apex6HapticBridge bridge(*device, {}, true, 100, options.scalePercent);
    if (!bridge.start(error)) {
        std::fprintf(stderr, "motor enable failed: %s\n", error.c_str());
        return 3;
    }

    constexpr std::size_t kRecordLimit = std::size_t{ProcessAudioCapture::kSampleRate} * 600 * 2;
    std::mutex mutex;
    std::vector<std::int8_t> dump;
    std::vector<float> recorded;
    std::vector<float> filtered;
    bool voiceFailed = false;
    const auto play = [&](const DualSenseFeedback& feedback) {
        bridge.handle(feedback);
        if (!options.dumpPath.empty()) appendDump(dump, feedback);
    };

    if (!options.wavPath.empty()) recorded.reserve(kRecordLimit + ProcessAudioCapture::kSampleRate * 2);
    ProcessAudioCapture capture;
    const auto startedAt = std::chrono::steady_clock::now();
    const bool started = capture.start(options.processId, [&](const float* samples, std::size_t frames) {
        std::lock_guard guard(mutex);
        if (!options.wavPath.empty() && recorded.size() < kRecordLimit) {
            recorded.insert(recorded.end(), samples, samples + frames * 2);
        }
#ifdef ASB_LIVE_VOICE_GATE
        if (voice && !voiceFailed) {
            filtered.assign(samples, samples + frames * 2);
            voiceFailed = !voice->process(filtered);
            if (!voiceFailed) samples = filtered.data();
        }
#endif
        pipeline.process(samples, frames, play);
    }, error);
    if (!started) {
        std::fprintf(stderr, "%s\n", error.c_str());
        std::string ignored;
        (void)bridge.stop(ignored);
        return 3;
    }
    std::printf("capturing process %u\n", options.processId);
    if (!capture.monitorsExit()) {
        std::puts("the end of this process cannot be watched: stop with Ctrl+C or --seconds");
    }

    auto nextReport = startedAt + std::chrono::seconds(1);
    while (!gStop.load() && capture.running() && !bridge.failed()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        const auto now = std::chrono::steady_clock::now();
        const double elapsed = std::chrono::duration<double>(now - startedAt).count();
        if (options.seconds > 0.0 && elapsed >= options.seconds) break;
        if (now < nextReport) continue;
        nextReport += std::chrono::seconds(1);
        asb::dualsense::Apex6AudioHapticStats haptics;
        {
            std::lock_guard guard(mutex);
            haptics = pipeline.stats();
        }
        std::printf("%5.0f s  gain %.2f  rms %.1f  peak %.0f  blocks %llu\n", elapsed, haptics.gain,
                    haptics.outputRms, haptics.outputPeak, static_cast<unsigned long long>(haptics.blocks));
        std::fflush(stdout);
    }
    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - startedAt).count();
    capture.stop();
    std::string stopError;
    const bool stopped = bridge.stop(stopError);
    lock.release();

    const auto audio = capture.stats();
    const auto haptics = pipeline.stats();
    const auto motor = bridge.stats();
    const auto rendered = (std::max)(motor.waveformBlocksRendered, std::uint64_t{1});
    std::printf("audio: %.2f s captured in %.2f s, %llu packets of up to %llu frames, %llu silent frames, "
                "%llu discontinuities, slowest packet %.2f ms\n",
                static_cast<double>(audio.frames) / ProcessAudioCapture::kSampleRate, elapsed,
                static_cast<unsigned long long>(audio.packets),
                static_cast<unsigned long long>(audio.maximumPacketFrames),
                static_cast<unsigned long long>(audio.silentFrames),
                static_cast<unsigned long long>(audio.discontinuities),
                static_cast<double>(audio.maximumHandlerUs) / 1000.0);
    printHaptics(haptics);
    printRecognition();
    std::printf("bridge: %llu blocks played, %llu overflow, %llu stale, %llu underruns, "
                "queue wait %.1f ms mean %.1f ms max, %llu write failures\n",
                static_cast<unsigned long long>(motor.waveformBlocksRendered),
                static_cast<unsigned long long>(motor.waveformOverflowDrops),
                static_cast<unsigned long long>(motor.waveformStaleDrops),
                static_cast<unsigned long long>(motor.waveformUnderruns),
                static_cast<double>(motor.waveformTotalAgeUs) / static_cast<double>(rendered) / 1000.0,
                static_cast<double>(motor.waveformMaximumAgeUs) / 1000.0,
                static_cast<unsigned long long>(motor.writeFailures));
#ifdef ASB_LIVE_VOICE_GATE
    if (voice) std::printf("voice filter: open %.1f%% of the time\n", voice->openPercent());
#endif
    int status = 0;
    if (voiceFailed) {
        std::fprintf(stderr, "the voice filter failed: the rest was played without it\n");
        status = 1;
    }
    if (!capture.error().empty()) {
        std::fprintf(stderr, "%s\n", capture.error().c_str());
        status = 1;
    }
    if (bridge.failed() || !stopped) {
        std::fprintf(stderr, "pad error: %s %s\n", bridge.error().c_str(), stopError.c_str());
        status = 1;
    }
    if (capture.processExited()) std::puts("the process ended");
    if (!options.dumpPath.empty() && !writeDump(options.dumpPath, dump)) status = 1;
    if (!options.wavPath.empty() && !writeWav(options.wavPath, recorded)) {
        std::fprintf(stderr, "cannot write %s\n", options.wavPath.c_str());
        status = 1;
    }
    return status;
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parse(argc, argv, options)) {
        usage();
        return 2;
    }
    const asb::tools::ConsoleStop consoleStop;
    const TimerResolution resolution;
    return run(std::move(options));
}
