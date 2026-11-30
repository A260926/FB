/*
 *
 * honggfuzz - integer comparison feedback profiles
 * ---------------------------------------------------
 *
 */

#include "cmpfeedback.h"

#include <stddef.h>
#include <stdint.h>

#include "honggfuzz.h"
#include "libhfcommon/util.h"

/* Supported unsigned operand widths, in bytes. */
static const unsigned hfCmpWidths[] = {1U, 2U, 4U, 8U};

static bool hfCmpWidthValid(unsigned width) {
    for (size_t i = 0; i < sizeof(hfCmpWidths) / sizeof(hfCmpWidths[0]); i++) {
        if (hfCmpWidths[i] == width) {
            return true;
        }
    }
    return false;
}

static unsigned hfCmpBitLength(uint64_t v) {
    /* bit_length(0) is defined as 0 by the contract. */
    return v ? (unsigned)(64 - __builtin_clzll(v)) : 0U;
}

static void hfCmpSpinLock(uint32_t* lock) {
    while (__atomic_test_and_set(lock, __ATOMIC_ACQUIRE)) {
        __asm__ __volatile__("" ::: "memory");
    }
}

static void hfCmpSpinUnlock(uint32_t* lock) {
    __atomic_clear(lock, __ATOMIC_RELEASE);
}

void hfCmpInit(hf_cmp_profile* p) {
    if (p == NULL) {
        return;
    }
    /*
     * Exclusive access is a caller guarantee, so no locking here. The lock word
     * is part of the cleared bytes: acquiring it first would deadlock on an
     * uninitialized (e.g. stack) profile whose lock contains garbage. Zeroing
     * every byte also clears every key and the latched overflow flag and leaves
     * the spinlock unlocked.
     */
    __builtin_memset(p, 0, sizeof(*p));
}

bool hfCmpOverflow(const hf_cmp_profile* p) {
    return (p != NULL && __atomic_load_n(&p->overflow, __ATOMIC_RELAXED) != 0);
}

static hf_cmp_entry_t* hfCmpFindEntry(hf_cmp_profile* p, uintptr_t pc, unsigned width) {
    uint32_t n = __atomic_load_n(&p->keyCount, __ATOMIC_RELAXED);
    for (uint32_t i = 0; i < n; i++) {
        hf_cmp_entry_t* e = &p->entries[i];
        if (e->pc == pc && e->width == width) {
            return e;
        }
    }
    return NULL;
}

/*
 * Insert one genuinely observed point. Returns true if the key's attained
 * region grew. Only real points are ever stored: the per-coordinate maxima of
 * two different observations are never combined into a synthetic point.
 */
static bool hfCmpInsertPoint(hf_cmp_entry_t* e, unsigned bits, unsigned close) {
    for (unsigned i = 0; i < e->count; i++) {
        /* An existing point already dominates the new one. */
        if (e->points[i].bits >= bits && e->points[i].close >= close) {
            return false;
        }
    }

    /* Drop the points the new observation dominates, keeping the frontier tight. */
    unsigned kept = 0;
    for (unsigned i = 0; i < e->count; i++) {
        if (!(bits >= e->points[i].bits && close >= e->points[i].close)) {
            e->points[kept++] = e->points[i];
        }
    }
    e->points[kept].bits  = (uint8_t)bits;
    e->points[kept].close = (uint8_t)close;
    e->count              = (uint8_t)(kept + 1U);
    return true;
}

bool hfCmpObserve(hf_cmp_profile* p, uintptr_t pc, unsigned width, uint64_t a, uint64_t b) {
    if (p == NULL) {
        return false;
    }
    if (!hfCmpWidthValid(width)) {
        __atomic_store_n(&p->overflow, 1U, __ATOMIC_RELAXED);
        return false;
    }

    const unsigned w    = width * 8U;
    const uint64_t mask = (width == sizeof(uint64_t)) ? UINT64_MAX : ((1ULL << w) - 1ULL);
    a &= mask;
    b &= mask;

    const unsigned bits = w - (unsigned)__builtin_popcountll(a ^ b);
    const uint64_t d    = (a >= b) ? (a - b) : (b - a);
    const unsigned close = w - hfCmpBitLength(d);

    hfCmpSpinLock(&p->lock);

    hf_cmp_entry_t* e = hfCmpFindEntry(p, pc, width);
    if (e == NULL) {
        uint32_t keyCount = __atomic_load_n(&p->keyCount, __ATOMIC_RELAXED);
        if (keyCount >= HF_CMP_PROFILE_KEY_CAP) {
            /* Capacity exhausted: keep every retained key untouched. */
            __atomic_store_n(&p->overflow, 1U, __ATOMIC_RELAXED);
            hfCmpSpinUnlock(&p->lock);
            return false;
        }
        e        = &p->entries[keyCount];
        e->pc    = pc;
        e->width = (uint8_t)width;
        e->count = 0;
        __atomic_store_n(&p->keyCount, keyCount + 1U, __ATOMIC_RELEASE);
    }

    hfCmpInsertPoint(e, bits, close);
    hfCmpSpinUnlock(&p->lock);
    return true;
}

bool hfCmpHas(const hf_cmp_profile* p, uintptr_t pc, unsigned width, unsigned bits, unsigned close) {
    if (p == NULL || !hfCmpWidthValid(width)) {
        return false;
    }

    uint32_t n = __atomic_load_n(&p->keyCount, __ATOMIC_RELAXED);
    for (uint32_t i = 0; i < n; i++) {
        const hf_cmp_entry_t* e = &p->entries[i];
        if (e->pc != pc || e->width != width) {
            continue;
        }
        /* Joint coverage: one real observed point must dominate both asks. */
        for (unsigned j = 0; j < e->count; j++) {
            if (e->points[j].bits >= bits && e->points[j].close >= close) {
                return true;
            }
        }
        return false;
    }
    return false;
}

/* Merge the points of src into dst; both describe the same key. */
static bool hfCmpMergeEntry(hf_cmp_entry_t* dst, const hf_cmp_entry_t* src) {
    hf_cmp_point_t merged[HF_CMP_PROFILE_PT_CAP];
    unsigned       m = dst->count;

    for (unsigned i = 0; i < m; i++) {
        merged[i] = dst->points[i];
    }

    bool expanded = false;
    for (unsigned i = 0; i < src->count; i++) {
        unsigned bits  = src->points[i].bits;
        unsigned close = src->points[i].close;

        bool dominated = false;
        for (unsigned j = 0; j < m; j++) {
            if (merged[j].bits >= bits && merged[j].close >= close) {
                dominated = true;
                break;
            }
        }
        if (dominated) {
            continue;
        }

        unsigned kept = 0;
        for (unsigned j = 0; j < m; j++) {
            if (!(bits >= merged[j].bits && close >= merged[j].close)) {
                merged[kept++] = merged[j];
            }
        }
        merged[kept].bits  = (uint8_t)bits;
        merged[kept].close = (uint8_t)close;
        m                  = kept + 1U;
        expanded           = true;
    }

    if (expanded) {
        for (unsigned i = 0; i < m; i++) {
            dst->points[i] = merged[i];
        }
        dst->count = (uint8_t)m;
    }
    return expanded;
}

int hfCmpMerge(hf_cmp_profile* history, const hf_cmp_profile* sample) {
    /* Null arguments and self-merge are rejected. */
    if (history == NULL || sample == NULL || history == sample) {
        return -1;
    }
    if (__atomic_load_n(&history->overflow, __ATOMIC_RELAXED) ||
        __atomic_load_n(&sample->overflow, __ATOMIC_RELAXED)) {
        return -1;
    }

    /*
     * Plan the whole merge before touching history, so a capacity failure leaves
     * it byte-for-byte unchanged. match[i] is the history entry index for sample
     * entry i, or -1 when the key is new. The sample is quiescent and history
     * access is exclusive; the atomic loads still keep the bookkeeping words
     * race-free against lock-free readers.
     */
    const uint32_t sampleKeyCount  = __atomic_load_n(&sample->keyCount, __ATOMIC_ACQUIRE);
    const uint32_t historyKeyCount = __atomic_load_n(&history->keyCount, __ATOMIC_ACQUIRE);
    int32_t        match[HF_CMP_PROFILE_KEY_CAP];
    uint32_t       newKeys = 0;

    for (uint32_t i = 0; i < sampleKeyCount; i++) {
        match[i]      = -1;
        const hf_cmp_entry_t* se = &sample->entries[i];
        for (uint32_t j = 0; j < historyKeyCount; j++) {
            if (history->entries[j].pc == se->pc && history->entries[j].width == se->width) {
                match[i] = (int32_t)j;
                break;
            }
        }
        if (match[i] < 0) {
            newKeys++;
        }
    }

    if ((uint64_t)historyKeyCount + (uint64_t)newKeys > HF_CMP_PROFILE_KEY_CAP) {
        return -1;
    }

    int      expandedKeys  = 0;
    uint32_t historyCount  = historyKeyCount;

    /* Existing keys: grow only when the attained region actually expands. */
    for (uint32_t i = 0; i < sampleKeyCount; i++) {
        if (match[i] >= 0 &&
            hfCmpMergeEntry(&history->entries[match[i]], &sample->entries[i])) {
            expandedKeys++;
        }
    }

    /* New keys: the whole region is attained for the first time. */
    for (uint32_t i = 0; i < sampleKeyCount; i++) {
        if (match[i] < 0) {
            hf_cmp_entry_t* dst = &history->entries[historyCount];
            *dst                = sample->entries[i];
            historyCount++;
            __atomic_store_n(&history->keyCount, historyCount, __ATOMIC_RELEASE);
            expandedKeys++;
        }
    }

    return expandedKeys;
}

int hfCmpFeedbackMerge(feedback_t* global, const feedback_t* local) {
    if (global == NULL || local == NULL) {
        return -1;
    }
    /* Legacy mode: integer comparison novelty keeps flowing through bbMapCmp. */
    if (!ATOMIC_GET(global->cmpProfileEnabled)) {
        return 0;
    }
    /* Enabled mode: only the real profile frontier can produce comparison novelty. */
    return hfCmpMerge(&global->cmpProfile, &local->cmpProfile);
}
