#include "wav_file_writer.hpp"

#include <vad/audio_engine.hpp>

#include <audioclient.h>
#include <propkey.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <propvarutil.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <new>
#include <string>
#include <utility>

namespace vad::audio {
namespace {

using Microsoft::WRL::ComPtr;

class ComApartment final {
public:
    ComApartment() noexcept
        : result_{CoInitializeEx(nullptr, COINIT_MULTITHREADED)},
          owns_initialization_{SUCCEEDED(result_)} {}

    ~ComApartment() {
        if (owns_initialization_) {
            CoUninitialize();
        }
    }

    ComApartment(const ComApartment&) = delete;
    ComApartment& operator=(const ComApartment&) = delete;

    [[nodiscard]] HRESULT usable_result() const noexcept {
        return result_ == RPC_E_CHANGED_MODE ? S_OK : result_;
    }

private:
    HRESULT result_;
    bool owns_initialization_;
};

class UniqueHandle final {
public:
    explicit UniqueHandle(const HANDLE handle = nullptr) noexcept
        : handle_{handle} {}

    ~UniqueHandle() {
        if (handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
        }
    }

    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;

    [[nodiscard]] HANDLE get() const noexcept {
        return handle_;
    }

private:
    HANDLE handle_;
};

class CoTaskMemory final {
public:
    CoTaskMemory() = default;

    ~CoTaskMemory() {
        CoTaskMemFree(pointer_);
    }

    CoTaskMemory(const CoTaskMemory&) = delete;
    CoTaskMemory& operator=(const CoTaskMemory&) = delete;

    template <typename T>
    [[nodiscard]] T** address_as() noexcept {
        return reinterpret_cast<T**>(&pointer_);
    }

    template <typename T>
    [[nodiscard]] T* as() const noexcept {
        return static_cast<T*>(pointer_);
    }

private:
    void* pointer_{nullptr};
};

std::wstring endpoint_name(IMMDevice* const device) {
    ComPtr<IPropertyStore> properties;
    HRESULT result = device->OpenPropertyStore(STGM_READ, properties.GetAddressOf());
    if (FAILED(result)) {
        return L"<unavailable>";
    }

    PROPVARIANT value;
    PropVariantInit(&value);
    result = properties->GetValue(PKEY_Device_FriendlyName, &value);
    std::wstring name = SUCCEEDED(result) && value.vt == VT_LPWSTR && value.pwszVal != nullptr
        ? value.pwszVal
        : L"<unnamed>";
    PropVariantClear(&value);
    return name;
}

HRESULT endpoint_id(
    IMMDevice* const device,
    std::wstring& id) {
    LPWSTR value = nullptr;
    const HRESULT result = device->GetId(&value);
    if (FAILED(result)) {
        return result;
    }
    if (value == nullptr) {
        return E_UNEXPECTED;
    }

    id = value;
    CoTaskMemFree(value);
    return S_OK;
}

bool is_float_format(const WAVEFORMATEX* const format) noexcept {
    if (format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) {
        return true;
    }
    if (format->wFormatTag != WAVE_FORMAT_EXTENSIBLE ||
        format->cbSize < sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
        return false;
    }

    const auto* const extensible = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format);
    return extensible->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
}

AudioFormat make_audio_format(const WAVEFORMATEX* const format) noexcept {
    AudioFormat result;
    result.channels = format->nChannels;
    result.sample_rate = format->nSamplesPerSec;
    result.bits_per_sample = format->wBitsPerSample;
    result.valid_bits_per_sample = format->wBitsPerSample;
    result.block_align = format->nBlockAlign;
    result.ieee_float = is_float_format(format);

    if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
        format->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
        const auto* const extensible = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format);
        result.valid_bits_per_sample = extensible->Samples.wValidBitsPerSample;
    }
    return result;
}

WAVEFORMATEXTENSIBLE target_format() noexcept {
    WAVEFORMATEXTENSIBLE format{};
    format.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    format.Format.nChannels = 2;
    format.Format.nSamplesPerSec = 96'000;
    format.Format.wBitsPerSample = 32;
    format.Format.nBlockAlign = 8;
    format.Format.nAvgBytesPerSec = 96'000 * 8;
    format.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    format.Samples.wValidBitsPerSample = 32;
    format.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    format.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    return format;
}

HRESULT activate_audio_client3(
    IMMDevice* const device,
    ComPtr<IAudioClient3>& client) noexcept {
    return device->Activate(
        __uuidof(IAudioClient3),
        CLSCTX_ALL,
        nullptr,
        reinterpret_cast<void**>(client.ReleaseAndGetAddressOf()));
}

HRESULT enumerate_endpoints(
    IMMDeviceEnumerator* const enumerator,
    const std::wstring& default_id,
    std::vector<RenderEndpoint>& endpoints) {
    ComPtr<IMMDeviceCollection> devices;
    HRESULT result = enumerator->EnumAudioEndpoints(
        eRender,
        DEVICE_STATE_ACTIVE,
        devices.GetAddressOf());
    if (FAILED(result)) {
        return result;
    }

    UINT count = 0;
    result = devices->GetCount(&count);
    if (FAILED(result)) {
        return result;
    }

    endpoints.clear();
    endpoints.reserve(count);
    for (UINT index = 0; index < count; ++index) {
        ComPtr<IMMDevice> device;
        result = devices->Item(index, device.GetAddressOf());
        if (FAILED(result)) {
            return result;
        }

        RenderEndpoint endpoint;
        result = endpoint_id(device.Get(), endpoint.id);
        if (FAILED(result)) {
            return result;
        }
        endpoint.name = endpoint_name(device.Get());
        endpoint.is_default = endpoint.id == default_id;
        endpoints.push_back(std::move(endpoint));
    }
    return S_OK;
}

HRESULT fill_silence(
    IAudioClient* const audio_client,
    IAudioRenderClient* const render_client,
    const UINT32 buffer_frames) noexcept {
    UINT32 padding = 0;
    HRESULT result = audio_client->GetCurrentPadding(&padding);
    if (FAILED(result)) {
        return result;
    }
    if (padding > buffer_frames) {
        return E_UNEXPECTED;
    }

    const UINT32 available = buffer_frames - padding;
    if (available == 0) {
        return S_OK;
    }

    BYTE* data = nullptr;
    result = render_client->GetBuffer(available, &data);
    if (FAILED(result)) {
        return result;
    }
    return render_client->ReleaseBuffer(available, AUDCLNT_BUFFERFLAGS_SILENT);
}

HRESULT drain_capture(
    IAudioCaptureClient* const capture_client,
    const std::uint16_t block_align,
    detail::WavFileWriter* const writer,
    LoopbackMetrics& metrics) noexcept {
    for (;;) {
        UINT32 packet_frames = 0;
        HRESULT result = capture_client->GetNextPacketSize(&packet_frames);
        if (FAILED(result) || packet_frames == 0) {
            return result;
        }

        BYTE* data = nullptr;
        DWORD flags = 0;
        result = capture_client->GetBuffer(
            &data,
            &packet_frames,
            &flags,
            nullptr,
            nullptr);
        if (FAILED(result)) {
            return result;
        }

        ++metrics.packets;
        metrics.frames += packet_frames;
        if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0) {
            metrics.silent_frames += packet_frames;
        }
        if ((flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) != 0) {
            if (metrics.packets == 1) {
                ++metrics.startup_discontinuities;
            } else {
                ++metrics.runtime_discontinuities;
            }
        }
        if ((flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) != 0) {
            ++metrics.timestamp_errors;
        }

        HRESULT writer_result = S_OK;
        const std::uint64_t packet_bytes =
            static_cast<std::uint64_t>(packet_frames) * block_align;
        if (packet_bytes > std::numeric_limits<std::uint32_t>::max()) {
            writer_result = HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
        } else if (writer != nullptr) {
            writer_result = writer->write_audio(
                data,
                static_cast<std::uint32_t>(packet_bytes),
                (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0);
        }

        const HRESULT release_result = capture_client->ReleaseBuffer(packet_frames);
        if (FAILED(writer_result)) {
            return writer_result;
        }
        if (FAILED(release_result)) {
            return release_result;
        }
    }
}

bool period_is_supported(
    const UINT32 period,
    const EnginePeriod& supported) noexcept {
    return period >= supported.minimum_frames &&
        period <= supported.maximum_frames &&
        supported.fundamental_frames != 0 &&
        period % supported.fundamental_frames == 0;
}

HRESULT query_engine_period(
    IAudioClient3* const audio_client,
    const WAVEFORMATEX* const mix_format,
    EnginePeriod& period) noexcept {
    HRESULT result = audio_client->GetSharedModeEnginePeriod(
        mix_format,
        &period.default_frames,
        &period.fundamental_frames,
        &period.minimum_frames,
        &period.maximum_frames);
    if (FAILED(result)) {
        return result;
    }

    CoTaskMemory current_format;
    result = audio_client->GetCurrentSharedModeEnginePeriod(
        current_format.address_as<WAVEFORMATEX>(),
        &period.current_frames);
    if (FAILED(result)) {
        return result;
    }

    period.selected_frames = period_is_supported(period.current_frames, period)
        ? period.current_frames
        : period.default_frames;
    return S_OK;
}

HRESULT run_silent_loopback(
    IMMDevice* const device,
    const WAVEFORMATEX* const mix_format,
    const std::uint32_t duration_ms,
    EnginePeriod& period,
    LoopbackMetrics& metrics,
    detail::WavFileWriter* const writer) noexcept {
    ComPtr<IAudioClient3> render_audio;
    HRESULT result = activate_audio_client3(device, render_audio);
    if (FAILED(result)) {
        return result;
    }

    ComPtr<IAudioClient3> loopback_audio;
    result = activate_audio_client3(device, loopback_audio);
    if (FAILED(result)) {
        return result;
    }

    result = query_engine_period(render_audio.Get(), mix_format, period);
    if (FAILED(result)) {
        return result;
    }

    constexpr DWORD render_flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
    constexpr DWORD loopback_flags =
        AUDCLNT_STREAMFLAGS_LOOPBACK |
        AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
        AUDCLNT_STREAMFLAGS_NOPERSIST;

    result = render_audio->InitializeSharedAudioStream(
        render_flags,
        period.selected_frames,
        mix_format,
        nullptr);
    if (FAILED(result)) {
        return result;
    }
    result = loopback_audio->Initialize(
        AUDCLNT_SHAREMODE_SHARED,
        loopback_flags,
        0,
        0,
        mix_format,
        nullptr);
    if (FAILED(result)) {
        return result;
    }

    result = render_audio->GetBufferSize(&metrics.buffer_frames);
    if (FAILED(result)) {
        return result;
    }

    const UniqueHandle render_event{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
    if (render_event.get() == nullptr) {
        return HRESULT_FROM_WIN32(GetLastError());
    }
    const UniqueHandle capture_event{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
    if (capture_event.get() == nullptr) {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    result = render_audio->SetEventHandle(render_event.get());
    if (FAILED(result)) {
        return result;
    }
    result = loopback_audio->SetEventHandle(capture_event.get());
    if (FAILED(result)) {
        return result;
    }

    ComPtr<IAudioRenderClient> render_client;
    result = render_audio->GetService(
        __uuidof(IAudioRenderClient),
        reinterpret_cast<void**>(render_client.GetAddressOf()));
    if (FAILED(result)) {
        return result;
    }

    ComPtr<IAudioCaptureClient> capture_client;
    result = loopback_audio->GetService(
        __uuidof(IAudioCaptureClient),
        reinterpret_cast<void**>(capture_client.GetAddressOf()));
    if (FAILED(result)) {
        return result;
    }

    result = fill_silence(render_audio.Get(), render_client.Get(), metrics.buffer_frames);
    if (FAILED(result)) {
        return result;
    }
    result = loopback_audio->Start();
    if (FAILED(result)) {
        return result;
    }
    result = render_audio->Start();
    if (FAILED(result)) {
        static_cast<void>(loopback_audio->Stop());
        return result;
    }

    metrics.duration_ms = duration_ms;
    const ULONGLONG deadline = GetTickCount64() + duration_ms;
    const HANDLE wait_handles[] = {render_event.get(), capture_event.get()};
    while (GetTickCount64() < deadline) {
        const ULONGLONG remaining = deadline - GetTickCount64();
        const DWORD timeout = static_cast<DWORD>(std::min<ULONGLONG>(remaining, 250));
        const DWORD wait_result = WaitForMultipleObjects(2, wait_handles, FALSE, timeout);
        if (wait_result == WAIT_FAILED) {
            result = HRESULT_FROM_WIN32(GetLastError());
            break;
        }
        if (wait_result == WAIT_OBJECT_0 || wait_result == WAIT_TIMEOUT) {
            result = fill_silence(render_audio.Get(), render_client.Get(), metrics.buffer_frames);
            if (FAILED(result)) {
                break;
            }
        }
        if (wait_result == WAIT_OBJECT_0 + 1 || wait_result == WAIT_TIMEOUT) {
            result = drain_capture(
                capture_client.Get(),
                mix_format->nBlockAlign,
                writer,
                metrics);
            if (FAILED(result)) {
                break;
            }
        }
    }

    if (SUCCEEDED(result)) {
        result = drain_capture(
            capture_client.Get(),
            mix_format->nBlockAlign,
            writer,
            metrics);
    }
    const HRESULT render_stop = render_audio->Stop();
    const HRESULT loopback_stop = loopback_audio->Stop();
    if (SUCCEEDED(result) && FAILED(render_stop)) {
        result = render_stop;
    }
    if (SUCCEEDED(result) && FAILED(loopback_stop)) {
        result = loopback_stop;
    }
    return result;
}

HRESULT run_default_loopback_baseline_impl(
    const std::uint32_t duration_ms,
    BaselineReport& report) {
    const ComApartment apartment;
    HRESULT result = apartment.usable_result();
    if (FAILED(result)) {
        return result;
    }

    ComPtr<IMMDeviceEnumerator> enumerator;
    result = CoCreateInstance(
        __uuidof(MMDeviceEnumerator),
        nullptr,
        CLSCTX_ALL,
        IID_PPV_ARGS(enumerator.GetAddressOf()));
    if (FAILED(result)) {
        return result;
    }

    ComPtr<IMMDevice> default_device;
    result = enumerator->GetDefaultAudioEndpoint(
        eRender,
        eConsole,
        default_device.GetAddressOf());
    if (FAILED(result)) {
        return result;
    }

    result = endpoint_id(default_device.Get(), report.selected_endpoint.id);
    if (FAILED(result)) {
        return result;
    }
    report.selected_endpoint.name = endpoint_name(default_device.Get());
    report.selected_endpoint.is_default = true;

    result = enumerate_endpoints(
        enumerator.Get(),
        report.selected_endpoint.id,
        report.active_endpoints);
    if (FAILED(result)) {
        return result;
    }

    ComPtr<IAudioClient3> format_client;
    result = activate_audio_client3(default_device.Get(), format_client);
    if (FAILED(result)) {
        return result;
    }

    CoTaskMemory mix_format_memory;
    result = format_client->GetMixFormat(mix_format_memory.address_as<WAVEFORMATEX>());
    if (FAILED(result)) {
        return result;
    }
    const auto* const mix_format = mix_format_memory.as<WAVEFORMATEX>();
    report.mix_format = make_audio_format(mix_format);

    const WAVEFORMATEXTENSIBLE requested_format = target_format();
    CoTaskMemory closest_format_memory;
    result = format_client->IsFormatSupported(
        AUDCLNT_SHAREMODE_SHARED,
        &requested_format.Format,
        closest_format_memory.address_as<WAVEFORMATEX>());
    report.target_96k_float.result = result;
    report.target_96k_float.exact = result == S_OK;
    if (result == S_FALSE && closest_format_memory.as<WAVEFORMATEX>() != nullptr) {
        report.target_96k_float.has_closest = true;
        report.target_96k_float.closest = make_audio_format(
            closest_format_memory.as<WAVEFORMATEX>());
    } else if (FAILED(result) && result != AUDCLNT_E_UNSUPPORTED_FORMAT) {
        return result;
    }

    return run_silent_loopback(
        default_device.Get(),
        mix_format,
        duration_ms,
        report.engine_period,
        report.loopback,
        nullptr);
}

HRESULT enumerate_active_render_endpoints_impl(
    std::vector<RenderEndpoint>& endpoints) {
    const ComApartment apartment;
    HRESULT result = apartment.usable_result();
    if (FAILED(result)) {
        return result;
    }

    ComPtr<IMMDeviceEnumerator> enumerator;
    result = CoCreateInstance(
        __uuidof(MMDeviceEnumerator),
        nullptr,
        CLSCTX_ALL,
        IID_PPV_ARGS(enumerator.GetAddressOf()));
    if (FAILED(result)) {
        return result;
    }

    ComPtr<IMMDevice> default_device;
    result = enumerator->GetDefaultAudioEndpoint(
        eRender,
        eConsole,
        default_device.GetAddressOf());
    if (FAILED(result)) {
        return result;
    }

    std::wstring default_id;
    result = endpoint_id(default_device.Get(), default_id);
    if (FAILED(result)) {
        return result;
    }
    return enumerate_endpoints(enumerator.Get(), default_id, endpoints);
}

HRESULT record_loopback_to_wav_impl(
    const RecordingOptions& options,
    RecordingReport& report) {
    const ComApartment apartment;
    HRESULT result = apartment.usable_result();
    if (FAILED(result)) {
        return result;
    }

    ComPtr<IMMDeviceEnumerator> enumerator;
    result = CoCreateInstance(
        __uuidof(MMDeviceEnumerator),
        nullptr,
        CLSCTX_ALL,
        IID_PPV_ARGS(enumerator.GetAddressOf()));
    if (FAILED(result)) {
        return result;
    }

    ComPtr<IMMDevice> default_device;
    result = enumerator->GetDefaultAudioEndpoint(
        eRender,
        eConsole,
        default_device.GetAddressOf());
    if (FAILED(result)) {
        return result;
    }

    std::wstring default_id;
    result = endpoint_id(default_device.Get(), default_id);
    if (FAILED(result)) {
        return result;
    }

    ComPtr<IMMDevice> source_device;
    if (options.source_endpoint_id.empty()) {
        source_device = default_device;
    } else {
        result = enumerator->GetDevice(
            options.source_endpoint_id.c_str(),
            source_device.GetAddressOf());
        if (FAILED(result)) {
            return result;
        }
    }

    DWORD source_state = 0;
    result = source_device->GetState(&source_state);
    if (FAILED(result)) {
        return result;
    }
    if ((source_state & DEVICE_STATE_ACTIVE) == 0) {
        return HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_AVAILABLE);
    }

    result = endpoint_id(source_device.Get(), report.source_endpoint.id);
    if (FAILED(result)) {
        return result;
    }
    report.source_endpoint.name = endpoint_name(source_device.Get());
    report.source_endpoint.is_default = report.source_endpoint.id == default_id;

    ComPtr<IAudioClient3> format_client;
    result = activate_audio_client3(source_device.Get(), format_client);
    if (FAILED(result)) {
        return result;
    }

    CoTaskMemory mix_format_memory;
    result = format_client->GetMixFormat(mix_format_memory.address_as<WAVEFORMATEX>());
    if (FAILED(result)) {
        return result;
    }
    const auto* const mix_format = mix_format_memory.as<WAVEFORMATEX>();
    report.file_format = make_audio_format(mix_format);

    detail::WavFileWriter writer;
    result = writer.open(options.output_path.c_str(), mix_format);
    if (FAILED(result)) {
        return result;
    }

    EnginePeriod period;
    result = run_silent_loopback(
        source_device.Get(),
        mix_format,
        options.duration_ms,
        period,
        report.loopback,
        &writer);

    const HRESULT finalize_result = writer.finalize();
    report.data_bytes = writer.data_bytes();
    if (SUCCEEDED(result) && FAILED(finalize_result)) {
        result = finalize_result;
    }
    return result;
}

}  // namespace

HRESULT enumerate_active_render_endpoints(
    std::vector<RenderEndpoint>& endpoints) noexcept {
    endpoints.clear();
    try {
        return enumerate_active_render_endpoints_impl(endpoints);
    } catch (const std::bad_alloc&) {
        endpoints.clear();
        return E_OUTOFMEMORY;
    } catch (...) {
        endpoints.clear();
        return E_FAIL;
    }
}

HRESULT record_loopback_to_wav(
    const RecordingOptions& options,
    RecordingReport& report) noexcept {
    report = {};
    if (options.output_path.empty() ||
        options.duration_ms < minimum_probe_duration_ms ||
        options.duration_ms > maximum_probe_duration_ms) {
        return E_INVALIDARG;
    }

    try {
        return record_loopback_to_wav_impl(options, report);
    } catch (const std::bad_alloc&) {
        report = {};
        return E_OUTOFMEMORY;
    } catch (...) {
        report = {};
        return E_FAIL;
    }
}

HRESULT run_default_loopback_baseline(
    const std::uint32_t duration_ms,
    BaselineReport& report) noexcept {
    report = {};
    if (duration_ms < minimum_probe_duration_ms ||
        duration_ms > maximum_probe_duration_ms) {
        return E_INVALIDARG;
    }

    try {
        return run_default_loopback_baseline_impl(duration_ms, report);
    } catch (const std::bad_alloc&) {
        report = {};
        return E_OUTOFMEMORY;
    } catch (...) {
        report = {};
        return E_FAIL;
    }
}

bool loopback_is_stable(const LoopbackMetrics& metrics) noexcept {
    return metrics.packets != 0 &&
        metrics.frames != 0 &&
        metrics.runtime_discontinuities == 0 &&
        metrics.timestamp_errors == 0;
}

}  // namespace vad::audio
