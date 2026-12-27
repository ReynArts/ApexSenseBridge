#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cfgmgr32.h>

#include <devicetopology.h>
#include <audioclient.h>
#include <mmreg.h>
#include <mmdeviceapi.h>
#include <propkey.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propvarutil.h>
#include <wrl/client.h>

#include "platform/AudioEndpointProtection.h"
#include "platform/AudioRouting.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cwctype>
#include <cstring>
#include <deque>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace asb::platform {
namespace {

using Microsoft::WRL::ComPtr;

constexpr std::uint32_t kRoutingSampleRate = 48000;
constexpr REFERENCE_TIME kCaptureBufferDuration = 2000000;
constexpr REFERENCE_TIME kRenderBufferDuration = 1000000;
constexpr std::size_t kMaximumQueuedSpeakerFrames = 1920;
constexpr UINT32 kTargetSpeakerPaddingFrames = 1440;
constexpr UINT32 kSpeakerPrimeFrames = 480;
constexpr std::size_t kMaximumMicrophoneFramesPerCall = 4800;
constexpr int kMaximumUsbAncestorDepth = 8;

constexpr GUID kSubtypePcm{
    0x00000001, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};
constexpr GUID kSubtypeIeeeFloat{
    0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};

class ComApartment {
public:
    ComApartment() noexcept
        : result_(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {
        uninitialize_ = result_ == S_OK || result_ == S_FALSE;
    }
    ~ComApartment() {
        if (uninitialize_) CoUninitialize();
    }
    [[nodiscard]] bool usable() const noexcept {
        return SUCCEEDED(result_) || result_ == RPC_E_CHANGED_MODE;
    }
    [[nodiscard]] HRESULT result() const noexcept { return result_; }

private:
    HRESULT result_;
    bool uninitialize_ = false;
};

struct ScopedHandle {
    HANDLE value = nullptr;
    ScopedHandle() = default;
    explicit ScopedHandle(HANDLE handle) : value(handle) {}
    ~ScopedHandle() {
        if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value);
    }
    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;
};

std::string hresultMessage(std::string_view operation, HRESULT result) {
    std::ostringstream message;
    message << operation << " failed (HRESULT 0x" << std::hex << std::uppercase
            << static_cast<unsigned long>(result) << ").";
    return message.str();
}

std::string win32Message(std::string_view operation, DWORD code) {
    std::ostringstream message;
    message << operation << " failed (Win32 error " << code << ").";
    return message.str();
}

std::wstring upper(std::wstring_view value) {
    std::wstring result(value);
    for (auto& character : result) {
        character = static_cast<wchar_t>(std::towupper(character));
    }
    return result;
}

std::wstring widenUtf8(std::string_view value) {
    if (value.empty()) return {};
    const int required = MultiByteToWideChar(
        CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0);
    if (required <= 0) return {};
    std::wstring result(static_cast<std::size_t>(required), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                        result.data(), required);
    return result;
}

std::string narrowUtf8(std::wstring_view value) {
    if (value.empty()) return {};
    const int required = WideCharToMultiByte(
        CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
        nullptr, 0, nullptr, nullptr);
    if (required <= 0) return {};
    std::string result(static_cast<std::size_t>(required), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                        result.data(), required, nullptr, nullptr);
    return result;
}

std::wstring readStringProperty(IMMDevice* device, const PROPERTYKEY& key) {
    ComPtr<IPropertyStore> properties;
    if (FAILED(device->OpenPropertyStore(STGM_READ, &properties))) return {};
    PROPVARIANT value;
    PropVariantInit(&value);
    std::wstring text;
    if (SUCCEEDED(properties->GetValue(key, &value))) {
        if (value.vt == VT_LPWSTR && value.pwszVal) {
            text = value.pwszVal;
        } else if (value.vt == VT_BSTR && value.bstrVal) {
            text = value.bstrVal;
        }
    }
    PropVariantClear(&value);
    return text;
}

bool getEndpointId(IMMDevice* device, std::wstring& id, std::string& error) {
    LPWSTR rawId = nullptr;
    const HRESULT result = device->GetId(&rawId);
    if (FAILED(result)) {
        error = hresultMessage("IMMDevice::GetId", result);
        return false;
    }
    id.assign(rawId ? rawId : L"");
    CoTaskMemFree(rawId);
    return !id.empty();
}

bool createEnumerator(ComPtr<IMMDeviceEnumerator>& enumerator, std::string& error) {
    const HRESULT result = CoCreateInstance(
        __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&enumerator));
    if (FAILED(result)) {
        error = hresultMessage("MMDeviceEnumerator creation", result);
        return false;
    }
    return true;
}

std::wstring audioControllerInstanceId(IMMDevice* endpoint,
                                       IMMDeviceEnumerator* enumerator) {
    ComPtr<IDeviceTopology> topology;
    if (FAILED(endpoint->Activate(__uuidof(IDeviceTopology), CLSCTX_INPROC_SERVER,
                                  nullptr,
                                  reinterpret_cast<void**>(topology.GetAddressOf())))) {
        return {};
    }
    ComPtr<IConnector> connector;
    if (FAILED(topology->GetConnector(0, &connector))) return {};
    LPWSTR connectedId = nullptr;
    if (FAILED(connector->GetDeviceIdConnectedTo(&connectedId))) return {};
    ComPtr<IMMDevice> controller;
    const HRESULT result = enumerator->GetDevice(connectedId, &controller);
    CoTaskMemFree(connectedId);
    if (FAILED(result)) return {};
    return readStringProperty(controller.Get(), PKEY_Device_InstanceId);
}

bool isVirtualDualSenseEndpoint(IMMDevice* endpoint,
                                IMMDeviceEnumerator* enumerator) {
    const auto friendlyName = readStringProperty(endpoint, PKEY_Device_FriendlyName);
    const auto instanceId = audioControllerInstanceId(endpoint, enumerator);
    return detail::matchesVirtualDualSenseAudioIdentity(instanceId, friendlyName);
}

bool getDefaultEndpointId(IMMDeviceEnumerator* enumerator, EDataFlow flow,
                          std::wstring& id, std::string& error) {
    ComPtr<IMMDevice> device;
    const HRESULT result = enumerator->GetDefaultAudioEndpoint(flow, eConsole, &device);
    if (result == E_NOTFOUND || result == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) {
        id.clear();
        return true;
    }
    if (FAILED(result)) {
        error = hresultMessage("Default audio endpoint query", result);
        return false;
    }
    return getEndpointId(device.Get(), id, error);
}

bool resolveRouteDevice(IMMDeviceEnumerator* enumerator, EDataFlow flow,
                        const std::string& requestedId,
                        ComPtr<IMMDevice>& device, std::wstring& id,
                        std::wstring& friendlyName, std::string& error) {
    if (requestedId.empty()) {
        const HRESULT result = enumerator->GetDefaultAudioEndpoint(flow, eConsole, &device);
        if (FAILED(result)) {
            error = hresultMessage("Default audio device query", result);
            return false;
        }
    } else {
        const auto requested = widenUtf8(requestedId);
        const HRESULT result = enumerator->GetDevice(requested.c_str(), &device);
        if (FAILED(result) ||
            requested.empty()) {
            error = "The selected audio device is not connected.";
            return false;
        }
    }
    DWORD state = 0;
    if (FAILED(device->GetState(&state)) || (state & DEVICE_STATE_ACTIVE) == 0) {
        error = "The selected audio device is disabled or not present.";
        return false;
    }
    if (isVirtualDualSenseEndpoint(device.Get(), enumerator)) {
        error = "The virtual DualSense audio endpoint cannot be used for audio routing.";
        return false;
    }
    if (!getEndpointId(device.Get(), id, error)) return false;
    friendlyName = readStringProperty(device.Get(), PKEY_Device_FriendlyName);
    return true;
}

struct PcmFormat {
    std::uint16_t channels = 0;
    std::uint32_t sampleRate = 0;
    std::uint16_t blockAlign = 0;
    std::uint16_t bitsPerSample = 0;
    bool floatingPoint = false;
};

bool parseWaveFormat(const WAVEFORMATEX* format, PcmFormat& parsed,
                     std::string& error) {
    if (!format || format->nChannels == 0 || format->nSamplesPerSec == 0 ||
        format->nBlockAlign == 0) {
        error = "The audio endpoint reported an invalid format.";
        return false;
    }
    parsed.channels = format->nChannels;
    parsed.sampleRate = format->nSamplesPerSec;
    parsed.blockAlign = format->nBlockAlign;
    parsed.bitsPerSample = format->wBitsPerSample;
    if (format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) {
        parsed.floatingPoint = true;
    } else if (format->wFormatTag == WAVE_FORMAT_PCM) {
        parsed.floatingPoint = false;
    } else if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
               format->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
        const auto* extended = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format);
        if (IsEqualGUID(extended->SubFormat, kSubtypeIeeeFloat)) {
            parsed.floatingPoint = true;
        } else if (IsEqualGUID(extended->SubFormat, kSubtypePcm)) {
            parsed.floatingPoint = false;
        } else {
            error = "The audio endpoint uses an unsupported sample format.";
            return false;
        }
    } else {
        error = "The audio endpoint uses an unsupported sample format.";
        return false;
    }
    if (parsed.floatingPoint && parsed.bitsPerSample != 32) {
        error = "The audio endpoint uses an unsupported floating-point format.";
        return false;
    }
    if (!parsed.floatingPoint &&
        parsed.bitsPerSample != 16 && parsed.bitsPerSample != 24 &&
        parsed.bitsPerSample != 32) {
        error = "The audio endpoint uses an unsupported PCM sample width.";
        return false;
    }
    const auto bytesPerSample = parsed.bitsPerSample / 8;
    if (bytesPerSample == 0 || parsed.blockAlign < bytesPerSample * parsed.channels) {
        error = "The audio endpoint reported an inconsistent sample layout.";
        return false;
    }
    return true;
}

float readSample(const BYTE* frame, std::uint32_t channel,
                 const PcmFormat& format) {
    const auto bytes = static_cast<std::uint16_t>(format.bitsPerSample / 8);
    const BYTE* sample = frame + channel * bytes;
    if (format.floatingPoint) {
        float value = 0.0f;
        std::memcpy(&value, sample, sizeof(value));
        return value;
    }
    if (format.bitsPerSample == 16) {
        std::int16_t value = 0;
        std::memcpy(&value, sample, sizeof(value));
        return static_cast<float>(value) / 32768.0f;
    }
    if (format.bitsPerSample == 24) {
        std::int32_t value = static_cast<std::int32_t>(sample[0]) |
                             (static_cast<std::int32_t>(sample[1]) << 8) |
                             (static_cast<std::int32_t>(sample[2]) << 16);
        if (value & 0x800000) value |= ~0xFFFFFF;
        return static_cast<float>(value) / 8388608.0f;
    }
    std::int32_t value = 0;
    std::memcpy(&value, sample, sizeof(value));
    return static_cast<float>(value) / 2147483648.0f;
}

bool createEvent(ScopedHandle& handle, std::string_view label, std::string& error) {
    handle.value = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!handle.value) {
        error = win32Message(label, GetLastError());
        return false;
    }
    return true;
}

bool tryInitializeRender(IAudioClient* client, bool floatingPoint,
                         std::string& error) {
    WAVEFORMATEXTENSIBLE format{};
    format.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    format.Format.nChannels = 2;
    format.Format.nSamplesPerSec = kRoutingSampleRate;
    format.Format.wBitsPerSample = floatingPoint ? 32 : 16;
    format.Format.nBlockAlign = static_cast<WORD>(
        format.Format.nChannels * format.Format.wBitsPerSample / 8);
    format.Format.nAvgBytesPerSec =
        format.Format.nSamplesPerSec * format.Format.nBlockAlign;
    format.Format.cbSize =
        static_cast<WORD>(sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX));
    format.Samples.wValidBitsPerSample = format.Format.wBitsPerSample;
    format.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    format.SubFormat = floatingPoint ? kSubtypeIeeeFloat : kSubtypePcm;
    const DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                        AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    const HRESULT result = client->Initialize(
        AUDCLNT_SHAREMODE_SHARED, flags, kRenderBufferDuration, 0,
        reinterpret_cast<const WAVEFORMATEX*>(&format), nullptr);
    if (FAILED(result)) {
        error = hresultMessage("Virtual speaker output initialization", result);
        return false;
    }
    return true;
}

bool isOnEmulatedUsbBus(std::wstring instanceId) {
    DEVINST node = 0;
    if (instanceId.empty() ||
        CM_Locate_DevNodeW(&node, instanceId.data(), CM_LOCATE_DEVNODE_NORMAL) !=
            CR_SUCCESS) {
        return false;
    }
    for (int depth = 0; depth < kMaximumUsbAncestorDepth; ++depth) {
        DEVINST parent = 0;
        if (CM_Get_Parent(&parent, node, 0) != CR_SUCCESS) return false;
        node = parent;
        wchar_t service[128]{};
        ULONG bytes = sizeof(service) - sizeof(wchar_t);
        ULONG type = 0;
        if (CM_Get_DevNode_Registry_PropertyW(node, CM_DRP_SERVICE, &type, service,
                                              &bytes, 0) == CR_SUCCESS &&
            type == REG_SZ && _wcsicmp(service, L"usbip2_ude") == 0) {
            return true;
        }
    }
    return false;
}

bool findVirtualSpeaker(IMMDeviceEnumerator* enumerator,
                        ComPtr<IMMDevice>& device, std::string& error) {
    device.Reset();
    ComPtr<IMMDeviceCollection> collection;
    UINT count = 0;
    HRESULT result = enumerator->EnumAudioEndpoints(
        eRender, DEVICE_STATE_ACTIVE, &collection);
    if (SUCCEEDED(result)) result = collection->GetCount(&count);
    if (FAILED(result)) {
        error = hresultMessage("Virtual speaker search", result);
        return false;
    }
    for (UINT index = 0; index < count; ++index) {
        ComPtr<IMMDevice> candidate;
        if (FAILED(collection->Item(index, &candidate))) continue;
        const auto instanceId = audioControllerInstanceId(candidate.Get(), enumerator);
        if (!detail::matchesVirtualDualSenseAudioIdentity(instanceId, {}) ||
            !isOnEmulatedUsbBus(instanceId)) {
            continue;
        }
        if (device) {
            device.Reset();
            error = "More than one virtual DualSense speaker is active.";
            return false;
        }
        device = candidate;
    }
    if (device) return true;
    error = "The virtual DualSense speaker is not available yet.";
    return false;
}

bool openSpeakerSession(const AudioRoutingConfig& config,
                        const std::wstring& virtualSpeakerEndpointId,
                        std::atomic<bool>& stop,
                        AudioRoutingLog& log,
                        std::atomic<std::uint64_t>& framesWritten,
                        std::atomic<std::uint64_t>& overruns,
                        std::string& error) {
    ComPtr<IMMDeviceEnumerator> enumerator;
    if (!createEnumerator(enumerator, error)) return false;

    ComPtr<IMMDevice> captureDevice;
    DWORD captureState = 0;
    if (virtualSpeakerEndpointId.empty() ||
        FAILED(enumerator->GetDevice(virtualSpeakerEndpointId.c_str(), &captureDevice)) ||
        FAILED(captureDevice->GetState(&captureState)) ||
        (captureState & DEVICE_STATE_ACTIVE) == 0) {
        if (!findVirtualSpeaker(enumerator.Get(), captureDevice, error)) return false;
        if (log) log("Virtual DualSense speaker found on the emulated USB bus.");
    }

    ComPtr<IAudioClient> captureClient;
    HRESULT result = captureDevice->Activate(
        __uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr,
        reinterpret_cast<void**>(captureClient.GetAddressOf()));
    if (FAILED(result)) {
        error = hresultMessage("Virtual speaker capture activation", result);
        return false;
    }
    WAVEFORMATEX* captureMixRaw = nullptr;
    result = captureClient->GetMixFormat(&captureMixRaw);
    if (FAILED(result) || !captureMixRaw) {
        error = hresultMessage("Virtual speaker format query", result);
        return false;
    }
    std::unique_ptr<WAVEFORMATEX, decltype(&CoTaskMemFree)> captureMix(
        captureMixRaw, &CoTaskMemFree);
    PcmFormat captureFormat;
    if (!parseWaveFormat(captureMix.get(), captureFormat, error)) return false;
    if (captureFormat.sampleRate != kRoutingSampleRate) {
        error = "The virtual DualSense speaker endpoint is not running at 48 kHz.";
        return false;
    }
    result = captureClient->Initialize(
        AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
        kCaptureBufferDuration, 0, captureMix.get(), nullptr);
    if (FAILED(result)) {
        error = hresultMessage("Virtual speaker loopback initialization", result);
        return false;
    }
    ScopedHandle captureEvent;
    if (!createEvent(captureEvent, "Virtual speaker capture event", error)) {
        return false;
    }
    result = captureClient->SetEventHandle(captureEvent.value);
    if (FAILED(result)) {
        error = hresultMessage("Virtual speaker capture event binding", result);
        return false;
    }
    ComPtr<IAudioCaptureClient> capture;
    result = captureClient->GetService(
        __uuidof(IAudioCaptureClient),
        reinterpret_cast<void**>(capture.GetAddressOf()));
    if (FAILED(result)) {
        error = hresultMessage("Virtual speaker capture service", result);
        return false;
    }

    ComPtr<IMMDevice> renderDevice;
    std::wstring renderId;
    std::wstring renderName;
    if (!resolveRouteDevice(enumerator.Get(), eRender, config.speakerOutputDeviceId,
                            renderDevice, renderId, renderName, error)) {
        return false;
    }

    ComPtr<IAudioClient> renderClient;
    result = renderDevice->Activate(
        __uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr,
        reinterpret_cast<void**>(renderClient.GetAddressOf()));
    if (FAILED(result)) {
        error = hresultMessage("Speaker output activation", result);
        return false;
    }
    bool renderFloat = true;
    if (!tryInitializeRender(renderClient.Get(), true, error)) {
        renderClient.Reset();
        result = renderDevice->Activate(
            __uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr,
            reinterpret_cast<void**>(renderClient.GetAddressOf()));
        if (FAILED(result)) {
            error = hresultMessage("Speaker output activation", result);
            return false;
        }
        renderFloat = false;
        if (!tryInitializeRender(renderClient.Get(), false, error)) {
            return false;
        }
    }
    ScopedHandle renderEvent;
    if (!createEvent(renderEvent, "Speaker output event", error)) return false;
    result = renderClient->SetEventHandle(renderEvent.value);
    if (FAILED(result)) {
        error = hresultMessage("Speaker output event binding", result);
        return false;
    }
    UINT32 renderBufferFrames = 0;
    result = renderClient->GetBufferSize(&renderBufferFrames);
    if (FAILED(result) || renderBufferFrames == 0) {
        error = hresultMessage("Speaker output buffer query", result);
        return false;
    }
    ComPtr<IAudioRenderClient> render;
    result = renderClient->GetService(
        __uuidof(IAudioRenderClient),
        reinterpret_cast<void**>(render.GetAddressOf()));
    if (FAILED(result)) {
        error = hresultMessage("Speaker output render service", result);
        return false;
    }

    result = captureClient->Start();
    if (FAILED(result)) {
        error = hresultMessage("Virtual speaker capture start", result);
        return false;
    }
    result = renderClient->Start();
    if (FAILED(result)) {
        (void)captureClient->Stop();
        error = hresultMessage("Speaker output start", result);
        return false;
    }
    if (log) {
        log("Speaker routing started -> " + narrowUtf8(renderName));
    }

    const float gain = static_cast<float>(
        (std::min)(config.speakerGainPercent, 200U)) / 100.0f;
    std::deque<float> pending;
    const HANDLE waitHandles[2] = {captureEvent.value, renderEvent.value};
    bool stoppedCleanly = true;
    for (;;) {
        if (stop.load(std::memory_order_relaxed)) break;
        const DWORD waitResult = WaitForMultipleObjects(
            2, waitHandles, FALSE, 20);
        if (waitResult == WAIT_FAILED) {
            error = win32Message("Speaker routing wait", GetLastError());
            stoppedCleanly = false;
            break;
        }

        UINT32 packetFrames = 0;
        result = capture->GetNextPacketSize(&packetFrames);
        if (FAILED(result)) {
            error = hresultMessage("Virtual speaker packet query", result);
            stoppedCleanly = false;
            break;
        }
        while (packetFrames > 0) {
            BYTE* data = nullptr;
            UINT32 framesRead = 0;
            DWORD flags = 0;
            result = capture->GetBuffer(&data, &framesRead, &flags,
                                        nullptr, nullptr);
            if (FAILED(result)) {
                error = hresultMessage("Virtual speaker capture", result);
                stoppedCleanly = false;
                break;
            }
            const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
            for (UINT32 frameIndex = 0; frameIndex < framesRead; ++frameIndex) {
                float left = 0.0f;
                float right = 0.0f;
                if (!silent) {
                    const BYTE* frame = data + frameIndex * captureFormat.blockAlign;
                    left = readSample(frame, 0, captureFormat);
                    right = captureFormat.channels > 1
                        ? readSample(frame, 1, captureFormat)
                        : left;
                }
                left = (std::max)(-1.0f, (std::min)(1.0f, left * gain));
                right = (std::max)(-1.0f, (std::min)(1.0f, right * gain));
                pending.push_back(left);
                pending.push_back(right);
                if (pending.size() > kMaximumQueuedSpeakerFrames * 2) {
                    pending.pop_front();
                    pending.pop_front();
                    overruns.fetch_add(1, std::memory_order_relaxed);
                }
            }
            result = capture->ReleaseBuffer(framesRead);
            if (FAILED(result)) {
                error = hresultMessage("Virtual speaker capture release", result);
                stoppedCleanly = false;
                break;
            }
            result = capture->GetNextPacketSize(&packetFrames);
            if (FAILED(result)) {
                error = hresultMessage("Virtual speaker packet query", result);
                stoppedCleanly = false;
                break;
            }
        }
        if (!stoppedCleanly) break;

        UINT32 padding = 0;
        result = renderClient->GetCurrentPadding(&padding);
        if (FAILED(result)) {
            error = hresultMessage("Speaker output padding query", result);
            stoppedCleanly = false;
            break;
        }
        const UINT32 target = (std::min)(renderBufferFrames, kTargetSpeakerPaddingFrames);
        const UINT32 sourceFrames = static_cast<UINT32>(pending.size() / 2);
        if (padding == 0 && sourceFrames < kSpeakerPrimeFrames) continue;
        const UINT32 available = target > padding
            ? (std::min)(target - padding, sourceFrames) : 0;
        if (available == 0) continue;
        BYTE* output = nullptr;
        result = render->GetBuffer(available, &output);
        if (FAILED(result)) {
            error = hresultMessage("Speaker output buffer", result);
            stoppedCleanly = false;
            break;
        }
        for (UINT32 frameIndex = 0; frameIndex < available; ++frameIndex) {
            const float left = pending.front();
            pending.pop_front();
            const float right = pending.front();
            pending.pop_front();
            if (renderFloat) {
                auto* samples = reinterpret_cast<float*>(output) +
                                frameIndex * 2;
                samples[0] = left;
                samples[1] = right;
            } else {
                auto* samples = reinterpret_cast<std::int16_t*>(output) +
                                frameIndex * 2;
                samples[0] = static_cast<std::int16_t>(
                    (std::max)(-1.0f, (std::min)(1.0f, left)) * 32767.0f);
                samples[1] = static_cast<std::int16_t>(
                    (std::max)(-1.0f, (std::min)(1.0f, right)) * 32767.0f);
            }
        }
        framesWritten.fetch_add(available, std::memory_order_relaxed);
        result = render->ReleaseBuffer(available, 0);
        if (FAILED(result)) {
            error = hresultMessage("Speaker output release", result);
            stoppedCleanly = false;
            break;
        }
    }
    (void)captureClient->Stop();
    (void)renderClient->Stop();
    if (stoppedCleanly && log) {
        log("Speaker routing stopped");
    }
    return stoppedCleanly;
}

bool tryInitializeMicrophone(IAudioClient* client, std::string& error) {
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 2;
    format.nSamplesPerSec = kRoutingSampleRate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 4;
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
    const DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                        AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    const HRESULT result = client->Initialize(
        AUDCLNT_SHAREMODE_SHARED, flags, kRenderBufferDuration, 0, &format,
        nullptr);
    if (FAILED(result)) {
        error = hresultMessage("Microphone capture initialization", result);
        return false;
    }
    return true;
}

bool pumpMicrophone(IAudioClient* client, IAudioCaptureClient* capture,
                    HANDLE eventHandle, const std::atomic<bool>& stop,
                    const MicrophoneStreamingQuery& streaming,
                    const MicrophoneAudioSink& sink,
                    std::atomic<std::uint64_t>& framesCaptured,
                    std::atomic<std::uint64_t>& chunksCaptured,
                    std::string& error) {
    static const std::vector<std::int16_t> silence(
        kMaximumMicrophoneFramesPerCall * 2, 0);
    const HRESULT startResult = client->Start();
    if (FAILED(startResult)) {
        error = hresultMessage("Microphone capture start", startResult);
        return false;
    }
    const HANDLE handles[1] = {eventHandle};
    while (!stop.load(std::memory_order_relaxed) && streaming()) {
        const DWORD waitResult = WaitForMultipleObjects(1, handles, FALSE, 20);
        if (waitResult == WAIT_FAILED) {
            error = win32Message("Microphone capture wait", GetLastError());
            (void)client->Stop();
            return false;
        }
        if (waitResult == WAIT_TIMEOUT) continue;

        UINT32 packetFrames = 0;
        HRESULT result = capture->GetNextPacketSize(&packetFrames);
        if (FAILED(result)) {
            error = hresultMessage("Microphone packet query", result);
            (void)client->Stop();
            return false;
        }
        while (packetFrames > 0) {
            BYTE* data = nullptr;
            UINT32 framesRead = 0;
            DWORD flags = 0;
            result = capture->GetBuffer(&data, &framesRead, &flags,
                                        nullptr, nullptr);
            if (FAILED(result)) {
                error = hresultMessage("Microphone capture", result);
                (void)client->Stop();
                return false;
            }
            const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
            UINT32 remaining = framesRead;
            UINT32 offset = 0;
            while (remaining > 0) {
                const UINT32 chunk = (std::min)(
                    remaining, static_cast<UINT32>(kMaximumMicrophoneFramesPerCall));
                std::span<const std::int16_t> samples;
                if (silent) {
                    samples = std::span<const std::int16_t>(
                        silence.data(), static_cast<std::size_t>(chunk) * 2);
                } else {
                    samples = std::span<const std::int16_t>(
                        reinterpret_cast<const std::int16_t*>(data) +
                            static_cast<std::size_t>(offset) * 2,
                        static_cast<std::size_t>(chunk) * 2);
                }
                if (!sink(samples)) {
                    error = "The virtual DualSense microphone is not accepting audio.";
                    (void)capture->ReleaseBuffer(framesRead);
                    (void)client->Stop();
                    return false;
                }
                chunksCaptured.fetch_add(1, std::memory_order_relaxed);
                framesCaptured.fetch_add(chunk, std::memory_order_relaxed);
                remaining -= chunk;
                offset += chunk;
            }
            result = capture->ReleaseBuffer(framesRead);
            if (FAILED(result)) {
                error = hresultMessage("Microphone capture release", result);
                (void)client->Stop();
                return false;
            }
            result = capture->GetNextPacketSize(&packetFrames);
            if (FAILED(result)) {
                error = hresultMessage("Microphone packet query", result);
                (void)client->Stop();
                return false;
            }
        }
    }
    (void)client->Stop();
    return true;
}

bool runMicrophoneSession(const AudioRoutingConfig& config,
                          const std::atomic<bool>& stop,
                          const MicrophoneStreamingQuery& streaming,
                          const MicrophoneAudioSink& sink,
                          AudioRoutingLog& log,
                          std::atomic<std::uint64_t>& framesCaptured,
                          std::atomic<std::uint64_t>& chunksCaptured,
                          std::string& error) {
    ComPtr<IMMDeviceEnumerator> enumerator;
    if (!createEnumerator(enumerator, error)) return false;
    ComPtr<IMMDevice> captureDevice;
    std::wstring captureId;
    std::wstring captureName;
    if (!resolveRouteDevice(enumerator.Get(), eCapture, config.microphoneDeviceId,
                            captureDevice, captureId, captureName, error)) {
        return false;
    }
    ComPtr<IAudioClient> client;
    HRESULT result = captureDevice->Activate(
        __uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr,
        reinterpret_cast<void**>(client.GetAddressOf()));
    if (FAILED(result)) {
        error = hresultMessage("Microphone activation", result);
        return false;
    }
    if (!tryInitializeMicrophone(client.Get(), error)) return false;
    ScopedHandle event;
    if (!createEvent(event, "Microphone capture event", error)) return false;
    result = client->SetEventHandle(event.value);
    if (FAILED(result)) {
        error = hresultMessage("Microphone event binding", result);
        return false;
    }
    ComPtr<IAudioCaptureClient> capture;
    result = client->GetService(
        __uuidof(IAudioCaptureClient),
        reinterpret_cast<void**>(capture.GetAddressOf()));
    if (FAILED(result)) {
        error = hresultMessage("Microphone capture service", result);
        return false;
    }
    if (log) {
        log("Microphone routing started -> " + narrowUtf8(captureName));
    }
    const bool clean = pumpMicrophone(client.Get(), capture.Get(), event.value,
                                      stop, streaming, sink, framesCaptured,
                                      chunksCaptured, error);
    if (clean && log) log("Microphone routing stopped");
    return clean;
}

}

bool enumerateAudioRoutingDevices(
    AudioRoutingDeviceDirection direction,
    std::vector<AudioRoutingDevice>& devices,
    std::string& error) {
    devices.clear();
    error.clear();
    ComApartment apartment;
    if (!apartment.usable()) {
        error = hresultMessage("COM initialization", apartment.result());
        return false;
    }
    ComPtr<IMMDeviceEnumerator> enumerator;
    if (!createEnumerator(enumerator, error)) return false;
    const EDataFlow flow =
        direction == AudioRoutingDeviceDirection::Playback ? eRender : eCapture;
    std::wstring defaultId;
    if (!getDefaultEndpointId(enumerator.Get(), flow, defaultId, error)) {
        return false;
    }
    ComPtr<IMMDeviceCollection> collection;
    HRESULT result = enumerator->EnumAudioEndpoints(
        flow, DEVICE_STATE_ACTIVE, &collection);
    if (FAILED(result)) {
        error = hresultMessage("Active audio endpoint enumeration", result);
        return false;
    }
    UINT count = 0;
    result = collection->GetCount(&count);
    if (FAILED(result)) {
        error = hresultMessage("Audio endpoint count", result);
        return false;
    }
    for (UINT index = 0; index < count; ++index) {
        ComPtr<IMMDevice> device;
        if (FAILED(collection->Item(index, &device))) continue;
        if (isVirtualDualSenseEndpoint(device.Get(), enumerator.Get())) continue;
        std::wstring id;
        if (!getEndpointId(device.Get(), id, error)) return false;
        AudioRoutingDevice entry;
        entry.id = narrowUtf8(id);
        entry.name = narrowUtf8(readStringProperty(device.Get(), PKEY_Device_FriendlyName));
        entry.isDefault = !defaultId.empty() && id == defaultId;
        devices.push_back(std::move(entry));
    }
    return true;
}

struct VirtualDualSenseAudioRouter::Impl {
    AudioRoutingConfig config;
    std::wstring virtualSpeakerEndpointId;
    MicrophoneAudioSink microphoneSink;
    MicrophoneStreamingQuery microphoneStreaming;
    AudioRoutingLog log;
    std::atomic_bool stop{false};
    std::atomic_bool active{false};
    std::thread speakerThread;
    std::thread microphoneThread;
    std::atomic<std::uint64_t> speakerFrames{0};
    std::atomic<std::uint64_t> speakerOverruns{0};
    std::atomic<std::uint64_t> microphoneFrames{0};
    std::atomic<std::uint64_t> microphoneChunks{0};
    mutable std::mutex statusMutex;
    std::string speakerStatus = "stopped";
    std::string microphoneStatus = "stopped";

    void setSpeakerStatus(std::string status) {
        std::lock_guard lock(statusMutex);
        speakerStatus = std::move(status);
    }
    void setMicrophoneStatus(std::string status) {
        std::lock_guard lock(statusMutex);
        microphoneStatus = std::move(status);
    }
    void writeLog(std::string_view message) const {
        if (!log) return;
        try {
            log(message);
        } catch (...) {
        }
    }
    void runSpeaker() {
        ComApartment apartment;
        if (!apartment.usable()) {
            setSpeakerStatus("failed: COM initialization");
            return;
        }
        std::string lastError;
        while (!stop.load(std::memory_order_relaxed)) {
            std::string error;
            const bool clean = openSpeakerSession(
                config, virtualSpeakerEndpointId, stop, log, speakerFrames,
                speakerOverruns, error);
            if (clean) {
                if (stop.load(std::memory_order_relaxed)) break;
                break;
            }
            if (stop.load(std::memory_order_relaxed)) break;
            setSpeakerStatus("waiting: " + error);
            if (error != lastError) {
                writeLog("Speaker routing unavailable: " + error);
                lastError = error;
            }
            for (int wait = 0; wait < 20 && !stop.load(std::memory_order_relaxed);
                 ++wait) {
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
            }
        }
        setSpeakerStatus("stopped");
    }
    void runMicrophone() {
        ComApartment apartment;
        if (!apartment.usable()) {
            setMicrophoneStatus("failed: COM initialization");
            return;
        }
        std::string lastError;
        while (!stop.load(std::memory_order_relaxed)) {
            if (!microphoneStreaming()) {
                setMicrophoneStatus("waiting for an application to open the virtual microphone");
                for (int wait = 0; wait < 2 && !stop.load(std::memory_order_relaxed);
                     ++wait) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                continue;
            }
            std::string error;
            const bool clean = runMicrophoneSession(
                config, stop, microphoneStreaming, microphoneSink, log,
                microphoneFrames, microphoneChunks, error);
            if (clean) {
                lastError.clear();
                if (stop.load(std::memory_order_relaxed)) break;
                continue;
            }
            if (stop.load(std::memory_order_relaxed)) break;
            setMicrophoneStatus("waiting: " + error);
            if (error != lastError) {
                writeLog("Microphone routing unavailable: " + error);
                lastError = error;
            }
            for (int wait = 0; wait < 20 && !stop.load(std::memory_order_relaxed);
                 ++wait) {
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
            }
        }
        setMicrophoneStatus("stopped");
    }
};

VirtualDualSenseAudioRouter::VirtualDualSenseAudioRouter()
    : impl_(std::make_unique<Impl>()) {}

VirtualDualSenseAudioRouter::~VirtualDualSenseAudioRouter() {
    stop();
}

bool VirtualDualSenseAudioRouter::start(
    const AudioRoutingConfig& config,
    std::wstring virtualSpeakerEndpointId,
    MicrophoneAudioSink microphoneSink,
    MicrophoneStreamingQuery microphoneStreaming,
    AudioRoutingLog log,
    std::string& error) {
    error.clear();
    stop();
    impl_->config = config;
    impl_->virtualSpeakerEndpointId = std::move(virtualSpeakerEndpointId);
    impl_->microphoneSink = std::move(microphoneSink);
    impl_->microphoneStreaming = std::move(microphoneStreaming);
    impl_->log = std::move(log);
    impl_->speakerFrames.store(0, std::memory_order_relaxed);
    impl_->speakerOverruns.store(0, std::memory_order_relaxed);
    impl_->microphoneFrames.store(0, std::memory_order_relaxed);
    impl_->microphoneChunks.store(0, std::memory_order_relaxed);
    impl_->stop.store(false, std::memory_order_relaxed);

    const bool speaker = config.speakerEnabled;
    const bool microphone =
        config.microphoneEnabled && impl_->microphoneSink &&
        impl_->microphoneStreaming;
    if (config.microphoneEnabled && !microphone) {
        impl_->setMicrophoneStatus("unavailable: microphone backend is not available");
        impl_->writeLog("Microphone routing is unavailable because the virtual "
                        "DualSense microphone API is not available.");
    }
    if (!speaker && !microphone) {
        impl_->setSpeakerStatus("disabled");
        impl_->setMicrophoneStatus("disabled");
        error = "Audio routing was requested, but neither route could start.";
        return false;
    }

    try {
        if (speaker) {
            impl_->setSpeakerStatus("starting");
            impl_->speakerThread =
                std::thread(&Impl::runSpeaker, impl_.get());
        }
        if (microphone) {
            impl_->setMicrophoneStatus("starting");
            impl_->microphoneThread =
                std::thread(&Impl::runMicrophone, impl_.get());
        }
    } catch (const std::exception& exception) {
        impl_->stop.store(true, std::memory_order_relaxed);
        if (impl_->speakerThread.joinable()) impl_->speakerThread.join();
        if (impl_->microphoneThread.joinable()) impl_->microphoneThread.join();
        impl_->setSpeakerStatus("stopped");
        impl_->setMicrophoneStatus("stopped");
        error = std::string("Could not start the audio routing worker: ") +
                exception.what();
        return false;
    }
    impl_->active.store(true, std::memory_order_release);
    return true;
}

void VirtualDualSenseAudioRouter::stop() noexcept {
    if (!impl_) return;
    impl_->stop.store(true, std::memory_order_relaxed);
    if (impl_->speakerThread.joinable()) impl_->speakerThread.join();
    if (impl_->microphoneThread.joinable()) impl_->microphoneThread.join();
    impl_->active.store(false, std::memory_order_release);
}

bool VirtualDualSenseAudioRouter::active() const noexcept {
    return impl_ && impl_->active.load(std::memory_order_acquire);
}

AudioRoutingStats VirtualDualSenseAudioRouter::stats() const {
    AudioRoutingStats result;
    if (!impl_) return result;
    result.speakerFrames = impl_->speakerFrames.load(std::memory_order_relaxed);
    result.speakerOverruns = impl_->speakerOverruns.load(std::memory_order_relaxed);
    result.microphoneFrames =
        impl_->microphoneFrames.load(std::memory_order_relaxed);
    result.microphoneChunks =
        impl_->microphoneChunks.load(std::memory_order_relaxed);
    {
        std::lock_guard lock(impl_->statusMutex);
        result.speakerStatus = impl_->speakerStatus;
        result.microphoneStatus = impl_->microphoneStatus;
    }
    return result;
}

namespace {

bool findAudioTestEndpoint(IMMDeviceEnumerator* enumerator, EDataFlow flow,
                           AudioTestDeviceMode mode, const std::string& requestedId,
                           ComPtr<IMMDevice>& device, std::wstring& friendlyName,
                           std::string& error) {
    friendlyName.clear();
    if (mode == AudioTestDeviceMode::Direct) {
        std::wstring id;
        if (resolveRouteDevice(enumerator, flow, requestedId, device, id,
                               friendlyName, error)) {
            return true;
        }
        if (!requestedId.empty()) return false;
        // Windows can promote the virtual DualSense microphone to the default
        // recording endpoint while a bridge runs. A direct test must never
        // open that endpoint, so fall back to the first real active endpoint.
        error.clear();
        ComPtr<IMMDeviceCollection> collection;
        HRESULT result = enumerator->EnumAudioEndpoints(
            flow, DEVICE_STATE_ACTIVE, &collection);
        if (FAILED(result)) {
            error = hresultMessage("Direct audio endpoint enumeration", result);
            return false;
        }
        UINT count = 0;
        result = collection->GetCount(&count);
        if (FAILED(result)) {
            error = hresultMessage("Direct audio endpoint count", result);
            return false;
        }
        for (UINT index = 0; index < count; ++index) {
            ComPtr<IMMDevice> candidate;
            if (FAILED(collection->Item(index, &candidate))) continue;
            if (isVirtualDualSenseEndpoint(candidate.Get(), enumerator)) continue;
            std::wstring candidateId;
            if (!getEndpointId(candidate.Get(), candidateId, error)) return false;
            device = candidate;
            friendlyName =
                readStringProperty(candidate.Get(), PKEY_Device_FriendlyName);
            return true;
        }
        error = flow == eRender
                    ? "No playback device is available for the audio test."
                    : "No recording device is available for the audio test.";
        return false;
    }

    ComPtr<IMMDeviceCollection> collection;
    HRESULT result = enumerator->EnumAudioEndpoints(
        flow, DEVICE_STATE_ACTIVE, &collection);
    if (FAILED(result)) {
        error = hresultMessage("Virtual DualSense audio endpoint enumeration", result);
        return false;
    }
    UINT count = 0;
    result = collection->GetCount(&count);
    if (FAILED(result)) {
        error = hresultMessage("Virtual DualSense audio endpoint count", result);
        return false;
    }
    for (UINT index = 0; index < count; ++index) {
        ComPtr<IMMDevice> candidate;
        if (FAILED(collection->Item(index, &candidate))) continue;
        if (!isVirtualDualSenseEndpoint(candidate.Get(), enumerator)) continue;
        device = candidate;
        friendlyName = readStringProperty(candidate.Get(), PKEY_Device_FriendlyName);
        return true;
    }
    error = flow == eRender
                ? "The virtual DualSense speaker endpoint was not found. "
                  "Start the bridge session first."
                : "The virtual DualSense microphone endpoint was not found. "
                  "Start the bridge session first.";
    return false;
}

bool activateRenderEndpoint(IMMDevice* device, ComPtr<IAudioClient>& client,
                            bool& floatingPoint, std::string& error) {
    HRESULT result = device->Activate(
        __uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr,
        reinterpret_cast<void**>(client.GetAddressOf()));
    if (FAILED(result)) {
        error = hresultMessage("Audio test output activation", result);
        return false;
    }
    if (tryInitializeRender(client.Get(), true, error)) {
        floatingPoint = true;
        return true;
    }
    client.Reset();
    result = device->Activate(
        __uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr,
        reinterpret_cast<void**>(client.GetAddressOf()));
    if (FAILED(result)) {
        error = hresultMessage("Audio test output activation", result);
        return false;
    }
    if (tryInitializeRender(client.Get(), false, error)) {
        floatingPoint = false;
        return true;
    }
    return false;
}

} // namespace

bool playAudioTestTone(const AudioTestToneOptions& options,
                       AudioTestToneResult& result, std::string& error) {
    result = {};
    error.clear();
    ComApartment apartment;
    if (!apartment.usable()) {
        error = hresultMessage("COM initialization", apartment.result());
        return false;
    }
    ComPtr<IMMDeviceEnumerator> enumerator;
    if (!createEnumerator(enumerator, error)) return false;
    ComPtr<IMMDevice> device;
    std::wstring friendlyName;
    if (!findAudioTestEndpoint(enumerator.Get(), eRender, options.deviceMode,
                               options.deviceId, device, friendlyName, error)) {
        return false;
    }

    ComPtr<IAudioClient> client;
    bool floatingPoint = true;
    if (!activateRenderEndpoint(device.Get(), client, floatingPoint, error)) {
        return false;
    }
    ScopedHandle renderEvent;
    if (!createEvent(renderEvent, "Audio test output event", error)) return false;
    HRESULT hr = client->SetEventHandle(renderEvent.value);
    if (FAILED(hr)) {
        error = hresultMessage("Audio test output event binding", hr);
        return false;
    }
    UINT32 bufferFrames = 0;
    hr = client->GetBufferSize(&bufferFrames);
    if (FAILED(hr) || bufferFrames == 0) {
        error = hresultMessage("Audio test output buffer query", hr);
        return false;
    }
    ComPtr<IAudioRenderClient> render;
    hr = client->GetService(
        __uuidof(IAudioRenderClient),
        reinterpret_cast<void**>(render.GetAddressOf()));
    if (FAILED(hr)) {
        error = hresultMessage("Audio test output render service", hr);
        return false;
    }
    hr = client->Start();
    if (FAILED(hr)) {
        error = hresultMessage("Audio test output start", hr);
        return false;
    }

    unsigned seconds = (std::max)(1U, (std::min)(options.seconds, 10U));
    const double durationMilliseconds = static_cast<double>(seconds) * 1000.0;
    const std::uint64_t totalFrames =
        static_cast<std::uint64_t>(seconds) * kRoutingSampleRate;
    std::uint64_t framesWritten = 0;
    bool clean = true;
    while (framesWritten < totalFrames) {
        UINT32 padding = 0;
        hr = client->GetCurrentPadding(&padding);
        if (FAILED(hr)) {
            error = hresultMessage("Audio test output padding query", hr);
            clean = false;
            break;
        }
        const UINT32 available = bufferFrames > padding ? bufferFrames - padding : 0;
        if (available == 0) {
            (void)WaitForSingleObject(renderEvent.value, 20);
            continue;
        }
        UINT32 frames = (std::min)(available, 960U);
        const std::uint64_t remaining = totalFrames - framesWritten;
        if (static_cast<std::uint64_t>(frames) > remaining) {
            frames = static_cast<UINT32>(remaining);
        }
        BYTE* data = nullptr;
        hr = render->GetBuffer(frames, &data);
        if (FAILED(hr) || !data) {
            error = hresultMessage("Audio test output buffer", hr);
            clean = false;
            break;
        }
        if (floatingPoint) {
            auto* samples = reinterpret_cast<float*>(data);
            for (UINT32 frame = 0; frame < frames; ++frame) {
                const auto tone = audioTestToneFrame(
                    static_cast<double>(framesWritten + frame) * 1000.0 /
                        kRoutingSampleRate,
                    durationMilliseconds);
                samples[frame * 2] = tone.left;
                samples[frame * 2 + 1] = tone.right;
            }
        } else {
            auto* samples = reinterpret_cast<std::int16_t*>(data);
            for (UINT32 frame = 0; frame < frames; ++frame) {
                const auto tone = audioTestToneFrame(
                    static_cast<double>(framesWritten + frame) * 1000.0 /
                        kRoutingSampleRate,
                    durationMilliseconds);
                samples[frame * 2] = static_cast<std::int16_t>(
                    (std::max)(-1.0f, (std::min)(1.0f, tone.left)) * 32767.0f);
                samples[frame * 2 + 1] = static_cast<std::int16_t>(
                    (std::max)(-1.0f, (std::min)(1.0f, tone.right)) * 32767.0f);
            }
        }
        hr = render->ReleaseBuffer(frames, 0);
        if (FAILED(hr)) {
            error = hresultMessage("Audio test output release", hr);
            clean = false;
            break;
        }
        framesWritten += frames;
        if (framesWritten >= totalFrames) break;
        (void)WaitForSingleObject(renderEvent.value, 20);
    }
    // Let the shared-mode engine consume the last queued buffer before
    // stopping the client; otherwise the tail of the chime is cut off.
    for (int drain = 0; drain < 20 && clean; ++drain) {
        UINT32 padding = 0;
        if (FAILED(client->GetCurrentPadding(&padding)) || padding == 0) break;
        (void)WaitForSingleObject(renderEvent.value, 10);
    }
    (void)client->Stop();
    result.deviceName = narrowUtf8(friendlyName);
    result.frames = framesWritten;
    return clean;
}

bool captureAudioTestMicrophone(
    const AudioTestMicrophoneOptions& options,
    AudioTestMicrophoneLevelCallback onLevel,
    AudioTestMicrophoneResult& result, std::string& error) {
    result = {};
    error.clear();
    ComApartment apartment;
    if (!apartment.usable()) {
        error = hresultMessage("COM initialization", apartment.result());
        return false;
    }
    ComPtr<IMMDeviceEnumerator> enumerator;
    if (!createEnumerator(enumerator, error)) return false;
    ComPtr<IMMDevice> device;
    std::wstring friendlyName;
    if (!findAudioTestEndpoint(enumerator.Get(), eCapture, options.deviceMode,
                               options.deviceId, device, friendlyName, error)) {
        return false;
    }

    ComPtr<IAudioClient> client;
    HRESULT hr = device->Activate(
        __uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr,
        reinterpret_cast<void**>(client.GetAddressOf()));
    if (FAILED(hr)) {
        error = hresultMessage("Audio test microphone activation", hr);
        return false;
    }
    if (!tryInitializeMicrophone(client.Get(), error)) return false;
    ScopedHandle captureEvent;
    if (!createEvent(captureEvent, "Audio test microphone event", error)) return false;
    hr = client->SetEventHandle(captureEvent.value);
    if (FAILED(hr)) {
        error = hresultMessage("Audio test microphone event binding", hr);
        return false;
    }
    ComPtr<IAudioCaptureClient> capture;
    hr = client->GetService(
        __uuidof(IAudioCaptureClient),
        reinterpret_cast<void**>(capture.GetAddressOf()));
    if (FAILED(hr)) {
        error = hresultMessage("Audio test microphone capture service", hr);
        return false;
    }
    hr = client->Start();
    if (FAILED(hr)) {
        error = hresultMessage("Audio test microphone start", hr);
        return false;
    }

    const PcmFormat format{2, kRoutingSampleRate, 4, 16, false};
    const unsigned seconds = (std::max)(1U, (std::min)(options.seconds, 15U));
    const double durationMilliseconds = static_cast<double>(seconds) * 1000.0;
    const auto started = std::chrono::steady_clock::now();
    AudioTestMeter total;
    AudioTestMeter chunk;
    unsigned lastReportMilliseconds = 0;
    std::uint64_t framesCaptured = 0;
    bool clean = true;
    while (true) {
        const auto now = std::chrono::steady_clock::now();
        const unsigned elapsed = static_cast<unsigned>(
            std::chrono::duration_cast<std::chrono::milliseconds>(now - started).count());
        if (static_cast<double>(elapsed) >= durationMilliseconds) break;

        const DWORD waitResult = WaitForSingleObject(captureEvent.value, 20);
        if (waitResult == WAIT_FAILED) {
            error = win32Message("Audio test microphone wait", GetLastError());
            clean = false;
            break;
        }
        if (waitResult == WAIT_TIMEOUT) {
            if (elapsed - lastReportMilliseconds >= 100) {
                lastReportMilliseconds = elapsed;
                if (onLevel) onLevel({chunk.rms(), chunk.peak, elapsed});
                chunk = AudioTestMeter{};
            }
            continue;
        }

        UINT32 packetFrames = 0;
        hr = capture->GetNextPacketSize(&packetFrames);
        if (FAILED(hr)) {
            error = hresultMessage("Audio test microphone packet query", hr);
            clean = false;
            break;
        }
        while (packetFrames > 0) {
            BYTE* data = nullptr;
            UINT32 framesRead = 0;
            DWORD flags = 0;
            hr = capture->GetBuffer(&data, &framesRead, &flags, nullptr, nullptr);
            if (FAILED(hr)) {
                error = hresultMessage("Audio test microphone capture", hr);
                clean = false;
                break;
            }
            const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
            for (UINT32 frame = 0; frame < framesRead; ++frame) {
                if (silent || !data) {
                    total.observe(0.0f);
                    chunk.observe(0.0f);
                    continue;
                }
                const BYTE* frameData =
                    data + static_cast<std::size_t>(frame) * format.blockAlign;
                for (std::uint32_t channel = 0; channel < format.channels; ++channel) {
                    const float sample = readSample(frameData, channel, format);
                    total.observe(sample);
                    chunk.observe(sample);
                }
            }
            framesCaptured += framesRead;
            hr = capture->ReleaseBuffer(framesRead);
            if (FAILED(hr)) {
                error = hresultMessage("Audio test microphone release", hr);
                clean = false;
                break;
            }
            hr = capture->GetNextPacketSize(&packetFrames);
            if (FAILED(hr)) {
                error = hresultMessage("Audio test microphone packet query", hr);
                clean = false;
                break;
            }
        }
        if (!clean) break;

        const auto reportNow = std::chrono::steady_clock::now();
        const unsigned reportElapsed = static_cast<unsigned>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                reportNow - started).count());
        if (reportElapsed - lastReportMilliseconds >= 100) {
            lastReportMilliseconds = reportElapsed;
            if (onLevel) onLevel({chunk.rms(), chunk.peak, reportElapsed});
            chunk = AudioTestMeter{};
        }
    }
    (void)client->Stop();
    result.deviceName = narrowUtf8(friendlyName);
    result.frames = framesCaptured;
    result.peak = total.peak;
    result.rms = total.rms();
    return clean;
}

} // namespace asb::platform
