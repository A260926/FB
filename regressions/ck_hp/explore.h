/*
 * Bounded, cooperative-scheduling exploration of the real CK hazard-pointer
 * reclamation algorithm.  The model is sequential consistency over whole
 * CK calls: one byte of a schedule selects one role, and one role step is
 * one indivisible CK operation group.  It deliberately says nothing about
 * weak memory, tearing, or interleaving inside a CK call.
 */
#ifndef HC_EXPLORE_H
#define HC_EXPLORE_H

#include <stddef.h>
#include <stdint.h>

typedef enum { HC_CORRECT, HC_SKIP_RECHECK, HC_EARLY_CLEAR } hc_mode;
typedef enum { HC_CLEAN, HC_VIOLATION, HC_LIMIT, HC_INVALID } hc_status;
typedef enum { HC_NO_ERROR, HC_RECLAIMED, HC_STALE_GENERATION, HC_DOUBLE_DESTROY } hc_violation;

typedef struct {
	unsigned readers;	/* 1 or 2 */
	unsigned rounds;	/* writer cycles: 1 or 2 */
	unsigned republish;	/* 0 or 1; rounds = 2 requires republish = 1 */
	hc_mode mode;
	unsigned max_steps;	/* 1..64, per schedule */
	uint64_t max_prefixes;	/* positive, counting the empty prefix */
} hc_config;

typedef struct {
	uint64_t prefixes, terminals, states, merged;
	int complete;
	hc_violation violation;
	unsigned slot, expected_generation, actual_generation;
	size_t witness_len;
	uint8_t witness[64];
} hc_report;

hc_status hc_explore(const hc_config *, hc_report *);
hc_status hc_replay(const hc_config *, const uint8_t *, size_t, hc_report *);

#endif /* HC_EXPLORE_H */
