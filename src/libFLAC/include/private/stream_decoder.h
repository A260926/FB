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

#ifndef FLAC__PRIVATE__STREAM_DECODER_H
#define FLAC__PRIVATE__STREAM_DECODER_H

#include "FLAC/stream_decoder.h"
#include "private/bitreader.h"
#include "private/cpu.h"
#include "private/md5.h"

/*
 * State of the resumable ("pump") front-end, FLAC__stream_decoder_process_available().
 *
 * It lives in a header because the synchronous stream_decoder.c owns the
 * decoder instance and must be able to release it from flush()/reset()/
 * finish()/delete() even in builds that do not compile the resumable
 * source file at all.
 */
typedef struct FLAC__StreamDecoderResumable {
	/* Compressed input staging. */
	FLAC__byte *buf;
	size_t cap, len, pos;
	uint64_t acc;          /* up to 56 unconsumed bits, left justified */
	uint32_t acc_bits;
	FLAC__bool source_eof;
	FLAC__bool failed;
	uint32_t ended;          /* sticky: 1 once a clean end-of-stream was seen */

	/* CRC-16 over the consumed bytes of the current frame. */
	uint32_t crc;
	uint32_t crc_byte;
	uint32_t crc_bits;
	FLAC__bool crc_on;

	/* Parser state. */
	int state;
	FLAC__bool got_meta;
	FLAC__bool last_meta;

	/* stream marker search */
	uint32_t sync_idx;
	uint32_t id3_idx;
	FLAC__bool lost_sync_sent;

	/* ID3v2 tag skipping */
	uint8_t id3_hdr[7];
	uint32_t id3_hdr_pos;
	uint32_t id3_skip;

	/* metadata block header */
	uint32_t mh_stage;
	uint32_t meta_type;
	uint32_t meta_length;
	uint32_t meta_remaining;
	FLAC__bool meta_deliver;
	FLAC__bool meta_check_id;

	/* STREAMINFO body parsing */
	uint32_t si_stage;
	uint32_t si_hi;

	/* SEEKTABLE body parsing */
	uint32_t sk_k, sk_field;
	uint32_t sk_hi;

	/* Buffered body of a requested metadata block. */
	FLAC__byte *meta_body;
	uint32_t meta_body_len;
	uint32_t meta_body_pos;
	FLAC__StreamMetadata block;

	/* frame header */
	uint8_t raw_header[16];
	uint32_t raw_header_len;
	uint32_t fh_stage;
	uint32_t blocksize_hint;
	uint32_t sample_rate_hint;
	uint32_t fh_hint_read;
	uint8_t fh_hint_bytes[2];
	uint32_t utf8_rem;
	uint64_t utf8_val;
	FLAC__bool utf8_started;
	FLAC__bool sync_prev_ff;

	/* subframes */
	uint32_t channel;
	uint32_t sf_kind;
	uint32_t sf_stage;
	uint32_t sf_type;
	uint32_t sf_wasted;
	uint32_t sf_order;
	uint32_t sf_bps;
	uint32_t subframe_bps;
	uint32_t sf_index;
	uint32_t sf_uni;
	uint32_t qlp_precision;
	int qlp_shift_int;

	/* residual */
	uint32_t rice_partition;
	uint32_t rice_sample;     /* samples done within the current partition */
	uint32_t rice_out;        /* cumulative index into the residual array */
	uint32_t rice_phase;
	uint32_t rice_param_done;
	uint32_t rice_hdr_stage;
	uint32_t rice_type;
	uint32_t rice_have_unary;
	uint32_t rice_have_rem;
	uint32_t rice_rem;
	uint32_t rice_escape_done;
	uint32_t rice_param;
	uint32_t rice_raw;
	uint32_t rice_zeros;
	uint32_t rice_plen;
	uint32_t rice_pesc;
	uint32_t rice_partition_samples;
	uint32_t rice_predictor_order;
	uint32_t rice_partition_order;
	uint32_t rice_is_extended;
} FLAC__StreamDecoderResumable;

/*
 * Private state of a decoder instance.
 */
typedef struct FLAC__StreamDecoderPrivate {
	FLAC__bool is_ogg;
	FLAC__StreamDecoderReadCallback read_callback;
	FLAC__StreamDecoderSeekCallback seek_callback;
	FLAC__StreamDecoderTellCallback tell_callback;
	FLAC__StreamDecoderLengthCallback length_callback;
	FLAC__StreamDecoderEofCallback eof_callback;
	FLAC__StreamDecoderWriteCallback write_callback;
	FLAC__StreamDecoderMetadataCallback metadata_callback;
	FLAC__StreamDecoderErrorCallback error_callback;
	void *client_data;
	FILE *file; /* only used if FLAC__stream_decoder_init_file()/FLAC__stream_decoder_init_file() called, else NULL */
	FLAC__BitReader *input;
	FLAC__int32 *output[FLAC__MAX_CHANNELS];
	FLAC__int32 *residual[FLAC__MAX_CHANNELS]; /* WATCHOUT: these are the aligned pointers; the real pointers that should be free()'d are residual_unaligned[] below */
	FLAC__int64 *side_subframe;
	FLAC__bool side_subframe_in_use;
	FLAC__EntropyCodingMethod_PartitionedRiceContents partitioned_rice_contents[FLAC__MAX_CHANNELS];
	uint32_t output_capacity, output_channels;
	FLAC__uint32 fixed_block_size, next_fixed_block_size;
	FLAC__uint64 samples_decoded;
	FLAC__bool has_stream_info, has_seek_table;
	FLAC__StreamMetadata stream_info;
	FLAC__StreamMetadata seek_table;
	FLAC__bool metadata_filter[128]; /* MAGIC number 128 == total number of metadata block types == 1 << 7 */
	FLAC__byte *metadata_filter_ids;
	size_t metadata_filter_ids_count, metadata_filter_ids_capacity; /* units for both are IDs, not bytes */
	FLAC__Frame frame;
	FLAC__bool cached; /* true if there is a byte in lookahead */
	FLAC__CPUInfo cpuinfo;
	FLAC__byte header_warmup[2]; /* contains the sync code and reserved bits */
	FLAC__byte lookahead; /* temp storage when we need to look ahead one byte in the stream */
	/* unaligned (original) pointers to allocated data */
	FLAC__int32 *residual_unaligned[FLAC__MAX_CHANNELS];
	FLAC__bool do_md5_checking; /* initially gets protected_->md5_checking but is turned off after a seek or if the metadata has a zero MD5 */
	FLAC__bool internal_reset_hack; /* used only during init() so we can call reset to set up the decoder without rewinding the input */
	FLAC__bool is_seeking;
	FLAC__bool is_indexing; /* to be able to seek in chained streams */
	FLAC__MD5Context md5context;
	FLAC__byte computed_md5sum[16]; /* this is the sum we computed from the decoded data */
	/* (the rest of these are only used for seeking) */
	FLAC__Frame last_frame; /* holds the info of the last frame we decoded or seeked to */
	FLAC__bool last_frame_is_set;
	FLAC__uint64 first_frame_offset; /* hint to the seek routine of where in the stream the first audio frame starts */
	FLAC__uint64 last_seen_framesync; /* if tell callback works, the location of the last seen frame sync code, to rewind to if needed */
	FLAC__uint64 target_sample;
	uint32_t unparseable_frame_count; /* used to tell whether we're decoding a future version of FLAC or just got a bad sync */
	FLAC__bool got_a_frame; /* hack needed in Ogg FLAC seek routine and find_total_samples to check when process_single() actually writes a frame */
	FLAC__bool (*local_bitreader_read_rice_signed_block)(FLAC__BitReader *br, int vals[], uint32_t nvals, uint32_t parameter);
	FLAC__bool error_has_been_sent; /* To check whether a missing frame has been signalled yet */
	/* Resumable decoding state; NULL unless FLAC__stream_decoder_process_available() is in use. */
	FLAC__StreamDecoderResumable *resum;
#if FLAC__HAS_OGG
	FLAC__bool ogg_decoder_aspect_allocation_failure;
#endif
#ifdef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION
	uint32_t fuzzing_rewind_count; /* To stop excessive rewinding, as it causes timeouts */
#endif
} FLAC__StreamDecoderPrivate;

/* in stream_decoder.c */
void FLAC__stream_decoder_resumable_clear(FLAC__StreamDecoder *decoder);
void FLAC__stream_decoder_resumable_block_free(FLAC__StreamMetadata *block);

#endif
