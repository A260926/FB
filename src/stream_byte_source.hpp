// SPDX-FileCopyrightText: © 2026 Team CharLS
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "charls/jpegls_error.hpp"

#include <cstddef>
#include <cstdint>

namespace charls {

/// <summary>
/// Byte window for the incremental JPEG-LS decoder.
/// A window covers exactly the chunk passed to one push call. Bytes the decoding position has passed are accepted
/// (reported as consumed) and may be released by the caller when push returns; the decoder never dereferences a
/// detached window. Bytes not yet passed stay in the caller's buffer and are presented again with the next push.
/// Bits already extracted from accepted bytes are retained by the entropy decoder itself, so no accepted byte
/// needs to be presented a second time.
/// </summary>
class stream_byte_source final
{
public:
    stream_byte_source() = default;

    stream_byte_source(const stream_byte_source&) = delete;
    stream_byte_source& operator=(const stream_byte_source&) = delete;
    stream_byte_source(stream_byte_source&&) = delete;
    stream_byte_source& operator=(stream_byte_source&&) = delete;

    /// <summary>Sets the chunk passed to push as the active input window.</summary>
    void set_window(const std::byte* input, const size_t size, const bool final) noexcept
    {
        begin_ = input;
        position_ = input;
        end_ = input + size;
        final_ = final;
    }

    /// <summary>Number of accepted bytes of the active window.</summary>
    [[nodiscard]]
    size_t consumed() const noexcept
    {
        return static_cast<size_t>(position_ - begin_);
    }

    [[nodiscard]]
    bool final_chunk() const noexcept
    {
        return final_;
    }

    [[nodiscard]]
    std::byte peek_byte()
    {
        if (position_ == end_)
            impl::throw_jpegls_error(jpegls_errc::need_more_data);

        return *position_;
    }

    [[nodiscard]]
    std::byte read_byte()
    {
        if (position_ == end_)
            impl::throw_jpegls_error(jpegls_errc::need_more_data);

        return *position_++;
    }

    [[nodiscard]]
    uint16_t read_uint16()
    {
        if (end_ - position_ < 2)
            impl::throw_jpegls_error(jpegls_errc::need_more_data);

        const auto high{std::to_integer<uint16_t>(position_[0])};
        const auto low{std::to_integer<uint16_t>(position_[1])};
        position_ += 2;
        return static_cast<uint16_t>((high << 8U) | low);
    }

    /// <summary>Reads an unsigned big-endian value of 2, 3 or 4 bytes.</summary>
    [[nodiscard]]
    uint32_t read_uint(const size_t byte_count)
    {
        if (static_cast<size_t>(end_ - position_) < byte_count)
            impl::throw_jpegls_error(jpegls_errc::need_more_data);

        uint32_t value{};
        for (size_t i{}; i != byte_count; ++i)
        {
            value = (value << 8U) | std::to_integer<uint32_t>(*position_++);
        }
        return value;
    }

    /// <summary>Skips byte_count bytes.</summary>
    void skip_bytes(const size_t byte_count)
    {
        if (static_cast<size_t>(end_ - position_) < byte_count)
            impl::throw_jpegls_error(jpegls_errc::need_more_data);

        position_ += byte_count;
    }

    /// <summary>Advances the logical read position by one byte. Used by the entropy bit reader.</summary>
    void advance() noexcept
    {
        ++position_;
    }

    [[nodiscard]]
    const std::byte* current_position() const noexcept
    {
        return position_;
    }

    [[nodiscard]]
    const std::byte* current_end() const noexcept
    {
        return end_;
    }

    [[nodiscard]]
    size_t available_suffix() const noexcept
    {
        return static_cast<size_t>(end_ - position_);
    }

    /// <summary>Detaches the active window before push returns.</summary>
    void detach_window() noexcept
    {
        begin_ = nullptr;
        position_ = nullptr;
        end_ = nullptr;
    }

    void reset() noexcept
    {
        detach_window();
        final_ = false;
    }

private:
    const std::byte* begin_{};
    const std::byte* position_{};
    const std::byte* end_{};
    bool final_{};
};

} // namespace charls
