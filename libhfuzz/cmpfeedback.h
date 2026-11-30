/*
 *
 * honggfuzz - integer comparison feedback profiles
 * ---------------------------------------------------
 *
 * A bounded, shared-memory-safe store of integer-comparison progress.
 *
 * Each observed comparison is keyed by the full program counter and the operand
 * width (1, 2, 4 or 8 bytes) and records two coordinates:
 *
 *   bits  = width*8 - popcount(a xor b)        - how many operand bits match
 *   close = width*8 - bit_length(|a - b|)       - how close the values are
 *
 * The two coordinates are intentionally kept as separate, mutually
 * non-dominating progress signals: an input that wins on bit similarity may
 * lose on numeric closeness and vice versa. A point dominates another only
 * when both of its coordinates are greater than or equal.
 *
 * The type is complete (callers can allocate one with sizeof) and contains no
 * process-local pointers, so it is safe to place in mmap()'d shared memory.
 * Only C standard and POSIX facilities are used by the implementation.
 *
 */

#ifndef _HF_LIBHFUZZ_CMPFEEDBACK_H_
#define _HF_LIBHFUZZ_CMPFEEDBACK_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Fixed upper bound on the number of distinct (PC, width) keys one profile can
 * hold. The contract requires at least 128; this is the actual bound.
 */
#define HF_CMP_PROFILE_KEY_CAP 128U

/*
 * Fixed upper bound on the number of mutually non-dominated points retained
 * per key. widths are <= 8 bytes, so both coordinates fit in [0, 64].
 */
#define HF_CMP_PROFILE_PT_CAP 66U

/* A single observed (bits, close) tradeoff. */
typedef struct {
    uint8_t bits;
    uint8_t close;
} hf_cmp_point_t;

/* One comparison site: the full PC, its operand width and its live frontier. */
typedef struct {
    uintptr_t      pc;
    uint8_t        width;
    uint8_t        count;
    hf_cmp_point_t points[HF_CMP_PROFILE_PT_CAP];
} hf_cmp_entry_t;

/*
 * Bounded comparison profile. An all-zero object is an empty, valid profile,
 * which makes zero-initialized shared memory usable without extra setup.
 */
typedef struct {
    /* Process-local spinlock; 0 means unlocked, so zero-init is an empty profile. */
    uint32_t       lock;
    uint32_t       keyCount;
    uint32_t       overflow;
    hf_cmp_entry_t entries[HF_CMP_PROFILE_KEY_CAP];
} hf_cmp_profile;

/*
 * Reset a profile to the empty, non-overflowed state.
 *
 * Requires exclusive access to the profile (no concurrent observer or merger).
 * Clears every key and latches overflow off.
 */
void hfCmpInit(hf_cmp_profile* p);

/*
 * Record one unsigned integer comparison.
 *
 * width is the operand width in bytes and must be one of 1, 2, 4 or 8. The
 * operands are masked to that width. Returns true for every accepted
 * observation, including one that is dominated by a point already stored.
 * Returns false (without touching any other key) and latches the overflow/
 * error flag when width is unsupported or no free key slot exists for a new
 * key. Thread-safe within a process; performs no heap allocation and never
 * derives a key from the previously observed comparison site.
 */
bool hfCmpObserve(hf_cmp_profile* p, uintptr_t pc, unsigned width, uint64_t a, uint64_t b);

/*
 * Merge the attained (non-dominated) region of sample into history.
 *
 * Requires exclusive access to history and a quiescent (no longer written)
 * sample. sample is never modified. Returns the number of distinct keys whose
 * region expanded, including keys seen for the first time; merging an already
 * covered sample again returns 0. Returns -1 and leaves history byte-for-byte
 * unchanged when either profile is overflowed, when the union of their keys
 * would exceed the capacity, or on a null/aliased argument. The two profiles
 * must be distinct objects.
 */
int hfCmpMerge(hf_cmp_profile* history, const hf_cmp_profile* sample);

/*
 * True when at least one stored point for (pc, width) dominates the requested
 * (bits, close) pair, i.e. a single observed point covers both coordinates at
 * once. False when the key is absent, the pair is not jointly covered, or the
 * width is unsupported.
 */
bool hfCmpHas(const hf_cmp_profile* p, uintptr_t pc, unsigned width, unsigned bits, unsigned close);

/* True once the profile has latched an overflow or an invalid-width error. */
bool hfCmpOverflow(const hf_cmp_profile* p);

#ifdef __cplusplus
}
#endif

#endif /* ifndef _HF_LIBHFUZZ_CMPFEEDBACK_H_ */
