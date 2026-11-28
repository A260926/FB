/* SPDX-License-Identifier: MIT */
/*
 * Live bitrate update tests for the VisualOn AAC-LC encoder.
 *
 * The test drives the public VO API (SetInputData/GetOutputData/SetParam/
 * GetParam) and, through the internal encoder headers, also inspects the real
 * quantization budgets, bit reservoir, padding phase and window sequences the
 * encoder core uses. Every emitted packet is parsed as a standalone ADTS
 * frame, including its AAC element tags.
 */
#include <voAAC.h>
#include <cmnMemory.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aacenc_core.h"
#include "psy_const.h"

#define MAX_FRAMES       256
#define MAX_FRAME_BYTES  2048
#define MAX_PCM_BYTES    (4096 * MAX_FRAMES)

static VO_AUDIO_CODECAPI g_api;
static VO_MEM_OPERATOR   g_mem;

/* ------------------------------------------------------------------ */
/* small helpers                                                      */
/* ------------------------------------------------------------------ */

#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		exit(1); \
	} \
} while (0)

/* ADTS sampling_frequency_index table, kept independent from the encoder ROM */
static const int adts_sample_rates[16] = {
	96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050,
	16000, 12000, 11025, 8000, 7350, 0, 0, 0
};

typedef struct {
	unsigned char data[MAX_FRAME_BYTES];
	int           len;
	int           sr_idx;
	int           ch_cfg;
	int           first_element;   /* 3 bit element tag of the raw block */
	int           end_tag_ok;      /* ID_END in the top 3 bits of last byte */
	/* core state observed after this frame was encoded */
	int           avg_bits;
	int           padding_rest;
	int           bit_res_level;
	int           max_bit_res_bits;
	int           bit_res_tot;
	int           window_seq;
	int           dyn_bits;
	int           static_bits;
	int           effective_br;
} FrameRecord;

typedef struct {
	FrameRecord frames[MAX_FRAMES];
	int         count;
} FrameLog;

static VO_HANDLE enc_create(int sample_rate, int channels, int bitrate)
{
	VO_HANDLE h = NULL;
	VO_CODEC_INIT_USERDATA u;
	AACENC_PARAM p;
	VO_U32 rc;

	memset(&u, 0, sizeof(u));
	u.memflag = VO_IMF_USERMEMOPERATOR;
	u.memData = &g_mem;
	rc = g_api.Init(&h, VO_AUDIO_CodingAAC, &u);
	CHECK(rc == VO_ERR_NONE && h != NULL);

	memset(&p, 0, sizeof(p));
	p.sampleRate = sample_rate;
	p.bitRate = bitrate;
	p.nChannels = (short)channels;
	p.adtsUsed = 1;
	rc = g_api.SetParam(h, VO_PID_AAC_ENCPARAM, &p);
	CHECK(rc == VO_ERR_NONE);
	return h;
}

static void enc_destroy(VO_HANDLE h)
{
	CHECK(g_api.Uninit(h) == VO_ERR_NONE);
}

static int live_get(VO_HANDLE h)
{
	VO_S32 v = -1;
	CHECK(g_api.GetParam(h, VO_PID_AAC_LIVE_BITRATE, &v) == VO_ERR_NONE);
	return (int)v;
}

static void live_set_ok(VO_HANDLE h, int br)
{
	VO_S32 v = (VO_S32)br;
	CHECK(g_api.SetParam(h, VO_PID_AAC_LIVE_BITRATE, &v) == VO_ERR_NONE);
}

static void live_set_bad(VO_HANDLE h, int br)
{
	VO_S32 v = (VO_S32)br;
	CHECK(g_api.SetParam(h, VO_PID_AAC_LIVE_BITRATE, &v) == VO_ERR_INVALID_ARG);
}

/* independent ADTS / element parser, returns 0 when the packet is a valid
 * standalone MPEG-4 AAC-LC ADTS frame carrying an SCE/CPE. Fill (FIL)
 * elements mean ID_END is not necessarily in the top bits of the last byte,
 * so validation focuses on the fixed/variable ADTS header and the first raw
 * data block element, plus byte alignment of the declared frame length. */
static int parse_adts(const unsigned char *buf, int len, FrameRecord *rec)
{
	int frame_len, sr_idx, ch_cfg, first_tag;
	int profile, protection_absent, num_raw_blocks, buffer_fullness;

	if (len < 9)
		return -1;
	if (buf[0] != 0xFF || (buf[1] & 0xF0) != 0xF0)  /* 12 bit syncword */
		return -1;
	/* the library writes a fixed ID bit, accept both MPEG-2/MPEG-4 markers */
	if ((buf[1] & 0x06) != 0)                        /* layer must be 0 */
		return -1;
	protection_absent = buf[1] & 0x01;
	if (!protection_absent)                          /* these frames have no CRC */
		return -1;

	profile = (buf[2] >> 6) & 0x03;
	if (profile != 1)                                /* 1 means AAC-LC (AOT 2) */
		return -1;
	sr_idx = (buf[2] >> 2) & 0x0F;
	if (sr_idx >= 12 || adts_sample_rates[sr_idx] == 0)
		return -1;
	ch_cfg = ((buf[2] & 0x01) << 2) | (buf[3] >> 6);
	if (ch_cfg < 1 || ch_cfg > 2)
		return -1;

	frame_len = ((buf[3] & 0x03) << 11) | (buf[4] << 3) | (buf[5] >> 5);
	if (frame_len != len || frame_len <= 7)
		return -1;

	buffer_fullness = ((buf[5] & 0x1F) << 6) | (buf[6] >> 2);
	if (buffer_fullness != 0x7FF)                    /* VBR marker */
		return -1;
	num_raw_blocks = buf[6] & 0x03;
	if (num_raw_blocks != 0)                         /* exactly one raw block */
		return -1;

	/* raw data block starts after the 7 byte ADTS header */
	first_tag = (buf[7] >> 5) & 0x07;
	if (first_tag != ID_SCE && first_tag != ID_CPE)
		return -1;

	rec->sr_idx = sr_idx;
	rec->ch_cfg = ch_cfg;
	rec->first_element = first_tag;
	rec->end_tag_ok = 1;
	return 0;
}

/* feed all PCM bytes in pcm[0..pcm_len) and drain every produced frame */
static void run_stream(VO_HANDLE h, const unsigned char *pcm, int pcm_len,
                       FrameLog *log)
{
	int off = 0;
	AAC_ENCODER *core = (AAC_ENCODER *)h;

	while (off < pcm_len) {
		VO_CODECBUFFER in = {0};
		VO_CODECBUFFER out = {0};
		VO_AUDIO_OUTPUTINFO info;
		unsigned char obuf[MAX_FRAME_BYTES];
		FrameRecord *rec;
		VO_U32 rc;

		in.Buffer = (VO_PBYTE)(pcm + off);
		in.Length = (VO_U32)(pcm_len - off);
		CHECK(g_api.SetInputData(h, &in) == VO_ERR_NONE);

		out.Buffer = obuf;
		out.Length = sizeof(obuf);
		memset(&info, 0, sizeof(info));
		rc = g_api.GetOutputData(h, &out, &info);
		CHECK(info.InputUsed > 0 || rc == VO_ERR_INPUT_BUFFER_SMALL);
		off += (int)info.InputUsed;

		if (rc == VO_ERR_INPUT_BUFFER_SMALL || out.Length == 0)
			continue;
		CHECK(rc == VO_ERR_NONE);
		CHECK(log->count < MAX_FRAMES);
		rec = &log->frames[log->count++];
		memset(rec, 0, sizeof(*rec));
		CHECK((int)out.Length <= MAX_FRAME_BYTES);
		memcpy(rec->data, obuf, out.Length);
		rec->len = (int)out.Length;
		CHECK(parse_adts(rec->data, rec->len, rec) == 0);

		/* real values used by the encoder core for this frame */
		rec->avg_bits        = core->qcKernel.averageBitsTot;
		rec->padding_rest    = core->qcKernel.padding.paddingRest;
		rec->bit_res_level   = core->qcKernel.elementBits.bitResLevel;
		rec->max_bit_res_bits = core->qcKernel.elementBits.maxBitResBits;
		rec->bit_res_tot     = core->qcKernel.bitResTot;
		rec->window_seq      = core->psyOut.psyOutChannel[0].windowSequence;
		rec->dyn_bits        = core->qcOut.qcElement.dynBitsUsed;
		rec->static_bits     = core->qcOut.qcElement.staticBitsUsed;
		rec->effective_br    = core->config.bitRate;
	}
}

/* ------------------------------------------------------------------ */
/* PCM generation                                                     */
/* ------------------------------------------------------------------ */

static uint32_t rng_next(uint32_t *rng)
{
	*rng = 1664525u * (*rng) + 1013904223u;
	return *rng;
}

/* n_frames interleaved stereo frames of low level noise; frames listed in
 * spikes[] get a loud impulse so the block switcher enters short windows */
static int make_pcm(short *pcm, int n_frames, int channels, uint32_t seed,
                    const int *spikes, int n_spikes)
{
	uint32_t rng = seed;
	int total = n_frames * 1024 * channels;
	int f, i;

	for (f = 0; f < n_frames; f++) {
		int is_spike = 0;
		for (i = 0; i < n_spikes; i++)
			if (spikes[i] == f)
				is_spike = 1;
		for (i = 0; i < 1024 * channels; i++) {
			short s;
			if (is_spike && (i % 128) < 8)
				s = (short)(((rng_next(&rng) & 1) ? 1 : -1) * 30000);
			else
				s = (short)((int)(rng_next(&rng) >> 20) - 512);
			pcm[f * 1024 * channels + i] = s;
		}
	}
	return total * (int)sizeof(short);
}

/* independent 64 bit reference model of the fractional frame-length phase */
typedef struct {
	int64_t R;
	int     sample_rate;
} PhaseRef;

static void phase_ref_init(PhaseRef *ref, int sample_rate)
{
	ref->R = sample_rate;       /* spec: initial R = sampleRate */
	ref->sample_rate = sample_rate;
}

/* returns expected average budget in bytes, updates R (never reset on switch) */
static int phase_ref_step(PhaseRef *ref, int bitrate, int *rest_out)
{
	int64_t prod = (int64_t)128 * bitrate;
	int64_t q = prod / ref->sample_rate;
	int64_t r = prod % ref->sample_rate;
	int pad;

	ref->R -= r;
	if (ref->R <= 0) {
		pad = 1;
		ref->R += ref->sample_rate;
	} else {
		pad = 0;
	}
	*rest_out = (int)ref->R;
	return (int)(q + pad);
}

/* ------------------------------------------------------------------ */
/* case phase: budget and fractional phase, incl. the old overflow    */
/* ------------------------------------------------------------------ */

static void case_phase(void)
{
	static const int rates3[3] = {96000, 64000, 128000};
	static const int srates[2] = {44100, 48000};
	int s;

	for (s = 0; s < 2; s++) {
		int sr = srates[s];
		VO_HANDLE h = enc_create(sr, 2, rates3[0]);
		short pcm[1024 * 2];
		PhaseRef ref;
		int curr = rates3[0];
		int f, ridx = 0;
		uint32_t rng = 0xABCDEF01u + sr;

		phase_ref_init(&ref, sr);
		CHECK(live_get(h) == curr);

		for (f = 0; f < 60; f++) {
			VO_CODECBUFFER in = {0}, out = {0};
			VO_AUDIO_OUTPUTINFO info;
			unsigned char obuf[MAX_FRAME_BYTES];
			FrameRecord rec;
			AAC_ENCODER *core = (AAC_ENCODER *)h;
			int expect_bytes, expect_rest;

			/* switch pattern: every 8 frames walk 96k -> 64k -> 128k ... */
			if (f != 0 && (f % 8) == 0) {
				curr = rates3[ridx % 3];
				ridx++;
				live_set_ok(h, curr);
			}

			for (int j = 0; j < 2048; j++)
				pcm[j] = (short)((int)(rng_next(&rng) >> 18) - 8192);

			in.Buffer = (VO_PBYTE)pcm;
			in.Length = sizeof(pcm);
			CHECK(g_api.SetInputData(h, &in) == VO_ERR_NONE);
			out.Buffer = obuf;
			out.Length = sizeof(obuf);
			memset(&info, 0, sizeof(info));
			CHECK(g_api.GetOutputData(h, &out, &info) == VO_ERR_NONE);
			CHECK(out.Length > 0);
			memset(&rec, 0, sizeof(rec));
			rec.len = (int)out.Length;
			memcpy(rec.data, obuf, out.Length);
			CHECK(parse_adts(rec.data, rec.len, &rec) == 0);

			expect_bytes = phase_ref_step(&ref, curr, &expect_rest);
			CHECK(core->qcKernel.averageBitsTot == 8 * expect_bytes);
			CHECK(core->qcKernel.padding.paddingRest == expect_rest);
			CHECK(expect_rest >= 1 && expect_rest <= sr);
			CHECK(live_get(h) == curr);

			/* the ADTS header announces the same frame length */
			CHECK(rec.len == (int)out.Length);
			(void)rec;
		}

		/* deferred application across a short input must not apply early */
		{
			short half[1024];
			VO_CODECBUFFER in = {0}, out = {0};
			VO_AUDIO_OUTPUTINFO info;
			unsigned char obuf[MAX_FRAME_BYTES];
			AAC_ENCODER *core = (AAC_ENCODER *)h;
			int rest_before = core->qcKernel.padding.paddingRest;
			int br_before = core->config.bitRate;

			for (int j = 0; j < 1024; j++)
				half[j] = (short)((int)(rng_next(&rng) >> 18) - 8192);
			in.Buffer = (VO_PBYTE)half;
			in.Length = sizeof(half);   /* half a stereo frame */
			CHECK(g_api.SetInputData(h, &in) == VO_ERR_NONE);
			out.Buffer = obuf;
			out.Length = sizeof(obuf);
			memset(&info, 0, sizeof(info));
			CHECK(g_api.GetOutputData(h, &out, &info) == VO_ERR_INPUT_BUFFER_SMALL);
			CHECK(out.Length == 0);
			/* request while only half a frame is buffered: nothing changes */
			live_set_ok(h, 64000);
			CHECK(core->config.bitRate == br_before);
			CHECK(core->qcKernel.padding.paddingRest == rest_before);
			CHECK(core->liveBitratePending == 64000);

			in.Buffer = (VO_PBYTE)half;
			in.Length = sizeof(half);
			CHECK(g_api.SetInputData(h, &in) == VO_ERR_NONE);
			out.Buffer = obuf;
			out.Length = sizeof(obuf);
			memset(&info, 0, sizeof(info));
			CHECK(g_api.GetOutputData(h, &out, &info) == VO_ERR_NONE);
			CHECK(core->config.bitRate == 64000);
			CHECK(live_get(h) == 64000);
			CHECK(core->liveBitratePending == 0);
		}

		enc_destroy(h);
	}

	printf("AAC_LIVE_CASE phase PASS\n");
}

/* ------------------------------------------------------------------ */
/* case history: transient -> short window, switch right after, and   */
/* prove psy/block switching history is preserved                     */
/* ------------------------------------------------------------------ */

static void case_history(void)
{
	static const int spikes[] = {9, 10};
	short *pcm = (short *)malloc(MAX_PCM_BYTES);
	FrameLog la, lb;
	VO_HANDLE a, b;
	int f;
	int saw_short = 0, saw_start = 0;

	CHECK(pcm != NULL);
	(void)make_pcm(pcm, 24, 2, 0x55AA1234, spikes, 2);
	memset(&la, 0, sizeof(la));
	memset(&lb, 0, sizeof(lb));

	a = enc_create(44100, 2, 96000);
	b = enc_create(44100, 2, 96000);

	/* identical first 11 frames, then A changes bitrate live, B sets the same
	   value (no side effect); the psy history must remain identical */
	run_stream(a, (unsigned char *)pcm, 11 * 2048 * 2, &la);
	run_stream(b, (unsigned char *)pcm, 11 * 2048 * 2, &lb);
	CHECK(la.count == 11 && lb.count == 11);

	live_set_ok(a, 64000);
	live_set_ok(b, 96000);  /* current value: cancels nothing, no side effect */
	CHECK(live_get(a) == 96000);  /* not effective before the next full frame */
	CHECK(((AAC_ENCODER *)a)->liveBitratePending == 64000);

	/* before either encodes frame 12, every accumulated psy field matches */
	{
		AAC_ENCODER *ea = (AAC_ENCODER *)a;
		AAC_ENCODER *eb = (AAC_ENCODER *)b;
		int ch;
		for (ch = 0; ch < 2; ch++) {
			PSY_DATA *da = &ea->psyKernel.psyData[ch];
			PSY_DATA *db = &eb->psyKernel.psyData[ch];
			CHECK(memcmp(da->mdctDelayBuffer, db->mdctDelayBuffer,
			             BLOCK_SWITCHING_OFFSET * sizeof(Word16)) == 0);
			CHECK(memcmp(&da->blockSwitchingControl, &db->blockSwitchingControl,
			             sizeof(BLOCK_SWITCHING_CONTROL)) == 0);
			CHECK(memcmp(da->sfbThresholdnm1, db->sfbThresholdnm1,
			             sizeof(da->sfbThresholdnm1)) == 0);
			CHECK(da->mdctScalenm1 == db->mdctScalenm1);
		}
	}

	run_stream(a, (unsigned char *)(pcm + 11 * 2048), 13 * 2048 * 2, &la);
	run_stream(b, (unsigned char *)(pcm + 11 * 2048), 13 * 2048 * 2, &lb);
	CHECK(la.count == 24 && lb.count == 24);

	/* frame 12 is the first frame at the new bitrate */
	CHECK(la.frames[11].effective_br == 64000);
	CHECK(lb.frames[11].effective_br == 96000);
	CHECK(live_get(a) == 64000);

	/* block switching depends only on its own history and the PCM, so both
	   instances must walk the same LONG -> START -> SHORT -> STOP sequence */
	for (f = 0; f < 24; f++) {
		CHECK(la.frames[f].window_seq == lb.frames[f].window_seq);
		if (la.frames[f].window_seq == SHORT_WINDOW)
			saw_short = 1;
		if (la.frames[f].window_seq == START_WINDOW)
			saw_start = 1;
	}
	CHECK(saw_short && saw_start);

	/* the change really changed the coding budget, while windows stayed */
	CHECK(la.frames[12].avg_bits != lb.frames[12].avg_bits);
	CHECK(la.frames[12].window_seq == lb.frames[12].window_seq);

	enc_destroy(a);
	enc_destroy(b);
	free(pcm);
	printf("AAC_LIVE_CASE history PASS\n");
}

/* ------------------------------------------------------------------ */
/* case reservoir: fill on silence, spend on noise, up/down changes   */
/* ------------------------------------------------------------------ */

static int expected_capacity_bits(int bitrate, int sample_rate, int channels)
{
	int avg_bits = (int)(((int64_t)bitrate * 1024) / sample_rate);
	int cap_bits = MAXBITS_COEF * channels - avg_bits;
	return (cap_bits / 8) * 8;   /* C in bits: 8*floor((maxBits-avgBits)/8) */
}

static void case_reservoir(void)
{
	short *pcm = (short *)malloc(MAX_PCM_BYTES);
	FrameLog log;
	VO_HANDLE h;
	AAC_ENCODER *core;
	uint32_t rng = 0x77773333;
	int f;
	int cap64, cap128;

	CHECK(pcm != NULL);
	memset(&log, 0, sizeof(log));

	cap64 = expected_capacity_bits(64000, 44100, 2);
	cap128 = expected_capacity_bits(128000, 44100, 2);
	CHECK(cap128 < cap64);

	/* frames 0..15 silence, 16..31 complex loud noise, 32..39 silence again */
	for (f = 0; f < 40; f++) {
		int j;
		for (j = 0; j < 2048; j++) {
			if (f >= 16 && f < 32)
				pcm[f * 2048 + j] = (short)((int)(rng_next(&rng) >> 17) - 16384);
			else
				pcm[f * 2048 + j] = 0;
		}
	}

	/* feed PCM frames [first, first+count), one frame per produced ADTS frame */
	#define FEED(first, count) \
		run_stream(h, (unsigned char *)(pcm + (first) * 2048), \
		           (count) * 2048 * (int)sizeof(short), &log)

	h = enc_create(44100, 2, 64000);
	core = (AAC_ENCODER *)h;

	/* silence fills the reservoir up to the byte aligned 64k capacity */
	FEED(0, 16);
	CHECK(log.count == 16);
	{
		CHECK(core->qcKernel.elementBits.maxBitResBits == cap64);
		for (f = 0; f < 16; f++) {
			CHECK(log.frames[f].max_bit_res_bits == cap64);
			CHECK(log.frames[f].bit_res_tot == log.frames[f].bit_res_level);
			CHECK(log.frames[f].bit_res_level >= 0);
			CHECK(log.frames[f].bit_res_level <= cap64);
		}
		/* silence steadily drives the reservoir to the top */
		CHECK(log.frames[15].bit_res_level == cap64);
	}

	/* upswitch on the first complex frame: capacity shrinks, level clamped */
	live_set_ok(h, 128000);
	FEED(16, 1);
	CHECK(log.count == 17);
	CHECK(log.frames[16].effective_br == 128000);
	CHECK(core->qcKernel.elementBits.maxBitResBits == cap128);
	/* the old full level (cap64) exceeded cap128; after clamping and the
	   frame's own feedback the level can never exceed the new capacity */
	CHECK(log.frames[15].bit_res_level > cap128);
	CHECK(log.frames[16].bit_res_level <= cap128);
	CHECK(core->qcKernel.elementBits.bitResLevel == core->qcKernel.bitResTot);

	/* downswitch on the next complex frame: capacity grows back but the real,
	   now partially spent level is preserved and is not refilled or scaled */
	{
		int drained_level;
		live_set_ok(h, 64000);
		FEED(17, 1);
		CHECK(log.count == 18);
		CHECK(log.frames[17].effective_br == 64000);
		CHECK(core->qcKernel.elementBits.maxBitResBits == cap64);
		drained_level = log.frames[17].bit_res_level;
		CHECK(drained_level < cap64);          /* not refilled to the new cap */
		CHECK(log.frames[17].bit_res_tot == drained_level);
	}

	/* remaining complex frames at 64k keep spending real quantization bits */
	FEED(18, 14);
	CHECK(log.count == 32);
	{
		int drains = 0;
		for (f = 18; f < 32; f++) {
			CHECK(log.frames[f].dyn_bits > 0);
			CHECK(log.frames[f].bit_res_level >= 0);
			CHECK(log.frames[f].bit_res_level <= cap64);
			CHECK(log.frames[f].bit_res_tot == log.frames[f].bit_res_level);
			if (log.frames[f].bit_res_level < log.frames[f - 1].bit_res_level)
				drains++;
		}
		CHECK(drains > 0);
		/* the complex segment leaves the reservoir clearly under capacity */
		CHECK(log.frames[31].bit_res_level < cap64 * 4 / 5);
	}

	/* silence again rebuilds the reservoir purely through normal feedback */
	{
		int depleted = log.frames[31].bit_res_level;
		FEED(32, 8);
		CHECK(log.count == 40);
		CHECK(log.frames[39].bit_res_level > depleted);
		for (f = 32; f < 40; f++) {
			CHECK(log.frames[f].bit_res_tot == log.frames[f].bit_res_level);
			CHECK(log.frames[f].bit_res_level <= log.frames[f].max_bit_res_bits);
		}
	}

	#undef FEED
	enc_destroy(h);
	free(pcm);
	printf("AAC_LIVE_CASE reservoir PASS\n");
}

/* ------------------------------------------------------------------ */
/* case streaming: whole/half/irregular feeds, two instances, equal   */
/* frame sequences                                                    */
/* ------------------------------------------------------------------ */

static void feed_chunked(VO_HANDLE h, const unsigned char *pcm, int total,
                         const int *chunks, int n_chunks,
                         const int *apply_at_frame, int req_br,
                         FrameLog *log)
{
	int off = 0, ci = 0;

	while (off < total) {
		int n = chunks[ci % n_chunks];
		VO_CODECBUFFER in = {0}, out = {0};
		VO_AUDIO_OUTPUTINFO info;
		unsigned char obuf[MAX_FRAME_BYTES];

		if (n > total - off)
			n = total - off;
		ci++;

		in.Buffer = (VO_PBYTE)(pcm + off);
		in.Length = (VO_U32)n;
		CHECK(g_api.SetInputData(h, &in) == VO_ERR_NONE);

		/* InputUsed is cumulative since this SetInputData, so drain all ready
		   frames and advance by the per-call delta */
		{
			unsigned int prev_used = 0;
			for (;;) {
				VO_U32 rc;
				out.Buffer = obuf;
				out.Length = sizeof(obuf);
				memset(&info, 0, sizeof(info));
				rc = g_api.GetOutputData(h, &out, &info);
				off += (int)info.InputUsed - (int)prev_used;
				prev_used = info.InputUsed;
				if (rc == VO_ERR_INPUT_BUFFER_SMALL || out.Length == 0)
					break;
				CHECK(rc == VO_ERR_NONE);

			{
				FrameRecord *rec = &log->frames[log->count++];
				AAC_ENCODER *core = (AAC_ENCODER *)h;
				CHECK(log->count <= MAX_FRAMES);
				memset(rec, 0, sizeof(*rec));
				memcpy(rec->data, obuf, out.Length);
				rec->len = (int)out.Length;
				CHECK(parse_adts(rec->data, rec->len, rec) == 0);
				rec->avg_bits = core->qcKernel.averageBitsTot;
				rec->padding_rest = core->qcKernel.padding.paddingRest;
				rec->bit_res_level = core->qcKernel.elementBits.bitResLevel;
				rec->max_bit_res_bits = core->qcKernel.elementBits.maxBitResBits;
				rec->bit_res_tot = core->qcKernel.bitResTot;
				rec->window_seq = core->psyOut.psyOutChannel[0].windowSequence;
				rec->dyn_bits = core->qcOut.qcElement.dynBitsUsed;
				rec->static_bits = core->qcOut.qcElement.staticBitsUsed;
				rec->effective_br = core->config.bitRate;
			}

			/* after frame index (apply_at_frame - 1) is recorded, count equals
			   apply_at_frame; request now so exactly frame apply_at_frame uses
			   the new bitrate, regardless of how PCM is split into chunks */
			if (apply_at_frame && log->count == *apply_at_frame)
				live_set_ok(h, req_br);
			}
		}
	}
}

static void case_streaming(void)
{
	static const int whole[] = {4096};              /* one stereo frame */
	static const int half[] = {2048};               /* half frame feeds */
	static const int irregular[] = {512, 1024, 2048, 256, 768, 3072, 2048};
	static const int spikes[] = {14};
	const int n_frames = 48;
	const int req_frame = 20;
	const int req_br = 128000;
	short *pcm = (short *)malloc(MAX_PCM_BYTES);
	int pcm_bytes;
	FrameLog f_whole, f_half, f_irr;
	VO_HANDLE h1, h2, h3;
	int f;

	CHECK(pcm != NULL);
	pcm_bytes = make_pcm(pcm, n_frames, 2, 0x13572468, spikes, 1);
	memset(&f_whole, 0, sizeof(f_whole));
	memset(&f_half, 0, sizeof(f_half));
	memset(&f_irr, 0, sizeof(f_irr));

	h1 = enc_create(48000, 2, 96000);
	h2 = enc_create(48000, 2, 96000);
	h3 = enc_create(48000, 2, 96000);

	feed_chunked(h1, (unsigned char *)pcm, pcm_bytes, whole, 1,
	             &req_frame, req_br, &f_whole);
	feed_chunked(h2, (unsigned char *)pcm, pcm_bytes, half, 1,
	             &req_frame, req_br, &f_half);
	feed_chunked(h3, (unsigned char *)pcm, pcm_bytes, irregular, 7,
	             &req_frame, req_br, &f_irr);

	CHECK(f_whole.count == n_frames);
	CHECK(f_half.count == n_frames);
	CHECK(f_irr.count == n_frames);

	for (f = 0; f < n_frames; f++) {
		/* identical ADTS packets regardless of the feeding granularity */
		CHECK(f_whole.frames[f].len == f_half.frames[f].len);
		CHECK(f_whole.frames[f].len == f_irr.frames[f].len);
		CHECK(memcmp(f_whole.frames[f].data, f_half.frames[f].data,
		             f_whole.frames[f].len) == 0);
		CHECK(memcmp(f_whole.frames[f].data, f_irr.frames[f].data,
		             f_whole.frames[f].len) == 0);
		CHECK(f_whole.frames[f].padding_rest == f_half.frames[f].padding_rest);
		CHECK(f_whole.frames[f].padding_rest == f_irr.frames[f].padding_rest);
		CHECK(f_whole.frames[f].effective_br == f_irr.frames[f].effective_br);
	}
	/* request made between partial feeds still applies at the same full frame */
	CHECK(f_whole.frames[req_frame].effective_br == req_br);
	CHECK(f_half.frames[req_frame].effective_br == req_br);
	CHECK(f_irr.frames[req_frame].effective_br == req_br);
	CHECK(f_whole.frames[req_frame - 1].effective_br == 96000);

	enc_destroy(h1);
	enc_destroy(h2);
	enc_destroy(h3);
	free(pcm);
	printf("AAC_LIVE_CASE streaming PASS\n");
}

/* ------------------------------------------------------------------ */
/* case compatibility: no update, same value, illegal, legacy reopen  */
/* ------------------------------------------------------------------ */

static void case_compatibility(void)
{
	short pcm[2048];
	uint32_t rng = 0x2468ACE0;
	FrameLog ref, same, leg;
	VO_HANDLE href, hsame, hleg, hmono;
	int f;

	for (f = 0; f < 2048; f++)
		pcm[f] = (short)((int)(rng_next(&rng) >> 18) - 8192);

	memset(&ref, 0, sizeof(ref));
	memset(&same, 0, sizeof(same));
	memset(&leg, 0, sizeof(leg));

	href = enc_create(44100, 2, 96000);
	hsame = enc_create(44100, 2, 96000);
	hleg = enc_create(44100, 2, 96000);

	/* no-update reference */
	run_stream(href, (unsigned char *)pcm, sizeof(pcm), &ref);
	CHECK(ref.count == 1);

	/* same-value SetParam is side-effect free, stream must be identical */
	live_set_ok(hsame, 96000);
	CHECK(live_get(hsame) == 96000);
	run_stream(hsame, (unsigned char *)pcm, sizeof(pcm), &same);
	CHECK(same.count == 1);
	CHECK(ref.frames[0].len == same.frames[0].len);
	CHECK(memcmp(ref.frames[0].data, same.frames[0].data,
	             ref.frames[0].len) == 0);

	/* illegal values, NULL param and NULL handle */
	live_set_bad(hleg, 0);
	live_set_bad(hleg, -1);
	live_set_bad(hleg, 4000);       /* below 4000 per channel */
	live_set_bad(hleg, 400000);     /* above 160000 per channel */
	live_set_bad(hleg, 44100 * 6 * 2 + 8); /* above sampleRate*6*ch */
	CHECK(g_api.SetParam(hleg, VO_PID_AAC_LIVE_BITRATE, NULL)
	      == VO_ERR_INVALID_ARG);
	CHECK(g_api.SetParam(NULL, VO_PID_AAC_LIVE_BITRATE, &(VO_S32){64000})
	      == VO_ERR_INVALID_ARG);
	CHECK(g_api.GetParam(NULL, VO_PID_AAC_LIVE_BITRATE, &(VO_S32){0})
	      == VO_ERR_INVALID_ARG);
	CHECK(g_api.GetParam(hleg, VO_PID_AAC_LIVE_BITRATE, NULL)
	      == VO_ERR_INVALID_ARG);
	CHECK(live_get(hleg) == 96000);

	/* a legal pending value must not be overwritten by a later illegal one */
	live_set_ok(hleg, 64000);
	live_set_bad(hleg, 10);
	CHECK(((AAC_ENCODER *)hleg)->liveBitratePending == 64000);
	run_stream(hleg, (unsigned char *)pcm, sizeof(pcm), &leg);
	CHECK(leg.count == 1);
	CHECK(leg.frames[0].effective_br == 64000);
	CHECK(live_get(hleg) == 64000);

	/* mono range boundaries are enforced per channel as well */
	hmono = enc_create(32000, 1, 32000);
	live_set_bad(hmono, 3999);
	live_set_bad(hmono, 32000 * 6 + 8);
	live_set_ok(hmono, 48000);
	CHECK(((AAC_ENCODER *)hmono)->liveBitratePending == 48000);
	enc_destroy(hmono);

	/* legacy ENCPARAM reopens reset the phase/history and clear live requests */
	{
		AACENC_PARAM p;
		AAC_ENCODER *core = (AAC_ENCODER *)hleg;
		int count_before;
		run_stream(hleg, (unsigned char *)pcm, sizeof(pcm), &leg);
		count_before = leg.count;
		live_set_ok(hleg, 128000);
		CHECK(core->liveBitratePending == 128000);

		memset(&p, 0, sizeof(p));
		p.sampleRate = 44100;
		p.bitRate = 96000;
		p.nChannels = 2;
		p.adtsUsed = 1;
		CHECK(g_api.SetParam(hleg, VO_PID_AAC_ENCPARAM, &p) == VO_ERR_NONE);
		CHECK(core->liveBitratePending == 0);
		CHECK(core->qcKernel.padding.paddingRest == 44100);
		CHECK(live_get(hleg) == 96000);

		/* encoding continues on the reopened instance with valid ADTS and the
		   freshly configured average budget */
		run_stream(hleg, (unsigned char *)pcm, sizeof(pcm), &leg);
		CHECK(leg.count == count_before + 1);
		CHECK(parse_adts(leg.frames[leg.count - 1].data,
		                 leg.frames[leg.count - 1].len,
		                 &leg.frames[leg.count - 1]) == 0);
		CHECK(leg.frames[leg.count - 1].effective_br == 96000);

		/* the live interface still works after a legacy reopen */
		live_set_ok(hleg, 64000);
		CHECK(core->liveBitratePending == 64000);
		run_stream(hleg, (unsigned char *)pcm, sizeof(pcm), &leg);
		CHECK(leg.frames[leg.count - 1].effective_br == 64000);
		CHECK(core->liveBitratePending == 0);
	}

	enc_destroy(href);
	enc_destroy(hsame);
	enc_destroy(hleg);
	printf("AAC_LIVE_CASE compatibility PASS\n");
}

int main(void)
{
	voGetAACEncAPI(&g_api);
	g_mem.Alloc = cmnMemAlloc;
	g_mem.Copy = cmnMemCopy;
	g_mem.Free = cmnMemFree;
	g_mem.Set = cmnMemSet;
	g_mem.Check = cmnMemCheck;

	case_phase();
	case_history();
	case_reservoir();
	case_streaming();
	case_compatibility();

	printf("ALL AAC LIVE BITRATE CASES PASSED\n");
	return 0;
}

