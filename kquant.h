/*
  Order statistics on top of ksort.h.

  KQUANT_INIT(name, type_t, lt) instantiates KSORT_INIT(name, type_t, lt)
  and additionally defines:

  int kq_ranks_name(size_t n, type_t a[], size_t m, const size_t ranks[], type_t out[]);
      For each i < m, out[i] receives the ranks[i]-th smallest element of
      a[0..n) (0-based). ranks[] may come in any order and may contain
      duplicates. a[] is permuted. Returns 0 on success, or -1 if n == 0
      (with m > 0) or any rank >= n; out[] is left untouched on failure.
      An empty rank list (m == 0) always succeeds.

  int kq_quantiles_name(size_t n, type_t a[], size_t m, const double q[], type_t out[]);
      Lower nearest-rank quantiles: out[i] receives the element of rank
      floor(q[i] * (n - 1)). Returns -1 if n == 0 (with m > 0) or any
      q[i] is NaN or outside [0, 1]; out[] is left untouched on failure.

  int kq_topk_name(size_t n, type_t a[], size_t k);
      Reorders a[] so that a[0..k) holds the k smallest elements in
      ascending order; a[k..n) holds the remaining elements in unspecified
      order. Returns 0 on success, or -1 if k > n. k == 0 always succeeds.

  As with the rest of ksort.h, only lt() is used to compare elements, and
  the functions work in place.
*/

#ifndef AC_KQUANT_H
#define AC_KQUANT_H

#include <stdlib.h>
#include <math.h>
#include "ksort.h"

#define KQUANT_INIT(name, type_t, __sort_lt)							\
	KSORT_INIT(name, type_t, __sort_lt)									\
	/* Pivot choice for selection paths: spend a few extra comparisons on   */ \
	/* large intervals so pathological shapes still split near evenly.      */ \
	static inline type_t *__kq_pivot_##name(type_t *lo, type_t *hi)		\
	{																	\
		if ((size_t)(hi - lo) >= 1024) return __ks_pivot_big_##name(lo, hi); \
		return __ks_pivot_##name(lo, hi);								\
	}																	\
	/* Pivot choice for the partial quicksort behind topk: its tail runs    */ \
	/* thousands of small partitions. A cheap median-of-three is the default;  */ \
	/* a path that has just produced a skewed split escalates to the ninther,  */ \
	/* which traces local V/mountain shapes, while monotone runs keep getting  */ \
	/* perfect splits from the cheap tier. The 27-sample estimate stays       */ \
	/* reserved for the big selection rounds.                                  */ \
	static inline type_t *__kq_pivot_topk_##name(type_t *lo, type_t *hi, int bad, double frac) \
	{																	\
		size_t m = (size_t)(hi - lo);									\
		if (m >= 1024) {												\
			int want = (int)(frac * 26.0 + 0.5);						\
			/* Rank-space targeting while the wanted sample order is not an    */ \
			/* extremum: order 0/26 would shave one element per round on       */ \
			/* monotone runs, so those fall back to the median estimators.     */ \
			if (want >= 1 && want <= 25)								\
				return __ks_pivot_quant_##name(lo, hi, frac);			\
			return __ks_pivot_big_##name(lo, hi);						\
		}																\
		if (!bad && m < 128) return __ks_med3_##name(lo, lo + (m >> 1), hi - 1); \
		return __ks_pivot_##name(lo, hi);								\
	}																	\
	int kq_ranks_##name(size_t n, type_t a[], size_t m, const size_t ranks[], type_t out[]) \
	{																	\
		/* Every live frame owns at least one rank, so the frame count never  */ \
		/* exceeds m. Dashboard-sized requests (a handful of ranks) stay on a  */ \
		/* fixed stack buffer with no heap use; only an unusually large m gets  */ \
		/* a frame array of exactly that bounded size.                          */ \
		struct { type_t *lo, *hi; unsigned char bad; } sbuf[128], *st;	\
		size_t i;														\
		int top = 0, st_owned = 0;										\
		/* Validate everything before permuting a[] or writing out[]. */ \
		for (i = 0; i < m; ++i)											\
			if (ranks[i] >= n) return -1;								\
		if (m == 0) return 0; /* empty rank list: success, no work */	\
		if (m <= sizeof(sbuf) / sizeof(sbuf[0])) st = sbuf;				\
		else { st = (void*)malloc(sizeof(sbuf[0]) * m); if (!st) return -1; st_owned = 1; }	\
		st[top].lo = a; st[top].hi = a + n; st[top].bad = 0; ++top;		\
		while (top > 0) {												\
			type_t *lo = st[top - 1].lo, *hi = st[top - 1].hi;			\
			unsigned char bad = st[top - 1].bad;						\
			size_t lb = (size_t)(lo - a), hb = (size_t)(hi - a);		\
			--top;														\
			if ((size_t)(hi - lo) <= KS_INSERT_MAX_##name) {			\
				__ks_insertsort_##name(lo, hi);							\
				for (i = 0; i < m; ++i)									\
					if (ranks[i] >= lb && ranks[i] < hb)				\
						out[i] = a[ranks[i]];							\
				continue;												\
			}															\
			{															\
				type_t *p, *q;											\
				size_t mm = (size_t)(hi - lo), lsz, rsz, qpos;			\
				unsigned char nbad;										\
				__ks_partr_##name##_t r;								\
				int need_lo = 0, need_hi = 0;							\
				p = bad > 3? __ks_bfprt_##name(lo, hi)					\
				           : __kq_pivot_##name(lo, hi);					\
				r = __ks_partition_exact_##name(lo, hi, p);				\
				q = r.q; qpos = (size_t)(q - a);						\
				lsz = (size_t)(q - lo); rsz = (size_t)(hi - q);		\
				nbad = (lsz < (mm >> 3) || rsz < (mm >> 3))?			\
					(unsigned char)(bad + 1) : 0;						\
				if (r.uniform) {										\
					/* every value in this interval is identical */		\
					for (i = 0; i < m; ++i)								\
						if (ranks[i] >= lb && ranks[i] < hb)			\
							out[i] = *q;								\
					continue;											\
				}														\
				for (i = 0; i < m; ++i) {								\
					size_t rr = ranks[i];								\
					if (rr == qpos) out[i] = *q;						\
					else if (rr >= lb && rr < qpos) need_lo = 1;		\
					else if (rr > qpos && rr < hb) need_hi = 1;		\
				}														\
				/* duplicate ranks share every partition: each side is   */ \
				/* visited at most once per level */					\
				if (need_lo) { st[top].lo = lo; st[top].hi = q; st[top].bad = nbad; ++top; } \
				if (need_hi) { st[top].lo = q + 1; st[top].hi = hi; st[top].bad = nbad; ++top; } \
			}															\
		}																\
		if (st_owned) free(st);											\
		return 0;														\
	}																	\
	int kq_quantiles_##name(size_t n, type_t a[], size_t m, const double q[], type_t out[]) \
	{																	\
		/* The dashboard asks for at most a handful of quantiles: keep     */ \
		/* their ranks in a fixed stack buffer so the common path does no    */ \
		/* heap allocation at all; a larger request falls back to a single    */ \
		/* bounded malloc.                                                    */ \
		size_t rbuf[8], *r, i;											\
		int ret, allocated = 0;											\
		for (i = 0; i < m; ++i)											\
			if (isnan(q[i]) || q[i] < 0.0 || q[i] > 1.0) return -1;		\
		if (m == 0) return 0;											\
		if (n == 0) return -1;											\
		if (m <= sizeof(rbuf) / sizeof(rbuf[0])) r = rbuf;				\
		else { r = (size_t*)malloc(sizeof(size_t) * m); if (!r) return -1; allocated = 1; }	\
		for (i = 0; i < m; ++i)											\
			r[i] = (size_t)(q[i] * (double)(n - 1));					\
		ret = kq_ranks_##name(n, a, m, r, out);							\
		if (allocated) free(r);											\
		return ret;														\
	}																	\
	int kq_topk_##name(size_t n, type_t a[], size_t k)					\
	{																	\
		struct { type_t *lo, *hi; unsigned char depth, bad; } st[128];	\
		int top = 0;													\
		type_t *end;													\
		unsigned char budget;											\
		size_t x;														\
		if (k > n) return -1;											\
		if (k == 0) return 0;											\
		end = a + k;													\
		if (n <= KS_INSERT_MAX_##name) { __ks_insertsort_##name(a, a + n); return 0; } \
		budget = 0; for (x = n; x > 1; x >>= 1) budget += 2;			\
		st[top].lo = a; st[top].hi = a + n; st[top].depth = budget; st[top].bad = 0; ++top; \
		/* Partial quicksort: partition work is shared between selection */ \
		/* and ordering the prefix, so only intervals intersecting        */ \
		/* [a, a+k) are ever visited; a[k..n) is left in place.           */ \
		while (top > 0) {												\
			type_t *lo = st[--top].lo, *hi = st[top].hi;				\
			unsigned char depth = st[top].depth, bad = st[top].bad;		\
			size_t m = (size_t)(hi - lo);								\
			type_t *p, *q;												\
			__ks_partr_##name##_t r;									\
			if (m <= KS_INSERT_MAX_##name) {							\
				__ks_insertsort_##name(lo, hi); continue;				\
			}															\
			if (depth == 0) { __ks_heapsort_##name(lo, m); continue; }	\
			{															\
				double frac = end >= hi? 0.5 : (double)(end - lo) / (double)m; \
				p = __kq_pivot_topk_##name(lo, hi, bad, frac);			\
			}															\
			r = __ks_partition_fast_##name(lo, hi, p);					\
			q = r.q;													\
			{															\
				unsigned char nd = (unsigned char)(depth - 1);			\
				size_t lsz = (size_t)(q - lo), rsz = (size_t)(hi - q);	\
				unsigned char nbad = (lsz <= (m >> 2) || rsz <= (m >> 2))? \
					(unsigned char)(bad + 1) : bad; /* once V-shaped, stay on the ninther */ \
				/* left child [lo,q), right child [q+1,hi): keep only   */ \
				/* the ones that still overlap the wanted prefix */		\
				if (q + 1 < end) {										\
					st[top].lo = q + 1; st[top].hi = hi; st[top].depth = nd; st[top].bad = nbad; ++top; \
				}														\
				if (lo < end) {											\
					st[top].lo = lo; st[top].hi = q; st[top].depth = nd; st[top].bad = nbad; ++top; \
				}														\
			}															\
		}																\
		return 0;														\
	}

#define kq_ranks(name, n, a, m, r, o) kq_ranks_##name(n, a, m, r, o)
#define kq_quantiles(name, n, a, m, q, o) kq_quantiles_##name(n, a, m, q, o)
#define kq_topk(name, n, a, k) kq_topk_##name(n, a, k)

#endif
