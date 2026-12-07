// SPDX-FileCopyrightText: © 2026 Team CharLS
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

// Internal, test-only diagnostics for the incremental row decoder.
// This header is not part of the public CharLS API and may change without notice.

#include "charls/jpegls_stream_decoder.hpp"

#include <cstdint>

namespace charls::streaming_debug {

struct stream_decoder_stats final
{
    /// Number of times a new row decode was started (must equal the frame height).
    std::uint64_t row_starts{};

    /// Number of rows delivered through stream_decode_status::row_ready.
    std::uint64_t rows_delivered{};

    /// Number of raw entropy bytes loaded into the resumable bit cache.
    std::uint64_t bit_cache_bytes{};

    /// Number of restart marker phases processed.
    std::uint64_t restart_markers{};

    /// Number of push calls that returned need_input.
    std::uint64_t need_input_calls{};
};

} // namespace charls::streaming_debug
