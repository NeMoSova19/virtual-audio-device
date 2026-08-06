#pragma once

#include <Windows.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace vad::audio {

inline constexpr std::uint32_t minimum_probe_duration_ms = 1;
inline constexpr std::uint32_t maximum_probe_duration_ms = 60'000;
inline constexpr std::uint32_t default_spectrum_band_count = 48;

struct AudioFormat final {
    std::uint16_t channels{0};
    std::uint32_t sample_rate{0};
    std::uint16_t bits_per_sample{0};
    std::uint16_t valid_bits_per_sample{0};
    std::uint16_t block_align{0};
    bool ieee_float{false};
};

struct RenderEndpoint final {
    std::wstring id;
    std::wstring name;
    bool is_default{false};
    float peak_value{0.0F};
};

struct FormatSupport final {
    HRESULT result{E_PENDING};
    bool exact{false};
    bool has_closest{false};
    AudioFormat closest;
};

struct EnginePeriod final {
    std::uint32_t default_frames{0};
    std::uint32_t fundamental_frames{0};
    std::uint32_t minimum_frames{0};
    std::uint32_t maximum_frames{0};
    std::uint32_t current_frames{0};
    std::uint32_t selected_frames{0};
};

struct LoopbackMetrics final {
    std::uint32_t duration_ms{0};
    std::uint32_t buffer_frames{0};
    std::uint64_t packets{0};
    std::uint64_t frames{0};
    std::uint64_t silent_frames{0};
    std::uint64_t startup_discontinuities{0};
    std::uint64_t runtime_discontinuities{0};
    std::uint64_t timestamp_errors{0};
};

struct BaselineReport final {
    std::vector<RenderEndpoint> active_endpoints;
    RenderEndpoint selected_endpoint;
    AudioFormat mix_format;
    FormatSupport target_96k_float;
    EnginePeriod engine_period;
    LoopbackMetrics loopback;
};

struct RecordingOptions final {
    // Empty endpoint ID selects the current default eConsole render endpoint.
    std::wstring source_endpoint_id;
    std::wstring output_path;
    std::uint32_t duration_ms{0};
};

struct RecordingReport final {
    RenderEndpoint source_endpoint;
    AudioFormat file_format;
    LoopbackMetrics loopback;
    std::uint64_t data_bytes{0};
    std::uint64_t paused_frames{0};
};

struct ContinuousRecordingOptions final {
    // Empty endpoint ID selects the current default eConsole render endpoint.
    std::wstring source_endpoint_id;
    std::wstring output_path;
};

enum class RecordingSessionState : std::uint8_t {
    idle,
    starting,
    recording,
    paused,
    stopping,
    completed,
    faulted,
};

class LoopbackRecordingSession final {
public:
    LoopbackRecordingSession();
    ~LoopbackRecordingSession();

    LoopbackRecordingSession(const LoopbackRecordingSession&) = delete;
    LoopbackRecordingSession& operator=(const LoopbackRecordingSession&) = delete;

    [[nodiscard]] HRESULT start(
        const ContinuousRecordingOptions& options) noexcept;
    [[nodiscard]] HRESULT pause() noexcept;
    [[nodiscard]] HRESULT resume() noexcept;
    [[nodiscard]] HRESULT stop(RecordingReport& report) noexcept;
    [[nodiscard]] RecordingSessionState state() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

struct SpectrumSnapshot final {
    HRESULT result{E_PENDING};
    std::uint32_t sample_rate{0};
    bool running{false};
    std::vector<float> levels;
};

class LoopbackSpectrumAnalyzer final {
public:
    LoopbackSpectrumAnalyzer();
    ~LoopbackSpectrumAnalyzer();

    LoopbackSpectrumAnalyzer(const LoopbackSpectrumAnalyzer&) = delete;
    LoopbackSpectrumAnalyzer& operator=(const LoopbackSpectrumAnalyzer&) = delete;

    [[nodiscard]] HRESULT start(
        const std::wstring& source_endpoint_id,
        std::uint32_t band_count = default_spectrum_band_count) noexcept;
    void stop() noexcept;
    [[nodiscard]] HRESULT get_snapshot(SpectrumSnapshot& snapshot) const noexcept;
    [[nodiscard]] bool running() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

[[nodiscard]] HRESULT enumerate_active_render_endpoints(
    std::vector<RenderEndpoint>& endpoints) noexcept;

[[nodiscard]] HRESULT record_loopback_to_wav(
    const RecordingOptions& options,
    RecordingReport& report) noexcept;

[[nodiscard]] HRESULT run_default_loopback_baseline(
    std::uint32_t duration_ms,
    BaselineReport& report) noexcept;

[[nodiscard]] bool loopback_is_stable(const LoopbackMetrics& metrics) noexcept;

}  // namespace vad::audio
