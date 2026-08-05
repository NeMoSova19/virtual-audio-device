#include <Windows.h>

#include <audioclient.h>
#include <propkey.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <propvarutil.h>
#include <wrl/client.h>

#include <fcntl.h>
#include <io.h>

#include <algorithm>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>

namespace {

using Microsoft::WRL::ComPtr;

constexpr DWORD default_duration_ms = 2'000;
constexpr DWORD maximum_duration_ms = 60'000;

class ComApartment final {
public:
    ComApartment() noexcept
        : result_{CoInitializeEx(nullptr, COINIT_MULTITHREADED)} {}

    ~ComApartment() {
        if (SUCCEEDED(result_)) {
            CoUninitialize();
        }
    }

    ComApartment(const ComApartment&) = delete;
    ComApartment& operator=(const ComApartment&) = delete;

    [[nodiscard]] HRESULT result() const noexcept {
        return result_;
    }

private:
    HRESULT result_;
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

void print_hresult(const wchar_t* const name, const HRESULT result) {
    std::wcout
        << name
        << L"=0x"
        << std::uppercase
        << std::hex
        << std::setfill(L'0')
        << std::setw(8)
        << static_cast<std::uint32_t>(result)
        << std::dec
        << L'\n';
}

int fail(const wchar_t* const operation, const HRESULT result) {
    std::wcerr << L"failed_operation=" << operation << L'\n';
    print_hresult(L"hresult", result);
    return 1;
}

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

std::wstring endpoint_id(IMMDevice* const device) {
    LPWSTR value = nullptr;
    if (FAILED(device->GetId(&value)) || value == nullptr) {
        return L"<unavailable>";
    }

    const std::wstring id{value};
    CoTaskMemFree(value);
    return id;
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

void print_format(const wchar_t* const prefix, const WAVEFORMATEX* const format) {
    std::wcout << prefix << L"_channels=" << format->nChannels << L'\n';
    std::wcout << prefix << L"_sample_rate=" << format->nSamplesPerSec << L'\n';
    std::wcout << prefix << L"_bits_per_sample=" << format->wBitsPerSample << L'\n';
    std::wcout << prefix << L"_block_align=" << format->nBlockAlign << L'\n';
    std::wcout << prefix << L"_float=" << std::boolalpha << is_float_format(format) << L'\n';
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

struct CaptureMetrics final {
    std::uint64_t packets{0};
    std::uint64_t frames{0};
    std::uint64_t silent_frames{0};
    std::uint64_t startup_discontinuities{0};
    std::uint64_t runtime_discontinuities{0};
    std::uint64_t timestamp_errors{0};
};

HRESULT drain_capture(
    IAudioCaptureClient* const capture_client,
    CaptureMetrics& metrics) noexcept {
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

        result = capture_client->ReleaseBuffer(packet_frames);
        if (FAILED(result)) {
            return result;
        }
    }
}

HRESULT run_silent_loopback(
    IMMDevice* const device,
    const WAVEFORMATEX* const mix_format,
    const DWORD duration_ms,
    CaptureMetrics& metrics,
    UINT32& buffer_frames) noexcept {
    ComPtr<IAudioClient> render_audio;
    HRESULT result = device->Activate(
        __uuidof(IAudioClient),
        CLSCTX_ALL,
        nullptr,
        reinterpret_cast<void**>(render_audio.GetAddressOf()));
    if (FAILED(result)) {
        return result;
    }

    ComPtr<IAudioClient> loopback_audio;
    result = device->Activate(
        __uuidof(IAudioClient),
        CLSCTX_ALL,
        nullptr,
        reinterpret_cast<void**>(loopback_audio.GetAddressOf()));
    if (FAILED(result)) {
        return result;
    }

    constexpr DWORD render_flags =
        AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
        AUDCLNT_STREAMFLAGS_NOPERSIST;
    constexpr DWORD loopback_flags =
        AUDCLNT_STREAMFLAGS_LOOPBACK |
        AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
        AUDCLNT_STREAMFLAGS_NOPERSIST;

    result = render_audio->Initialize(
        AUDCLNT_SHAREMODE_SHARED,
        render_flags,
        0,
        0,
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

    result = render_audio->GetBufferSize(&buffer_frames);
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

    result = fill_silence(render_audio.Get(), render_client.Get(), buffer_frames);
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
            result = fill_silence(render_audio.Get(), render_client.Get(), buffer_frames);
            if (FAILED(result)) {
                break;
            }
        }
        if (wait_result == WAIT_OBJECT_0 + 1 || wait_result == WAIT_TIMEOUT) {
            result = drain_capture(capture_client.Get(), metrics);
            if (FAILED(result)) {
                break;
            }
        }
    }

    if (SUCCEEDED(result)) {
        result = drain_capture(capture_client.Get(), metrics);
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

bool parse_duration(const std::wstring_view argument, DWORD& duration_ms) {
    constexpr std::wstring_view prefix = L"--duration-ms=";
    if (!argument.starts_with(prefix)) {
        return false;
    }

    const std::wstring value{argument.substr(prefix.size())};
    wchar_t* end = nullptr;
    const unsigned long parsed = wcstoul(value.c_str(), &end, 10);
    if (end == value.c_str() || *end != L'\0' || parsed == 0 || parsed > maximum_duration_ms) {
        return false;
    }
    duration_ms = static_cast<DWORD>(parsed);
    return true;
}

}  // namespace

int wmain(const int argc, wchar_t* const argv[]) {
    static_cast<void>(_setmode(_fileno(stdout), _O_U8TEXT));
    static_cast<void>(_setmode(_fileno(stderr), _O_U8TEXT));

    DWORD duration_ms = default_duration_ms;
    if (argc > 2 || (argc == 2 && !parse_duration(argv[1], duration_ms))) {
        std::wcerr << L"Usage: WasapiLoopbackProbe [--duration-ms=1..60000]\n";
        return 64;
    }

    const ComApartment apartment;
    if (FAILED(apartment.result())) {
        return fail(L"CoInitializeEx", apartment.result());
    }

    ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT result = CoCreateInstance(
        __uuidof(MMDeviceEnumerator),
        nullptr,
        CLSCTX_ALL,
        IID_PPV_ARGS(enumerator.GetAddressOf()));
    if (FAILED(result)) {
        return fail(L"CoCreateInstance(MMDeviceEnumerator)", result);
    }

    ComPtr<IMMDevice> default_device;
    result = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, default_device.GetAddressOf());
    if (FAILED(result)) {
        return fail(L"GetDefaultAudioEndpoint", result);
    }
    const std::wstring default_id = endpoint_id(default_device.Get());

    ComPtr<IMMDeviceCollection> devices;
    result = enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, devices.GetAddressOf());
    if (FAILED(result)) {
        return fail(L"EnumAudioEndpoints", result);
    }

    UINT endpoint_count = 0;
    result = devices->GetCount(&endpoint_count);
    if (FAILED(result)) {
        return fail(L"IMMDeviceCollection::GetCount", result);
    }
    std::wcout << L"active_render_endpoints=" << endpoint_count << L'\n';
    for (UINT index = 0; index < endpoint_count; ++index) {
        ComPtr<IMMDevice> device;
        result = devices->Item(index, device.GetAddressOf());
        if (FAILED(result)) {
            return fail(L"IMMDeviceCollection::Item", result);
        }
        const std::wstring id = endpoint_id(device.Get());
        std::wcout << L"endpoint[" << index << L"].default=" << std::boolalpha
                   << (id == default_id) << L'\n';
        std::wcout << L"endpoint[" << index << L"].name=" << endpoint_name(device.Get()) << L'\n';
        std::wcout << L"endpoint[" << index << L"].id=" << id << L'\n';
    }

    std::wcout << L"selected_name=" << endpoint_name(default_device.Get()) << L'\n';
    std::wcout << L"selected_id=" << default_id << L'\n';

    ComPtr<IAudioClient> format_client;
    result = default_device->Activate(
        __uuidof(IAudioClient),
        CLSCTX_ALL,
        nullptr,
        reinterpret_cast<void**>(format_client.GetAddressOf()));
    if (FAILED(result)) {
        return fail(L"IMMDevice::Activate(IAudioClient)", result);
    }

    CoTaskMemory mix_format_memory;
    result = format_client->GetMixFormat(mix_format_memory.address_as<WAVEFORMATEX>());
    if (FAILED(result)) {
        return fail(L"IAudioClient::GetMixFormat", result);
    }
    const auto* const mix_format = mix_format_memory.as<WAVEFORMATEX>();
    print_format(L"mix", mix_format);

    const WAVEFORMATEXTENSIBLE requested_format = target_format();
    CoTaskMemory closest_format_memory;
    result = format_client->IsFormatSupported(
        AUDCLNT_SHAREMODE_SHARED,
        &requested_format.Format,
        closest_format_memory.address_as<WAVEFORMATEX>());
    print_hresult(L"target_96k_float_hresult", result);
    std::wcout << L"target_96k_float_exact=" << std::boolalpha << (result == S_OK) << L'\n';
    if (result == S_FALSE && closest_format_memory.as<WAVEFORMATEX>() != nullptr) {
        print_format(L"closest", closest_format_memory.as<WAVEFORMATEX>());
    } else if (FAILED(result) && result != AUDCLNT_E_UNSUPPORTED_FORMAT) {
        return fail(L"IAudioClient::IsFormatSupported", result);
    }

    CaptureMetrics metrics;
    UINT32 buffer_frames = 0;
    result = run_silent_loopback(
        default_device.Get(),
        mix_format,
        duration_ms,
        metrics,
        buffer_frames);
    if (FAILED(result)) {
        return fail(L"silent shared-mode loopback", result);
    }

    std::wcout << L"loopback_duration_ms=" << duration_ms << L'\n';
    std::wcout << L"loopback_buffer_frames=" << buffer_frames << L'\n';
    std::wcout << L"loopback_packets=" << metrics.packets << L'\n';
    std::wcout << L"loopback_frames=" << metrics.frames << L'\n';
    std::wcout << L"loopback_silent_frames=" << metrics.silent_frames << L'\n';
    std::wcout << L"loopback_startup_discontinuities="
               << metrics.startup_discontinuities << L'\n';
    std::wcout << L"loopback_runtime_discontinuities="
               << metrics.runtime_discontinuities << L'\n';
    std::wcout << L"loopback_timestamp_errors=" << metrics.timestamp_errors << L'\n';

    if (metrics.packets == 0 || metrics.frames == 0) {
        std::wcerr << L"Loopback initialized but produced no packets.\n";
        return 2;
    }
    return metrics.runtime_discontinuities == 0 && metrics.timestamp_errors == 0 ? 0 : 3;
}
