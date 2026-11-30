/*
 * explore_fuzz.c -- libFuzzer-compatible entry point that maps a finite byte
 * string to a legal hc_config / schedule, runs the real explorer, and checks
 * that any reported witness is genuinely replayable with identical slot and
 * generation attribution.
 *
 * It never builds pointers or addresses out of input bytes.  Search resources
 * are capped so a single input cannot blow up.  The fixed driver in the
 * regressions and the fuzzing engine both call LLVMFuzzerTestOneInput.
 */
#include "explore.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define FUZZ_MAX_STEPS_CAP 48u
#define FUZZ_MAX_PREFIXES_CAP 4096u
#define FUZZ_SCHEDULE_CAP 32u

static const uint8_t *
byte_at(const uint8_t *data, size_t size, size_t i)
{
	if (i >= size)
		return NULL;
	return &data[i];
}

/* Map bytes to a legal configuration.  Returns 0 on success, -1 if the
 * config byte-mapping would be invalid (treated as a benign no-op). */
static int
map_config(const uint8_t *data, size_t size, hc_config *c)
{
	unsigned cursor = 0;
	unsigned b;
	const uint8_t *p;

	if (data == NULL || size == 0)
		return -1;

	memset(c, 0, sizeof(*c));

	p = byte_at(data, size, cursor++);
	b = p ? *p : 0;
	c->readers = 1 + (b >> 7);	/* 1 or 2 */

	p = byte_at(data, size, cursor++);
	b = p ? *p : 0;
	c->rounds = 1 + (b >> 7);	/* 1 or 2 */

	p = byte_at(data, size, cursor++);
	b = p ? *p : 0;
	c->republish = b & 1u;
	if (c->rounds == 2)
		c->republish = 1;	/* required by the contract */

	p = byte_at(data, size, cursor++);
	b = p ? *p : 0;
	switch (b % 3u) {
	case 0: c->mode = HC_CORRECT; break;
	case 1: c->mode = HC_SKIP_RECHECK; break;
	default: c->mode = HC_EARLY_CLEAR; break;
	}

	p = byte_at(data, size, cursor++);
	b = p ? *p : 0;
	c->max_steps = 1 + (b % FUZZ_MAX_STEPS_CAP);
	if (c->max_steps < 1)
		c->max_steps = 1;

	p = byte_at(data, size, cursor++);
	b = p ? *p : 0;
	c->max_prefixes = 64u + (uint64_t)b * 16u;	/* at least 64, bounded */
	if (c->max_prefixes == 0)
		c->max_prefixes = 1;
	if (c->max_prefixes > FUZZ_MAX_PREFIXES_CAP)
		c->max_prefixes = FUZZ_MAX_PREFIXES_CAP;

	return 0;
}

int
LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	hc_config c;
	hc_report r, again;
	hc_status st;
	size_t i;

	if (map_config(data, size, &c) != 0)
		return 0;	/* empty input: nothing to explore, benign */

	st = hc_explore(&c, &r);
	if (st == HC_VIOLATION) {
		if (r.witness_len == 0 || r.witness_len > sizeof(r.witness))
			return 1;
		if (hc_replay(&c, r.witness, r.witness_len, &again) != HC_VIOLATION)
			return 1;
		if (again.violation != r.violation ||
		    again.slot != r.slot ||
		    again.expected_generation != r.expected_generation ||
		    again.actual_generation != r.actual_generation)
			return 1;
		if (again.witness_len != r.witness_len)
			return 1;
		/* The witness must be a legal role byte sequence of its length. */
		for (i = 0; i < r.witness_len; i++) {
			if (r.witness[i] > c.readers)
				return 1;
		}
	} else if (st == HC_CLEAN) {
		if (!r.complete)
			return 1;
	} else if (st == HC_LIMIT) {
		if (r.complete)
			return 1;
	} else {
		/* HC_INVALID must only come from an invalid configuration, which
		 * map_config never produces unless size was empty. */
		return 1;
	}

	/* Also replay a bounded, legal-by-construction schedule derived from
	 * the trailing bytes against the same config.  This exercises the
	 * replay path without inventing pointers. */
	if (size > 6) {
		unsigned n = (unsigned)(size - 6);
		uint8_t plan[FUZZ_SCHEDULE_CAP];

		if (n > FUZZ_SCHEDULE_CAP)
			n = FUZZ_SCHEDULE_CAP;
		for (i = 0; i < n; i++)
			plan[i] = (uint8_t)((data[6 + i] % (c.readers + 1)));
		(void)hc_replay(&c, plan, n, &again);
	}

	return 0;
}
