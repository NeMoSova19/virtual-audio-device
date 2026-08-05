#pragma once

#include <Windows.h>
#include <mmreg.h>

#include <cstdint>

namespace vad::audio::detail {

class WavFileWriter final {
public:
    WavFileWriter() = default;
    ~WavFileWriter();

    WavFileWriter(const WavFileWriter&) = delete;
    WavFileWriter& operator=(const WavFileWriter&) = delete;

    [[nodiscard]] HRESULT open(
        PCWSTR path,
        const WAVEFORMATEX* format) noexcept;
    [[nodiscard]] HRESULT write_audio(
        const BYTE* data,
        std::uint32_t byte_count,
        bool silent) noexcept;
    [[nodiscard]] HRESULT finalize() noexcept;

    [[nodiscard]] std::uint64_t data_bytes() const noexcept;

private:
    [[nodiscard]] HRESULT write_all(
        const void* data,
        std::uint32_t byte_count) noexcept;
    [[nodiscard]] HRESULT write_u32(std::uint32_t value) noexcept;
    [[nodiscard]] HRESULT seek(std::uint64_t position) noexcept;
    void close() noexcept;

    HANDLE file_{INVALID_HANDLE_VALUE};
    std::uint64_t riff_size_offset_{0};
    std::uint64_t data_size_offset_{0};
    std::uint64_t data_bytes_{0};
    bool finalized_{false};
};

}  // namespace vad::audio::detail
