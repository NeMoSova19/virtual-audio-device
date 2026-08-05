#pragma once

#include <Windows.h>

#include <cstdint>
#include <vector>

namespace vad::audio::detail {

struct RingPushResult final {
    std::uint32_t written_frames{0};
    std::uint32_t dropped_frames{0};
};

class AudioRingBuffer final {
public:
    [[nodiscard]] HRESULT initialize(
        std::uint32_t capacity_frames,
        std::uint16_t block_align) noexcept;

    [[nodiscard]] RingPushResult push(
        const BYTE* data,
        std::uint32_t frames,
        bool silent) noexcept;
    [[nodiscard]] std::uint32_t pop(
        BYTE* destination,
        std::uint32_t maximum_frames) noexcept;

    [[nodiscard]] std::uint32_t size_frames() const noexcept;
    [[nodiscard]] std::uint32_t capacity_frames() const noexcept;
    [[nodiscard]] std::uint16_t block_align() const noexcept;

private:
    void discard(std::uint32_t frames) noexcept;
    void write_frames(
        const BYTE* data,
        std::uint32_t frames,
        bool silent) noexcept;

    std::vector<BYTE> storage_;
    std::uint32_t capacity_frames_{0};
    std::uint16_t block_align_{0};
    std::uint32_t read_frame_{0};
    std::uint32_t write_frame_{0};
    std::uint32_t size_frames_{0};
};

}  // namespace vad::audio::detail
