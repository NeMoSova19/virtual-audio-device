#include <Windows.h>

#include <vad/audio_engine.hpp>

#include <iostream>

namespace {

int failures = 0;

void expect(const bool condition, const wchar_t* const message) {
    if (!condition) {
        std::wcerr << L"FAILED: " << message << L'\n';
        ++failures;
    }
}

}  // namespace

int wmain() {
    vad::audio::BaselineReport report;
    expect(
        vad::audio::run_default_loopback_baseline(0, report) == E_INVALIDARG,
        L"zero duration is rejected before WASAPI initialization");
    expect(
        vad::audio::run_default_loopback_baseline(
            vad::audio::maximum_probe_duration_ms + 1,
            report) == E_INVALIDARG,
        L"duration above the safety limit is rejected");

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
