// SPDX-FileCopyrightText: © 2026 Team CharLS
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "charls/jpegls_error.hpp"

#include "jpeg_marker_code.hpp"
#include "stream_byte_source.hpp"
#include "util.hpp"

#include <cstddef>
#include <cstdint>

namespace charls {

/// <summary>
/// Bit level reader for the incremental JPEG-LS decoder.
/// Mirrors the bit reading rules of scan_decoder (big endian cache, 0xFF bit stuffing, marker detection at an
/// 0xFF followed by a high bit) but reads from a push based byte window instead of a contiguous buffer.
/// The logical byte position is always the attached stream_byte_source's position; bytes it has passed are
/// reported as consumed and may be released by the caller. An incomplete code at a window boundary leaves the
/// decoded bits in the cache and throws need_more_data; the next push continues without replaying any symbol.
/// </summary>
class stream_bit_reader final
{
public:
    using cache_t = std::size_t;

    static constexpr int32_t cache_t_bit_count{static_cast<int32_t>(sizeof(cache_t) * 8)};
    static constexpr int32_t max_readable_cache_bits{cache_t_bit_count - 8};

    explicit stream_bit_reader(stream_byte_source& source) noexcept : source_{source}
    {
    }

    /// <summary>Clears the bit cache, e.g. after a restart marker. The next read fills it from the new window.</summary>
    void reset() noexcept
    {
        read_cache_ = 0;
        valid_bits_ = 0;
        padding_bit_consumed_ = false;
    }

    [[nodiscard]]
    int32_t valid_bits() const noexcept
    {
        return valid_bits_;
    }

    [[nodiscard]]
    bool at_marker() const
    {
        const std::byte* position{source_.current_position()};
        const std::byte* end{source_.current_end()};

        if (position < end && *position == jpeg_marker_start_byte)
        {
            if (position + 1 == end)
                return false; // cannot decide between bit stuffing and a marker yet

            return (position[1] & std::byte{0x80}) != std::byte{};
        }

        return false;
    }

    FORCE_INLINE uintptr_t read_bit()
    {
        if (valid_bits_ <= 0)
        {
            fill_read_cache();

            // fill_read_cache can stop at a window boundary or a marker without adding a byte. If no bit is
            // available after filling, the action must suspend instead of reading a garbage zero from an empty
            // cache (which would otherwise drive valid_bits_ negative and fabricate an endless zero prefix).
            if (valid_bits_ <= 0)
                impl::throw_jpegls_error(jpegls_errc::need_more_data);
        }

        const uintptr_t bit{read_cache_ >> (cache_t_bit_count - 1)};
        skip_bits(1);
        return bit;
    }

    FORCE_INLINE void skip_bits(const int32_t bit_count) noexcept
    {
        // Note: valid_bits_ may become negative to indicate that extra bits are needed.
        valid_bits_ -= bit_count;
        read_cache_ = read_cache_ << bit_count;
    }

    FORCE_INLINE int32_t read_value(const int32_t bit_count)
    {
        if (valid_bits_ < bit_count)
        {
            fill_read_cache();
            if (valid_bits_ < bit_count)
                impl::throw_jpegls_error(jpegls_errc::need_more_data);
        }

        const auto result{static_cast<int32_t>(read_cache_ >> (cache_t_bit_count - bit_count))};
        skip_bits(bit_count);
        return result;
    }

    FORCE_INLINE size_t peek_byte()
    {
        if (valid_bits_ < 8)
        {
            fill_read_cache();
        }

        return read_cache_ >> max_readable_cache_bits;
    }

    FORCE_INLINE int32_t peek_0_bits()
    {
        if (valid_bits_ < 16)
        {
            fill_read_cache();
        }

#if defined(_MSC_VER) || defined(__GNUC__)
        const auto count{countl_zero(read_cache_)};
        if (count < 16)
            return count;

        // More than 15 leading zero bits: the slow path in read_unary_code starts by skipping 15 of them.
        if (valid_bits_ >= 16)
            return -1;

        // The window ends inside an all-zero prefix; whether the run continues cannot be decided yet. No bits are
        // skipped, so the next push re-evaluates the same prefix without replaying a decoded symbol.
        if (count < valid_bits_)
            return count;

        impl::throw_jpegls_error(jpegls_errc::need_more_data);
#else
        cache_t value{read_cache_};
        for (int32_t count{}; count < 16; ++count)
        {
            if ((value & (static_cast<cache_t>(1) << (cache_t_bit_count - 1))) != 0)
                return count;

            value <<= 1;
        }
        if (valid_bits_ >= 16)
            return -1;

        impl::throw_jpegls_error(jpegls_errc::need_more_data);
#endif
    }

    FORCE_INLINE int32_t read_unary_code()
    {
        if (const int32_t count{peek_0_bits()}; count >= 0)
        {
            skip_bits(count + 1);
            return count;
        }

        skip_bits(15);
        for (int32_t zero_bit_count{15};; ++zero_bit_count)
        {
            if (read_bit())
                return zero_bit_count;
        }
    }

    /// <summary>
    /// Checks that the entropy coded data ends according to the JPEG-LS rules and positions the byte source on the
    /// following marker. Returns false when more input is required. Mirrors scan_decoder::end_scan, including the
    /// tolerated legacy padding zero byte before the final marker.
    /// </summary>
    bool end_entropy_data()
    {
        for (;;)
        {
            const std::byte* position{source_.current_position()};
            const std::byte* end{source_.current_end()};

            // A complete marker already visible in the current window.
            if (at_marker())
            {
                if (read_cache_ != 0)
                    impl::throw_jpegls_error(jpegls_errc::invalid_data);

                return true;
            }

            // No more bytes in this window; the marker (or the byte deciding an 0xFF) may arrive with the next push.
            if (position >= end)
                return false;

            // An 0xFF in the last window position can be bit stuffing, padding or a marker; the next byte decides.
            if (*position == jpeg_marker_start_byte && position + 1 == end)
                return false;

            // Position is on a non-marker byte with a successor in the window. scan_decoder::end_scan consumes a
            // single padding bit once; not reaching the marker afterward is a definite structural error.
            if (padding_bit_consumed_)
                impl::throw_jpegls_error(jpegls_errc::invalid_data);

            padding_bit_consumed_ = true;
            read_bit();
        }
    }

    /// <summary>Validates an RSTm marker, including preceding 0xFF fill bytes. Clears the bit cache afterward.</summary>
    void read_restart_marker(const uint32_t expected_restart_marker_id)
    {
        if (source_.available_suffix() < 2)
            impl::throw_jpegls_error(jpegls_errc::need_more_data);

        if (source_.peek_byte() != jpeg_marker_start_byte)
            impl::throw_jpegls_error(jpegls_errc::restart_marker_not_found);

        std::byte value;
        do
        {
            value = source_.read_byte();
        } while (value == jpeg_marker_start_byte);

        if (std::to_integer<uint32_t>(value) != expected_restart_marker_id)
            impl::throw_jpegls_error(jpegls_errc::restart_marker_not_found);

        // Entropy coding restarts: all buffered bits belong to the finished interval.
        reset();
    }

private:
    FORCE_INLINE void fill_read_cache()
    {
        do
        {
            const std::byte* position{source_.current_position()};
            const std::byte* end{source_.current_end()};

            if (position >= end)
            {
                if (valid_bits_ <= 0)
                {
                    // Decoding process expects at least some bits to be added to the cache.
                    impl::throw_jpegls_error(jpegls_errc::need_more_data);
                }

                return;
            }

            const cache_t new_byte_value{std::to_integer<cache_t>(*position)};

            // JPEG-LS bit stream rule: if FF is followed by a 1 bit then it is a marker.
            if (new_byte_value == std::to_integer<cache_t>(jpeg_marker_start_byte))
            {
                if (position == end - 1)
                {
                    // The byte that decides between bit stuffing and a marker arrives with the next push window.
                    if (valid_bits_ <= 0)
                    {
                        // Decoding process expects at least some bits to be added to the cache.
                        impl::throw_jpegls_error(jpegls_errc::need_more_data);
                    }

                    // Break out of the fill loop: the remaining buffered bits still allow progress, and re-entering
                    // before the next push would just defer the same 0xFF forever.
                    break;
                }

                if ((position[1] & std::byte{0x80}) != std::byte{})
                {
                    // A marker ends the entropy coded data; leave the marker bytes untouched for the marker reader.
                    // When no bits remain buffered, read_bit reports need_more_data itself rather than reading a
                    // garbage zero bit from the empty cache.
                    break;
                }
            }

            read_cache_ |= new_byte_value << (max_readable_cache_bits - valid_bits_);
            valid_bits_ += 8;
            source_.advance();

            if (new_byte_value == std::to_integer<cache_t>(jpeg_marker_start_byte))
            {
                // The next bit after an 0xFF needs to be ignored, compensate for the next read (ISO/IEC 14495-1, A.1).
                --valid_bits_;
            }

        } while (valid_bits_ < max_readable_cache_bits);
    }

    stream_byte_source& source_;
    cache_t read_cache_{};
    int32_t valid_bits_{};
    bool padding_bit_consumed_{};
};

} // namespace charls
