/* libFLAC - Free Lossless Audio Codec library
 * Copyright (C) 2000-2009  Josh Coalson
 * Copyright (C) 2011-2025  Xiph.Org Foundation
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * - Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *
 * - Redistributions in binary form must reproduce the above copyright
 * notice, this list of conditions and the following disclaimer in the
 * documentation and/or other materials provided with the distribution.
 *
 * - Neither the name of the Xiph.org Foundation nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE FOUNDATION OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
 * LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
 * NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#ifndef FLAC__STREAM_ENCODER_CHECKPOINT_H
#define FLAC__STREAM_ENCODER_CHECKPOINT_H

#include "export.h"
#include "stream_encoder.h"

#ifdef __cplusplus
extern "C" {
#endif

/** \file include/FLAC/stream_encoder_checkpoint.h
 *
 *  \brief
 *  This module contains functions to save the state of a running native
 *  stream encoder and resume encoding into the same FLAC stream in a new
 *  process.
 *
 *  See the detailed documentation in doc/encoder-checkpoint.md.
 */

/** \defgroup flac_encoder_checkpoint FLAC/stream_encoder_checkpoint.h: encoder checkpoint interface
 *  \ingroup flac_encoder
 *
 *  \brief
 *  This module allows a mid-stream encoder state to be persisted and later
 *  resumed, so a FLAC file can be written across multiple process
 *  lifetimes without re-encoding anything.
 *
 *  Only a restricted encoder configuration is checkpointable; see
 *  FLAC__stream_encoder_checkpoint_size().  The normal encoder interface and
 *  its output are unchanged for all configurations.
 *
 * \{
 */

/** Return the number of bytes needed to store a checkpoint of \a encoder.
 *
 *  This can be called after a successful init_stream/process/... call and
 *  before FLAC__stream_encoder_finish().  It may be called at any point
 *  between whole-frame writes, including with zero, exactly one block, or
 *  block+1 samples buffered.  It does not advance encoding, does not call
 *  any of the encoder's I/O callbacks (it may call the tell callback to
 *  learn the current byte position) and never flushes a final frame.
 *
 *  The returned size depends only on the configuration, the number of
 *  uncommitted samples and the number of seek points; it does not grow with
 *  the length of the recording.
 *
 * \param encoder  An initialized encoder instance.
 * \assert
 *    \code encoder != NULL \endcode
 * \retval size_t
 *    The exact serialized size in bytes, or 0 if this encoder cannot be
 *    checkpointed (unsupported configuration, wrong state or an error).
 */
FLAC_API size_t FLAC__stream_encoder_checkpoint_size(const FLAC__StreamEncoder *encoder);

/** Serialize the current state of \a encoder into \a buffer.
 *
 *  \a buffer must have room for at least the value returned by
 *  FLAC__stream_encoder_checkpoint_size(\a encoder).  On success the bytes
 *  written are fully self-describing.  Saving the same state twice produces
 *  identical bytes.  Saving does not change the encoder: it can keep
 *  encoding afterwards exactly as if no checkpoint had been taken.
 *
 *  Nothing derived from process memory (addresses, file names, callbacks)
 *  is stored.
 *
 * \param encoder   An initialized encoder instance.
 * \param buffer    Destination buffer.
 * \param capacity  Size of \a buffer in bytes.
 * \assert
 *    \code encoder != NULL \endcode
 * \retval FLAC__bool
 *    \c true on success.  Returns \c false for invalid arguments, an
 *    unsupported configuration/state, or insufficient capacity; in that
 *    case \a buffer is left untouched.
 *
 * \note  Saving is only possible after a successful init/process call and
 *        before FLAC__stream_encoder_finish().
 */
FLAC_API FLAC__bool FLAC__stream_encoder_checkpoint_write(const FLAC__StreamEncoder *encoder, FLAC__byte *buffer, size_t capacity);

/** Recreate an encoder from serialized state so encoding can continue.
 *
 *  Before calling this, the caller must have the original output file open
 *  positioned at the save point.  \a expected_offset and the value reported
 *  by \a tell_callback must both equal the byte coordinate stored in the
 *  state, otherwise the call fails without writing anything.  The restore
 *  process may call \a tell_callback; it never calls the write or seek
 *  callbacks.
 *
 *  On success a new, independent encoder is returned.  The original encoder
 *  and the state buffer can then be freed.  The returned encoder is in the
 *  OK state and must be driven with FLAC__stream_encoder_process(),
 *  FLAC__stream_encoder_process_interleaved() and
 *  FLAC__stream_encoder_finish() exactly like a freshly initialized one,
 *  including the samples that were not yet committed when the checkpoint
 *  was taken.
 *
 * \param buffer             Serialized state.
 * \param size               Size of \a buffer in bytes.
 * \param expected_offset    Byte coordinate of the save point.
 * \param write_callback     See FLAC__StreamEncoderWriteCallback.
 * \param seek_callback      See FLAC__StreamEncoderSeekCallback.  May be
 *                           NULL if seeking is not supported; can be the
 *                           same callback as used originally.
 * \param tell_callback      See FLAC__StreamEncoderTellCallback.  Required.
 * \param metadata_callback  See FLAC__StreamEncoderMetadataCallback.  May
 *                           be NULL.
 * \param client_data        Passed to the callbacks.
 * \assert
 *    \code buffer != NULL \endcode
 * \retval FLAC__StreamEncoder*
 *    A new encoder, or NULL if the state is malformed, truncated, of an
 *    unknown version, self-contradictory, or the offsets do not match.
 */
FLAC_API FLAC__StreamEncoder *FLAC__stream_encoder_checkpoint_resume(const FLAC__byte *buffer, size_t size, FLAC__uint64 expected_offset, FLAC__StreamEncoderWriteCallback write_callback, FLAC__StreamEncoderSeekCallback seek_callback, FLAC__StreamEncoderTellCallback tell_callback, FLAC__StreamEncoderMetadataCallback metadata_callback, void *client_data);

/* \} */

#ifdef __cplusplus
}
#endif

#endif
