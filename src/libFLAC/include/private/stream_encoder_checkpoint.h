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

#ifndef FLAC__PRIVATE__STREAM_ENCODER_CHECKPOINT_H
#define FLAC__PRIVATE__STREAM_ENCODER_CHECKPOINT_H

#include "FLAC/format.h"
#include "FLAC/ordinals.h"

/*
 * This header is shared by stream_encoder.c (which fills an in-memory
 * snapshot of the encoder state) and stream_encoder_checkpoint.c (which
 * serializes it and rebuilds an encoder from it).  The snapshot is a
 * plain copy of everything the subset encoder needs to continue a stream;
 * it never contains pointers that are meaningful outside the current
 * process.
 */

#define FLAC__ENCODER_CHECKPOINT_MAX_APODIZATIONS 32

/* Mirrors the qlp_coeff_precision defaulting performed by
 * init_stream_internal_() for a zero-initialized setting. */
static inline uint32_t FLAC__encoder_checkpoint_expected_qlp(uint32_t bits_per_sample, uint32_t blocksize)
{
	if(bits_per_sample < 16) {
		uint32_t v = 2 + bits_per_sample / 2;
		return v > 5u ? v : 5u; /* FLAC__MIN_QLP_COEFF_PRECISION */
	}
	if(bits_per_sample == 16) {
		if(blocksize <= 192) return 7;
		if(blocksize <= 384) return 8;
		if(blocksize <= 576) return 9;
		if(blocksize <= 1152) return 10;
		if(blocksize <= 2304) return 11;
		if(blocksize <= 4608) return 12;
		return 13;
	}
	if(blocksize <= 384) return 13;  /* FLAC__MAX_QLP_COEFF_PRECISION - 2 */
	if(blocksize <= 1152) return 14; /* FLAC__MAX_QLP_COEFF_PRECISION - 1 */
	return 15;
}

typedef struct {
	uint32_t channels;
	uint32_t bits_per_sample;
	uint32_t sample_rate;
	uint32_t blocksize;
	uint32_t num_apodizations;
	uint32_t max_lpc_order;
	uint32_t qlp_coeff_precision;
	uint32_t min_residual_partition_order;
	uint32_t max_residual_partition_order;
	uint32_t rice_parameter_search_dist;
	FLAC__uint64 total_samples_estimate;
	FLAC__bool streamable_subset;
	FLAC__bool do_mid_side_stereo;
	FLAC__bool loose_mid_side_stereo;
	FLAC__bool do_qlp_coeff_prec_search;
	FLAC__bool do_exhaustive_model_search;
	FLAC__bool do_escape_coding;
	/* Encoder-internal toggles that influence frame encoding. */
	uint32_t disable_constant_subframes;
	uint32_t disable_fixed_subframes;
	uint32_t disable_verbatim_subframes;
	/* Apodization specifications, reduced to fixed-width values. */
	struct {
		uint32_t type;
		uint32_t param_i0;
		uint32_t param_i1;
		uint32_t param_f[3];
	} apodizations[FLAC__ENCODER_CHECKPOINT_MAX_APODIZATIONS];
} FLAC__EncoderCheckpointConfig;

typedef struct {
	FLAC__uint32 buf[4];
	FLAC__uint32 in[16];
	FLAC__uint64 bytes;
} FLAC__EncoderCheckpointMD5;

typedef struct {
	uint32_t num_points;
	FLAC__StreamMetadata_SeekPoint *points;
} FLAC__EncoderCheckpointSeekTable;

typedef struct {
	/* Absolute byte coordinate where the stream was saved. */
	FLAC__uint64 position;
	/* Absolute byte coordinate just after the last byte written. */
	FLAC__uint64 end_offset;
	FLAC__uint64 bytes_written;
	FLAC__uint64 samples_written;   /* samples in fully committed frames */
	FLAC__uint64 total_samples;     /* running STREAMINFO total_samples */
	FLAC__uint64 streaminfo_offset;
	FLAC__uint64 seektable_offset;  /* 0 if the stream has no SEEKTABLE block */
	uint32_t current_frame_number;
	uint32_t first_seekpoint_to_check;
	uint32_t frames_written;
	uint32_t min_framesize;
	uint32_t max_framesize;
	uint32_t audio_offset;          /* absolute byte coordinate of first audio byte */
} FLAC__EncoderCheckpointStream;

typedef struct {
	FLAC__EncoderCheckpointConfig config;
	FLAC__EncoderCheckpointMD5 md5;
	FLAC__EncoderCheckpointStream stream;
	FLAC__EncoderCheckpointSeekTable seektable;
	/* Uncommitted PCM; pending[i] points at config.channels buffers. */
	uint32_t pending_samples;
	const FLAC__int32 *pending[FLAC__MAX_CHANNELS];
} FLAC__EncoderCheckpointSnapshot;

/* Filled in by stream_encoder.c.  Returns false if the encoder is not in a
 * checkpointable configuration/state.  pending[] pointers point into the
 * encoder and are valid until the encoder is used again. */
FLAC__bool FLAC__stream_encoder_checkpoint_capture_(const FLAC__StreamEncoder *encoder, FLAC__EncoderCheckpointSnapshot *snapshot);

/* Installs a restored snapshot into a freshly initialized, single-threaded
 * encoder.  pending[] holds snapshot->pending_samples values per channel. */
FLAC__bool FLAC__stream_encoder_checkpoint_install_(FLAC__StreamEncoder *encoder, const FLAC__EncoderCheckpointSnapshot *snapshot, const FLAC__int32 *pending[]);

/* Marks a freshly configured encoder as a checkpoint resume before its
 * init_stream() call. */
void FLAC__stream_encoder_checkpoint_prepare_restore_(FLAC__StreamEncoder *encoder);


/* Attaches a live SEEKTABLE object to a resumed encoder after init,
 * bypassing template re-validation. */
FLAC__bool FLAC__stream_encoder_checkpoint_attach_seektable_(FLAC__StreamEncoder *encoder, FLAC__StreamMetadata *seektable);

/* Serialize a snapshot.  Returns 0 on failure.  If buffer is non-NULL the
 * serialized bytes are copied to it (capacity must be large enough). */
size_t FLAC__stream_encoder_checkpoint_serialize_(const FLAC__EncoderCheckpointSnapshot *snapshot, FLAC__byte *buffer, size_t capacity);

/* Rebuild an encoder from serialized state.  Returns NULL on failure.
 * expected_offset and the encoder's tell callback must both report
 * snapshot.stream.position; nothing is written. */
FLAC__StreamEncoder *FLAC__stream_encoder_checkpoint_restore_(
	const FLAC__byte *buffer,
	size_t size,
	FLAC__uint64 expected_offset,
	FLAC__StreamEncoderWriteCallback write_callback,
	FLAC__StreamEncoderSeekCallback seek_callback,
	FLAC__StreamEncoderTellCallback tell_callback,
	FLAC__StreamEncoderMetadataCallback metadata_callback,
	void *client_data
);

#endif
