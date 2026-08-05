#include <Windows.h>

#include <vad/audio_engine.hpp>

#include <fcntl.h>
#include <io.h>

#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>

namespace {

constexpr std::uint32_t default_duration_ms = 2'000;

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

void print_format(
    const wchar_t* const prefix,
    const vad::audio::AudioFormat& format) {
    std::wcout << prefix << L"_channels=" << format.channels << L'\n';
    std::wcout << prefix << L"_sample_rate=" << format.sample_rate << L'\n';
    std::wcout << prefix << L"_bits_per_sample=" << format.bits_per_sample << L'\n';
    std::wcout << prefix << L"_valid_bits_per_sample="
               << format.valid_bits_per_sample << L'\n';
    std::wcout << prefix << L"_block_align=" << format.block_align << L'\n';
    std::wcout << prefix << L"_float=" << std::boolalpha << format.ieee_float << L'\n';
}

bool parse_duration(
    const std::wstring_view argument,
    std::uint32_t& duration_ms) {
    constexpr std::wstring_view prefix = L"--duration-ms=";
    if (!argument.starts_with(prefix)) {
        return false;
    }

    const std::wstring value{argument.substr(prefix.size())};
    wchar_t* end = nullptr;
    const unsigned long parsed = wcstoul(value.c_str(), &end, 10);
    if (end == value.c_str() ||
        *end != L'\0' ||
        parsed < vad::audio::minimum_probe_duration_ms ||
        parsed > vad::audio::maximum_probe_duration_ms) {
        return false;
    }
    duration_ms = static_cast<std::uint32_t>(parsed);
    return true;
}

}  // namespace

int wmain(const int argc, wchar_t* const argv[]) {
    static_cast<void>(_setmode(_fileno(stdout), _O_U8TEXT));
    static_cast<void>(_setmode(_fileno(stderr), _O_U8TEXT));

    std::uint32_t duration_ms = default_duration_ms;
    if (argc > 2 || (argc == 2 && !parse_duration(argv[1], duration_ms))) {
        std::wcerr << L"Usage: WasapiLoopbackProbe [--duration-ms=1..60000]\n";
        return 64;
    }

    vad::audio::BaselineReport report;
    const HRESULT result = vad::audio::run_default_loopback_baseline(duration_ms, report);
    if (FAILED(result)) {
        print_hresult(L"hresult", result);
        return 1;
    }

    std::wcout << L"audio_client_interface=IAudioClient3\n";
    std::wcout << L"active_render_endpoints=" << report.active_endpoints.size() << L'\n';
    for (std::size_t index = 0; index < report.active_endpoints.size(); ++index) {
        const auto& endpoint = report.active_endpoints[index];
        std::wcout << L"endpoint[" << index << L"].default=" << std::boolalpha
                   << endpoint.is_default << L'\n';
        std::wcout << L"endpoint[" << index << L"].name=" << endpoint.name << L'\n';
        std::wcout << L"endpoint[" << index << L"].id=" << endpoint.id << L'\n';
    }

    std::wcout << L"selected_name=" << report.selected_endpoint.name << L'\n';
    std::wcout << L"selected_id=" << report.selected_endpoint.id << L'\n';
    print_format(L"mix", report.mix_format);

    print_hresult(L"target_96k_float_hresult", report.target_96k_float.result);
    std::wcout << L"target_96k_float_exact=" << std::boolalpha
               << report.target_96k_float.exact << L'\n';
    if (report.target_96k_float.has_closest) {
        print_format(L"closest", report.target_96k_float.closest);
    }

    std::wcout << L"engine_period_default_frames="
               << report.engine_period.default_frames << L'\n';
    std::wcout << L"engine_period_fundamental_frames="
               << report.engine_period.fundamental_frames << L'\n';
    std::wcout << L"engine_period_minimum_frames="
               << report.engine_period.minimum_frames << L'\n';
    std::wcout << L"engine_period_maximum_frames="
               << report.engine_period.maximum_frames << L'\n';
    std::wcout << L"engine_period_current_frames="
               << report.engine_period.current_frames << L'\n';
    std::wcout << L"engine_period_selected_frames="
               << report.engine_period.selected_frames << L'\n';

    const auto& metrics = report.loopback;
    std::wcout << L"loopback_duration_ms=" << metrics.duration_ms << L'\n';
    std::wcout << L"loopback_buffer_frames=" << metrics.buffer_frames << L'\n';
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
    return vad::audio::loopback_is_stable(metrics) ? 0 : 3;
}
