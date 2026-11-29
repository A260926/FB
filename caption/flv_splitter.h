/**********************************************************************************************/
/* The MIT License                                                                            */
/*                                                                                            */
/* Copyright 2016-2017 Twitch Interactive, Inc. or its affiliates. All Rights Reserved.       */
/*                                                                                            */
/* Permission is hereby granted, free of charge, to any person obtaining a copy               */
/* of this software and associated documentation files (the "Software"), to deal              */
/* in the Software without restriction, including without limitation the rights               */
/* to use, copy, modify, merge, publish, distribute, sublicense, and/or sell                  */
/* copies of the Software, and to permit persons to whom the Software is                      */
/* furnished to do so, subject to the following conditions:                                   */
/*                                                                                            */
/* The above copyright notice and this permission notice shall be included in                 */
/* all copies or substantial portions of the Software.                                        */
/*                                                                                            */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR                 */
/* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,                   */
/* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE                */
/* AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER                     */
/* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,              */
/* OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN                  */
/* THE SOFTWARE.                                                                              */
/**********************************************************************************************/
#ifndef LIBCAPTION_FLV_SPLITTER_H
#define LIBCAPTION_FLV_SPLITTER_H
#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdint.h>

/*
 * Distributes one AVC/FLV stream to four caption services without touching
 * audio or video payload bytes.
 *
 *   service 1 -> CC1, service 2 -> CC2, service 3 -> CC3, service 4 -> CC4
 *
 * Every output is a complete FLV stream (header plus tags).  Only the 608
 * entries of US ATSC GA94 user_data_type_code 3 messages are projected; all
 * other SEI messages, NALUs, timestamps and tag headers are preserved byte for
 * byte (only the message length, cc_count and FLV sizes are recomputed).
 *
 * Ownership:
 *   - The emit callback receives a borrowed buffer valid for the duration of
 *   the call only.  The splitter keeps ownership and never frees caller data.
 *   - The callback must not modify the buffer.  service is 1..4.
 *   - Return 0 to accept the output, 1 to pause (retry later), -1 to abort.
 *
 * Backpressure:
 *   - feed() only consumes a complete input header/tag once all four outputs
 *     have been accepted.  Until that happens *consumed is 0 (or a partial
 *     prefix of the current chunk that belonged to an already committed unit).
 *   - Once an output has been accepted it is never re-emitted.  A paused output
 *     blocks later services (in service order) until it is accepted.
 *   - Feeding zero bytes re-drives pending output.
 *   - After finish(), a truncated stream, malformed input or a callback -1 the
 *     splitter enters a permanent failure state and never calls emit again.
 *   - caption_flv_splitter_free() does not flush pending output.
 */
typedef struct caption_flv_splitter_t caption_flv_splitter_t;

/*! \brief Called for each output.  Return 0 accept, 1 pause, -1 abort. */
typedef int (*caption_flv_emit_fn)(unsigned service, const uint8_t* bytes, size_t size, void* opaque);

/*! \brief
    \param max_tag Maximum size (DataSize + 11 byte tag header + 4 byte
        PreviousTagSize) of a single complete tag.  Must be at least 13.
    \param emit Output callback, invoked in service order 1..4.
    \param opaque Caller pointer passed to emit.
    \return New splitter, or NULL for invalid arguments / allocation failure.
*/
caption_flv_splitter_t* caption_flv_splitter_new(size_t max_tag, caption_flv_emit_fn emit, void* opaque);

/*! \brief Feed bytes, returning 0 done, 1 paused, -1 failure.
    *consumed receives the number of input bytes actually taken this call.
*/
int caption_flv_splitter_feed(caption_flv_splitter_t* ctx, const uint8_t* data, size_t size, size_t* consumed);

/*! \brief Finish the stream, returning 0 success, -1 failure.
    Idempotent after success; a truncated stream fails.
*/
int caption_flv_splitter_finish(caption_flv_splitter_t* ctx);

/*! \brief Free the splitter.  Pending output is discarded, not emitted. */
void caption_flv_splitter_free(caption_flv_splitter_t* ctx);

#ifdef __cplusplus
}
#endif
#endif
