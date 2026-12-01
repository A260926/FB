///////////////////////////////////////////////////////////////////////////////////
// File : hxcmod_bandlimited.c
// Contains: band-limited ("continuous piecewise linear") playback path for hxcmod.
//
// The normal mixer in hxcmod.c reads one signed 8 bit sample per output frame.
// This module rebuilds every voice as the continuous piecewise linear signal
// f(t) described by the tracker (samppos/sampinc in 1024 units per byte, sample
// length/loop fields in 2-byte units), and feeds it through a fixed causal
// kernel.  The kernel output at t = n+1 becomes output frame n.
//
// Representation used below: on every event the current linear piece of f is
// frozen (start value + slope) and its exact contribution to the kernel output
// is added to a small ring of pending output frames.  A piece [a,b] only
// reaches output times t in [a, b+32], so the ring has a fixed size and no
// piece history has to be kept.  Pieces are created:
//   - at every integer output boundary (tracker updates, volume/pitch/sample
//     changes, EFx writes),
//   - at every source byte boundary crossed inside an output frame, at its
//     exact fractional time,
//   - at loop wrap / nxt sample reload / end-of-sample, folded so that the
//     remaining advance continues inside the (re)loaded loop.
//
// Everything is C99 + libm.  No allocation happens in hxcmod_fillbuffer().
///////////////////////////////////////////////////////////////////////////////////

#include "hxcmod.h"
#include "hxcmod_bandlimited.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define BL_KERNEL_NODES   4096
#define BL_KERNEL_STEP    0.0078125    /* 1/128 */
#define BL_KERNEL_SPAN    32.0         /* S(u)=1 for u >= 32 */
#define BL_KERNEL_MASS    16.0         /* R(u)=u-16 for u >= 32 */

#define BL_PI 3.14159265358979323846264338327950288

#define BL_RING_SIZE      40           /* > 32 frames of pending tail */
#define BL_MAX_EVENTS     65536        /* safety bound per frame */

hxcmod_frame_probe_fn hxcmod_frame_probe = NULL;

#if defined(HXCMOD_MONO_OUTPUT) || defined(HXCMOD_8BITS_OUTPUT) \
 || defined(HXCMOD_UNSIGNED_OUTPUT) || defined(HXCMOD_BIGENDIAN_MACHINE)
#define BL_OUTPUT_SUPPORTED 0
#else
#define BL_OUTPUT_SUPPORTED 1
#endif

/* --------------------------------------------------------------------------- */
/* Fixed kernel tables: S (step response) and R = integral of S.               */
/* --------------------------------------------------------------------------- */

static int bl_tables_ready = 0;
static double bl_step_table[BL_KERNEL_NODES + 1];
static double bl_ramp_table[BL_KERNEL_NODES + 1];

static double bl_sinc(double x)
{
	if (x == 0.0)
		return 1.0;
	x *= BL_PI;
	return sin(x) / x;
}

static void bl_prepare_tables(void)
{
	int j;
	double u;
	double sum;
	double raw[BL_KERNEL_NODES + 1];

	if (bl_tables_ready)
		return;

	for (j = 0; j <= BL_KERNEL_NODES; j++)
	{
		u = (double)j * BL_KERNEL_STEP;
		raw[j] = bl_sinc(0.9 * (u - 16.0)) *
		         (1.0 - cos(2.0 * BL_PI * u / 32.0)) / 2.0;
	}

	/* Trapezoidal cumulative integral with step 1/128. */
	bl_step_table[0] = 0.0;
	for (j = 1; j <= BL_KERNEL_NODES; j++)
	{
		bl_step_table[j] = bl_step_table[j - 1] +
			0.5 * (raw[j - 1] + raw[j]) * BL_KERNEL_STEP;
	}

	sum = bl_step_table[BL_KERNEL_NODES];
	if (!(sum > 0.0))
		sum = 1.0;
	for (j = 0; j <= BL_KERNEL_NODES; j++)
		bl_step_table[j] /= sum;

	/* R = integral of the normalised S, same trapezoidal rule. */
	bl_ramp_table[0] = 0.0;
	for (j = 1; j <= BL_KERNEL_NODES; j++)
	{
		bl_ramp_table[j] = bl_ramp_table[j - 1] +
			0.5 * (bl_step_table[j - 1] + bl_step_table[j]) * BL_KERNEL_STEP;
	}

	bl_tables_ready = 1;
}

static double bl_step(double u)
{
	double pos, frac;
	int idx;

	if (u <= 0.0)
		return 0.0;
	if (u >= BL_KERNEL_SPAN)
		return 1.0;

	pos = u * 128.0;
	idx = (int)pos;
	if (idx >= BL_KERNEL_NODES)
		return 1.0;
	frac = pos - (double)idx;
	return bl_step_table[idx] + frac * (bl_step_table[idx + 1] - bl_step_table[idx]);
}

static double bl_ramp(double u)
{
	double pos, frac;
	int idx;

	if (u <= 0.0)
		return 0.0;
	if (u >= BL_KERNEL_SPAN)
		return u - BL_KERNEL_MASS;

	pos = u * 128.0;
	idx = (int)pos;
	if (idx >= BL_KERNEL_NODES)
		return u - BL_KERNEL_MASS;
	frac = pos - (double)idx;
	return bl_ramp_table[idx] + frac * (bl_ramp_table[idx + 1] - bl_ramp_table[idx]);
}

/* --------------------------------------------------------------------------- */
/* State: pending output ring.                                                */
/* --------------------------------------------------------------------------- */

typedef struct bl_state_s
{
	double    pending[2][BL_RING_SIZE];  /* side 0 = left, 1 = right */
	long long time;                      /* next output interval index      */
} bl_state;

static bl_state * bl_get(modcontext * modctx)
{
	return (bl_state *)modctx->bandlimited_state;
}

static void bl_state_clear(bl_state * st)
{
	int s, k;
	for (s = 0; s < 2; s++)
		for (k = 0; k < BL_RING_SIZE; k++)
			st->pending[s][k] = 0.0;
	st->time = 0;
}

/* --------------------------------------------------------------------------- */
/* Descriptor helpers.                                                        */
/* --------------------------------------------------------------------------- */

typedef struct bl_desc_s
{
	unsigned char * data;
	long long       len;     /* 2-byte units */
	long long       reppnt;  /* 2-byte units */
	long long       replen;  /* 2-byte units */
} bl_desc;

static int bl_has_loop(const bl_desc * d)
{
	return d->replen >= 2;
}

static long long bl_end_phase(const bl_desc * d)
{
	if (bl_has_loop(d))
		return 2LL * (d->reppnt + d->replen) * 1024LL;
	return 2LL * d->len * 1024LL;
}

static long long bl_loop_start_phase(const bl_desc * d)
{
	return 2LL * d->reppnt * 1024LL;
}

static long long bl_loop_span_phase(const bl_desc * d)
{
	long long span = 2LL * d->replen * 1024LL;
	if (span < 2048LL)
		span = 2048LL;
	return span;
}

/*
 * Right neighbour of the byte at index k: the byte the walk actually reaches
 * next.  At the end of a segment this is the reloaded loop first byte, the
 * current loop first byte, or 0.
 */
static int bl_right_byte(const bl_desc * d, int update_nxt, const bl_desc * nx,
                         long long k)
{
	long long last = (bl_end_phase(d) >> 10) - 1;   /* last byte index */

	if (!d->data || k < 0 || k > last)
		return 0;

	if (k < last)
		return (int)(signed char)d->data[k + 1];

	/* k is the final byte of the segment. */
	if (update_nxt && nx->data && nx->replen >= 2)
		return (int)(signed char)nx->data[(long long)nx->reppnt * 2];
	if (bl_has_loop(d))
		return (int)(signed char)d->data[(long long)d->reppnt * 2];
	return 0;
}

/* --------------------------------------------------------------------------- */
/* Scatter a frozen piece into the pending ring.                              */
/* --------------------------------------------------------------------------- */

static void bl_add_piece(bl_state * st, int channel_index,
                         double a, double b, double fa, double slope)
{
	int side = (channel_index == 0 || channel_index == 3) ? 0 : 1;
	long long t0 = st->time + 1;
	int k;

	if (!(b > a))
		return;

	{
		double fb = fa + slope * (b - a);
		/* Only t in (b, b+32) can be non zero; our outputs start at t0. */
		for (k = 0; k < 32; k++)
		{
			long long t = t0 + k;
			double u1, u2, h;
			int slot;

			u2 = (double)t - b;
			if (u2 >= BL_KERNEL_SPAN)
				continue;
			u1 = (double)t - a;
			h = fa * bl_step(u1) - fb * bl_step(u2)
			    + slope * (bl_ramp(u1) - bl_ramp(u2));
			slot = (int)(t % BL_RING_SIZE);
			st->pending[side][slot] += h;
		}
	}
}

/* --------------------------------------------------------------------------- */
/* Per-frame processing of one voice.                                         */
/* --------------------------------------------------------------------------- */

/* Which loop start / span (in 1024-units per byte) applies to a descriptor. */
static void bl_loop_of(const bl_desc * d, long long * start, long long * span)
{
	*start = bl_loop_start_phase(d);
	*span = bl_loop_span_phase(d);
	if (*start + *span > bl_end_phase(d))
		*span = bl_end_phase(d) - *start;
}

/*
 * One voice for the current output interval [t, t+1].  The tracker state has
 * already been advanced (worknote/workeffect + sampinc) by the caller.  The
 * source position and the advance are kept as exact integers in 1024-units
 * per byte, so byte crossings, loop wraps and nxt reloads never lose the
 * whole or fractional remainder.  Every breakpoint is placed at its exact
 * fractional output time (advance units done / sampinc).
 *
 * Positions are kept in 1024-units-per-byte phase units, matching samppos.
 */
void hxc_bl_channel_frame(modcontext * modctx, int channel_index, channel * cptr)
{
	bl_state * st = bl_get(modctx);
	bl_desc cur, nx;
	long long x;               /* source position, phase units            */
	long long adv, done;       /* advance produced this frame, consumed   */
	long long start = 0, span = 0;  /* current loop window, phase units   */
	long long inc;
	int volume, active, update_nxt, ended, switched, consumed_nxt;
	long long n;
	double t;

	if (!st)
		return;

	n = st->time;
	t = (double)n;

	cur.data = (unsigned char *)cptr->sampdata;
	cur.len = (long long)cptr->length;
	cur.reppnt = (long long)cptr->reppnt;
	cur.replen = (long long)cptr->replen;

	nx.data = (unsigned char *)cptr->nxt_sampdata;
	nx.len = (long long)cptr->nxt_length;
	nx.reppnt = (long long)cptr->nxt_reppnt;
	nx.replen = (long long)cptr->nxt_replen;

	update_nxt = (int)cptr->update_nxt_repeat;
	x = (long long)cptr->samppos;
	inc = (long long)cptr->sampinc;
	if (inc < 0 || inc > (1LL << 26))
		inc = 0;
	volume = (int)cptr->volume;
	active = (cptr->period != 0) && cur.data && cur.len > 0;
	ended = 0;
	switched = 0;
	consumed_nxt = 0;

	if (hxcmod_frame_probe)
		hxcmod_frame_probe(modctx, n, channel_index, cptr);

	if (!active)
	{
		bl_add_piece(st, channel_index, t, t + 1.0, 0.0, 0.0);
		return;
	}

	/* Normalise a start position that already sits at/after the end. */
	while (x >= bl_end_phase(&cur))
	{
		long long end = bl_end_phase(&cur);
		long long rem = x - end;
		if (update_nxt && nx.data && nx.replen >= 2)
		{
			cur = nx;
			bl_loop_of(&cur, &start, &span);
			x = start + rem % span;
			update_nxt = 0;
			switched = 1;
			consumed_nxt = 1;
		}
		else if (bl_has_loop(&cur))
		{
			bl_loop_of(&cur, &start, &span);
			x = start + ((x - start) % span + span) % span;
		}
		else
		{
			active = 0;
			ended = 1;
			x = 0;
			break;
		}
	}

	if (active)
		bl_loop_of(&cur, &start, &span);

	adv = inc;          /* sampinc units of advance this output frame */
	done = 0;           /* how much of it has been attributed so far  */
	{
		double tcur = t;   /* start time of the current piece           */
		int guard = 0;

		if (adv == 0 && active)
		{
			/* A held voice (sampinc 0) is a constant level this frame. */
			long long k = x >> 10;
			int left;
			if (k < 0)
				k = 0;
			left = (int)(signed char)cur.data[k];
			bl_add_piece(st, channel_index, tcur, t + 1.0,
			             (double)volume * (double)left, 0.0);
			done = 0;
		}

		while (active && done < adv && guard < BL_MAX_EVENTS)
		{
			long long k, end, next_x;
			int left, right;
			long long units_to_boundary, take;
			double t_end, gx, gy;

			end = bl_end_phase(&cur);
			k = x >> 10;
			if (k < 0)
				k = 0;
			left = (int)(signed char)cur.data[k];
			right = bl_right_byte(&cur, update_nxt, &nx, k);

			if (left == right)
				gy = 0.0;
			else
				gy = (double)volume * ((double)inc / 1024.0)
				    * (double)(right - left);
			gx = (double)volume * ((1.0 - (double)(x - (k << 10)) / 1024.0)
			                       * (double)left
			                       + ((double)(x - (k << 10)) / 1024.0)
			                       * (double)right);

			next_x = (k + 1) << 10;
			if (next_x > end)
				next_x = end;

			units_to_boundary = next_x - x;
			if (units_to_boundary <= 0)
				units_to_boundary = 1;
			take = adv - done;
			if (take >= units_to_boundary)
			{
				take = units_to_boundary;
				t_end = t + (double)(done + take) / (double)inc;
			}
			else
			{
				t_end = t + 1.0;
			}

			bl_add_piece(st, channel_index, tcur, t_end, gx, gy);
			tcur = t_end;

			done += take;
			x += take;

			if (done >= adv)
			{
				/* The frame is complete.  Leave x wherever it ended,
				 * including past the segment end; the next interval
				 * normalises it and folds the remainder into the loop. */
				break;
			}

			/* x reached a byte boundary: possibly the segment end. */
			if (x >= end)
			{
				if (update_nxt && nx.data && nx.replen >= 2)
				{
					long long rem = x - end;
					cur = nx;
					bl_loop_of(&cur, &start, &span);
					x = start + rem % span;
					update_nxt = 0;
					switched = 1;
					consumed_nxt = 1;
				}
				else if (bl_has_loop(&cur))
				{
					x = start + (x - end) % span;
				}
				else
				{
					active = 0;
					ended = 1;
					x = 0;
					break;
				}
			}

			guard++;
		}

		/* If an immaterial trailing sliver remains (adv huge and no
		 * breakpoint reached), attribute it with the current slope. */
		if (active && done < adv && guard >= BL_MAX_EVENTS)
		{
			long long k = x >> 10;
			int left, right;
			double gx, gy;
			if (k < 0) k = 0;
			left = (int)(signed char)cur.data[k];
			right = bl_right_byte(&cur, update_nxt, &nx, k);
			gx = (double)volume * ((1.0 - (double)(x - (k << 10)) / 1024.0)
			                       * (double)left
			                       + ((double)(x - (k << 10)) / 1024.0)
			                       * (double)right);
			gy = (double)volume * ((double)inc / 1024.0) * (double)(right - left);
			if (x >= 0)
				bl_add_piece(st, channel_index, tcur, t + 1.0, gx, gy);
			x += adv - done;
		}
	}

	/* Write the advanced tracker state back. */
	if (switched)
	{
		cptr->sampdata = (mchar *)cur.data;
		cptr->length = (muint)cur.len;
		cptr->reppnt = (muint)cur.reppnt;
		cptr->replen = (muint)cur.replen;
		cptr->lst_sampdata = cptr->sampdata;
		cptr->lst_length = cptr->length;
		cptr->lst_reppnt = cptr->reppnt;
		cptr->lst_replen = cptr->replen;
	}

	if (update_nxt == 0 && cptr->update_nxt_repeat)
		cptr->update_nxt_repeat = 0;

	if (ended)
	{
		cptr->length = 0;
		cptr->reppnt = 0;
		cptr->samppos = 0;
	}
	else
	{
		cptr->samppos = (mulong)(x < 0 ? 0 : x);
	}
	(void)consumed_nxt;
}

/* --------------------------------------------------------------------------- */
/* Emit one stereo frame.                                                     */
/* --------------------------------------------------------------------------- */

static int bl_round(double v)
{
	if (v >= 0.0)
		return (int)floor(v + 0.5);
	return (int)ceil(v - 0.5);
}

static int bl_quantize(double v)
{
	if (v > 40000.0)
		return 32767;
	if (v < -40000.0)
		return -32768;
	return bl_round(v);
}

void hxc_bl_output(modcontext * modctx, msample * outbuffer)
{
	bl_state * st = bl_get(modctx);
	long long t;
	int slot, l, r;

	if (!st)
	{
		outbuffer[0] = 0;
		outbuffer[1] = 0;
		return;
	}

	t = st->time + 1;
	slot = (int)(t % BL_RING_SIZE);

	l = bl_quantize(st->pending[0][slot]);
	r = bl_quantize(st->pending[1][slot]);
	st->pending[0][slot] = 0.0;
	st->pending[1][slot] = 0.0;

	if (l > 32767) l = 32767;
	if (l < -32768) l = -32768;
	if (r > 32767) r = 32767;
	if (r < -32768) r = -32768;

	outbuffer[0] = (msample)l;
	outbuffer[1] = (msample)r;

	/* Only genuine (non silent) output seals the mode. */
	if (l != 0 || r != 0)
		modctx->output_generated = 1;

	st->time++;
}

/* --------------------------------------------------------------------------- */
/* Lifecycle hooks.                                                           */
/* --------------------------------------------------------------------------- */

void hxc_bl_reset(modcontext * modctx)
{
	bl_state * st;

	if (!modctx)
		return;

	st = bl_get(modctx);
	if (!st)
	{
		st = (bl_state *)calloc(1, sizeof(bl_state));
		if (!st)
			return;
		modctx->bandlimited_state = st;
	}
	bl_state_clear(st);
}

void hxc_bl_on_load(modcontext * modctx)
{
	bl_state * st;

	if (!modctx)
		return;

	modctx->bandlimited = 0;
	modctx->output_generated = 0;

	st = bl_get(modctx);
	if (st)
		bl_state_clear(st);
}

void hxc_bl_on_unload(modcontext * modctx)
{
	bl_state * st;

	if (!modctx)
		return;

	modctx->bandlimited = 0;
	st = bl_get(modctx);
	if (st)
	{
		bl_state_clear(st);
		free(st);
		modctx->bandlimited_state = 0;
	}
}

/* --------------------------------------------------------------------------- */
/* Enable / disable.                                                          */
/* --------------------------------------------------------------------------- */

int hxcmod_set_bandlimited(modcontext * modctx, int enabled)
{
	if (!modctx)
		return 0;

#if !BL_OUTPUT_SUPPORTED
	(void)enabled;
	return 0;
#else
	if (enabled != 0 && enabled != 1)
		return 0;

	/*
	 * Once the context has produced output, the mode is sealed: both
	 * directions are refused and the live state is left untouched.
	 */
	if (modctx->output_generated)
		return 0;

	if (enabled == 0)
	{
		bl_state * st = bl_get(modctx);
		if (modctx->bandlimited && st)
			bl_state_clear(st);
		modctx->bandlimited = 0;
		return 1;
	}

	/* Only a standard, loaded, four channel 31 instrument module. */
	if (!modctx->mod_loaded)
		return 0;
	if (!modctx->mod_31_instruments)
		return 0;
	if (modctx->number_of_channels != 4)
		return 0;
	if (modctx->song.length < 1 || modctx->song.length > 128)
		return 0;

	/* Fixed output configuration only. */
	if (modctx->playrate != 44100)
		return 0;
	if (modctx->bits != 16 || !modctx->stereo)
		return 0;
	if (modctx->stereo_separation != 0)
		return 0;
	if (modctx->filter != 0)
		return 0;

	bl_prepare_tables();

	if (!modctx->bandlimited)
	{
		bl_state * st = bl_get(modctx);
		if (!st)
		{
			st = (bl_state *)calloc(1, sizeof(bl_state));
			if (!st)
				return 0;   /* refusal, untouched */
			modctx->bandlimited_state = st;
		}
		bl_state_clear(st);
		modctx->bandlimited = 1;
	}
	else
	{
		bl_state * st = bl_get(modctx);
		if (st)
			bl_state_clear(st);
	}

	return 1;
#endif
}
