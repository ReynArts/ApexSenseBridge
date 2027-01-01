#include "platform/ProcessAudioCapture.h"

#include "platform/AudioFloodDetector.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <future>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace asb::platform {
namespace {

using Microsoft::WRL::ComPtr;

constexpr DWORD kActivationTimeoutMs = 5000;
constexpr DWORD kWaitTimeoutMs = 200;
constexpr REFERENCE_TIME kBufferDuration = 200000;
constexpr WORD kChannels = 2;

std::string describe(const char* operation, HRESULT result) {
    char text[160];
    std::snprintf(text, sizeof(text), "%s failed (0x%08lX)", operation,
                  static_cast<unsigned long>(result));
    return text;
}

class UniqueHandle {
public:
    UniqueHandle() = default;
    explicit UniqueHandle(HANDLE value) : value_(value) {}
    ~UniqueHandle() { reset(); }
    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;

    void reset(HANDLE value = nullptr) noexcept {
        if (value_) CloseHandle(value_);
        value_ = value;
    }
    [[nodiscard]] HANDLE get() const noexcept { return value_; }
    explicit operator bool() const noexcept { return value_ != nullptr; }

private:
    HANDLE value_ = nullptr;
};

class ActivationHandler final
    : public Microsoft::WRL::RuntimeClass<
          Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
          Microsoft::WRL::FtmBase, IActivateAudioInterfaceCompletionHandler> {
public:
    explicit ActivationHandler(std::uint32_t processId)
        : done_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {
        parameters_.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
        parameters_.ProcessLoopbackParams.TargetProcessId = processId;
        parameters_.ProcessLoopbackParams.ProcessLoopbackMode =
            PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
        activation_.vt = VT_BLOB;
        activation_.blob.cbSize = sizeof(parameters_);
        activation_.blob.pBlobData = reinterpret_cast<BYTE*>(&parameters_);
    }

    [[nodiscard]] PROPVARIANT* activation() noexcept { return &activation_; }

    STDMETHOD(ActivateCompleted)(IActivateAudioInterfaceAsyncOperation* operation) override {
        HRESULT activation = E_UNEXPECTED;
        ComPtr<IUnknown> unknown;
        const HRESULT result = operation->GetActivateResult(&activation, &unknown);
        result_ = FAILED(result) ? result : activation;
        if (SUCCEEDED(result_)) result_ = unknown.As(&client_);
        SetEvent(done_.get());
        return S_OK;
    }

    [[nodiscard]] HRESULT wait(ComPtr<IAudioClient>& client) {
        if (!done_) return E_OUTOFMEMORY;
        if (WaitForSingleObject(done_.get(), kActivationTimeoutMs) != WAIT_OBJECT_0) {
            return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        }
        client = client_;
        return result_;
    }

private:
    AUDIOCLIENT_ACTIVATION_PARAMS parameters_{};
    PROPVARIANT activation_{};
    UniqueHandle done_;
    HRESULT result_ = E_PENDING;
    ComPtr<IAudioClient> client_;
};

void updateMaximum(std::atomic_uint64_t& target, std::uint64_t value) noexcept {
    auto current = target.load(std::memory_order_relaxed);
    while (current < value &&
           !target.compare_exchange_weak(current, value, std::memory_order_relaxed)) {
    }
}

} // namespace

struct ProcessAudioCapture::Impl {
    Handler handler;
    UniqueHandle stopEvent;
    UniqueHandle dataEvent;
    UniqueHandle process;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    std::vector<float> silence;
    std::thread worker;
    std::atomic_bool running{false};
    std::atomic_bool exited{false};
    AudioFloodDetector flood{kSampleRate};
    mutable std::mutex errorMutex;
    std::string error;
    std::atomic_uint64_t packets{0};
    std::atomic_uint64_t frames{0};
    std::atomic_uint64_t silentFrames{0};
    std::atomic_uint64_t discontinuities{0};
    std::atomic_uint64_t timestampErrors{0};
    std::atomic_uint64_t maximumPacketFrames{0};
    std::atomic_uint64_t maximumHandlerUs{0};

    void recordError(std::string message) {
        std::lock_guard lock(errorMutex);
        if (error.empty()) error = std::move(message);
    }

    [[nodiscard]] HRESULT open(std::uint32_t processId, const char*& operation) {
        operation = "process loopback activation";
        const auto completion = Microsoft::WRL::Make<ActivationHandler>(processId);
        if (!completion) return E_OUTOFMEMORY;
        ComPtr<IActivateAudioInterfaceAsyncOperation> pending;
        HRESULT result = ActivateAudioInterfaceAsync(
            VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), completion->activation(),
            completion.Get(), &pending);
        if (FAILED(result)) return result;
        result = completion->wait(client);
        if (FAILED(result)) return result;

        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        format.nChannels = kChannels;
        format.nSamplesPerSec = kSampleRate;
        format.wBitsPerSample = 32;
        format.nBlockAlign = kChannels * sizeof(float);
        format.nAvgBytesPerSec = kSampleRate * format.nBlockAlign;
        operation = "process loopback initialization";
        result = client->Initialize(
            AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
            kBufferDuration, 0, &format, nullptr);
        if (FAILED(result)) return result;
        operation = "process loopback capture service";
        result = client->GetService(IID_PPV_ARGS(&capture));
        if (FAILED(result)) return result;
        operation = "process loopback event";
        result = client->SetEventHandle(dataEvent.get());
        if (FAILED(result)) return result;
        operation = "process loopback start";
        return client->Start();
    }

    [[nodiscard]] bool ending() const noexcept {
        if (WaitForSingleObject(stopEvent.get(), 0) == WAIT_OBJECT_0) return true;
        return process && WaitForSingleObject(process.get(), 0) == WAIT_OBJECT_0;
    }

    void soundEnded(std::uint32_t processId) {
        UniqueHandle found(OpenProcess(SYNCHRONIZE, FALSE, processId));
        if (!found && GetLastError() == ERROR_INVALID_PARAMETER) exited.store(true);
        else recordError("the game stopped sending its sound");
    }

    [[nodiscard]] HRESULT drain(bool& flooded) {
        UINT32 available = 0;
        HRESULT result = capture->GetNextPacketSize(&available);
        while (SUCCEEDED(result) && available != 0) {
            BYTE* data = nullptr;
            UINT32 count = 0;
            DWORD flags = 0;
            result = capture->GetBuffer(&data, &count, &flags, nullptr, nullptr);
            if (FAILED(result) || result == AUDCLNT_S_BUFFER_EMPTY) break;
            const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
            packets.fetch_add(1, std::memory_order_relaxed);
            frames.fetch_add(count, std::memory_order_relaxed);
            if (silent) silentFrames.fetch_add(count, std::memory_order_relaxed);
            if ((flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) != 0) {
                discontinuities.fetch_add(1, std::memory_order_relaxed);
            }
            if ((flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) != 0) {
                timestampErrors.fetch_add(1, std::memory_order_relaxed);
            }
            updateMaximum(maximumPacketFrames, count);
            const auto startedAt = std::chrono::steady_clock::now();
            bool handled = true;
            try {
                if (count != 0 && silent) {
                    silence.assign(static_cast<std::size_t>(count) * kChannels, 0.0F);
                    handler(silence.data(), count);
                } else if (count != 0) {
                    handler(reinterpret_cast<const float*>(data), count);
                }
            } catch (...) {
                handled = false;
            }
            updateMaximum(maximumHandlerUs, static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - startedAt).count()));
            result = capture->ReleaseBuffer(count);
            if (!handled) return E_FAIL;
            flooded = flood.observe(count, std::chrono::steady_clock::now());
            if (flooded || ending()) return result;
            if (SUCCEEDED(result)) result = capture->GetNextPacketSize(&available);
        }
        return result;
    }

    void run(std::uint32_t processId, std::promise<std::string> ready) {
        const HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const char* operation = "process loopback";
        const HRESULT opened = open(processId, operation);
        if (FAILED(opened)) {
            capture.Reset();
            client.Reset();
            if (SUCCEEDED(apartment)) CoUninitialize();
            ready.set_value(describe(operation, opened));
            return;
        }
        running.store(true);
        ready.set_value({});

        DWORD taskIndex = 0;
        const HANDLE scheduling = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
        const HANDLE handles[] = {stopEvent.get(), dataEvent.get(), process.get()};
        const DWORD handleCount = process ? 3 : 2;
        for (;;) {
            const DWORD wait = WaitForMultipleObjects(handleCount, handles, FALSE, kWaitTimeoutMs);
            if (wait == WAIT_OBJECT_0) break;
            if (wait == WAIT_OBJECT_0 + 2) {
                exited.store(true);
                break;
            }
            if (wait == WAIT_FAILED) {
                recordError(describe("waiting for process audio",
                                     HRESULT_FROM_WIN32(GetLastError())));
                break;
            }
            bool flooded = false;
            const HRESULT result = drain(flooded);
            if (FAILED(result)) {
                recordError(describe("reading process audio", result));
                break;
            }
            if (flooded) {
                soundEnded(processId);
                break;
            }
        }
        (void)client->Stop();
        if (scheduling) AvRevertMmThreadCharacteristics(scheduling);
        capture.Reset();
        client.Reset();
        running.store(false);
        if (SUCCEEDED(apartment)) CoUninitialize();
    }
};

ProcessAudioCapture::ProcessAudioCapture() : impl_(std::make_unique<Impl>()) {}

ProcessAudioCapture::~ProcessAudioCapture() { stop(); }

bool ProcessAudioCapture::start(std::uint32_t processId, Handler handler, std::string& error) {
    if (processId == 0 || !handler) {
        error = "a process id and a handler are required";
        return false;
    }
    stop();
    impl_ = std::make_unique<Impl>();
    impl_->handler = std::move(handler);
    impl_->process.reset(OpenProcess(SYNCHRONIZE, FALSE, processId));
    if (!impl_->process && GetLastError() == ERROR_INVALID_PARAMETER) {
        error = "process " + std::to_string(processId) + " does not exist";
        return false;
    }
    impl_->stopEvent.reset(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    impl_->dataEvent.reset(CreateEventW(nullptr, FALSE, FALSE, nullptr));
    if (!impl_->stopEvent || !impl_->dataEvent) {
        error = "could not create the capture events";
        return false;
    }
    std::promise<std::string> ready;
    auto outcome = ready.get_future();
    impl_->worker = std::thread(
        [impl = impl_.get(), processId, promise = std::move(ready)]() mutable {
            impl->run(processId, std::move(promise));
        });
    error = outcome.get();
    if (!error.empty()) {
        impl_->worker.join();
        return false;
    }
    return true;
}

void ProcessAudioCapture::stop() noexcept {
    if (!impl_->worker.joinable()) return;
    SetEvent(impl_->stopEvent.get());
    impl_->worker.join();
}

bool ProcessAudioCapture::running() const noexcept { return impl_->running.load(); }

bool ProcessAudioCapture::processExited() const noexcept { return impl_->exited.load(); }

bool ProcessAudioCapture::monitorsExit() const noexcept {
    return static_cast<bool>(impl_->process);
}

std::string ProcessAudioCapture::error() const {
    std::lock_guard lock(impl_->errorMutex);
    return impl_->error;
}

ProcessAudioCaptureStats ProcessAudioCapture::stats() const noexcept {
    ProcessAudioCaptureStats result;
    result.packets = impl_->packets.load();
    result.frames = impl_->frames.load();
    result.silentFrames = impl_->silentFrames.load();
    result.discontinuities = impl_->discontinuities.load();
    result.timestampErrors = impl_->timestampErrors.load();
    result.maximumPacketFrames = impl_->maximumPacketFrames.load();
    result.maximumHandlerUs = impl_->maximumHandlerUs.load();
    return result;
}

} // namespace asb::platform
