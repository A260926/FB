/*
	Tests for yma_timeline: continuous-predictor ADPCM-A clip timelines.

	Every expected PCM sample and predictor state comes from
	tests/reference_yma.h - a per-nibble model written from the codec
	description, not from the production yma_step.  Large repeated
	timelines are checked with a state-cycle reference that jumps whole
	passes of the 49 entry step indices; they are never expanded and
	production summaries are never used as expected values.
*/

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "task_support/check.h"
#include "yma_timeline.h"
#include "tests/reference_yma.h"

#define BIG_TIMES (1ULL << 40)

/* --------------------------------------------------------------- helpers */

static yma_clip *mk_leaf(const uint8_t *bytes, size_t nbytes, uint64_t first,
                         uint64_t count)
{
	return yma_clip_new(bytes, nbytes, first, count);
}

/* Read a whole clip through a cursor; returns number of samples or ~0. */
static uint64_t read_all(const yma_clip *clip, int16_t *out, size_t cap)
{
	yma_cursor *cur = yma_cursor_new(clip);
	uint64_t total = 0;
	size_t got = 0;

	if (!cur)
		return UINT64_MAX;
	for (;;) {
		if (yma_cursor_read(cur, out ? out + total : NULL,
		                    out ? cap - (size_t)total : 0, &got) != 0) {
			yma_cursor_free(cur);
			return UINT64_MAX;
		}
		if (got == 0)
			break;
		total += got;
	}
	yma_cursor_free(cur);
	return total;
}

/* Decode 0..nibbles of one pass over `bytes[first..first+len)` repeatedly.
 * Uses state-cycle detection over the 49 possible step indices: the step
 * sequence of a pass depends only on the entry step, and the 12 bit history
 * contribution is additive, so a cycle of step states lets us jump any
 * number of passes in bounded work.  This is independent of production. */
static void ref_jump_passes(const uint8_t *bytes, uint64_t first, uint64_t len,
                            uint64_t passes, ref_state *st)
{
	uint8_t steps[50];
	uint16_t cum[50];
	int pos_of_step[49];
	int n, i, cycle_start = -1, per = 0;

	if (len == 0 || passes == 0)
		return;
	for (i = 0; i < 49; i++)
		pos_of_step[i] = -1;

	steps[0] = st->step;
	cum[0] = 0;
	pos_of_step[st->step] = 0;
	n = 0;
	for (;;) {
		ref_state tmp;
		uint8_t next;
		uint16_t d;

		tmp.history = 0;
		tmp.step = steps[n];
		ref_decode(bytes, first, len, &tmp, NULL);
		next = tmp.step;
		d = (uint16_t)(tmp.history & 0x0fff);
		n++;
		steps[n] = next;
		cum[n] = (uint16_t)((cum[n - 1] + d) & 0x0fff);
		if (pos_of_step[next] >= 0) {
			cycle_start = pos_of_step[next];
			per = n - cycle_start;
			break;
		}
		pos_of_step[next] = n;
		if (n >= 49)
			break; /* 49 states, a cycle must have closed */
	}

	{
		uint16_t sum;
		uint8_t out_step;
		if (cycle_start < 0 || passes <= (uint64_t)cycle_start) {
			uint64_t k = passes;
			if (k > (uint64_t)n) {
				/* No cycle found only when all 49 steps are distinct;
				 * passes beyond n cannot occur in this test data. */
				k = (uint64_t)n;
			}
			sum = cum[k];
			out_step = steps[k];
		} else {
			uint64_t base = (uint64_t)cycle_start;
			uint64_t peru = (uint64_t)per;
			uint16_t cycle_delta =
			    (uint16_t)((cum[cycle_start + per] - cum[cycle_start]) &
			               0x0fff);
			uint64_t full = (passes - base) / peru;
			uint64_t extra = (passes - base) % peru;
			sum = (uint16_t)(cum[base] + (uint16_t)(full * cycle_delta) +
			                 (uint16_t)(cum[cycle_start + (int)extra] -
			                            cum[cycle_start]));
			sum &= 0x0fff;
			out_step = steps[cycle_start + (int)extra];
		}
		{
			int ring = (st->history + sum) & 0x0fff;
			st->history = (int16_t)((ring & 0x0800) ? (ring | ~0x0fff)
			                                       : ring);
			st->step = out_step;
		}
	}
}

/* ------------------------------------------------------------------ data */

static const uint8_t track_bytes[10] = {
	0x77, 0x7f, 0xf0, 0x80, 0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc
};

/* ----------------------------------------------------------- composition */

static int case_leaf_pcm(void)
{
	int16_t expect[20], got[20];
	ref_state st = {0, 0};
	yma_clip *c;
	uint64_t n;

	ref_decode(track_bytes, 0, 20, &st, expect);
	c = mk_leaf(track_bytes, sizeof(track_bytes), 0, 20);
	TASK_CHECK(c != NULL);
	TASK_CHECK(yma_clip_length(c) == 20);
	memset(got, 0, sizeof(got));
	n = read_all(c, got, 20);
	TASK_CHECK(n == 20);
	TASK_CHECK(memcmp(got, expect, sizeof(got)) == 0);
	yma_clip_release(c);
	return 0;
}

static int case_negative_delta_truncation(void)
{
	/* nibbles 8..15 use negative deltas; step/8 is not exact for many of
	 * the 49 step sizes, so truncation toward zero is observable. */
	static const uint8_t neg[8] = {0x8f, 0x9e, 0xad, 0xbc, 0xcb, 0xda, 0xe9,
	                               0xf8};
	int16_t expect[16], got[16], floored[16];
	ref_state st = {0, 0}, st2 = {0, 0};
	yma_clip *c;
	uint64_t n;
	int i, differs = 0;

	ref_decode(neg, 0, 16, &st, expect);
	c = mk_leaf(neg, sizeof(neg), 0, 16);
	TASK_CHECK(c != NULL);
	n = read_all(c, got, 16);
	TASK_CHECK(n == 16);
	TASK_CHECK(memcmp(got, expect, sizeof(got)) == 0);

	/* A floor-toward-minus-infinity variant must disagree somewhere. */
	for (i = 0; i < 16; i++) {
		uint64_t at = (uint64_t)i;
		uint8_t byte = neg[at >> 1];
		uint8_t nib = (at & 1) ? (uint8_t)(byte & 15)
		                       : (uint8_t)(byte >> 4);
		int step_size = ref_step_table[st2.step];
		int product = ref_delta_table[nib & 15] * step_size;
		int delta = (product < 0) ? -((-product + 7) / 8) : product / 8;
		int ring = (st2.history + delta) & 0x0fff;
		int out = (ring & 0x0800) ? (ring | ~0x0fff) : ring;
		int adjusted = st2.step + ref_adjust_table[nib & 7];
		if (adjusted < 0)
			adjusted = 0;
		if (adjusted > 48)
			adjusted = 48;
		st2.history = (int16_t)out;
		st2.step = (uint8_t)adjusted;
		floored[i] = (int16_t)((uint16_t)st2.history << 4);
	}
	for (i = 0; i < 16; i++)
		if (floored[i] != expect[i])
			differs = 1;
	TASK_CHECK(differs);
	yma_clip_release(c);
	return 0;
}

static int case_wrap_and_index_bounds(void)
{
	uint8_t bytes[64];
	int16_t expect[128], got[128];
	ref_state st = {0, 0}, probe = {0, 0};
	yma_clip *c;
	uint64_t n;
	int i, seen_low = 0, seen_high = 0, seen_negative = 0;

	for (i = 0; i < 64; i++)
		bytes[i] = (uint8_t)((i * 37 + 11) & 0xff);
	ref_decode(bytes, 0, 128, &st, expect);
	for (i = 0; i < 128; i++) {
		uint8_t nib = (bytes[i >> 1] >> ((i & 1) ? 0 : 4)) & 15;
		ref_step(nib, &probe);
		if (probe.step == 0)
			seen_low = 1;
		if (probe.step == 48)
			seen_high = 1;
		if (expect[i] < 0)
			seen_negative = 1;
	}
	TASK_CHECK(seen_low && seen_high && seen_negative);

	c = mk_leaf(bytes, sizeof(bytes), 0, 128);
	TASK_CHECK(c != NULL);
	n = read_all(c, got, 128);
	TASK_CHECK(n == 128);
	TASK_CHECK(memcmp(got, expect, sizeof(got)) == 0);
	yma_clip_release(c);
	return 0;
}

static int case_concat_order(void)
{
	ref_piece pieces_ab[2] = {{track_bytes, 0, 7}, {track_bytes, 7, 9}};
	ref_piece pieces_ba[2] = {{track_bytes, 7, 9}, {track_bytes, 0, 7}};
	ref_state st;
	int16_t expect_ab[16], expect_ba[16], got[16];
	yma_clip *a, *b, *ab, *ba;
	uint64_t n;

	a = mk_leaf(track_bytes, sizeof(track_bytes), 0, 7);
	b = mk_leaf(track_bytes, sizeof(track_bytes), 7, 9);
	TASK_CHECK(a && b);
	ab = yma_clip_concat(a, b);
	TASK_CHECK(ab != NULL);
	TASK_CHECK(yma_clip_length(ab) == 16);
	st.history = 0;
	st.step = 0;
	ref_decode_pieces(pieces_ab, 2, &st, expect_ab);
	n = read_all(ab, got, 16);
	TASK_CHECK(n == 16);
	TASK_CHECK(memcmp(got, expect_ab, sizeof(expect_ab)) == 0);

	ba = yma_clip_concat(b, a);
	TASK_CHECK(ba != NULL);
	TASK_CHECK(yma_clip_length(ba) == 16);
	st.history = 0;
	st.step = 0;
	ref_decode_pieces(pieces_ba, 2, &st, expect_ba);
	n = read_all(ba, got, 16);
	TASK_CHECK(n == 16);
	TASK_CHECK(memcmp(got, expect_ba, sizeof(expect_ba)) == 0);
	TASK_CHECK(memcmp(expect_ab, expect_ba, sizeof(expect_ab)) != 0);

	yma_clip_release(ab);
	yma_clip_release(ba);
	yma_clip_release(a);
	yma_clip_release(b);
	return 0;
}

static int case_nested_slice_repeat(void)
{
	yma_clip *base, *s1, *r, *s2, *tail, *track;
	ref_state st;
	int16_t expect_r[44], expect_track[31], got[31];
	uint64_t n, p;
	int t;

	base = mk_leaf(track_bytes, sizeof(track_bytes), 0, 20);
	TASK_CHECK(base != NULL);
	s1 = yma_clip_slice(base, 3, 11);
	TASK_CHECK(s1 != NULL);
	TASK_CHECK(yma_clip_length(s1) == 11);
	r = yma_clip_repeat(s1, 4);
	TASK_CHECK(r != NULL);
	TASK_CHECK(yma_clip_length(r) == 44);
	s2 = yma_clip_slice(r, 5, 30);
	TASK_CHECK(s2 != NULL);
	TASK_CHECK(yma_clip_length(s2) == 30);
	tail = mk_leaf(track_bytes, sizeof(track_bytes), 19, 1);
	TASK_CHECK(tail != NULL);
	track = yma_clip_concat(s2, tail);
	TASK_CHECK(track != NULL);
	TASK_CHECK(yma_clip_length(track) == 31);

	/* r = four continuous copies of base[3..14). */
	st.history = 0;
	st.step = 0;
	for (t = 0; t < 4; t++)
		ref_decode(track_bytes, 3, 11, &st, expect_r + t * 11);

	/* track = r[5..35) then base[19]: one piece per nibble so the model
	 * decodes continuously across every join. */
	{
		ref_piece pieces[31];
		uint64_t i;
		for (i = 0; i < 30; i++) {
			uint64_t at = 5 + i; /* position inside r */
			pieces[i].bytes = track_bytes;
			pieces[i].first_nibble = 3 + (at % 11);
			pieces[i].count = 1;
		}
		pieces[30].bytes = track_bytes;
		pieces[30].first_nibble = 19;
		pieces[30].count = 1;
		st.history = 0;
		st.step = 0;
		ref_decode_pieces(pieces, 31, &st, expect_track);
	}

	memset(got, 0, sizeof(got));
	n = read_all(track, got, 31);
	TASK_CHECK(n == 31);
	TASK_CHECK(memcmp(got, expect_track, sizeof(expect_track)) == 0);

	for (p = 0; p <= 31; p += 5) {
		yma_cursor *cur = yma_cursor_new(track);
		int16_t out[4];
		size_t written = 0;
		uint64_t want = 31 - p;
		if (want > 4)
			want = 4;
		TASK_CHECK(cur != NULL);
		TASK_CHECK(yma_cursor_seek(cur, p) == 0);
		TASK_CHECK(yma_cursor_tell(cur) == p);
		TASK_CHECK(yma_cursor_read(cur, out, 4, &written) == 0);
		TASK_CHECK(written == want);
		TASK_CHECK(memcmp(out, expect_track + p,
		                  (size_t)want * sizeof(int16_t)) == 0);
		yma_cursor_free(cur);
	}
	(void)expect_r;
	yma_clip_release(track);
	yma_clip_release(tail);
	yma_clip_release(s2);
	yma_clip_release(r);
	yma_clip_release(s1);
	yma_clip_release(base);
	return 0;
}

static int case_empty_compositions(void)
{
	yma_clip *empty, *track, *r0, *cat, *sl;
	int16_t out[2], expect[2];
	ref_state st = {0, 0};
	size_t written = 99;
	yma_cursor *cur;
	uint64_t n;

	empty = yma_clip_new(NULL, 0, 0, 0);
	TASK_CHECK(empty != NULL);
	TASK_CHECK(yma_clip_length(empty) == 0);
	track = mk_leaf(track_bytes, sizeof(track_bytes), 0, 20);
	TASK_CHECK(track != NULL);
	cat = yma_clip_concat(empty, track);
	TASK_CHECK(cat != NULL);
	TASK_CHECK(yma_clip_length(cat) == 20);
	r0 = yma_clip_repeat(track, 0);
	TASK_CHECK(r0 != NULL);
	TASK_CHECK(yma_clip_length(r0) == 0);
	sl = yma_clip_slice(track, 20, 0);
	TASK_CHECK(sl != NULL);
	TASK_CHECK(yma_clip_length(sl) == 0);
	TASK_CHECK(yma_clip_slice(track, 0, 0) != NULL);

	ref_decode(track_bytes, 0, 2, &st, expect);
	cur = yma_cursor_new(cat);
	TASK_CHECK(cur != NULL);
	TASK_CHECK(yma_cursor_read(cur, out, 2, &written) == 0);
	TASK_CHECK(written == 2);
	TASK_CHECK(memcmp(out, expect, sizeof(expect)) == 0);
	yma_cursor_free(cur);

	cur = yma_cursor_new(r0);
	TASK_CHECK(cur != NULL);
	TASK_CHECK(yma_cursor_read(cur, out, 2, &written) == 0);
	TASK_CHECK(written == 0);
	yma_cursor_free(cur);

	yma_clip_release(sl);
	yma_clip_release(r0);
	yma_clip_release(cat);
	yma_clip_release(track);
	yma_clip_release(empty);
	(void)n;
	return 0;
}

/* ---------------------------------------------------------------- seeking */

static int case_seek_every_position(void)
{
	yma_clip *c = mk_leaf(track_bytes, sizeof(track_bytes), 1, 18);
	int16_t expect[18], got[4];
	ref_state st = {0, 0};
	uint64_t p;

	TASK_CHECK(c != NULL);
	ref_decode(track_bytes, 1, 18, &st, expect);
	for (p = 0; p <= 18; p++) {
		yma_cursor *cur = yma_cursor_new(c);
		size_t written = 0;
		uint64_t want = 18 - p;
		int16_t probe = 0;
		TASK_CHECK(cur != NULL);
		TASK_CHECK(yma_cursor_seek(cur, p) == 0);
		TASK_CHECK(yma_cursor_tell(cur) == p);
		TASK_CHECK(yma_cursor_read(cur, got, 4, &written) == 0);
		TASK_CHECK(written == (want < 4 ? want : 4));
		TASK_CHECK(memcmp(got, expect + p,
		                  (size_t)written * sizeof(int16_t)) == 0);
		if (p < 18) {
			TASK_CHECK(yma_cursor_seek(cur, p) == 0);
			TASK_CHECK(yma_cursor_read(cur, &probe, 1, &written) == 0);
			TASK_CHECK(written == 1);
			TASK_CHECK(probe == expect[p]);
		}
		yma_cursor_free(cur);
	}
	yma_clip_release(c);
	return 0;
}

static int case_seek_bounds_and_eof(void)
{
	yma_clip *c = mk_leaf(track_bytes, sizeof(track_bytes), 0, 20);
	yma_cursor *cur;
	int16_t out[2], expect[20];
	ref_state st = {0, 0};
	size_t written = 99;
	yma_seek_stats stats;

	TASK_CHECK(c != NULL);
	cur = yma_cursor_new(c);
	TASK_CHECK(cur != NULL);
	TASK_CHECK(yma_cursor_seek(cur, 20) == 0);
	TASK_CHECK(yma_cursor_tell(cur) == 20);
	TASK_CHECK(yma_cursor_read(cur, out, 2, &written) == 0);
	TASK_CHECK(written == 0);
	TASK_CHECK(yma_cursor_tell(cur) == 20);
	TASK_CHECK(yma_cursor_seek(cur, 21) == -1);
	TASK_CHECK(yma_cursor_tell(cur) == 20);
	TASK_CHECK(yma_cursor_seek(cur, UINT64_MAX) == -1);
	TASK_CHECK(yma_cursor_tell(cur) == 20);

	ref_decode(track_bytes, 0, 20, &st, expect);
	TASK_CHECK(yma_cursor_seek(cur, 10) == 0);
	TASK_CHECK(yma_cursor_read(cur, out, 2, &written) == 0);
	TASK_CHECK(written == 2);
	TASK_CHECK(memcmp(out, expect + 10, 2 * sizeof(int16_t)) == 0);
	TASK_CHECK(yma_cursor_tell(cur) == 12);
	yma_cursor_stats(cur, &stats);
	TASK_CHECK(stats.scalar_steps == 2);
	TASK_CHECK(stats.scalar_steps <= 512 + 2);
	TASK_CHECK(stats.map_entries <= 1048576);

	written = 77;
	TASK_CHECK(yma_cursor_read(cur, NULL, 0, &written) == 0);
	TASK_CHECK(written == 0);
	TASK_CHECK(yma_cursor_tell(cur) == 12);
	TASK_CHECK(yma_cursor_read(cur, NULL, 2, &written) == -1);
	TASK_CHECK(yma_cursor_tell(cur) == 12);
	TASK_CHECK(yma_cursor_read(cur, out, 2, NULL) == -1);
	TASK_CHECK(yma_cursor_tell(cur) == 12);
	/* The cursor still decodes correctly after the rejected calls. */
	TASK_CHECK(yma_cursor_read(cur, out, 2, &written) == 0);
	TASK_CHECK(written == 2);
	TASK_CHECK(memcmp(out, expect + 12, 2 * sizeof(int16_t)) == 0);

	yma_cursor_free(cur);
	yma_cursor_free(NULL);
	yma_clip_release(c);
	return 0;
}

static int case_two_cursors_interleaved(void)
{
	yma_clip *c = mk_leaf(track_bytes, sizeof(track_bytes), 0, 20);
	yma_cursor *c1, *c2;
	int16_t expect[20], a[6], b[4];
	ref_state st = {0, 0};
	size_t written = 0;

	TASK_CHECK(c != NULL);
	ref_decode(track_bytes, 0, 20, &st, expect);
	c1 = yma_cursor_new(c);
	c2 = yma_cursor_new(c);
	TASK_CHECK(c1 && c2);
	TASK_CHECK(yma_cursor_read(c1, a, 3, &written) == 0 && written == 3);
	TASK_CHECK(yma_cursor_seek(c2, 12) == 0);
	TASK_CHECK(yma_cursor_read(c2, b, 2, &written) == 0 && written == 2);
	TASK_CHECK(yma_cursor_read(c1, a + 3, 3, &written) == 0 && written == 3);
	TASK_CHECK(yma_cursor_read(c2, b + 2, 2, &written) == 0 && written == 2);
	TASK_CHECK(memcmp(a, expect, 6 * sizeof(int16_t)) == 0);
	TASK_CHECK(memcmp(b, expect + 12, 4 * sizeof(int16_t)) == 0);
	TASK_CHECK(yma_cursor_tell(c1) == 6);
	TASK_CHECK(yma_cursor_tell(c2) == 16);
	yma_cursor_free(c1);
	yma_cursor_free(c2);
	yma_clip_release(c);
	return 0;
}

/*
	Huge track:
	  leaf  = 7 bytes = 14 nibbles
	  big   = repeat(leaf, 2^40)
	  mid   = slice(big, L, 100)          L = 1,400,000,000 = 10^8 * 14
	  block = concat(mid, tail8)
	  track = repeat(block, 2^34)         length 108 * 2^34 > 2^40
	The reference below jumps whole 108-nibble blocks via step-state cycle
	detection, and inside mid jumps whole 14-nibble leaves the same way.
*/

static const uint8_t huge_leaf[7] = {0x7a, 0x3c, 0xd1, 0x84, 0x5e, 0xb2, 0x69};
static const uint8_t huge_tail[4] = {0x9d, 0x26, 0xeb, 0x50};

#define HUGE_LEAF_LEN 14u
#define HUGE_MID_LEN 100u
#define HUGE_TAIL_LEN 8u
#define HUGE_BLOCK_LEN (HUGE_MID_LEN + HUGE_TAIL_LEN)

/* advance st by n nibbles of mid (mid == endless leaf pattern from phase 0) */
static void huge_advance_mid(ref_state *st, uint64_t n)
{
	uint64_t passes = n / HUGE_LEAF_LEN;
	uint64_t phase = n % HUGE_LEAF_LEN;
	ref_jump_passes(huge_leaf, 0, HUGE_LEAF_LEN, passes, st);
	if (phase)
		ref_decode(huge_leaf, 0, phase, st, NULL);
}

/* block transition with history-independent delta: entry step in st->step,
 * st->history is the incoming history. */
static void huge_advance_block(ref_state *st)
{
	huge_advance_mid(st, HUGE_MID_LEN);
	ref_decode(huge_tail, 0, HUGE_TAIL_LEN, st, NULL);
}

/* advance by `blocks` whole blocks using step-state cycle jumping */
static void huge_jump_blocks(ref_state *st, uint64_t blocks)
{
	uint8_t steps[50];
	uint16_t cum[50];
	int pos_of_step[49];
	int n, i, cycle_start = -1, per = 0;

	if (blocks == 0)
		return;
	for (i = 0; i < 49; i++)
		pos_of_step[i] = -1;
	steps[0] = st->step;
	cum[0] = 0;
	pos_of_step[st->step] = 0;
	n = 0;
	for (;;) {
		ref_state tmp;
		uint8_t next;
		uint16_t d;
		tmp.history = 0;
		tmp.step = steps[n];
		huge_advance_block(&tmp);
		next = tmp.step;
		d = (uint16_t)(tmp.history & 0x0fff);
		n++;
		steps[n] = next;
		cum[n] = (uint16_t)((cum[n - 1] + d) & 0x0fff);
		if (pos_of_step[next] >= 0) {
			cycle_start = pos_of_step[next];
			per = n - cycle_start;
			break;
		}
		pos_of_step[next] = n;
		if (n >= 49)
			break;
	}
	{
		uint16_t sum;
		uint8_t out_step;
		if (cycle_start < 0 || blocks <= (uint64_t)cycle_start) {
			uint64_t k = blocks;
			if (k > (uint64_t)n)
				k = (uint64_t)n;
			sum = cum[k];
			out_step = steps[k];
		} else {
			uint64_t base = (uint64_t)cycle_start;
			uint64_t peru = (uint64_t)per;
			uint16_t cd = (uint16_t)((cum[cycle_start + per] -
			                          cum[cycle_start]) & 0x0fff);
			uint64_t full = (blocks - base) / peru;
			uint64_t extra = (blocks - base) % peru;
			sum = (uint16_t)(cum[base] + (uint16_t)(full * cd) +
			                 (uint16_t)(cum[cycle_start + (int)extra] -
			                            cum[cycle_start]));
			sum &= 0x0fff;
			out_step = steps[cycle_start + (int)extra];
		}
		{
			int ring = (st->history + sum) & 0x0fff;
			st->history = (int16_t)((ring & 0x0800) ? (ring | ~0x0fff)
			                                       : ring);
			st->step = out_step;
		}
	}
}

static void huge_state(uint64_t p, ref_state *st)
{
	uint64_t full = p / HUGE_BLOCK_LEN;
	uint64_t rem = p % HUGE_BLOCK_LEN;

	st->history = 0;
	st->step = 0;
	huge_jump_blocks(st, full);
	if (rem <= HUGE_MID_LEN) {
		huge_advance_mid(st, rem);
	} else {
		huge_advance_mid(st, HUGE_MID_LEN);
		ref_decode(huge_tail, 0, rem - HUGE_MID_LEN, st, NULL);
	}
}

static int case_huge_repeat_near_tail(void)
{
	yma_clip *leaf, *big, *mid, *tail, *block, *track;
	yma_cursor *cur;
	ref_state st;
	int16_t expect[5], got[5];
	uint64_t total, p;
	size_t written = 0;
	yma_seek_stats stats;

	leaf = mk_leaf(huge_leaf, sizeof(huge_leaf), 0, HUGE_LEAF_LEN);
	TASK_CHECK(leaf != NULL);
	big = yma_clip_repeat(leaf, BIG_TIMES);
	TASK_CHECK(big != NULL);
	TASK_CHECK(yma_clip_length(big) == (uint64_t)BIG_TIMES * HUGE_LEAF_LEN);
	mid = yma_clip_slice(big, 1400000000ULL, HUGE_MID_LEN);
	TASK_CHECK(mid != NULL);
	TASK_CHECK(yma_clip_length(mid) == HUGE_MID_LEN);
	tail = mk_leaf(huge_tail, sizeof(huge_tail), 0, HUGE_TAIL_LEN);
	TASK_CHECK(tail != NULL);
	block = yma_clip_concat(mid, tail);
	TASK_CHECK(block != NULL);
	track = yma_clip_repeat(block, 1ULL << 34);
	TASK_CHECK(track != NULL);
	total = (uint64_t)(1ULL << 34) * HUGE_BLOCK_LEN;
	TASK_CHECK(yma_clip_length(track) == total);
	TASK_CHECK(total > (1ULL << 40));

	/* near the very end: prefix is block..mid(100)+tail(3) */
	p = total - 5;
	huge_state(p, &st);
	{
		ref_state tmp = st;
		ref_decode(huge_tail, 3, 5, &tmp, expect);
	}
	cur = yma_cursor_new(track);
	TASK_CHECK(cur != NULL);
	TASK_CHECK(yma_cursor_seek(cur, p) == 0);
	TASK_CHECK(yma_cursor_tell(cur) == p);
	yma_cursor_stats(cur, &stats);
	/* A seek into a 2^40 repeat must not replay the logical prefix, and
	 * the transition machinery for a short piece costs at most 512
	 * scalar steps. */
	TASK_CHECK(stats.scalar_steps <= 512);
	TASK_CHECK(stats.map_entries <= 1048576);
	TASK_CHECK(yma_cursor_read(cur, got, 5, &written) == 0);
	TASK_CHECK(written == 5);
	TASK_CHECK(memcmp(got, expect, sizeof(expect)) == 0);
	yma_cursor_stats(cur, &stats);
	TASK_CHECK(stats.scalar_steps == written);
	TASK_CHECK(stats.scalar_steps <= 512 + written);
	TASK_CHECK(yma_cursor_tell(cur) == total);

	/* a seek deep inside a repeated mid, four samples out */
	p = 2 * HUGE_BLOCK_LEN + 50;
	{
		ref_state s;
		int16_t expect2[4];
		int k;
		huge_state(p, &s);
		for (k = 0; k < 4; k++) {
			uint64_t off = 50 + (uint64_t)k;
			uint64_t ph = off % HUGE_LEAF_LEN;
			ref_decode(huge_leaf, ph, 1, &s, expect2 + k);
		}
		TASK_CHECK(yma_cursor_seek(cur, p) == 0);
		TASK_CHECK(yma_cursor_read(cur, got, 4, &written) == 0);
		TASK_CHECK(written == 4);
		TASK_CHECK(memcmp(got, expect2, sizeof(expect2)) == 0);
		yma_cursor_stats(cur, &stats);
		TASK_CHECK(stats.scalar_steps <= 512 + written);
		TASK_CHECK(stats.map_entries <= 1048576);
	}

	yma_cursor_free(cur);
	yma_clip_release(track);
	yma_clip_release(block);
	yma_clip_release(tail);
	yma_clip_release(mid);
	yma_clip_release(big);
	yma_clip_release(leaf);
	return 0;
}

/* --------------------------------------------------------------- lifetime */

static int case_input_bytes_copied(void)
{
	uint8_t *input = (uint8_t *)malloc(sizeof(track_bytes));
	yma_clip *c;
	int16_t expect[20], got[20];
	ref_state st = {0, 0};
	uint64_t n;

	TASK_CHECK(input != NULL);
	memcpy(input, track_bytes, sizeof(track_bytes));
	c = mk_leaf(input, sizeof(track_bytes), 0, 20);
	TASK_CHECK(c != NULL);
	ref_decode(track_bytes, 0, 20, &st, expect);
	memset(input, 0xff, sizeof(track_bytes));
	free(input);
	n = read_all(c, got, 20);
	TASK_CHECK(n == 20);
	TASK_CHECK(memcmp(got, expect, sizeof(expect)) == 0);
	yma_clip_release(c);
	return 0;
}

static int case_child_and_parent_lifetimes(void)
{
	yma_clip *base, *child, *grand;
	yma_cursor *cur;
	int16_t expect[16], got[16];
	ref_state st = {0, 0};
	size_t written = 0;

	base = mk_leaf(track_bytes, sizeof(track_bytes), 3, 11);
	TASK_CHECK(base != NULL);
	child = yma_clip_slice(base, 2, 8);
	TASK_CHECK(child != NULL);
	yma_clip_release(base);
	grand = yma_clip_repeat(child, 2);
	TASK_CHECK(grand != NULL);
	yma_clip_release(child);
	cur = yma_cursor_new(grand);
	TASK_CHECK(cur != NULL);
	yma_clip_release(grand);

	/* expected: base[3,14) sliced [2..10) = track[5..13), twice */
	{
		ref_piece pieces[2] = {{track_bytes, 5, 8}, {track_bytes, 5, 8}};
		st.history = 0;
		st.step = 0;
		ref_decode_pieces(pieces, 2, &st, expect);
	}
	TASK_CHECK(yma_cursor_read(cur, got, 16, &written) == 0);
	TASK_CHECK(written == 16);
	TASK_CHECK(memcmp(got, expect, sizeof(expect)) == 0);
	yma_cursor_free(cur);
	return 0;
}

static int case_construction_failures(void)
{
	yma_clip *a, *b, *empty, *chain, *next, *almost, *four;
	yma_cursor *cur;
	uint8_t *huge;
	int16_t out[2], expect[2];
	ref_state st = {0, 0};
	size_t written = 0;
	int i;

	huge = (uint8_t *)malloc(1048577u);
	TASK_CHECK(huge != NULL);
	memset(huge, 0, 1048577u);
	TASK_CHECK(yma_clip_new(huge, 1048577u, 0, 0) == NULL);
	free(huge);
	TASK_CHECK(yma_clip_new(NULL, 1, 0, 0) == NULL);
	TASK_CHECK(yma_clip_new(track_bytes, 1, 3, 0) == NULL);
	TASK_CHECK(yma_clip_new(track_bytes, 1, 1, 2) == NULL);
	TASK_CHECK(yma_clip_new(track_bytes, 2, 0, 5) == NULL);

	a = mk_leaf(track_bytes, sizeof(track_bytes), 0, 20);
	TASK_CHECK(a != NULL);
	b = mk_leaf(track_bytes, sizeof(track_bytes), 0, 2);
	TASK_CHECK(b != NULL);
	TASK_CHECK(yma_clip_repeat(b, UINT64_MAX) == NULL);
	almost = yma_clip_repeat(b, UINT64_MAX / 2);
	TASK_CHECK(almost != NULL);
	four = mk_leaf(track_bytes, sizeof(track_bytes), 0, 4);
	TASK_CHECK(four != NULL);
	TASK_CHECK(yma_clip_concat(almost, four) == NULL);
	yma_clip_release(four);
	yma_clip_release(almost);

	empty = yma_clip_new(NULL, 0, 0, 0);
	TASK_CHECK(empty != NULL);
	chain = mk_leaf(track_bytes, sizeof(track_bytes), 0, 1);
	TASK_CHECK(chain != NULL);
	for (i = 1; i < 64; i++) {
		next = yma_clip_concat(chain, empty);
		TASK_CHECK(next != NULL);
		yma_clip_release(chain);
		chain = next;
	}
	TASK_CHECK(yma_clip_concat(chain, empty) == NULL);
	TASK_CHECK(yma_clip_repeat(chain, 1) == NULL);
	TASK_CHECK(yma_clip_slice(chain, 0, 1) == NULL);
	TASK_CHECK(yma_clip_slice(a, 21, 0) == NULL);
	TASK_CHECK(yma_clip_slice(a, 19, 2) == NULL);

	/* Existing objects still decode correctly after failed constructions. */
	ref_decode(track_bytes, 0, 2, &st, expect);
	cur = yma_cursor_new(a);
	TASK_CHECK(cur != NULL);
	TASK_CHECK(yma_cursor_read(cur, out, 2, &written) == 0);
	TASK_CHECK(written == 2);
	TASK_CHECK(memcmp(out, expect, sizeof(expect)) == 0);
	TASK_CHECK(yma_cursor_seek(cur, 20) == 0);
	TASK_CHECK(yma_cursor_seek(cur, 21) == -1);
	yma_cursor_free(cur);
	yma_clip_release(chain);
	yma_clip_release(empty);
	yma_clip_release(b);
	yma_clip_release(a);
	return 0;
}

/* ------------------------------------------------------------- registry */

#define CASE(g, n) {g, #n, n}

const struct task_case task_cases[] = {
    CASE("composition", case_leaf_pcm),
    CASE("composition", case_negative_delta_truncation),
    CASE("composition", case_wrap_and_index_bounds),
    CASE("composition", case_concat_order),
    CASE("composition", case_nested_slice_repeat),
    CASE("composition", case_empty_compositions),
    CASE("seeking", case_seek_every_position),
    CASE("seeking", case_seek_bounds_and_eof),
    CASE("seeking", case_two_cursors_interleaved),
    CASE("seeking", case_huge_repeat_near_tail),
    CASE("lifetime", case_input_bytes_copied),
    CASE("lifetime", case_child_and_parent_lifetimes),
    CASE("lifetime", case_construction_failures),
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
