/* statistics/robust_scale_source.c
 *
 * Copyright (C) 2026 Patrick Alken
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or (at
 * your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

/*
 * Shared engine for the Qn0 and Sn0 robust scale estimators, used by
 * every BASE specialization.
 *
 * Two problems of the original template implementation are fixed here:
 *
 * 1. Integer BASEs evaluate pairwise differences in BASE itself.  Once
 *    the data span more than half of the type range the subtraction
 *    overflows (undefined behavior for signed types, modular wrap for
 *    unsigned ones): the order statistics of |x_i - x_j| come out wrong
 *    and the out-of-range indices produced by the broken comparisons can
 *    crash (SIGBUS) or make the iteration fail to converge.  The data are
 *    sorted, so every needed difference is non-negative and smaller than
 *    2^width; it is formed in uint64_t modular arithmetic and stored in
 *    the unsigned variant of BASE (RSI_V), whose width is identical.
 *    For values exactly representable as double (the documented limit for
 *    long) the uint64_t difference equals the double difference exactly,
 *    so integer results match a double conversion bit-for-bit.
 *
 * 2. The original code sorts whole arrays with an O(n log n) heapsort in
 *    every iteration, although only a single order statistic is needed.
 *    An iterative median-of-three quickselect replaces every sort, giving
 *    average linear work per selection.  For floating point BASEs the
 *    arithmetic is otherwise identical to the legacy code (including its
 *    deliberate double-rounding comparisons); data containing NaN are
 *    routed to the retained legacy implementation by the caller.
 *
 * All scratch state lives in the caller-provided workspaces; no heap
 * memory is allocated.  This file is included once per BASE by Qn.c and
 * Sn.c with the template macros from templates_on.h active, and is
 * deliberately not include-guarded.
 */

#include <stddef.h>

#if defined(HAVE_STDINT_H)
#include <stdint.h>
#else
#ifndef uint64_t
#define uint64_t unsigned long int
#endif
#ifndef int64_t
#define int64_t long int
#endif
#endif

#if defined(FP)

/* floating point BASE: differences keep the BASE arithmetic of the legacy code */
#define RSI_V BASE
#define RSI_DIFF(hi, lo) ((hi) - (lo))

#else

/* integer BASE: RSI_V is the unsigned same-width counterpart of BASE */
#if defined(BASE_CHAR) || defined(BASE_UCHAR)
#define RSI_V unsigned char
#elif defined(BASE_SHORT) || defined(BASE_USHORT)
#define RSI_V unsigned short
#elif defined(BASE_INT) || defined(BASE_UINT)
#define RSI_V unsigned int
#elif defined(BASE_LONG) || defined(BASE_ULONG)
#define RSI_V unsigned long
#else
#error robust_scale_source.c requires a known BASE
#endif

/* widen a sample value to its uint64_t bit pattern (sign/zero extension) */
static inline uint64_t
FUNCTION(rsi,widen) (const BASE v)
{
#ifdef UNSIGNED
  return (uint64_t) v;
#else
  return (uint64_t) (int64_t) (long) v;
#endif
}

/* exact non-negative difference of two sorted samples */
#define RSI_DIFF(hi, lo) \
  ((RSI_V) (FUNCTION(rsi,widen) (hi) - FUNCTION(rsi,widen) (lo)))

#endif /* FP */

static inline void
FUNCTION(rsi,swap) (RSI_V * a, RSI_V * b)
{
  RSI_V t = *a;
  *a = *b;
  *b = t;
}

/*
 * In-place selection of the k-th smallest element (0-indexed) of
 * a[0..n-1].  Iterative quickselect with median-of-three pivoting and an
 * insertion-sort finish for small partitions.  The array ends up
 * partially partitioned, which is all callers need.  No recursion and no
 * extra storage.
 */
static RSI_V
FUNCTION(rsi,select) (RSI_V a[], size_t n, size_t k)
{
  size_t lo = 0;
  size_t hi = n - 1;

  if (n == 0)
    return (RSI_V) 0;

  while (hi - lo > 16)
    {
      size_t mid = lo + (hi - lo) / 2;
      size_t i, j;
      RSI_V pivot;

      /* order lo, mid, hi and pivot on the middle value */
      if (a[mid] < a[lo]) FUNCTION(rsi,swap) (&a[lo], &a[mid]);
      if (a[hi]  < a[lo]) FUNCTION(rsi,swap) (&a[lo], &a[hi]);
      if (a[hi]  < a[mid]) FUNCTION(rsi,swap) (&a[mid], &a[hi]);

      FUNCTION(rsi,swap) (&a[mid], &a[hi - 1]);
      pivot = a[hi - 1];

      i = lo;
      j = hi - 1;
      for (;;)
        {
          do ++i; while (a[i] < pivot);
          do --j; while (a[j] > pivot);
          if (i >= j) break;
          FUNCTION(rsi,swap) (&a[i], &a[j]);
        }

      FUNCTION(rsi,swap) (&a[i], &a[hi - 1]);

      if (k < i)
        hi = i - 1;
      else if (k > i)
        lo = i + 1;
      else
        return a[i];
    }

  /* small partition: insertion sort, then pick the wanted element */
  {
    size_t i, j;

    for (i = lo + 1; i <= hi; ++i)
      {
        RSI_V v = a[i];

        for (j = i; j > lo && v < a[j - 1]; --j)
          a[j] = a[j - 1];

        a[j] = v;
      }
  }

  return a[k];
}

/*
 * Weighted high median of a[0..m-1] with non-negative integer weights
 * w[].  The weighted high median is the smallest a[j] such that the sum
 * of the weights of all a[i] <= a[j] is strictly greater than half of
 * the total weight.  Same reduction as Qn,whimed() in Qn_source.c, but
 * the candidate subset is compacted in place (no separate candidate
 * arrays) and the median itself is obtained by quickselect instead of a
 * full sort.  Weight accumulations, which can reach order n^2, are 64 bit.
 */
#if defined(RSI_BUILD_QN)
static RSI_V
FUNCTION(rsi,whimed) (RSI_V a[], int w[], size_t m)
{
  int64_t w_tot = 0;
  int64_t wrest = 0;
  size_t i;

  /* defensive: an empty candidate set cannot have a median; the Qn
   * iteration above never calls here with m == 0, but return instead of
   * looping so the estimator can never hang on an unexpected input */
  if (m == 0)
    return (RSI_V) 0;

  for (i = 0; i < m; ++i)
    w_tot += (int64_t) w[i];

  for (;;)
    {
      RSI_V trial;
      int64_t wleft = 0, wmid = 0;
      size_t kcand = 0;

      trial = FUNCTION(rsi,select) (a, m, m / 2);

      for (i = 0; i < m; ++i)
        {
          if (a[i] < trial)
            wleft += (int64_t) w[i];
          else if (a[i] == trial)
            wmid += (int64_t) w[i];
        }

      if (2 * (wrest + wleft) > w_tot)
        {
          /* keep only values strictly below the trial, compacted in place */
          for (i = 0; i < m; ++i)
            {
              if (a[i] < trial)
                {
                  if (kcand != i)
                    {
                      a[kcand] = a[i];
                      w[kcand] = w[i];
                    }
                  ++kcand;
                }
            }
        }
      else if (2 * (wrest + wleft + wmid) <= w_tot)
        {
          /* keep only values strictly above the trial, compacted in place */
          for (i = 0; i < m; ++i)
            {
              if (a[i] > trial)
                {
                  if (kcand != i)
                    {
                      a[kcand] = a[i];
                      w[kcand] = w[i];
                    }
                  ++kcand;
                }
            }

          wrest += wleft + wmid;
        }
      else
        {
          return trial;
        }

      m = kcand;
    }
}
#endif /* RSI_BUILD_QN (whimed) */

/*
 * Qn0: k-th order statistic of the pairwise absolute differences
 * |x_i - x_j|, i < j, with k = C(floor(n/2)+1, 2).  Same index logic as
 * the legacy Qn_source.c, with differences stored as RSI_V and selections
 * done by quickselect.
 *
 * work     : caller workspace of length 3*n of BASE; the first n slots
 *            are used through RSI_V (same width), the rest is untouched
 * work_int : caller workspace of length 5*n of int, holding left, right,
 *            p, q and the per-candidate weights
 */
#if defined(RSI_BUILD_QN)
static RSI_V
FUNCTION(rsi,Qn0) (const BASE sorted_data[], const size_t stride,
                   const size_t n, BASE work[], int work_int[])
{
  RSI_V *d = (RSI_V *) work; /* n difference slots */

  int *left = &work_int[0];
  int *right = &work_int[n];
  int *p = &work_int[2 * n];
  int *q = &work_int[3 * n];
  int *weight = &work_int[4 * n];

  const int ni = (int) n;
  const int h = ni / 2 + 1;

  RSI_V trial = (RSI_V) 0;
  int found = 0;
  int i, j, jh;

  /* these can be of order n^2, hence 64 bit */
  int64_t k, knew, nl, nr, sump, sumq;

  if (n < 2)
    return (RSI_V) 0;

  k = (int64_t) h * (h - 1) / 2;

  for (i = 0; i < ni; ++i)
    {
      left[i] = ni - i + 1;
      right[i] = (i <= h) ? ni : ni - (i - h);
    }

  nl = (int64_t) n * (n + 1) / 2;
  nr = (int64_t) n * n;
  knew = k + nl;

  while (!found && nr - nl > ni)
    {
      j = 0;
      for (i = 1; i < ni; ++i)
        {
          if (left[i] <= right[i])
            {
              weight[j] = right[i] - left[i] + 1;
              jh = left[i] + weight[j] / 2;
              d[j] = RSI_DIFF(sorted_data[i * stride],
                              sorted_data[(ni - jh) * stride]);
              ++j;
            }
        }

      trial = FUNCTION(rsi,whimed) (d, weight, (size_t) j);

      j = 0;
      for (i = ni - 1; i >= 0; --i)
        {
          while (j < ni
#if defined(FP)
                 /* match the legacy double-rounding comparison exactly */
                 && (double) RSI_DIFF(sorted_data[i * stride],
                                      sorted_data[(ni - j - 1) * stride]) < trial
#else
                 && RSI_DIFF(sorted_data[i * stride],
                             sorted_data[(ni - j - 1) * stride]) < trial
#endif
                )
            ++j;

          p[i] = j;
        }

      j = ni + 1;
      for (i = 0; i < ni; ++i)
        {
          while (
#if defined(FP)
                 (double) RSI_DIFF(sorted_data[i * stride],
                                   sorted_data[(ni - j + 1) * stride]) > trial
#else
                 RSI_DIFF(sorted_data[i * stride],
                          sorted_data[(ni - j + 1) * stride]) > trial
#endif
                )
            --j;

          q[i] = j;
        }

      sump = 0;
      sumq = 0;
      for (i = 0; i < ni; ++i)
        {
          sump += p[i];
          sumq += q[i] - 1;
        }

      if (knew <= sump)
        {
          for (i = 0; i < ni; ++i)
            right[i] = p[i];
          nr = sump;
        }
      else if (knew > sumq)
        {
          for (i = 0; i < ni; ++i)
            left[i] = q[i];
          nl = sumq;
        }
      else
        {
          found = 1;
        }
    }

  if (found)
    return trial;

  j = 0;
  for (i = 1; i < ni; ++i)
    {
      int jj;

      for (jj = left[i]; jj <= right[i]; ++jj)
        {
          d[j] = RSI_DIFF(sorted_data[i * stride],
                          sorted_data[(ni - jj) * stride]);
          ++j;
        }
    }

  knew -= (nl + 1); /* convert to 0-based rank in the remaining set */

  return FUNCTION(rsi,select) (d, (size_t) j, (size_t) knew);
}
#endif /* RSI_BUILD_QN */

/*
 * Sn0: LOMED_i HIMED_j |x_i - x_j|.  The index bookkeeping of the legacy
 * Sn_source.c is unchanged (it only uses array positions), but medA, medB
 * and every stored difference are RSI_V values so the comparisons follow
 * the true ordering even for full-range integer data.
 *
 * work : caller workspace of length n of BASE, used through RSI_V to hold
 *        the n per-row medians
 */
#if defined(RSI_BUILD_SN)
static RSI_V
FUNCTION(rsi,Sn0) (const BASE sorted_data[], const size_t stride,
                   const size_t n, BASE work[])
{
  RSI_V *d = (RSI_V *) work;

  const int ni = (int) n;
  const int np1_2 = (ni + 1) / 2;
  int i, half, Amin, Amax, even, length;
  int leftA, leftB, nA, nB, tryA, tryB, rightA, rightB;

  if (n < 2)
    return (RSI_V) 0;

  d[0] = RSI_DIFF(sorted_data[(ni / 2) * stride],
                  sorted_data[0]);

  /* first half */
  for (i = 2; i <= np1_2; ++i)
    {
#if defined(FP)
      /* the legacy code declares medA/medB as double for every BASE */
      double medA, medB;
#else
      RSI_V medA, medB;
#endif

      nA = i - 1;
      nB = ni - i;
      leftA = leftB = 1;
      rightA = rightB = nB;
      Amin = (nB - nA) / 2 + 1;
      Amax = (nB - nA) / 2 + nA;

      while (leftA < rightA)
        {
          length = rightA - leftA + 1;
          even = 1 - length % 2;
          half = (length - 1) / 2;
          tryA = leftA + half;
          tryB = leftB + half;

          if (tryA < Amin)
            {
              rightB = tryB;
              leftA = tryA + even;
            }
          else if (tryA > Amax)
            {
              rightA = tryA;
              leftB = tryB + even;
            }
          else
            {
              medA = RSI_DIFF(sorted_data[(i - 1) * stride],
                              sorted_data[(i - tryA + Amin - 2) * stride]);
              medB = RSI_DIFF(sorted_data[(tryB + i - 1) * stride],
                              sorted_data[(i - 1) * stride]);
              if (medA >= medB)
                {
                  rightA = tryA;
                  leftB = tryB + even;
                }
              else
                {
                  rightB = tryB;
                  leftA = tryA + even;
                }
            }
        }

      if (leftA > Amax)
        {
          d[i - 1] = RSI_DIFF(sorted_data[(leftB + i - 1) * stride],
                              sorted_data[(i - 1) * stride]);
        }
      else
        {
          medA = RSI_DIFF(sorted_data[(i - 1) * stride],
                          sorted_data[(i - leftA + Amin - 2) * stride]);
          medB = RSI_DIFF(sorted_data[(leftB + i - 1) * stride],
                          sorted_data[(i - 1) * stride]);
          d[i - 1] = (medA < medB) ? medA : medB;
        }
    }

  /* second half */
  for (i = np1_2 + 1; i <= ni - 1; ++i)
    {
#if defined(FP)
      double medA, medB;
#else
      RSI_V medA, medB;
#endif

      nA = ni - i;
      nB = i - 1;
      leftA = leftB = 1;
      rightA = rightB = nB;
      Amin = (nB - nA) / 2 + 1;
      Amax = (nB - nA) / 2 + nA;

      while (leftA < rightA)
        {
          length = rightA - leftA + 1;
          even = 1 - length % 2;
          half = (length - 1) / 2;
          tryA = leftA + half;
          tryB = leftB + half;

          if (tryA < Amin)
            {
              rightB = tryB;
              leftA = tryA + even;
            }
          else if (tryA > Amax)
            {
              rightA = tryA;
              leftB = tryB + even;
            }
          else
            {
              medA = RSI_DIFF(sorted_data[(i + tryA - Amin) * stride],
                              sorted_data[(i - 1) * stride]);
              medB = RSI_DIFF(sorted_data[(i - 1) * stride],
                              sorted_data[(i - tryB - 1) * stride]);
              if (medA >= medB)
                {
                  rightA = tryA;
                  leftB = tryB + even;
                }
              else
                {
                  rightB = tryB;
                  leftA = tryA + even;
                }
            }
        }

      if (leftA > Amax)
        {
          d[i - 1] = RSI_DIFF(sorted_data[(i - 1) * stride],
                              sorted_data[(i - leftB - 1) * stride]);
        }
      else
        {
          medA = RSI_DIFF(sorted_data[(i + leftA - Amin) * stride],
                          sorted_data[(i - 1) * stride]);
          medB = RSI_DIFF(sorted_data[(i - 1) * stride],
                          sorted_data[(i - leftB - 1) * stride]);
          d[i - 1] = (medA < medB) ? medA : medB;
        }
    }

  d[ni - 1] = RSI_DIFF(sorted_data[(ni - 1) * stride],
                       sorted_data[(np1_2 - 1) * stride]);

  return FUNCTION(rsi,select) (d, n, (size_t) (np1_2 - 1));
}
#endif /* RSI_BUILD_SN */

#undef RSI_V
#undef RSI_DIFF
