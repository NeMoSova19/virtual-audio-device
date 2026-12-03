#include <Windows.h>

#include <vad/audio_engine.hpp>

#include "audio_ring_buffer.hpp"
#include "spectrum_fft.hpp"
#include "wav_file_writer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>

namespace {

int failures = 0;

void expect(const bool condition, const wchar_t* const message) {
    if (!condition) {
        std::wcerr << L"FAILED: " << message << L'\n';
        ++failures;
    }
}

void wav_writer_contract() {
    wchar_t temp_directory[MAX_PATH]{};
    wchar_t output[MAX_PATH]{};
    const DWORD length = GetTempPathW(MAX_PATH, temp_directory);
    if (length == 0 || length >= MAX_PATH ||
        !GetTempFileNameW(temp_directory, L"vad", 0, output)) {
        expect(false, L"WAV test creates a temporary path");
        return;
    }
    WAVEFORMATEX format{WAVE_FORMAT_PCM, 1, 8'000, 8'000, 1, 8, 0};
    {
        vad::audio::detail::WavFileWriter writer;
        expect(writer.open(output, &format) == HRESULT_FROM_WIN32(ERROR_FILE_EXISTS),
            L"WAV writer preserves existing files");
        if (!DeleteFileW(output)) {
            expect(false, L"WAV test frees its temporary file name");
            return;
        }
        expect(SUCCEEDED(writer.open(output, &format)), L"WAV writer opens a new file");
        expect(writer.write_audio(nullptr, std::numeric_limits<std::uint32_t>::max(), true) ==
            HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE), L"RIFF limit includes headers and padding");
        const BYTE sample = 128;
        expect(SUCCEEDED(writer.write_audio(&sample, 1, false)), L"WAV writer appends a sample");
        expect(SUCCEEDED(writer.finalize()), L"WAV writer finalizes an odd-byte data chunk");
    }
    const HANDLE file = CreateFileW(
        output, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        std::array<BYTE, 47> bytes{};
        DWORD read = 0;
        expect(ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr) &&
            read == 46 && bytes[4] == 38 && bytes[40] == 1 && bytes[44] == 128 && bytes[45] == 0,
            L"WAV padding contributes to RIFF length but not data chunk length");
        CloseHandle(file);
    } else {
        expect(false, L"WAV test can read the finalized file");
    }
    expect(DeleteFileW(output) != FALSE, L"WAV test removes its own fixture");
}

}  // namespace

int wmain() {
    wav_writer_contract();
    vad::audio::BaselineReport report;
    expect(
        vad::audio::run_default_loopback_baseline(0, report) == E_INVALIDARG,
        L"zero duration is rejected before WASAPI initialization");
    expect(
        vad::audio::run_default_loopback_baseline(
            vad::audio::maximum_probe_duration_ms + 1,
            report) == E_INVALIDARG,
        L"duration above the safety limit is rejected");

    vad::audio::RecordingOptions recording_options;
    vad::audio::RecordingReport recording_report;
    recording_options.duration_ms = 1'000;
    expect(
        vad::audio::record_loopback_to_wav(recording_options, recording_report) ==
            E_INVALIDARG,
        L"recording without an output path is rejected before creating a file");
    recording_options.output_path = L"must-not-be-created.wav";
    recording_options.duration_ms = 0;
    expect(
        vad::audio::record_loopback_to_wav(recording_options, recording_report) ==
            E_INVALIDARG,
        L"recording with zero duration is rejected before creating a file");

    vad::audio::LoopbackRecordingSession session;
    vad::audio::ContinuousRecordingOptions continuous_options;
    expect(
        session.start(continuous_options) == E_INVALIDARG,
        L"continuous recording without an output path is rejected");
    expect(
        FAILED(session.pause()),
        L"an idle continuous recording cannot be paused");
    expect(
        session.stop(recording_report) == S_FALSE,
        L"stopping an idle continuous recording is a no-op");

    vad::audio::LoopbackSpectrumAnalyzer analyzer;
    vad::audio::SpectrumSnapshot spectrum_snapshot;
    expect(
        analyzer.start(L"", 0) == E_INVALIDARG,
        L"spectrum analyzer rejects an invalid band count");
    expect(
        SUCCEEDED(analyzer.get_snapshot(spectrum_snapshot)) &&
            spectrum_snapshot.result == E_PENDING,
        L"idle spectrum analyzer exposes a pending empty snapshot");
    analyzer.stop();

    vad::audio::detail::AudioRingBuffer ring;
    expect(
        ring.initialize(0, 2) == E_INVALIDARG,
        L"ring buffer rejects zero capacity");
    expect(
        SUCCEEDED(ring.initialize(4, 2)),
        L"ring buffer initializes");
    const std::array<BYTE, 6> first_frames{1, 2, 3, 4, 5, 6};
    auto push_result = ring.push(first_frames.data(), 3, false);
    expect(
        push_result.written_frames == 3 && push_result.dropped_frames == 0,
        L"ring buffer accepts frames without overflow");
    std::array<BYTE, 8> popped{};
    expect(
        ring.pop(popped.data(), 2) == 2 &&
            popped[0] == 1 && popped[1] == 2 &&
            popped[2] == 3 && popped[3] == 4,
        L"ring buffer pops frames in FIFO order");

    const std::array<BYTE, 6> wrapped_frames{7, 8, 9, 10, 11, 12};
    push_result = ring.push(wrapped_frames.data(), 3, false);
    expect(
        push_result.dropped_frames == 0 && ring.size_frames() == 4,
        L"ring buffer writes across its wrap boundary");
    popped.fill(0);
    expect(
        ring.pop(popped.data(), 4) == 4 &&
            popped == std::array<BYTE, 8>{5, 6, 7, 8, 9, 10, 11, 12},
        L"wrapped ring buffer data preserves FIFO order");

    expect(
        SUCCEEDED(ring.initialize(3, 1)),
        L"ring buffer can be reinitialized");
    const std::array<BYTE, 5> overflowing_frames{1, 2, 3, 4, 5};
    push_result = ring.push(overflowing_frames.data(), 5, false);
    std::array<BYTE, 3> newest{};
    expect(
        push_result.written_frames == 3 && push_result.dropped_frames == 2 &&
            ring.pop(newest.data(), 3) == 3 &&
            newest == std::array<BYTE, 3>{3, 4, 5},
        L"overflow keeps the newest audio frames");

    expect(
        SUCCEEDED(ring.initialize(2, 2)) &&
            ring.push(nullptr, 2, true).written_frames == 2,
        L"ring buffer accepts explicit silence");
    std::array<BYTE, 4> silence{1, 1, 1, 1};
    expect(
        ring.pop(silence.data(), 2) == 2 &&
            silence == std::array<BYTE, 4>{0, 0, 0, 0},
        L"explicit silence is zero-filled");

    vad::audio::detail::SpectrumFft spectrum;
    expect(
        spectrum.initialize(0, vad::audio::default_spectrum_band_count) ==
            E_INVALIDARG,
        L"FFT rejects an invalid sample rate");
    expect(
        SUCCEEDED(spectrum.initialize(
            48'000,
            vad::audio::default_spectrum_band_count)),
        L"FFT initializes with the production band count for a 48 kHz stream");
    expect(
        vad::audio::default_spectrum_band_count == 96,
        L"the production analyzer exposes 96 logarithmic bands");
    bool spectrum_ready = false;
    constexpr float test_frequency = 1'000.0F;
    for (std::uint32_t index = 0;
         index < vad::audio::detail::SpectrumFft::frame_size;
         ++index) {
        const float sample = 0.5F * std::sin(
            2.0F * std::numbers::pi_v<float> * test_frequency *
            static_cast<float>(index) / 48'000.0F);
        spectrum_ready = spectrum.push(sample) || spectrum_ready;
    }
    const auto spectrum_levels = spectrum.levels();
    const auto dominant = static_cast<std::uint32_t>(std::distance(
        spectrum_levels.begin(),
        std::max_element(spectrum_levels.begin(), spectrum_levels.end())));
    const float dominant_frequency = spectrum.band_center_frequency(dominant);
    expect(spectrum_ready, L"FFT publishes a complete spectrum frame");
    expect(
        std::abs(dominant_frequency - test_frequency) < 250.0F,
        L"FFT identifies a 1 kHz test tone in the expected logarithmic band");

    vad::audio::detail::SpectrumFft high_frequency_spectrum;
    expect(
        vad::audio::detail::SpectrumFft::frame_size <= 8'192 &&
            vad::audio::detail::SpectrumFft::hop_size <= 2'048 &&
            SUCCEEDED(high_frequency_spectrum.initialize(
                96'000,
                vad::audio::default_spectrum_band_count)),
        L"FFT uses a responsive production window at 96 kHz");
    constexpr float high_test_frequency = 8'000.0F;
    for (std::uint32_t index = 0;
         index < vad::audio::detail::SpectrumFft::frame_size;
         ++index) {
        const float sample = 0.4F * std::sin(
            2.0F * std::numbers::pi_v<float> * high_test_frequency *
            static_cast<float>(index) / 96'000.0F);
        static_cast<void>(high_frequency_spectrum.push(sample));
    }
    const auto high_levels = high_frequency_spectrum.levels();
    const auto high_dominant = static_cast<std::uint32_t>(std::distance(
        high_levels.begin(),
        std::max_element(high_levels.begin(), high_levels.end())));
    const float high_dominant_frequency =
        high_frequency_spectrum.band_center_frequency(high_dominant);
    expect(
        *std::max_element(high_levels.begin(), high_levels.end()) > 0.5F &&
            std::abs(high_dominant_frequency - high_test_frequency) < 1'000.0F,
        L"FFT keeps frequencies above 1 kHz visible in the analyzer");
    bool fast_update_ready = false;
    for (std::uint32_t index = vad::audio::detail::SpectrumFft::frame_size;
         index < vad::audio::detail::SpectrumFft::frame_size +
             vad::audio::detail::SpectrumFft::hop_size;
         ++index) {
        const float sample = 0.4F * std::sin(
            2.0F * std::numbers::pi_v<float> * high_test_frequency *
            static_cast<float>(index) / 96'000.0F);
        fast_update_ready = high_frequency_spectrum.push(sample) ||
            fast_update_ready;
    }
    expect(
        fast_update_ready,
        L"FFT publishes the next visual frame after one short hop");

    vad::audio::detail::SpectrumFft quiet_spectrum;
    vad::audio::detail::SpectrumFft loud_spectrum;
    expect(
        SUCCEEDED(quiet_spectrum.initialize(
            48'000,
            vad::audio::default_spectrum_band_count)) &&
            SUCCEEDED(loud_spectrum.initialize(
                48'000,
                vad::audio::default_spectrum_band_count)),
        L"adaptive FFT test analyzers initialize");
    for (std::uint32_t index = 0;
         index < vad::audio::detail::SpectrumFft::frame_size;
         ++index) {
        const float phase =
            2.0F * std::numbers::pi_v<float> * test_frequency *
            static_cast<float>(index) / 48'000.0F;
        static_cast<void>(quiet_spectrum.push(0.002F * std::sin(phase)));
        static_cast<void>(loud_spectrum.push(0.8F * std::sin(phase)));
    }
    const float quiet_peak = *std::max_element(
        quiet_spectrum.levels().begin(),
        quiet_spectrum.levels().end());
    const float loud_peak = *std::max_element(
        loud_spectrum.levels().begin(),
        loud_spectrum.levels().end());
    if (!(quiet_peak > 0.5F && loud_peak > 0.5F &&
          std::abs(quiet_peak - loud_peak) < 0.2F)) {
        std::wcerr << L"Adaptive FFT peaks: quiet=" << quiet_peak
                   << L", loud=" << loud_peak << L'\n';
    }
    expect(
        quiet_peak > 0.5F && loud_peak > 0.5F,
        L"adaptive display keeps quiet and loud tones visible");
    expect(
        std::abs(quiet_peak - loud_peak) < 0.2F,
        L"adaptive display normalizes visual height without changing audio");

    vad::audio::detail::SpectrumFft detailed_spectrum;
    expect(
        vad::audio::detail::SpectrumFft::frame_size <= 8'192 &&
            SUCCEEDED(detailed_spectrum.initialize(
                96'000,
                vad::audio::default_spectrum_band_count)),
        L"fractional bands initialize with the responsive FFT window");
    std::uint32_t random_state = 0x5A17'B4C3U;
    for (std::uint32_t index = 0;
         index < vad::audio::detail::SpectrumFft::frame_size;
         ++index) {
        random_state = random_state * 1'664'525U + 1'013'904'223U;
        const float sample =
            (static_cast<float>(random_state >> 8) / 8'388'607.5F - 1.0F) *
            0.2F;
        static_cast<void>(detailed_spectrum.push(sample));
    }
    const auto detailed_levels = detailed_spectrum.levels();
    std::uint32_t equal_run = 1;
    std::uint32_t longest_equal_run = 1;
    const auto inspected_bands = std::min<std::size_t>(24, detailed_levels.size());
    for (std::size_t band = 1; band < inspected_bands; ++band) {
        if (std::abs(detailed_levels[band] - detailed_levels[band - 1]) <
            0.000'01F) {
            ++equal_run;
            longest_equal_run = std::max(longest_equal_run, equal_run);
        } else {
            equal_run = 1;
        }
    }
    expect(
        longest_equal_run <= 2,
        L"low-frequency bands do not collapse into repeated four-to-six bar groups");

    vad::audio::LoopbackMetrics metrics;
    expect(!vad::audio::loopback_is_stable(metrics), L"empty metrics are not stable");

    metrics.packets = 1;
    metrics.frames = 480;
    expect(vad::audio::loopback_is_stable(metrics), L"clean metrics are stable");

    metrics.runtime_discontinuities = 1;
    expect(
        !vad::audio::loopback_is_stable(metrics),
        L"runtime discontinuity makes metrics unstable");

    metrics.runtime_discontinuities = 0;
    metrics.timestamp_errors = 1;
    expect(
        !vad::audio::loopback_is_stable(metrics),
        L"timestamp error makes metrics unstable");

    if (failures != 0) {
        std::wcerr << failures << L" audio engine test(s) failed.\n";
        return 1;
    }

    std::wcout << L"All audio engine contract tests passed.\n";
    return 0;
}
