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
 * Persistable mid-stream encoder checkpoints.
 *
 * A checkpoint is a self-contained, fixed-layout, little-endian record.  It
 * never contains pointers, addresses, file names or callbacks: only plain
 * values and the small amount of PCM that the encoder is still holding.
 * See doc/encoder-checkpoint.md for the exact format.
 */

#ifdef HAVE_CONFIG_H
#  include <config.h>
#endif

#include <stdlib.h>
#include <string.h>

#include "FLAC/stream_encoder.h"
#include "FLAC/stream_encoder_checkpoint.h"
#include "FLAC/metadata.h"
#include "protected/stream_encoder.h"
#include "private/macros.h"
#include "private/stream_encoder_checkpoint.h"
#include "share/alloc.h"
#include "share/private.h"

#define CHECKPOINT_MAGIC "FLACCPK1"
#define CHECKPOINT_MAGIC_LENGTH 8u
#define CHECKPOINT_VERSION 1u
#define CHECKPOINT_MAX_SEEKPOINTS 64u
#define CHECKPOINT_MAX_APODIZATIONS FLAC__ENCODER_CHECKPOINT_MAX_APODIZATIONS

/*
 * Fixed part of the record, excluding the variable part (apodizations, seek
 * points and pending PCM) and the trailing checksum.
 */
#define CHECKPOINT_HEADER_LENGTH 60u
#define CHECKPOINT_CONFIG_LENGTH 52u
#define CHECKPOINT_APODIZATION_LENGTH 24u
#define CHECKPOINT_MD5_LENGTH 88u
#define CHECKPOINT_STREAM_LENGTH 44u
#define CHECKPOINT_SEEKPOINT_LENGTH 20u
#define CHECKPOINT_TRAILER_LENGTH 4u

typedef struct {
	FLAC__byte *buffer;   /* NULL while only measuring */
	size_t capacity;
	size_t cursor;
	FLAC__bool overflow;
} checkpoint_writer;

typedef struct {
	const FLAC__byte *buffer;
	size_t size;
	size_t cursor;
	FLAC__bool underflow;
} checkpoint_reader;

static void writer_put_u32(checkpoint_writer *w, FLAC__uint32 value)
{
	uint32_t i;
	if(w->cursor > w->capacity || w->capacity - w->cursor < 4) {
		w->overflow = true;
		return;
	}
	if(0 != w->buffer) {
		for(i = 0; i < 4; i++)
			w->buffer[w->cursor + i] = (FLAC__byte)(value >> (8 * i));
	}
	w->cursor += 4;
}

static void writer_put_u64(checkpoint_writer *w, FLAC__uint64 value)
{
	uint32_t i;
	if(w->cursor > w->capacity || w->capacity - w->cursor < 8) {
		w->overflow = true;
		return;
	}
	if(0 != w->buffer) {
		for(i = 0; i < 8; i++)
			w->buffer[w->cursor + i] = (FLAC__byte)(value >> (8 * i));
	}
	w->cursor += 8;
}

static void writer_put_bytes(checkpoint_writer *w, const FLAC__byte *data, size_t count)
{
	if(w->cursor > w->capacity || w->capacity - w->cursor < count) {
		w->overflow = true;
		return;
	}
	if(0 != w->buffer && count > 0)
		memcpy(w->buffer + w->cursor, data, count);
	w->cursor += count;
}

static FLAC__uint32 reader_get_u32(checkpoint_reader *r)
{
	FLAC__uint32 value = 0;
	uint32_t i;
	if(r->cursor > r->size || r->size - r->cursor < 4) {
		r->underflow = true;
		return 0;
	}
	for(i = 0; i < 4; i++)
		value |= (FLAC__uint32)r->buffer[r->cursor + i] << (8 * i);
	r->cursor += 4;
	return value;
}

static FLAC__uint64 reader_get_u64(checkpoint_reader *r)
{
	FLAC__uint64 value = 0;
	uint32_t i;
	if(r->cursor > r->size || r->size - r->cursor < 8) {
		r->underflow = true;
		return 0;
	}
	for(i = 0; i < 8; i++)
		value |= (FLAC__uint64)r->buffer[r->cursor + i] << (8 * i);
	r->cursor += 8;
	return value;
}

static void reader_get_bytes(checkpoint_reader *r, FLAC__byte *data, size_t count)
{
	if(r->cursor > r->size || r->size - r->cursor < count) {
		r->underflow = true;
		return;
	}
	if(count > 0)
		memcpy(data, r->buffer + r->cursor, count);
	r->cursor += count;
}

/* CRC-32 (reflected, polynomial 0xedb88320) over the whole record except
 * the trailing checksum.  Kept local so the format does not depend on
 * private library tables. */
static FLAC__uint32 checkpoint_crc32(const FLAC__byte *data, size_t size)
{
	FLAC__uint32 crc = 0xffffffffu;
	size_t i;
	uint32_t bit;
	for(i = 0; i < size; i++) {
		crc ^= data[i];
		for(bit = 0; bit < 8; bit++)
			crc = (crc >> 1) ^ (0xedb88320u & (FLAC__uint32)(-(FLAC__int32)(crc & 1)));
	}
	return crc ^ 0xffffffffu;
}

/* Bytes used by the variable part of the record. */
static size_t checkpoint_variable_length(const FLAC__EncoderCheckpointConfig *config, uint32_t pending_samples, uint32_t num_seekpoints)
{
	return (size_t)config->num_apodizations * CHECKPOINT_APODIZATION_LENGTH
		+ CHECKPOINT_SEEKPOINT_LENGTH * (size_t)num_seekpoints
		+ 4u + (size_t)4u * config->channels * pending_samples;
}

static size_t checkpoint_total_length(const FLAC__EncoderCheckpointConfig *config, uint32_t pending_samples, uint32_t num_seekpoints)
{
	return CHECKPOINT_HEADER_LENGTH + CHECKPOINT_CONFIG_LENGTH + CHECKPOINT_MD5_LENGTH
		+ CHECKPOINT_STREAM_LENGTH + checkpoint_variable_length(config, pending_samples, num_seekpoints)
		+ 4u /* seektable point count */ + CHECKPOINT_TRAILER_LENGTH;
}

static void write_config(checkpoint_writer *w, const FLAC__EncoderCheckpointConfig *config)
{
	uint32_t i, disable = 0;

	if(config->disable_constant_subframes)
		disable |= 1u;
	if(config->disable_fixed_subframes)
		disable |= 2u;
	if(config->disable_verbatim_subframes)
		disable |= 4u;

	writer_put_u32(w, config->channels);
	writer_put_u32(w, config->bits_per_sample);
	writer_put_u32(w, config->sample_rate);
	writer_put_u32(w, config->blocksize);
	writer_put_u32(w, config->max_lpc_order);
	writer_put_u32(w, config->qlp_coeff_precision);
	writer_put_u32(w, config->min_residual_partition_order);
	writer_put_u32(w, config->max_residual_partition_order);
	writer_put_u32(w, config->rice_parameter_search_dist);
	writer_put_u32(w, disable);
	writer_put_u32(w, config->num_apodizations);
	writer_put_u64(w, config->total_samples_estimate);
	(void)i;
}

static void write_apodizations(checkpoint_writer *w, const FLAC__EncoderCheckpointConfig *config)
{
	uint32_t i;
	for(i = 0; i < config->num_apodizations && i < CHECKPOINT_MAX_APODIZATIONS; i++) {
		writer_put_u32(w, config->apodizations[i].type);
		writer_put_u32(w, config->apodizations[i].param_i0);
		writer_put_u32(w, config->apodizations[i].param_i1);
		writer_put_u32(w, config->apodizations[i].param_f[0]);
		writer_put_u32(w, config->apodizations[i].param_f[1]);
		writer_put_u32(w, config->apodizations[i].param_f[2]);
	}
}

static void write_md5(checkpoint_writer *w, const FLAC__EncoderCheckpointMD5 *md5)
{
	uint32_t i;
	for(i = 0; i < 4; i++)
		writer_put_u32(w, md5->buf[i]);
	for(i = 0; i < 16; i++)
		writer_put_u32(w, md5->in[i]);
	writer_put_u64(w, md5->bytes);
}

static void write_stream(checkpoint_writer *w, const FLAC__EncoderCheckpointStream *stream)
{
	writer_put_u64(w, stream->bytes_written);
	writer_put_u64(w, stream->samples_written);
	writer_put_u64(w, stream->total_samples);
	writer_put_u32(w, stream->current_frame_number);
	writer_put_u32(w, stream->first_seekpoint_to_check);
	writer_put_u32(w, stream->frames_written);
	writer_put_u32(w, stream->min_framesize);
	writer_put_u32(w, stream->max_framesize);
}

static void write_header(checkpoint_writer *w, const FLAC__EncoderCheckpointSnapshot *snapshot, size_t total_length)
{
	writer_put_bytes(w, (const FLAC__byte *)CHECKPOINT_MAGIC, CHECKPOINT_MAGIC_LENGTH);
	writer_put_u32(w, CHECKPOINT_VERSION);
	writer_put_u64(w, (FLAC__uint64)total_length);
	writer_put_u32(w, 0); /* flags, must be zero */
	writer_put_u64(w, snapshot->stream.position);
	writer_put_u64(w, snapshot->stream.end_offset);
	writer_put_u64(w, snapshot->stream.streaminfo_offset);
	writer_put_u64(w, snapshot->stream.seektable_offset);
	writer_put_u32(w, snapshot->stream.audio_offset);
}

size_t FLAC__stream_encoder_checkpoint_serialize_(const FLAC__EncoderCheckpointSnapshot *snapshot, FLAC__byte *buffer, size_t capacity)
{
	checkpoint_writer w;
	size_t total;
	uint32_t channel, sample;
	FLAC__uint32 crc = 0;

	if(0 == snapshot)
		return 0;
	if(snapshot->config.num_apodizations > CHECKPOINT_MAX_APODIZATIONS)
		return 0;
	if(snapshot->seektable.num_points > CHECKPOINT_MAX_SEEKPOINTS)
		return 0;
	if(snapshot->pending_samples > snapshot->config.blocksize)
		return 0;

	total = checkpoint_total_length(&snapshot->config, snapshot->pending_samples, snapshot->seektable.num_points);
	if(total != (size_t)(FLAC__uint64)total)
		return 0;
	if(0 != buffer && capacity < total)
		return 0;

	w.buffer = buffer;
	w.capacity = (0 != buffer) ? total : 0;
	w.cursor = 0;
	w.overflow = false;

	write_header(&w, snapshot, total);
	write_config(&w, &snapshot->config);
	if(w.overflow)
		return 0;
	write_apodizations(&w, &snapshot->config);
	write_md5(&w, &snapshot->md5);
	write_stream(&w, &snapshot->stream);
	if(w.overflow)
		return 0;

	writer_put_u32(&w, snapshot->seektable.num_points);
	for(channel = 0; channel < snapshot->seektable.num_points; channel++) {
		const FLAC__StreamMetadata_SeekPoint *pt = &snapshot->seektable.points[channel];
		writer_put_u64(&w, pt->sample_number);
		writer_put_u64(&w, pt->stream_offset);
		writer_put_u32(&w, pt->frame_samples);
	}
	writer_put_u32(&w, snapshot->pending_samples);
	for(sample = 0; sample < snapshot->pending_samples; sample++) {
		for(channel = 0; channel < snapshot->config.channels; channel++)
			writer_put_u32(&w, (FLAC__uint32)snapshot->pending[channel][sample]);
	}
	if(w.overflow)
		return 0;

	/* Checksum over everything written so far; only meaningful when a
	 * destination buffer was supplied. */
	if(0 != buffer) {
		crc = checkpoint_crc32(buffer, w.cursor);
		writer_put_u32(&w, crc);
	}
	if(w.overflow || w.cursor + ((0 != buffer) ? 0u : CHECKPOINT_TRAILER_LENGTH) != total)
		return 0;

	return total;
}

static FLAC__bool read_config(checkpoint_reader *r, FLAC__EncoderCheckpointConfig *config)
{
	FLAC__uint32 disable;

	config->channels = reader_get_u32(r);
	config->bits_per_sample = reader_get_u32(r);
	config->sample_rate = reader_get_u32(r);
	config->blocksize = reader_get_u32(r);
	config->max_lpc_order = reader_get_u32(r);
	config->qlp_coeff_precision = reader_get_u32(r);
	config->min_residual_partition_order = reader_get_u32(r);
	config->max_residual_partition_order = reader_get_u32(r);
	config->rice_parameter_search_dist = reader_get_u32(r);
	disable = reader_get_u32(r);
	config->num_apodizations = reader_get_u32(r);
	config->total_samples_estimate = reader_get_u64(r);
	if(r->underflow)
		return false;
	if(disable & ~7u)
		return false;
	config->disable_constant_subframes = (disable & 1u) ? 1 : 0;
	config->disable_fixed_subframes = (disable & 2u) ? 1 : 0;
	config->disable_verbatim_subframes = (disable & 4u) ? 1 : 0;
	config->streamable_subset = true;
	config->do_mid_side_stereo = (config->channels == 2);
	config->loose_mid_side_stereo = false;
	config->do_qlp_coeff_prec_search = false;
	config->do_exhaustive_model_search = false;
	config->do_escape_coding = false;
	return true;
}

static FLAC__bool read_apodizations(checkpoint_reader *r, FLAC__EncoderCheckpointConfig *config)
{
	uint32_t i;
	if(config->num_apodizations > CHECKPOINT_MAX_APODIZATIONS)
		return false;
	for(i = 0; i < config->num_apodizations; i++) {
		config->apodizations[i].type = reader_get_u32(r);
		config->apodizations[i].param_i0 = reader_get_u32(r);
		config->apodizations[i].param_i1 = reader_get_u32(r);
		config->apodizations[i].param_f[0] = reader_get_u32(r);
		config->apodizations[i].param_f[1] = reader_get_u32(r);
		config->apodizations[i].param_f[2] = reader_get_u32(r);
	}
	return !r->underflow;
}

static FLAC__bool read_md5(checkpoint_reader *r, FLAC__EncoderCheckpointMD5 *md5)
{
	uint32_t i;
	for(i = 0; i < 4; i++)
		md5->buf[i] = reader_get_u32(r);
	for(i = 0; i < 16; i++)
		md5->in[i] = reader_get_u32(r);
	md5->bytes = reader_get_u64(r);
	return !r->underflow;
}

static FLAC__bool read_stream(checkpoint_reader *r, FLAC__EncoderCheckpointStream *stream)
{
	stream->bytes_written = reader_get_u64(r);
	stream->samples_written = reader_get_u64(r);
	stream->total_samples = reader_get_u64(r);
	stream->current_frame_number = reader_get_u32(r);
	stream->first_seekpoint_to_check = reader_get_u32(r);
	stream->frames_written = reader_get_u32(r);
	stream->min_framesize = reader_get_u32(r);
	stream->max_framesize = reader_get_u32(r);
	return !r->underflow;
}

/* Cross-field validation.  Any disagreement means the record is corrupt or
 * was produced for a different situation and must be rejected. */
static FLAC__bool snapshot_is_consistent(const FLAC__EncoderCheckpointSnapshot *s, size_t declared_size)
{
	const FLAC__EncoderCheckpointConfig *c = &s->config;
	const FLAC__EncoderCheckpointStream *st = &s->stream;
	size_t expected;
	FLAC__uint64 md5_bytes_expected;

	if(c->num_apodizations > CHECKPOINT_MAX_APODIZATIONS)
		return false;
	if(c->channels != 1 && c->channels != 2)
		return false;
	if(c->bits_per_sample != 16 && c->bits_per_sample != 24)
		return false;
	if(c->sample_rate != 44100 && c->sample_rate != 48000)
		return false;
	if(c->blocksize != 256 && c->blocksize != 1024 && c->blocksize != 4096)
		return false;
	if(c->max_lpc_order != 8)
		return false;
	if(c->min_residual_partition_order != 0 || c->max_residual_partition_order != 5)
		return false;
	if(c->do_escape_coding || c->do_qlp_coeff_prec_search || c->do_exhaustive_model_search)
		return false;
	if(c->disable_constant_subframes || c->disable_fixed_subframes || c->disable_verbatim_subframes)
		return false;
	if(s->pending_samples > c->blocksize)
		return false;
	if(s->seektable.num_points > CHECKPOINT_MAX_SEEKPOINTS)
		return false;
	if(st->position != st->end_offset)
		return false;
	if(st->total_samples != st->samples_written)
		return false;
	if(st->samples_written != (FLAC__uint64)st->current_frame_number * c->blocksize)
		return false;
	if(st->first_seekpoint_to_check > s->seektable.num_points)
		return false;
	if(st->audio_offset == 0 || st->audio_offset > st->position)
		return false;
	if(st->streaminfo_offset >= st->audio_offset)
		return false;
	if(s->seektable.num_points > 0) {
		if(st->seektable_offset < st->streaminfo_offset + 4u + FLAC__STREAM_METADATA_STREAMINFO_LENGTH)
		return false;
		if(st->seektable_offset >= st->audio_offset)
		return false;
	} else if(st->seektable_offset != 0) {
		return false;
	}
	md5_bytes_expected = st->samples_written * c->channels * ((FLAC__uint64)c->bits_per_sample / 8u);
	if(s->md5.bytes != md5_bytes_expected)
		return false;
	expected = checkpoint_total_length(c, s->pending_samples, s->seektable.num_points);
	if(expected != declared_size)
		return false;
	return true;
}

FLAC__StreamEncoder *FLAC__stream_encoder_checkpoint_restore_(
	const FLAC__byte *buffer,
	size_t size,
	FLAC__uint64 expected_offset,
	FLAC__StreamEncoderWriteCallback write_callback,
	FLAC__StreamEncoderSeekCallback seek_callback,
	FLAC__StreamEncoderTellCallback tell_callback,
	FLAC__StreamEncoderMetadataCallback metadata_callback,
	void *client_data
)
{
	checkpoint_reader r;
	FLAC__EncoderCheckpointSnapshot snapshot;
	FLAC__EncoderCheckpointSeekTable seektable_storage;
	FLAC__int32 *pending_storage[FLAC__MAX_CHANNELS];
	const FLAC__int32 *pending_view[FLAC__MAX_CHANNELS];
	FLAC__StreamMetadata *seektable_object = 0;
	FLAC__StreamEncoder *encoder = 0;
	FLAC__uint64 declared_size, position;
	FLAC__uint32 version, flags, crc_expected, crc_actual;
	uint32_t channel, sample, i;
	FLAC__bool ok;

	if(0 == buffer || 0 == tell_callback || 0 == write_callback)
		return 0;
	if(size < CHECKPOINT_HEADER_LENGTH + CHECKPOINT_TRAILER_LENGTH)return 0;

	memset(&snapshot, 0, sizeof(snapshot));
	memset(pending_storage, 0, sizeof(pending_storage));
	r.buffer = buffer;
	r.size = size;
	r.cursor = 0;
	r.underflow = false;

	/* Header. */
	{
		FLAC__byte magic[CHECKPOINT_MAGIC_LENGTH];
		reader_get_bytes(&r, magic, CHECKPOINT_MAGIC_LENGTH);
		if(r.underflow || memcmp(magic, CHECKPOINT_MAGIC, CHECKPOINT_MAGIC_LENGTH) != 0)
			return 0;
		version = reader_get_u32(&r);
		if(version != CHECKPOINT_VERSION)
			return 0;
		declared_size = reader_get_u64(&r);
		flags = reader_get_u32(&r);
		if(r.underflow || flags != 0)
			return 0;
		if(declared_size != (FLAC__uint64)size)
			return 0;
		position = reader_get_u64(&r);
		snapshot.stream.position = position;
		snapshot.stream.end_offset = reader_get_u64(&r);
		snapshot.stream.streaminfo_offset = reader_get_u64(&r);
		snapshot.stream.seektable_offset = reader_get_u64(&r);
		snapshot.stream.audio_offset = reader_get_u32(&r);
		if(r.underflow)
			return 0;
	}

	if(!read_config(&r, &snapshot.config))
		return 0;
	if(!read_apodizations(&r, &snapshot.config))
		return 0;
	if(!read_md5(&r, &snapshot.md5))
		return 0;
	if(!read_stream(&r, &snapshot.stream))
		return 0;

	/* Variable part. */
	{
		uint32_t num_points = reader_get_u32(&r);
		if(r.underflow || num_points > CHECKPOINT_MAX_SEEKPOINTS)
			return 0;
		snapshot.seektable.num_points = num_points;
		seektable_storage.num_points = num_points;
		seektable_storage.points = 0;
		if(num_points > 0) {
			seektable_storage.points = safe_calloc_(num_points, sizeof(FLAC__StreamMetadata_SeekPoint));
			if(0 == seektable_storage.points)
				return 0;
			for(i = 0; i < num_points; i++) {
				seektable_storage.points[i].sample_number = reader_get_u64(&r);
				seektable_storage.points[i].stream_offset = reader_get_u64(&r);
				seektable_storage.points[i].frame_samples = reader_get_u32(&r);
			}
		}
		snapshot.seektable = seektable_storage;
	}
	{
		uint32_t pending = reader_get_u32(&r);
		if(r.underflow || pending > snapshot.config.blocksize) {
			free(seektable_storage.points);
			return 0;
		}
		snapshot.pending_samples = pending;
		for(i = 0; i < snapshot.config.channels; i++) {
			if(pending > 0) {
				pending_storage[i] = malloc(sizeof(FLAC__int32) * (size_t)pending);
				if(0 == pending_storage[i]) {
					uint32_t j;
					for(j = 0; j < i; j++)
						free(pending_storage[j]);
					free(seektable_storage.points);
					return 0;
				}
			}
		}
		for(sample = 0; sample < pending; sample++) {
			for(channel = 0; channel < snapshot.config.channels; channel++)
				pending_storage[channel][sample] = (FLAC__int32)reader_get_u32(&r);
		}
		for(i = 0; i < snapshot.config.channels; i++)
			snapshot.pending[i] = pending_storage[i];
	}

	if(r.underflow || r.cursor + CHECKPOINT_TRAILER_LENGTH != size) {
		ok = false;
		goto cleanup;
	}
	crc_expected = reader_get_u32(&r);
	crc_actual = checkpoint_crc32(buffer, size - CHECKPOINT_TRAILER_LENGTH);
	ok = !r.underflow && crc_expected == crc_actual
		&& snapshot_is_consistent(&snapshot, size)
		&& expected_offset == position;
	if(!ok)
		goto cleanup;

	/* Build the resumed encoder. */
	encoder = FLAC__stream_encoder_new();
	if(0 == encoder)
		goto cleanup;

	ok = FLAC__stream_encoder_set_channels(encoder, snapshot.config.channels)
		&& FLAC__stream_encoder_set_bits_per_sample(encoder, snapshot.config.bits_per_sample)
		&& FLAC__stream_encoder_set_sample_rate(encoder, snapshot.config.sample_rate)
		&& FLAC__stream_encoder_set_blocksize(encoder, snapshot.config.blocksize)
		&& FLAC__stream_encoder_set_verify(encoder, false)
		&& FLAC__stream_encoder_set_streamable_subset(encoder, true)
		&& FLAC__stream_encoder_set_do_md5(encoder, true)
		&& FLAC__stream_encoder_set_do_mid_side_stereo(encoder, snapshot.config.channels == 2)
		&& FLAC__stream_encoder_set_loose_mid_side_stereo(encoder, false)
		&& FLAC__stream_encoder_set_max_lpc_order(encoder, snapshot.config.max_lpc_order)
		&& FLAC__stream_encoder_set_qlp_coeff_precision(encoder, snapshot.config.qlp_coeff_precision)
		&& FLAC__stream_encoder_set_do_qlp_coeff_prec_search(encoder, false)
		&& FLAC__stream_encoder_set_do_exhaustive_model_search(encoder, false)
		&& FLAC__stream_encoder_set_do_escape_coding(encoder, false)
		&& FLAC__stream_encoder_set_min_residual_partition_order(encoder, snapshot.config.min_residual_partition_order)
		&& FLAC__stream_encoder_set_max_residual_partition_order(encoder, snapshot.config.max_residual_partition_order)
		&& FLAC__stream_encoder_set_rice_parameter_search_dist(encoder, 0)
		&& FLAC__stream_encoder_set_total_samples_estimate(encoder, snapshot.config.total_samples_estimate)
		&& FLAC__stream_encoder_set_num_threads(encoder, 1);
	if(!ok)
		goto cleanup;

#ifndef FLAC__INTEGER_ONLY_LIBRARY
	{
		uint32_t n = snapshot.config.num_apodizations;
		if(n > FLAC__MAX_APODIZATION_FUNCTIONS)
			goto cleanup;
		encoder->protected_->num_apodizations = n;
		for(i = 0; i < n; i++) {
			encoder->protected_->apodizations[i].type = (FLAC__ApodizationFunction)snapshot.config.apodizations[i].type;
			switch(encoder->protected_->apodizations[i].type) {
				case FLAC__APODIZATION_GAUSS:
					memcpy(&encoder->protected_->apodizations[i].parameters.gauss.stddev, &snapshot.config.apodizations[i].param_f[0], sizeof(FLAC__real));
					break;
				case FLAC__APODIZATION_TUKEY:
					memcpy(&encoder->protected_->apodizations[i].parameters.tukey.p, &snapshot.config.apodizations[i].param_f[0], sizeof(FLAC__real));
					break;
				case FLAC__APODIZATION_PARTIAL_TUKEY:
				case FLAC__APODIZATION_PUNCHOUT_TUKEY:
					memcpy(&encoder->protected_->apodizations[i].parameters.multiple_tukey.p, &snapshot.config.apodizations[i].param_f[0], sizeof(FLAC__real));
					memcpy(&encoder->protected_->apodizations[i].parameters.multiple_tukey.start, &snapshot.config.apodizations[i].param_f[1], sizeof(FLAC__real));
					memcpy(&encoder->protected_->apodizations[i].parameters.multiple_tukey.end, &snapshot.config.apodizations[i].param_f[2], sizeof(FLAC__real));
					break;
				case FLAC__APODIZATION_SUBDIVIDE_TUKEY:
					memcpy(&encoder->protected_->apodizations[i].parameters.subdivide_tukey.p, &snapshot.config.apodizations[i].param_f[0], sizeof(FLAC__real));
					encoder->protected_->apodizations[i].parameters.subdivide_tukey.parts = (FLAC__int32)snapshot.config.apodizations[i].param_i0;
					break;
				default:
					break;
			}
		}
	}
#endif

	/* Rebuild the SEEKTABLE metadata object; it is attached after init. */
	if(snapshot.seektable.num_points > 0) {
		seektable_object = FLAC__metadata_object_new(FLAC__METADATA_TYPE_SEEKTABLE);
		if(0 == seektable_object)
			goto cleanup;
		if(!FLAC__metadata_object_seektable_resize_points(seektable_object, snapshot.seektable.num_points))
			goto cleanup;
		for(i = 0; i < snapshot.seektable.num_points; i++)
			seektable_object->data.seek_table.points[i] = snapshot.seektable.points[i];
	} else if(snapshot.stream.seektable_offset != 0) {
		goto cleanup;
	}

	/* Verify the caller's file position without writing anything. */
	{
		FLAC__uint64 tell_position = 0;
		if(tell_callback(encoder, &tell_position, client_data) != FLAC__STREAM_ENCODER_TELL_STATUS_OK)
			goto cleanup;
		if(tell_position != position || tell_position != expected_offset) goto cleanup;
	}

	for(i = 0; i < snapshot.config.channels; i++)
		pending_view[i] = pending_storage[i];

	FLAC__stream_encoder_checkpoint_prepare_restore_(encoder);
	if(FLAC__stream_encoder_init_stream(encoder, write_callback, seek_callback, tell_callback, metadata_callback, client_data) != FLAC__STREAM_ENCODER_INIT_STATUS_OK)
		goto cleanup;
	if(0 != seektable_object) {
		if(!FLAC__stream_encoder_checkpoint_attach_seektable_(encoder, seektable_object))
			goto cleanup;
		seektable_object = 0; /* now owned by the encoder */
	}

	if(!FLAC__stream_encoder_checkpoint_install_(encoder, &snapshot, pending_view))
		goto cleanup;

	for(i = 0; i < snapshot.config.channels; i++)
		free(pending_storage[i]);
	free(seektable_storage.points);
	return encoder;

cleanup:
	if(0 != seektable_object)
		FLAC__metadata_object_delete(seektable_object);
	if(0 != encoder)
		FLAC__stream_encoder_delete(encoder);
	for(i = 0; i < FLAC__MAX_CHANNELS; i++)
		free(pending_storage[i]);
	free(seektable_storage.points);
	return 0;
}

FLAC_API size_t FLAC__stream_encoder_checkpoint_size(const FLAC__StreamEncoder *encoder)
{
	FLAC__EncoderCheckpointSnapshot snapshot;

	if(0 == encoder)
		return 0;
	if(!FLAC__stream_encoder_checkpoint_capture_(encoder, &snapshot))
		return 0;
	if(snapshot.config.num_apodizations > CHECKPOINT_MAX_APODIZATIONS)
		return 0;
	if(snapshot.seektable.num_points > CHECKPOINT_MAX_SEEKPOINTS)
		return 0;
	return checkpoint_total_length(&snapshot.config, snapshot.pending_samples, snapshot.seektable.num_points);
}

FLAC_API FLAC__bool FLAC__stream_encoder_checkpoint_write(const FLAC__StreamEncoder *encoder, FLAC__byte *buffer, size_t capacity)
{
	FLAC__EncoderCheckpointSnapshot snapshot;
	size_t size;

	if(0 == encoder || 0 == buffer)
		return false;
	if(!FLAC__stream_encoder_checkpoint_capture_(encoder, &snapshot))
		return false;
	if(snapshot.config.num_apodizations > CHECKPOINT_MAX_APODIZATIONS)
		return false;
	if(snapshot.seektable.num_points > CHECKPOINT_MAX_SEEKPOINTS)
		return false;
	size = checkpoint_total_length(&snapshot.config, snapshot.pending_samples, snapshot.seektable.num_points);
	if(capacity < size)
		return false;
	/*
	 * Serialize into a temporary so a failure can never leave a partial
	 * record in the caller's buffer.  Freeing this changes no encoder state,
	 * so size remains exactly `size`.
	 */
	{
		FLAC__byte *scratch = malloc(size);
		if(0 == scratch)
			return false;
		if(FLAC__stream_encoder_checkpoint_serialize_(&snapshot, scratch, size) != size) {
			free(scratch);
			return false;
		}
		memcpy(buffer, scratch, size);
		free(scratch);
	}
	return true;
}

FLAC_API FLAC__StreamEncoder *FLAC__stream_encoder_checkpoint_resume(
	const FLAC__byte *buffer,
	size_t size,
	FLAC__uint64 expected_offset,
	FLAC__StreamEncoderWriteCallback write_callback,
	FLAC__StreamEncoderSeekCallback seek_callback,
	FLAC__StreamEncoderTellCallback tell_callback,
	FLAC__StreamEncoderMetadataCallback metadata_callback,
	void *client_data
)
{
	return FLAC__stream_encoder_checkpoint_restore_(buffer, size, expected_offset, write_callback, seek_callback, tell_callback, metadata_callback, client_data);
}
