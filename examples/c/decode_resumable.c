/* example_c_decode_resumable - decode FLAC from an intermittent source
 * Copyright (C) 2011-2025  Xiph.Org Foundation
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

/*
 * This example encodes a short stereo FLAC stream in memory, then decodes
 * it with FLAC__stream_decoder_process_available().  The read callback
 * deliberately reports FLAC__STREAM_DECODER_READ_STATUS_WOULD_BLOCK on
 * some calls to emulate a receiver whose buffer is temporarily empty; the
 * decoder returns to the caller instead of blocking, and continues from
 * the exact byte and syntax position once data is available again.
 *
 * The decoded interleaved 16-bit PCM is written to the path given on the
 * command line.
 */

#ifdef HAVE_CONFIG_H
#  include <config.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "FLAC/stream_encoder.h"
#include "FLAC/stream_decoder.h"

#define NUM_FRAMES 1024
#define CHANNELS 2

/* One context is shared by every encoder and decoder callback. */
struct context {
	FLAC__byte *data;
	size_t len, cap;
	size_t wpos;      /* encoder seek position for metadata rewrite */
	size_t pos;       /* decoder-side read position */
	int stalls_left;
	FILE *out;
	size_t samples;
};

static FLAC__int32 source_sample(size_t i, unsigned c)
{
	return c ? (FLAC__int32)((i * 73u) % 16000u) - 8000 : (FLAC__int32)((i * 37u) % 12000u) - 6000;
}

/* In-memory seekable sink: the encoder rewrites STREAMINFO in place via
 * seek + write once encoding finishes. */
static FLAC__StreamEncoderWriteStatus enc_write(const FLAC__StreamEncoder *encoder, const FLAC__byte buffer[], size_t bytes, unsigned samples, unsigned current_frame, void *client_data)
{
	struct context *e = (struct context *)client_data;
	(void)encoder; (void)samples; (void)current_frame;
	if(e->wpos + bytes > e->cap) {
		e->cap = (e->wpos + bytes) * 2 + 256;
		e->data = (FLAC__byte *)realloc(e->data, e->cap);
		if(!e->data)
			return FLAC__STREAM_ENCODER_WRITE_STATUS_FATAL_ERROR;
	}
	memcpy(e->data + e->wpos, buffer, bytes);
	e->wpos += bytes;
	if(e->wpos > e->len)
		e->len = e->wpos;
	return FLAC__STREAM_ENCODER_WRITE_STATUS_OK;
}

static FLAC__StreamEncoderSeekStatus enc_seek(const FLAC__StreamEncoder *encoder, FLAC__uint64 offset, void *client_data)
{
	struct context *e = (struct context *)client_data;
	(void)encoder;
	if(offset > e->len)
		return FLAC__STREAM_ENCODER_SEEK_STATUS_ERROR;
	e->wpos = (size_t)offset;
	return FLAC__STREAM_ENCODER_SEEK_STATUS_OK;
}

static FLAC__StreamEncoderTellStatus enc_tell(const FLAC__StreamEncoder *encoder, FLAC__uint64 *offset, void *client_data)
{
	struct context *e = (struct context *)client_data;
	(void)encoder;
	*offset = e->wpos;
	return FLAC__STREAM_ENCODER_TELL_STATUS_OK;
}

static int make_stream(struct context *e)
{
	FLAC__StreamEncoder *encoder = FLAC__stream_encoder_new();
	FLAC__int32 pcm[NUM_FRAMES * CHANNELS];
	size_t i;
	FLAC__bool ok;

	if(!encoder)
		return 0;
	for(i = 0; i < NUM_FRAMES; i++) {
		pcm[i * CHANNELS + 0] = source_sample(i, 0);
		pcm[i * CHANNELS + 1] = source_sample(i, 1);
	}
	FLAC__stream_encoder_set_channels(encoder, CHANNELS);
	FLAC__stream_encoder_set_bits_per_sample(encoder, 16);
	FLAC__stream_encoder_set_sample_rate(encoder, 44100);
	FLAC__stream_encoder_set_blocksize(encoder, 256);
	ok = FLAC__stream_encoder_init_stream(encoder, enc_write, enc_seek, enc_tell, NULL, e) == FLAC__STREAM_ENCODER_INIT_STATUS_OK;
	if(ok)
		ok = FLAC__stream_encoder_process_interleaved(encoder, pcm, NUM_FRAMES);
	if(ok)
		ok = FLAC__stream_encoder_finish(encoder);
	FLAC__stream_encoder_delete(encoder);
	return ok ? 1 : 0;
}

/* Supplies a few bytes at a time and reports WOULD_BLOCK periodically. */
static FLAC__StreamDecoderReadStatus read_callback(const FLAC__StreamDecoder *decoder, FLAC__byte buffer[], size_t *bytes, void *client_data)
{
	struct context *e = (struct context *)client_data;
	size_t want;
	(void)decoder;

	if(e->stalls_left > 0 && e->pos < e->len) {
		/* pretend the receiver buffer ran dry for a moment */
		e->stalls_left--;
		*bytes = 0;
		return FLAC__STREAM_DECODER_READ_STATUS_WOULD_BLOCK;
	}
	if(e->pos >= e->len) {
		*bytes = 0;
		return FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM;
	}
	want = *bytes;
	if(want > 3)
		want = 3; /* small reads exercise resumption inside headers and frames */
	if(want > e->len - e->pos)
		want = e->len - e->pos;
	memcpy(buffer, e->data + e->pos, want);
	e->pos += want;
	*bytes = want;
	return FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
}

static FLAC__StreamDecoderWriteStatus write_callback(const FLAC__StreamDecoder *decoder, const FLAC__Frame *frame, const FLAC__int32 *const buffer[], void *client_data)
{
	struct context *d = (struct context *)client_data;
	unsigned i, c;
	(void)decoder;
	if(frame->header.channels != CHANNELS || frame->header.bits_per_sample != 16)
		return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
	for(i = 0; i < frame->header.blocksize; i++) {
		for(c = 0; c < CHANNELS; c++) {
			FLAC__int16 s = (FLAC__int16)buffer[c][i];
			FLAC__uint16 u = (FLAC__uint16)s;
			if(fputc(u & 0xff, d->out) == EOF || fputc((u >> 8) & 0xff, d->out) == EOF)
				return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
		}
	}
	d->samples += frame->header.blocksize;
	return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}

static void metadata_callback(const FLAC__StreamDecoder *decoder, const FLAC__StreamMetadata *metadata, void *client_data)
{
	(void)decoder; (void)metadata; (void)client_data;
}

static void error_callback(const FLAC__StreamDecoder *decoder, FLAC__StreamDecoderErrorStatus status, void *client_data)
{
	(void)decoder; (void)client_data;
	fprintf(stderr, "decoder error: %s\n", FLAC__StreamDecoderErrorStatusString[status]);
}

int main(int argc, char *argv[])
{
	struct context ctx;
	FLAC__StreamDecoder *decoder;
	FLAC__StreamDecoderPumpStatus status = FLAC__STREAM_DECODER_PUMP_NEED_INPUT;
	int calls = 0;
	int rc = 0;

	if(argc != 2) {
		fprintf(stderr, "usage: %s outfile.pcm\n", argv[0]);
		return 1;
	}

	memset(&ctx, 0, sizeof(ctx));

	if(!make_stream(&ctx)) {
		fprintf(stderr, "encoding failed\n");
		return 1;
	}

	ctx.out = fopen(argv[1], "wb");
	if(!ctx.out) {
		fprintf(stderr, "cannot open %s for writing\n", argv[1]);
		free(ctx.data);
		return 1;
	}

	ctx.stalls_left = 4;
	decoder = FLAC__stream_decoder_new();
	if(!decoder) {
		fclose(ctx.out);
		free(ctx.data);
		return 1;
	}
	FLAC__stream_decoder_set_md5_checking(decoder, 1);
	if(FLAC__stream_decoder_init_stream(decoder, read_callback, NULL, NULL, NULL, NULL,
	                                    write_callback, metadata_callback, error_callback, &ctx) != FLAC__STREAM_DECODER_INIT_STATUS_OK) {
		fprintf(stderr, "decoder init failed\n");
		FLAC__stream_decoder_delete(decoder);
		fclose(ctx.out);
		free(ctx.data);
		return 1;
	}

	while(status != FLAC__STREAM_DECODER_PUMP_END) {
		status = FLAC__stream_decoder_process_available(decoder);
		calls++;
		if(status == FLAC__STREAM_DECODER_PUMP_ERROR) {
			fprintf(stderr, "decoding failed\n");
			rc = 1;
			break;
		}
		if(calls > 1000000) {
			fprintf(stderr, "decoding stalled\n");
			rc = 1;
			break;
		}
	}

	if(!FLAC__stream_decoder_finish(decoder))
		rc = 1;
	FLAC__stream_decoder_delete(decoder);
	fclose(ctx.out);

	if(rc == 0)
		fprintf(stderr, "decoded %zu samples in %d process_available() calls\n", ctx.samples, calls);

	free(ctx.data);
	return rc;
}
