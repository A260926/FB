/*
 * slice_workers.c
 * Copyright (C) 2026 The libmpeg2 contributors
 *
 * This file is part of mpeg2dec, a free MPEG-2 video stream decoder.
 * See http://libmpeg2.sourceforge.net/ for updates.
 *
 * mpeg2dec is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * mpeg2dec is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

/*
 * Slice worker pool for parallel reconstruction of the macroblock rows of
 * one picture.
 *
 * Scheduling model
 * -----------------
 * The parser thread (the single thread that calls mpeg2_parse()) assembles
 * each complete slice chunk in the internal chunk_buffer and then calls
 * sw_slice_dispatch(). In worker mode the slice bitstream is copied into a
 * task-private buffer (chunk_buffer is reused by the parser and the caller
 * input buffer may be returned), and a full copy of mpeg2_decoder_t is
 * handed to a worker. Each task therefore owns its bitstream cursor,
 * DCT block, DC predictors and motion-vector state; the picture-level
 * configuration and the reference pictures are shared read-only.
 *
 * At most 2 * workers tasks are live (queued or executing) per pool; the
 * fixed slot array is sized accordingly. When no slot is free the parser
 * thread publishes completed rows in order until a slot is available.
 *
 * Output
 * ------
 * * Native three-plane output: every slice writes its own disjoint
 *   macroblock-row band directly into the current picture fbuf, exactly
 *   like the synchronous path.
 * * mpeg2_convert start/copy output: the worker decoder is given an internal
 *   row-shim instead of the caller's copy callback. The shim records the
 *   exact (src[3], v_offset) arguments that the synchronous NEXT_MACROBLOCK
 *   path would pass. The parser thread later invokes the real convert copy
 *   callback strictly in row order (v_offset 0,16,32,...), once per row.
 *   For B pictures (whose synchronous output uses the reusable short
 *   YUV stripe) each slot owns a private one-macroblock-row stripe, so a
 *   pending row can never be overwritten by a later task. I/P pictures
 *   keep decoding into the shared full-frame YUV references at disjoint
 *   row bands, because those frames are the prediction references of
 *   later pictures.
 *
 * Every picture is fully drained and all its rows are published on the
 * parser thread before sw_picture_finish() returns; only then does
 * mpeg2_parse() advance to the next start code / picture boundary, so fbuf
 * rotation, display events and reference updates keep their original
 * ordering.
 */

#include "config.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <errno.h>

#include "mpeg2.h"
#include "attributes.h"
#include "mpeg2_internal.h"
#include "slice_workers.h"

#ifdef SW_SLICE_WORKERS_TEST
#include "slice_workers_test.h"
#endif

#define SW_MAX_WORKERS 4
#define SW_MAX_SLOTS (2 * SW_MAX_WORKERS)

/* One macroblock row is 16 luma lines / 8 chroma lines for 4:2:0. */
#define SW_ROW_LUMA_LINES 16
#define SW_ROW_CHROMA_LINES 8
#define SW_SLICE_PAD 16

enum sw_slot_state {
	SW_SLOT_FREE = 0,	/* available for a new task */
	SW_SLOT_RESERVED,	/* claimed by the parser, being filled */
	SW_SLOT_QUEUED,		/* in the worker queue */
	SW_SLOT_RUNNING,	/* a worker is inside mpeg2_slice() */
	SW_SLOT_DONE,		/* computed, waiting for ordered publish */
	SW_SLOT_PUBLISHING	/* parser is running the convert callback */
};

typedef struct sw_task {
	int state;
	int ever_used;
	unsigned pic_ord;	/* 0-based picture ordinal in this pool */
	unsigned order;		/* dispatch order within the picture */
	int code;		/* slice start code */

	uint8_t * src;		/* private copy of the slice chunk */
	size_t src_cap;

	mpeg2_decoder_t dec;	/* private per-slice decoder context */

	/* Private one-row stripes used for convert-mode B pictures. */
	uint8_t * stripe[3];
	size_t stripe_cap[3];
	size_t stripe_used[3];	/* exact row bytes currently accounted */

	/* Publish arguments recorded by the row shim on the worker. */
	uint8_t * pub_src[3];
	unsigned int pub_v;
	int shim_called;
} sw_task_t;

typedef struct slice_pool {
	mpeg2dec_t * d;
	unsigned int workers;
	unsigned int nslots;

	sw_task_t slots[SW_MAX_SLOTS];	/* fixed task space, cap = 2*workers */

	pthread_t threads[SW_MAX_WORKERS];
	int nthreads;

	pthread_mutex_t lock;
	pthread_cond_t work_cv;	/* workers wait for queued tasks */
	pthread_cond_t done_cv;	/* parser/reset wait for completions */

	int shutdown;
	unsigned int epoch;	/* bumped on every reset drain */

	/* FIFO queue of slot indices for the workers. */
	int q[SW_MAX_SLOTS];
	int q_head;
	int q_tail;
	int q_len;
	unsigned int active;	/* tasks currently executing */

	/* Per-picture ordered publish state (parser thread only, except the
	 * slot state words which are shared with the workers under lock). */
	unsigned int pic_seq;
	unsigned int pic_ord;
	int batch_open;
	int batch_parallel;
	int batch_convert;
	unsigned int batch_count;
	unsigned int next_order;

	/* Statistics. */
	unsigned long long dispatched;
	unsigned long long completed;
	unsigned long long published;
	unsigned long long cap_waits;
	unsigned long long slot_reuses;
	unsigned int peak_occ;
	size_t stripe_bytes;
} slice_pool_t;

/* ------------------------------------------------------------------ */
/* test observation / handshake hooks (test builds only)              */
/* ------------------------------------------------------------------ */

#ifdef SW_SLICE_WORKERS_TEST

struct sw_test_ctl {
	pthread_mutex_t mtx;
	pthread_cond_t cv;

	int armed;
	unsigned int hold_pic;
	unsigned int hold_code;
	int task_armed;		/* block after mpeg2_slice() (native or convert) */
	unsigned int task_hold_pic;
	unsigned int task_hold_code;
	int release;
	unsigned int create_fail_at;	/* 1-based pthread_create to fail */

	unsigned long long task_starts;
	unsigned long long task_finishes;
	unsigned long long row_events;
	unsigned long long overlap_starts;
	unsigned int peak_active;

	unsigned long long dispatched;
	unsigned long long published;
	unsigned long long cap_waits;
	unsigned long long slot_reuses;
	unsigned int peak_occupancy;
	unsigned int capacity_slots;
	unsigned int pools_alive;

	unsigned long long pictures_started;
	unsigned long long pictures_finished;
	unsigned long long resets;

	unsigned int pic_dispatched[64];
	unsigned int pic_completed[64];

	size_t stripe_peak;
	uint64_t held_hash;
	int hold_active;
	unsigned long long holds_entered;
	unsigned long long drain_events;
};

/* Only the synchronization primitives need explicit initializers; all
 * counters/flags start zero. */
static struct sw_test_ctl sw_tc = {
	.mtx = PTHREAD_MUTEX_INITIALIZER,
	.cv = PTHREAD_COND_INITIALIZER
};

static uint64_t sw_tc_band_hash(const sw_task_t * t)
{
	uint64_t h = 1469598103934665603ULL;
	int p;

	for (p = 0; p < 3; p++) {
		const uint8_t * s = t->pub_src[p];
		size_t n = (p == 0)
			? (size_t) t->dec.stride * SW_ROW_LUMA_LINES
			: (size_t) t->dec.uv_stride * SW_ROW_CHROMA_LINES;
		size_t i;

		if (!s)
			return 0;
		for (i = 0; i < n; i++) {
			h ^= s[i];
			h *= 1099511628211ULL;
		}
	}
	return h;
}

static void sw_tc_row(sw_task_t * t)
{
	struct timespec ts;

	pthread_mutex_lock(&sw_tc.mtx);
	sw_tc.row_events++;
	if (!sw_tc.armed || sw_tc.hold_pic != t->pic_ord ||
	    sw_tc.hold_code != (unsigned int) t->code) {
		pthread_mutex_unlock(&sw_tc.mtx);
		return;
	}

	sw_tc.holds_entered++;
	sw_tc.hold_active = 1;
	sw_tc.held_hash = sw_tc_band_hash(t);
	pthread_cond_broadcast(&sw_tc.cv);

	clock_gettime(CLOCK_REALTIME, &ts);
	ts.tv_sec += 5;	/* bounded safety net for the handshake */
	while (!sw_tc.release)
		pthread_cond_timedwait(&sw_tc.cv, &sw_tc.mtx, &ts);
	sw_tc.hold_active = 0;
	sw_tc.armed = 0;	/* one-shot handshake */
	sw_tc.release = 0;
	pthread_mutex_unlock(&sw_tc.mtx);
}

void sw_test_reset(void)
{
	pthread_mutex_lock(&sw_tc.mtx);
	sw_tc.armed = 0;
	sw_tc.task_armed = 0;
	sw_tc.release = 0;
	sw_tc.create_fail_at = 0;
	sw_tc.task_starts = 0;
	sw_tc.task_finishes = 0;
	sw_tc.row_events = 0;
	sw_tc.overlap_starts = 0;
	sw_tc.peak_active = 0;
	sw_tc.dispatched = 0;
	sw_tc.published = 0;
	sw_tc.cap_waits = 0;
	sw_tc.slot_reuses = 0;
	sw_tc.peak_occupancy = 0;
	sw_tc.pictures_started = 0;
	sw_tc.pictures_finished = 0;
	sw_tc.resets = 0;
	sw_tc.drain_events = 0;
	sw_tc.stripe_peak = 0;
	sw_tc.held_hash = 0;
	sw_tc.hold_active = 0;
	sw_tc.holds_entered = 0;
	memset(sw_tc.pic_dispatched, 0, sizeof(sw_tc.pic_dispatched));
	memset(sw_tc.pic_completed, 0, sizeof(sw_tc.pic_completed));
	/* pools_alive / capacity are intentionally left: pools are torn
	 * down by the cases that created them. */
	pthread_mutex_unlock(&sw_tc.mtx);
}

void sw_test_arm_hold(unsigned int pic_ordinal, unsigned int row_code)
{
	pthread_mutex_lock(&sw_tc.mtx);
	sw_tc.armed = 1;
	sw_tc.hold_pic = pic_ordinal;
	sw_tc.hold_code = row_code;
	sw_tc.release = 0;
	pthread_mutex_unlock(&sw_tc.mtx);
}

void sw_test_arm_task_hold(unsigned int pic_ordinal, unsigned int slice_code)
{
	pthread_mutex_lock(&sw_tc.mtx);
	sw_tc.task_armed = 1;
	sw_tc.task_hold_pic = pic_ordinal;
	sw_tc.task_hold_code = slice_code;
	sw_tc.release = 0;
	pthread_mutex_unlock(&sw_tc.mtx);
}

/* Worker-side barrier after a task's mpeg2_slice() has fully completed
 * (pixels written) but before the slot is marked done. Works for native
 * tasks, which have no row shim. Shares the hold/release handshake with
 * the row-shim hold so the test watchdog can use the same wait API. */
static void sw_tc_task_barrier(sw_task_t * t)
{
	struct timespec ts;

	pthread_mutex_lock(&sw_tc.mtx);
	if (!sw_tc.task_armed || sw_tc.task_hold_pic != t->pic_ord ||
	    sw_tc.task_hold_code != (unsigned int) t->code) {
		pthread_mutex_unlock(&sw_tc.mtx);
		return;
	}
	sw_tc.holds_entered++;
	sw_tc.hold_active = 1;
	sw_tc.held_hash = 0;
	pthread_cond_broadcast(&sw_tc.cv);

	clock_gettime(CLOCK_REALTIME, &ts);
	ts.tv_sec += 5;
	while (!sw_tc.release)
		pthread_cond_timedwait(&sw_tc.cv, &sw_tc.mtx, &ts);
	sw_tc.hold_active = 0;
	sw_tc.task_armed = 0;
	sw_tc.release = 0;
	pthread_mutex_unlock(&sw_tc.mtx);
}

void sw_test_release(void)
{
	pthread_mutex_lock(&sw_tc.mtx);
	sw_tc.release = 1;
	pthread_cond_broadcast(&sw_tc.cv);
	pthread_mutex_unlock(&sw_tc.mtx);
}

int sw_test_wait_hold(unsigned int timeout_ms)
{
	struct timespec ts;
	int rc = 0;

	pthread_mutex_lock(&sw_tc.mtx);
	clock_gettime(CLOCK_REALTIME, &ts);
	ts.tv_sec += timeout_ms / 1000;
	ts.tv_nsec += (long) (timeout_ms % 1000) * 1000000L;
	if (ts.tv_nsec >= 1000000000L) {
		ts.tv_sec++;
		ts.tv_nsec -= 1000000000L;
	}
	while (!sw_tc.hold_active) {
		if (pthread_cond_timedwait(&sw_tc.cv, &sw_tc.mtx, &ts) == ETIMEDOUT)
			break;
	}
	rc = sw_tc.hold_active;
	pthread_mutex_unlock(&sw_tc.mtx);
	return rc;
}

unsigned int sw_test_wait_pic_done(unsigned int pic_ordinal, unsigned int need,
				   unsigned int timeout_ms)
{
	struct timespec ts;
	unsigned int got;

	pthread_mutex_lock(&sw_tc.mtx);
	clock_gettime(CLOCK_REALTIME, &ts);
	ts.tv_sec += timeout_ms / 1000;
	ts.tv_nsec += (long) (timeout_ms % 1000) * 1000000L;
	if (ts.tv_nsec >= 1000000000L) {
		ts.tv_sec++;
		ts.tv_nsec -= 1000000000L;
	}
	while ((got = sw_tc.pic_completed[pic_ordinal & 63]) < need) {
		if (pthread_cond_timedwait(&sw_tc.cv, &sw_tc.mtx, &ts) == ETIMEDOUT)
			break;
	}
	got = sw_tc.pic_completed[pic_ordinal & 63];
	pthread_mutex_unlock(&sw_tc.mtx);
	return got;
}

void sw_test_snapshot(struct sw_test_stats * out)
{
	pthread_mutex_lock(&sw_tc.mtx);
	out->task_starts = sw_tc.task_starts;
	out->task_finishes = sw_tc.task_finishes;
	out->row_events = sw_tc.row_events;
	out->dispatched = sw_tc.dispatched;
	out->published = sw_tc.published;
	out->cap_waits = sw_tc.cap_waits;
	out->slot_reuses = sw_tc.slot_reuses;
	out->overlap_starts = sw_tc.overlap_starts;
	out->peak_active = sw_tc.peak_active;
	out->peak_occupancy = sw_tc.peak_occupancy;
	out->capacity_slots = sw_tc.capacity_slots;
	out->pools_alive = sw_tc.pools_alive;
	out->pictures_started = sw_tc.pictures_started;
	out->pictures_finished = sw_tc.pictures_finished;
	out->resets = sw_tc.resets;
	out->drain_events = sw_tc.drain_events;
	out->holds_entered = sw_tc.holds_entered;
	out->stripe_peak_bytes = sw_tc.stripe_peak;
	out->held_stripe_hash = sw_tc.held_hash;
	out->hold_entered = sw_tc.hold_active;
	memcpy(out->pic_dispatched, sw_tc.pic_dispatched, sizeof(out->pic_dispatched));
	memcpy(out->pic_completed, sw_tc.pic_completed, sizeof(out->pic_completed));
	pthread_mutex_unlock(&sw_tc.mtx);
}

uint64_t sw_test_held_stripe_hash(void)
{
	uint64_t h;
	pthread_mutex_lock(&sw_tc.mtx);
	h = sw_tc.held_hash;
	pthread_mutex_unlock(&sw_tc.mtx);
	return h;
}

unsigned int sw_test_wait_drain(unsigned int need, unsigned int timeout_ms)
{
	struct timespec ts;
	unsigned long long got;

	pthread_mutex_lock(&sw_tc.mtx);
	clock_gettime(CLOCK_REALTIME, &ts);
	ts.tv_sec += timeout_ms / 1000;
	ts.tv_nsec += (long) (timeout_ms % 1000) * 1000000L;
	if (ts.tv_nsec >= 1000000000L) {
		ts.tv_sec++;
		ts.tv_nsec -= 1000000000L;
	}
	while ((got = sw_tc.drain_events) < need) {
		if (pthread_cond_timedwait(&sw_tc.cv, &sw_tc.mtx, &ts) == ETIMEDOUT)
			break;
	}
	got = sw_tc.drain_events;
	pthread_mutex_unlock(&sw_tc.mtx);
	return (unsigned int) got;
}

unsigned int sw_test_wait_dispatched(unsigned int need, unsigned int timeout_ms)
{
	struct timespec ts;
	unsigned long long got;

	pthread_mutex_lock(&sw_tc.mtx);
	clock_gettime(CLOCK_REALTIME, &ts);
	ts.tv_sec += timeout_ms / 1000;
	ts.tv_nsec += (long) (timeout_ms % 1000) * 1000000L;
	if (ts.tv_nsec >= 1000000000L) {
		ts.tv_sec++;
		ts.tv_nsec -= 1000000000L;
	}
	while ((got = sw_tc.dispatched) < need) {
		if (pthread_cond_timedwait(&sw_tc.cv, &sw_tc.mtx, &ts) == ETIMEDOUT)
			break;
	}
	got = sw_tc.dispatched;
	pthread_mutex_unlock(&sw_tc.mtx);
	return (unsigned int) got;
}

void sw_test_force_create_fail(unsigned int nth_create)
{
	pthread_mutex_lock(&sw_tc.mtx);
	sw_tc.create_fail_at = nth_create;
	pthread_mutex_unlock(&sw_tc.mtx);
}

unsigned int sw_test_pools_alive(void)
{
	unsigned int n;
	pthread_mutex_lock(&sw_tc.mtx);
	n = sw_tc.pools_alive;
	pthread_mutex_unlock(&sw_tc.mtx);
	return n;
}

/* Hooks called from the pool machinery. */
static void sw_tc_pool_born(slice_pool_t * p)
{
	pthread_mutex_lock(&sw_tc.mtx);
	sw_tc.pools_alive++;
	sw_tc.capacity_slots = p->nslots;
	pthread_mutex_unlock(&sw_tc.mtx);
}

static void sw_tc_pool_dead(void)
{
	pthread_mutex_lock(&sw_tc.mtx);
	if (sw_tc.pools_alive)
		sw_tc.pools_alive--;
	pthread_mutex_unlock(&sw_tc.mtx);
}

static void sw_tc_picture_start(void)
{
	pthread_mutex_lock(&sw_tc.mtx);
	sw_tc.pictures_started++;
	pthread_mutex_unlock(&sw_tc.mtx);
}

static void sw_tc_picture_finish(void)
{
	pthread_mutex_lock(&sw_tc.mtx);
	sw_tc.pictures_finished++;
	pthread_cond_broadcast(&sw_tc.cv);
	pthread_mutex_unlock(&sw_tc.mtx);
}

static void sw_tc_dispatch(sw_task_t * t)
{
	pthread_mutex_lock(&sw_tc.mtx);
	sw_tc.dispatched++;
	sw_tc.pic_dispatched[t->pic_ord & 63]++;
	pthread_mutex_unlock(&sw_tc.mtx);
}

static void sw_tc_task_start(unsigned int active)
{
	pthread_mutex_lock(&sw_tc.mtx);
	sw_tc.task_starts++;
	if (active >= 2)
		sw_tc.overlap_starts++;
	if (active > sw_tc.peak_active)
		sw_tc.peak_active = active;
	pthread_mutex_unlock(&sw_tc.mtx);
}

static void sw_tc_task_done(sw_task_t * t)
{
	pthread_mutex_lock(&sw_tc.mtx);
	sw_tc.task_finishes++;
	sw_tc.pic_completed[t->pic_ord & 63]++;
	pthread_cond_broadcast(&sw_tc.cv);
	pthread_mutex_unlock(&sw_tc.mtx);
}

static void sw_tc_publish(void)
{
	pthread_mutex_lock(&sw_tc.mtx);
	sw_tc.published++;
	pthread_mutex_unlock(&sw_tc.mtx);
}

static void sw_tc_cap_wait(void)
{
	pthread_mutex_lock(&sw_tc.mtx);
	sw_tc.cap_waits++;
	pthread_mutex_unlock(&sw_tc.mtx);
}

static void sw_tc_slot_reuse(void)
{
	pthread_mutex_lock(&sw_tc.mtx);
	sw_tc.slot_reuses++;
	pthread_mutex_unlock(&sw_tc.mtx);
}

static void sw_tc_occupancy(unsigned int used, unsigned int cap)
{
	pthread_mutex_lock(&sw_tc.mtx);
	if (used > sw_tc.peak_occupancy)
		sw_tc.peak_occupancy = used;
	sw_tc.capacity_slots = cap;
	pthread_mutex_unlock(&sw_tc.mtx);
}

static void sw_tc_stripes(size_t bytes)
{
	pthread_mutex_lock(&sw_tc.mtx);
	if (bytes > sw_tc.stripe_peak)
		sw_tc.stripe_peak = bytes;
	pthread_mutex_unlock(&sw_tc.mtx);
}

static void sw_tc_reset_event(void)
{
	pthread_mutex_lock(&sw_tc.mtx);
	sw_tc.resets++;
	pthread_cond_broadcast(&sw_tc.cv);
	pthread_mutex_unlock(&sw_tc.mtx);
}

static void sw_tc_drain_event(void)
{
	pthread_mutex_lock(&sw_tc.mtx);
	sw_tc.drain_events++;
	pthread_cond_broadcast(&sw_tc.cv);
	pthread_mutex_unlock(&sw_tc.mtx);
}

static int sw_tc_create_fail(unsigned int i)
{
	int fail;
	pthread_mutex_lock(&sw_tc.mtx);
	fail = (sw_tc.create_fail_at == i);
	pthread_mutex_unlock(&sw_tc.mtx);
	return fail;
}

#else /* !SW_SLICE_WORKERS_TEST */

static void sw_tc_pool_born(slice_pool_t * p) { (void) p; }
static void sw_tc_pool_dead(void) {}
static void sw_tc_picture_start(void) {}
static void sw_tc_picture_finish(void) {}
static void sw_tc_dispatch(sw_task_t * t) { (void) t; }
static void sw_tc_task_start(unsigned int active) { (void) active; }
static void sw_tc_task_done(sw_task_t * t) { (void) t; }
static void sw_tc_task_barrier(sw_task_t * t) { (void) t; }
static void sw_tc_publish(void) {}
static void sw_tc_cap_wait(void) {}
static void sw_tc_slot_reuse(void) {}
static void sw_tc_occupancy(unsigned int used, unsigned int cap) {
	(void) used; (void) cap;
}
static void sw_tc_stripes(size_t bytes) { (void) bytes; }
static void sw_tc_reset_event(void) {}
static void sw_tc_drain_event(void) {}
static int sw_tc_create_fail(unsigned int i) { (void) i; return 0; }

#endif

/* ------------------------------------------------------------------ */
/* pool lifecycle                                                      */
/* ------------------------------------------------------------------ */

void sw_decoder_init(mpeg2dec_t * mpeg2dec)
{
	mpeg2dec->slice_pool = NULL;
	mpeg2dec->slice_workers_cfg = 0;
	mpeg2dec->slice_input_started = 0;
}

static void sw_pool_drain(slice_pool_t * p)
{
	unsigned int i;

	sw_tc_drain_event();
	pthread_mutex_lock(&p->lock);
	p->epoch++;
	p->q_head = p->q_tail = p->q_len = 0;
	for (i = 0; i < p->nslots; i++) {
		sw_task_t * t = &p->slots[i];

		if (t->state == SW_SLOT_QUEUED ||
		    t->state == SW_SLOT_RESERVED)
			t->state = SW_SLOT_FREE;
	}
	while (p->active > 0)
		pthread_cond_wait(&p->done_cv, &p->lock);
	/* Tasks that finished while the drain was in progress are
	 * discarded: their rows must not be published for the reset
	 * picture. */
	for (i = 0; i < p->nslots; i++) {
		sw_task_t * t = &p->slots[i];

		if (t->state == SW_SLOT_DONE ||
		    t->state == SW_SLOT_PUBLISHING)
			t->state = SW_SLOT_FREE;
	}
	p->batch_open = 0;
	p->batch_count = 0;
	p->next_order = 0;
	p->cap_waits = 0;
	pthread_mutex_unlock(&p->lock);
	sw_tc_reset_event();
}

static void sw_pool_destroy(slice_pool_t * p)
{
	unsigned int i;

	/* Drain any running/queued work first so no worker touches decoder
	 * buffers that mpeg2_close/reset are about to release. */
	sw_pool_drain(p);

	pthread_mutex_lock(&p->lock);
	p->shutdown = 1;
	pthread_cond_broadcast(&p->work_cv);
	pthread_mutex_unlock(&p->lock);

	for (i = 0; i < (unsigned int) p->nthreads; i++)
		pthread_join(p->threads[i], NULL);

	for (i = 0; i < p->nslots; i++) {
		sw_task_t * t = &p->slots[i];
		int plane;

		free(t->src);
		for (plane = 0; plane < 3; plane++)
			free(t->stripe[plane]);
	}

	pthread_cond_destroy(&p->work_cv);
	pthread_cond_destroy(&p->done_cv);
	pthread_mutex_destroy(&p->lock);

	sw_tc_pool_dead();
	mpeg2_free(p);
}

static void * sw_worker_main(void * arg)
{
	slice_pool_t * p = (slice_pool_t *) arg;

	for (;;) {
		int idx;
		sw_task_t * t;
		unsigned int active;

		pthread_mutex_lock(&p->lock);
		while (p->q_len == 0 && !p->shutdown)
			pthread_cond_wait(&p->work_cv, &p->lock);
		if (p->shutdown) {
			pthread_mutex_unlock(&p->lock);
			return NULL;
		}

		idx = p->q[p->q_head];
		p->q_head = (p->q_head + 1) % (int) p->nslots;
		p->q_len--;
		t = &p->slots[idx];
		t->state = SW_SLOT_RUNNING;
		p->active++;
		active = p->active;
		pthread_mutex_unlock(&p->lock);

		sw_tc_task_start(active);

		/* Independent bitstream/DCT/motion/DC working state. The
		 * task source and all task-private pixel space are owned
		 * by the slot. */
		mpeg2_slice(&t->dec, t->code, t->src);

		/* Test handshake point: park a completed task before it is
		 * marked done (used by reset/close drain tests). */
#ifdef SW_SLICE_WORKERS_TEST
		sw_tc_task_barrier(t);
#endif

		pthread_mutex_lock(&p->lock);
		t->state = SW_SLOT_DONE;
		p->active--;
		p->completed++;
		pthread_cond_broadcast(&p->done_cv);
		pthread_mutex_unlock(&p->lock);

		sw_tc_task_done(t);
	}
}

static slice_pool_t * sw_pool_create(mpeg2dec_t * d, unsigned int workers)
{
	slice_pool_t * p;
	unsigned int i;

	/* mpeg2_malloc returns 64-byte aligned storage, which keeps the
	 * aligned DCTblock member of the embedded decoder context happy. */
	p = (slice_pool_t *) mpeg2_malloc(sizeof(slice_pool_t),
					  MPEG2_ALLOC_MPEG2DEC);
	if (p == NULL)
		return NULL;
	memset(p, 0, sizeof(*p));

	p->d = d;
	p->workers = workers;
	p->nslots = 2 * workers;
	p->epoch = 1;

	if (pthread_mutex_init(&p->lock, NULL) != 0 ||
	    pthread_cond_init(&p->work_cv, NULL) != 0 ||
	    pthread_cond_init(&p->done_cv, NULL) != 0)
		goto fail_sync;

	for (i = 0; i < p->nslots; i++)
		p->slots[i].state = SW_SLOT_FREE;

	for (i = 0; i < workers; i++) {
		if (sw_tc_create_fail(i + 1))
			goto fail_thread;
		if (pthread_create(&p->threads[i], NULL, sw_worker_main, p) != 0)
			goto fail_thread;
		p->nthreads++;
	}

	sw_tc_pool_born(p);
	return p;

fail_thread:
	pthread_mutex_lock(&p->lock);
	p->shutdown = 1;
	pthread_cond_broadcast(&p->work_cv);
	pthread_mutex_unlock(&p->lock);
	for (i = 0; i < (unsigned int) p->nthreads; i++)
		pthread_join(p->threads[i], NULL);
	for (i = 0; i < p->nslots; i++) {
		free(p->slots[i].src);
		free(p->slots[i].stripe[0]);
		free(p->slots[i].stripe[1]);
		free(p->slots[i].stripe[2]);
	}
	pthread_cond_destroy(&p->work_cv);
	pthread_cond_destroy(&p->done_cv);
	pthread_mutex_destroy(&p->lock);
	mpeg2_free(p);
	return NULL;

fail_sync:
	pthread_cond_destroy(&p->done_cv);
	pthread_cond_destroy(&p->work_cv);
	pthread_mutex_destroy(&p->lock);
	mpeg2_free(p);
	return NULL;
}

static int sw_configure(mpeg2dec_t * d, unsigned int workers)
{
	slice_pool_t * old = d->slice_pool;

	if (workers == d->slice_workers_cfg)
		return 0;

	if (workers == 0) {
		if (old != NULL)
			sw_pool_destroy(old);
		d->slice_pool = NULL;
		d->slice_workers_cfg = 0;
		return 0;
	}

	/* Build the new pool before tearing down the old one so a thread
	 * start failure leaves the previous configuration and pool fully
	 * usable and never leaves a half-initialized pool behind. */
	slice_pool_t * np = sw_pool_create(d, workers);
	if (np == NULL)
		return -3;

	if (old != NULL)
		sw_pool_destroy(old);
	d->slice_pool = np;
	d->slice_workers_cfg = workers;
	return 0;
}

int mpeg2_set_slice_workers(mpeg2dec_t * mpeg2dec, unsigned int workers)
{
	if (mpeg2dec == NULL)
		return -1;
	if (workers > SW_MAX_WORKERS)
		return -1;
	if (mpeg2dec->slice_input_started)
		return -2;
	return sw_configure(mpeg2dec, workers);
}

unsigned int mpeg2_get_slice_workers(const mpeg2dec_t * mpeg2dec)
{
	if (mpeg2dec == NULL)
		return 0;
	return mpeg2dec->slice_workers_cfg;
}

/* ------------------------------------------------------------------ */
/* parser-thread scheduling and ordered publishing                     */
/* ------------------------------------------------------------------ */

static void sw_pump(slice_pool_t * p, int block);

void sw_on_reset(mpeg2dec_t * mpeg2dec, int full_reset)
{
	slice_pool_t * p = mpeg2dec->slice_pool;

	if (p != NULL)
		sw_pool_drain(p);
	if (full_reset)
		mpeg2dec->slice_input_started = 0;
}

void sw_on_close(mpeg2dec_t * mpeg2dec)
{
	slice_pool_t * p = mpeg2dec->slice_pool;

	if (p != NULL) {
		sw_pool_destroy(p);
		mpeg2dec->slice_pool = NULL;
	}
}

/* The supported parallel scope: normal progressive MPEG-2, fixed-size
 * 8-bit 4:2:0 frame pictures with I/P/B coding. Everything else keeps
 * the original synchronous slice path. The one-slice-per-macroblock-row
 * organization is guaranteed by the caller for the parallel path. */
static int sw_profile_supported(const mpeg2dec_t * d)
{
	const mpeg2_decoder_t * dec = &d->decoder;
	const mpeg2_picture_t * pic = d->picture;

	if (dec->mpeg1)
		return 0;
	if (dec->chroma_format != 0)		/* 4:2:0 only */
		return 0;
	if (dec->picture_structure != FRAME_PICTURE)
		return 0;			/* no field pictures yet */
	if (dec->vertical_position_extension)
		return 0;
	if (dec->coding_type != I_TYPE &&
	    dec->coding_type != P_TYPE &&
	    dec->coding_type != B_TYPE)
		return 0;			/* D_TYPE / unknown */
	if (pic == NULL || !(pic->flags & PIC_FLAG_PROGRESSIVE_FRAME))
		return 0;
	if (!(d->sequence.flags & SEQ_FLAG_PROGRESSIVE_SEQUENCE))
		return 0;
	if (dec->width <= 0 || dec->height <= 0 ||
	    (dec->width & 15) || (dec->height & 15))
		return 0;
	if (dec->stride_frame < dec->width)
		return 0;
	return 1;
}

void sw_picture_start(mpeg2dec_t * mpeg2dec)
{
	slice_pool_t * p = mpeg2dec->slice_pool;

	if (p == NULL)
		return;

	pthread_mutex_lock(&p->lock);
	p->pic_ord = p->pic_seq++;
	p->batch_open = 1;
	p->batch_parallel = sw_profile_supported(mpeg2dec);
	p->batch_convert = (mpeg2dec->decoder.convert != NULL);
	p->batch_count = 0;
	p->next_order = 0;
	pthread_mutex_unlock(&p->lock);

	sw_tc_picture_start();
}

/* Internal row sink: runs on a worker but only records the publish
 * arguments. The caller's mpeg2_convert copy callback is never invoked
 * from a worker thread. */
static void sw_row_shim(void * convert_id, uint8_t * const * src,
			unsigned int v_offset)
{
	sw_task_t * t = (sw_task_t *) convert_id;

	t->pub_src[0] = src[0];
	t->pub_src[1] = src[1];
	t->pub_src[2] = src[2];
	t->pub_v = v_offset;
	t->shim_called = 1;

#ifdef SW_SLICE_WORKERS_TEST
	sw_tc_row(t);
#endif
}

/* Make sure the slot owns a private one-MB-row stripe per plane. The
 * extra pixel space grows only with the slot's row stripe, never with a
 * full picture and never per worker beyond the slot cap. */
static int sw_ensure_stripes(sw_task_t * t, const mpeg2_decoder_t * dec,
			    slice_pool_t * p)
{
	size_t sizes[3];
	int plane;
	unsigned int i;

	sizes[0] = (size_t) dec->stride * SW_ROW_LUMA_LINES;
	sizes[1] = (size_t) dec->uv_stride * SW_ROW_CHROMA_LINES;
	sizes[2] = sizes[1];

	for (plane = 0; plane < 3; plane++) {
		size_t need = sizes[plane] + SW_SLICE_PAD;

		if (t->stripe_cap[plane] < need) {
			uint8_t * nb = (uint8_t *) malloc(need);
			if (nb == NULL)
				return -1;
			free(t->stripe[plane]);
			t->stripe[plane] = nb;
			t->stripe_cap[plane] = need;
			t->stripe_used[plane] = sizes[plane];
		}
	}
	/* Actual allocated row-stripe footprint across all slots (the
	 * allocations persist for the pool's life; this is the high-water
	 * of the extra per-slot stripe pixel space). */
	p->stripe_bytes = 0;
	for (i = 0; i < p->nslots; i++)
		for (plane = 0; plane < 3; plane++)
			p->stripe_bytes += p->slots[i].stripe_used[plane];
	sw_tc_stripes(p->stripe_bytes);
	return 0;
}

static sw_task_t * sw_acquire_slot(slice_pool_t * p)
{
	for (;;) {
		unsigned int i;

		pthread_mutex_lock(&p->lock);
		for (i = 0; i < p->nslots; i++) {
			if (p->slots[i].state == SW_SLOT_FREE) {
				sw_task_t * t = &p->slots[i];
				t->state = SW_SLOT_RESERVED;
				if (t->ever_used)
					sw_tc_slot_reuse();
				pthread_mutex_unlock(&p->lock);
				return t;
			}
		}
		pthread_mutex_unlock(&p->lock);

		/* All slots are live: the parser waits and publishes the
		 * ready ordered stripes, which frees slots. Input chunk
		 * assembly/consumption order is unaffected. */
		sw_tc_cap_wait();
		p->cap_waits++;
		sw_pump(p, 1);
	}
}

/* Find the task carrying the next publish order for the current batch. */
static sw_task_t * sw_cursor_task_locked(slice_pool_t * p)
{
	unsigned int i;

	for (i = 0; i < p->nslots; i++) {
		sw_task_t * t = &p->slots[i];

		if (t->state != SW_SLOT_FREE &&
		    t->pic_ord == p->pic_ord &&
		    t->order == p->next_order)
			return t;
	}
	return NULL;
}

/* Publish contiguous completed rows in order on the parser thread.
 * With block != 0, wait for the cursor task to finish. Returns once the
 * whole dispatched batch has been published (block) or the cursor is not
 * ready (non-block). */
static void sw_pump(slice_pool_t * p, int block)
{
	for (;;) {
		sw_task_t * t;
		void (*copy_fn) (void *, uint8_t * const *, unsigned int);
		void * convert_id;
		uint8_t * src[3];
		unsigned int v;
		int do_callback;

		pthread_mutex_lock(&p->lock);
		if (p->next_order >= p->batch_count) {
			pthread_mutex_unlock(&p->lock);
			return;
		}
		t = sw_cursor_task_locked(p);
		if (t == NULL) {
			pthread_mutex_unlock(&p->lock);
			return;
		}
		if (t->state != SW_SLOT_DONE) {
			if (!block) {
				pthread_mutex_unlock(&p->lock);
				return;
			}
			while (t->state != SW_SLOT_DONE && !p->shutdown)
				pthread_cond_wait(&p->done_cv, &p->lock);
			if (p->shutdown) {
				pthread_mutex_unlock(&p->lock);
				return;
			}
		}

		/* Snapshot the callback arguments; the actual callback
		 * runs without the pool lock. */
		copy_fn = p->d->decoder.convert;
		convert_id = p->d->decoder.convert_id;
		src[0] = t->pub_src[0];
		src[1] = t->pub_src[1];
		src[2] = t->pub_src[2];
		v = t->pub_v;
		do_callback = p->batch_convert && t->shim_called &&
			      copy_fn != NULL &&
			      src[0] != NULL && src[1] != NULL && src[2] != NULL;
		t->state = SW_SLOT_PUBLISHING;
		pthread_mutex_unlock(&p->lock);

		if (do_callback)
			copy_fn(convert_id, src, v);

		pthread_mutex_lock(&p->lock);
		t->state = SW_SLOT_FREE;
		t->ever_used = 1;
		p->next_order++;
		p->published++;
		pthread_cond_broadcast(&p->done_cv);
		pthread_mutex_unlock(&p->lock);

		sw_tc_publish();
	}
}

void sw_slice_dispatch(mpeg2dec_t * mpeg2dec, int code,
		       const uint8_t * chunk)
{
	slice_pool_t * p = mpeg2dec->slice_pool;
	sw_task_t * t;
	size_t chunk_len;
	size_t need;
	unsigned int used;
	int i;

	if (p == NULL || !p->batch_open || !p->batch_parallel) {
		/* Original synchronous path: the convert callback (if any)
		 * fires inside mpeg2_slice() on this thread. */
		mpeg2_slice(&mpeg2dec->decoder, code, chunk);
		return;
	}

	/* The slice chunk may have been assembled across several
	 * copy_chunk() calls (when STATE_BUFFER returned mid-slice), so its
	 * full extent is chunk_start .. chunk_ptr, not the last copy's
	 * return value. Snapshot all of it: chunk_buffer is reused by the
	 * parser and the caller input buffer may be recycled. */
	chunk_len = (size_t) (mpeg2dec->chunk_ptr - mpeg2dec->chunk_start);

	t = sw_acquire_slot(p);

	/* Snapshot the picture/slice configuration into the task context.
	 * This copies the inline quantizer prescale tables as well; the
	 * slot's per-slice state (bitstream, DCT, DC predictors, motion
	 * vectors, dest pointers) is then (re)initialized by
	 * mpeg2_slice()/slice_init() on the worker. */
	t->dec = mpeg2dec->decoder;
	t->code = code;
	t->pic_ord = p->pic_ord;
	t->shim_called = 0;
	t->pub_src[0] = t->pub_src[1] = t->pub_src[2] = NULL;
	t->pub_v = 0;

	/* Private source copy: the parser reuses chunk_buffer and the
	 * caller's input buffer can be recycled after mpeg2_buffer. */
	need = chunk_len + SW_SLICE_PAD;
	if (t->src_cap < need) {
		uint8_t * nb = (uint8_t *) malloc(need);
		if (nb == NULL) {
			/* Allocation failure: fall back to synchronous
			 * decoding of this slice on the parser thread. The
			 * slot is returned to the free pool. */
			pthread_mutex_lock(&p->lock);
			t->state = SW_SLOT_FREE;
			pthread_mutex_unlock(&p->lock);
			mpeg2_slice(&mpeg2dec->decoder, code, chunk);
			return;
		}
		free(t->src);
		t->src = nb;
		t->src_cap = need;
	}
	memcpy(t->src, chunk, chunk_len);
	memset(t->src + chunk_len, 0, SW_SLICE_PAD);

	if (mpeg2dec->decoder.convert != NULL &&
	    mpeg2dec->decoder.coding_type == B_TYPE) {
		/* Convert + B: route the task at the slot-private short
		 * stripe and record publish arguments through the shim. */
		if (sw_ensure_stripes(t, &mpeg2dec->decoder, p) != 0) {
			pthread_mutex_lock(&p->lock);
			t->state = SW_SLOT_FREE;
			pthread_mutex_unlock(&p->lock);
			mpeg2_slice(&mpeg2dec->decoder, code, chunk);
			return;
		}
		t->dec.picture_dest[0] = t->stripe[0];
		t->dec.picture_dest[1] = t->stripe[1];
		t->dec.picture_dest[2] = t->stripe[2];
		t->dec.convert = sw_row_shim;
		t->dec.convert_id = t;
	} else if (mpeg2dec->decoder.convert != NULL) {
		/* Convert + I/P: disjoint bands of the shared full-frame
		 * YUV reference temp; record arguments via the shim. */
		t->dec.convert = sw_row_shim;
		t->dec.convert_id = t;
	} else {
		/* Native output: write the shared fbuf row band directly;
		 * no callback and no shim. */
		t->dec.convert = NULL;
		t->dec.convert_id = NULL;
	}

	/* The task is fully prepared; reserve its place in publish order. */
	t->order = p->batch_count;
	p->batch_count++;

	pthread_mutex_lock(&p->lock);
	t->state = SW_SLOT_QUEUED;
	p->q[p->q_tail] = (int) (t - p->slots);
	p->q_tail = (p->q_tail + 1) % (int) p->nslots;
	p->q_len++;
	p->dispatched++;
	used = 0;
	for (i = 0; i < (int) p->nslots; i++)
		if (p->slots[i].state != SW_SLOT_FREE)
			used++;
	if (used > p->peak_occ)
		p->peak_occ = used;
	sw_tc_occupancy(used, p->nslots);
	pthread_cond_signal(&p->work_cv);
	pthread_mutex_unlock(&p->lock);

	sw_tc_dispatch(t);

	/* Publish any rows that are already ready, in order, on the
	 * parser thread. */
	sw_pump(p, 0);
}

void sw_picture_finish(mpeg2dec_t * mpeg2dec)
{
	slice_pool_t * p = mpeg2dec->slice_pool;

	if (p == NULL || !p->batch_open)
		return;

	if (p->batch_parallel) {
		/* Drain every task of this picture and publish all rows
		 * in order before the parser crosses the picture boundary. */
		sw_pump(p, 1);
	}

	pthread_mutex_lock(&p->lock);
	p->batch_open = 0;
	pthread_mutex_unlock(&p->lock);

	sw_tc_picture_finish();
}
