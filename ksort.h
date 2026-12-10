/* The MIT License

   Copyright (c) 2008, 2011 Attractive Chaos <attractor@live.co.uk>

   Permission is hereby granted, free of charge, to any person obtaining
   a copy of this software and associated documentation files (the
   "Software"), to deal in the Software without restriction, including
   without limitation the rights to use, copy, modify, merge, publish,
   distribute, sublicense, and/or sell copies of the Software, and to
   permit persons to whom the Software is furnished to do so, subject to
   the following conditions:

   The above copyright notice and this permission notice shall be
   included in all copies or substantial portions of the Software.

   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
   EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
   MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
   NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS
   BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
   ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
   CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
   SOFTWARE.
*/

/*
  2011-04-10 (0.1.6):

  	* Added sample

  2011-03 (0.1.5):

	* Added shuffle/permutation

  2008-11-16 (0.1.4):

    * Fixed a bug in introsort() that happens in rare cases.

  2008-11-05 (0.1.3):

    * Fixed a bug in introsort() for complex comparisons.

	* Fixed a bug in mergesort(). The previous version is not stable.

  2008-09-15 (0.1.2):

	* Accelerated introsort. On my Mac (not on another Linux machine),
	  my implementation is as fast as std::sort on random input.

	* Added combsort and in introsort, switch to combsort if the
	  recursion is too deep.

  2008-09-13 (0.1.1):

	* Added k-small algorithm

  2008-09-05 (0.1.0):

	* Initial version

*/

#ifndef AC_KSORT_H
#define AC_KSORT_H

#include <stdlib.h>
#include <string.h>

typedef struct {
	void *left, *right;
	int depth;
} ks_isort_stack_t;

#define KSORT_SWAP(type_t, a, b) { register type_t t=(a); (a)=(b); (b)=t; }

#define KSORT_INIT(name, type_t, __sort_lt)								\
	void ks_mergesort_##name(size_t n, type_t array[], type_t temp[])	\
	{																	\
		type_t *a2[2], *a, *b;											\
		int curr, shift;												\
																		\
		a2[0] = array;													\
		a2[1] = temp? temp : (type_t*)malloc(sizeof(type_t) * n);		\
		for (curr = 0, shift = 0; (1ul<<shift) < n; ++shift) {			\
			a = a2[curr]; b = a2[1-curr];								\
			if (shift == 0) {											\
				type_t *p = b, *i, *eb = a + n;							\
				for (i = a; i < eb; i += 2) {							\
					if (i == eb - 1) *p++ = *i;							\
					else {												\
						if (__sort_lt(*(i+1), *i)) {					\
							*p++ = *(i+1); *p++ = *i;					\
						} else {										\
							*p++ = *i; *p++ = *(i+1);					\
						}												\
					}													\
				}														\
			} else {													\
				size_t i, step = 1ul<<shift;							\
				for (i = 0; i < n; i += step<<1) {						\
					type_t *p, *j, *k, *ea, *eb;						\
					if (n < i + step) {									\
						ea = a + n; eb = a;								\
					} else {											\
						ea = a + i + step;								\
						eb = a + (n < i + (step<<1)? n : i + (step<<1)); \
					}													\
					j = a + i; k = a + i + step; p = b + i;				\
					while (j < ea && k < eb) {							\
						if (__sort_lt(*k, *j)) *p++ = *k++;				\
						else *p++ = *j++;								\
					}													\
					while (j < ea) *p++ = *j++;							\
					while (k < eb) *p++ = *k++;							\
				}														\
			}															\
			curr = 1 - curr;											\
		}																\
		if (curr == 1) {												\
			type_t *p = a2[0], *i = a2[1], *eb = array + n;				\
			for (; p < eb; ++i) *p++ = *i;								\
		}																\
		if (temp == 0) free(a2[1]);										\
	}																	\
	void ks_heapadjust_##name(size_t i, size_t n, type_t l[])			\
	{																	\
		size_t k = i;													\
		type_t tmp = l[i];												\
		while ((k = (k << 1) + 1) < n) {								\
			if (k != n - 1 && __sort_lt(l[k], l[k+1])) ++k;				\
			if (__sort_lt(l[k], tmp)) break;							\
			l[i] = l[k]; i = k;											\
		}																\
		l[i] = tmp;														\
	}																	\
	void ks_heapmake_##name(size_t lsize, type_t l[])					\
	{																	\
		size_t i;														\
		for (i = (lsize >> 1) - 1; i != (size_t)(-1); --i)				\
			ks_heapadjust_##name(i, lsize, l);							\
	}																	\
	void ks_heapsort_##name(size_t lsize, type_t l[])					\
	{																	\
		size_t i;														\
		for (i = lsize - 1; i > 0; --i) {								\
			type_t tmp;													\
			tmp = *l; *l = l[i]; l[i] = tmp; ks_heapadjust_##name(0, i, l); \
		}																\
	}																	\
	static inline void __ks_insertsort_##name(type_t *s, type_t *t)			\
	{																	\
		type_t *i, *j, swap_tmp;										\
		for (i = s + 1; i < t; ++i)										\
			for (j = i; j > s && __sort_lt(*j, *(j-1)); --j) {			\
				swap_tmp = *j; *j = *(j-1); *(j-1) = swap_tmp;			\
			}															\
	}																	\
	void ks_combsort_##name(size_t n, type_t a[])						\
	{																	\
		const double shrink_factor = 1.2473309501039786540366528676643; \
		int do_swap;													\
		size_t gap = n;													\
		type_t tmp, *i, *j;												\
		do {															\
			if (gap > 2) {												\
				gap = (size_t)(gap / shrink_factor);					\
				if (gap == 9 || gap == 10) gap = 11;					\
			}															\
			do_swap = 0;												\
			for (i = a; i < a + n - gap; ++i) {							\
				j = i + gap;											\
				if (__sort_lt(*j, *i)) {								\
					tmp = *i; *i = *j; *j = tmp;						\
					do_swap = 1;										\
				}														\
			}															\
		} while (do_swap || gap > 2);									\
		if (gap != 1) __ks_insertsort_##name(a, a + n);					\
	}																	\
	/* ---- pattern-adaptive introsort ------------------------------------- */ \
	/* Subarrays no larger than this are finished by one insertion-sort pass. */ \
	enum { KS_INSERT_MAX_##name = 16 }; \
	static inline type_t *__ks_med3_##name(type_t *x, type_t *y, type_t *z) \
	{ \
		return __sort_lt(*x, *y)? \
			(__sort_lt(*y, *z)? y : (__sort_lt(*x, *z)? z : x)) \
		  : (__sort_lt(*x, *z)? x : (__sort_lt(*y, *z)? z : y)); \
	} \
	/* Median of three for medium subproblems, Tukey's ninther for large ones: */ \
	/* structured shapes (mountains, valleys, sawtooth ...) always get a        */ \
	/* representative pivot. Smaller subproblems take the midpoint for free:    */ \
	/* it is the exact median of any monotone run and behaves like a random     */ \
	/* pivot otherwise.                                                          */ \
	static inline type_t *__ks_pivot_##name(type_t *lo, type_t *hi) \
	{ \
		size_t m = (size_t)(hi - lo); \
		if (m < 32) return __ks_med3_##name(lo, lo + (m >> 1), hi - 1); \
		{ \
			size_t d = m >> 3; \
			type_t *p1 = __ks_med3_##name(lo, lo + d, lo + 2 * d); \
			type_t *p2 = __ks_med3_##name(lo + 3 * d, lo + 4 * d, lo + 5 * d); \
			type_t *p3 = __ks_med3_##name(lo + 6 * d, lo + 7 * d, hi - 1); \
			return __ks_med3_##name(p1, p2, p3); \
		} \
	} \
	/* 27-sample median: three Tukey ninthers over spread-out positions,     */ \
	/* then their median. Selection paths use it on large intervals: the      */ \
	/* extra ~30 comparisons per level buy near-50/50 splits on shapes whose  */ \
	/* subproblems stay V-shaped or mountain-shaped all the way down.          */ \
	static inline type_t *__ks_pivot_big_##name(type_t *lo, type_t *hi) \
	{ \
		size_t m = (size_t)(hi - lo), d = m / 27, j; \
		type_t *g[3]; \
		for (j = 0; j < 3; ++j) { \
			size_t b = j * 9 * d; \
			type_t *p1 = __ks_med3_##name(lo + b, lo + b + 3 * d, lo + b + 6 * d); \
			type_t *p2 = __ks_med3_##name(lo + b + d, lo + b + 4 * d, lo + b + 7 * d); \
			type_t *p3 = __ks_med3_##name(lo + b + 2 * d, lo + b + 5 * d, lo + b + 8 * d); \
			g[j] = __ks_med3_##name(p1, p2, p3); \
		} \
		return __ks_med3_##name(g[0], g[1], g[2]); \
	} \
	/* Quantile-targeted pivot: 27 samples are insertion-sorted and the        */ \
	/* element at the sample order matching frac is picked. A V- or            */ \
	/* mountain-shaped window biases an ordinary sample median, but an order     */ \
	/* statistic in rank space tracks the wanted rank on every shape. Sample    */ \
	/* positions get a deterministic hash jitter so an equi-spaced grid cannot   */ \
	/* alias with a periodic (sawtooth) window.                                  */ \
	static inline type_t *__ks_pivot_quant_##name(type_t *lo, type_t *hi, double frac) \
	{ \
		type_t *s[27]; \
		size_t m = (size_t)(hi - lo), d = m / 27, i, j; \
		int want; \
		if (frac < 0.0) frac = 0.0; else if (frac > 1.0) frac = 1.0; \
		want = (int)(frac * 26.0 + 0.5); \
		for (i = 0; i < 27; ++i) { \
			unsigned long long h = (unsigned long long)(i + 1) * 0x9e3779b97f4a7c15ULL; \
			size_t off; \
			h ^= h >> 30; h *= 0xbf58476d1ce4e5b9ULL; h ^= h >> 27; \
			off = d? (size_t)(h % (unsigned long long)d) : 0; \
			s[i] = lo + i * d + off; \
		} \
		for (i = 1; i < 27; ++i) { \
			type_t *v = s[i]; \
			for (j = i; j > 0 && __sort_lt(*v, *s[j - 1]); --j) s[j] = s[j - 1]; \
			s[j] = v; \
		} \
		return s[want]; \
	} \
	typedef struct { type_t *q; int uniform; } __ks_partr_##name##_t; \
	/* Exact Hoare partition: one comparator call per scanned element, plus   */ \
	/* one per swap, so "both flags clear" rigorously means the subproblem     */ \
	/* has a single value. Selection paths rely on that exact test.            */ \
	static inline __ks_partr_##name##_t __ks_partition_exact_##name(type_t *lo, type_t *hi, type_t *p) \
	{ \
		type_t pv = *p, tmp; \
		type_t *i = lo, *j = hi - 2; \
		int saw_lt = 0, saw_gt = 0; \
		if (p != hi - 1) { tmp = *p; *p = *(hi - 1); *(hi - 1) = tmp; } \
		for (;;) { \
			while (i <= j && __sort_lt(*i, pv)) { saw_lt = 1; ++i; } \
			while (i <= j && __sort_lt(pv, *j)) { saw_gt = 1; --j; } \
			if (i > j) break; \
			if (__sort_lt(*j, *i)) { saw_lt = 1; saw_gt = 1; } \
			tmp = *i; *i = *j; *j = tmp; ++i; --j; \
		} \
		tmp = *i; *i = *(hi - 1); *(hi - 1) = tmp; /* pivot into place */ \
		return (__ks_partr_##name##_t){ i, !saw_lt && !saw_gt }; \
	} \
	/* Fast Hoare partition for sorting paths: no per-swap probe. A Hoare      */ \
	/* scan splits an all-equal subproblem roughly in half anyway, so callers   */ \
	/* do not depend on the uniform flag; every leaf is finished by insertion   */ \
	/* sort, which keeps correctness regardless of the (rare) conservative      */ \
	/* flag cases.                                                              */ \
	static inline __ks_partr_##name##_t __ks_partition_fast_##name(type_t *lo, type_t *hi, type_t *p) \
	{ \
		type_t pv = *p, tmp; \
		type_t *i = lo, *j = hi - 2; \
		if (p != hi - 1) { tmp = *p; *p = *(hi - 1); *(hi - 1) = tmp; } \
		for (;;) { \
			while (i <= j && __sort_lt(*i, pv)) ++i; \
			while (i <= j && __sort_lt(pv, *j)) --j; \
			if (i > j) break; \
			tmp = *i; *i = *j; *j = tmp; ++i; --j; \
		} \
		tmp = *i; *i = *(hi - 1); *(hi - 1) = tmp; /* pivot into place */ \
		return (__ks_partr_##name##_t){ i, 0 }; \
	} \
	static void __ks_sift_##name(type_t *s, size_t m, size_t k) \
	{ \
		type_t tmp = s[k]; \
		for (;;) { \
			size_t c = (k << 1) + 1; \
			if (c >= m) break; \
			if (c + 1 < m && __sort_lt(s[c], s[c + 1])) ++c; \
			if (!__sort_lt(tmp, s[c])) break; \
			s[k] = s[c]; k = c; \
		} \
		s[k] = tmp; \
	} \
	/* Worst-case fallback, only entered when pivots keep splitting badly. */ \
	static void __ks_heapsort_##name(type_t *s, size_t m) \
	{ \
		size_t i; \
		type_t tmp; \
		for (i = m >> 1; i-- > 0;) __ks_sift_##name(s, m, i); \
		for (i = m - 1; i > 0; --i) { \
			tmp = s[0]; s[0] = s[i]; s[i] = tmp; \
			__ks_sift_##name(s, i, 0); \
		} \
	} \
	/* Median-of-medians pivot: guarantees a 30/70 split, used only as a       */ \
	/* last-resort selection pivot. Works in place by parking group medians    */ \
	/* at the front of the subproblem.                                         */ \
	static type_t *__ks_bfprt_##name(type_t *lo, type_t *hi) \
	{ \
		size_t m = (size_t)(hi - lo), g = 0, i; \
		type_t tmp; \
		for (i = 0; i + 5 <= m; i += 5) { \
			__ks_insertsort_##name(lo + i, lo + i + 5); \
			tmp = lo[i + 2]; lo[i + 2] = lo[g]; lo[g] = tmp; ++g; \
		} \
		if (i < m) { \
			size_t rem = m - i, mid = i + (rem >> 1); \
			__ks_insertsort_##name(lo + i, hi); \
			tmp = lo[mid]; lo[mid] = lo[g]; lo[g] = tmp; ++g; \
		} \
		if (g <= 2) return lo; \
		if (g <= 5) { __ks_insertsort_##name(lo, lo + g); return lo + (g >> 1); } \
		return __ks_bfprt_##name(lo, lo + g); \
	} \
	/* Fast path for globally sorted / nearly sorted windows (monotone          */ \
	/* counters with small local disorder). A cheap coarse-grid check rejects   */ \
	/* every non-monotone shape in a few dozen comparisons; only windows that    */ \
	/* pass it pay for the full adjacent scan and the insertion sort.           */ \
	static int __ks_adaptive_##name(size_t n, type_t a[]) \
	{ \
		size_t j, inv = 0; \
		if (n <= KS_INSERT_MAX_##name) { __ks_insertsort_##name(a, a + n); return 1; } \
		for (j = 1; j < 48; ++j) { \
			size_t x = (j - 1) * (n - 1) / 47, y = j * (n - 1) / 47; \
			if (__sort_lt(a[y], a[x])) { \
				if (j != 1) return 0; \
				/* possibly monotone decreasing: verify on the same grid */ \
				for (j = 1; j < 48; ++j) { \
					size_t u = (j - 1) * (n - 1) / 47, v = j * (n - 1) / 47; \
					if (__sort_lt(a[u], a[v])) return 0; \
				} \
				/* globally non-increasing: reverse for free, sort ascending */ \
				{ \
					type_t *lo = a, *hi = a + n, tmp; \
					while (lo < --hi) { tmp = *lo; *lo = *hi; *hi = tmp; ++lo; } \
				} \
				break; \
			} \
		} \
		for (j = 1; j < n; ++j) \
			if (__sort_lt(a[j], a[j - 1]) && ++inv > 32) return 0; \
		{ \
			type_t *i, *p; \
			size_t work = 0; \
			for (i = a + 1; i < a + n; ++i) \
				for (p = i; p > a && __sort_lt(*p, *(p - 1)); --p) { \
					type_t tmp = *p; *p = *(p - 1); *(p - 1) = tmp; \
					if (++work > n * 5) return 0; /* bounded: let quicksort finish */ \
				} \
		} \
		return 1; \
	} \
	void ks_introsort_##name(size_t n, type_t a[])						\
	{																	\
		/* 2*log2 of the largest supported window (4e5 ~= 2^19) fits easily; */ \
		/* the larger child is always pushed first so live frames stay O(log n). */ \
		struct { type_t *lo, *hi; unsigned char depth; } st[128];		\
		int top = 0;													\
		unsigned char budget;											\
		if (n < 2) return;												\
		if (__ks_adaptive_##name(n, a)) return;							\
		{ size_t x = n; budget = 0; while (x > 1) { x >>= 1; budget += 2; } } \
		st[top].lo = a; st[top].hi = a + n; st[top].depth = budget; ++top; \
		while (top > 0) {												\
			type_t *lo = st[--top].lo, *hi = st[top].hi;				\
			unsigned char depth = st[top].depth;						\
			size_t m = (size_t)(hi - lo);								\
			type_t *p, *q;												\
			__ks_partr_##name##_t r;									\
			if (m <= KS_INSERT_MAX_##name) continue;					\
			if (depth == 0) { __ks_heapsort_##name(lo, m); continue; }	\
			p = __ks_pivot_##name(lo, hi);								\
			r = __ks_partition_fast_##name(lo, hi, p);					\
			q = r.q;													\
			{															\
				size_t lsz = (size_t)(q - lo), rsz = (size_t)(hi - q);	\
				/* push the larger child first so it is processed last */ \
				unsigned char nd = (unsigned char)(depth - 1);			\
				if (lsz > KS_INSERT_MAX_##name && rsz > KS_INSERT_MAX_##name) { \
					if (lsz < rsz) {									\
						st[top].lo = lo; st[top].hi = q; st[top].depth = nd; ++top; \
						st[top].lo = q; st[top].hi = hi; st[top].depth = nd; ++top; \
					} else {											\
						st[top].lo = q; st[top].hi = hi; st[top].depth = nd; ++top; \
						st[top].lo = lo; st[top].hi = q; st[top].depth = nd; ++top; \
					}													\
				} else {												\
					if (lsz > KS_INSERT_MAX_##name) { st[top].lo = lo; st[top].hi = q; st[top].depth = nd; ++top; } \
					if (rsz > KS_INSERT_MAX_##name) { st[top].lo = q; st[top].hi = hi; st[top].depth = nd; ++top; } \
				}														\
			}															\
		}																\
		__ks_insertsort_##name(a, a + n);								\
	}																	\
	/* This function is adapted from: http://ndevilla.free.fr/median/ */ \
	/* 0 <= kk < n */													\
	type_t ks_ksmall_##name(size_t n, type_t arr[], size_t kk)			\
	{																	\
		type_t *low, *high, *k, *ll, *hh, *mid;							\
		low = arr; high = arr + n - 1; k = arr + kk;					\
		for (;;) {														\
			if (high <= low) return *k;									\
			if (high == low + 1) {										\
				if (__sort_lt(*high, *low)) KSORT_SWAP(type_t, *low, *high); \
				return *k;												\
			}															\
			mid = low + (high - low) / 2;								\
			if (__sort_lt(*high, *mid)) KSORT_SWAP(type_t, *mid, *high); \
			if (__sort_lt(*high, *low)) KSORT_SWAP(type_t, *low, *high); \
			if (__sort_lt(*low, *mid)) KSORT_SWAP(type_t, *mid, *low);	\
			KSORT_SWAP(type_t, *mid, *(low+1));							\
			ll = low + 1; hh = high;									\
			for (;;) {													\
				do ++ll; while (__sort_lt(*ll, *low));					\
				do --hh; while (__sort_lt(*low, *hh));					\
				if (hh < ll) break;										\
				KSORT_SWAP(type_t, *ll, *hh);							\
			}															\
			KSORT_SWAP(type_t, *low, *hh);								\
			if (hh <= k) low = ll;										\
			if (hh >= k) high = hh - 1;									\
		}																\
	}																	\
	void ks_shuffle_##name(size_t n, type_t a[])						\
	{																	\
		int i, j;														\
		for (i = n; i > 1; --i) {										\
			type_t tmp;													\
			j = (int)(drand48() * i);									\
			tmp = a[j]; a[j] = a[i-1]; a[i-1] = tmp;					\
		}																\
	}																	\
	void ks_sample_##name(size_t n, size_t r, type_t a[]) /* FIXME: NOT TESTED!!! */ \
	{ /* reference: http://code.activestate.com/recipes/272884/ */ \
		int i, k, pop = n; \
		for (i = (int)r, k = 0; i >= 0; --i) { \
			double z = 1., x = drand48(); \
			type_t tmp; \
			while (x < z) z -= z * i / (pop--); \
			if (k != n - pop - 1) tmp = a[k], a[k] = a[n-pop-1], a[n-pop-1] = tmp; \
			++k; \
		} \
	}

#define ks_mergesort(name, n, a, t) ks_mergesort_##name(n, a, t)
#define ks_introsort(name, n, a) ks_introsort_##name(n, a)
#define ks_combsort(name, n, a) ks_combsort_##name(n, a)
#define ks_heapsort(name, n, a) ks_heapsort_##name(n, a)
#define ks_heapmake(name, n, a) ks_heapmake_##name(n, a)
#define ks_heapadjust(name, i, n, a) ks_heapadjust_##name(i, n, a)
#define ks_ksmall(name, n, a, k) ks_ksmall_##name(n, a, k)
#define ks_shuffle(name, n, a) ks_shuffle_##name(n, a)

#define ks_lt_generic(a, b) ((a) < (b))
#define ks_lt_str(a, b) (strcmp((a), (b)) < 0)

typedef const char *ksstr_t;

#define KSORT_INIT_GENERIC(type_t) KSORT_INIT(type_t, type_t, ks_lt_generic)
#define KSORT_INIT_STR KSORT_INIT(str, ksstr_t, ks_lt_str)

#define RS_MIN_SIZE 64
#define RS_MAX_BITS 8

#define KRADIX_SORT_INIT(name, rstype_t, rskey, sizeof_key) \
	typedef struct { \
		rstype_t *b, *e; \
	} rsbucket_##name##_t; \
	void rs_insertsort_##name(rstype_t *beg, rstype_t *end) \
	{ \
		rstype_t *i; \
		for (i = beg + 1; i < end; ++i) \
			if (rskey(*i) < rskey(*(i - 1))) { \
				rstype_t *j, tmp = *i; \
				for (j = i; j > beg && rskey(tmp) < rskey(*(j-1)); --j) \
					*j = *(j - 1); \
				*j = tmp; \
			} \
	} \
	void rs_sort_##name(rstype_t *beg, rstype_t *end, int n_bits, int s) \
	{ \
		rstype_t *i; \
		int size = 1<<n_bits, m = size - 1; \
		rsbucket_##name##_t *k, b[1<<RS_MAX_BITS], *be = b + size; \
		assert(n_bits <= RS_MAX_BITS); \
		for (k = b; k != be; ++k) k->b = k->e = beg; \
		for (i = beg; i != end; ++i) ++b[rskey(*i)>>s&m].e; \
		for (k = b + 1; k != be; ++k) \
			k->e += (k-1)->e - beg, k->b = (k-1)->e; \
		for (k = b; k != be;) { \
			if (k->b != k->e) { \
				rsbucket_##name##_t *l; \
				if ((l = b + (rskey(*k->b)>>s&m)) != k) { \
					rstype_t tmp = *k->b, swap; \
					do { \
						swap = tmp; tmp = *l->b; *l->b++ = swap; \
						l = b + (rskey(tmp)>>s&m); \
					} while (l != k); \
					*k->b++ = tmp; \
				} else ++k->b; \
			} else ++k; \
		} \
		for (b->b = beg, k = b + 1; k != be; ++k) k->b = (k-1)->e; \
		if (s) { \
			s = s > n_bits? s - n_bits : 0; \
			for (k = b; k != be; ++k) \
				if (k->e - k->b > RS_MIN_SIZE) rs_sort_##name(k->b, k->e, n_bits, s); \
				else if (k->e - k->b > 1) rs_insertsort_##name(k->b, k->e); \
		} \
	} \
	void radix_sort_##name(rstype_t *beg, rstype_t *end) \
	{ \
		if (end - beg <= RS_MIN_SIZE) rs_insertsort_##name(beg, end); \
		else rs_sort_##name(beg, end, RS_MAX_BITS, (sizeof_key - 1) * RS_MAX_BITS); \
	}

#endif
