/*!
@file dd_subseq.c
@brief Batch subsequence k-nearest-neighbour search (see dd_subseq.h).

The loop is a line-by-line C port of
``SubsequenceSearch.align`` (src/dtaidistance/subsequence/subsequencesearch.py)
for the case ``k is not None``:

- the Keogh lower bound gate with the evolving ``max_dist`` threshold;
- the per-pair DTW kernel (the same ``dtw_distance`` / ``dtw_distance_ndim``
  used by the per-call Python path, so distances are bit-identical);
- the min-heap of ``(-distance, index)`` tuples with its sentinel
  ``(-inf, -1)`` and the exact warm-up / ``heappushpop`` behaviour,
  including the tie rule that keeps later indices when equal distances
  saturate the k-th boundary;
- the final ``sorted((distance, index))`` ordering.

Only per-call scratch memory is used and all of it is freed before returning,
so repeated searches do not accumulate resident memory.

@author DTAI Research Group
@copyright Copyright © 2026 KU Leuven, DTAI Research Group. Apache License, Version 2.0.
*/
#include "dd_subseq.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Min-heap over pairs (neg_distance, index), matching Python tuples   */
/* compared lexicographically (heapq uses the default tuple order).   */
/* ------------------------------------------------------------------ */

typedef struct {
    seq_t neg_dist;  /* -distance, i.e. the first heap key */
    idx_t idx;       /* candidate index (or -1 for the sentinel) */
} SubseqHeapEntry;

static int subseq_heap_less(const SubseqHeapEntry *a, const SubseqHeapEntry *b) {
    if (a->neg_dist < b->neg_dist) {
        return 1;
    }
    if (a->neg_dist > b->neg_dist) {
        return 0;
    }
    return a->idx < b->idx;
}

static void subseq_heap_swap(SubseqHeapEntry *a, SubseqHeapEntry *b) {
    SubseqHeapEntry tmp = *a;
    *a = *b;
    *b = tmp;
}

/* Equivalent to heapq._siftup (sift the root down). */
static void subseq_heap_sift_down(SubseqHeapEntry *heap, idx_t n, idx_t pos) {
    while (1) {
        idx_t left = 2 * pos + 1;
        idx_t right = left + 1;
        idx_t smallest = pos;
        if (left < n && subseq_heap_less(&heap[left], &heap[smallest])) {
            smallest = left;
        }
        if (right < n && subseq_heap_less(&heap[right], &heap[smallest])) {
            smallest = right;
        }
        if (smallest == pos) {
            break;
        }
        subseq_heap_swap(&heap[pos], &heap[smallest]);
        pos = smallest;
    }
}

/* Equivalent to heapq._siftdown (sift the last entry up). */
static void subseq_heap_sift_up(SubseqHeapEntry *heap, idx_t pos) {
    while (pos > 0) {
        idx_t parent = (pos - 1) / 2;
        if (subseq_heap_less(&heap[pos], &heap[parent])) {
            subseq_heap_swap(&heap[pos], &heap[parent]);
            pos = parent;
        } else {
            break;
        }
    }
}

/* Equivalent to heapq.heappush. */
static void subseq_heap_push(SubseqHeapEntry *heap, idx_t *n, SubseqHeapEntry item) {
    heap[*n] = item;
    *n += 1;
    subseq_heap_sift_up(heap, *n - 1);
}

/* Equivalent to heapq.heappushpop with the return value ignored:
   if the root is smaller than the new item, the root is the minimum of
   the union and is evicted (replaced by the new item which is sifted
   down); otherwise the new item itself is the minimum and is discarded. */
static void subseq_heap_pushpop(SubseqHeapEntry *heap, idx_t n, SubseqHeapEntry item) {
    if (n > 0 && subseq_heap_less(&heap[0], &item)) {
        heap[0] = item;
        subseq_heap_sift_down(heap, n, 0);
    }
}

/* Final ordering: sorted((distance, index)) ascending, where
   distance = -neg_dist. The sentinel has neg_dist = -INFINITY and thus
   distance = +INFINITY and sorts last; it is filtered by index == -1. */
static int subseq_final_cmp(const void *a, const void *b) {
    const SubseqHeapEntry *x = (const SubseqHeapEntry *)a;
    const SubseqHeapEntry *y = (const SubseqHeapEntry *)b;
    seq_t dx = -x->neg_dist;
    seq_t dy = -y->neg_dist;
    if (dx < dy) {
        return -1;
    }
    if (dx > dy) {
        return 1;
    }
    if (x->idx < y->idx) {
        return -1;
    }
    if (x->idx > y->idx) {
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Fused Keogh lower bound                                            */
/* ------------------------------------------------------------------ */

/* Same value as ``lb_keogh`` in dd_dtw.c (same band ranges, same
   initialisation of the upper envelope at 0 and lower at +infinity,
   same accumulation order), but the maximum and minimum scans over the
   window are fused into a single pass. The comparisons are exact and
   order-independent, so the returned lower bound is bit-identical. */
static seq_t subseq_lb_keogh_fused(seq_t *s1, idx_t l1, seq_t *s2, idx_t l2,
                                   DTWSettings *settings) {
    if (settings->inner_dist == 1) {
        return lb_keogh_euclidean(s1, l1, s2, l2, settings);
    }
    idx_t window = settings->window;
    if (window == 0) {
        window = MAX(l1, l2);
    }
    idx_t imin_diff = window - 1;
    if (l1 > l2) {
        imin_diff += l1 - l2;
    }
    idx_t imax_diff = window;
    if (l2 > l1) {
        imax_diff += l2 - l1;
    }
    seq_t t = 0;
    for (idx_t i = 0; i < l1; i++) {
        idx_t imin = (i > imin_diff) ? i - imin_diff : 0;
        idx_t imax = i + imax_diff;
        if (imax > l2) {
            imax = l2;
        }
        seq_t ui = 0;
        seq_t li = INFINITY;
        for (idx_t j = imin; j < imax; j++) {
            seq_t v = s2[j];
            if (v > ui) {
                ui = v;
            }
            if (v < li) {
                li = v;
            }
        }
        seq_t ci = s1[i];
        if (ci > ui) {
            seq_t d = ci - ui;
            t += d * d;
        } else if (ci < li) {
            seq_t d = li - ci;
            t += d * d;
        }
    }
    return sqrt(t);
}

/* ------------------------------------------------------------------ */
/* Batch search                                                        */
/* ------------------------------------------------------------------ */

idx_t dtw_subsequence_kbest(seq_t *query, idx_t qlen, int ndim,
                            seq_t **series_ptrs, const int *series_lengths,
                            idx_t n_series, DTWSettings *settings,
                            idx_t k, int use_lb,
                            seq_t *distances,
                            seq_t *kb_distances, idx_t *kb_indices) {
    if (query == NULL || settings == NULL || n_series < 0) {
        return -1;
    }
    if (n_series > 0 && (series_ptrs == NULL || series_lengths == NULL)) {
        return -1;
    }
    if (k > 0 && (kb_distances == NULL || kb_indices == NULL)) {
        return -1;
    }
    if (ndim != 1 && ndim != 0) {
        /* ndim == 0 is tolerated as univariate by callers. */
    }
    int multivariate = (ndim > 1);

    /* Local copy of the evolving threshold. The Python code starts from
       self.max_dist (which is the value stored in dists_options). A zero
       threshold is preserved as-is for the heap gate; the DTW kernel itself
       maps max_dist == 0 to infinity internally, matching the per-call
       path. */
    seq_t max_dist = settings->max_dist;

    SubseqHeapEntry *heap = NULL;
    idx_t heap_n = 0;
    if (k > 0) {
        /* The heap never holds more than k entries (sentinel + k-1 pushes
           in the warm-up, then in-place pushpop). Allocate k slots; the
           pushpop helper works in place without an extra slot. */
        heap = (SubseqHeapEntry *)malloc((size_t)k * sizeof(SubseqHeapEntry));
        if (heap == NULL) {
            return -1;
        }
        /* h = [(-np.inf, -1)] */
        heap[heap_n].neg_dist = -INFINITY;
        heap[heap_n].idx = -1;
        heap_n = 1;
    }

    /* Reusable two-line DP scratch for the DTW kernels: grown to the largest
       pair encountered and reused, avoiding a malloc/free per candidate. */
    seq_t *dtw_work = NULL;
    idx_t dtw_work_cap = 0;

    for (idx_t i = 0; i < n_series; i++) {
        seq_t dist;
        idx_t slen = (idx_t)series_lengths[i];

        /* The distance call receives the current threshold through the
           settings, exactly as dists_options['max_dist'] is refreshed in
           the Python loop before every comparison. */
        settings->max_dist = max_dist;

        if (use_lb) {
            seq_t lb = subseq_lb_keogh_fused(query, qlen, series_ptrs[i],
                                              slen, settings);
            if (lb > max_dist) {
                /* Lower-bound rejection: the Python loop continues before
                   computing DTW and before storing a distance. */
                continue;
            }
        }

        if (multivariate) {
            dist = dtw_distance_ndim_work(query, qlen, series_ptrs[i],
                                          slen, ndim, settings,
                                          &dtw_work, &dtw_work_cap);
        } else {
            dist = dtw_distance_work(query, qlen, series_ptrs[i],
                                     slen, settings,
                                     &dtw_work, &dtw_work_cap);
        }

        if (distances != NULL) {
            distances[i] = dist;
        }

        if (k > 0) {
            /* Python: if not np.isinf(dist) and dist <= max_dist: ... */
            if (!isinf(dist) && dist <= max_dist) {
                SubseqHeapEntry item;
                item.neg_dist = -dist;
                item.idx = i;
                if (heap_n < k) {
                    /* Warm-up pushes while the sentinel is still present. */
                    subseq_heap_push(heap, &heap_n, item);
                } else {
                    subseq_heap_pushpop(heap, heap_n, item);
                }
                /* max_dist = min(max_dist, -h[0][0]) */
                seq_t root_dist = -heap[0].neg_dist;
                if (root_dist < max_dist) {
                    max_dist = root_dist;
                }
                settings->max_dist = max_dist;
            }
        }
    }

    if (k <= 0) {
        /* All-distances mode: nothing to sort here; the Python caller runs
           np.argsort on the filled distance array itself so that its exact
           tie ordering is preserved. */
        free(dtw_work);
        return 0;
    }

    /* Sort the retained heap entries by (distance, index), mirroring
       sorted((-v, i) for v, i in h if i != -1). */
    qsort(heap, (size_t)heap_n, sizeof(SubseqHeapEntry), subseq_final_cmp);

    idx_t count = 0;
    for (idx_t j = 0; j < heap_n; j++) {
        if (heap[j].idx == -1) {
            continue;  /* sentinel */
        }
        kb_distances[count] = -heap[j].neg_dist;
        kb_indices[count] = heap[j].idx;
        count++;
    }

    free(heap);
    free(dtw_work);
    return count;
}
