#include <Windows.h>

#include <vad/audio_engine.hpp>

#include <fcntl.h>
#include <io.h>

#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::uint32_t default_duration_ms = 10'000;

void print_hresult(const HRESULT result) {
    std::wcerr
        << L"hresult=0x"
        << std::uppercase
        << std::hex
        << std::setfill(L'0')
        << std::setw(8)
        << static_cast<std::uint32_t>(result)
        << std::dec
        << L'\n';
}

bool parse_duration(
    const std::wstring_view value,
    std::uint32_t& duration_ms) {
    if (value.empty()) {
        return false;
    }

    const std::wstring owned_value{value};
    wchar_t* end = nullptr;
    const unsigned long parsed = wcstoul(owned_value.c_str(), &end, 10);
    if (end == owned_value.c_str() ||
        *end != L'\0' ||
        parsed < vad::audio::minimum_probe_duration_ms ||
        parsed > vad::audio::maximum_probe_duration_ms) {
        return false;
    }
    duration_ms = static_cast<std::uint32_t>(parsed);
    return true;
}

void print_usage() {
    std::wcout
        << L"Usage:\n"
        << L"  LoopbackRecorder --list\n"
        << L"  LoopbackRecorder --output=<path.wav> [--duration-ms=10000] "
           L"[--endpoint-id=<MMDevice id>]\n";
}

int list_endpoints() {
    std::vector<vad::audio::RenderEndpoint> endpoints;
    const HRESULT result = vad::audio::enumerate_active_render_endpoints(endpoints);
    if (FAILED(result)) {
        print_hresult(result);
        return 1;
    }

    std::wcout << L"active_render_endpoints=" << endpoints.size() << L'\n';
    for (std::size_t index = 0; index < endpoints.size(); ++index) {
        const auto& endpoint = endpoints[index];
        std::wcout << L"endpoint[" << index << L"].default=" << std::boolalpha
                   << endpoint.is_default << L'\n';
        std::wcout << L"endpoint[" << index << L"].name=" << endpoint.name << L'\n';
        std::wcout << L"endpoint[" << index << L"].id=" << endpoint.id << L'\n';
    }
    return 0;
}

int record(const vad::audio::RecordingOptions& options) {
    vad::audio::RecordingReport report;
    const HRESULT result = vad::audio::record_loopback_to_wav(options, report);
    if (FAILED(result)) {
        print_hresult(result);
        return 1;
    }

    std::wcout << L"source_name=" << report.source_endpoint.name << L'\n';
    std::wcout << L"source_id=" << report.source_endpoint.id << L'\n';
    std::wcout << L"source_default=" << std::boolalpha
               << report.source_endpoint.is_default << L'\n';
    std::wcout << L"format_channels=" << report.file_format.channels << L'\n';
    std::wcout << L"format_sample_rate=" << report.file_format.sample_rate << L'\n';
    std::wcout << L"format_bits_per_sample="
               << report.file_format.bits_per_sample << L'\n';
    std::wcout << L"format_float=" << std::boolalpha
               << report.file_format.ieee_float << L'\n';
    std::wcout << L"packets=" << report.loopback.packets << L'\n';
    std::wcout << L"frames=" << report.loopback.frames << L'\n';
    std::wcout << L"silent_frames=" << report.loopback.silent_frames << L'\n';
    std::wcout << L"runtime_discontinuities="
               << report.loopback.runtime_discontinuities << L'\n';
    std::wcout << L"timestamp_errors=" << report.loopback.timestamp_errors << L'\n';
    std::wcout << L"data_bytes=" << report.data_bytes << L'\n';
    std::wcout << L"output=" << options.output_path << L'\n';

    return vad::audio::loopback_is_stable(report.loopback) ? 0 : 2;
}

}  // namespace

int wmain(const int argc, wchar_t* const argv[]) {
    static_cast<void>(_setmode(_fileno(stdout), _O_U8TEXT));
    static_cast<void>(_setmode(_fileno(stderr), _O_U8TEXT));

    if (argc == 2 && std::wstring_view{argv[1]} == L"--list") {
        return list_endpoints();
    }

    vad::audio::RecordingOptions options;
    options.duration_ms = default_duration_ms;
    bool invalid_argument = false;

    constexpr std::wstring_view output_prefix = L"--output=";
    constexpr std::wstring_view duration_prefix = L"--duration-ms=";
    constexpr std::wstring_view endpoint_prefix = L"--endpoint-id=";

    for (int index = 1; index < argc; ++index) {
        const std::wstring_view argument{argv[index]};
        if (argument.starts_with(output_prefix)) {
            options.output_path = argument.substr(output_prefix.size());
        } else if (argument.starts_with(duration_prefix)) {
            invalid_argument = !parse_duration(
                argument.substr(duration_prefix.size()),
                options.duration_ms);
        } else if (argument.starts_with(endpoint_prefix)) {
            options.source_endpoint_id = argument.substr(endpoint_prefix.size());
        } else {
            invalid_argument = true;
        }
    }

    if (invalid_argument || options.output_path.empty()) {
        print_usage();
        return 64;
    }
    return record(options);
}
