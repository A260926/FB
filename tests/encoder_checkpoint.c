/* Tests for persistable encoder checkpoints.
 *
 * Built together with task_support/driver.c, which supplies main() and the
 * TASK_CHECK harness.  Cases are grouped into "buffered", "container" and
 * "process".
 */

#include "task_support/check.h"

#include <FLAC/metadata.h>
#include <FLAC/stream_decoder.h>
#include <FLAC/stream_encoder.h>
#include <FLAC/stream_encoder_checkpoint.h>

#include <stdint.h>
#include <stdio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_CAP (8u * 1024u * 1024u)
#define TEST_MAX_SAMPLES 10000u
#define TEST_MAX_CHANNELS 2

/* ---- deterministic audio ------------------------------------------------- */

static int32_t sample_value(unsigned frame, unsigned channel, unsigned bits)
{
	int32_t limit = (int32_t)((1u << (bits - 1)) - 1);
	int32_t span = 2 * limit + 1;
	int32_t v = (int32_t)((frame * 37u + (frame % 19u) * 193u + channel * 7001u) % (unsigned)span);
	return v - limit;
}

/* ---- in-memory output sink ---------------------------------------------- */

struct sink {
	unsigned char *data;
	size_t pos;     /* current (possibly seeked) position */
	size_t end;     /* end of written data */
	int write_calls;
	int seek_calls;
};

static FLAC__StreamEncoderWriteStatus sink_write(const FLAC__StreamEncoder *encoder, const FLAC__byte buffer[], size_t bytes, uint32_t samples, uint32_t frame, void *client)
{
	struct sink *s = client;
	(void)encoder; (void)samples; (void)frame;
	s->write_calls++;
	if(bytes > TEST_CAP - s->pos)
		return FLAC__STREAM_ENCODER_WRITE_STATUS_FATAL_ERROR;
	memcpy(s->data + s->pos, buffer, bytes);
	s->pos += bytes;
	if(s->pos > s->end)
		s->end = s->pos;
	return FLAC__STREAM_ENCODER_WRITE_STATUS_OK;
}

static FLAC__StreamEncoderSeekStatus sink_seek(const FLAC__StreamEncoder *encoder, FLAC__uint64 offset, void *client)
{
	struct sink *s = client;
	(void)encoder;
	s->seek_calls++;
	if(offset > TEST_CAP)
		return FLAC__STREAM_ENCODER_SEEK_STATUS_ERROR;
	s->pos = (size_t)offset;
	return FLAC__STREAM_ENCODER_SEEK_STATUS_OK;
}

static FLAC__StreamEncoderTellStatus sink_tell(const FLAC__StreamEncoder *encoder, FLAC__uint64 *offset, void *client)
{
	struct sink *s = client;
	(void)encoder;
	*offset = s->pos;
	return FLAC__STREAM_ENCODER_TELL_STATUS_OK;
}

static int sink_init(struct sink *s)
{
	memset(s, 0, sizeof(*s));
	s->data = calloc(1, TEST_CAP);
	return s->data != 0;
}

static void sink_free(struct sink *s)
{
	free(s->data);
	memset(s, 0, sizeof(*s));
}

/* ---- encoder configuration ---------------------------------------------- */

struct setup {
	unsigned channels;
	unsigned bits;
	unsigned rate;
	unsigned blocksize;
	int with_seektable;
};

static FLAC__StreamEncoder *make_encoder(const struct setup *cfg, struct sink *sink, FLAC__StreamMetadata **seektable_out)
{
	FLAC__StreamEncoder *e = FLAC__stream_encoder_new();

	if(seektable_out)
		*seektable_out = 0;
	if(!e)
		return 0;
	if(!FLAC__stream_encoder_set_compression_level(e, 5) ||
	   !FLAC__stream_encoder_set_channels(e, cfg->channels) ||
	   !FLAC__stream_encoder_set_bits_per_sample(e, cfg->bits) ||
	   !FLAC__stream_encoder_set_sample_rate(e, cfg->rate) ||
	   !FLAC__stream_encoder_set_blocksize(e, cfg->blocksize) ||
	   !FLAC__stream_encoder_set_verify(e, 0))
		goto fail;
	if(cfg->with_seektable) {
		FLAC__StreamMetadata *st = FLAC__metadata_object_new(FLAC__METADATA_TYPE_SEEKTABLE);
		if(!st)
			goto fail;
		if(!FLAC__metadata_object_seektable_template_append_spaced_points_by_samples(st, cfg->blocksize, TEST_MAX_SAMPLES) ||
		   !FLAC__stream_encoder_set_metadata(e, &st, 1)) {
			FLAC__metadata_object_delete(st);
			goto fail;
		}
		if(seektable_out)
			*seektable_out = st;
	}
	if(FLAC__stream_encoder_init_stream(e, sink_write, sink_seek, sink_tell, 0, sink) != FLAC__STREAM_ENCODER_INIT_STATUS_OK)
		goto fail;
	return e;

fail:
	FLAC__stream_encoder_delete(e);
	return 0;
}

/* ---- decoding ------------------------------------------------------------ */

struct decode {
	const unsigned char *data;
	size_t size, pos;
	unsigned channels, bits;
	int32_t *pcm;       /* TEST_MAX_SAMPLES * TEST_MAX_CHANNELS */
	unsigned *abs;      /* absolute sample number per decoded frame */
	unsigned frame_count;
	unsigned frames;
	unsigned total_samples;
	int bad, errors, md5_nonzero;
};

static FLAC__StreamDecoderReadStatus dec_read(const FLAC__StreamDecoder *d, FLAC__byte buffer[], size_t *bytes, void *client)
{
	struct decode *s = client;
	size_t left = s->size - s->pos;
	(void)d;
	if(*bytes > left)
		*bytes = left;
	if(*bytes == 0)
		return FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM;
	memcpy(buffer, s->data + s->pos, *bytes);
	s->pos += *bytes;
	return FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
}

static FLAC__StreamDecoderSeekStatus dec_seek(const FLAC__StreamDecoder *d, FLAC__uint64 offset, void *client)
{
	struct decode *s = client;
	(void)d;
	if(offset > s->size)
		return FLAC__STREAM_DECODER_SEEK_STATUS_ERROR;
	s->pos = (size_t)offset;
	return FLAC__STREAM_DECODER_SEEK_STATUS_OK;
}

static FLAC__StreamDecoderTellStatus dec_tell(const FLAC__StreamDecoder *d, FLAC__uint64 *offset, void *client)
{
	struct decode *s = client;
	(void)d;
	*offset = s->pos;
	return FLAC__STREAM_DECODER_TELL_STATUS_OK;
}

static FLAC__StreamDecoderLengthStatus dec_length(const FLAC__StreamDecoder *d, FLAC__uint64 *length, void *client)
{
	struct decode *s = client;
	(void)d;
	*length = s->size;
	return FLAC__STREAM_DECODER_LENGTH_STATUS_OK;
}

static FLAC__bool dec_eof(const FLAC__StreamDecoder *d, void *client)
{
	struct decode *s = client;
	(void)d;
	return s->pos >= s->size;
}

static FLAC__StreamDecoderWriteStatus dec_write(const FLAC__StreamDecoder *d, const FLAC__Frame *frame, const FLAC__int32 *const buffer[], void *client)
{
	struct decode *s = client;
	unsigned i, c;
	(void)d;
	if(frame->header.channels != s->channels || frame->header.bits_per_sample != s->bits)
		s->bad = 1;
	if(frame->header.number_type != FLAC__FRAME_NUMBER_TYPE_SAMPLE_NUMBER)
		s->bad = 1;
	if(s->frames + frame->header.blocksize > TEST_MAX_SAMPLES)
		return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
	for(i = 0; i < frame->header.blocksize; i++)
		for(c = 0; c < s->channels; c++)
			s->pcm[(size_t)(s->frames + i) * s->channels + c] = buffer[c][i];
	if(s->frame_count < TEST_MAX_SAMPLES)
		s->abs[s->frame_count] = (unsigned)frame->header.number.sample_number;
	s->frame_count++;
	s->frames += frame->header.blocksize;
	return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}

static void dec_metadata(const FLAC__StreamDecoder *d, const FLAC__StreamMetadata *metadata, void *client)
{
	struct decode *s = client;
	unsigned i;
	(void)d;
	if(metadata->type == FLAC__METADATA_TYPE_STREAMINFO) {
		s->total_samples = metadata->data.stream_info.total_samples;
		for(i = 0; i < 16; i++)
			s->md5_nonzero |= metadata->data.stream_info.md5sum[i];
	}
}

static void dec_error(const FLAC__StreamDecoder *d, FLAC__StreamDecoderErrorStatus status, void *client)
{
	(void)d; (void)status;
	((struct decode *)client)->errors++;
}

static FLAC__StreamDecoder *decode_open(const struct setup *cfg, const unsigned char *data, size_t size, struct decode *out)
{
	FLAC__StreamDecoder *d;

	memset(out, 0, sizeof(*out));
	out->data = data;
	out->size = size;
	out->channels = cfg->channels;
	out->bits = cfg->bits;
	out->pcm = malloc(sizeof(int32_t) * TEST_MAX_SAMPLES * TEST_MAX_CHANNELS);
	out->abs = malloc(sizeof(unsigned) * TEST_MAX_SAMPLES);
	if(!out->pcm || !out->abs) {
		free(out->pcm);
		free(out->abs);
		out->pcm = 0;
		return 0;
	}
	d = FLAC__stream_decoder_new();
	if(!d) {
		free(out->pcm);
		free(out->abs);
		out->pcm = 0;
		return 0;
	}
	FLAC__stream_decoder_set_md5_checking(d, 1);
	if(FLAC__stream_decoder_init_stream(d, dec_read, dec_seek, dec_tell, dec_length, dec_eof, dec_write, dec_metadata, dec_error, out) != FLAC__STREAM_DECODER_INIT_STATUS_OK) {
		FLAC__stream_decoder_delete(d);
		free(out->pcm);
		free(out->abs);
		out->pcm = 0;
		return 0;
	}
	return d;
}

static void decode_close(FLAC__StreamDecoder *d, struct decode *dec)
{
	if(d) {
		FLAC__stream_decoder_finish(d);
		FLAC__stream_decoder_delete(d);
	}
	free(dec->pcm);
	free(dec->abs);
	dec->pcm = 0;
	dec->abs = 0;
}

/* Full decode: exactly `total` samples, matching the fixture, MD5 present. */
static int decode_matches(const struct setup *cfg, const unsigned char *data, size_t size, unsigned total, int require_md5)
{
	struct decode dec;
	FLAC__StreamDecoder *d;
	unsigned i, c;
	int ok;

	d = decode_open(cfg, data, size, &dec);
	if(!d)
		return 0;
	ok = FLAC__stream_decoder_process_until_end_of_stream(d) != 0;
	decode_close(d, &dec);
	if(!ok || dec.frames != total || dec.bad || dec.errors || dec.total_samples != total)
		return 0;
	if(require_md5 && !dec.md5_nonzero)
		return 0;
	/* decode_close freed pcm, so redo the sample comparison with a fresh decode. */
	d = decode_open(cfg, data, size, &dec);
	if(!d)
		return 0;
	ok = FLAC__stream_decoder_process_until_end_of_stream(d) != 0;
	if(!ok) {
		decode_close(d, &dec);
		return 0;
	}
	ok = dec.frames == total;
	for(i = 0; i < total && ok; i++)
		for(c = 0; c < cfg->channels; c++)
			if(dec.pcm[(size_t)i * cfg->channels + c] != sample_value(i, c, cfg->bits))
				ok = 0;
	decode_close(d, &dec);
	return ok;
}

/* Seek to several sample positions and verify the decoded frames against the
 * fixture, using each frame's absolute sample number. */
static int seek_check(const struct setup *cfg, const unsigned char *data, size_t size, unsigned total, const unsigned *points, unsigned npoints)
{
	unsigned p;
	for(p = 0; p < npoints; p++) {
		struct decode dec;
		FLAC__StreamDecoder *d;
		unsigned i, c, base;
		int ok = 1;
		if(points[p] >= total)
			continue;
		d = decode_open(cfg, data, size, &dec);
		if(!d)
			return 0;
		if(!FLAC__stream_decoder_process_until_end_of_metadata(d) ||
		   !FLAC__stream_decoder_seek_absolute(d, points[p])) {
			decode_close(d, &dec);
			return 0;
		}
		decode_close(d, &dec);
		/* Re-open and walk frame by frame to know absolute sample numbers. */
		d = decode_open(cfg, data, size, &dec);
		if(!d)
			return 0;
		if(!FLAC__stream_decoder_process_until_end_of_metadata(d) ||
		   !FLAC__stream_decoder_seek_absolute(d, points[p])) {
			decode_close(d, &dec);
			return 0;
		}
		{
			unsigned walked = 0;
			for(walked = 0; walked < TEST_MAX_SAMPLES; walked++) {
				dec.frames = 0;
				dec.frame_count = 0;
				if(!FLAC__stream_decoder_process_single(d))
					break;
				if(dec.frames == 0)
					break;
				base = dec.abs[0];
				for(i = 0; i < dec.frames && ok; i++) {
					unsigned ab = base + i;
					if(ab < points[p] || ab >= total)
						continue;
					for(c = 0; c < cfg->channels; c++)
						if(dec.pcm[(size_t)i * cfg->channels + c] != sample_value(ab, c, cfg->bits))
							ok = 0;
				}
				if(!ok)
					break;
			}
		}
		decode_close(d, &dec);
		if(!ok)
			return 0;
	}
	return 1;
}

/* ---- scenario runner ------------------------------------------------------ */

struct checkpoint_plan {
	unsigned total;
	unsigned save_at[4];
	unsigned save_count;
	int planar_mix;
};

/* Encode `total` samples in uneven chunks, taking checkpoints at the given
 * fed-sample boundaries.  Then verify every checkpoint resumes to a
 * byte-identical stream that decodes correctly, and that seek works on both
 * sides of each save point. */
static int run_checkpoint_scenario(const struct setup *cfg, const struct checkpoint_plan *plan)
{
	struct sink sink;
	FLAC__StreamMetadata *st = 0;
	FLAC__StreamEncoder *e = 0;
	FLAC__byte *states[4] = {0};
	size_t state_sizes[4] = {0};
	size_t save_offsets[4] = {0};
	unsigned save_fed[4] = {0};
	unsigned saves = 0, next_save = 0;
	unsigned total = plan->total;
	unsigned at = 0, chunk_index = 0;
	const unsigned chunks[5] = {1, 509, 1023, 7, 2559};
	int32_t *interleaved = 0;
	int32_t *planar[2] = {0, 0};
	unsigned char *reference = 0;
	size_t reference_size = 0;
	unsigned k;
	int result = 0;

	if(total > TEST_MAX_SAMPLES)
		return 0;
	interleaved = malloc(sizeof(int32_t) * TEST_MAX_SAMPLES * cfg->channels);
	planar[0] = malloc(sizeof(int32_t) * TEST_MAX_SAMPLES);
	planar[1] = malloc(sizeof(int32_t) * TEST_MAX_SAMPLES);
	if(!interleaved || !planar[0] || !planar[1])
		goto done;
	{
		unsigned i, c;
		for(i = 0; i < total; i++)
			for(c = 0; c < cfg->channels; c++) {
				int32_t v = sample_value(i, c, cfg->bits);
				interleaved[(size_t)i * cfg->channels + c] = v;
				planar[c][i] = v;
			}
	}

	if(!sink_init(&sink))
		goto done;
	e = make_encoder(cfg, &sink, &st);
	if(!e)
		goto done;

	while(at < total) {
		unsigned n = chunks[chunk_index++ % 5];
		if(n > total - at)
			n = total - at;
		/* Stop exactly at the next requested save boundary. */
		if(next_save < plan->save_count && at < plan->save_at[next_save] && at + n > plan->save_at[next_save])
			n = plan->save_at[next_save] - at;
		if(plan->planar_mix && (chunk_index & 1) && cfg->channels == 2) {
			const FLAC__int32 *planes[2] = {planar[0] + at, planar[1] + at};
			if(!FLAC__stream_encoder_process(e, planes, n))
				goto done;
		}
		else {
			if(!FLAC__stream_encoder_process_interleaved(e, interleaved + (size_t)at * cfg->channels, n))
				goto done;
		}
		at += n;

		if(next_save < plan->save_count && at >= plan->save_at[next_save]) {
			size_t size1 = FLAC__stream_encoder_checkpoint_size(e);
			FLAC__byte *bytes, *again;
			size_t size2;
			if(size1 == 0) {
				goto done;
			}
			bytes = malloc(size1);
			if(!bytes)
				goto done;
			if(!FLAC__stream_encoder_checkpoint_write(e, bytes, size1)) {
				free(bytes);
				goto done;
			}
			size2 = FLAC__stream_encoder_checkpoint_size(e);
			again = malloc(size2 ? size2 : 1);
			if(!again || size2 != size1 ||
			   !FLAC__stream_encoder_checkpoint_write(e, again, size2) ||
			   memcmp(bytes, again, size1) != 0) {
				free(again);
				free(bytes);
				goto done;
			}
			free(again);
			states[saves] = bytes;
			state_sizes[saves] = size1;
			save_offsets[saves] = sink.pos;
			save_fed[saves] = at;
			saves++;
			next_save++;
		}
	}

	if(!FLAC__stream_encoder_finish(e))
		goto done;
	reference_size = sink.end;
	reference = malloc(reference_size);
	if(!reference)
		goto done;
	memcpy(reference, sink.data, reference_size);

	if(!decode_matches(cfg, reference, reference_size, total, 1)) {
		goto done;
	}

	for(k = 0; k < saves; k++) {
		struct sink sink2;
		FLAC__StreamEncoder *resumed;
		unsigned fed = save_fed[k], ci = 0;

		if(!sink_init(&sink2))
			goto done;
		memcpy(sink2.data, reference, save_offsets[k]);
		sink2.pos = save_offsets[k];
		sink2.end = save_offsets[k];

		resumed = FLAC__stream_encoder_checkpoint_resume(states[k], state_sizes[k], save_offsets[k], sink_write, sink_seek, sink_tell, 0, &sink2);
		if(!resumed) {
			sink_free(&sink2);
			goto done;
		}
		while(fed < total) {
			unsigned n = chunks[ci++ % 5];
			if(n > total - fed)
				n = total - fed;
			if(!FLAC__stream_encoder_process_interleaved(resumed, interleaved + (size_t)fed * cfg->channels, n))
				break;
			fed += n;
		}
		if(fed != total || !FLAC__stream_encoder_finish(resumed)) {
			FLAC__stream_encoder_delete(resumed);
			sink_free(&sink2);
			goto done;
		}
		FLAC__stream_encoder_delete(resumed);

		if(sink2.end != reference_size || memcmp(sink2.data, reference, reference_size) != 0) {
			sink_free(&sink2);
			goto done;
		}
		if(!decode_matches(cfg, sink2.data, sink2.end, total, 1)) {
			sink_free(&sink2);
			goto done;
		}
		sink_free(&sink2);
	}

	/* Seek checks need more than one frame to be meaningful; the streaming
	 * decoder cannot reposition within a single-frame stream. */
	for(k = 0; k < saves && total > cfg->blocksize; k++) {
		unsigned points[3];
		unsigned npoints = 0;
		unsigned pos = save_fed[k];
		points[npoints++] = pos > 0 ? pos - 1 : 0;
		points[npoints++] = pos;
		if(pos + 1 < total)
			points[npoints++] = pos + 1;
		if(!seek_check(cfg, reference, reference_size, total, points, npoints)) {
			goto done;
		}
	}

	result = 1;

done:
	for(k = 0; k < saves; k++)
		free(states[k]);
	free(interleaved);
	free(planar[0]);
	free(planar[1]);
	free(reference);
	if(e)
		FLAC__stream_encoder_delete(e);
	if(st)
		FLAC__metadata_object_delete(st);
	sink_free(&sink);
	return result;
}

/* ---- buffered group ------------------------------------------------------ */

static int case_buffered_zero_samples(void)
{
	struct setup cfg = {2, 16, 44100, 256, 0};
	struct sink sink;
	FLAC__StreamMetadata *st = 0;
	FLAC__StreamEncoder *e, *resumed;
	size_t n;
	FLAC__byte *state;
	FLAC__uint64 pos = 1;
	size_t pos_after_init;
	int writes_after_init;

	TASK_CHECK(sink_init(&sink));
	e = make_encoder(&cfg, &sink, &st);
	TASK_CHECK(e != 0);
	pos_after_init = sink.pos;
	writes_after_init = sink.write_calls;
	n = FLAC__stream_encoder_checkpoint_size(e);
	TASK_CHECK(n > 0);
	state = malloc(n);
	TASK_CHECK(state != 0);
	TASK_CHECK(FLAC__stream_encoder_checkpoint_write(e, state, n));
	TASK_CHECK(FLAC__stream_encoder_checkpoint_size(e) == n);
	/* Saving must not advance or emit bytes (init already wrote the header). */
	TASK_CHECK(sink.pos == pos_after_init && sink.end == pos_after_init && sink.write_calls == writes_after_init);
	/* Capacity short by one must fail and leave the buffer untouched. */
	{
		FLAC__byte *copy = malloc(n);
		memcpy(copy, state, n);
		TASK_CHECK(!FLAC__stream_encoder_checkpoint_write(e, state, n - 1));
		TASK_CHECK(memcmp(copy, state, n) == 0);
		free(copy);
	}
	resumed = FLAC__stream_encoder_checkpoint_resume(state, n, pos_after_init, sink_write, sink_seek, sink_tell, 0, &sink);
	TASK_CHECK(resumed != 0 && resumed != e);
	/* Both instances exist independently. */
	TASK_CHECK(sink_tell(e, &pos, &sink) == FLAC__STREAM_ENCODER_TELL_STATUS_OK && pos == pos_after_init);
	FLAC__stream_encoder_delete(resumed);
	FLAC__stream_encoder_delete(e);
	free(state);
	if(st)
		FLAC__metadata_object_delete(st);
	sink_free(&sink);
	return 0;
}

static int case_buffered_each_position(void)
{
	/* One sample (not a frame), a full block, and a block plus lookahead. */
	struct setup cfg = {2, 16, 48000, 256, 0};
	struct checkpoint_plan plan = {3000, {1, 256, 257}, 3, 0};
	TASK_CHECK(run_checkpoint_scenario(&cfg, &plan));
	return 0;
}

static int case_buffered_planar_mix(void)
{
	struct setup cfg = {2, 24, 44100, 1024, 0};
	struct checkpoint_plan plan = {4200, {1024, 1025, 3072}, 3, 1};
	TASK_CHECK(run_checkpoint_scenario(&cfg, &plan));
	return 0;
}

static int case_buffered_short_stream(void)
{
	struct setup cfg = {1, 16, 44100, 256, 0};
	struct checkpoint_plan plan = {113, {1, 100}, 2, 0};
	TASK_CHECK(run_checkpoint_scenario(&cfg, &plan));
	return 0;
}

/* ---- container group ----------------------------------------------------- */

static int case_container_seektable_24bit_stereo(void)
{
	struct setup cfg = {2, 24, 48000, 256, 1};
	struct checkpoint_plan plan = {4099, {300, 1024, 4000}, 3, 0};
	TASK_CHECK(run_checkpoint_scenario(&cfg, &plan));
	return 0;
}

static int case_container_seektable_mono_1024(void)
{
	struct setup cfg = {1, 16, 44100, 1024, 1};
	struct checkpoint_plan plan = {4099, {1023, 2048}, 2, 1};
	TASK_CHECK(run_checkpoint_scenario(&cfg, &plan));
	return 0;
}

/* Chain: save, resume, save again from the resumed instance, resume again,
 * all while the original continues on its own branch. */
static int case_container_repeated_chain(void)
{
	struct setup cfg = {2, 16, 44100, 256, 1};
	const unsigned total = 3000;
	struct sink original;
	FLAC__StreamMetadata *st = 0;
	FLAC__StreamEncoder *enc, *mid, *last;
	FLAC__byte *state1 = 0, *state2 = 0;
	size_t size1 = 0, size2 = 0, off1 = 0, off2 = 0;
	int32_t pcm[TEST_MAX_SAMPLES * 2];
	unsigned char *reference;
	size_t reference_size;
	struct sink resumed_sink;
	unsigned i;
	int result = 0;

	for(i = 0; i < total; i++) {
		pcm[(size_t)i * 2] = sample_value(i, 0, cfg.bits);
		pcm[(size_t)i * 2 + 1] = sample_value(i, 1, cfg.bits);
	}

	/* Uninterrupted reference. */
	{
		struct sink s;
		FLAC__StreamMetadata *ref_st = 0;
		FLAC__StreamEncoder *ref;
		TASK_CHECK(sink_init(&s));
		ref = make_encoder(&cfg, &s, &ref_st);
		TASK_CHECK(ref != 0);
		TASK_CHECK(FLAC__stream_encoder_process_interleaved(ref, pcm, total));
		TASK_CHECK(FLAC__stream_encoder_finish(ref));
		reference_size = s.end;
		reference = malloc(reference_size);
		TASK_CHECK(reference != 0);
		memcpy(reference, s.data, reference_size);
		FLAC__stream_encoder_delete(ref);
		if(ref_st)
			FLAC__metadata_object_delete(ref_st);
		sink_free(&s);
	}

	/* Original branch. */
	TASK_CHECK(sink_init(&original));
	enc = make_encoder(&cfg, &original, &st);
	TASK_CHECK(enc != 0);
	TASK_CHECK(FLAC__stream_encoder_process_interleaved(enc, pcm, 1000));
	size1 = FLAC__stream_encoder_checkpoint_size(enc);
	TASK_CHECK(size1 > 0);
	state1 = malloc(size1);
	TASK_CHECK(state1 != 0);
	TASK_CHECK(FLAC__stream_encoder_checkpoint_write(enc, state1, size1));
	off1 = original.pos;

	/* Original continues independently to the end. */
	TASK_CHECK(FLAC__stream_encoder_process_interleaved(enc, pcm + 1000 * 2, total - 1000));
	TASK_CHECK(FLAC__stream_encoder_finish(enc));
	FLAC__stream_encoder_delete(enc);
	enc = 0;

	/* First resume, parked at a mirror of the original prefix. */
	TASK_CHECK(sink_init(&resumed_sink));
	memcpy(resumed_sink.data, original.data, off1);
	resumed_sink.pos = resumed_sink.end = off1;
	mid = FLAC__stream_encoder_checkpoint_resume(state1, size1, off1, sink_write, sink_seek, sink_tell, 0, &resumed_sink);
	TASK_CHECK(mid != 0);
	TASK_CHECK(FLAC__stream_encoder_process_interleaved(mid, pcm + 1000 * 2, 1000));
	size2 = FLAC__stream_encoder_checkpoint_size(mid);
	TASK_CHECK(size2 > 0);
	state2 = malloc(size2);
	TASK_CHECK(state2 != 0);
	TASK_CHECK(FLAC__stream_encoder_checkpoint_write(mid, state2, size2));
	off2 = resumed_sink.pos;
	/* The first resumed instance may now be destroyed; state2 survives. */
	FLAC__stream_encoder_delete(mid);
	mid = 0;

	/* Second resume finishes the stream. */
	last = FLAC__stream_encoder_checkpoint_resume(state2, size2, off2, sink_write, sink_seek, sink_tell, 0, &resumed_sink);
	TASK_CHECK(last != 0);
	TASK_CHECK(FLAC__stream_encoder_process_interleaved(last, pcm + 2000 * 2, total - 2000));
	TASK_CHECK(FLAC__stream_encoder_finish(last));
	FLAC__stream_encoder_delete(last);
	last = 0;

	TASK_CHECK(original.end == reference_size && memcmp(original.data, reference, reference_size) == 0);
	TASK_CHECK(resumed_sink.end == reference_size && memcmp(resumed_sink.data, reference, reference_size) == 0);
	TASK_CHECK(decode_matches(&cfg, original.data, original.end, total, 1));
	TASK_CHECK(decode_matches(&cfg, resumed_sink.data, resumed_sink.end, total, 1));

	result = 1;
	free(state1);
	free(state2);
	free(reference);
	if(st)
		FLAC__metadata_object_delete(st);
	sink_free(&original);
	sink_free(&resumed_sink);
	return result ? 0 : 1;
}

/* Malformed states are rejected without writing or moving the file, and the
 * original encoder can still finish correctly afterwards. */
static int case_container_reject_and_continue(void)
{
	struct setup cfg = {2, 16, 44100, 256, 0};
	struct sink sink;
	FLAC__StreamMetadata *st = 0;
	FLAC__StreamEncoder *e;
	FLAC__byte *state;
	size_t size, save_offset;
	int32_t pcm[TEST_MAX_SAMPLES * 2];
	unsigned i;
	FLAC__uint64 tell_before;

	for(i = 0; i < 1500; i++) {
		pcm[(size_t)i * 2] = sample_value(i, 0, cfg.bits);
		pcm[(size_t)i * 2 + 1] = sample_value(i, 1, cfg.bits);
	}
	TASK_CHECK(sink_init(&sink));
	e = make_encoder(&cfg, &sink, &st);
	TASK_CHECK(e != 0);
	TASK_CHECK(FLAC__stream_encoder_process_interleaved(e, pcm, 1300));
	size = FLAC__stream_encoder_checkpoint_size(e);
	TASK_CHECK(size > 0);
	state = malloc(size);
	TASK_CHECK(state != 0);
	TASK_CHECK(FLAC__stream_encoder_checkpoint_write(e, state, size));
	save_offset = sink.pos;
	tell_before = sink.pos;

	/* Truncated. */
	TASK_CHECK(FLAC__stream_encoder_checkpoint_resume(state, size - 1, save_offset, sink_write, sink_seek, sink_tell, 0, &sink) == 0);
	/* Unknown version. */
	{
		FLAC__byte saved = state[8];
		state[8] = 0x7f;
		TASK_CHECK(FLAC__stream_encoder_checkpoint_resume(state, size, save_offset, sink_write, sink_seek, sink_tell, 0, &sink) == 0);
		state[8] = saved;
	}
	/* Wrong expected offset. */
	TASK_CHECK(FLAC__stream_encoder_checkpoint_resume(state, size, save_offset + 1, sink_write, sink_seek, sink_tell, 0, &sink) == 0);
	/* Self-contradictory end_offset (covers crc and cross-field checks). */
	{
		FLAC__byte saved[8];
		memcpy(saved, state + 32, 8);
		state[32] ^= 0xff;
		TASK_CHECK(FLAC__stream_encoder_checkpoint_resume(state, size, save_offset, sink_write, sink_seek, sink_tell, 0, &sink) == 0);
		memcpy(state + 32, saved, 8);
	}
	/* Nothing was written by the failed attempts. */
	TASK_CHECK(sink.end == save_offset && sink.pos == (size_t)tell_before);

	/* The untouched original still finishes and decodes exactly. */
	TASK_CHECK(FLAC__stream_encoder_process_interleaved(e, pcm + 1300 * 2, 200));
	TASK_CHECK(FLAC__stream_encoder_finish(e));
	FLAC__stream_encoder_delete(e);
	e = 0;
	TASK_CHECK(sink.end > save_offset);
	TASK_CHECK(decode_matches(&cfg, sink.data, sink.end, 1500, 1));

	free(state);
	if(st)
		FLAC__metadata_object_delete(st);
	sink_free(&sink);
	return 0;
}

/* ---- process group ------------------------------------------------------- */

static int case_process_unsupported_config(void)
{
	struct sink sink;
	FLAC__StreamEncoder *e;
	int32_t pcm[128] = {0};
	struct {
		unsigned rate;
		int verify;
		unsigned blocksize;
		unsigned seekpoints;
	} variants[4];
	unsigned v;

	variants[0].rate = 96000; variants[0].verify = 0; variants[0].blocksize = 256; variants[0].seekpoints = 0;
	variants[1].rate = 44100; variants[1].verify = 1; variants[1].blocksize = 256; variants[1].seekpoints = 0;
	variants[2].rate = 44100; variants[2].verify = 0; variants[2].blocksize = 512; variants[2].seekpoints = 0;
	variants[3].rate = 44100; variants[3].verify = 0; variants[3].blocksize = 256; variants[3].seekpoints = 70;

	for(v = 0; v < 4; v++) {
		TASK_CHECK(sink_init(&sink));
		e = FLAC__stream_encoder_new();
		TASK_CHECK(e != 0);
		TASK_CHECK(FLAC__stream_encoder_set_compression_level(e, 5));
		TASK_CHECK(FLAC__stream_encoder_set_channels(e, 2));
		TASK_CHECK(FLAC__stream_encoder_set_bits_per_sample(e, 16));
		TASK_CHECK(FLAC__stream_encoder_set_sample_rate(e, variants[v].rate));
		TASK_CHECK(FLAC__stream_encoder_set_blocksize(e, variants[v].blocksize));
		TASK_CHECK(FLAC__stream_encoder_set_verify(e, variants[v].verify));
		if(variants[v].seekpoints > 0) {
			FLAC__StreamMetadata *st = FLAC__metadata_object_new(FLAC__METADATA_TYPE_SEEKTABLE);
			TASK_CHECK(st != 0);
			TASK_CHECK(FLAC__metadata_object_seektable_template_append_placeholders(st, variants[v].seekpoints));
			TASK_CHECK(FLAC__stream_encoder_set_metadata(e, &st, 1));
			TASK_CHECK(FLAC__stream_encoder_init_stream(e, sink_write, sink_seek, sink_tell, 0, &sink) == FLAC__STREAM_ENCODER_INIT_STATUS_OK);
			TASK_CHECK(FLAC__stream_encoder_process_interleaved(e, pcm, 64));
			TASK_CHECK(FLAC__stream_encoder_checkpoint_size(e) == 0);
			TASK_CHECK(FLAC__stream_encoder_finish(e));
			FLAC__stream_encoder_delete(e);
			FLAC__metadata_object_delete(st);
		}
		else {
			FLAC__byte dummy[8];
			TASK_CHECK(FLAC__stream_encoder_init_stream(e, sink_write, sink_seek, sink_tell, 0, &sink) == FLAC__STREAM_ENCODER_INIT_STATUS_OK);
			TASK_CHECK(FLAC__stream_encoder_process_interleaved(e, pcm, 64));
			TASK_CHECK(FLAC__stream_encoder_checkpoint_size(e) == 0);
			TASK_CHECK(!FLAC__stream_encoder_checkpoint_write(e, dummy, sizeof(dummy)));
			TASK_CHECK(FLAC__stream_encoder_finish(e));
			FLAC__stream_encoder_delete(e);
		}
		sink_free(&sink);
	}
	return 0;
}

/* Two encoders/checkpoints interleaved; independent state and independent
 * deletion. */
static int case_process_two_independent_instances(void)
{
	struct setup cfg_a = {2, 16, 48000, 256, 1};
	struct setup cfg_b = {1, 24, 44100, 1024, 0};
	struct sink sa, sb;
	FLAC__StreamMetadata *sta = 0, *stb = 0;
	FLAC__StreamEncoder *ea = 0, *eb = 0;
	FLAC__byte *state_a = 0, *state_b = 0;
	size_t size_a = 0, size_b = 0, off_a = 0, off_b = 0;
	int32_t *pcm_a = 0, *pcm_b = 0;
	const unsigned total_a = 3500, total_b = 3000;
	const unsigned save_a = 1100, save_b = 1100;
	unsigned i;
	int result = 0;

	if(!sink_init(&sa) || !sink_init(&sb))
		goto done;
	pcm_a = malloc(sizeof(int32_t) * total_a * 2);
	pcm_b = malloc(sizeof(int32_t) * total_b);
	if(!pcm_a || !pcm_b)
		goto done;
	for(i = 0; i < total_a; i++) {
		pcm_a[(size_t)i * 2] = sample_value(i, 0, cfg_a.bits);
		pcm_a[(size_t)i * 2 + 1] = sample_value(i, 1, cfg_a.bits);
	}
	for(i = 0; i < total_b; i++)
		pcm_b[i] = sample_value(i, 0, cfg_b.bits);

	ea = make_encoder(&cfg_a, &sa, &sta);
	eb = make_encoder(&cfg_b, &sb, &stb);
	if(!ea || !eb)
		goto done;

	/* Interleave feeding until each has exactly its save point buffered. */
	{
		unsigned fa = 0, fb = 0;
		while(fa < save_a || fb < save_b) {
			if(fa < save_a) {
				unsigned n = 37;
				if(fa + n > save_a) n = save_a - fa;
				if(!FLAC__stream_encoder_process_interleaved(ea, pcm_a + (size_t)fa * 2, n))
					goto done;
				fa += n;
			}
			if(fb < save_b) {
				unsigned n = 29;
				if(fb + n > save_b) n = save_b - fb;
				if(!FLAC__stream_encoder_process_interleaved(eb, pcm_b + fb, n))
					goto done;
				fb += n;
			}
		}
	}

	size_a = FLAC__stream_encoder_checkpoint_size(ea);
	size_b = FLAC__stream_encoder_checkpoint_size(eb);
	if(size_a == 0 || size_b == 0) {
		goto done;
	}
	state_a = malloc(size_a);
	state_b = malloc(size_b);
	if(!state_a || !state_b)
		goto done;
	if(!FLAC__stream_encoder_checkpoint_write(ea, state_a, size_a) ||
	   !FLAC__stream_encoder_checkpoint_write(eb, state_b, size_b))
		goto done;
	off_a = sa.pos;
	off_b = sb.pos;

	/* Original branches finish independently. */
	if(!FLAC__stream_encoder_process_interleaved(ea, pcm_a + (size_t)save_a * 2, total_a - save_a) ||
	   !FLAC__stream_encoder_process_interleaved(eb, pcm_b + save_b, total_b - save_b) ||
	   !FLAC__stream_encoder_finish(ea) || !FLAC__stream_encoder_finish(eb)) {
		goto done;
	}
	FLAC__stream_encoder_delete(ea); ea = 0;
	FLAC__stream_encoder_delete(eb); eb = 0;
	if(!decode_matches(&cfg_a, sa.data, sa.end, total_a, 1))
		goto done;
	if(!decode_matches(&cfg_b, sb.data, sb.end, total_b, 1))
		goto done;

	/* Resume both, feed both suffixes interleaved, free independently. */
	{
		struct sink ra, rb;
		FLAC__StreamEncoder *era, *erb;
		unsigned fa, fb;
		if(!sink_init(&ra) || !sink_init(&rb)) {
			sink_free(&ra);
			sink_free(&rb);
			goto done;
		}
		memcpy(ra.data, sa.data, off_a);
		ra.pos = ra.end = off_a;
		memcpy(rb.data, sb.data, off_b);
		rb.pos = rb.end = off_b;
		era = FLAC__stream_encoder_checkpoint_resume(state_a, size_a, off_a, sink_write, sink_seek, sink_tell, 0, &ra);
		erb = FLAC__stream_encoder_checkpoint_resume(state_b, size_b, off_b, sink_write, sink_seek, sink_tell, 0, &rb);
		if(era && erb) {
			fa = save_a;
			fb = save_b;
			while(fa < total_a || fb < total_b) {
				unsigned n = 61;
				if(fa < total_a) {
					unsigned k = n;
					if(fa + k > total_a) k = total_a - fa;
					if(!FLAC__stream_encoder_process_interleaved(era, pcm_a + (size_t)fa * 2, k))
						break;
					fa += k;
				}
				if(fb < total_b) {
					unsigned k = n;
					if(fb + k > total_b) k = total_b - fb;
					if(!FLAC__stream_encoder_process_interleaved(erb, pcm_b + fb, k))
						break;
					fb += k;
				}
			}
			if(fa == total_a && fb == total_b &&
			   FLAC__stream_encoder_finish(era) && FLAC__stream_encoder_finish(erb) &&
			   ra.end == sa.end && memcmp(ra.data, sa.data, sa.end) == 0 &&
			   rb.end == sb.end && memcmp(rb.data, sb.data, sb.end) == 0 &&
			   decode_matches(&cfg_a, ra.data, ra.end, total_a, 1) &&
			   decode_matches(&cfg_b, rb.data, rb.end, total_b, 1))
				result = 1;
		}
		if(era)
			FLAC__stream_encoder_delete(era);
		if(erb)
			FLAC__stream_encoder_delete(erb);
		sink_free(&ra);
		sink_free(&rb);
	}

done:
	if(ea)
		FLAC__stream_encoder_delete(ea);
	if(eb)
		FLAC__stream_encoder_delete(eb);
	if(sta)
		FLAC__metadata_object_delete(sta);
	if(stb)
		FLAC__metadata_object_delete(stb);
	free(state_a);
	free(state_b);
	free(pcm_a);
	free(pcm_b);
	sink_free(&sa);
	sink_free(&sb);
	TASK_CHECK(result);
	return 0;
}

/* One block + lookahead and exact-block saves at blocksize 4096. */
static int case_process_pending_positions(void)
{
	struct setup cfg = {1, 24, 44100, 4096, 1};
	struct checkpoint_plan plan = {9000, {4096, 4097, 8192}, 3, 0};
	TASK_CHECK(run_checkpoint_scenario(&cfg, &plan));
	return 0;
}

/* ---- case table ----------------------------------------------------------- */

const struct task_case task_cases[] = {
	{"buffered", "zero_samples", case_buffered_zero_samples},
	{"buffered", "each_position", case_buffered_each_position},
	{"buffered", "planar_mix", case_buffered_planar_mix},
	{"buffered", "short_stream", case_buffered_short_stream},
	{"container", "seektable_24bit_stereo", case_container_seektable_24bit_stereo},
	{"container", "seektable_mono_1024", case_container_seektable_mono_1024},
	{"container", "repeated_chain", case_container_repeated_chain},
	{"container", "reject_and_continue", case_container_reject_and_continue},
	{"process", "unsupported_config", case_process_unsupported_config},
	{"process", "two_independent_instances", case_process_two_independent_instances},
	{"process", "pending_positions", case_process_pending_positions}
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
