#include "wav_file_writer.hpp"

#include <array>
#include <cstddef>
#include <limits>

namespace vad::audio::detail {
namespace {

constexpr std::array<char, 4> riff_id{'R', 'I', 'F', 'F'};
constexpr std::array<char, 4> wave_id{'W', 'A', 'V', 'E'};
constexpr std::array<char, 4> format_id{'f', 'm', 't', ' '};
constexpr std::array<char, 4> data_id{'d', 'a', 't', 'a'};
constexpr std::uint32_t wave_format_base_size = 16;
constexpr std::size_t silence_buffer_size = 4 * 1024;

}  // namespace

WavFileWriter::~WavFileWriter() {
    if (file_ != INVALID_HANDLE_VALUE && !finalized_) {
        static_cast<void>(finalize());
    }
    close();
}

HRESULT WavFileWriter::open(
    const PCWSTR path,
    const WAVEFORMATEX* const format) noexcept {
    if (path == nullptr || path[0] == L'\0' || format == nullptr ||
        format->nBlockAlign == 0 || format->nSamplesPerSec == 0) {
        return E_INVALIDARG;
    }
    if (file_ != INVALID_HANDLE_VALUE) {
        return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
    }

    file_ = CreateFileW(
        path,
        GENERIC_WRITE,
        FILE_SHARE_READ,
        nullptr,
        CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr);
    if (file_ == INVALID_HANDLE_VALUE) {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    const std::uint32_t format_size =
        format->cbSize == 0 &&
            (format->wFormatTag == WAVE_FORMAT_PCM ||
             format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT)
        ? wave_format_base_size
        : static_cast<std::uint32_t>(sizeof(WAVEFORMATEX) + format->cbSize);

    HRESULT result = write_all(riff_id.data(), static_cast<std::uint32_t>(riff_id.size()));
    riff_size_offset_ = 4;
    if (SUCCEEDED(result)) {
        result = write_u32(0);
    }
    if (SUCCEEDED(result)) {
        result = write_all(wave_id.data(), static_cast<std::uint32_t>(wave_id.size()));
    }
    if (SUCCEEDED(result)) {
        result = write_all(format_id.data(), static_cast<std::uint32_t>(format_id.size()));
    }
    if (SUCCEEDED(result)) {
        result = write_u32(format_size);
    }
    if (SUCCEEDED(result)) {
        result = write_all(format, format_size);
    }
    if (SUCCEEDED(result) && (format_size & 1U) != 0) {
        constexpr BYTE padding = 0;
        result = write_all(&padding, 1);
    }
    if (SUCCEEDED(result)) {
        result = write_all(data_id.data(), static_cast<std::uint32_t>(data_id.size()));
    }
    if (SUCCEEDED(result)) {
        LARGE_INTEGER position{};
        if (!SetFilePointerEx(file_, {}, &position, FILE_CURRENT)) {
            result = HRESULT_FROM_WIN32(GetLastError());
        } else {
            data_size_offset_ = static_cast<std::uint64_t>(position.QuadPart);
            result = write_u32(0);
        }
    }

    if (FAILED(result)) {
        close();
    }
    return result;
}

HRESULT WavFileWriter::write_audio(
    const BYTE* const data,
    const std::uint32_t byte_count,
    const bool silent) noexcept {
    if (file_ == INVALID_HANDLE_VALUE || finalized_) {
        return HRESULT_FROM_WIN32(ERROR_INVALID_STATE);
    }
    if (byte_count == 0) {
        return S_OK;
    }
    if (!silent && data == nullptr) {
        return E_POINTER;
    }
    const std::uint64_t total_data_bytes = data_bytes_ + byte_count;
    const std::uint64_t riff_size = data_size_offset_ + sizeof(std::uint32_t) - 8 +
        total_data_bytes + (total_data_bytes & 1U);
    if (riff_size > std::numeric_limits<std::uint32_t>::max()) {
        return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
    }

    HRESULT result = S_OK;
    if (silent) {
        constexpr std::array<BYTE, silence_buffer_size> silence{};
        std::uint32_t remaining = byte_count;
        while (remaining != 0 && SUCCEEDED(result)) {
            const auto chunk = static_cast<std::uint32_t>(
                remaining < silence.size() ? remaining : silence.size());
            result = write_all(silence.data(), chunk);
            remaining -= chunk;
        }
    } else {
        result = write_all(data, byte_count);
    }

    if (SUCCEEDED(result)) {
        data_bytes_ += byte_count;
    }
    return result;
}

HRESULT WavFileWriter::finalize() noexcept {
    if (file_ == INVALID_HANDLE_VALUE) {
        return HRESULT_FROM_WIN32(ERROR_INVALID_HANDLE);
    }
    if (finalized_) {
        return S_FALSE;
    }

    const std::uint64_t data_end = data_size_offset_ + sizeof(std::uint32_t) + data_bytes_;
    const bool needs_padding = (data_bytes_ & 1U) != 0;
    HRESULT result = seek(data_end);
    if (SUCCEEDED(result) && needs_padding) {
        constexpr BYTE padding = 0;
        result = write_all(&padding, 1);
    }
    if (SUCCEEDED(result) && !SetEndOfFile(file_)) {
        result = HRESULT_FROM_WIN32(GetLastError());
    }
    if (SUCCEEDED(result)) {
        result = seek(riff_size_offset_);
    }
    if (SUCCEEDED(result)) {
        result = write_u32(static_cast<std::uint32_t>(data_end + needs_padding - 8));
    }
    if (SUCCEEDED(result)) {
        result = seek(data_size_offset_);
    }
    if (SUCCEEDED(result)) {
        result = write_u32(static_cast<std::uint32_t>(data_bytes_));
    }
    if (SUCCEEDED(result) && !FlushFileBuffers(file_)) {
        result = HRESULT_FROM_WIN32(GetLastError());
    }
    if (SUCCEEDED(result)) {
        finalized_ = true;
    }
    return result;
}

std::uint64_t WavFileWriter::data_bytes() const noexcept {
    return data_bytes_;
}

HRESULT WavFileWriter::write_all(
    const void* const data,
    const std::uint32_t byte_count) noexcept {
    const auto* bytes = static_cast<const BYTE*>(data);
    std::uint32_t remaining = byte_count;
    while (remaining != 0) {
        DWORD written = 0;
        if (!WriteFile(file_, bytes, remaining, &written, nullptr)) {
            return HRESULT_FROM_WIN32(GetLastError());
        }
        if (written == 0) {
            return HRESULT_FROM_WIN32(ERROR_WRITE_FAULT);
        }
        bytes += written;
        remaining -= written;
    }
    return S_OK;
}

HRESULT WavFileWriter::write_u32(const std::uint32_t value) noexcept {
    return write_all(&value, sizeof(value));
}

HRESULT WavFileWriter::seek(const std::uint64_t position) noexcept {
    if (position > static_cast<std::uint64_t>(std::numeric_limits<LONGLONG>::max())) {
        return E_INVALIDARG;
    }

    LARGE_INTEGER target{};
    target.QuadPart = static_cast<LONGLONG>(position);
    return SetFilePointerEx(file_, target, nullptr, FILE_BEGIN)
        ? S_OK
        : HRESULT_FROM_WIN32(GetLastError());
}

void WavFileWriter::close() noexcept {
    if (file_ != INVALID_HANDLE_VALUE) {
        CloseHandle(file_);
        file_ = INVALID_HANDLE_VALUE;
    }
}

}  // namespace vad::audio::detail
