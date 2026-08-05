#include "audio_ring_buffer.hpp"

#include <algorithm>
#include <cstring>
#include <limits>

namespace vad::audio::detail {

HRESULT AudioRingBuffer::initialize(
    const std::uint32_t capacity_frames,
    const std::uint16_t block_align) noexcept {
    if (capacity_frames == 0 || block_align == 0) {
        return E_INVALIDARG;
    }
    if (capacity_frames >
        std::numeric_limits<std::size_t>::max() / block_align) {
        return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    }

    try {
        storage_.assign(
            static_cast<std::size_t>(capacity_frames) * block_align,
            BYTE{0});
    } catch (...) {
        storage_.clear();
        return E_OUTOFMEMORY;
    }

    capacity_frames_ = capacity_frames;
    block_align_ = block_align;
    read_frame_ = 0;
    write_frame_ = 0;
    size_frames_ = 0;
    return S_OK;
}

RingPushResult AudioRingBuffer::push(
    const BYTE* data,
    std::uint32_t frames,
    const bool silent) noexcept {
    RingPushResult result;
    if (capacity_frames_ == 0 || frames == 0 || (!silent && data == nullptr)) {
        return result;
    }

    if (frames > capacity_frames_) {
        const std::uint32_t leading_frames = frames - capacity_frames_;
        result.dropped_frames += leading_frames;
        if (!silent) {
            data += static_cast<std::size_t>(leading_frames) * block_align_;
        }
        frames = capacity_frames_;
    }

    const std::uint32_t free_frames = capacity_frames_ - size_frames_;
    if (frames > free_frames) {
        const std::uint32_t old_frames_to_drop = frames - free_frames;
        discard(old_frames_to_drop);
        result.dropped_frames += old_frames_to_drop;
    }

    write_frames(data, frames, silent);
    result.written_frames = frames;
    return result;
}

std::uint32_t AudioRingBuffer::pop(
    BYTE* const destination,
    const std::uint32_t maximum_frames) noexcept {
    if (destination == nullptr || capacity_frames_ == 0 || maximum_frames == 0) {
        return 0;
    }

    const std::uint32_t frames = std::min(maximum_frames, size_frames_);
    const std::uint32_t first_frames = std::min(frames, capacity_frames_ - read_frame_);
    const std::size_t first_bytes =
        static_cast<std::size_t>(first_frames) * block_align_;
    std::memcpy(
        destination,
        storage_.data() + static_cast<std::size_t>(read_frame_) * block_align_,
        first_bytes);

    const std::uint32_t second_frames = frames - first_frames;
    if (second_frames != 0) {
        std::memcpy(
            destination + first_bytes,
            storage_.data(),
            static_cast<std::size_t>(second_frames) * block_align_);
    }

    discard(frames);
    return frames;
}

std::uint32_t AudioRingBuffer::size_frames() const noexcept {
    return size_frames_;
}

std::uint32_t AudioRingBuffer::capacity_frames() const noexcept {
    return capacity_frames_;
}

std::uint16_t AudioRingBuffer::block_align() const noexcept {
    return block_align_;
}

void AudioRingBuffer::discard(const std::uint32_t frames) noexcept {
    const std::uint32_t discarded = std::min(frames, size_frames_);
    read_frame_ = (read_frame_ + discarded) % capacity_frames_;
    size_frames_ -= discarded;
}

void AudioRingBuffer::write_frames(
    const BYTE* const data,
    const std::uint32_t frames,
    const bool silent) noexcept {
    const std::uint32_t first_frames = std::min(frames, capacity_frames_ - write_frame_);
    const std::size_t first_bytes =
        static_cast<std::size_t>(first_frames) * block_align_;
    BYTE* const first_destination =
        storage_.data() + static_cast<std::size_t>(write_frame_) * block_align_;
    if (silent) {
        std::memset(first_destination, 0, first_bytes);
    } else {
        std::memcpy(first_destination, data, first_bytes);
    }

    const std::uint32_t second_frames = frames - first_frames;
    if (second_frames != 0) {
        const std::size_t second_bytes =
            static_cast<std::size_t>(second_frames) * block_align_;
        if (silent) {
            std::memset(storage_.data(), 0, second_bytes);
        } else {
            std::memcpy(storage_.data(), data + first_bytes, second_bytes);
        }
    }

    write_frame_ = (write_frame_ + frames) % capacity_frames_;
    size_frames_ += frames;
}

}  // namespace vad::audio::detail
