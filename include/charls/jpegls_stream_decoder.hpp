// SPDX-FileCopyrightText: © 2026 Team CharLS
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "charls/api_abi.h"
#include "charls/jpegls_error.hpp"
#include "charls/public_types.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

// The C++ streaming decoder has out-of-line implementation methods, so it needs its own
// export annotation (the CHARLS_API_IMPORT_EXPORT macro is intended for the C ABI functions).
#if defined(CHARLS_STATIC)
#define CHARLS_STREAM_DECODER_API
#elif defined(_WIN32)
#if defined(CHARLS_LIBRARY_BUILD)
#define CHARLS_STREAM_DECODER_API __declspec(dllexport)
#else
#define CHARLS_STREAM_DECODER_API __declspec(dllimport)
#endif
#else
#define CHARLS_STREAM_DECODER_API __attribute__((visibility("default")))
#endif

namespace charls {

class jpegls_stream_decoder;

namespace streaming_debug {

struct stream_decoder_stats;

/// <summary>Internal test-only diagnostics. Not part of the public API.</summary>
[[nodiscard]] const stream_decoder_stats& decoder_stats(const jpegls_stream_decoder& decoder) noexcept;

} // namespace streaming_debug

/// <summary>
/// Status returned by <see cref="jpegls_stream_decoder::push"/>.
/// </summary>
enum class stream_decode_status
{
    /// <summary>
    /// The supplied interval was consumed as far as possible and no complete row could be produced.
    /// The caller should submit the unconsumed suffix (or an empty interval with final = true once
    /// the end of the stream was reached).
    /// </summary>
    need_input,

    /// <summary>
    /// Exactly one complete next row was decoded. Call <see cref="jpegls_stream_decoder::row"/>
    /// to access its bytes before calling <see cref="jpegls_stream_decoder::push"/> again.
    /// </summary>
    row_ready,

    /// <summary>
    /// All rows have been delivered and the end-of-image marker (EOI) was consumed and verified.
    /// Any bytes after EOI are left to the caller.
    /// </summary>
    done
};

/// <summary>
/// Result of one <see cref="jpegls_stream_decoder::push"/> call.
/// </summary>
struct stream_decode_result
{
    /// <summary>
    /// Number of raw compressed bytes accepted from the input interval of this call.
    /// Always less than or equal to the size passed to push. The caller advances its input
    /// pointer by this value and resubmits the unconsumed suffix.
    /// </summary>
    std::size_t consumed{};

    /// <summary>The outcome of the push call.</summary>
    stream_decode_status status{stream_decode_status::need_input};
};

/// <summary>
/// Incremental, row-at-a-time JPEG-LS decoder with a C++17 interface.
///
/// The decoder accepts the compressed byte stream in arbitrary chunks through
/// <see cref="push"/>. It never buffers the complete compressed stream or the complete image:
/// its persistent storage is limited to the adaptive coding state, the prediction lines and
/// lookup tables, which grow with the row width, component count and bit depth.
///
/// Each <see cref="push"/> call decodes at most one row and returns
/// <see cref="stream_decode_status::row_ready"/> as soon as that row is complete, so the
/// downstream pipeline can process the row before more input is consumed. Interrupted coding
/// actions (Golomb prefixes, remainders, escapes, split markers and run-interruption pixels)
/// are resumed transparently on the next push with bit-exact results.
///
/// The delivered row layout is identical to the one produced by <see cref="jpegls_decoder"/>
/// for a row with the default stride: components are packed per pixel and samples wider than
/// 8 bits are stored as host-endian 16-bit values.
///
/// Errors are reported by throwing <see cref="jpegls_error"/>. After a definite format error
/// the decoder is in a failed state and only <see cref="reset"/> can make it reusable.
/// </summary>
class CHARLS_STREAM_DECODER_API jpegls_stream_decoder final
{
public:
    /// <summary>Creates an empty decoder in its initial state.</summary>
    jpegls_stream_decoder();

    /// <summary>Destroys the decoder and all its internal state.</summary>
    ~jpegls_stream_decoder();

    jpegls_stream_decoder(const jpegls_stream_decoder&) = delete;
    jpegls_stream_decoder& operator=(const jpegls_stream_decoder&) = delete;

    /// <summary>Move constructs a decoder. The moved-from decoder is left in the initial state.</summary>
    jpegls_stream_decoder(jpegls_stream_decoder&& other) noexcept;

    /// <summary>Move assigns a decoder. The moved-from decoder is left in the initial state.</summary>
    jpegls_stream_decoder& operator=(jpegls_stream_decoder&& other) noexcept;

    /// <summary>
    /// Feeds a chunk of raw JPEG-LS bytes.
    ///
    /// The bytes counted in <see cref="stream_decode_result::consumed"/> have been copied into
    /// the decoder's persistent state (or fully consumed into its bit cache); the caller may
    /// overwrite or release the input buffer after the call. Bytes not counted are still owned
    /// by the caller and must be resubmitted.
    /// </summary>
    /// <param name="input">Pointer to the chunk bytes. May be null when size is zero.</param>
    /// <param name="size">Number of bytes in the chunk.</param>
    /// <param name="final">
    /// True when this interval reaches the end of the compressed stream. Once set it stays
    /// set; the caller may then submit empty intervals to drive the decoder to completion.
    /// </param>
    /// <returns>The number of consumed bytes and the decoder status.</returns>
    /// <exception cref="charls::jpegls_error">The stream is truncated or malformed.</exception>
    stream_decode_result push(const void* input, std::size_t size, bool final);

    /// <summary>
    /// Returns the frame information read from the SOF segment.
    /// </summary>
    /// <exception cref="charls::jpegls_error">
    /// Throws <c>invalid_operation</c> when the frame header has not been read yet.
    /// </exception>
    [[nodiscard]] const frame_info& frame_info() const;

    /// <summary>
    /// Returns the bytes of the most recently delivered row. The returned memory is owned by
    /// the decoder and remains valid only until the next <see cref="push"/> call or
    /// <see cref="reset"/>.
    /// </summary>
    /// <returns>A pair of pointer to the row bytes and the row size in bytes.</returns>
    /// <exception cref="charls::jpegls_error">
    /// Throws <c>invalid_operation</c> when no row is currently available.
    /// </exception>
    [[nodiscard]] std::pair<const std::byte*, std::size_t> row() const;

    /// <summary>Resets the decoder to the state of a newly constructed instance.</summary>
    void reset();

private:
    struct impl;
    std::unique_ptr<impl> impl_;

    friend const streaming_debug::stream_decoder_stats& streaming_debug::decoder_stats(
        const jpegls_stream_decoder& decoder) noexcept;
};

} // namespace charls
