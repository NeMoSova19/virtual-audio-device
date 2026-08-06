#include "spectrum_fft.hpp"

#include <vad/audio_engine.hpp>

#include <audioclient.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <mutex>
#include <new>
#include <thread>
#include <utility>

namespace vad::audio {
namespace {

using Microsoft::WRL::ComPtr;

class AnalyzerApartment final {
public:
    AnalyzerApartment() noexcept
        : result_{CoInitializeEx(nullptr, COINIT_MULTITHREADED)},
          owns_initialization_{SUCCEEDED(result_)} {}

    ~AnalyzerApartment() {
        if (owns_initialization_) {
            CoUninitialize();
        }
    }

    [[nodiscard]] HRESULT result() const noexcept {
        return result_ == RPC_E_CHANGED_MODE ? S_OK : result_;
    }

private:
    HRESULT result_;
    bool owns_initialization_;
};

class AnalyzerHandle final {
public:
    explicit AnalyzerHandle(const HANDLE value = nullptr) noexcept
        : value_{value} {}

    ~AnalyzerHandle() {
        if (value_ != nullptr && value_ != INVALID_HANDLE_VALUE) {
            CloseHandle(value_);
        }
    }

    AnalyzerHandle(const AnalyzerHandle&) = delete;
    AnalyzerHandle& operator=(const AnalyzerHandle&) = delete;

    [[nodiscard]] HANDLE get() const noexcept {
        return value_;
    }

private:
    HANDLE value_;
};

class AnalyzerFormat final {
public:
    ~AnalyzerFormat() {
        CoTaskMemFree(value_);
    }

    [[nodiscard]] WAVEFORMATEX** address() noexcept {
        return &value_;
    }

    [[nodiscard]] const WAVEFORMATEX* get() const noexcept {
        return value_;
    }

private:
    WAVEFORMATEX* value_{nullptr};
};

bool format_is_float(const WAVEFORMATEX* const format) noexcept {
    if (format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) {
        return true;
    }
    if (format->wFormatTag != WAVE_FORMAT_EXTENSIBLE ||
        format->cbSize < sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
        return false;
    }
    return reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format)->SubFormat ==
        KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
}

std::uint16_t valid_sample_bits(const WAVEFORMATEX* const format) noexcept {
    if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
        format->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
        return reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format)
            ->Samples.wValidBitsPerSample;
    }
    return format->wBitsPerSample;
}

float pcm_sample(
    const BYTE* const sample,
    const std::uint16_t container_bits,
    const std::uint16_t valid_bits) noexcept {
    if (container_bits == 16) {
        std::int16_t value = 0;
        std::memcpy(&value, sample, sizeof(value));
        return static_cast<float>(value) / 32'768.0F;
    }
    if (container_bits == 24) {
        std::int32_t value =
            static_cast<std::int32_t>(sample[0]) |
            (static_cast<std::int32_t>(sample[1]) << 8) |
            (static_cast<std::int32_t>(sample[2]) << 16);
        if ((value & 0x0080'0000) != 0) {
            value |= static_cast<std::int32_t>(0xFF00'0000);
        }
        return static_cast<float>(value) / 8'388'608.0F;
    }
    if (container_bits == 32) {
        std::int32_t value = 0;
        std::memcpy(&value, sample, sizeof(value));
        const std::uint16_t used_bits = std::clamp<std::uint16_t>(valid_bits, 2, 32);
        if (used_bits < 32) {
            value >>= 32 - used_bits;
        }
        return std::ldexp(static_cast<float>(value), 1 - used_bits);
    }
    return 0.0F;
}

float mono_frame(
    const BYTE* const frame,
    const WAVEFORMATEX* const format,
    const bool floating_point,
    const std::uint16_t valid_bits) noexcept {
    const std::uint16_t bytes_per_sample = format->wBitsPerSample / 8;
    if (bytes_per_sample == 0 || format->nChannels == 0) {
        return 0.0F;
    }

    float sum = 0.0F;
    for (std::uint16_t channel = 0; channel < format->nChannels; ++channel) {
        const BYTE* const sample = frame +
            static_cast<std::size_t>(channel) * bytes_per_sample;
        float value = 0.0F;
        if (floating_point && format->wBitsPerSample == 32) {
            std::memcpy(&value, sample, sizeof(value));
        } else {
            value = pcm_sample(sample, format->wBitsPerSample, valid_bits);
        }
        sum += std::isfinite(value) ? value : 0.0F;
    }
    return sum / static_cast<float>(format->nChannels);
}

}  // namespace

struct LoopbackSpectrumAnalyzer::Impl final {
    Impl()
        : stop_event{CreateEventW(nullptr, TRUE, FALSE, nullptr)},
          initialization_result{stop_event != nullptr
              ? S_OK
              : HRESULT_FROM_WIN32(GetLastError())} {}

    ~Impl() {
        stop();
        if (stop_event != nullptr) {
            CloseHandle(stop_event);
        }
    }

    void publish(
        const HRESULT result,
        const std::uint32_t sample_rate,
        const bool is_running,
        const std::span<const float> levels = {}) noexcept {
        try {
            const std::scoped_lock lock{snapshot_mutex};
            snapshot.result = result;
            snapshot.sample_rate = sample_rate;
            snapshot.running = is_running;
            if (!levels.empty()) {
                snapshot.levels.assign(levels.begin(), levels.end());
            }
        } catch (...) {
            const std::scoped_lock lock{snapshot_mutex};
            snapshot.result = E_OUTOFMEMORY;
            snapshot.running = false;
            snapshot.levels.clear();
        }
    }

    void run(std::wstring endpoint_id, const std::uint32_t band_count) noexcept {
        HRESULT result = E_FAIL;
        std::uint32_t sample_rate = 0;
        const AnalyzerApartment apartment;
        result = apartment.result();
        if (FAILED(result)) {
            publish(result, 0, false);
            running_state.store(false, std::memory_order_release);
            return;
        }

        ComPtr<IMMDeviceEnumerator> enumerator;
        result = CoCreateInstance(
            __uuidof(MMDeviceEnumerator),
            nullptr,
            CLSCTX_ALL,
            IID_PPV_ARGS(enumerator.GetAddressOf()));
        ComPtr<IMMDevice> device;
        if (SUCCEEDED(result)) {
            result = endpoint_id.empty()
                ? enumerator->GetDefaultAudioEndpoint(
                      eRender, eConsole, device.GetAddressOf())
                : enumerator->GetDevice(endpoint_id.c_str(), device.GetAddressOf());
        }

        ComPtr<IAudioClient3> audio_client;
        if (SUCCEEDED(result)) {
            result = device->Activate(
                __uuidof(IAudioClient3),
                CLSCTX_ALL,
                nullptr,
                reinterpret_cast<void**>(audio_client.GetAddressOf()));
        }

        AnalyzerFormat mix_format;
        if (SUCCEEDED(result)) {
            result = audio_client->GetMixFormat(mix_format.address());
        }
        if (SUCCEEDED(result)) {
            const auto* const format = mix_format.get();
            if (format == nullptr || format->nBlockAlign == 0 ||
                format->nChannels == 0 || format->nSamplesPerSec == 0) {
                result = E_UNEXPECTED;
            } else {
                sample_rate = format->nSamplesPerSec;
            }
        }

        detail::SpectrumFft fft;
        if (SUCCEEDED(result)) {
            result = fft.initialize(sample_rate, band_count);
        }

        constexpr DWORD stream_flags =
            AUDCLNT_STREAMFLAGS_LOOPBACK |
            AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
            AUDCLNT_STREAMFLAGS_NOPERSIST;
        if (SUCCEEDED(result)) {
            result = audio_client->Initialize(
                AUDCLNT_SHAREMODE_SHARED,
                stream_flags,
                0,
                0,
                mix_format.get(),
                nullptr);
        }

        const AnalyzerHandle capture_event{
            SUCCEEDED(result) ? CreateEventW(nullptr, FALSE, FALSE, nullptr) : nullptr};
        if (SUCCEEDED(result) && capture_event.get() == nullptr) {
            result = HRESULT_FROM_WIN32(GetLastError());
        }
        if (SUCCEEDED(result)) {
            result = audio_client->SetEventHandle(capture_event.get());
        }

        ComPtr<IAudioCaptureClient> capture_client;
        if (SUCCEEDED(result)) {
            result = audio_client->GetService(
                __uuidof(IAudioCaptureClient),
                reinterpret_cast<void**>(capture_client.GetAddressOf()));
        }
        if (SUCCEEDED(result)) {
            result = audio_client->Start();
        }
        if (FAILED(result)) {
            publish(result, sample_rate, false);
            running_state.store(false, std::memory_order_release);
            return;
        }

        publish(S_OK, sample_rate, true, fft.levels());
        const auto* const format = mix_format.get();
        const bool floating_point = format_is_float(format);
        const std::uint16_t valid_bits = valid_sample_bits(format);
        ULONGLONG last_packet_tick = GetTickCount64();
        ULONGLONG last_decay_tick = last_packet_tick;
        const HANDLE wait_handles[] = {stop_event, capture_event.get()};

        while (result == S_OK) {
            const DWORD wait_result = WaitForMultipleObjects(
                2, wait_handles, FALSE, 60);
            if (wait_result == WAIT_OBJECT_0) {
                break;
            }
            if (wait_result == WAIT_FAILED) {
                result = HRESULT_FROM_WIN32(GetLastError());
                break;
            }
            if (wait_result != WAIT_OBJECT_0 + 1 && wait_result != WAIT_TIMEOUT) {
                result = E_UNEXPECTED;
                break;
            }

            bool published_frame = false;
            for (;;) {
                UINT32 packet_frames = 0;
                result = capture_client->GetNextPacketSize(&packet_frames);
                if (FAILED(result) || packet_frames == 0) {
                    break;
                }

                BYTE* data = nullptr;
                DWORD flags = 0;
                result = capture_client->GetBuffer(
                    &data, &packet_frames, &flags, nullptr, nullptr);
                if (FAILED(result)) {
                    break;
                }

                const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
                for (UINT32 frame_index = 0; frame_index < packet_frames; ++frame_index) {
                    const float mono = silent
                        ? 0.0F
                        : mono_frame(
                              data + static_cast<std::size_t>(frame_index) *
                                  format->nBlockAlign,
                              format,
                              floating_point,
                              valid_bits);
                    if (fft.push(mono)) {
                        publish(S_OK, sample_rate, true, fft.levels());
                        published_frame = true;
                    }
                }
                const HRESULT release_result = capture_client->ReleaseBuffer(packet_frames);
                if (FAILED(release_result)) {
                    result = release_result;
                    break;
                }
                last_packet_tick = GetTickCount64();
            }

            const ULONGLONG now = GetTickCount64();
            if (!published_frame && now - last_packet_tick >= 120 &&
                now - last_decay_tick >= 60) {
                fft.decay(0.78F);
                publish(S_OK, sample_rate, true, fft.levels());
                last_decay_tick = now;
            }
        }

        const HRESULT stop_result = audio_client->Stop();
        if (SUCCEEDED(result) && FAILED(stop_result)) {
            result = stop_result;
        }
        publish(result, sample_rate, false, fft.levels());
        running_state.store(false, std::memory_order_release);
    }

    void stop() noexcept {
        if (worker.joinable()) {
            SetEvent(stop_event);
            worker.join();
        }
        running_state.store(false, std::memory_order_release);
    }

    HANDLE stop_event{nullptr};
    HRESULT initialization_result{E_PENDING};
    std::atomic_bool running_state{false};
    mutable std::mutex snapshot_mutex;
    SpectrumSnapshot snapshot;
    std::thread worker;
};

LoopbackSpectrumAnalyzer::LoopbackSpectrumAnalyzer()
    : impl_{std::make_unique<Impl>()} {}

LoopbackSpectrumAnalyzer::~LoopbackSpectrumAnalyzer() {
    stop();
}

HRESULT LoopbackSpectrumAnalyzer::start(
    const std::wstring& source_endpoint_id,
    const std::uint32_t band_count) noexcept {
    if (impl_ == nullptr || band_count < 8 || band_count > 128) {
        return E_INVALIDARG;
    }
    if (FAILED(impl_->initialization_result)) {
        return impl_->initialization_result;
    }

    impl_->stop();
    ResetEvent(impl_->stop_event);
    try {
        {
            const std::scoped_lock lock{impl_->snapshot_mutex};
            impl_->snapshot = {};
            impl_->snapshot.levels.assign(band_count, 0.0F);
        }
        impl_->running_state.store(true, std::memory_order_release);
        impl_->worker = std::thread{
            [implementation = impl_.get(), endpoint_id = source_endpoint_id, band_count] {
                implementation->run(endpoint_id, band_count);
            }};
    } catch (const std::bad_alloc&) {
        impl_->running_state.store(false, std::memory_order_release);
        return E_OUTOFMEMORY;
    } catch (...) {
        impl_->running_state.store(false, std::memory_order_release);
        return E_FAIL;
    }
    return S_OK;
}

void LoopbackSpectrumAnalyzer::stop() noexcept {
    if (impl_ != nullptr) {
        impl_->stop();
    }
}

HRESULT LoopbackSpectrumAnalyzer::get_snapshot(
    SpectrumSnapshot& snapshot) const noexcept {
    snapshot = {};
    if (impl_ == nullptr) {
        return E_POINTER;
    }
    try {
        const std::scoped_lock lock{impl_->snapshot_mutex};
        snapshot = impl_->snapshot;
        return S_OK;
    } catch (const std::bad_alloc&) {
        snapshot = {};
        return E_OUTOFMEMORY;
    } catch (...) {
        snapshot = {};
        return E_FAIL;
    }
}

bool LoopbackSpectrumAnalyzer::running() const noexcept {
    return impl_ != nullptr &&
        impl_->running_state.load(std::memory_order_acquire);
}

}  // namespace vad::audio
