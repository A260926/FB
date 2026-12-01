/*
   Regression tests for the LTC sample-clock (LTCClock).

   Expected numbers are derived independently by hand (integer/rational
   geometry of the half planes a + x*b = y +/- jitter), never by calling
   back into the conversion under test. Frames are assembled with the
   existing timecode helpers, but every asserted coordinate or bound is
   an explicitly hand-computed value.
*/

#include "../task_support/check.h"
#include "ltc.h"

#include <math.h>
#include <string.h>

#define EPS_LO 1e-5
#define EPS_REL 8e-15
#define NEAR(v, exact) (fabs((v) - (exact)) <= EPS_LO + EPS_REL * fabs(exact))

/* ---- small builders ------------------------------------------------- */

static LTCClockConfig cfg_plain(int fps, int dir, double b0, double b1,
                                ltc_off_t jitter, size_t cap, int df) {
	LTCClockConfig c;
	memset(&c, 0, sizeof(c));
	c.fps = fps;
	c.drop_frame = df;
	c.direction = dir;
	c.min_samples_per_frame = b0;
	c.max_samples_per_frame = b1;
	c.jitter = jitter;
	c.capacity = cap;
	ltc_frame_reset(&c.origin);
	c.origin.dfbit = df;
	return c;
}

static LTCFrame frame_hmsf(int h, int m, int s, int fr, int df) {
	LTCFrame f;
	SMPTETimecode t;
	memset(&f, 0, sizeof(f));
	memset(&t, 0, sizeof(t));
	ltc_frame_reset(&f);
	t.hours = (unsigned char)h;
	t.mins = (unsigned char)m;
	t.secs = (unsigned char)s;
	t.frame = (unsigned char)fr;
	ltc_time_to_frame(&f, &t, df ? LTC_TV_525_60 : LTC_TV_625_50, 0);
	f.dfbit = df;
	return f;
}

static LTCFrameExt obs_hmsf(int h, int m, int s, int fr, ltc_off_t y,
                            int df, int reverse) {
	LTCFrameExt e;
	memset(&e, 0, sizeof(e));
	e.ltc = frame_hmsf(h, m, s, fr, df);
	e.off_start = y;
	e.off_end = y + 100;
	e.reverse = reverse;
	return e;
}

static LTCFrameExt obs_frame(int fr, ltc_off_t y) {
	return obs_hmsf(0, 0, 0, fr, y, 0, 0);
}

/* ---- label_axis: hand-checked ordinal / modular / direction rules --- */

/* Exact single-slope line y = a0 + b*x with jitter 0 turns every bound
 * into one hand-known sample position, exposing the assigned x. */
static int axis_exact_line_forward(void) {
	/* 25 fps, b=1920, a0=0. Labels 0,1,2,3 at x=0,1,2,3. */
	LTCClockConfig c = cfg_plain(25, 1, 1920, 1920, 0, 8, 0);
	LTCClock *ck = ltc_clock_create(&c);
	TASK_CHECK(ck != NULL);
	ltc_off_t y[4] = {0, 1920, 3840, 5760};
	for (int i = 0; i < 4; ++i) {
		LTCFrameExt f = obs_frame(i, y[i]);
		TASK_CHECK(ltc_clock_add(ck, &f) == LTC_CLOCK_OK);
	}
	double lo, hi;
	LTCFrame q = frame_hmsf(0, 0, 0, 10, 0);   /* hand x = 10 */
	TASK_CHECK(ltc_clock_bounds(ck, &q, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(NEAR(lo, 19200.0) && NEAR(hi, 19200.0));
	ltc_clock_free(ck);
	return 0;
}

static int axis_missing_frames_gap(void) {
	/* Actual frames need not be adjacent: x = 0, 5, 11, 20. */
	LTCClockConfig c = cfg_plain(25, 1, 100, 100, 0, 8, 0);
	LTCClock *ck = ltc_clock_create(&c);
	int fr[4] = {0, 5, 11, 20};
	ltc_off_t y[4] = {0, 500, 1100, 2000};
	for (int i = 0; i < 4; ++i) {
		LTCFrameExt f = obs_frame(fr[i], y[i]);
		TASK_CHECK(ltc_clock_add(ck, &f) == LTC_CLOCK_OK);
	}
	double lo, hi;
	LTCFrame q = frame_hmsf(0, 0, 1, 5, 0);    /* hand x = 25 + 5 = 30 */
	TASK_CHECK(ltc_clock_bounds(ck, &q, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(NEAR(lo, 3000.0) && NEAR(hi, 3000.0));
	ltc_clock_free(ck);
	return 0;
}

static int axis_df_ordinal_and_skips(void) {
	/* 30 df: label 00:01:00;02 is actual frame ordinal 1800
	 * (1800 numbered frames minus the two skipped ;00/;01 numbers). */
	LTCClockConfig c = cfg_plain(30, 1, 1600, 1600, 0, 8, 1);
	LTCClock *ck = ltc_clock_create(&c);
	TASK_CHECK(ck != NULL);
	LTCFrameExt f0 = obs_hmsf(0, 0, 0, 0, 0, 1, 0);
	LTCFrameExt f1 = obs_hmsf(0, 1, 0, 2, 1600LL * 1800, 1, 0);
	TASK_CHECK(ltc_clock_add(ck, &f0) == LTC_CLOCK_OK);
	TASK_CHECK(ltc_clock_add(ck, &f1) == LTC_CLOCK_OK);

	/* Skipped DF numbers are illegal, not normalized. */
	LTCFrameExt skip0 = obs_hmsf(0, 1, 0, 0, 100, 1, 0);
	LTCFrameExt skip1 = obs_hmsf(0, 2, 0, 1, 200, 1, 0);
	TASK_CHECK(ltc_clock_add(ck, &skip0) == LTC_CLOCK_INVALID);
	TASK_CHECK(ltc_clock_add(ck, &skip1) == LTC_CLOCK_INVALID);
	/* Tenth minutes keep ;00. */
	LTCFrameExt tenth = obs_hmsf(0, 10, 0, 0, 1600LL * 17982, 1, 0);
	TASK_CHECK(ltc_clock_add(ck, &tenth) == LTC_CLOCK_OK);

	/* Hand ordinal of 00:10:00;01 = 18001 numbered frames minus the
	 * 18 skipped numbers = 17983 actual frames. */
	LTCFrameExt f3 = obs_hmsf(0, 10, 0, 1, 1600LL * 17983, 1, 0);
	TASK_CHECK(ltc_clock_add(ck, &f3) == LTC_CLOCK_OK);
	double lo, hi;
	TASK_CHECK(ltc_clock_bounds(ck, &f1.ltc, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(NEAR(lo, 1600.0 * 1800) && NEAR(hi, 1600.0 * 1800));
	ltc_clock_free(ck);
	return 0;
}

static int axis_midnight_wrap_both_directions(void) {
	/* 25 fps N = 2 160 000. 23:59:59:24 has ordinal 2 159 999, i.e.
	 * signed delta -1. Forward playback crosses the wrap with labels
	 * ...23:59:59:24, 00:00:00:00, :01, :02 at x = -1, 0, 1, 2 on the
	 * exact line a=1920, b=1920 (so y = 0,1920,3840,5760). */
	LTCClockConfig cf = cfg_plain(25, 1, 1920, 1920, 0, 8, 0);
	LTCClock *fwd = ltc_clock_create(&cf);
	LTCFrameExt f0 = obs_hmsf(23, 59, 59, 24, 0, 0, 0);
	TASK_CHECK(ltc_clock_add(fwd, &f0) == LTC_CLOCK_OK);
	ltc_off_t fy[3] = {1920, 3840, 5760};
	int ff[3] = {0, 1, 2};
	for (int i = 0; i < 3; ++i) {
		LTCFrameExt g = obs_hmsf(0, 0, 0, ff[i], fy[i], 0, 0);
		TASK_CHECK(ltc_clock_add(fwd, &g) == LTC_CLOCK_OK);
	}
	double lo, hi;
	TASK_CHECK(ltc_clock_bounds(fwd, &cf.origin, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(NEAR(lo, 1920.0) && NEAR(hi, 1920.0));
	ltc_clock_free(fwd);

	/* Reverse playback: positions rise while labels run backwards from
	 * 23:59:59:24; direction -1 turns delta -1,-2,-3,-4 into x=1..4. */
	LTCClockConfig cr = cfg_plain(25, -1, 1920, 1920, 0, 8, 0);
	LTCClock *rev = ltc_clock_create(&cr);
	for (int i = 0; i < 4; ++i) {
		LTCFrameExt g = obs_hmsf(23, 59, 59, 24 - i,
		                         1920LL * (i + 1), 0, 1);
		TASK_CHECK(ltc_clock_add(rev, &g) == LTC_CLOCK_OK);
	}
	TASK_CHECK(ltc_clock_bounds(rev, &cr.origin, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(NEAR(lo, 0.0) && NEAR(hi, 0.0));
	ltc_clock_free(rev);
	return 0;
}

static int axis_reverse_df_across_midnight(void) {
	/* 30 df reverse. Last label of the day is 23:59:59;29, ordinal
	 * 2 589 407; signed delta from origin is -1, direction -1 -> x=1. */
	LTCClockConfig c = cfg_plain(30, -1, 1600, 1600, 0, 8, 1);
	LTCClock *ck = ltc_clock_create(&c);
	for (int i = 0; i < 4; ++i) {
		LTCFrameExt g = obs_hmsf(23, 59, 59, 29 - i,
		                         1600LL * (i + 1), 1, 1);
		TASK_CHECK(ltc_clock_add(ck, &g) == LTC_CLOCK_OK);
	}
	double lo, hi;
	TASK_CHECK(ltc_clock_bounds(ck, &c.origin, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(NEAR(lo, 0.0) && NEAR(hi, 0.0));
	LTCFrame q = frame_hmsf(23, 59, 59, 29, 1);   /* hand x = 1 */
	TASK_CHECK(ltc_clock_bounds(ck, &q, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(NEAR(lo, 1600.0) && NEAR(hi, 1600.0));
	ltc_clock_free(ck);
	return 0;
}

static int axis_window_and_illegal_labels(void) {
	LTCClockConfig c = cfg_plain(25, 1, 100, 200, 1, 8, 0);
	LTCClock *ck = ltc_clock_create(&c);
	/* 01:06:40:00 is exactly 4000 s * 25 = 100000 frames: inside. */
	LTCFrameExt edge = obs_hmsf(1, 6, 40, 0, 100, 0, 0);
	TASK_CHECK(ltc_clock_add(ck, &edge) == LTC_CLOCK_OK);
	/* One more frame is delta 100001: rejected. */
	LTCFrameExt over = obs_hmsf(1, 6, 40, 1, 200, 0, 0);
	TASK_CHECK(ltc_clock_add(ck, &over) == LTC_CLOCK_INVALID);

	LTCFrameExt bad_bcd = obs_frame(0, 300);
	bad_bcd.ltc.secs_units = 0xA;
	TASK_CHECK(ltc_clock_add(ck, &bad_bcd) == LTC_CLOCK_INVALID);
	LTCFrameExt bad_range = obs_frame(0, 400);
	bad_range.ltc.frame_tens = 3;              /* frame 30 >= fps 25 */
	TASK_CHECK(ltc_clock_add(ck, &bad_range) == LTC_CLOCK_INVALID);
	LTCFrameExt bad_hour = obs_hmsf(24, 0, 0, 0, 500, 0, 0);
	TASK_CHECK(ltc_clock_add(ck, &bad_hour) == LTC_CLOCK_INVALID);
	LTCFrameExt dfbit = obs_frame(0, 600);
	dfbit.ltc.dfbit = 1;                       /* config is non-DF */
	TASK_CHECK(ltc_clock_add(ck, &dfbit) == LTC_CLOCK_INVALID);

	/* Position rules: strict increase. */
	LTCFrameExt p0 = obs_frame(1, 700);
	TASK_CHECK(ltc_clock_add(ck, &p0) == LTC_CLOCK_OK);
	LTCFrameExt p1 = obs_frame(2, 700);
	TASK_CHECK(ltc_clock_add(ck, &p1) == LTC_CLOCK_INVALID);
	LTCFrameExt p2 = obs_frame(3, 699);
	TASK_CHECK(ltc_clock_add(ck, &p2) == LTC_CLOCK_INVALID);

	/* Direction disagreement. */
	LTCFrameExt wrong_dir = obs_frame(6, 800);
	wrong_dir.reverse = 1;
	TASK_CHECK(ltc_clock_add(ck, &wrong_dir) == LTC_CLOCK_INVALID);
	ltc_clock_free(ck);

	/* Absolute position range is +/- 2^40, validated ahead of the
	 * geometry; with two observations any second point is coverable by
	 * the single-omission rule, so acceptance turns on the range alone. */
	const ltc_off_t edge_pos = (ltc_off_t)1 << 40;
	LTCClock *rk = ltc_clock_create(&c);
	LTCFrameExt r0 = obs_frame(0, edge_pos - 10);
	TASK_CHECK(ltc_clock_add(rk, &r0) == LTC_CLOCK_OK);
	LTCFrameExt r1 = obs_frame(1, edge_pos);
	TASK_CHECK(ltc_clock_add(rk, &r1) == LTC_CLOCK_OK);
	LTCFrameExt r2 = obs_frame(2, edge_pos + 1);
	TASK_CHECK(ltc_clock_add(rk, &r2) == LTC_CLOCK_INVALID);
	ltc_clock_free(rk);

	LTCClock *nk = ltc_clock_create(&c);
	LTCFrameExt n0 = obs_frame(0, -edge_pos);
	TASK_CHECK(ltc_clock_add(nk, &n0) == LTC_CLOCK_OK);
	LTCFrameExt n1 = obs_frame(1, -edge_pos + 10);
	TASK_CHECK(ltc_clock_add(nk, &n1) == LTC_CLOCK_OK);
	LTCFrameExt n2 = obs_frame(2, -edge_pos - 1);
	TASK_CHECK(ltc_clock_add(nk, &n2) == LTC_CLOCK_INVALID);
	ltc_clock_free(nk);
	return 0;
}

/* ---- feasible_union: hand rational hulls, kept components ---------- */

static int union_four_anchor_document_example(void) {
	/* The worked example from task_support/clock-api.md. */
	LTCClockConfig c = cfg_plain(25, 1, 1921, 1925, 1, 16, 0);
	LTCClock *ck = ltc_clock_create(&c);
	ltc_off_t y[4] = {0, 1923, 3844, 5772};
	for (int i = 0; i < 4; ++i) {
		LTCFrameExt f = obs_frame(i, y[i]);
		TASK_CHECK(ltc_clock_add(ck, &f) == LTC_CLOCK_OK);
	}
	double lo, hi;
	LTCFrame q4 = frame_hmsf(0, 0, 0, 4, 0);
	TASK_CHECK(ltc_clock_bounds(ck, &q4, &lo, &hi) == LTC_CLOCK_OK);
	/* Two omission components project to [7685,7691] and
	 * [7694.5, 23093/3]; the outer hull keeps both. */
	TASK_CHECK(NEAR(lo, 7685.0));
	TASK_CHECK(NEAR(hi, 23093.0 / 3.0));
	/* Hand values at intermediate labels: hull at x=1 is [1922,1924],
	 * x=0 is [-1,1], spanning several omission hypotheses. */
	LTCFrame q1 = frame_hmsf(0, 0, 0, 1, 0);
	TASK_CHECK(ltc_clock_bounds(ck, &q1, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(NEAR(lo, 1922.0) && NEAR(hi, 1924.0));
	TASK_CHECK(ltc_clock_bounds(ck, &c.origin, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(NEAR(lo, -1.0) && NEAR(hi, 1.0));
	ltc_clock_free(ck);
	return 0;
}

static int union_both_omission_hypotheses_survive(void) {
	/* Points (0,0),(1,3),(2,6),(3,9), jitter 1, b in [2,4].
	 * Hand LP at query x=10. Extremal clock lines:
	 *   max b = 4 -> (a,b) = (-1,4), value 39;
	 *   min b = 2 -> (a,b) = ( 1,2), value 21;
	 * both satisfy every slab |a+i*b-3i| <= 1 by direct substitution,
	 * and no clock outside [21,39] survives the b strip. The hull spans
	 * several distinct omission hypotheses, not one fitted line. */
	LTCClockConfig c = cfg_plain(25, 1, 2, 4, 1, 8, 0);
	LTCClock *ck = ltc_clock_create(&c);
	ltc_off_t y[4] = {0, 3, 6, 9};
	for (int i = 0; i < 4; ++i) {
		LTCFrameExt f = obs_frame(i, y[i]);
		TASK_CHECK(ltc_clock_add(ck, &f) == LTC_CLOCK_OK);
	}
	double lo, hi;
	LTCFrame q = frame_hmsf(0, 0, 0, 10, 0);
	TASK_CHECK(ltc_clock_bounds(ck, &q, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(NEAR(lo, 21.0));
	TASK_CHECK(NEAR(hi, 39.0));
	ltc_clock_free(ck);
	return 0;
}

static int union_degenerate_point_and_equal_slopes(void) {
	/* jitter 0, min=max=5, line y=10+5x: feasible set is one point. */
	LTCClockConfig c = cfg_plain(25, 1, 5, 5, 0, 8, 0);
	LTCClock *ck = ltc_clock_create(&c);
	ltc_off_t y[4] = {10, 15, 20, 25};
	for (int i = 0; i < 4; ++i) {
		LTCFrameExt f = obs_frame(i, y[i]);
		TASK_CHECK(ltc_clock_add(ck, &f) == LTC_CLOCK_OK);
	}
	double lo, hi;
	LTCFrame q = frame_hmsf(0, 0, 0, 6, 0);
	TASK_CHECK(ltc_clock_bounds(ck, &q, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(NEAR(lo, 40.0) && NEAR(hi, 40.0));
	ltc_clock_free(ck);
	return 0;
}

static int union_touching_constraints_extrapolation(void) {
	/* Exactly touching slabs: (0,0),(2,20),(4,40),(6,60), jitter 0,
	 * b in [9,11]. The unique line is a=0, b=10. Query x=25 (well
	 * beyond the observations) must extrapolate to 250. */
	LTCClockConfig c = cfg_plain(25, 1, 9, 11, 0, 8, 0);
	LTCClock *ck = ltc_clock_create(&c);
	int fr[4] = {0, 2, 4, 6};
	ltc_off_t y[4] = {0, 20, 40, 60};
	for (int i = 0; i < 4; ++i) {
		LTCFrameExt f = obs_frame(fr[i], y[i]);
		TASK_CHECK(ltc_clock_add(ck, &f) == LTC_CLOCK_OK);
	}
	double lo, hi;
	LTCFrame q = frame_hmsf(0, 0, 1, 0, 0);    /* x = 25 */
	TASK_CHECK(ltc_clock_bounds(ck, &q, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(NEAR(lo, 250.0) && NEAR(hi, 250.0));
	ltc_clock_free(ck);
	return 0;
}

/* ---- recovery: bad labels, conflicts, capacity, preservation ------- */

static int recovery_first_label_wrong(void) {
	/* True line y = 100 + 10*x, jitter 0, b in [9,11]. The first frame
	 * carries a legal but wrong label (7 instead of 0): its coordinate
	 * x=7 cannot share a positive-slope line with the rest, so only the
	 * hypothesis that omits it survives, and the later four pin the
	 * exact line. The bad label never drags the coordinates. */
	LTCClockConfig c = cfg_plain(25, 1, 9, 11, 0, 8, 0);
	LTCClock *ck = ltc_clock_create(&c);
	LTCFrameExt bad = obs_frame(7, 100);
	TASK_CHECK(ltc_clock_add(ck, &bad) == LTC_CLOCK_OK);
	ltc_off_t y[4] = {110, 120, 130, 140};
	for (int i = 0; i < 4; ++i) {
		LTCFrameExt f = obs_frame(i + 1, y[i]);
		TASK_CHECK(ltc_clock_add(ck, &f) == LTC_CLOCK_OK);
	}
	double lo, hi;
	LTCFrame q = frame_hmsf(0, 0, 0, 5, 0);
	TASK_CHECK(ltc_clock_bounds(ck, &q, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(NEAR(lo, 150.0) && NEAR(hi, 150.0));
	ltc_clock_free(ck);
	return 0;
}

static int recovery_conflict_rejected_then_continue(void) {
	/* Exact line y=1000*x with jitter 0, b fixed at 1000. The first
	 * wrong label is accepted as the single allowed bad observation and
	 * spends that budget; a second wrong label then makes every
	 * hypothesis need two omissions and is refused. The object keeps
	 * serving the old hull, and a later consistent observation is
	 * accepted under the "first label was the bad one" hypothesis. */
	LTCClockConfig c = cfg_plain(25, 1, 1000, 1000, 0, 8, 0);
	LTCClock *ck = ltc_clock_create(&c);
	for (int i = 0; i < 4; ++i) {
		LTCFrameExt f = obs_frame(i, 1000LL * i);
		TASK_CHECK(ltc_clock_add(ck, &f) == LTC_CLOCK_OK);
	}
	double lo, hi;
	LTCFrame q2 = frame_hmsf(0, 0, 0, 2, 0);
	TASK_CHECK(ltc_clock_bounds(ck, &q2, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(NEAR(lo, 2000.0) && NEAR(hi, 2000.0));

	/* First bad label: y=4500 at x=4 instead of the line value 4000. */
	LTCFrameExt bad1 = obs_frame(4, 4500);
	TASK_CHECK(ltc_clock_add(ck, &bad1) == LTC_CLOCK_OK);
	/* Second bad label at a still-increasing position: no clock fits
	 * all but one observation any more. */
	LTCFrameExt bad2 = obs_frame(5, 4600);
	TASK_CHECK(ltc_clock_add(ck, &bad2) == LTC_CLOCK_CONFLICT);
	/* The refused append changed nothing: hull at x=2 is untouched. */
	TASK_CHECK(ltc_clock_bounds(ck, &q2, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(NEAR(lo, 2000.0) && NEAR(hi, 2000.0));

	/* A consistent point after the conflict (positions still rise) is
	 * accepted, treating bad1 as the one omitted observation. */
	LTCFrameExt good = obs_frame(5, 5000);
	TASK_CHECK(ltc_clock_add(ck, &good) == LTC_CLOCK_OK);
	LTCFrame q5 = frame_hmsf(0, 0, 0, 5, 0);
	TASK_CHECK(ltc_clock_bounds(ck, &q5, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(NEAR(lo, 5000.0) && NEAR(hi, 5000.0));
	ltc_clock_free(ck);
	return 0;
}

static int recovery_capacity_and_failed_reset(void) {
	LTCClockConfig c = cfg_plain(25, 1, 100, 100, 0, 4, 0);
	LTCClock *ck = ltc_clock_create(&c);
	for (int i = 0; i < 4; ++i) {
		LTCFrameExt f = obs_frame(i, 100LL * i);
		TASK_CHECK(ltc_clock_add(ck, &f) == LTC_CLOCK_OK);
	}
	LTCFrameExt extra = obs_frame(4, 400);
	TASK_CHECK(ltc_clock_add(ck, &extra) == LTC_CLOCK_FULL);

	/* A failed reset leaves the old segment intact. */
	LTCClockConfig bad = c;
	bad.fps = 17;
	TASK_CHECK(ltc_clock_reset(ck, &bad) == LTC_CLOCK_INVALID);
	double lo, hi;
	LTCFrame q = frame_hmsf(0, 0, 0, 3, 0);
	TASK_CHECK(ltc_clock_bounds(ck, &q, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(NEAR(lo, 300.0) && NEAR(hi, 300.0));

	/* A valid reset starts a fresh, unlocked segment. */
	TASK_CHECK(ltc_clock_reset(ck, &c) == LTC_CLOCK_OK);
	TASK_CHECK(ltc_clock_bounds(ck, &q, &lo, &hi) == LTC_CLOCK_UNLOCKED);
	ltc_clock_free(ck);

	/* Invalid configurations and nulls. */
	TASK_CHECK(ltc_clock_create(NULL) == NULL);
	TASK_CHECK(ltc_clock_reset(NULL, &c) == LTC_CLOCK_INVALID);
	ltc_clock_free(NULL);
	return 0;
}

static int recovery_failed_query_outputs_untouched(void) {
	LTCClockConfig c = cfg_plain(25, 1, 100, 100, 0, 8, 0);
	LTCClock *ck = ltc_clock_create(&c);
	double lo = -7.25, hi = -7.25;
	LTCFrame q = frame_hmsf(0, 0, 0, 0, 0);
	TASK_CHECK(ltc_clock_bounds(ck, &q, &lo, &hi) == LTC_CLOCK_UNLOCKED);
	TASK_CHECK(lo == -7.25 && hi == -7.25);
	TASK_CHECK(ltc_clock_bounds(ck, NULL, &lo, &hi) == LTC_CLOCK_INVALID);
	TASK_CHECK(lo == -7.25 && hi == -7.25);
	TASK_CHECK(ltc_clock_bounds(ck, &q, NULL, &hi) == LTC_CLOCK_INVALID);
	TASK_CHECK(ltc_clock_bounds(ck, &q, &lo, &lo) == LTC_CLOCK_INVALID);
	TASK_CHECK(ltc_clock_add(ck, NULL) == LTC_CLOCK_INVALID);

	/* Out-of-window query label once locked. */
	for (int i = 0; i < 4; ++i) {
		LTCFrameExt f = obs_frame(i, 100LL * i);
		TASK_CHECK(ltc_clock_add(ck, &f) == LTC_CLOCK_OK);
	}
	LTCFrame far = frame_hmsf(2, 0, 0, 0, 0);   /* delta 180000 */
	TASK_CHECK(ltc_clock_bounds(ck, &far, &lo, &hi) == LTC_CLOCK_INVALID);
	TASK_CHECK(lo == -7.25 && hi == -7.25);
	ltc_clock_free(ck);
	return 0;
}

/* ---- pcm_bridge: decoder-shaped observations end to end ------------- */

static int bridge_backquery_contains_sample(void) {
	/* Imitate production decoder output: absolute positions above
	 * 2^32, a near-constant 1920 samples/frame speed, a couple of
	 * missing frames, and one legal-but-wrong label. Every accepted
	 * sample must lie inside the returned hull. */
	LTCClockConfig c = cfg_plain(25, 1, 1918, 1922, 3, 32, 0);
	LTCClock *ck = ltc_clock_create(&c);
	ltc_off_t base = (ltc_off_t)1 << 33;
	int fr[6] = {0, 1, 2, 4, 5, 8};
	ltc_off_t y[6];
	for (int i = 0; i < 6; ++i)
		y[i] = base + 1920 * fr[i] + (i % 2 ? 1 : -1);
	y[3] += 50;                       /* wrong label, the one allowed omission */
	for (int i = 0; i < 6; ++i) {
		LTCFrameExt f = obs_frame(fr[i], y[i]);
		TASK_CHECK(ltc_clock_add(ck, &f) == LTC_CLOCK_OK);
	}
	for (int i = 0; i < 6; ++i) {
		double lo, hi;
		LTCFrame q = frame_hmsf(0, 0, 0, fr[i], 0);
		TASK_CHECK(ltc_clock_bounds(ck, &q, &lo, &hi) == LTC_CLOCK_OK);
		if (i == 3)
			continue;               /* corrupted point may sit outside its own hull */
		TASK_CHECK(lo <= (double)y[i] && (double)y[i] <= hi);
	}
	/* With the bad label omitted, label 4 is pinned near the true line. */
	LTCFrame q4 = frame_hmsf(0, 0, 0, 4, 0);
	double lo4, hi4;
	TASK_CHECK(ltc_clock_bounds(ck, &q4, &lo4, &hi4) == LTC_CLOCK_OK);
	TASK_CHECK(fabs(((lo4 + hi4) * 0.5) - ((double)base + 1920.0 * 4)) <= 100.0);
	/* Extrapolation one second ahead (x = 33). The raw slope band and
	 * jitter alone permit a width of 3 + 25*4 = 103; observations can
	 * only tighten that, so the returned hull must be no wider, while
	 * its centre stays on the true line. */
	LTCFrame q = frame_hmsf(0, 0, 1, 8, 0);   /* x = 33 */
	double lo, hi;
	TASK_CHECK(ltc_clock_bounds(ck, &q, &lo, &hi) == LTC_CLOCK_OK);
	double center = (double)base + 1920.0 * 33;
	TASK_CHECK(lo <= hi && hi - lo <= 103.0 + EPS_LO);
	TASK_CHECK(fabs(((lo + hi) * 0.5) - center) <= 200.0);
	ltc_clock_free(ck);
	return 0;
}

static int bridge_reverse_pcm_stream(void) {
	/* Reverse playback: audio positions increase while labels run
	 * backwards and reverse=1 is set on every frame. */
	LTCClockConfig c = cfg_plain(25, -1, 1919, 1921, 1, 16, 0);
	LTCClock *ck = ltc_clock_create(&c);
	ltc_off_t base = 500000;
	for (int i = 0; i < 5; ++i) {
		LTCFrameExt f = obs_hmsf(0, 0, 1, 20 - i,
		                         base + 1920LL * (i + 1), 0, 1);
		TASK_CHECK(ltc_clock_add(ck, &f) == LTC_CLOCK_OK);
	}
	/* First label 00:00:01:20 has delta 45; direction -1 -> x=-45.
	 * Line a ~ base, b ~ 1920: query origin x=0 lands near base. */
	double lo, hi;
	TASK_CHECK(ltc_clock_bounds(ck, &c.origin, &lo, &hi) == LTC_CLOCK_OK);
	TASK_CHECK(lo <= (double)base + 1920 * 46 &&
	           hi >= (double)base + 1920 * 44);
	ltc_clock_free(ck);
	return 0;
}

const struct task_case task_cases[] = {
	{"label_axis", "exact_line_forward", axis_exact_line_forward},
	{"label_axis", "missing_frames_gap", axis_missing_frames_gap},
	{"label_axis", "df_ordinal_and_skips", axis_df_ordinal_and_skips},
	{"label_axis", "midnight_wrap_both_directions",
	 axis_midnight_wrap_both_directions},
	{"label_axis", "reverse_df_across_midnight",
	 axis_reverse_df_across_midnight},
	{"label_axis", "window_and_illegal_labels",
	 axis_window_and_illegal_labels},
	{"feasible_union", "four_anchor_document_example",
	 union_four_anchor_document_example},
	{"feasible_union", "both_omission_hypotheses_survive",
	 union_both_omission_hypotheses_survive},
	{"feasible_union", "degenerate_point_and_equal_slopes",
	 union_degenerate_point_and_equal_slopes},
	{"feasible_union", "touching_constraints_extrapolation",
	 union_touching_constraints_extrapolation},
	{"recovery", "first_label_wrong", recovery_first_label_wrong},
	{"recovery", "conflict_rejected_then_continue",
	 recovery_conflict_rejected_then_continue},
	{"recovery", "capacity_and_failed_reset",
	 recovery_capacity_and_failed_reset},
	{"recovery", "failed_query_outputs_untouched",
	 recovery_failed_query_outputs_untouched},
	{"pcm_bridge", "backquery_contains_sample",
	 bridge_backquery_contains_sample},
	{"pcm_bridge", "reverse_pcm_stream", bridge_reverse_pcm_stream},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
