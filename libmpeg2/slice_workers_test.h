/*
 * slice_workers_test.h - read-only observation points and bounded
 * scheduling handshakes for tests/slice_workers_cases.c.
 *
 * These symbols are only compiled into libmpeg2_local.a when the test
 * build defines SW_SLICE_WORKERS_TEST (see repro/CMakeLists.txt). They are
 * not part of the public mpeg2.h API and ordinary library builds never
 * expose them. The handshake waits are bounded and always released by the
 * test's watchdog thread or by a timeout, so a stalled test cannot hang
 * the decoder.
 */

#ifndef LIBMPEG2_SLICE_WORKERS_TEST_H
#define LIBMPEG2_SLICE_WORKERS_TEST_H

#include <stddef.h>
#include <stdint.h>

struct sw_test_stats {
	unsigned long long task_starts;		/* worker tasks started */
	unsigned long long task_finishes;	/* worker tasks finished */
	unsigned long long row_events;		/* per-row publish shim hits */
	unsigned long long dispatched;		/* slices dispatched to pools */
	unsigned long long published;		/* rows published on parse thread */
	unsigned long long cap_waits;		/* times parse waited for a slot */
	unsigned long long slot_reuses;		/* slots recycled after publish */
	unsigned long long overlap_starts;	/* tasks starting while another runs */
	unsigned int peak_active;		/* max concurrently running tasks */
	unsigned int peak_occupancy;		/* max slots used (queued+running+done) */
	unsigned int capacity_slots;		/* configured slot count (2*workers) */
	unsigned int pools_alive;		/* live pools */
	unsigned long long pictures_started;
	unsigned long long pictures_finished;
	unsigned long long resets;
	unsigned long long drain_events;
	unsigned long long holds_entered;
	size_t stripe_peak_bytes;		/* high-water of per-slot row stripes */
	uint64_t held_stripe_hash;		/* hash of the stripe held at handshake */
	int hold_entered;			/* a handshake is currently entered */
	unsigned int pic_dispatched[64];	/* tasks dispatched per picture ordinal */
	unsigned int pic_completed[64];		/* tasks completed per picture ordinal */
};

/* Reset all observation counters and disable any armed handshake /
 * create failure injection. Call before each isolated test run. */
void sw_test_reset (void);

/* Arm a one-shot handshake that blocks the worker executing the row-shim
 * of picture ordinal pic_ordinal (0-based, per pool lifetime) and slice
 * code row_code (the MPEG slice start code, e.g. 1 for the first row). */
void sw_test_arm_hold (unsigned int pic_ordinal, unsigned int row_code);

/* Arm a one-shot handshake that blocks a worker task immediately after
 * its slice has been fully decoded (works for native output too). */
void sw_test_arm_task_hold (unsigned int pic_ordinal, unsigned int slice_code);

/* Release an armed handshake (also disarms it). */
void sw_test_release (void);

/* Wait (bounded) until a worker enters the armed handshake. Returns 1 if
 * the hold was entered, 0 on timeout. Intended for a watchdog thread. */
int sw_test_wait_hold (unsigned int timeout_ms);

/* Wait (bounded) until at least need task completions have been recorded
 * for pic_ordinal. Returns the completion count reached. */
unsigned int sw_test_wait_pic_done (unsigned int pic_ordinal,
				    unsigned int need,
				    unsigned int timeout_ms);

/* Wait (bounded) until at least need pool drain/reset entries have been
 * entered (used to synchronize a watchdog releaser with mpeg2_reset/
 * mpeg2_close while a task is still held). */
unsigned int sw_test_wait_drain (unsigned int need, unsigned int timeout_ms);

/* Wait (bounded) until at least need slice tasks have been dispatched. */
unsigned int sw_test_wait_dispatched (unsigned int need,
				       unsigned int timeout_ms);

/* Snapshot the global observation state. */
void sw_test_snapshot (struct sw_test_stats * out);

/* Hash of the row stripe/band captured at the last handshake entry. */
uint64_t sw_test_held_stripe_hash (void);

/* Force the n-th pthread_create() of the next pool creation to fail
 * (1-based; 0 disables injection). Used to verify -3 handling. */
void sw_test_force_create_fail (unsigned int nth_create);

/* Number of currently live worker pools. */
unsigned int sw_test_pools_alive (void);

#endif /* LIBMPEG2_SLICE_WORKERS_TEST_H */
