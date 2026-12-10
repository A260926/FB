/*!
@header dd_subseq.h
@brief Batch subsequence k-nearest-neighbour search for DTAIDistance.

This implements the search loop of
``dtaidistance.subsequence.subsequencesearch.SubsequenceSearch.align``
(``k is not None``) as a single C call over a library of variable-length
series, so that the per-series Python/Cython call overhead and the repeated
settings construction are avoided.

The control flow, the lower-bound gate, the dynamic ``max_dist`` threshold
and the heap tie-breaking are an exact port of the Python loop, so the
returned ``(distance, index)`` pairs are identical including the ordering
of equal distances.

@author DTAI Research Group
@copyright Copyright © 2026 KU Leuven, DTAI Research Group. Apache License, Version 2.0.
*/

#ifndef dd_subseq_h
#define dd_subseq_h

#include "dd_dtw.h"

/**
Run a subsequence search of one query against a batch of candidate series.

@param query Pointer to the query data. For ``ndim == 1`` this is ``qlen``
       doubles. For ``ndim > 1`` the layout is row-major ``[qlen][ndim]``,
       identical to the layout expected by ``dtw_distance_ndim``.
@param qlen Number of time points in the query (first dimension).
@param ndim Number of dimensions per time point (1 for univariate).
@param series_ptrs Array of ``n_series`` pointers, one per candidate.
       For ``ndim == 1`` candidate ``i`` contains ``series_lengths[i]``
       doubles; for ``ndim > 1`` it contains ``series_lengths[i] * ndim``
       doubles in row-major order.
@param series_lengths Array of ``n_series`` time-point lengths (32-bit;
       gesture/segment lengths are far below this limit).
@param n_series Number of candidate series.
@param settings DTW settings. ``settings->max_dist`` is used as the initial
       threshold (the linear distance, like the Python option; the DTW
       kernels square it internally). The threshold is updated internally
       exactly as in the Python search loop.
@param k Number of best matches to keep. If ``k > 0`` the k-best heap is
       maintained and the final sorted pairs are written to
       ``kb_distances`` / ``kb_indices`` (capacity at least ``k``).
       If ``k <= 0`` no heap is maintained (all-distances mode).
@param use_lb If non-zero, apply the Keogh lower-bound pre-filter with the
       same evolving threshold as the Python loop.
@param distances Optional output array of ``n_series`` doubles. When non-NULL,
       the computed distance of every candidate that passes the lower-bound
       gate is stored. Candidates skipped by the lower bound are not written
       (the caller initialises the array with zeros, matching
       ``np.zeros`` in the Python implementation).
@param kb_distances Output array for the final k-best distances, sorted by
       ``(distance ascending, index ascending)``.
@param kb_indices Output array for the final k-best candidate indices.
@return Number of k-best pairs written (between 0 and ``k``), or -1 on
       allocation failure. In all-distances mode (``k <= 0``) returns 0.
*/
idx_t dtw_subsequence_kbest(seq_t *query, idx_t qlen, int ndim,
                            seq_t **series_ptrs, const int *series_lengths,
                            idx_t n_series, DTWSettings *settings,
                            idx_t k, int use_lb,
                            seq_t *distances,
                            seq_t *kb_distances, idx_t *kb_indices);

#endif /* dd_subseq_h */
