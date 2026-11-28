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

/*
 * Resumable ("pump") front-end for the native FLAC decoder.
 *
 * The synchronous decoder is straight-line code: any of its bit-reader
 * calls may enter the client read callback and block there.  A resumable
 * decoder cannot do that, so this file implements the same parsing as an
 * explicit state machine over its own small bit reservoir.  The reservoir
 * is refilled from the client read callback without ever consuming more
 * than a bounded amount, and every parser step either completes or
 * remembers exactly where it stopped.  Consequently:
 *
 *   - a read callback that reports WOULD_BLOCK simply makes the current
 *     call return FLAC__STREAM_DECODER_PUMP_NEED_INPUT; the next call
 *     continues from the same bit and syntax position, with no data
 *     consumed twice;
 *   - a run of zeroes in a Rice/unary code is accumulated in a counter as
 *     it is scanned, so it is never rescanned when more input arrives;
 *   - a residual partition advances one sample at a time and records the
 *     samples already decoded, so a large partition is not restarted.
 *
 * The staging buffer has a fixed size (RS_BUF_CAP); it never grows with
 * the size of a frame or with the length of the stream.
 */

#ifdef HAVE_CONFIG_H
#  include <config.h>
#endif

#include <stdlib.h>
#include <string.h>

#include "FLAC/assert.h"
#include "share/alloc.h"
#include "protected/stream_decoder.h"
#include "private/stream_decoder.h"
#include "private/bitmath.h"
#include "private/crc.h"
#include "private/fixed.h"
#include "private/format.h"
#include "private/lpc.h"
#include "private/macros.h"
#include "private/md5.h"
#include "private/memory.h"

/* Fixed size of the compressed-input staging buffer. */
#define RS_BUF_CAP (16u * 1024u)

/* Results of the internal primitives. */
#define RS_OK 0
#define RS_NEED_INPUT 1
#define RS_EOF 2
#define RS_ERROR 3

/* Results of rs_step(). */
#define RP_CONTINUE 0
#define RP_PROGRESS 1
#define RP_NEED 2
#define RP_END 3
#define RP_ERROR 4

enum {
	RSS_SYNC,
	RSS_SKIP_ID3,
	RSS_META_HEADER,
	RSS_STREAMINFO,
	RSS_SEEKTABLE,
	RSS_META_SKIP,
	RSS_META_READ,
	RSS_FRAME_SYNC,
	RSS_FRAME_HEADER,
	RSS_SUBFRAME,
	RSS_SF_CONSTANT,
	RSS_SF_VERBATIM,
	RSS_SF_FIXED,
	RSS_SF_LPC,
	RSS_RESIDUAL,
	RSS_ZERO_PAD,
	RSS_FRAME_CRC
};

enum { SFK_NONE = 0, SFK_CONSTANT, SFK_VERBATIM, SFK_FIXED, SFK_LPC };

/* Counts bits pulled from the reservoir.  Exposed so tests can show that
 * resumption does not rescan input. */
FLAC_API FLAC__uint64 FLAC__stream_decoder_resumable_bits_consumed = 0;

static int rs_step(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs);

/***********************************************************************
 * transport
 ***********************************************************************/

/* 1 byte read, 0 for WOULD_BLOCK, -1 clean EOF, -2 fatal. */
static int rs_fill_more(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	size_t bytes;
	FLAC__StreamDecoderReadStatus status;

	if(rs->source_eof)
		return -1;

	if(rs->pos == rs->len)
		rs->pos = rs->len = 0;
	else if(rs->pos > 0 && (rs->pos >= 2048 || rs->cap - rs->len < 64)) {
		memmove(rs->buf, rs->buf + rs->pos, rs->len - rs->pos);
		rs->len -= rs->pos;
		rs->pos = 0;
	}
	if(rs->len >= rs->cap) {
		rs->failed = true;
		return -2;
	}

	bytes = rs->cap - rs->len;
	if(bytes > 64)
		bytes = 64;

	status = priv->read_callback(decoder, rs->buf + rs->len, &bytes, priv->client_data);

	switch(status) {
		case FLAC__STREAM_DECODER_READ_STATUS_CONTINUE:
			if(bytes == 0)
				return 0;
			if(bytes > rs->cap - rs->len)
				bytes = rs->cap - rs->len;
			rs->len += bytes;
			return 1;
		case FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM:
			rs->source_eof = true;
			return -1;
		case FLAC__STREAM_DECODER_READ_STATUS_WOULD_BLOCK:
			if(bytes != 0) {
				rs->failed = true;
				return -2;
			}
			return 0;
		default: /* ABORT, END_OF_LINK or unknown */
			rs->failed = true;
			return -2;
	}
}

static int rs_prime(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	for(;;) {
		int f;
		if(rs->pos < rs->len)
			return RS_OK;
		f = rs_fill_more(decoder, rs);
		if(f == 1)
			continue;
		if(f == 0)
			return RS_NEED_INPUT;
		if(f == -1)
			return RS_EOF;
		return RS_ERROR;
	}
}

static void rs_crc_feed_bits(FLAC__StreamDecoderResumable *rs, uint64_t v, uint32_t n)
{
	while(n > 0) {
		uint32_t take = 8 - rs->crc_bits;
		uint32_t shift, mask, bits;
		if(take > n)
			take = n;
		shift = n - take;
		if(take >= 8)
			mask = 0xffu;
		else if(take == 0)
			mask = 0;
		else
			mask = (1u << take) - 1u;
		bits = (uint32_t)((v >> shift) & mask);
		rs->crc_byte = (rs->crc_byte << take) | bits;
		rs->crc_bits += take;
		n -= take;
		if(rs->crc_bits == 8) {
			rs->crc = FLAC__CRC16_UPDATE(rs->crc_byte, rs->crc);
			rs->crc_byte = 0;
			rs->crc_bits = 0;
		}
	}
}

static uint64_t rs_take(FLAC__StreamDecoderResumable *rs, uint32_t n)
{
	uint64_t v;
	if(n == 0)
		return 0;
	v = rs->acc >> (64 - n);
	if(rs->crc_on)
		rs_crc_feed_bits(rs, v, n);
	rs->acc <<= n;
	rs->acc_bits -= n;
	FLAC__stream_decoder_resumable_bits_consumed += n;
	return v;
}

static int rs_fill(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs, uint32_t need)
{
	FLAC__ASSERT(need <= 56);
	while(rs->acc_bits < need) {
		int r;
		if(rs->pos >= rs->len) {
			r = rs_prime(decoder, rs);
			if(r != RS_OK)
				return r;
			if(rs->pos >= rs->len)
				return RS_NEED_INPUT;
		}
		rs->acc |= (uint64_t)rs->buf[rs->pos] << (64 - rs->acc_bits - 8);
		rs->acc_bits += 8;
		rs->pos++;
	}
	return RS_OK;
}

static int rs_read_uint(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs, uint32_t bits, FLAC__uint64 *out)
{
	int r;
	if(bits == 0) {
		*out = 0;
		return RS_OK;
	}
	r = rs_fill(decoder, rs, bits);
	if(r != RS_OK) {
		return r;
	}
	*out = rs_take(rs, bits);
	return RS_OK;
}

static int rs_read_i64(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs, uint32_t bits, FLAC__int64 *out)
{
	FLAC__uint64 u = 0;
	int r = rs_read_uint(decoder, rs, bits, &u);
	if(r != RS_OK)
		return r;
	if(bits == 0)
		*out = 0;
	else if(bits >= 64)
		*out = (FLAC__int64)u;
	else {
		uint64_t sign = FLAC__U64L(1) << (bits - 1);
		if(u & sign)
			*out = (FLAC__int64)(u | (~FLAC__U64L(0) << bits));
		else
			*out = (FLAC__int64)u;
	}
	return RS_OK;
}

/* One byte at a byte-aligned position. */
static int rs_read_byte(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs, FLAC__byte *out)
{
	int f;
	if(rs->acc_bits >= 8) {
		*out = (FLAC__byte)rs_take(rs, 8);
		return RS_OK;
	}
	FLAC__ASSERT(rs->acc_bits == 0);
	if(rs->pos < rs->len) {
		*out = rs->buf[rs->pos++];
		return RS_OK;
	}
	f = rs_fill_more(decoder, rs);
	if(f == 1) {
		*out = rs->buf[rs->pos++];
		return RS_OK;
	}
	if(f == 0)
		return RS_NEED_INPUT;
	if(f == -1)
		return RS_EOF;
	return RS_ERROR;
}

/* Unary code.  *zeros persists across calls and is never rescanned. */
static int rs_unary(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs, uint32_t *zeros)
{
	for(;;) {
		if(rs->acc_bits > 0) {
			if(rs->acc == 0) {
				uint32_t t = rs->acc_bits;
				rs_take(rs, t);
				*zeros += t;
				if(*zeros > 0x7fffffffu) {
					rs->failed = true;
					return RS_ERROR;
				}
				continue;
			}
			else {
				uint32_t z = FLAC__clz_uint64(rs->acc);
				rs_take(rs, z + 1);
				*zeros += z;
				return RS_OK;
			}
		}
		{
			int r = rs_fill(decoder, rs, 1);
			if(r != RS_OK)
				return r;
		}
	}
}

/***********************************************************************
 * error reporting / result translation
 ***********************************************************************/

static void rs_send_error(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderErrorStatus status)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	if(priv->error_callback)
		priv->error_callback(decoder, status, priv->client_data);
}

static int rs_translate(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs, int r)
{
	if(r == RS_NEED_INPUT)
		return RP_NEED;
	if(r == RS_ERROR) {
		rs->failed = true;
		decoder->protected_->state = FLAC__STREAM_DECODER_ABORTED;
		return RP_ERROR;
	}
	/* RS_EOF: reaching end of input while merely hunting for the next frame
	 * sync (including after a stray 0xff) is a clean end of stream, just as
	 * the synchronous decoder reports it. */
	if(rs->state == RSS_FRAME_SYNC && rs->got_meta && rs->acc_bits == 0) {
		decoder->protected_->state = FLAC__STREAM_DECODER_END_OF_STREAM;
		rs->ended = 1;
		return RP_END;
	}
	/* A metadata block or frame content was still owed at end of input. */
	rs_send_error(decoder, FLAC__STREAM_DECODER_ERROR_STATUS_LOST_SYNC);
	rs->failed = true;
	decoder->protected_->state = FLAC__STREAM_DECODER_ABORTED;
	return RP_ERROR;
}

static int rs_syntax_error(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs, FLAC__StreamDecoderErrorStatus status)
{
	rs_send_error(decoder, status);
	rs->failed = true;
	decoder->protected_->state = FLAC__STREAM_DECODER_ABORTED;
	return RP_ERROR;
}

#define CHK(expr) do { int _rs_r = (expr); if(_rs_r != RS_OK) return rs_translate(decoder, rs, _rs_r); } while(0)

/***********************************************************************
 * metadata block parsing helpers (bodies are buffered first)
 ***********************************************************************/

static FLAC__bool rs_has_id_filtered(FLAC__StreamDecoder *decoder, const FLAC__byte id[4])
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	size_t i;
	if(priv->metadata_filter_ids_count == 0)
		return false;
	for(i = 0; i < priv->metadata_filter_ids_count; i++)
		if(0 == memcmp(priv->metadata_filter_ids + i * 4, id, 4))
			return true;
	return false;
}

typedef struct { const FLAC__byte *p; size_t len, pos; } RSMem;

static int rsm_bytes(RSMem *m, FLAC__byte *dst, size_t n)
{
	if(n > m->len - m->pos)
		return 0;
	if(dst)
		memcpy(dst, m->p + m->pos, n);
	m->pos += n;
	return 1;
}

static int rsm_u32le(RSMem *m, uint32_t *v)
{
	FLAC__byte b[4];
	if(!rsm_bytes(m, b, 4))
		return 0;
	*v = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
	return 1;
}

static int rsm_u32(RSMem *m, uint32_t *v)
{
	FLAC__byte b[4];
	if(!rsm_bytes(m, b, 4))
		return 0;
	*v = ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | (uint32_t)b[3];
	return 1;
}

static int rs_parse_vorbiscomment(RSMem *m, FLAC__StreamMetadata_VorbisComment *obj)
{
	uint32_t i, len;
	memset(obj, 0, sizeof(*obj));
	if(!rsm_u32le(m, &len))
		return 0;
	obj->vendor_string.length = len;
	obj->vendor_string.entry = safe_malloc_add_2op_(len, 1);
	if(!obj->vendor_string.entry)
		return 0;
	if(!rsm_bytes(m, (FLAC__byte*)obj->vendor_string.entry, len))
		return 0;
	obj->vendor_string.entry[len] = '\0';
	if(!rsm_u32le(m, &obj->num_comments))
		return 0;
	if(obj->num_comments > 100000)
		return 0;
	if(obj->num_comments > 0) {
		obj->comments = safe_calloc_(obj->num_comments, sizeof(FLAC__StreamMetadata_VorbisComment_Entry));
		if(!obj->comments)
			return 0;
	}
	for(i = 0; i < obj->num_comments; i++) {
		if(!rsm_u32le(m, &len))
			break;
		obj->comments[i].length = len;
		obj->comments[i].entry = safe_malloc_add_2op_(len, 1);
		if(!obj->comments[i].entry)
			break;
		if(!rsm_bytes(m, (FLAC__byte*)obj->comments[i].entry, len)) {
			free(obj->comments[i].entry);
			obj->comments[i].entry = NULL;
			break;
		}
		obj->comments[i].entry[len] = '\0';
	}
	obj->num_comments = i;
	return 1;
}

static int rs_parse_cuesheet(RSMem *m, FLAC__StreamMetadata_CueSheet *obj)
{
	uint32_t i, j;
	FLAC__byte b;
	FLAC__byte tmp[258];
	memset(obj, 0, sizeof(*obj));
	if(!rsm_bytes(m, (FLAC__byte*)obj->media_catalog_number, 128))
		return 0;
	{
		FLAC__byte lead[8];
		if(!rsm_bytes(m, lead, 8))
			return 0;
		obj->lead_in = 0;
		for(i = 0; i < 8; i++)
			obj->lead_in = (obj->lead_in << 8) | lead[i];
	}
	if(!rsm_bytes(m, &b, 1))
		return 0;
	obj->is_cd = (b & 0x80) ? true : false;
	if(!rsm_bytes(m, tmp, 258))
		return 0;
	if(!rsm_bytes(m, &b, 1))
		return 0;
	obj->num_tracks = b;
	if(obj->num_tracks > 0) {
		obj->tracks = safe_calloc_(obj->num_tracks, sizeof(FLAC__StreamMetadata_CueSheet_Track));
		if(!obj->tracks)
			return 0;
	}
	for(i = 0; i < obj->num_tracks; i++) {
		FLAC__StreamMetadata_CueSheet_Track *t = &obj->tracks[i];
		FLAC__byte off[8];
		if(!rsm_bytes(m, off, 8))
			return 0;
		t->offset = 0;
		for(j = 0; j < 8; j++)
			t->offset = (t->offset << 8) | off[j];
		if(!rsm_bytes(m, &b, 1))
			return 0;
		t->number = b;
		if(!rsm_bytes(m, (FLAC__byte*)t->isrc, 12))
			return 0;
		if(!rsm_bytes(m, &b, 1))
			return 0;
		t->type = (b >> 7) & 1;
		t->pre_emphasis = (b >> 6) & 1;
		if(!rsm_bytes(m, tmp, 13))
			return 0;
		if(!rsm_bytes(m, &b, 1))
			return 0;
		t->num_indices = b;
		if(t->num_indices > 0) {
			t->indices = safe_calloc_(t->num_indices, sizeof(FLAC__StreamMetadata_CueSheet_Index));
			if(!t->indices)
				return 0;
		}
		for(j = 0; j < t->num_indices; j++) {
			FLAC__StreamMetadata_CueSheet_Index *idx = &t->indices[j];
			FLAC__byte io[8];
			if(!rsm_bytes(m, io, 8))
				return 0;
			idx->offset = 0;
			{
				uint32_t k;
				for(k = 0; k < 8; k++)
					idx->offset = (idx->offset << 8) | io[k];
			}
			if(!rsm_bytes(m, &b, 1))
				return 0;
			idx->number = b;
			if(!rsm_bytes(m, tmp, 3))
				return 0;
		}
	}
	return 1;
}

static int rs_parse_picture(RSMem *m, FLAC__StreamMetadata_Picture *obj)
{
	uint32_t len;
	memset(obj, 0, sizeof(*obj));
	if(!rsm_u32(m, &obj->type))
		return 0;
	if(!rsm_u32(m, &len))
		return 0;
	obj->mime_type = safe_malloc_add_2op_(len, 1);
	if(!obj->mime_type)
		return 0;
	if(!rsm_bytes(m, (FLAC__byte*)obj->mime_type, len))
		return 0;
	obj->mime_type[len] = '\0';
	if(!rsm_u32(m, &len))
		return 0;
	obj->description = safe_malloc_add_2op_(len, 1);
	if(!obj->description)
		return 0;
	if(!rsm_bytes(m, (FLAC__byte*)obj->description, len))
		return 0;
	obj->description[len] = '\0';
	if(!rsm_u32(m, &obj->width) || !rsm_u32(m, &obj->height) ||
	   !rsm_u32(m, &obj->depth) || !rsm_u32(m, &obj->colors))
		return 0;
	if(!rsm_u32(m, &len))
		return 0;
	obj->data_length = len;
	if(len > 0) {
		obj->data = safe_malloc_(len);
		if(!obj->data)
			return 0;
		if(!rsm_bytes(m, obj->data, len))
			return 0;
	}
	return 1;
}

/***********************************************************************
 * output buffers
 ***********************************************************************/

static FLAC__bool rs_allocate_output(FLAC__StreamDecoder *decoder, uint32_t size, uint32_t channels, uint32_t bps)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	uint32_t i;
	FLAC__int32 *tmp;

	if(size <= priv->output_capacity && channels <= priv->output_channels &&
	   (bps < 32 || priv->side_subframe != 0))
		return true;

	for(i = 0; i < FLAC__MAX_CHANNELS; i++) {
		if(priv->output[i]) {
			free(priv->output[i] - 4);
			priv->output[i] = 0;
		}
		if(priv->residual_unaligned[i]) {
			free(priv->residual_unaligned[i]);
			priv->residual_unaligned[i] = priv->residual[i] = 0;
		}
	}
	if(priv->side_subframe) {
		free(priv->side_subframe);
		priv->side_subframe = 0;
	}

	if(priv->output_capacity > size)
		size = priv->output_capacity;

	for(i = 0; i < channels; i++) {
		tmp = safe_malloc_muladd2_(sizeof(FLAC__int32), size, 4);
		if(!tmp) {
			decoder->protected_->state = FLAC__STREAM_DECODER_MEMORY_ALLOCATION_ERROR;
			return false;
		}
		memset(tmp, 0, sizeof(FLAC__int32) * 4);
		priv->output[i] = tmp + 4;
		if(!FLAC__memory_alloc_aligned_int32_array(size, &priv->residual_unaligned[i], &priv->residual[i])) {
			decoder->protected_->state = FLAC__STREAM_DECODER_MEMORY_ALLOCATION_ERROR;
			return false;
		}
	}
	if(bps == 32) {
		priv->side_subframe = safe_malloc_mul_2op_p(sizeof(FLAC__int64), size);
		if(!priv->side_subframe) {
			decoder->protected_->state = FLAC__STREAM_DECODER_MEMORY_ALLOCATION_ERROR;
			return false;
		}
	}
	priv->output_capacity = size;
	priv->output_channels = channels;
	return true;
}

static void rs_undo_channel_coding(FLAC__StreamDecoder *decoder)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	FLAC__Frame *frame = &priv->frame;
	uint32_t i;
	switch(frame->header.channel_assignment) {
		case FLAC__CHANNEL_ASSIGNMENT_INDEPENDENT:
			break;
		case FLAC__CHANNEL_ASSIGNMENT_LEFT_SIDE:
			for(i = 0; i < frame->header.blocksize; i++)
				if(priv->side_subframe_in_use)
					priv->output[1][i] = priv->output[0][i] - (FLAC__int32)priv->side_subframe[i];
				else
					priv->output[1][i] = priv->output[0][i] - priv->output[1][i];
			break;
		case FLAC__CHANNEL_ASSIGNMENT_RIGHT_SIDE:
			for(i = 0; i < frame->header.blocksize; i++)
				if(priv->side_subframe_in_use)
					priv->output[0][i] = priv->output[1][i] + (FLAC__int32)priv->side_subframe[i];
				else
					priv->output[0][i] += priv->output[1][i];
			break;
		case FLAC__CHANNEL_ASSIGNMENT_MID_SIDE:
			for(i = 0; i < frame->header.blocksize; i++) {
				if(!priv->side_subframe_in_use) {
					FLAC__int32 mid, side;
					mid = priv->output[0][i];
					side = priv->output[1][i];
					mid = (FLAC__int32)(((uint32_t)mid) << 1);
					mid |= (side & 1);
					priv->output[0][i] = (mid + side) >> 1;
					priv->output[1][i] = (mid - side) >> 1;
				}
				else {
					FLAC__int64 mid;
					mid = ((uint64_t)priv->output[0][i]) << 1;
					mid |= (priv->side_subframe[i] & 1);
					priv->output[0][i] = (FLAC__int32)((mid + priv->side_subframe[i]) >> 1);
					priv->output[1][i] = (FLAC__int32)((mid - priv->side_subframe[i]) >> 1);
				}
			}
			break;
		default:
			break;
	}
}

/***********************************************************************
 * metadata completion
 ***********************************************************************/

static int rs_complete_meta(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	rs->got_meta = true;
	decoder->protected_->state = FLAC__STREAM_DECODER_READ_METADATA;
	if(rs->last_meta) {
		rs->state = RSS_FRAME_SYNC;
		rs->sync_prev_ff = false;
	}
	else {
		rs->state = RSS_META_HEADER;
		rs->mh_stage = 0;
	}
	return RP_PROGRESS;
}

/***********************************************************************
 * metadata: STREAMINFO
 ***********************************************************************/

static int rs_run_streaminfo(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	FLAC__StreamMetadata_StreamInfo *si = &priv->stream_info.data.stream_info;
	FLAC__uint64 u;

	while(rs->si_stage <= 12) {
		switch(rs->si_stage) {
			case 0: CHK(rs_read_uint(decoder, rs, FLAC__STREAM_METADATA_STREAMINFO_MIN_BLOCK_SIZE_LEN, &u)); si->min_blocksize = (FLAC__uint32)u; break;
			case 1: CHK(rs_read_uint(decoder, rs, FLAC__STREAM_METADATA_STREAMINFO_MAX_BLOCK_SIZE_LEN, &u)); si->max_blocksize = (FLAC__uint32)u; break;
			case 2: CHK(rs_read_uint(decoder, rs, FLAC__STREAM_METADATA_STREAMINFO_MIN_FRAME_SIZE_LEN, &u)); si->min_framesize = (FLAC__uint32)u; break;
			case 3: CHK(rs_read_uint(decoder, rs, FLAC__STREAM_METADATA_STREAMINFO_MAX_FRAME_SIZE_LEN, &u)); si->max_framesize = (FLAC__uint32)u; break;
			case 4: CHK(rs_read_uint(decoder, rs, FLAC__STREAM_METADATA_STREAMINFO_SAMPLE_RATE_LEN, &u)); si->sample_rate = (FLAC__uint32)u; break;
			case 5: CHK(rs_read_uint(decoder, rs, FLAC__STREAM_METADATA_STREAMINFO_CHANNELS_LEN, &u)); si->channels = (FLAC__uint32)u + 1; break;
			case 6: CHK(rs_read_uint(decoder, rs, FLAC__STREAM_METADATA_STREAMINFO_BITS_PER_SAMPLE_LEN, &u)); si->bits_per_sample = (FLAC__uint32)u + 1; break;
			case 7: CHK(rs_read_uint(decoder, rs, 32, &u)); rs->si_hi = (FLAC__uint32)u; break;
			case 8: CHK(rs_read_uint(decoder, rs, 4, &u)); si->total_samples = ((FLAC__uint64)rs->si_hi << 4) | (FLAC__uint64)u; break;
			case 9: CHK(rs_read_uint(decoder, rs, 32, &u)); si->md5sum[0] = (FLAC__byte)(u >> 24); si->md5sum[1] = (FLAC__byte)(u >> 16); si->md5sum[2] = (FLAC__byte)(u >> 8); si->md5sum[3] = (FLAC__byte)u; break;
			case 10: CHK(rs_read_uint(decoder, rs, 32, &u)); si->md5sum[4] = (FLAC__byte)(u >> 24); si->md5sum[5] = (FLAC__byte)(u >> 16); si->md5sum[6] = (FLAC__byte)(u >> 8); si->md5sum[7] = (FLAC__byte)u; break;
			case 11: CHK(rs_read_uint(decoder, rs, 32, &u)); si->md5sum[8] = (FLAC__byte)(u >> 24); si->md5sum[9] = (FLAC__byte)(u >> 16); si->md5sum[10] = (FLAC__byte)(u >> 8); si->md5sum[11] = (FLAC__byte)u; break;
			case 12: CHK(rs_read_uint(decoder, rs, 32, &u)); si->md5sum[12] = (FLAC__byte)(u >> 24); si->md5sum[13] = (FLAC__byte)(u >> 16); si->md5sum[14] = (FLAC__byte)(u >> 8); si->md5sum[15] = (FLAC__byte)u; break;
			default: break;
		}
		rs->si_stage++;
	}

	priv->stream_info.type = FLAC__METADATA_TYPE_STREAMINFO;
	priv->stream_info.is_last = rs->last_meta;
	priv->stream_info.length = rs->meta_length;
	priv->has_stream_info = true;

	if(0 == memcmp(si->md5sum, "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 16))
		priv->do_md5_checking = false;

	if(priv->metadata_filter[FLAC__METADATA_TYPE_STREAMINFO] && priv->metadata_callback)
		priv->metadata_callback(decoder, &priv->stream_info, priv->client_data);

	/* STREAMINFO is 34 bytes; ignore any extra. */
	if(rs->meta_length > 34) {
		rs->meta_remaining = rs->meta_length - 34;
		rs->state = RSS_META_SKIP;
		/* keep got_meta bookkeeping for completion */
		return RP_CONTINUE;
	}
	return rs_complete_meta(decoder, rs);
}

/***********************************************************************
 * metadata: SEEKTABLE
 ***********************************************************************/

static int rs_run_seektable(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	FLAC__uint64 u;

	while(rs->sk_k < priv->seek_table.data.seek_table.num_points) {
		FLAC__StreamMetadata_SeekPoint *pt = &priv->seek_table.data.seek_table.points[rs->sk_k];
		switch(rs->sk_field) {
			case 0: CHK(rs_read_uint(decoder, rs, 32, &u)); rs->sk_hi = (FLAC__uint32)u; break;
			case 1: CHK(rs_read_uint(decoder, rs, 32, &u)); pt->sample_number = ((FLAC__uint64)rs->sk_hi << 32) | u; break;
			case 2: CHK(rs_read_uint(decoder, rs, 32, &u)); rs->sk_hi = (FLAC__uint32)u; break;
			case 3: CHK(rs_read_uint(decoder, rs, 32, &u)); pt->stream_offset = ((FLAC__uint64)rs->sk_hi << 32) | u; break;
			case 4: CHK(rs_read_uint(decoder, rs, 16, &u)); pt->frame_samples = (FLAC__uint32)u; rs->sk_k++; rs->sk_field = 0; continue;
			default: break;
		}
		rs->sk_field++;
	}

	priv->seek_table.type = FLAC__METADATA_TYPE_SEEKTABLE;
	priv->seek_table.is_last = rs->last_meta;
	priv->seek_table.length = rs->meta_length;
	priv->has_seek_table = true;
	if(priv->metadata_filter[FLAC__METADATA_TYPE_SEEKTABLE] && priv->metadata_callback)
		priv->metadata_callback(decoder, &priv->seek_table, priv->client_data);
	return rs_complete_meta(decoder, rs);
}

/***********************************************************************
 * metadata: requested bodies
 ***********************************************************************/

static int rs_run_meta_read(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	FLAC__StreamMetadata *block = &rs->block;
	RSMem m;
	int ok = 1;

	while(rs->meta_body_pos < rs->meta_body_len) {
		FLAC__byte b;
		CHK(rs_read_byte(decoder, rs, &b));
		rs->meta_body[rs->meta_body_pos++] = b;
	}

	m.p = rs->meta_body;
	m.len = rs->meta_body_len;
	m.pos = 0;
	switch(block->type) {
		case FLAC__METADATA_TYPE_PADDING:
			break;
		case FLAC__METADATA_TYPE_APPLICATION:
			if(rs->meta_body_len < 4) { ok = 0; break; }
			memcpy(block->data.application.id, rs->meta_body, 4);
			block->data.application.data = NULL;
			if(rs->meta_body_len > 4) {
				block->data.application.data = safe_malloc_(rs->meta_body_len - 4);
				if(!block->data.application.data) { ok = 0; break; }
				memcpy(block->data.application.data, rs->meta_body + 4, rs->meta_body_len - 4);
			}
			break;
		case FLAC__METADATA_TYPE_VORBIS_COMMENT:
			ok = rs_parse_vorbiscomment(&m, &block->data.vorbis_comment);
			break;
		case FLAC__METADATA_TYPE_CUESHEET:
			ok = rs_parse_cuesheet(&m, &block->data.cue_sheet);
			break;
		case FLAC__METADATA_TYPE_PICTURE:
			ok = rs_parse_picture(&m, &block->data.picture);
			break;
		default:
			block->data.unknown.data = NULL;
			if(rs->meta_body_len > 0) {
				block->data.unknown.data = safe_malloc_(rs->meta_body_len);
				if(!block->data.unknown.data) { ok = 0; break; }
				memcpy(block->data.unknown.data, rs->meta_body, rs->meta_body_len);
			}
			break;
	}

	if(ok && (!rs->meta_check_id || rs_has_id_filtered(decoder, block->data.application.id))) {
		if(rs->meta_deliver && priv->metadata_callback)
			priv->metadata_callback(decoder, block, priv->client_data);
	}
	FLAC__stream_decoder_resumable_block_free(block);
	free(rs->meta_body);
	rs->meta_body = NULL;
	if(!ok)
		return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_BAD_METADATA);
	return rs_complete_meta(decoder, rs);
}

/***********************************************************************
 * metadata: header, skip and dispatch
 ***********************************************************************/

static int rs_run_meta_header(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	FLAC__uint64 u;

	while(rs->mh_stage < 3) {
		switch(rs->mh_stage) {
			case 0: CHK(rs_read_uint(decoder, rs, 1, &u)); rs->last_meta = (u != 0); break;
			case 1: CHK(rs_read_uint(decoder, rs, FLAC__STREAM_METADATA_TYPE_LEN, &u)); rs->meta_type = (FLAC__uint32)u; break;
			case 2: CHK(rs_read_uint(decoder, rs, FLAC__STREAM_METADATA_LENGTH_LEN, &u)); rs->meta_length = (FLAC__uint32)u; break;
			default: break;
		}
		rs->mh_stage++;
	}

	decoder->protected_->state = FLAC__STREAM_DECODER_READ_METADATA;

	if(rs->meta_type == FLAC__METADATA_TYPE_STREAMINFO) {
		if(rs->meta_length < 34)
			return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_BAD_METADATA);
		rs->si_stage = 0;
		rs->state = RSS_STREAMINFO;
		return RP_CONTINUE;
	}
	if(rs->meta_type == FLAC__METADATA_TYPE_SEEKTABLE) {
		priv->has_seek_table = false;
		free(priv->seek_table.data.seek_table.points);
		priv->seek_table.data.seek_table.points = NULL;
		priv->seek_table.data.seek_table.num_points = 0;
		if(rs->meta_length == 0)
			return rs_complete_meta(decoder, rs);
		if(rs->meta_length % FLAC__STREAM_METADATA_SEEKPOINT_LENGTH)
			return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_BAD_METADATA);
		priv->seek_table.data.seek_table.num_points = rs->meta_length / FLAC__STREAM_METADATA_SEEKPOINT_LENGTH;
		priv->seek_table.data.seek_table.points = safe_calloc_(priv->seek_table.data.seek_table.num_points, sizeof(FLAC__StreamMetadata_SeekPoint));
		if(!priv->seek_table.data.seek_table.points) {
			decoder->protected_->state = FLAC__STREAM_DECODER_MEMORY_ALLOCATION_ERROR;
			rs->failed = true;
			return RP_ERROR;
		}
		rs->sk_k = 0;
		rs->sk_field = 0;
		rs->state = RSS_SEEKTABLE;
		return RP_CONTINUE;
	}

	{
		FLAC__bool deliver = priv->metadata_filter[rs->meta_type] ? true : false;
		FLAC__bool check_id = false;
		if(rs->meta_type == FLAC__METADATA_TYPE_APPLICATION && !deliver && priv->metadata_filter_ids_count > 0) {
			deliver = true;
			check_id = true;
		}
		if(!deliver) {
			rs->meta_remaining = rs->meta_length;
			rs->state = RSS_META_SKIP;
			return RP_CONTINUE;
		}
		rs->meta_deliver = deliver;
		rs->meta_check_id = check_id;
		memset(&rs->block, 0, sizeof(rs->block));
		rs->block.type = (FLAC__MetadataType)rs->meta_type;
		rs->block.is_last = rs->last_meta;
		rs->block.length = rs->meta_length;
		if(rs->meta_length > 0) {
			rs->meta_body = safe_malloc_(rs->meta_length);
			if(!rs->meta_body) {
				decoder->protected_->state = FLAC__STREAM_DECODER_MEMORY_ALLOCATION_ERROR;
				rs->failed = true;
				return RP_ERROR;
			}
		}
		else
			rs->meta_body = NULL;
		rs->meta_body_len = rs->meta_length;
		rs->meta_body_pos = 0;
		rs->state = RSS_META_READ;
		return RP_CONTINUE;
	}
}

static int rs_run_meta_skip(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	decoder->protected_->state = FLAC__STREAM_DECODER_READ_METADATA;
	while(rs->meta_remaining > 0) {
		int f;
		if(rs->acc_bits >= 8) {
			rs_take(rs, 8);
			rs->meta_remaining--;
			continue;
		}
		FLAC__ASSERT(rs->acc_bits == 0);
		if(rs->pos < rs->len) {
			size_t k = rs->len - rs->pos;
			if(k > rs->meta_remaining)
				k = rs->meta_remaining;
			rs->pos += k;
			rs->meta_remaining -= (uint32_t)k;
			continue;
		}
		f = rs_fill_more(decoder, rs);
		if(f == 0)
			return RP_NEED;
		if(f < 0)
			return rs_translate(decoder, rs, f == -1 ? RS_EOF : RS_ERROR);
	}
	return rs_complete_meta(decoder, rs);
}

/***********************************************************************
 * frame header
 ***********************************************************************/

/* Returns a raw RS_* code; the caller translates it exactly once. */
static int rs_fh_byte(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs, FLAC__byte *out)
{
	FLAC__uint64 u;
	int r = rs_read_uint(decoder, rs, 8, &u);
	if(r != RS_OK)
		return r;
	*out = (FLAC__byte)u;
	return RS_OK;
}


/* Returns RP_* (except RP_NEED, which is impossible here because
 * rs_fh_byte translates it). */
static int rs_run_frame_header(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	FLAC__Frame *frame = &priv->frame;
	FLAC__byte crc8;
	FLAC__bool is_unparseable = false;
	int r;

	if(rs->fh_stage == 0) {
		rs->raw_header[0] = 0xff;
		rs->raw_header_len = 2;
		if(rs->raw_header[1] & 0x02)
			is_unparseable = true;
		rs->fh_stage = 1;
	}
	if(rs->fh_stage == 1) {
		r = rs_fh_byte(decoder, rs, &rs->raw_header[2]);
		if(r != RS_OK) return rs_translate(decoder, rs, r);
		rs->raw_header_len = 3;
		rs->fh_stage = 2;
	}
	if(rs->fh_stage == 2) {
		r = rs_fh_byte(decoder, rs, &rs->raw_header[3]);
		if(r != RS_OK) return rs_translate(decoder, rs, r);
		rs->raw_header_len = 4;
		switch(rs->raw_header[2] >> 4) {
			case 0: is_unparseable = true; break;
			case 1: frame->header.blocksize = 192; break;
			case 2: case 3: case 4: case 5: frame->header.blocksize = 576u << ((rs->raw_header[2] >> 4) - 2); break;
			case 6: case 7: rs->blocksize_hint = (rs->raw_header[2] >> 4); break;
			default: frame->header.blocksize = 256u << ((rs->raw_header[2] >> 4) - 8); break;
		}
		switch(rs->raw_header[2] & 0x0f) {
			case 0:
				if(priv->has_stream_info) frame->header.sample_rate = priv->stream_info.data.stream_info.sample_rate;
				else is_unparseable = true;
				break;
			case 1: frame->header.sample_rate = 88200; break;
			case 2: frame->header.sample_rate = 176400; break;
			case 3: frame->header.sample_rate = 192000; break;
			case 4: frame->header.sample_rate = 8000; break;
			case 5: frame->header.sample_rate = 16000; break;
			case 6: frame->header.sample_rate = 22050; break;
			case 7: frame->header.sample_rate = 24000; break;
			case 8: frame->header.sample_rate = 32000; break;
			case 9: frame->header.sample_rate = 44100; break;
			case 10: frame->header.sample_rate = 48000; break;
			case 11: frame->header.sample_rate = 96000; break;
			case 12: case 13: case 14: rs->sample_rate_hint = (rs->raw_header[2] & 0x0f); break;
			case 15:
				return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_BAD_HEADER);
		}
		{
			uint32_t ch = (uint32_t)(rs->raw_header[3] >> 4);
			if(ch & 8) {
				frame->header.channels = 2;
				switch(ch & 7) {
					case 0: frame->header.channel_assignment = FLAC__CHANNEL_ASSIGNMENT_LEFT_SIDE; break;
					case 1: frame->header.channel_assignment = FLAC__CHANNEL_ASSIGNMENT_RIGHT_SIDE; break;
					case 2: frame->header.channel_assignment = FLAC__CHANNEL_ASSIGNMENT_MID_SIDE; break;
					default: is_unparseable = true; break;
				}
			}
			else {
				frame->header.channels = ch + 1;
				frame->header.channel_assignment = FLAC__CHANNEL_ASSIGNMENT_INDEPENDENT;
			}
		}
		switch((rs->raw_header[3] & 0x0e) >> 1) {
			case 0:
				if(priv->has_stream_info) frame->header.bits_per_sample = priv->stream_info.data.stream_info.bits_per_sample;
				else is_unparseable = true;
				break;
			case 1: frame->header.bits_per_sample = 8; break;
			case 2: frame->header.bits_per_sample = 12; break;
			case 3: is_unparseable = true; break;
			case 4: frame->header.bits_per_sample = 16; break;
			case 5: frame->header.bits_per_sample = 20; break;
			case 6: frame->header.bits_per_sample = 24; break;
			case 7: frame->header.bits_per_sample = 32; break;
		}
		if(rs->raw_header[3] & 0x01)
			is_unparseable = true;
		rs->fh_stage = 3;
	}
	if(rs->fh_stage == 3) {
		for(;;) {
			FLAC__byte b;
			if(!rs->utf8_started) {
				r = rs_fh_byte(decoder, rs, &b);
				if(r != RS_OK) return rs_translate(decoder, rs, r);
				rs->raw_header[rs->raw_header_len++] = b;
				rs->utf8_started = true;
				rs->utf8_val = 0;
				if(!(b & 0x80)) { rs->utf8_val = b; rs->utf8_rem = 0; }
				else if((b & 0xE0) == 0xC0) { rs->utf8_val = b & 0x1F; rs->utf8_rem = 1; }
				else if((b & 0xF0) == 0xE0) { rs->utf8_val = b & 0x0F; rs->utf8_rem = 2; }
				else if((b & 0xF8) == 0xF0) { rs->utf8_val = b & 0x07; rs->utf8_rem = 3; }
				else if((b & 0xFC) == 0xF8) { rs->utf8_val = b & 0x03; rs->utf8_rem = 4; }
				else if((b & 0xFE) == 0xFC) { rs->utf8_val = b & 0x01; rs->utf8_rem = 5; }
				else if(b == 0xFE) { rs->utf8_val = 0; rs->utf8_rem = 6; }
				else { rs->utf8_val = FLAC__U64L(0xffffffffffffffff); rs->utf8_rem = 0; }
			}
			else if(rs->utf8_rem > 0) {
				r = rs_fh_byte(decoder, rs, &b);
				if(r != RS_OK) return rs_translate(decoder, rs, r);
				rs->raw_header[rs->raw_header_len++] = b;
				if(!(b & 0x80) || (b & 0x40)) { rs->utf8_val = FLAC__U64L(0xffffffffffffffff); rs->utf8_rem = 0; }
				else { rs->utf8_val = (rs->utf8_val << 6) | (b & 0x3F); rs->utf8_rem--; }
			}
			else
				break;
		}
		{
			FLAC__bool variable = (rs->raw_header[1] & 0x01) ? true : false;
			if(priv->has_stream_info && priv->stream_info.data.stream_info.min_blocksize != priv->stream_info.data.stream_info.max_blocksize)
				variable = true;
			if(variable) {
				if(rs->utf8_val == FLAC__U64L(0xffffffffffffffff))
					return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_BAD_HEADER);
				frame->header.number_type = FLAC__FRAME_NUMBER_TYPE_SAMPLE_NUMBER;
				frame->header.number.sample_number = rs->utf8_val;
			}
			else {
				if(rs->utf8_val > 0xffffffffULL)
					return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_BAD_HEADER);
				frame->header.number_type = FLAC__FRAME_NUMBER_TYPE_FRAME_NUMBER;
				frame->header.number.frame_number = (FLAC__uint32)rs->utf8_val;
			}
		}
		rs->fh_stage = 5;
	}
	if(rs->fh_stage == 5) {
		uint32_t need = 0;
		if(rs->blocksize_hint == 6) need = 1;
		else if(rs->blocksize_hint == 7) need = 2;
		while(rs->fh_hint_read < need) {
			FLAC__byte b;
			r = rs_fh_byte(decoder, rs, &b);
			if(r != RS_OK) return rs_translate(decoder, rs, r);
			rs->fh_hint_bytes[rs->fh_hint_read++] = b;
		}
		if(rs->blocksize_hint) {
			uint32_t v = rs->fh_hint_bytes[0];
			if(rs->blocksize_hint == 7)
				v = (v << 8) | rs->fh_hint_bytes[1];
			frame->header.blocksize = v + 1;
			if(frame->header.blocksize > 65535)
				return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_BAD_HEADER);
			rs->raw_header[rs->raw_header_len++] = rs->fh_hint_bytes[0];
			if(rs->blocksize_hint == 7)
				rs->raw_header[rs->raw_header_len++] = rs->fh_hint_bytes[1];
		}
		rs->fh_hint_read = 0;
		rs->fh_stage = 6;
	}
	if(rs->fh_stage == 6) {
		uint32_t need = 0;
		if(rs->sample_rate_hint == 12) need = 1;
		else if(rs->sample_rate_hint) need = 2;
		while(rs->fh_hint_read < need) {
			FLAC__byte b;
			r = rs_fh_byte(decoder, rs, &b);
			if(r != RS_OK) return rs_translate(decoder, rs, r);
			rs->fh_hint_bytes[rs->fh_hint_read++] = b;
		}
		if(rs->sample_rate_hint) {
			uint32_t v = rs->fh_hint_bytes[0];
			rs->raw_header[rs->raw_header_len++] = rs->fh_hint_bytes[0];
			if(rs->sample_rate_hint == 12)
				frame->header.sample_rate = v * 1000;
			else {
				v = (v << 8) | rs->fh_hint_bytes[1];
				rs->raw_header[rs->raw_header_len++] = rs->fh_hint_bytes[1];
				if(rs->sample_rate_hint == 13)
					frame->header.sample_rate = v;
				else
					frame->header.sample_rate = v * 10;
			}
		}
		rs->fh_hint_read = 0;
		rs->fh_stage = 7;
	}
	if(rs->fh_stage == 7) {
		r = rs_fh_byte(decoder, rs, &crc8);
		if(r != RS_OK) return rs_translate(decoder, rs, r);
		if(FLAC__crc8(rs->raw_header, rs->raw_header_len) != crc8)
			return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_BAD_HEADER);
		rs->fh_stage = 8;
	}
	if(rs->fh_stage == 8) {
		priv->next_fixed_block_size = 0;
		if(frame->header.number_type == FLAC__FRAME_NUMBER_TYPE_FRAME_NUMBER) {
			FLAC__uint32 x = frame->header.number.frame_number;
			frame->header.number_type = FLAC__FRAME_NUMBER_TYPE_SAMPLE_NUMBER;
			if(priv->fixed_block_size)
				frame->header.number.sample_number = (FLAC__uint64)priv->fixed_block_size * x;
			else if(priv->has_stream_info) {
				if(priv->stream_info.data.stream_info.min_blocksize == priv->stream_info.data.stream_info.max_blocksize) {
					frame->header.number.sample_number = (FLAC__uint64)priv->stream_info.data.stream_info.min_blocksize * x;
					priv->next_fixed_block_size = priv->stream_info.data.stream_info.max_blocksize;
				}
				else
					is_unparseable = true;
			}
			else if(x == 0) {
				frame->header.number.sample_number = 0;
				priv->next_fixed_block_size = frame->header.blocksize;
			}
			else
				frame->header.number.sample_number = (FLAC__uint64)frame->header.blocksize * x;
		}
		if(is_unparseable)
			return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_UNPARSEABLE_STREAM);
		if(frame->header.channels == 0 || frame->header.channels > FLAC__MAX_CHANNELS ||
		   frame->header.bits_per_sample < 4 || frame->header.bits_per_sample > 32 ||
		   frame->header.blocksize == 0 || frame->header.blocksize > 65535)
			return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_UNPARSEABLE_STREAM);
		if(!rs_allocate_output(decoder, frame->header.blocksize, frame->header.channels, frame->header.bits_per_sample)) {
			rs->failed = true;
			return RP_ERROR;
		}
		priv->side_subframe_in_use = false;
		rs->channel = 0;
		rs->sf_kind = SFK_NONE;
		rs->sf_stage = 0;
		rs->state = RSS_SUBFRAME;
		return RP_CONTINUE;
	}
	return RP_CONTINUE;
}

/***********************************************************************
 * subframes
 ***********************************************************************/

static int rs_finish_subframe(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	FLAC__Frame *frame = &priv->frame;
	uint32_t ch = rs->channel;
	uint32_t i;

	if(rs->sf_wasted) {
		if(rs->sf_bps + rs->sf_wasted < 33) {
			for(i = 0; i < frame->header.blocksize; i++)
				priv->output[ch][i] = (FLAC__int32)((uint32_t)priv->output[ch][i] << rs->sf_wasted);
		}
		else {
			priv->side_subframe_in_use = true;
			for(i = 0; i < frame->header.blocksize; i++)
				priv->side_subframe[i] = ((FLAC__int64)priv->output[ch][i]) << rs->sf_wasted;
		}
	}

	rs->channel++;
	rs->sf_kind = SFK_NONE;
	rs->sf_stage = 0;
	rs->state = RSS_SUBFRAME;
	return RP_CONTINUE;
}

static int rs_run_subframe(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	FLAC__Frame *frame = &priv->frame;
	FLAC__uint64 u;

	if(rs->channel >= frame->header.channels) {
		rs->state = RSS_ZERO_PAD;
		return RP_CONTINUE;
	}

	if(rs->sf_stage == 0) {
		uint32_t bps = frame->header.bits_per_sample;
		switch(frame->header.channel_assignment) {
			case FLAC__CHANNEL_ASSIGNMENT_LEFT_SIDE:
				if(rs->channel == 1) bps++;
				break;
			case FLAC__CHANNEL_ASSIGNMENT_RIGHT_SIDE:
				if(rs->channel == 0) bps++;
				break;
			case FLAC__CHANNEL_ASSIGNMENT_MID_SIDE:
				if(rs->channel == 1) bps++;
				break;
			default:
				break;
		}
		rs->subframe_bps = bps;
		CHK(rs_read_uint(decoder, rs, 8, &u));
		rs->sf_type = (uint32_t)u & 0xfe;
		rs->sf_wasted = ((uint32_t)u & 1) ? 1 : 0;
		rs->sf_stage = 1;
		rs->sf_uni = 0;
	}
	if(rs->sf_stage == 1) {
		if(rs->sf_wasted) {
			int r = rs_unary(decoder, rs, &rs->sf_uni);
			if(r != RS_OK)
				return rs_translate(decoder, rs, r);
			rs->sf_wasted = rs->sf_uni + 1;
		}
		else
			rs->sf_wasted = 0;
		if(rs->sf_wasted >= rs->subframe_bps ||
		   rs->subframe_bps <= rs->sf_wasted)
			return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_LOST_SYNC);
		rs->sf_bps = rs->subframe_bps - rs->sf_wasted;
		frame->subframes[rs->channel].wasted_bits = rs->sf_wasted;
		rs->sf_index = 0;

		if(rs->sf_type & 0x80)
			return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_LOST_SYNC);
		if(rs->sf_type == 0) {
			rs->sf_kind = SFK_CONSTANT;
			rs->state = RSS_SF_CONSTANT;
		}
		else if(rs->sf_type == 2) {
			rs->sf_kind = SFK_VERBATIM;
			rs->state = RSS_SF_VERBATIM;
		}
		else if(rs->sf_type < 16)
			return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_UNPARSEABLE_STREAM);
		else if(rs->sf_type <= 24) {
			rs->sf_order = (rs->sf_type >> 1) & 7;
			if(frame->header.blocksize <= rs->sf_order)
				return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_LOST_SYNC);
			rs->sf_kind = SFK_FIXED;
			rs->sf_stage = 0;
			rs->state = RSS_SF_FIXED;
		}
		else if(rs->sf_type < 64)
			return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_UNPARSEABLE_STREAM);
		else {
			rs->sf_order = ((rs->sf_type >> 1) & 31) + 1;
			if(frame->header.blocksize <= rs->sf_order)
				return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_LOST_SYNC);
			rs->sf_kind = SFK_LPC;
			rs->sf_stage = 0;
			rs->state = RSS_SF_LPC;
		}
	}
	return RP_CONTINUE;
}

static int rs_run_sf_constant(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	FLAC__Frame *frame = &priv->frame;
	FLAC__Subframe_Constant *sf = &frame->subframes[rs->channel].data.constant;
	FLAC__int64 v;
	uint32_t i;

	frame->subframes[rs->channel].type = FLAC__SUBFRAME_TYPE_CONSTANT;
	CHK(rs_read_i64(decoder, rs, rs->sf_bps, &v));
	sf->value = v;
	if(rs->sf_bps <= 32) {
		for(i = 0; i < frame->header.blocksize; i++)
			priv->output[rs->channel][i] = (FLAC__int32)v;
	}
	else {
		priv->side_subframe_in_use = true;
		for(i = 0; i < frame->header.blocksize; i++)
			priv->side_subframe[i] = v;
	}
	return rs_finish_subframe(decoder, rs);
}

static int rs_run_sf_verbatim(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	FLAC__Frame *frame = &priv->frame;
	FLAC__Subframe_Verbatim *sf = &frame->subframes[rs->channel].data.verbatim;

	frame->subframes[rs->channel].type = FLAC__SUBFRAME_TYPE_VERBATIM;
	if(rs->sf_bps < 33) {
		FLAC__int32 *residual = priv->residual[rs->channel];
		sf->data_type = FLAC__VERBATIM_SUBFRAME_DATA_TYPE_INT32;
		sf->data.int32 = residual;
		while(rs->sf_index < frame->header.blocksize) {
			FLAC__int64 v;
			CHK(rs_read_i64(decoder, rs, rs->sf_bps, &v));
			residual[rs->sf_index++] = (FLAC__int32)v;
		}
		if(rs->sf_index == frame->header.blocksize) {
			memcpy(priv->output[rs->channel], residual, sizeof(FLAC__int32) * frame->header.blocksize);
			rs->sf_index = 0; /* prevent re-copy on re-entry */
		}
	}
	else {
		FLAC__int64 *side = priv->side_subframe;
		sf->data_type = FLAC__VERBATIM_SUBFRAME_DATA_TYPE_INT64;
		sf->data.int64 = side;
		priv->side_subframe_in_use = true;
		while(rs->sf_index < frame->header.blocksize) {
			FLAC__int64 v;
			CHK(rs_read_i64(decoder, rs, rs->sf_bps, &v));
			side[rs->sf_index++] = v;
		}
	}
	return rs_finish_subframe(decoder, rs);
}

static int rs_residual_header(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs, uint32_t *entropy_type)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	FLAC__Frame *frame = &priv->frame;
	FLAC__uint64 u;

	if(rs->rice_hdr_stage == 0) {
		CHK(rs_read_uint(decoder, rs, FLAC__ENTROPY_CODING_METHOD_TYPE_LEN, &u));
		rs->rice_type = (uint32_t)u;
		if(rs->rice_type != FLAC__ENTROPY_CODING_METHOD_PARTITIONED_RICE &&
		   rs->rice_type != FLAC__ENTROPY_CODING_METHOD_PARTITIONED_RICE2)
			return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_UNPARSEABLE_STREAM);
		rs->rice_hdr_stage = 1;
	}
	CHK(rs_read_uint(decoder, rs, FLAC__ENTROPY_CODING_METHOD_PARTITIONED_RICE_ORDER_LEN, &u));
	rs->rice_partition_order = (uint32_t)u;
	*entropy_type = rs->rice_type;
	if(rs->rice_partition_order > 15 ||
	   (frame->header.blocksize >> rs->rice_partition_order) < rs->sf_order ||
	   (frame->header.blocksize % (1u << rs->rice_partition_order)) > 0)
		return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_LOST_SYNC);
	rs->rice_is_extended = (*entropy_type == FLAC__ENTROPY_CODING_METHOD_PARTITIONED_RICE2) ? 1 : 0;
	rs->rice_plen = rs->rice_is_extended ? FLAC__ENTROPY_CODING_METHOD_PARTITIONED_RICE2_PARAMETER_LEN : FLAC__ENTROPY_CODING_METHOD_PARTITIONED_RICE_PARAMETER_LEN;
	rs->rice_pesc = rs->rice_is_extended ? FLAC__ENTROPY_CODING_METHOD_PARTITIONED_RICE2_ESCAPE_PARAMETER : FLAC__ENTROPY_CODING_METHOD_PARTITIONED_RICE_ESCAPE_PARAMETER;
	rs->rice_predictor_order = rs->sf_order;
	rs->rice_partition = 0;
	rs->rice_sample = 0;
	rs->rice_out = 0;
	rs->rice_phase = 0;
	rs->rice_param_done = 0;
	rs->rice_escape_done = 0;
	rs->rice_have_unary = 0;
	rs->rice_have_rem = 0;
	rs->rice_partition_samples = frame->header.blocksize >> rs->rice_partition_order;
	rs->rice_hdr_stage = 0;
	(void)priv;
	return RS_OK;
}

static int rs_run_residual(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	uint32_t partitions = 1u << rs->rice_partition_order;
	FLAC__int32 *residual = priv->residual[rs->channel];
	FLAC__EntropyCodingMethod_PartitionedRiceContents *contents = &priv->partitioned_rice_contents[rs->channel];
	FLAC__uint64 u;

	while(rs->rice_partition < partitions) {
		uint32_t n_samples = rs->rice_partition_samples;
		if(rs->rice_partition == 0)
			n_samples -= rs->rice_predictor_order;
		if(rs->rice_phase == 0) {
			if(!rs->rice_param_done) {
				CHK(rs_read_uint(decoder, rs, rs->rice_plen, &u));
				rs->rice_param = (uint32_t)u;
				contents->parameters[rs->rice_partition] = rs->rice_param;
				contents->raw_bits[rs->rice_partition] = 0;
				rs->rice_sample = 0;
				rs->rice_zeros = 0;
				rs->rice_param_done = 1;
				rs->rice_escape_done = 0;
			}
			if(rs->rice_param < rs->rice_pesc) {
				rs->rice_phase = 1;
			}
			else if(!rs->rice_escape_done) {
				CHK(rs_read_uint(decoder, rs, FLAC__ENTROPY_CODING_METHOD_PARTITIONED_RICE_RAW_LEN, &u));
				rs->rice_raw = (uint32_t)u;
				contents->raw_bits[rs->rice_partition] = rs->rice_raw;
				rs->rice_escape_done = 1;
				rs->rice_phase = (rs->rice_raw == 0) ? 4 : 3;
			}
			else
				rs->rice_phase = (rs->rice_raw == 0) ? 4 : 3;
		}
		else if(rs->rice_phase == 1) {
			if(!rs->rice_have_unary) {
				int r = rs_unary(decoder, rs, &rs->rice_zeros);
				if(r != RS_OK)
					return rs_translate(decoder, rs, r);
				rs->rice_have_unary = 1;
			}
			if(rs->rice_param > 0) {
				if(rs->rice_zeros > (0xffffffffu >> rs->rice_param)) {
					rs->failed = true;
					return RP_ERROR;
				}
				if(!rs->rice_have_rem) {
					int r = rs_read_uint(decoder, rs, rs->rice_param, &u);
					if(r != RS_OK)
						return rs_translate(decoder, rs, r);
					rs->rice_rem = (uint32_t)u;
					rs->rice_have_rem = 1;
				}
				{
					FLAC__uint32 x = (rs->rice_zeros << rs->rice_param) | rs->rice_rem;
					residual[rs->rice_out] = (FLAC__int32)((x >> 1) ^ (FLAC__uint32)0 - (x & 1));
				}
			}
			else {
				FLAC__uint32 x = rs->rice_zeros;
				residual[rs->rice_out] = (FLAC__int32)((x >> 1) ^ (FLAC__uint32)0 - (x & 1));
			}
			rs->rice_sample++;
			rs->rice_out++;
			rs->rice_have_unary = 0;
			rs->rice_have_rem = 0;
			if(rs->rice_sample < n_samples) {
				rs->rice_phase = 1;
				rs->rice_zeros = 0;
			}
			else {
				rs->rice_partition++;
				rs->rice_phase = 0;
				rs->rice_param_done = 0;
				rs->rice_escape_done = 0;
			}
		}
		else if(rs->rice_phase == 3) {
			while(rs->rice_sample < n_samples) {
				FLAC__int64 v;
				CHK(rs_read_i64(decoder, rs, rs->rice_raw, &v));
				residual[rs->rice_out++] = (FLAC__int32)v;
				rs->rice_sample++;
			}
			rs->rice_partition++;
			rs->rice_phase = 0;
			rs->rice_param_done = 0;
			rs->rice_escape_done = 0;
		}
		else { /* phase 4: escaped partition with zero raw width */
			while(rs->rice_sample < n_samples) {
				residual[rs->rice_out++] = 0;
				rs->rice_sample++;
			}
			rs->rice_partition++;
			rs->rice_phase = 0;
			rs->rice_param_done = 0;
			rs->rice_escape_done = 0;
		}
	}
	rs->state = (rs->sf_kind == SFK_FIXED) ? RSS_SF_FIXED : RSS_SF_LPC;
	rs->sf_stage = (rs->sf_kind == SFK_FIXED) ? 2 : 5;
	return RP_CONTINUE;
}

static void rs_restore_fixed(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	FLAC__Frame *frame = &priv->frame;
	uint32_t ch = rs->channel;
	FLAC__Subframe_Fixed *sf = &frame->subframes[ch].data.fixed;
	uint32_t order = rs->sf_order;

	if(rs->sf_bps < 33) {
		uint32_t i;
		for(i = 0; i < order; i++)
			priv->output[ch][i] = (FLAC__int32)sf->warmup[i];
		if(rs->sf_bps + order <= 32)
			FLAC__fixed_restore_signal(priv->residual[ch], frame->header.blocksize - order, order, priv->output[ch] + order);
		else
			FLAC__fixed_restore_signal_wide(priv->residual[ch], frame->header.blocksize - order, order, priv->output[ch] + order);
	}
	else {
		priv->side_subframe_in_use = true;
		memcpy(priv->side_subframe, sf->warmup, sizeof(FLAC__int64) * order);
		FLAC__fixed_restore_signal_wide_33bit(priv->residual[ch], frame->header.blocksize - order, order, priv->side_subframe + order);
	}
}

static void rs_restore_lpc(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	FLAC__Frame *frame = &priv->frame;
	uint32_t ch = rs->channel;
	FLAC__Subframe_LPC *sf = &frame->subframes[ch].data.lpc;
	uint32_t order = rs->sf_order;

	if(rs->sf_bps <= 32) {
		uint32_t i;
		for(i = 0; i < order; i++)
			priv->output[ch][i] = (FLAC__int32)sf->warmup[i];
		if(FLAC__lpc_max_residual_bps(rs->sf_bps, sf->qlp_coeff, order, sf->quantization_level) <= 32 &&
		   FLAC__lpc_max_prediction_before_shift_bps(rs->sf_bps, sf->qlp_coeff, order) <= 32)
			FLAC__lpc_restore_signal(priv->residual[ch], frame->header.blocksize - order, sf->qlp_coeff, order, sf->quantization_level, priv->output[ch] + order);
		else
			FLAC__lpc_restore_signal_wide(priv->residual[ch], frame->header.blocksize - order, sf->qlp_coeff, order, sf->quantization_level, priv->output[ch] + order);
	}
	else {
		priv->side_subframe_in_use = true;
		memcpy(priv->side_subframe, sf->warmup, sizeof(FLAC__int64) * order);
		FLAC__lpc_restore_signal_wide_33bit(priv->residual[ch], frame->header.blocksize - order, sf->qlp_coeff, order, sf->quantization_level, priv->side_subframe + order);
	}
}

static int rs_run_sf_fixed(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	FLAC__Frame *frame = &priv->frame;
	FLAC__Subframe_Fixed *sf = &frame->subframes[rs->channel].data.fixed;
	uint32_t type;

	frame->subframes[rs->channel].type = FLAC__SUBFRAME_TYPE_FIXED;
	sf->residual = priv->residual[rs->channel];
	sf->order = rs->sf_order;

	if(rs->sf_stage == 0) {
		while(rs->sf_index < rs->sf_order) {
			FLAC__int64 v;
			CHK(rs_read_i64(decoder, rs, rs->sf_bps, &v));
			sf->warmup[rs->sf_index++] = v;
		}
		rs->sf_stage = 1;
	}
	if(rs->sf_stage == 1) {
		int r = rs_residual_header(decoder, rs, &type);
		if(r != RS_OK)
			return r;
		sf->entropy_coding_method.type = (FLAC__EntropyCodingMethodType)type;
		sf->entropy_coding_method.data.partitioned_rice.order = rs->rice_partition_order;
		sf->entropy_coding_method.data.partitioned_rice.contents = &priv->partitioned_rice_contents[rs->channel];
		if(!FLAC__format_entropy_coding_method_partitioned_rice_contents_ensure_size(&priv->partitioned_rice_contents[rs->channel], flac_max(6u, rs->rice_partition_order))) {
			decoder->protected_->state = FLAC__STREAM_DECODER_MEMORY_ALLOCATION_ERROR;
			rs->failed = true;
			return RP_ERROR;
		}
		rs->sf_stage = 2;
		rs->state = RSS_RESIDUAL;
		return RP_CONTINUE;
	}
	rs_restore_fixed(decoder, rs);
	return rs_finish_subframe(decoder, rs);
}

static int rs_run_sf_lpc(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	FLAC__Frame *frame = &priv->frame;
	FLAC__Subframe_LPC *sf = &frame->subframes[rs->channel].data.lpc;
	FLAC__uint64 u;
	FLAC__int64 i64;
	uint32_t type;

	frame->subframes[rs->channel].type = FLAC__SUBFRAME_TYPE_LPC;
	sf->residual = priv->residual[rs->channel];
	sf->order = rs->sf_order;

	if(rs->sf_stage == 0) {
		while(rs->sf_index < rs->sf_order) {
			FLAC__int64 v;
			CHK(rs_read_i64(decoder, rs, rs->sf_bps, &v));
			sf->warmup[rs->sf_index++] = v;
		}
		rs->sf_stage = 1;
	}
	if(rs->sf_stage == 1) {
		CHK(rs_read_uint(decoder, rs, FLAC__SUBFRAME_LPC_QLP_COEFF_PRECISION_LEN, &u));
		if(u == (1u << FLAC__SUBFRAME_LPC_QLP_COEFF_PRECISION_LEN) - 1)
			return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_LOST_SYNC);
		sf->qlp_coeff_precision = (uint32_t)u + 1;
		rs->sf_stage = 2;
	}
	if(rs->sf_stage == 2) {
		CHK(rs_read_i64(decoder, rs, FLAC__SUBFRAME_LPC_QLP_SHIFT_LEN, &i64));
		if(i64 < 0)
			return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_LOST_SYNC);
		sf->quantization_level = (int)i64;
		rs->sf_stage = 3;
		rs->sf_index = 0;
	}
	if(rs->sf_stage == 3) {
		while(rs->sf_index < rs->sf_order) {
			CHK(rs_read_i64(decoder, rs, sf->qlp_coeff_precision, &i64));
			sf->qlp_coeff[rs->sf_index++] = (FLAC__int32)i64;
		}
		rs->sf_stage = 4;
	}
	if(rs->sf_stage == 4) {
		int r = rs_residual_header(decoder, rs, &type);
		if(r != RS_OK)
			return r;
		sf->entropy_coding_method.type = (FLAC__EntropyCodingMethodType)type;
		sf->entropy_coding_method.data.partitioned_rice.order = rs->rice_partition_order;
		sf->entropy_coding_method.data.partitioned_rice.contents = &priv->partitioned_rice_contents[rs->channel];
		if(!FLAC__format_entropy_coding_method_partitioned_rice_contents_ensure_size(&priv->partitioned_rice_contents[rs->channel], flac_max(6u, rs->rice_partition_order))) {
			decoder->protected_->state = FLAC__STREAM_DECODER_MEMORY_ALLOCATION_ERROR;
			rs->failed = true;
			return RP_ERROR;
		}
		rs->sf_stage = 5;
		rs->state = RSS_RESIDUAL;
		return RP_CONTINUE;
	}
	rs_restore_lpc(decoder, rs);
	return rs_finish_subframe(decoder, rs);
}

/***********************************************************************
 * frame tail
 ***********************************************************************/

static int rs_run_zero_pad(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	uint32_t pad = (8 - rs->crc_bits) % 8;
	if(pad > 0) {
		FLAC__uint64 u;
		CHK(rs_read_uint(decoder, rs, pad, &u));
		if(u != 0)
			return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_LOST_SYNC);
	}
	rs->state = RSS_FRAME_CRC;
	return RP_CONTINUE;
}

static int rs_run_frame_crc(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	FLAC__Frame *frame = &priv->frame;
	FLAC__uint64 u;
	uint32_t computed;
	uint32_t ch;

	computed = rs->crc;
	rs->crc_on = false;
	CHK(rs_read_uint(decoder, rs, FLAC__FRAME_FOOTER_CRC_LEN, &u));
	rs->crc_byte = 0;
	rs->crc_bits = 0;

	if((uint32_t)u != computed)
		return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_FRAME_CRC_MISMATCH);

	rs_undo_channel_coding(decoder);

	{
		int shift_bits = 32 - (int)frame->header.bits_per_sample;
		FLAC__int32 lower_limit = (FLAC__int32)((-2147483647 - 1) >> shift_bits);
		FLAC__int32 upper_limit = (FLAC__int32)(2147483647 >> shift_bits);
		for(ch = 0; ch < frame->header.channels; ch++) {
			uint32_t i;
			for(i = 0; i < frame->header.blocksize; i++) {
				if(priv->output[ch][i] < lower_limit || priv->output[ch][i] > upper_limit)
					return rs_syntax_error(decoder, rs, FLAC__STREAM_DECODER_ERROR_STATUS_OUT_OF_BOUNDS);
			}
		}
	}

	frame->footer.crc = (FLAC__uint16)u;

	if(!priv->has_stream_info)
		priv->do_md5_checking = false;
	if(priv->do_md5_checking) {
		if(!FLAC__MD5Accumulate(&priv->md5context, (const FLAC__int32 * const *)priv->output,
		                        frame->header.channels, frame->header.blocksize,
		                        (frame->header.bits_per_sample + 7) / 8)) {
			decoder->protected_->state = FLAC__STREAM_DECODER_MEMORY_ALLOCATION_ERROR;
			rs->failed = true;
			return RP_ERROR;
		}
	}

	if(priv->next_fixed_block_size)
		priv->fixed_block_size = priv->next_fixed_block_size;
	decoder->protected_->channels = frame->header.channels;
	decoder->protected_->channel_assignment = frame->header.channel_assignment;
	decoder->protected_->bits_per_sample = frame->header.bits_per_sample;
	decoder->protected_->sample_rate = frame->header.sample_rate;
	decoder->protected_->blocksize = frame->header.blocksize;
	priv->samples_decoded = frame->header.number.sample_number + frame->header.blocksize;

	if(priv->write_callback(decoder, frame, (const FLAC__int32 * const *)priv->output, priv->client_data) != FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE) {
		decoder->protected_->state = FLAC__STREAM_DECODER_ABORTED;
		rs->failed = true;
		return RP_ERROR;
	}

	rs->state = RSS_FRAME_SYNC;
	rs->sync_prev_ff = false;
	return RP_PROGRESS;
}

/***********************************************************************
 * stream marker / frame sync
 ***********************************************************************/

static int rs_run_sync(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	static const FLAC__byte flac_marker[4] = { 'f', 'L', 'a', 'C' };
	static const FLAC__byte id3_tag[3] = { 'I', 'D', '3' };
	FLAC__byte b;
	FLAC__uint64 u;

	for(;;) {
		CHK(rs_read_uint(decoder, rs, 8, &u));
		b = (FLAC__byte)u;

		if(rs->sync_idx < 4 && b == flac_marker[rs->sync_idx]) {
			rs->sync_idx++;
			rs->id3_idx = 0;
			if(rs->sync_idx == 4) {
				rs->lost_sync_sent = false;
				rs->state = RSS_META_HEADER;
				rs->mh_stage = 0;
				return RP_CONTINUE;
			}
			continue;
		}
		if(rs->sync_idx == 0) {
			if(rs->id3_idx == 0 && b == id3_tag[0]) { rs->id3_idx = 1; continue; }
			if(rs->id3_idx == 1 && b == id3_tag[1]) { rs->id3_idx = 2; continue; }
			if(rs->id3_idx == 2 && b == id3_tag[2]) {
				rs->id3_idx = 0;
				rs->id3_hdr_pos = 0;
				rs->state = RSS_SKIP_ID3;
				return RP_CONTINUE;
			}
		}
		rs->sync_idx = 0;
		rs->id3_idx = 0;
		/* Report leading garbage once per unbroken run, as the synchronous
		 * parser does; the byte could still be the start of a marker. */
		if(!rs->lost_sync_sent) {
			rs_send_error(decoder, FLAC__STREAM_DECODER_ERROR_STATUS_LOST_SYNC);
			rs->lost_sync_sent = true;
		}
		if(b == flac_marker[0]) {
			rs->sync_idx = 1;
			rs->lost_sync_sent = false;
		}
		else if(b == id3_tag[0])
			rs->id3_idx = 1;
	}
}

static int rs_run_skip_id3(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__uint64 u;
	while(rs->id3_hdr_pos < 7) {
		CHK(rs_read_uint(decoder, rs, 8, &u));
		rs->id3_hdr[rs->id3_hdr_pos++] = (FLAC__byte)u;
	}
	if(rs->id3_hdr_pos <= 7) {
		rs->id3_skip = ((uint32_t)(rs->id3_hdr[3] & 0x7f) << 21) |
		               ((uint32_t)(rs->id3_hdr[4] & 0x7f) << 14) |
		               ((uint32_t)(rs->id3_hdr[5] & 0x7f) << 7) |
		               ((uint32_t)(rs->id3_hdr[6] & 0x7f));
		if(rs->id3_hdr[2] & 0x10) /* footer present */
			rs->id3_skip += 10;
		rs->id3_hdr_pos = 8; /* header consumed */
	}
	while(rs->id3_skip > 0) {
		FLAC__byte b;
		CHK(rs_read_byte(decoder, rs, &b));
		rs->id3_skip--;
	}
	rs->state = RSS_SYNC;
	rs->sync_idx = 0;
	rs->id3_idx = 0;
	return RP_CONTINUE;
}

static int rs_run_frame_sync(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	FLAC__byte b;
	FLAC__uint64 u;

	for(;;) {
		CHK(rs_read_uint(decoder, rs, 8, &u));
		b = (FLAC__byte)u;
		if(!rs->sync_prev_ff) {
			if(b == 0xff)
				rs->sync_prev_ff = true;
			continue;
		}
		if(b == 0xff)
			continue; /* still inside a run of 0xff; next byte decides */
		rs->sync_prev_ff = false;
		if((b >> 1) == 0x7c) {
			rs->raw_header[1] = b;
			rs->fh_stage = 0;
			rs->blocksize_hint = 0;
			rs->sample_rate_hint = 0;
			rs->utf8_started = false;
			rs->state = RSS_FRAME_HEADER;
			rs->crc = 0;
			rs->crc = FLAC__CRC16_UPDATE(0xff, rs->crc);
			rs->crc = FLAC__CRC16_UPDATE(b, rs->crc);
			rs->crc_byte = 0;
			rs->crc_bits = 0;
			rs->crc_on = true;
			return RP_CONTINUE;
		}
		/* not a sync: the second byte may be 0xff starting a new pair */
		if(b == 0xff)
			rs->sync_prev_ff = true;
	}
}

/***********************************************************************
 * step dispatcher
 ***********************************************************************/

static int rs_step(FLAC__StreamDecoder *decoder, FLAC__StreamDecoderResumable *rs)
{
	switch(rs->state) {
		case RSS_SYNC: return rs_run_sync(decoder, rs);
		case RSS_SKIP_ID3: return rs_run_skip_id3(decoder, rs);
		case RSS_META_HEADER: return rs_run_meta_header(decoder, rs);
		case RSS_STREAMINFO: return rs_run_streaminfo(decoder, rs);
		case RSS_SEEKTABLE: return rs_run_seektable(decoder, rs);
		case RSS_META_SKIP: return rs_run_meta_skip(decoder, rs);
		case RSS_META_READ: return rs_run_meta_read(decoder, rs);
		case RSS_FRAME_SYNC: return rs_run_frame_sync(decoder, rs);
		case RSS_FRAME_HEADER: return rs_run_frame_header(decoder, rs);
		case RSS_SUBFRAME: return rs_run_subframe(decoder, rs);
		case RSS_SF_CONSTANT: return rs_run_sf_constant(decoder, rs);
		case RSS_SF_VERBATIM: return rs_run_sf_verbatim(decoder, rs);
		case RSS_SF_FIXED: return rs_run_sf_fixed(decoder, rs);
		case RSS_SF_LPC: return rs_run_sf_lpc(decoder, rs);
		case RSS_RESIDUAL: return rs_run_residual(decoder, rs);
		case RSS_ZERO_PAD: return rs_run_zero_pad(decoder, rs);
		case RSS_FRAME_CRC: return rs_run_frame_crc(decoder, rs);
		default: return RP_ERROR;
	}
}

/***********************************************************************
 * public entry point
 ***********************************************************************/

static FLAC__StreamDecoderResumable *rs_new(FLAC__StreamDecoder *decoder)
{
	FLAC__StreamDecoderPrivate *priv = decoder->private_;
	FLAC__StreamDecoderResumable *rs = safe_calloc_(1, sizeof(FLAC__StreamDecoderResumable));
	if(!rs)
		return NULL;
	rs->cap = RS_BUF_CAP;
	rs->buf = safe_malloc_(rs->cap);
	if(!rs->buf) {
		free(rs);
		return NULL;
	}
	if(decoder->protected_->state == FLAC__STREAM_DECODER_SEARCH_FOR_FRAME_SYNC) {
		/* flush() reset the parser to a frame boundary. */
		rs->state = RSS_FRAME_SYNC;
		rs->got_meta = true;
	}
	else {
		rs->state = RSS_SYNC;
	}
	priv->resum = rs;
	return rs;
}

FLAC_API const char * const FLAC__StreamDecoderPumpStatusString[] = {
	"FLAC__STREAM_DECODER_PUMP_PROGRESS",
	"FLAC__STREAM_DECODER_PUMP_NEED_INPUT",
	"FLAC__STREAM_DECODER_PUMP_END",
	"FLAC__STREAM_DECODER_PUMP_ERROR"
};

FLAC_API FLAC__StreamDecoderPumpStatus FLAC__stream_decoder_process_available(FLAC__StreamDecoder *decoder)
{
	FLAC__StreamDecoderResumable *rs;
	FLAC__StreamDecoderPrivate *priv;

	if(!decoder || !decoder->protected_ || !decoder->private_)
		return FLAC__STREAM_DECODER_PUMP_ERROR;

	priv = decoder->private_;

	if(decoder->protected_->state == FLAC__STREAM_DECODER_UNINITIALIZED)
		return FLAC__STREAM_DECODER_PUMP_ERROR;
	if(decoder->protected_->state == FLAC__STREAM_DECODER_MEMORY_ALLOCATION_ERROR ||
	   decoder->protected_->state == FLAC__STREAM_DECODER_ABORTED ||
	   decoder->protected_->state == FLAC__STREAM_DECODER_SEEK_ERROR ||
	   decoder->protected_->state == FLAC__STREAM_DECODER_OGG_ERROR)
		return FLAC__STREAM_DECODER_PUMP_ERROR;

	/* Only native FLAC, non-seekable stream init supported. */
	if(priv->is_ogg)
		return FLAC__STREAM_DECODER_PUMP_ERROR;
	if(priv->seek_callback || priv->tell_callback || priv->length_callback || priv->eof_callback)
		return FLAC__STREAM_DECODER_PUMP_ERROR;
	if(!priv->read_callback || !priv->write_callback || !priv->error_callback)
		return FLAC__STREAM_DECODER_PUMP_ERROR;

	rs = priv->resum;
	if(!rs) {
		rs = rs_new(decoder);
		if(!rs)
			return FLAC__STREAM_DECODER_PUMP_ERROR;
	}

	/* END and ERROR are sticky. */
	if(rs->ended)
		return FLAC__STREAM_DECODER_PUMP_END;
	if(rs->failed)
		return FLAC__STREAM_DECODER_PUMP_ERROR;

	for(;;) {
		int r;
		r = rs_step(decoder, rs);
		switch(r) {
			case RP_CONTINUE:
				continue;
			case RP_PROGRESS:
				return FLAC__STREAM_DECODER_PUMP_PROGRESS;
			case RP_NEED:
				return FLAC__STREAM_DECODER_PUMP_NEED_INPUT;
			case RP_END:
				return FLAC__STREAM_DECODER_PUMP_END;
			default:
				return FLAC__STREAM_DECODER_PUMP_ERROR;
		}
	}
}
