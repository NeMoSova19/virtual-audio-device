#pragma once

#include <Windows.h>

#include <complex>
#include <cstdint>
#include <span>
#include <vector>

namespace vad::audio::detail {

class SpectrumFft final {
public:
    static constexpr std::uint32_t frame_size = 2'048;
    static constexpr std::uint32_t hop_size = frame_size / 2;

    [[nodiscard]] HRESULT initialize(
        std::uint32_t sample_rate,
        std::uint32_t band_count) noexcept;

    // Returns true whenever a new spectrum frame is available.
    [[nodiscard]] bool push(float mono_sample) noexcept;
    void decay(float factor) noexcept;

    [[nodiscard]] std::span<const float> levels() const noexcept;
    [[nodiscard]] float band_center_frequency(std::uint32_t band) const noexcept;

private:
    void process_frame() noexcept;

    std::uint32_t sample_rate_{0};
    std::uint32_t band_count_{0};
    std::uint32_t sample_count_{0};
    std::vector<float> samples_;
    std::vector<float> window_;
    std::vector<std::complex<float>> fft_;
    std::vector<float> band_decibels_;
    std::vector<float> levels_;
    float adaptive_reference_db_{-18.0F};
    bool adaptive_reference_initialized_{false};
};

}  // namespace vad::audio::detail
