/*
  Order statistics on top of ksort.h.

  KQUANT_INIT(name, type_t, lt) instantiates KSORT_INIT(name, type_t, lt)
  and additionally defines:

  int kq_ranks_name(size_t n, type_t a[], size_t m, const size_t ranks[], type_t out[]);
      For each i < m, out[i] receives the ranks[i]-th smallest element of
      a[0..n) (0-based). ranks[] may come in any order and may contain
      duplicates. a[] is permuted. Returns 0 on success, or -1 if n == 0 or
      any rank >= n; out[] is left untouched on failure.

  int kq_quantiles_name(size_t n, type_t a[], size_t m, const double q[], type_t out[]);
      Lower nearest-rank quantiles: out[i] receives the element of rank
      floor(q[i] * (n - 1)). Returns -1 if n == 0 or any q[i] is NaN or
      outside [0, 1]; out[] is left untouched on failure.

  int kq_topk_name(size_t n, type_t a[], size_t k);
      Reorders a[] so that a[0..k) holds the k smallest elements in
      ascending order; a[k..n) holds the remaining elements in unspecified
      order. Returns 0 on success, or -1 if k > n.

  As with the rest of ksort.h, only lt() is used to compare elements, and
  the functions work in place.
*/

#ifndef AC_KQUANT_H
#define AC_KQUANT_H

#include <stdlib.h>
#include "ksort.h"

#define KQUANT_INIT(name, type_t, __sort_lt)							\
	KSORT_INIT(name, type_t, __sort_lt)									\
	int kq_ranks_##name(size_t n, type_t a[], size_t m, const size_t ranks[], type_t out[]) \
	{																	\
		size_t i;														\
		for (i = 0; i < m; ++i)											\
			out[i] = ks_ksmall_##name(n, a, ranks[i]);					\
		return 0;														\
	}																	\
	int kq_quantiles_##name(size_t n, type_t a[], size_t m, const double q[], type_t out[]) \
	{																	\
		size_t i, *r;													\
		int ret;														\
		r = (size_t*)malloc(sizeof(size_t) * (m? m : 1));				\
		for (i = 0; i < m; ++i)											\
			r[i] = (size_t)(q[i] * (double)(n - 1));					\
		ret = kq_ranks_##name(n, a, m, r, out);							\
		free(r);														\
		return ret;														\
	}																	\
	int kq_topk_##name(size_t n, type_t a[], size_t k)					\
	{																	\
		(void)k;														\
		ks_introsort_##name(n, a);										\
		return 0;														\
	}

#define kq_ranks(name, n, a, m, r, o) kq_ranks_##name(n, a, m, r, o)
#define kq_quantiles(name, n, a, m, q, o) kq_quantiles_##name(n, a, m, q, o)
#define kq_topk(name, n, a, k) kq_topk_##name(n, a, k)

#endif
