#include "spectrum_fft.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

namespace vad::audio::detail {
namespace {

constexpr float minimum_frequency = 35.0F;
constexpr float maximum_frequency = 20'000.0F;
constexpr float minimum_decibels = -80.0F;
constexpr float analyzer_noise_floor_db = -78.0F;
constexpr float analyzer_dynamic_range_db = 54.0F;
constexpr float analyzer_minimum_reference_db = -66.0F;
constexpr float analyzer_maximum_reference_db = -1.0F;
constexpr float analyzer_headroom_db = 3.0F;

float clamp_sample(const float value) noexcept {
    return std::clamp(value, -1.0F, 1.0F);
}

}  // namespace

HRESULT SpectrumFft::initialize(
    const std::uint32_t sample_rate,
    const std::uint32_t band_count) noexcept {
    if (sample_rate < 8'000 || band_count < 8 || band_count > 128) {
        return E_INVALIDARG;
    }

    try {
        samples_.assign(frame_size, 0.0F);
        window_.resize(frame_size);
        fft_.assign(frame_size, {});
        band_decibels_.assign(band_count, minimum_decibels);
        levels_.assign(band_count, 0.0F);
    } catch (...) {
        samples_.clear();
        window_.clear();
        fft_.clear();
        band_decibels_.clear();
        levels_.clear();
        return E_OUTOFMEMORY;
    }

    for (std::uint32_t index = 0; index < frame_size; ++index) {
        window_[index] = 0.5F - 0.5F * std::cos(
            2.0F * std::numbers::pi_v<float> * static_cast<float>(index) /
            static_cast<float>(frame_size - 1));
    }
    sample_rate_ = sample_rate;
    band_count_ = band_count;
    sample_count_ = 0;
    adaptive_reference_db_ = -18.0F;
    adaptive_reference_initialized_ = false;
    return S_OK;
}

bool SpectrumFft::push(const float mono_sample) noexcept {
    if (sample_count_ >= samples_.size() || samples_.empty()) {
        return false;
    }
    samples_[sample_count_++] = clamp_sample(mono_sample);
    if (sample_count_ != frame_size) {
        return false;
    }

    process_frame();
    constexpr std::uint32_t retained_sample_count = frame_size - hop_size;
    std::memmove(
        samples_.data(),
        samples_.data() + hop_size,
        static_cast<std::size_t>(retained_sample_count) * sizeof(float));
    sample_count_ = retained_sample_count;
    return true;
}

void SpectrumFft::decay(const float factor) noexcept {
    const float clamped_factor = std::clamp(factor, 0.0F, 1.0F);
    for (float& level : levels_) {
        level *= clamped_factor;
    }
}

std::span<const float> SpectrumFft::levels() const noexcept {
    return levels_;
}

float SpectrumFft::band_center_frequency(const std::uint32_t band) const noexcept {
    if (band >= band_count_ || sample_rate_ == 0) {
        return 0.0F;
    }
    const float upper = std::min(
        maximum_frequency,
        static_cast<float>(sample_rate_) * 0.5F);
    const float position = (static_cast<float>(band) + 0.5F) /
        static_cast<float>(band_count_);
    return minimum_frequency * std::pow(upper / minimum_frequency, position);
}

void SpectrumFft::process_frame() noexcept {
    for (std::uint32_t index = 0; index < frame_size; ++index) {
        fft_[index] = std::complex<float>{samples_[index] * window_[index], 0.0F};
    }

    for (std::uint32_t index = 1, reversed = 0; index < frame_size; ++index) {
        std::uint32_t bit = frame_size >> 1;
        for (; (reversed & bit) != 0; bit >>= 1) {
            reversed ^= bit;
        }
        reversed ^= bit;
        if (index < reversed) {
            std::swap(fft_[index], fft_[reversed]);
        }
    }

    for (std::uint32_t length = 2; length <= frame_size; length <<= 1) {
        const float angle = -2.0F * std::numbers::pi_v<float> /
            static_cast<float>(length);
        const std::complex<float> step{std::cos(angle), std::sin(angle)};
        for (std::uint32_t offset = 0; offset < frame_size; offset += length) {
            std::complex<float> phase{1.0F, 0.0F};
            const std::uint32_t half = length / 2;
            for (std::uint32_t index = 0; index < half; ++index) {
                const auto even = fft_[offset + index];
                const auto odd = fft_[offset + index + half] * phase;
                fft_[offset + index] = even + odd;
                fft_[offset + index + half] = even - odd;
                phase *= step;
            }
        }
    }

    const float nyquist = static_cast<float>(sample_rate_) * 0.5F;
    const float upper = std::min(maximum_frequency, nyquist);
    const float bin_width = static_cast<float>(sample_rate_) /
        static_cast<float>(frame_size);
    constexpr float magnitude_scale = 2.0F /
        static_cast<float>(frame_size);
    float frame_peak_db = minimum_decibels;
    for (std::uint32_t band = 0; band < band_count_; ++band) {
        const float lower_position = static_cast<float>(band) /
            static_cast<float>(band_count_);
        const float upper_position = static_cast<float>(band + 1) /
            static_cast<float>(band_count_);
        const float lower_frequency = minimum_frequency *
            std::pow(upper / minimum_frequency, lower_position);
        const float upper_frequency = minimum_frequency *
            std::pow(upper / minimum_frequency, upper_position);
        const std::uint32_t first_bin = std::max<std::uint32_t>(
            1,
            static_cast<std::uint32_t>(std::floor(
                lower_frequency / bin_width - 0.5F)));
        const std::uint32_t last_bin = std::min<std::uint32_t>(
            frame_size / 2,
            static_cast<std::uint32_t>(std::ceil(
                upper_frequency / bin_width + 0.5F)));

        float weighted_peak = 0.0F;
        for (std::uint32_t bin = first_bin; bin <= last_bin; ++bin) {
            const float center_frequency = static_cast<float>(bin) * bin_width;
            const float bin_lower_frequency = center_frequency - bin_width * 0.5F;
            const float bin_upper_frequency = center_frequency + bin_width * 0.5F;
            const float overlap = std::max(
                0.0F,
                std::min(upper_frequency, bin_upper_frequency) -
                    std::max(lower_frequency, bin_lower_frequency));
            if (overlap <= 0.0F) {
                continue;
            }
            const float magnitude = std::abs(fft_[bin]) * magnitude_scale;
            const float overlap_ratio = std::clamp(
                overlap / bin_width,
                0.0F,
                1.0F);
            weighted_peak = std::max(
                weighted_peak,
                magnitude * std::sqrt(overlap_ratio));
        }
        const float decibels = std::max(
            minimum_decibels,
            20.0F * std::log10(std::max(weighted_peak, 0.000'000'1F)));
        band_decibels_[band] = decibels;
        frame_peak_db = std::max(frame_peak_db, decibels);
    }

    if (frame_peak_db > analyzer_noise_floor_db) {
        const float target_reference = std::clamp(
            frame_peak_db + analyzer_headroom_db,
            analyzer_minimum_reference_db,
            analyzer_maximum_reference_db);
        if (!adaptive_reference_initialized_) {
            adaptive_reference_db_ = target_reference;
            adaptive_reference_initialized_ = true;
        } else {
            const float response = target_reference > adaptive_reference_db_
                ? 0.45F
                : 0.035F;
            adaptive_reference_db_ +=
                (target_reference - adaptive_reference_db_) * response;
        }
    }

    const float visual_floor_db = std::max(
        analyzer_noise_floor_db,
        adaptive_reference_db_ - analyzer_dynamic_range_db);
    const float visual_range_db = std::max(
        1.0F,
        adaptive_reference_db_ - visual_floor_db);
    for (std::uint32_t band = 0; band < band_count_; ++band) {
        const float decibels = band_decibels_[band];
        const float normalized = std::clamp(
            (decibels - visual_floor_db) / visual_range_db,
            0.0F,
            1.0F);
        const float smoothing = normalized > levels_[band] ? 0.68F : 0.18F;
        levels_[band] += (normalized - levels_[band]) * smoothing;
    }
}

}  // namespace vad::audio::detail
