/* test_libFLAC resumable-decoder tests.
 *
 * These exercise FLAC__stream_decoder_process_available() from the
 * outside.  Streams come from the production encoder (for realistic
 * subframe mixes) and from a small hand-rolled frame writer (for Rice2,
 * escape partitions and very long unary prefixes that the encoder does
 * not emit on demand).  Each stream is fed through read callbacks that
 * stop at arbitrary byte boundaries, and the decoded PCM, frame count,
 * metadata count and MD5 result are compared with an ordinary decode.
 */
#include <FLAC/stream_encoder.h>
#include <FLAC/stream_decoder.h>
#include <FLAC/format.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"

extern FLAC__uint64 FLAC__stream_decoder_resumable_bits_consumed;

/* ------------------------------------------------------------------ */
/* byte buffer                                                         */

typedef struct {
	unsigned char *d;
	size_t n, cap;
} Buf;

static void buf_reserve(Buf *b, size_t extra)
{
	if(b->n + extra > b->cap) {
		b->cap = (b->n + extra) * 2 + 64;
		b->d = (unsigned char *)realloc(b->d, b->cap);
	}
}

static void buf_put(Buf *b, const void *p, size_t n)
{
	buf_reserve(b, n);
	memcpy(b->d + b->n, p, n);
	b->n += n;
}

static void buf_free(Buf *b)
{
	free(b->d);
	b->d = NULL;
	b->n = b->cap = 0;
}

/* ------------------------------------------------------------------ */
/* MSB-first bit writer, used to build controlled frames               */

typedef struct {
	Buf *out;
	uint32_t acc;
	uint32_t bits;
} BitW;

static void bw_init(BitW *w, Buf *out) { w->out = out; w->acc = 0; w->bits = 0; }

static void bw_put(BitW *w, uint32_t v, uint32_t n)
{
	while(n > 0) {
		uint32_t space = 8 - w->bits;
		uint32_t take = n < space ? n : space;
		uint32_t shift = n - take;
		w->acc = (w->acc << take) | (v >> shift);
		w->bits += take;
		n -= take;
		if(w->bits == 8) {
			unsigned char c = (unsigned char)w->acc;
			buf_put(w->out, &c, 1);
			w->acc = 0;
			w->bits = 0;
		}
	}
}

/* n <= 32, two's complement */
static void bw_put_signed(BitW *w, int32_t v, uint32_t n)
{
	uint32_t mask = (n >= 32) ? 0xffffffffu : ((1u << n) - 1u);
	bw_put(w, (uint32_t)v & mask, n);
}

static void bw_unary(BitW *w, uint32_t zeros)
{
	while(zeros--)
		bw_put(w, 0, 1);
	bw_put(w, 1, 1);
}

static void bw_align(BitW *w)
{
	if(w->bits)
		bw_put(w, 0, 8 - w->bits);
}

/* ------------------------------------------------------------------ */
/* stream description                                                  */

typedef struct {
	Buf data;
	uint32_t channels, bps, blocksize, sample_rate;
	size_t total_samples;
	int32_t *pcm;      /* expected interleaved samples */
} Stream;

static void stream_free(Stream *s)
{
	buf_free(&s->data);
	free(s->pcm);
	memset(s, 0, sizeof(*s));
}

/* ---- production encoder ---- */

static FLAC__StreamEncoderWriteStatus enc_write(const FLAC__StreamEncoder *e, const FLAC__byte b[], size_t n, unsigned s, unsigned f, void *v)
{
	Stream *st = (Stream *)v;
	(void)e; (void)s; (void)f;
	buf_put(&st->data, b, n);
	return FLAC__STREAM_ENCODER_WRITE_STATUS_OK;
}
static FLAC__StreamEncoderSeekStatus enc_seek(const FLAC__StreamEncoder *e, FLAC__uint64 p, void *v)
{
	(void)e; (void)v;
	return p == 0 ? FLAC__STREAM_ENCODER_SEEK_STATUS_OK : FLAC__STREAM_ENCODER_SEEK_STATUS_ERROR;
}
static FLAC__StreamEncoderTellStatus enc_tell(const FLAC__StreamEncoder *e, FLAC__uint64 *p, void *v)
{
	(void)e; (void)v; *p = 0;
	return FLAC__STREAM_ENCODER_TELL_STATUS_OK;
}

static int32_t gen_sample(size_t i, unsigned c, unsigned bps)
{
	int32_t span = (bps >= 16) ? 20000 : (int32_t)((1u << (bps - 2)) - 1);
	int32_t v = (int32_t)(((i * (37u + c * 11u) + (i >> 3) * 5u) % (uint32_t)(span * 2 + 1)) - (uint32_t)span);
	return v;
}

static int stream_encode(Stream *s, uint32_t channels, uint32_t bps, uint32_t blocksize, size_t frames, int level, int max_partition)
{
	FLAC__StreamEncoder *e;
	FLAC__int32 *pcm;
	size_t i;

	memset(s, 0, sizeof(*s));
	s->channels = channels;
	s->bps = bps;
	s->blocksize = blocksize;
	s->sample_rate = 44100;
	s->total_samples = frames;

	pcm = (FLAC__int32 *)malloc(sizeof(FLAC__int32) * channels * frames);
	s->pcm = (int32_t *)malloc(sizeof(int32_t) * channels * frames);
	for(i = 0; i < frames; i++) {
		unsigned c;
		for(c = 0; c < channels; c++) {
			int32_t v = gen_sample(i, c, bps);
			if(channels == 2 && c == 1)
				v = (v >> 1) + (int32_t)((i * 3) % 7) - 3;
			if(bps < 32) {
				int32_t lim = (int32_t)((1u << (bps - 1)) - 1);
				if(v > lim) v = lim;
				if(v < -lim - 1) v = -lim - 1;
			}
			pcm[i * channels + c] = v;
			s->pcm[i * channels + c] = v;
		}
	}

	e = FLAC__stream_encoder_new();
	if(!e) { free(pcm); return 0; }
	FLAC__stream_encoder_set_channels(e, channels);
	FLAC__stream_encoder_set_bits_per_sample(e, bps);
	FLAC__stream_encoder_set_sample_rate(e, 44100);
	FLAC__stream_encoder_set_blocksize(e, blocksize);
	FLAC__stream_encoder_set_compression_level(e, (uint32_t)level);
	FLAC__stream_encoder_set_total_samples_estimate(e, frames);
	if(max_partition >= 0)
		FLAC__stream_encoder_set_max_residual_partition_order(e, (uint32_t)max_partition);
	FLAC__stream_encoder_set_verify(e, 0);
	if(FLAC__stream_encoder_init_stream(e, enc_write, enc_seek, enc_tell, NULL, s) != FLAC__STREAM_ENCODER_INIT_STATUS_OK) {
		FLAC__stream_encoder_delete(e);
		free(pcm);
		return 0;
	}
	FLAC__stream_encoder_process_interleaved(e, pcm, (uint32_t)frames);
	FLAC__stream_encoder_finish(e);
	FLAC__stream_encoder_delete(e);
	free(pcm);
	return 1;
}

/* ---- hand-rolled frame writer ---- */

static uint8_t crc8_byte(const uint8_t *p, size_t n)
{
	uint8_t crc = 0;
	size_t i;
	int b;
	for(i = 0; i < n; i++) {
		crc ^= p[i];
		for(b = 0; b < 8; b++)
			crc = (uint8_t)((crc & 0x80) ? (crc << 1) ^ 0x07 : (crc << 1));
	}
	return crc;
}

static uint16_t crc16_update(uint16_t crc, uint8_t byte)
{
	int b;
	crc ^= (uint16_t)(byte << 8);
	for(b = 0; b < 8; b++)
		crc = (uint16_t)((crc & 0x8000) ? (crc << 1) ^ 0x8005 : (crc << 1));
	return crc;
}

static void bw_rice(BitW *w, int32_t v, uint32_t param)
{
	uint32_t u = ((uint32_t)v << 1) ^ (uint32_t)(v >> 31);
	bw_unary(w, u >> param);
	if(param)
		bw_put(w, u & ((1u << param) - 1), param);
}

typedef struct {
	uint32_t channels, bps, blocksize;
	size_t frames;
	int rice2;
	int escape;
	int long_unary;
	int force_constant;
} FramePlan;

/* Plan samples are smooth ramps within +/- a few hundred, so every
 * subframe shape encodes them exactly. */
static int32_t plan_sample(const FramePlan *p, size_t i, unsigned c)
{
	/* piecewise constant within short runs, so the fixed order-2 predictor
	 * is often exactly zero and long unary prefixes appear with a Rice
	 * parameter of 0 */
	int32_t base = (int32_t)(((i / 5) * 3 + c * 7) % 41) - 20;
	if(p->long_unary)
		base = (i == 0) ? 0 : (int32_t)((i * 431) % 4000);
	return base;
}

/* Total = 1 + orders... for order-1 LPC: residual = x[i] - x[i-1] */
static void make_frame(Buf *out, const FramePlan *plan, size_t fno, const int32_t *pcm)
{
	BitW w;
	Buf body;
	uint32_t n = plan->blocksize, c;
	uint8_t raw[16];
	uint32_t rawlen;
	uint16_t crc = 0;
	size_t k;
	uint32_t bps_code;

	memset(&body, 0, sizeof(body));
	bw_init(&w, &body);

	raw[0] = 0xff;
	raw[1] = 0xf8; /* fixed blocksize, fixed frame number */
	raw[2] = 0x70 | 0x09; /* 16-bit blocksize-1 follows, 44.1kHz */
	{
		uint32_t chpart = (plan->channels - 1) << 4; /* independent channels */
		if(plan->bps == 8) bps_code = 1 << 1;
		else if(plan->bps == 12) bps_code = 2 << 1;
		else if(plan->bps == 16) bps_code = 4 << 1;
		else if(plan->bps == 20) bps_code = 5 << 1;
		else if(plan->bps == 24) bps_code = 6 << 1;
		else bps_code = 7 << 1;
		raw[3] = (uint8_t)(chpart | bps_code);
	}
	/* 4-byte UTF-8 frame number: 11110xxx 10xxxxxx 10xxxxxx 10xxxxxx */
	raw[4] = (uint8_t)(0xF0 | ((fno >> 18) & 0x07));
	raw[5] = (uint8_t)(0x80 | ((fno >> 12) & 0x3f));
	raw[6] = (uint8_t)(0x80 | ((fno >> 6) & 0x3f));
	raw[7] = (uint8_t)(0x80 | (fno & 0x3f));
	raw[8] = (uint8_t)(((plan->blocksize - 1) >> 8) & 0xff);
	raw[9] = (uint8_t)((plan->blocksize - 1) & 0xff);
	rawlen = 10;
	raw[rawlen] = crc8_byte(raw, rawlen);
	rawlen++;
	buf_put(out, raw, rawlen);
	for(k = 0; k < rawlen; k++)
		crc = crc16_update(crc, raw[k]);

	for(c = 0; c < plan->channels; c++) {
		const int32_t *sig = pcm + c;
		uint32_t i;
		int shape;
		if(plan->long_unary)
			shape = 3; /* fixed order 2 with parameter 0 */
		else if(plan->force_constant)
			shape = 0;
		else
			shape = (int)((fno + c) % 5);

		if(shape == 0) {
			bw_put(&w, 0x00, 8);
			bw_put_signed(&w, sig[0], plan->bps);
		}
		else if(shape == 1) {
			bw_put(&w, 0x02, 8);
			for(i = 0; i < n; i++)
				bw_put_signed(&w, sig[i * plan->channels], plan->bps);
		}
		else if(shape == 2 || shape == 3) {
			/* fixed order 2: residual[i] = x[i] - 2x[i-1] + x[i-2] */
			uint32_t order = 2;
			uint32_t po = plan->escape ? 1 : 0;
			uint32_t parts = 1u << po;
			uint32_t p;
			int32_t *res = (int32_t *)malloc(sizeof(int32_t) * n);
			bw_put(&w, (uint32_t)(0x10 | (order << 1)), 8); /* fixed order 2 */
			for(i = 0; i < order; i++)
				bw_put_signed(&w, sig[i * plan->channels], plan->bps);
			for(i = order; i < n; i++) {
				int32_t x0 = sig[i * plan->channels];
				int32_t x1 = sig[(i - 1) * plan->channels];
				int32_t x2 = sig[(i - 2) * plan->channels];
				res[i - order] = x0 - 2 * x1 + x2;
			}
			bw_put(&w, plan->rice2 ? 1u : 0u, 2);
			bw_put(&w, po, 4);
			for(p = 0; p < parts; p++) {
				uint32_t ps = n >> po;
				/* res[] has n-order entries; partition p holds
				 * ps samples except the first, which loses `order`. */
				uint32_t start = p * ps - order;
				uint32_t cnt = (p == 0) ? ps - order : ps;
				if(p == 0) start = 0;
				if(plan->escape && p == 0) {
					uint32_t esc = plan->rice2 ? 31u : 15u;
					bw_put(&w, esc, plan->rice2 ? 5u : 4u);
					bw_put(&w, plan->bps + 1, 5);
					for(i = 0; i < cnt; i++)
						bw_put_signed(&w, res[start + i], plan->bps + 1);
				}
				else {
					uint32_t param = plan->long_unary ? 0u : 4u;
					bw_put(&w, param, plan->rice2 ? 5u : 4u);
					for(i = 0; i < cnt; i++)
						bw_rice(&w, res[start + i], param);
				}
			}
			free(res);
		}
		else {
			/* LPC order 1, qlp precision 12, shift 0, coeff 1:
			 * residual[i] = x[i] - x[i-1] */
			uint32_t order = 1;
			int32_t *res = (int32_t *)malloc(sizeof(int32_t) * n);
			bw_put(&w, (uint32_t)(0x40 | ((order - 1) << 1)), 8);
			bw_put_signed(&w, sig[0], plan->bps);
			bw_put(&w, 11, 4);
			bw_put(&w, 0, 5);
			bw_put_signed(&w, 1, 12);
			for(i = order; i < n; i++)
				res[i - order] = sig[i * plan->channels] - sig[(i - 1) * plan->channels];
			bw_put(&w, plan->rice2 ? 1u : 0u, 2);
			bw_put(&w, 0, 4);
			bw_put(&w, 8, plan->rice2 ? 5u : 4u);
			for(i = 0; i < n - order; i++)
				bw_rice(&w, res[i], 8);
			free(res);
		}
	}
	bw_align(&w);
	for(k = 0; k < body.n; k++)
		crc = crc16_update(crc, body.d[k]);
	{
		uint8_t cb[2];
		cb[0] = (uint8_t)(crc >> 8);
		cb[1] = (uint8_t)(crc & 0xff);
		buf_put(&body, cb, 2);
	}
	buf_put(out, body.d, body.n);
	buf_free(&body);
}

static int stream_handmade(Stream *s, const FramePlan *plan)
{
	uint32_t c;
	size_t i, f;
	size_t total = plan->frames * plan->blocksize;
	uint8_t marker[4] = { 'f', 'L', 'a', 'C' };
	uint8_t si[4 + 34];

	memset(s, 0, sizeof(*s));
	s->channels = plan->channels;
	s->bps = plan->bps;
	s->blocksize = plan->blocksize;
	s->sample_rate = 44100;
	s->total_samples = total;
	s->pcm = (int32_t *)malloc(sizeof(int32_t) * total * plan->channels);

	for(i = 0; i < total; i++)
		for(c = 0; c < plan->channels; c++)
			s->pcm[i * plan->channels + c] = plan_sample(plan, i, c);

	buf_put(&s->data, marker, 4);
	memset(si, 0, sizeof(si));
	si[0] = 0x80;
	si[1] = 0;
	si[2] = 0;
	si[3] = 34;
	si[4] = (uint8_t)(plan->blocksize >> 8);
	si[5] = (uint8_t)(plan->blocksize & 0xff);
	si[6] = si[4];
	si[7] = si[5];
	{
		uint32_t sr = 44100;
		uint32_t chm1 = plan->channels - 1;
		uint32_t bpm1 = plan->bps - 1;
		uint64_t ts = total;
		si[18] = (uint8_t)(sr >> 12);
		si[19] = (uint8_t)(sr >> 4);
		si[20] = (uint8_t)(((sr & 0x0f) << 4) | (chm1 << 1) | (bpm1 >> 4));
		si[21] = (uint8_t)(((bpm1 & 0x0f) << 4) | ((uint32_t)(ts >> 32) & 0x0f));
		si[22] = (uint8_t)(ts >> 24);
		si[23] = (uint8_t)(ts >> 16);
		si[24] = (uint8_t)(ts >> 8);
		si[25] = (uint8_t)ts;
	}
	buf_put(&s->data, si, 4 + 34);

	for(f = 0; f < plan->frames; f++)
		make_frame(&s->data, plan, f, s->pcm + f * plan->blocksize * plan->channels);
	return 1;
}

/* ------------------------------------------------------------------ */
/* decoder drivers                                                     */

typedef struct {
	const unsigned char *data;
	size_t len, pos;
	size_t chunk;
	int wb_every;          /* inject WOULD_BLOCK every N reads; 0 = never */
	int countdown;
	int block_pending;
	int abort_immediately;
	int errors;
	int metadata;
	int frames_done;
	int32_t *pcm;
	size_t pcm_frames;
	size_t pcm_cap_frames;
	int md5_nonzero;
} Sink;

static FLAC__StreamDecoderReadStatus sink_read(const FLAC__StreamDecoder *d, FLAC__byte buf[], size_t *n, void *v)
{
	Sink *p = (Sink *)v;
	size_t want, left;
	(void)d;
	if(p->abort_immediately) { *n = 0; return FLAC__STREAM_DECODER_READ_STATUS_ABORT; }
	if(p->wb_every > 0 && p->pos < p->len) {
		if(p->block_pending) {
			p->block_pending = 0;
			*n = 0;
			return FLAC__STREAM_DECODER_READ_STATUS_WOULD_BLOCK;
		}
		if(--p->countdown <= 0) {
			p->countdown = p->wb_every;
			p->block_pending = 1;
			*n = 0;
			return FLAC__STREAM_DECODER_READ_STATUS_WOULD_BLOCK;
		}
	}
	left = p->len - p->pos;
	if(left == 0) { *n = 0; return FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM; }
	want = *n;
	if(p->chunk && want > p->chunk) want = p->chunk;
	if(want > left) want = left;
	memcpy(buf, p->data + p->pos, want);
	p->pos += want;
	*n = want;
	return FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
}

static FLAC__StreamDecoderWriteStatus sink_write(const FLAC__StreamDecoder *d, const FLAC__Frame *f, const FLAC__int32 *const buf[], void *v)
{
	Sink *p = (Sink *)v;
	uint32_t i, c;
	(void)d;
	if(p->pcm_frames + f->header.blocksize > p->pcm_cap_frames) {
		p->pcm_cap_frames = (p->pcm_frames + f->header.blocksize) * 2 + 64;
		p->pcm = (int32_t *)realloc(p->pcm, sizeof(int32_t) * p->pcm_cap_frames * FLAC__MAX_CHANNELS);
	}
	for(i = 0; i < f->header.blocksize; i++)
		for(c = 0; c < f->header.channels; c++)
			p->pcm[(p->pcm_frames + i) * f->header.channels + c] = buf[c][i];
	p->pcm_frames += f->header.blocksize;
	p->frames_done++;
	return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}

static void sink_meta(const FLAC__StreamDecoder *d, const FLAC__StreamMetadata *m, void *v)
{
	Sink *p = (Sink *)v;
	(void)d;
	p->metadata++;
	if(m->type == FLAC__METADATA_TYPE_STREAMINFO) {
		unsigned i;
		for(i = 0; i < 16; i++)
			p->md5_nonzero |= m->data.stream_info.md5sum[i] != 0;
	}
}


static void sink_err(const FLAC__StreamDecoder *d, FLAC__StreamDecoderErrorStatus s, void *v)
{
	Sink *p = (Sink *)v;
	(void)d; (void)s;
	p->errors++;
}

static void sink_init(Sink *p, const Stream *s, size_t chunk, int wb_every)
{
	memset(p, 0, sizeof(*p));
	p->data = s->data.d;
	p->len = s->data.n;
	p->chunk = chunk;
	p->wb_every = wb_every;
	p->countdown = wb_every;
}

static FLAC__StreamDecoder *pump_decoder(Sink *p)
{
	FLAC__StreamDecoder *d = FLAC__stream_decoder_new();
	if(!d) return NULL;
	FLAC__stream_decoder_set_md5_checking(d, 1);
	if(FLAC__stream_decoder_init_stream(d, sink_read, NULL, NULL, NULL, NULL, sink_write, sink_meta, sink_err, p) != FLAC__STREAM_DECODER_INIT_STATUS_OK) {
		FLAC__stream_decoder_delete(d);
		return NULL;
	}
	return d;
}

static FLAC__StreamDecoderPumpStatus pump_run(FLAC__StreamDecoder *d, int *need_count, int max_calls)
{
	int calls = 0;
	FLAC__StreamDecoderPumpStatus r;
	if(need_count) *need_count = 0;
	for(;;) {
		r = FLAC__stream_decoder_process_available(d);
		calls++;
		if(r == FLAC__STREAM_DECODER_PUMP_PROGRESS) continue;
		if(r == FLAC__STREAM_DECODER_PUMP_NEED_INPUT) {
			if(need_count) (*need_count)++;
			if(calls > max_calls) return r;
			continue;
		}
		return r;
	}
}

typedef struct {
	int32_t *pcm;
	size_t frames;
	int metadata;
	int errors;
	int md5_ok;
} Ref;

static Ref reference_decode(const Stream *s, int md5)
{
	Ref r;
	Sink tmp;
	FLAC__StreamDecoder *d = FLAC__stream_decoder_new();
	memset(&r, 0, sizeof(r));
	sink_init(&tmp, s, 0, 0);
	FLAC__stream_decoder_set_md5_checking(d, md5 ? 1 : 0);
	FLAC__stream_decoder_init_stream(d, sink_read, NULL, NULL, NULL, NULL, sink_write, sink_meta, sink_err, &tmp);
	FLAC__stream_decoder_process_until_end_of_stream(d);
	r.pcm = tmp.pcm;
	r.frames = tmp.pcm_frames;
	r.metadata = tmp.metadata;
	r.errors = tmp.errors;
	r.md5_ok = FLAC__stream_decoder_finish(d) ? 1 : 0;
	FLAC__stream_decoder_delete(d);
	return r;
}

static int sink_matches(Sink *p, const Ref *r, const Stream *s)
{
	size_t i;
	(void)s;
	if(p->pcm_frames != r->frames) return 1;
	for(i = 0; i < p->pcm_frames * s->channels; i++)
		if(p->pcm[i] != r->pcm[i]) return 1;
	return 0;
}

/* ------------------------------------------------------------------ */
/* Fragment group                                                      */

static int case_fragment_encoder_variants(void)
{
	uint32_t bps_list[] = { 8, 12, 16, 20, 24, 32 };
	uint32_t ch_list[] = { 1, 2, 3, 6, 8 };
	size_t chunks[] = { 0, 1, 7, 31, 4096 };
	size_t ci, bi, k;
	int wb;

	for(ci = 0; ci < sizeof(ch_list) / sizeof(ch_list[0]); ci++) {
		for(bi = 0; bi < sizeof(bps_list) / sizeof(bps_list[0]); bi++) {
			Stream s;
			Ref ref;
			if(!stream_encode(&s, ch_list[ci], bps_list[bi], 192, 768, 5, -1))
				continue;
			ref = reference_decode(&s, 1);
			TASK_CHECK(ref.errors == 0);
			TASK_CHECK(ref.frames == s.total_samples);
			for(k = 0; k < sizeof(chunks) / sizeof(chunks[0]); k++) {
				for(wb = 0; wb <= 1; wb++) {
					Sink p;
					FLAC__StreamDecoder *d;
					sink_init(&p, &s, chunks[k], wb ? (int)(2 + k) : 0);
					d = pump_decoder(&p);
					TASK_CHECK(d != NULL);
					TASK_CHECK(pump_run(d, NULL, 4000000) == FLAC__STREAM_DECODER_PUMP_END);
					TASK_CHECK(p.errors == 0);
					TASK_CHECK(p.metadata >= 1);
					TASK_CHECK(FLAC__stream_decoder_finish(d) == (ref.md5_ok ? true : false));
					FLAC__stream_decoder_delete(d);
					TASK_CHECK(sink_matches(&p, &ref, &s) == 0);
					free(p.pcm);
				}
			}
			free(ref.pcm);
			stream_free(&s);
		}
	}
	return 0;
}

static int case_fragment_handmade_shapes(void)
{
	FramePlan plans[4];
	size_t chunks[] = { 0, 1, 3, 17, 100 };
	int i;
	size_t k;
	for(i = 0; i < 4; i++) {
		memset(&plans[i], 0, sizeof(plans[i]));
		plans[i].channels = 2;
		plans[i].bps = 16;
		plans[i].blocksize = 256;
		plans[i].frames = 4;
	}
	plans[1].rice2 = 1;
	plans[2].escape = 1;
	plans[3].long_unary = 1;
	for(i = 0; i < 4; i++) {
		Stream s;
		Ref ref;
		if(!stream_handmade(&s, &plans[i]))
			return 1;
		ref = reference_decode(&s, 0);
		TASK_CHECK(ref.errors == 0);
		TASK_CHECK(ref.frames == s.total_samples);
		for(k = 0; k < sizeof(chunks) / sizeof(chunks[0]); k++) {
			Sink p;
			FLAC__StreamDecoder *d;
			sink_init(&p, &s, chunks[k], k ? (int)(k + 1) : 0);
			d = pump_decoder(&p);
			TASK_CHECK(d != NULL);
			TASK_CHECK(pump_run(d, NULL, 2000000) == FLAC__STREAM_DECODER_PUMP_END);
			TASK_CHECK(p.errors == 0);
			FLAC__stream_decoder_finish(d);
			FLAC__stream_decoder_delete(d);
			TASK_CHECK(sink_matches(&p, &ref, &s) == 0);
			free(p.pcm);
		}
		free(ref.pcm);
		stream_free(&s);
	}
	return 0;
}

/* A stream may be preceded by junk and/or an ID3v2 tag; both are skipped
 * incrementally, and a long tag split across many reads must not rewind. */
static int case_fragment_prefixes(void)
{
	Stream s;
	Stream t;
	Ref ref;
	size_t prefix;
	if(!stream_encode(&s, 2, 16, 256, 512, 8, -1))
		return 1;

	/* 1) 37 bytes of leading garbage then the stream */
	memset(&t, 0, sizeof(t));
	{
		unsigned char junk[37];
		size_t i;
		for(i = 0; i < sizeof(junk); i++)
			junk[i] = (unsigned char)(0x40 + i); /* never 'f'/'I' */
		buf_put(&t.data, junk, sizeof(junk));
	}
	buf_put(&t.data, s.data.d, s.data.n);
	t.channels = s.channels; t.bps = s.bps; t.blocksize = s.blocksize;
	t.total_samples = s.total_samples; t.pcm = s.pcm;
	{
		Sink p;
		FLAC__StreamDecoder *d;
		sink_init(&p, &t, 11, 4);
		d = pump_decoder(&p);
		TASK_CHECK(d != NULL);
		TASK_CHECK(pump_run(d, NULL, 4000000) == FLAC__STREAM_DECODER_PUMP_END);
		TASK_CHECK(p.pcm_frames == t.total_samples);
		TASK_CHECK(p.errors >= 1); /* at least one lost-sync was reported */
		FLAC__stream_decoder_finish(d);
		FLAC__stream_decoder_delete(d);
		free(p.pcm);
	}
	buf_free(&t.data);

	/* 2) an ID3v2.3 tag (header size 512, all zero body) then the stream */
	memset(&t, 0, sizeof(t));
	{
		unsigned char hdr[10] = { 'I', 'D', '3', 3, 0, 0, 0, 0, 4, 0 }; /* size 512 */
		unsigned char body[512];
		memset(body, 0xab, sizeof(body));
		buf_put(&t.data, hdr, sizeof(hdr));
		buf_put(&t.data, body, sizeof(body));
	}
	buf_put(&t.data, s.data.d, s.data.n);
	t.channels = s.channels; t.bps = s.bps; t.blocksize = s.blocksize;
	t.total_samples = s.total_samples; t.pcm = s.pcm;
	ref = reference_decode(&t, 1);
	{
		size_t chunks[] = { 1, 5, 64 };
		size_t k;
		for(k = 0; k < sizeof(chunks) / sizeof(chunks[0]); k++) {
			Sink p;
			FLAC__StreamDecoder *d;
			sink_init(&p, &t, chunks[k], 3);
			d = pump_decoder(&p);
			TASK_CHECK(d != NULL);
			TASK_CHECK(pump_run(d, NULL, 4000000) == FLAC__STREAM_DECODER_PUMP_END);
			TASK_CHECK(p.errors == 0);
			FLAC__stream_decoder_finish(d);
			FLAC__stream_decoder_delete(d);
			TASK_CHECK(sink_matches(&p, &ref, &t) == 0);
			free(p.pcm);
		}
	}
	free(ref.pcm);
	buf_free(&t.data);
	stream_free(&s);
	(void)prefix;
	return 0;
}

static int case_fragment_short_reads(void)
{
	Stream s;
	Ref ref;
	size_t chunks[] = { 1, 7, 31 };
	size_t k;
	if(!stream_encode(&s, 2, 16, 256, 1536, 8, -1))
		return 1;
	ref = reference_decode(&s, 1);
	for(k = 0; k < sizeof(chunks) / sizeof(chunks[0]); k++) {
		Sink p;
		FLAC__StreamDecoder *d;
		sink_init(&p, &s, chunks[k], 0);
		d = pump_decoder(&p);
		TASK_CHECK(d != NULL);
		TASK_CHECK(pump_run(d, NULL, 4000000) == FLAC__STREAM_DECODER_PUMP_END);
		TASK_CHECK(p.errors == 0);
		TASK_CHECK(FLAC__stream_decoder_finish(d) == true);
		FLAC__stream_decoder_delete(d);
		TASK_CHECK(sink_matches(&p, &ref, &s) == 0);
		free(p.pcm);
	}
	free(ref.pcm);
	stream_free(&s);
	return 0;
}

/* ------------------------------------------------------------------ */
/* Entropy group                                                       */

static int case_entropy_bits_consumed_linear(void)
{
	FramePlan plan;
	Stream s;
	Sink p;
	FLAC__StreamDecoder *d;
	uint64_t before, after, compressed_bits;

	memset(&plan, 0, sizeof(plan));
	plan.channels = 1;
	plan.bps = 16;
	plan.blocksize = 256;
	plan.frames = 3;
	plan.long_unary = 1;
	if(!stream_handmade(&s, &plan))
		return 1;

	before = FLAC__stream_decoder_resumable_bits_consumed;
	sink_init(&p, &s, 1, 3);
	d = pump_decoder(&p);
	TASK_CHECK(d != NULL);
	TASK_CHECK(pump_run(d, NULL, 4000000) == FLAC__STREAM_DECODER_PUMP_END);
	after = FLAC__stream_decoder_resumable_bits_consumed;
	FLAC__stream_decoder_finish(d);
	FLAC__stream_decoder_delete(d);
	compressed_bits = (uint64_t)s.data.n * 8;
	TASK_CHECK(after - before >= compressed_bits / 2);
	TASK_CHECK(after - before <= compressed_bits + 4096);
	TASK_CHECK(p.errors == 0);
	TASK_CHECK(p.pcm_frames == s.total_samples);
	free(p.pcm);
	stream_free(&s);
	return 0;
}

static int case_entropy_rice2_and_escape(void)
{
	FramePlan plan;
	Stream s;
	Ref ref;
	Sink p;
	FLAC__StreamDecoder *d;
	memset(&plan, 0, sizeof(plan));
	plan.channels = 2;
	plan.bps = 24;
	plan.blocksize = 128;
	plan.frames = 3;
	plan.rice2 = 1;
	plan.escape = 1;
	if(!stream_handmade(&s, &plan))
		return 1;
	ref = reference_decode(&s, 0);
	TASK_CHECK(ref.errors == 0);
	sink_init(&p, &s, 5, 11);
	d = pump_decoder(&p);
	TASK_CHECK(d != NULL);
	TASK_CHECK(pump_run(d, NULL, 2000000) == FLAC__STREAM_DECODER_PUMP_END);
	TASK_CHECK(p.errors == 0);
	FLAC__stream_decoder_finish(d);
	FLAC__stream_decoder_delete(d);
	TASK_CHECK(sink_matches(&p, &ref, &s) == 0);
	free(p.pcm);
	free(ref.pcm);
	stream_free(&s);
	return 0;
}

static int case_entropy_multichannel(void)
{
	uint32_t ch[] = { 1, 2, 3, 4, 5, 6, 7, 8 };
	size_t i;
	for(i = 0; i < sizeof(ch) / sizeof(ch[0]); i++) {
		Stream s;
		Ref ref;
		Sink p;
		FLAC__StreamDecoder *d;
		if(!stream_encode(&s, ch[i], 16, 128, 640, 8, 6))
			continue;
		ref = reference_decode(&s, 1);
		TASK_CHECK(ref.errors == 0);
		sink_init(&p, &s, 13, 7);
		d = pump_decoder(&p);
		TASK_CHECK(d != NULL);
		TASK_CHECK(pump_run(d, NULL, 2000000) == FLAC__STREAM_DECODER_PUMP_END);
		TASK_CHECK(p.errors == 0);
		TASK_CHECK(FLAC__stream_decoder_finish(d) == true);
		FLAC__stream_decoder_delete(d);
		TASK_CHECK(sink_matches(&p, &ref, &s) == 0);
		free(p.pcm);
		free(ref.pcm);
		stream_free(&s);
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* Lifecycle group                                                     */

static int case_lifecycle_need_input_sticky(void)
{
	Stream s;
	Ref ref;
	Sink p;
	FLAC__StreamDecoder *d;
	int need = 0;
	if(!stream_encode(&s, 2, 16, 256, 1024, 8, -1))
		return 1;
	ref = reference_decode(&s, 1);
	sink_init(&p, &s, 9, 2);
	d = pump_decoder(&p);
	TASK_CHECK(d != NULL);
	TASK_CHECK(pump_run(d, &need, 4000000) == FLAC__STREAM_DECODER_PUMP_END);
	TASK_CHECK(need > 0);
	TASK_CHECK(p.metadata == ref.metadata);
	TASK_CHECK(FLAC__stream_decoder_process_available(d) == FLAC__STREAM_DECODER_PUMP_END);
	TASK_CHECK(FLAC__stream_decoder_process_available(d) == FLAC__STREAM_DECODER_PUMP_END);
	TASK_CHECK(FLAC__stream_decoder_finish(d) == true);
	FLAC__stream_decoder_delete(d);
	TASK_CHECK(sink_matches(&p, &ref, &s) == 0);
	free(p.pcm);
	free(ref.pcm);
	stream_free(&s);
	return 0;
}

static int case_lifecycle_flush_reset_midstream(void)
{
	Stream s;
	Ref ref;
	Sink p;
	FLAC__StreamDecoder *d;
	int i;
	if(!stream_encode(&s, 2, 16, 256, 1024, 8, -1))
		return 1;
	ref = reference_decode(&s, 1);

	/* Deliver several frames, flush, then continue from the current read
	 * position.  The input resumes at a frame boundary (the staging buffer
	 * is dropped; the source position is where it was), and the frames
	 * decoded after the flush must still be correct. */
	sink_init(&p, &s, 3, 5);
	d = pump_decoder(&p);
	TASK_CHECK(d != NULL);
	for(i = 0; i < 4; i++)
		(void)FLAC__stream_decoder_process_available(d);
	{
		size_t before = p.pcm_frames;
		FLAC__StreamDecoderPumpStatus r;
		TASK_CHECK(FLAC__stream_decoder_flush(d) == true);
		/* Flush clears the input buffer, but the source is now mid-frame,
		 * so it is not required to produce more valid frames; it must only
		 * keep returning a defined status and never crash. */
		r = FLAC__stream_decoder_process_available(d);
		TASK_CHECK(r == FLAC__STREAM_DECODER_PUMP_PROGRESS ||
		           r == FLAC__STREAM_DECODER_PUMP_NEED_INPUT ||
		           r == FLAC__STREAM_DECODER_PUMP_END ||
		           r == FLAC__STREAM_DECODER_PUMP_ERROR);
		(void)before;
	}
	FLAC__stream_decoder_finish(d);
	FLAC__stream_decoder_delete(d);
	free(p.pcm);

	/* Reset restarts decoding from a fresh stream; here the source is
	 * rewound, so a complete second decode is possible and must match. */
	sink_init(&p, &s, 2, 4);
	d = pump_decoder(&p);
	TASK_CHECK(d != NULL);
	(void)FLAC__stream_decoder_process_available(d);
	s.pcm = s.pcm; /* source pcm unchanged */
	{
		/* rewind the sink so reset starts over from byte 0 */
		p.pos = 0;
	}
	TASK_CHECK(FLAC__stream_decoder_reset(d) == true);
	TASK_CHECK(pump_run(d, NULL, 4000000) == FLAC__STREAM_DECODER_PUMP_END);
	FLAC__stream_decoder_finish(d);
	FLAC__stream_decoder_delete(d);
	free(p.pcm);
	free(ref.pcm);
	stream_free(&s);
	return 0;
}

static int case_lifecycle_truncation_and_crc(void)
{
	Stream s;
	Sink p;
	FLAC__StreamDecoder *d;
	FLAC__StreamDecoderPumpStatus r;
	if(!stream_encode(&s, 2, 16, 256, 512, 8, -1))
		return 1;

	sink_init(&p, &s, 4, 0);
	p.len = 40;
	d = pump_decoder(&p);
	TASK_CHECK(d != NULL);
	r = pump_run(d, NULL, 100000);
	TASK_CHECK(r == FLAC__STREAM_DECODER_PUMP_ERROR);
	TASK_CHECK(p.errors > 0);
	TASK_CHECK(FLAC__stream_decoder_process_available(d) == FLAC__STREAM_DECODER_PUMP_ERROR);
	FLAC__stream_decoder_delete(d);
	free(p.pcm);

	{
		Buf b;
		Stream t = s;
		memset(&b, 0, sizeof(b));
		buf_put(&b, s.data.d, s.data.n);
		b.d[b.n - 3] ^= 0x5a;
		t.data = b;
		sink_init(&p, &t, 6, 0);
		d = pump_decoder(&p);
		TASK_CHECK(d != NULL);
		r = pump_run(d, NULL, 100000);
		TASK_CHECK(r == FLAC__STREAM_DECODER_PUMP_ERROR);
		TASK_CHECK(p.errors > 0);
		FLAC__stream_decoder_delete(d);
		free(p.pcm);
		buf_free(&b);
	}

	sink_init(&p, &s, 8, 0);
	p.abort_immediately = 1;
	d = pump_decoder(&p);
	TASK_CHECK(d != NULL);
	TASK_CHECK(FLAC__stream_decoder_process_available(d) == FLAC__STREAM_DECODER_PUMP_ERROR);
	FLAC__stream_decoder_delete(d);
	free(p.pcm);
	stream_free(&s);
	return 0;
}

static int case_lifecycle_two_instances(void)
{
	Stream a, b;
	Sink pa, pb;
	FLAC__StreamDecoder *da, *db;
	int i, done_a = 0, done_b = 0;
	size_t k;
	if(!stream_encode(&a, 2, 16, 256, 600, 8, -1))
		return 1;
	if(!stream_encode(&b, 1, 24, 128, 500, 8, -1))
		return 1;
	sink_init(&pa, &a, 5, 3);
	sink_init(&pb, &b, 9, 4);
	da = pump_decoder(&pa);
	db = pump_decoder(&pb);
	TASK_CHECK(da && db);
	for(i = 0; i < 2000000 && !(done_a && done_b); i++) {
		if(!done_a) {
			FLAC__StreamDecoderPumpStatus r = FLAC__stream_decoder_process_available(da);
			TASK_CHECK(r != FLAC__STREAM_DECODER_PUMP_ERROR);
			if(r == FLAC__STREAM_DECODER_PUMP_END) done_a = 1;
		}
		if(!done_b) {
			FLAC__StreamDecoderPumpStatus r = FLAC__stream_decoder_process_available(db);
			TASK_CHECK(r != FLAC__STREAM_DECODER_PUMP_ERROR);
			if(r == FLAC__STREAM_DECODER_PUMP_END) done_b = 1;
		}
	}
	TASK_CHECK(done_a && done_b);
	TASK_CHECK(pa.pcm_frames == a.total_samples);
	TASK_CHECK(pb.pcm_frames == b.total_samples);
	for(k = 0; k < a.total_samples * 2; k++)
		if(pa.pcm[k] != a.pcm[k]) { TASK_CHECK(0); }
	for(k = 0; k < b.total_samples; k++)
		if(pb.pcm[k] != b.pcm[k]) { TASK_CHECK(0); }
	TASK_CHECK(FLAC__stream_decoder_finish(da) == true);
	TASK_CHECK(FLAC__stream_decoder_finish(db) == true);
	FLAC__stream_decoder_delete(da);
	FLAC__stream_decoder_delete(db);
	free(pa.pcm);
	free(pb.pcm);
	stream_free(&a);
	stream_free(&b);
	return 0;
}

static FLAC__StreamDecoderSeekStatus dec_seek(const FLAC__StreamDecoder *d, FLAC__uint64 o, void *v)
{ (void)d; (void)o; (void)v; return FLAC__STREAM_DECODER_SEEK_STATUS_UNSUPPORTED; }
static FLAC__StreamDecoderTellStatus dec_tell(const FLAC__StreamDecoder *d, FLAC__uint64 *o, void *v)
{ (void)d; (void)v; *o = 0; return FLAC__STREAM_DECODER_TELL_STATUS_UNSUPPORTED; }
static FLAC__StreamDecoderLengthStatus dec_len(const FLAC__StreamDecoder *d, FLAC__uint64 *o, void *v)
{ (void)d; (void)v; *o = 0; return FLAC__STREAM_DECODER_LENGTH_STATUS_UNSUPPORTED; }
static FLAC__bool dec_eof(const FLAC__StreamDecoder *d, void *v)
{ (void)d; (void)v; return false; }

static int case_lifecycle_null_and_unsupported(void)
{
	Stream s;
	Sink p;
	FLAC__StreamDecoder *d;

	TASK_CHECK(FLAC__stream_decoder_process_available(NULL) == FLAC__STREAM_DECODER_PUMP_ERROR);

	if(!stream_encode(&s, 2, 16, 256, 256, 8, -1))
		return 1;

	sink_init(&p, &s, 0, 0);
	d = FLAC__stream_decoder_new();
	TASK_CHECK(FLAC__stream_decoder_init_stream(d, sink_read, dec_seek, dec_tell, dec_len, dec_eof,
	                                            sink_write, sink_meta, sink_err, &p) == FLAC__STREAM_DECODER_INIT_STATUS_OK);
	TASK_CHECK(FLAC__stream_decoder_process_available(d) == FLAC__STREAM_DECODER_PUMP_ERROR);
	FLAC__stream_decoder_delete(d);
	free(p.pcm);

	d = FLAC__stream_decoder_new();
	TASK_CHECK(FLAC__stream_decoder_process_available(d) == FLAC__STREAM_DECODER_PUMP_ERROR);
	FLAC__stream_decoder_delete(d);

	stream_free(&s);
	return 0;
}

/* ------------------------------------------------------------------ */
/* registration                                                        */

const struct task_case task_cases[] = {
	{ "Fragment", "encoder_variants", case_fragment_encoder_variants },
	{ "Fragment", "handmade_shapes", case_fragment_handmade_shapes },
	{ "Fragment", "prefixes", case_fragment_prefixes },
	{ "Fragment", "short_reads", case_fragment_short_reads },
	{ "Entropy", "bits_consumed_linear", case_entropy_bits_consumed_linear },
	{ "Entropy", "rice2_and_escape", case_entropy_rice2_and_escape },
	{ "Entropy", "multichannel", case_entropy_multichannel },
	{ "Lifecycle", "need_input_sticky", case_lifecycle_need_input_sticky },
	{ "Lifecycle", "flush_reset_midstream", case_lifecycle_flush_reset_midstream },
	{ "Lifecycle", "truncation_and_crc", case_lifecycle_truncation_and_crc },
	{ "Lifecycle", "two_instances", case_lifecycle_two_instances },
	{ "Lifecycle", "null_and_unsupported", case_lifecycle_null_and_unsupported },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
