// SPDX-FileCopyrightText: © 2026 Team CharLS
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "charls/annotations.h"
#include "charls/api_abi.h"
#include "charls/jpegls_error.hpp"
#include "charls/public_types.h"

#include <cstddef>
#include <utility>

CHARLS_EXPORT
namespace charls {

/// <summary>
/// Status values returned by jpegls_stream_decoder::push.
/// </summary>
enum class stream_decode_status : std::int32_t
{
    /// <summary>All bytes of the pushed chunk have been consumed and no complete row can be delivered yet.</summary>
    need_input,

    /// <summary>A complete decoded row is available via jpegls_stream_decoder::row().</summary>
    row_ready,

    /// <summary>The complete JPEG-LS stream, including the EOI marker, has been consumed.</summary>
    done
};

/// <summary>
/// The result of a jpegls_stream_decoder::push call.
/// </summary>
struct stream_decode_result final
{
    /// <summary>
    /// Number of compressed bytes accepted from the pushed chunk. The caller advances by this number; bytes not
    /// accepted need to be presented again with the next push call.
    /// </summary>
    std::size_t consumed;

    /// <summary>Outcome of the push call.</summary>
    stream_decode_status status;
};

/// <summary>
/// Incremental JPEG-LS decoder that consumes the compressed stream in arbitrary small chunks and delivers one
/// decoded image row at a time.
/// </summary>
/// <remarks>
/// Supported streams: single scan images with a known width and height, 1 component with 2..16 bits per sample or
/// 2..4 components in ILV_LINE or ILV_SAMPLE interleave mode, including NEAR lossless, LSE preset coding parameters
/// and DRI/restart intervals. Regular APP/COM segments and SPIFF headers are skipped following the same rules as the
/// full frame decoder.
/// Multi scan (ILV_NONE color) images, mapping tables, HP color transformations, DNL and oversize image dimensions
/// are rejected before any pixel is delivered.
/// The decoder only keeps state bounded by the row width, the component count and the bit depth; decoded rows are
/// not accumulated and the compressed stream is not buffered or replayed from the beginning.
/// </remarks>
class jpegls_stream_decoder final
{
public:
    jpegls_stream_decoder();
    ~jpegls_stream_decoder();

    jpegls_stream_decoder(const jpegls_stream_decoder&) = delete;
    jpegls_stream_decoder& operator=(const jpegls_stream_decoder&) = delete;
    jpegls_stream_decoder(jpegls_stream_decoder&&) noexcept;
    jpegls_stream_decoder& operator=(jpegls_stream_decoder&&) noexcept;

    /// <summary>
    /// Feeds the next chunk of compressed JPEG-LS bytes.
    /// </summary>
    /// <param name="input">Pointer to the compressed bytes. Accepted bytes may be released or overwritten when the
    /// call returns; the decoder does not retain the pointer.</param>
    /// <param name="size">Number of compressed bytes in the chunk.</param>
    /// <param name="final">True when the chunk contains the end of the compressed input.</param>
    /// <exception cref="charls::jpegls_error">Thrown when the stream is malformed or, with final set, it ends
    /// prematurely. After an exception the instance can only be reused after reset().</exception>
    /// <returns>The number of accepted bytes and the current decoder status.</returns>
    stream_decode_result push(const void* input, std::size_t size, bool final);

    /// <summary>
    /// Returns the frame information read from the Start Of Frame segment.
    /// </summary>
    /// <exception cref="charls::jpegls_error">
    /// Thrown with jpegls_errc::invalid_operation when the frame header has not been completely received yet.
    /// </exception>
    [[nodiscard]]
    const frame_info& frame_info() const;

    /// <summary>
    /// Returns the latest decoded row. The pointer remains valid until the next push or reset call and the memory
    /// is owned by the decoder.
    /// </summary>
    /// <exception cref="charls::jpegls_error">
    /// Thrown with jpegls_errc::invalid_operation when the latest push did not return
    /// stream_decode_status::row_ready.
    /// </exception>
    [[nodiscard]]
    std::pair<const std::byte*, std::size_t> row() const;

    /// <summary>
    /// Resets the decoder to the state of a newly created instance, allowing another stream to be decoded.
    /// </summary>
    void reset() noexcept;

private:
    struct impl;
    impl* impl_;
};

} // namespace charls
