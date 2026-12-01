/*
 * tests/bandlimited.c
 *
 * Exercises the band-limited playback path against an independent reference
 * (tests/bl_reference.h) that integrates the piecewise linear signal directly.
 * Real MOD images are loaded and driven through hxcmod_fillbuffer().
 *
 *   Events        - per voice timeline reconstruction (start, slope only,
 *                   short loop wrap, pitch change, volume, retrigger, EFx).
 *   History       - frozen history: a piece keeps its value/slope, the 32
 *                   frame tail survives sample flips, retriggers and cuts.
 *   Compatibility - enable/refuse rules, unload/load clearing, native PCM
 *                   preserved when disabled, chunked equivalence.
 */
#include "hxcmod.h"
#include "hxcmod_bandlimited.h"
#include "tests/bl_reference.h"
#include "task_support/check.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MOD_BYTES (1084 + 1024 + 64)

static blr_kernel g_kernel;

unsigned char * g_sample_base = NULL;

/* ------------------------------------------------------------------ */
/* MOD builder                                                        */
/* ------------------------------------------------------------------ */

typedef struct {
	unsigned char * bytes;
	unsigned char * sdata;
} modbuild;

static void mb_be16(unsigned char * p, unsigned v)
{
	p[0] = (unsigned char)((v >> 8) & 255);
	p[1] = (unsigned char)(v & 255);
}

static void mb_note(modbuild * m, int row, int ch, int period, int sample,
                    int effect, int value)
{
	unsigned char * p = m->bytes + 1084 + (row * 4 + ch) * 4;
	p[0] = (unsigned char)((sample & 0xf0) | ((period >> 8) & 15));
	p[1] = (unsigned char)(period & 255);
	p[2] = (unsigned char)(((sample & 15) << 4) | effect);
	p[3] = (unsigned char)value;
}

/*
 * Four channel MOD with a single custom sample.  "words" is the sample
 * length (2-byte units); bytes copied into the file at 2108.
 */
static void mb_begin(modbuild * m, unsigned char * bytes, int words,
                     int reppnt, int replen)
{
	m->bytes = bytes;
	memset(bytes, 0, MOD_BYTES);
	memcpy(bytes, "bandlimited fixture", 20);
	mb_be16(bytes + 42, (unsigned)words);
	bytes[45] = 64;
	mb_be16(bytes + 46, (unsigned)reppnt);
	mb_be16(bytes + 48, (unsigned)replen);
	bytes[950] = 1;
	memcpy(bytes + 1080, "M.K.", 4);
	m->sdata = bytes + 2108;
}

static void mb_fill(modbuild * m, const signed char * values, int count)
{
	int bytes = count;
	int i;
	for (i = 0; i < bytes; i++)
		m->sdata[i] = (unsigned char)values[i];
}

/* ------------------------------------------------------------------ */
/* Timeline capture through the diagnostic probe.                     */
/* ------------------------------------------------------------------ */

#define TRACK_MAX 8192
typedef struct {
	long long frame;
	int channel, period, volume;
	long long sampinc, samppos, length, reppnt, replen;
	int update_nxt;
	long long nxt_length, nxt_reppnt, nxt_replen;
	int active;
} track_ev;

static track_ev g_track[TRACK_MAX];
static int g_track_count;

static void track_probe(modcontext * modctx, long long frame, int chan,
                        const channel * cptr)
{
	track_ev * e;
	(void)modctx;
	if (g_track_count >= TRACK_MAX)
		return;
	e = &g_track[g_track_count++];
	e->frame = frame; e->channel = chan;
	e->period = cptr->period; e->volume = cptr->volume;
	e->sampinc = (long long)cptr->sampinc;
	e->samppos = (long long)cptr->samppos;
	e->length = (long long)cptr->length;
	e->reppnt = (long long)cptr->reppnt;
	e->replen = (long long)cptr->replen;
	e->update_nxt = cptr->update_nxt_repeat;
	e->nxt_length = (long long)cptr->nxt_length;
	e->nxt_reppnt = (long long)cptr->nxt_reppnt;
	e->nxt_replen = (long long)cptr->nxt_replen;
	e->active = cptr->period != 0;
}

/* ------------------------------------------------------------------ */
/* Reference simulation of one voice over a captured timeline.        */
/* ------------------------------------------------------------------ */

typedef struct {
	unsigned char * data;
	long long len, reppnt, replen;   /* 2-byte units */
	long long inc;
	int       volume;
	int       active;
	int       update_nxt;
	unsigned char * nxt_data;
	long long nxt_len, nxt_reppnt, nxt_replen;
	double    phase;                 /* 1024 units per byte           */
} ref_voice;

static int ref_has_loop(const ref_voice * v) { return v->replen >= 2; }
/* End of the current segment, in 1024-units-per-byte phase units. */
static long long ref_end(const ref_voice * v)
{
	return ref_has_loop(v) ? 2LL * (v->reppnt + v->replen) * 1024
	                       : 2LL * v->len * 1024;
}

static double ref_level(const ref_voice * v, int * right)
{
	long long k, last;
	double frac;
	int left;

	if (!v->data)
	{
		*right = 0;
		return 0.0;
	}
	k = (long long)floor(v->phase / 1024.0);
	frac = (v->phase - (double)k * 1024.0) / 1024.0;
	last = ref_end(v) / 1024 - 1;   /* last byte index */
	if (k < 0 || k > last)
	{
		*right = 0;
		return 0.0;
	}
	left = (int)(signed char)v->data[k];
	if (k < last)
		*right = (int)(signed char)v->data[k + 1];
	else if (v->update_nxt && v->nxt_data && v->nxt_replen >= 2)
		*right = (int)(signed char)v->nxt_data[2 * v->nxt_reppnt];
	else if (ref_has_loop(v))
		*right = (int)(signed char)v->data[2 * v->reppnt];
	else
		*right = 0;
	return (double)v->volume * ((1.0 - frac) * left + frac * *right);
}

static void ref_scatter(double * out, int fstart, int nframes,
                        double a, double b, double fa, double slope)
{
	int f, f0, f1;
	if (!(b > a))
		return;
	f0 = (int)floor(a) - 1;
	f1 = (int)ceil(b + 32.0) + 1;
	if (f0 < fstart)
		f0 = fstart;
	if (f1 > fstart + nframes - 1)
		f1 = fstart + nframes - 1;
	for (f = f0; f <= f1; f++)
	{
		out[f - fstart] += blr_piece(&g_kernel, a, b, fa, slope, (double)f + 1.0);
	}
}

static void ref_wrap(ref_voice * v, double * rem)
{
	while (v->phase >= (double)ref_end(v))
	{
		long long end = ref_end(v);
		double r = v->phase - (double)end;
		if (v->update_nxt && v->nxt_data && v->nxt_replen >= 2)
		{
			long long ns = 2LL * v->nxt_reppnt * 1024;
			long long span = 2LL * v->nxt_replen * 1024;
			*rem = v->phase - (double)end;
			v->data = v->nxt_data; v->len = v->nxt_len;
			v->reppnt = v->nxt_reppnt; v->replen = v->nxt_replen;
			v->update_nxt = 0;
			v->phase = (double)ns + fmod(r, (double)span);
		}
		else if (ref_has_loop(v))
		{
			long long ns = 2LL * v->reppnt * 1024;
			long long span = 2LL * v->replen * 1024;
			v->phase = (double)ns + fmod(v->phase - (double)ns, (double)span);
		}
		else
		{
			v->active = 0;
			v->phase = 0.0;
			return;
		}
	}
}

/*
 * Simulate one voice.  timeline[] gives the state at the start of each frame
 * (as captured by the probe, i.e. after the tracker update).  Pieces are
 * generated from frame 0 onward so their 32 frame tails are included in the
 * output window; the returned array covers out[fstart..fstart+nframes).
 */
static void ref_voice_run(const track_ev * timeline, int nt, long long f0,
                          int channel, int fstart, int nframes, double * out)
{
	ref_voice v;
	int i, cur;

	memset(&v, 0, sizeof(v));
	memset(out, 0, sizeof(double) * (size_t)nframes);

	cur = -1;
	for (i = 0; i < nt; i++)
	{
		const track_ev * e = &timeline[i];
		if (e->channel != channel)
			continue;
		if (e->frame < f0)
			continue;
		cur = i;
		break;
	}
	if (cur < 0)
		return;

	for (i = cur; i < nt; i++)
	{
		const track_ev * e = &timeline[i];
		long long frame;
		double t;

		if (e->channel != channel)
			continue;
		frame = e->frame;
		/* Frames before the window still contribute through their tails. */
		if (frame < 0 || frame >= fstart + nframes)
			continue;

		/* Load state from the timeline (volume/pitch/descriptor may have
		 * changed at this boundary). */
		v.volume = e->volume;
		v.inc = e->sampinc;
		v.active = e->active;
		v.data = e->length ? NULL : NULL;      /* marker, filled below */
		if (e->length)
		{
			/* data pointer comes from the MOD image, located by position */
			v.data = g_sample_base + 0;
		}
		v.len = e->length;
		v.reppnt = e->reppnt;
		v.replen = e->replen;
		v.update_nxt = e->update_nxt;
		v.nxt_data = e->nxt_length ? g_sample_base + 0 : NULL;
		v.nxt_len = e->nxt_length;
		v.nxt_reppnt = e->nxt_reppnt;
		v.nxt_replen = e->nxt_replen;
		v.phase = (double)e->samppos;

		t = (double)frame;
		{
			/* Split the interval at each source byte crossing. */
			double T = t + 1.0;
			while (v.active && t < T - 1e-12)
			{
				long long end = ref_end(&v);
				long long k = (long long)floor(v.phase / 1024.0);
				double next_x, dt, ty, gx, gy, frac;
				int left, right;

				if (v.phase >= (double)end)
				{
					double rem = 0;
					ref_wrap(&v, &rem);
					if (!v.active)
						break;
					continue;
				}
				left = (int)(signed char)v.data[k];
				right = 0;
				(void)ref_level(&v, &right);
				frac = (v.phase - (double)k * 1024.0) / 1024.0;
				next_x = (double)(k + 1) * 1024.0;
				if (next_x > (double)end)
					next_x = (double)end;

				gx = v.volume * (((1.0 - frac) * left) + (frac * right));
				gy = (double)v.volume * ((double)v.inc / 1024.0) * (right - left);

				if (v.inc <= 0)
					dt = T - t;
				else
					dt = (next_x - v.phase) / (double)v.inc;
				ty = t + dt;
				if (ty > T) ty = T;

				ref_scatter(out, fstart, nframes, t, ty, gx, gy);
				if (ty >= T - 1e-12)
				{
					t = T;
					break;
				}
				t = ty;
				v.phase = next_x;

				if (v.phase >= (double)ref_end(&v) - 1e-9)
				{
					if (v.update_nxt && v.nxt_data && v.nxt_replen >= 2)
					{
						v.data = v.nxt_data; v.len = v.nxt_len;
						v.reppnt = v.nxt_reppnt; v.replen = v.nxt_replen;
						v.update_nxt = 0;
						v.phase = (double)(2LL * v.reppnt * 1024);
					}
					else if (ref_has_loop(&v))
						v.phase = (double)(2LL * v.reppnt * 1024);
					else
						v.active = 0;
				}
			}
			if (v.active && t < T - 1e-12)
			{
				/* remaining fraction of the frame inside one source byte */
				long long k = (long long)floor(v.phase / 1024.0);
				int right = 0, left = (int)(signed char)v.data[k];
				double frac = (v.phase - (double)k * 1024.0) / 1024.0;
				double gx, gy;
				(void)ref_level(&v, &right);
				gx = v.volume * (((1.0 - frac) * left) + (frac * right));
				gy = (double)v.volume * ((double)v.inc / 1024.0) * (right - left);
				ref_scatter(out, fstart, nframes, t, T, gx, gy);
			}
		}
	}
}

/* Base pointer of the loaded sample bytes (set before each run). */

/* ------------------------------------------------------------------ */
/* Common run helper                                                  */
/* ------------------------------------------------------------------ */

static modcontext g_ctx;
static unsigned char g_mod[MOD_BYTES];
static msample g_pcm[2 * 6000];

static int run_bandlimited(modbuild * m, int frames)
{
	int ch;
	blr_prepare(&g_kernel);
	g_track_count = 0;
	hxcmod_init(&g_ctx);
	hxcmod_setcfg(&g_ctx, 44100, 0, 0);
	hxcmod_load(&g_ctx, m->bytes, MOD_BYTES);
	TASK_CHECK(g_ctx.number_of_channels == 4);
	TASK_CHECK(hxcmod_set_bandlimited(&g_ctx, 1) == 1);
	hxcmod_frame_probe = track_probe;
	hxcmod_fillbuffer(&g_ctx, g_pcm, (mssize)frames, NULL);
	hxcmod_frame_probe = NULL;
	g_sample_base = m->sdata;
	(void)ch;
	return 0;
}

/* Compare the production left/right lanes against the reference. */
static int compare_voice(int channel, long long f0, int nframes, int tol,
                         double * ref_out, const char * what)
{
	int side = (channel == 0 || channel == 3) ? 0 : 1;
	int n, bad = 0;
	for (n = 0; n < nframes; n++)
	{
		int got = g_pcm[2 * (f0 + n) + side];
		double want = ref_out[n];
		double d = fabs((double)got - want);
		if (d > (double)tol)
		{
			if (bad < 6)
				fprintf(stderr, "  [%s] ch%d frame %lld: got %d want %.4f\n",
				        what, channel, f0 + n, got, want);
			bad++;
		}
	}
	return bad;
}

/* ------------------------------------------------------------------ */
/* Shared sample sequences                                            */
/* ------------------------------------------------------------------ */

static const signed char seq_ramp[] = {
	-64,-62,-60,-58,-56,-54,-52,-50,-48,-46,-44,-42,-40,-38,-36,-34,
	-32,-30,-28,-26,-24,-22,-20,-18,-16,-14,-12,-10,-8,-6,-4,-2,
	 0,2,4,6,8,10,12,14,16,18,20,22,24,26,28,30,
	32,34,36,38,40,42,44,46,48,50,52,54,56,58,60,62
};

static const signed char seq_slope[] = {
	-60,-60,-60,-60,-60,-60,-60,-60,
	-30,-30,-30,-30,-30,-30,-30,-30,
	 0,0,0,0,0,0,0,0,
	 30,30,30,30,30,30,30,30,
	 60,60,60,60,60,60,60,60,
	 80,80,80,80,80,80,80,80,
	 90,90,90,90,90,90,90,90,
	 95,95,95,95,95,95,95,95
};

static const signed char seq_flip[] = {
	-40,40,-40,40,-40,40,-40,40,
	-40,40,-40,40,-40,40,-40,40,
	-40,40,-40,40,-40,40,-40,40,
	-40,40,-40,40,-40,40,-40,40,
	-40,40,-40,40,-40,40,-40,40,
	-40,40,-40,40,-40,40,-40,40,
	-40,40,-40,40,-40,40,-40,40,
	-40,40,-40,40,-40,40,-40,40
};

static const signed char seq_loop4[] = {
	-50, 10, 60, -20,    /* 2-byte loop: -50, 10 at words 0 and 60 at... */
	20, 70, -30, 40,
	-60, 50, -10, 80,
	30, -70, 55, -35,
	65, -45, 15, -80,
	25, 75, -55, 5,
	45, -25, 35, -5,
	85, -85, 0, 0
};

/* ------------------------------------------------------------------ */
/* Events group                                                       */
/* ------------------------------------------------------------------ */

static int case_events_start_and_ramp(void)
{
	modbuild m;
	mb_begin(&m, g_mod, 32, 0, 0);
	mb_fill(&m, seq_ramp, 64);
	mb_note(&m, 0, 0, 428, 1, 0, 0);

	run_bandlimited(&m, 120);

	{
		double ref[120];
		ref_voice_run(g_track, g_track_count, 0, 0, 0, 120, ref);
		TASK_CHECK(compare_voice(0, 0, 120, 2, ref, "start/ramp") == 0);
	}
	return 0;
}

static int case_events_slope_only(void)
{
	modbuild m;
	mb_begin(&m, g_mod, 32, 0, 0);
	mb_fill(&m, seq_slope, 64);
	mb_note(&m, 0, 0, 428, 1, 0, 0);

	run_bandlimited(&m, 400);

	{
		double ref[400];
		ref_voice_run(g_track, g_track_count, 0, 0, 0, 400, ref);
		TASK_CHECK(compare_voice(0, 0, 400, 2, ref, "slope") == 0);
	}
	return 0;
}

static int case_events_short_loop(void)
{
	modbuild m;
	mb_begin(&m, g_mod, 6, 0, 3);   /* loop words 0..2, len 6 words */
	mb_fill(&m, seq_loop4, 12);
	mb_note(&m, 0, 0, 428, 1, 0, 0);

	run_bandlimited(&m, 300);

	{
		double ref[300];
		ref_voice_run(g_track, g_track_count, 0, 0, 0, 300, ref);
		TASK_CHECK(compare_voice(0, 0, 300, 2, ref, "short loop") == 0);
	}
	return 0;
}

static int case_events_high_pitch_short_loop(void)
{
	modbuild m;
	/* 2-word loop, very high note: several bytes per output frame. */
	mb_begin(&m, g_mod, 4, 1, 2);
	{
		signed char vals[8] = {-70, 90, -20, 110, 40, -95, 65, -50};
		mb_fill(&m, vals, 8);
	}
	mb_note(&m, 0, 0, 113, 1, 0, 0);

	run_bandlimited(&m, 600);

	{
		double ref[600];
		ref_voice_run(g_track, g_track_count, 0, 0, 0, 600, ref);
		TASK_CHECK(compare_voice(0, 0, 600, 2, ref, "high pitch loop") == 0);
	}

	/* An extreme cell period walks several loop turns per frame. */
	{
		modbuild e;
		unsigned char eb[MOD_BYTES];
		signed char vals[8] = {70, -90, 20, -110, -40, 95, -65, 50};
		mb_begin(&e, eb, 4, 1, 2);
		mb_fill(&e, vals, 8);
		mb_note(&e, 0, 0, 1, 1, 0, 0);   /* sampinc huge */

		run_bandlimited(&e, 200);
		{
			double ref[200];
			ref_voice_run(g_track, g_track_count, 0, 0, 0, 200, ref);
			TASK_CHECK(compare_voice(0, 0, 200, 2, ref, "extreme pitch loop") == 0);
		}
	}
	return 0;
}

static int case_events_pitch_change(void)
{
	modbuild m;
	mb_begin(&m, g_mod, 32, 0, 0);
	mb_fill(&m, seq_ramp, 64);
	mb_note(&m, 0, 0, 428, 1, 0, 0);
	mb_note(&m, 8, 0, 0, 0, 0x1, 0x08);  /* portamento up over the row */
	mb_note(&m, 16, 0, 285, 1, 0, 0);    /* new pitch */

	run_bandlimited(&m, 1200);

	{
		double ref[1200];
		ref_voice_run(g_track, g_track_count, 0, 0, 0, 1200, ref);
		TASK_CHECK(compare_voice(0, 0, 1200, 2, ref, "pitch") == 0);
	}
	return 0;
}

static int case_events_volume_retrigger_efx(void)
{
	modbuild m;
	mb_begin(&m, g_mod, 32, 0, 0);
	mb_fill(&m, seq_flip, 64);
	mb_note(&m, 0, 0, 428, 1, 0, 0);
	mb_note(&m, 4, 0, 0, 0, 0xA, 0x02);   /* volume slide down          */
	mb_note(&m, 8, 0, 0, 0, 0xE, 0xC3);   /* note cut at tick 3         */
	mb_note(&m, 12, 0, 428, 1, 0xE, 0x93);/* retrigger every 3 ticks    */
	mb_note(&m, 20, 0, 0, 1, 0x9, 0x02);  /* set offset 2 words         */

	run_bandlimited(&m, 700);

	{
		double ref[700];
		ref_voice_run(g_track, g_track_count, 0, 0, 0, 700, ref);
		TASK_CHECK(compare_voice(0, 0, 700, 2, ref, "vol/retrig/efx") == 0);
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* History group                                                      */
/* ------------------------------------------------------------------ */

/* ------------------------------------------------------------------ */
/* Shared buffer writes driven from the probe (EFx-style).            */
/* ------------------------------------------------------------------ */

static int   g_write_frame = -1;     /* when to apply the write        */
static int   g_write_byte = -1;      /* which sample byte              */
static int   g_write_value;
static unsigned char * g_write_base; /* loaded sample bytes            */
static int   g_write_done;

static void shared_write_probe(modcontext * modctx, long long frame, int chan,
                               const channel * cptr)
{
	(void)modctx;
	if (g_write_done || frame != g_write_frame || chan != 0 || g_write_byte < 0)
		return;
	(void)cptr;
	g_write_base[g_write_byte] = (unsigned char)g_write_value;
	g_write_done = 1;
}

static unsigned char g_saved_sample[128];

/*
 * Two channels interpolate the same sample.  At a chosen frame the sample
 * byte under interpolation is rewritten.  Frames produced before that write
 * must be completely unaffected (history frozen), frames after it must see
 * the new value, and the second voice must observe the very same change.
 */
static int case_history_shared_write(void)
{
	modbuild m;
	int n, before = 40;
	int byte_hold = 4;
	msample clean[2 * 200];
	msample written[2 * 200];
	modcontext a, b;
	unsigned char ma[MOD_BYTES], mb[MOD_BYTES];
	int diff_after = 0, diff_before = 0;

	/*
	 * A flat sample, slow enough that one byte spans several frames:
	 * sampinc = 82304/856 ~ 96 -> 10.6 frames per byte.
	 */
	mb_begin(&m, ma, 16, 0, 0);
	{
		signed char vals[32];
		int i;
		for (i = 0; i < 32; i++)
			vals[i] = 50;          /* flat */
		mb_fill(&m, vals, 32);
	}
	mb_note(&m, 0, 0, 856, 1, 0, 0);
	mb_note(&m, 0, 1, 856, 1, 0, 0);

	memcpy(g_saved_sample, m.sdata, 32);
	memcpy(mb, ma, MOD_BYTES);

	/* Clean run (no write). */
	hxcmod_init(&a);
	hxcmod_setcfg(&a, 44100, 0, 0);
	hxcmod_load(&a, ma, MOD_BYTES);
	TASK_CHECK(hxcmod_set_bandlimited(&a, 1) == 1);
	g_write_frame = -1; g_write_byte = -1; g_write_done = 1;
	hxcmod_frame_probe = NULL;
	hxcmod_fillbuffer(&a, clean, 200, NULL);

	/* Written run. */
	hxcmod_init(&b);
	hxcmod_setcfg(&b, 44100, 0, 0);
	hxcmod_load(&b, mb, MOD_BYTES);
	TASK_CHECK(hxcmod_set_bandlimited(&b, 1) == 1);
	g_write_frame = before;
	g_write_byte = byte_hold;
	g_write_value = -50;
	g_write_done = 0;
	g_write_base = mb + 2108;
	hxcmod_frame_probe = shared_write_probe;
	hxcmod_fillbuffer(&b, written, 200, NULL);
	hxcmod_frame_probe = NULL;

	/* The write must have happened. */
	TASK_CHECK(g_write_done == 1);
	TASK_CHECK((signed char)g_write_base[byte_hold] == -50);

	/* Before the write frame the two runs are identical. */
	for (n = 0; n < before; n++)
	{
		if (clean[2 * n] != written[2 * n] || clean[2 * n + 1] != written[2 * n + 1])
			diff_before++;
	}
	TASK_CHECK(diff_before == 0);

	/* Just after the write, the frozen tail settles to the new value. */
	for (n = before; n < before + 50 && n < 200; n++)
	{
		if (clean[2 * n] != written[2 * n])
			diff_after++;
	}
	TASK_CHECK(diff_after > 0);

	/* Both voices (left/right) must react to the same shared byte. */
	{
		int both = 0;
		for (n = before; n < before + 50 && n < 200; n++)
			if (clean[2 * n] != written[2 * n] &&
			    clean[2 * n + 1] != written[2 * n + 1])
				both++;
		TASK_CHECK(both > 0);
	}

	hxcmod_unload(&a);
	hxcmod_unload(&b);
	return 0;
}

/* Tail survives a cut then re-attack: history keeps its own value. */
static int case_history_cut_tail(void)
{
	modbuild m;
	mb_begin(&m, g_mod, 32, 0, 0);
	mb_fill(&m, seq_flip, 64);
	mb_note(&m, 0, 0, 428, 1, 0, 0);
	mb_note(&m, 1, 0, 0, 0, 0xE, 0xC1);  /* cut after one tick         */
	mb_note(&m, 2, 0, 428, 1, 0, 0);     /* immediate re-attack        */

	run_bandlimited(&m, 400);

	{
		double ref[400];
		ref_voice_run(g_track, g_track_count, 0, 0, 0, 400, ref);
		TASK_CHECK(compare_voice(0, 0, 400, 2, ref, "cut tail") == 0);
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* Compatibility group                                                */
/* ------------------------------------------------------------------ */

static int case_compat_silent_fill_allows_enable(void)
{
	modcontext c;
	unsigned char mod[MOD_BYTES];
	modbuild m;
	msample p[2 * 64];

	/* A loaded 4 channel MOD with no notes: silent output. */
	mb_begin(&m, mod, 32, 0, 0);
	mb_fill(&m, seq_ramp, 64);

	hxcmod_init(&c);
	hxcmod_setcfg(&c, 44100, 0, 0);
	hxcmod_load(&c, mod, MOD_BYTES);
	TASK_CHECK(c.bandlimited == 0);

	/* Native, fully silent output must not seal the mode. */
	hxcmod_fillbuffer(&c, p, 64, NULL);
	{
		int i, silent = 1;
		for (i = 0; i < 128; i++)
			if (p[i] != 0)
				silent = 0;
		TASK_CHECK(silent == 1);
	}
	TASK_CHECK(hxcmod_set_bandlimited(&c, 1) == 1);
	hxcmod_unload(&c);
	return 0;
}

static int case_compat_refusals(void)
{
	modcontext c;
	unsigned char mod[MOD_BYTES];
	modbuild m;
	int r;

	/* Not loaded yet. */
	hxcmod_init(&c);
	TASK_CHECK(hxcmod_set_bandlimited(&c, 1) == 0);
	TASK_CHECK(c.bandlimited == 0);

	/* Native path still returns its original PCM. */
	mb_begin(&m, mod, 32, 0, 0);
	mb_fill(&m, seq_ramp, 64);
	mb_note(&m, 0, 0, 428, 1, 0, 0);
	{
		modcontext a, b;
		msample pa[2 * 100], pb[2 * 100];
		unsigned char ma[MOD_BYTES], mbuf[MOD_BYTES];
		memcpy(ma, m.bytes, MOD_BYTES);
		memcpy(mbuf, m.bytes, MOD_BYTES);
		hxcmod_init(&a); hxcmod_init(&b);
		hxcmod_setcfg(&a, 44100, 0, 0); hxcmod_setcfg(&b, 44100, 0, 0);
		hxcmod_load(&a, ma, MOD_BYTES); hxcmod_load(&b, mbuf, MOD_BYTES);
		/* b refuses: bandlimited + filter 1 */
		hxcmod_setcfg(&b, 44100, 0, 1);
		TASK_CHECK(hxcmod_set_bandlimited(&b, 1) == 0);
		hxcmod_fillbuffer(&a, pa, 100, NULL);
		hxcmod_fillbuffer(&b, pb, 100, NULL);
		TASK_CHECK(memcmp(pa, pb, sizeof pa) != 0); /* native path differs */
		hxcmod_unload(&a); hxcmod_unload(&b);
	}

	/* Wrong sample rate. */
	hxcmod_init(&c);
	hxcmod_setcfg(&c, 48000, 0, 0);
	hxcmod_load(&c, mod, MOD_BYTES);
	TASK_CHECK(hxcmod_set_bandlimited(&c, 1) == 0);
	TASK_CHECK(c.bandlimited == 0);
	hxcmod_unload(&c);

	/* Wrong separation. */
	hxcmod_init(&c);
	hxcmod_setcfg(&c, 44100, 1, 0);
	hxcmod_load(&c, mod, MOD_BYTES);
	TASK_CHECK(hxcmod_set_bandlimited(&c, 1) == 0);
	TASK_CHECK(c.bandlimited == 0);
	hxcmod_unload(&c);

	/* Filter on. */
	hxcmod_init(&c);
	hxcmod_setcfg(&c, 44100, 0, 1);
	hxcmod_load(&c, mod, MOD_BYTES);
	r = hxcmod_set_bandlimited(&c, 1);
	TASK_CHECK(r == 0);
	TASK_CHECK(c.bandlimited == 0);

	/* Refused call leaves the context playable on the native path. */
	{
		msample p[2 * 64];
		hxcmod_fillbuffer(&c, p, 64, NULL);
		TASK_CHECK(p[0] != 0);
	}
	hxcmod_unload(&c);

	/* Out of range enable value. */
	hxcmod_init(&c);
	hxcmod_setcfg(&c, 44100, 0, 0);
	hxcmod_load(&c, mod, MOD_BYTES);
	TASK_CHECK(hxcmod_set_bandlimited(&c, 2) == 0);
	TASK_CHECK(hxcmod_set_bandlimited(&c, -1) == 0);
	TASK_CHECK(c.bandlimited == 0);
	hxcmod_unload(&c);

	return 0;
}

static int case_compat_lifecycle(void)
{
	modcontext c;
	unsigned char mod[MOD_BYTES];
	modbuild m;
	msample p[2 * 64];

	mb_begin(&m, mod, 32, 0, 0);
	mb_fill(&m, seq_ramp, 64);
	mb_note(&m, 0, 0, 428, 1, 0, 0);

	hxcmod_init(&c);
	hxcmod_setcfg(&c, 44100, 0, 0);
	hxcmod_load(&c, mod, MOD_BYTES);
	TASK_CHECK(hxcmod_set_bandlimited(&c, 1) == 1);
	TASK_CHECK(hxcmod_set_bandlimited(&c, 1) == 1); /* idempotent */
	hxcmod_fillbuffer(&c, p, 64, NULL);

	/* Disable after output is refused and leaves the state live. */
	{
		msample q[2 * 64];
		int d = hxcmod_set_bandlimited(&c, 0);
		(void)d;
		TASK_CHECK(d == 0);
		hxcmod_fillbuffer(&c, q, 64, NULL);
	}

	/* Unload clears the mode and the history. */
	hxcmod_unload(&c);
	TASK_CHECK(c.bandlimited == 0);
	TASK_CHECK(hxcmod_set_bandlimited(&c, 1) == 0); /* not loaded */

	/* Reload clears everything and allows a fresh enable. */
	mb_begin(&m, mod, 32, 0, 0);
	mb_fill(&m, seq_ramp, 64);
	mb_note(&m, 0, 0, 428, 1, 0, 0);
	hxcmod_init(&c);
	hxcmod_setcfg(&c, 44100, 0, 0);
	hxcmod_load(&c, mod, MOD_BYTES);
	TASK_CHECK(hxcmod_set_bandlimited(&c, 1) == 1);

	/* Empty output pointer / zero frames do not advance history. */
	{
		modcontext d;
		unsigned char md[MOD_BYTES];
		msample a[2 * 64], b[2 * 64];
		memcpy(md, m.bytes, MOD_BYTES);
		hxcmod_init(&d);
		hxcmod_setcfg(&d, 44100, 0, 0);
		hxcmod_load(&d, md, MOD_BYTES);
		hxcmod_set_bandlimited(&d, 1);
		hxcmod_fillbuffer(&c, NULL, 64, NULL);   /* null pointer   */
		hxcmod_fillbuffer(&c, a, 0, NULL);       /* zero frames    */
		hxcmod_fillbuffer(&c, a, 64, NULL);
		hxcmod_fillbuffer(&d, b, 64, NULL);
		TASK_CHECK(memcmp(a, b, sizeof a) == 0);
		hxcmod_unload(&d);
	}
	hxcmod_unload(&c);
	return 0;
}

static int case_compat_chunked(void)
{
	static const int patterns[] = {7, 31, 1};
	unsigned char ma[MOD_BYTES];
	modbuild m;
	msample ref[2 * 8192];
	int p;
	const int frames = 8192;

	mb_begin(&m, ma, 32, 0, 0);
	mb_fill(&m, seq_flip, 64);
	mb_note(&m, 0, 0, 428, 1, 0, 0);
	mb_note(&m, 0, 2, 0, 0, 0xF, 0x01);  /* speed 1 : rows advance fast */
	mb_note(&m, 0, 3, 0, 0, 0xF, 0xFA);  /* bpm 250                     */
	mb_note(&m, 4, 0, 0, 0, 0xA, 0x02);
	mb_note(&m, 8, 0, 0, 0, 0xE, 0xC3);
	mb_note(&m, 12, 0, 428, 1, 0xE, 0x93);
	mb_note(&m, 16, 0, 285, 1, 0, 0);
	mb_note(&m, 20, 1, 339, 1, 0, 0);
	mb_note(&m, 20, 0, 0, 0, 0xE, 0xF3);  /* invert loop on shared byte */
	mb_note(&m, 24, 0, 0, 0, 0xE, 0xD2);  /* note delay                 */
	mb_note(&m, 28, 0, 428, 1, 0x9, 0x03);/* set offset                 */
	mb_note(&m, 32, 0, 0, 0, 0x1, 0x04);  /* portamento up              */
	mb_note(&m, 36, 0, 339, 1, 0, 0);
	mb_note(&m, 40, 0, 0, 0, 0x4, 0x47);  /* vibrato                    */
	mb_note(&m, 48, 0, 285, 1, 0, 0);

	/* Whole-block reference. */
	{
		modcontext a;
		unsigned char buf[MOD_BYTES];
		memcpy(buf, ma, MOD_BYTES);
		hxcmod_init(&a);
		hxcmod_setcfg(&a, 44100, 0, 0);
		hxcmod_load(&a, buf, MOD_BYTES);
		TASK_CHECK(hxcmod_set_bandlimited(&a, 1) == 1);
		hxcmod_fillbuffer(&a, ref, (mssize)frames, NULL);
		hxcmod_unload(&a);
	}

	for (p = 0; p < 3; p++)
	{
		modcontext b;
		unsigned char buf[MOD_BYTES];
		msample got[2 * 8192];
		int step = patterns[p];
		int pos = 0;

		memcpy(buf, ma, MOD_BYTES);
		hxcmod_init(&b);
		hxcmod_setcfg(&b, 44100, 0, 0);
		hxcmod_load(&b, buf, MOD_BYTES);
		TASK_CHECK(hxcmod_set_bandlimited(&b, 1) == 1);

		while (pos < frames)
		{
			int n = step;
			if (n > frames - pos)
				n = frames - pos;
			hxcmod_fillbuffer(&b, got + 2 * pos, (mssize)n, NULL);
			pos += n;
		}
		TASK_CHECK(memcmp(ref, got, sizeof got) == 0);
		hxcmod_unload(&b);
	}
	return 0;
}

/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
	{"Events", "start_and_ramp",         case_events_start_and_ramp},
	{"Events", "slope_only",             case_events_slope_only},
	{"Events", "short_loop",             case_events_short_loop},
	{"Events", "high_pitch_short_loop",  case_events_high_pitch_short_loop},
	{"Events", "pitch_change",           case_events_pitch_change},
	{"Events", "volume_retrigger_efx",   case_events_volume_retrigger_efx},
	{"History", "shared_write",          case_history_shared_write},
	{"History", "cut_tail",              case_history_cut_tail},
	{"Compatibility", "refusals",        case_compat_refusals},
	{"Compatibility", "silent_enable",   case_compat_silent_fill_allows_enable},
	{"Compatibility", "lifecycle",       case_compat_lifecycle},
	{"Compatibility", "chunked",         case_compat_chunked},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
