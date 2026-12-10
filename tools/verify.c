/* verify.c -- correctness verification for Qn/Sn
 *
 * Built twice: once against the new library, once against the legacy
 * library.  The floating point sections must print byte-identical
 * output.  The integer sections are checked against a double precision
 * oracle inside this same program.
 */

#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <limits.h>
#include <stdint.h>
#include <gsl/gsl_statistics.h>
#include <gsl/gsl_sort.h>

static unsigned long long rng = 0x9E3779B97F4A7C15ULL;

static double
uniform (void)
{
  rng ^= rng << 13;
  rng ^= rng >> 7;
  rng ^= rng << 17;
  return ((rng >> 11) + 0.5) / 9007199254740992.0;
}

static double
gaussian (void)
{
  return sqrt (-2.0 * log (uniform ())) * cos (2.0 * M_PI * uniform ());
}

static int failures = 0;

static void
check (int ok, const char *fmt, ...)
{
  va_list ap;
  va_start (ap, fmt);
  if (!ok)
    {
      printf ("  FAIL: ");
      vprintf (fmt, ap);
      printf ("\n");
      ++failures;
    }
  va_end (ap);
}

/* ---------------- floating point regression section ---------------- */

static void
fp_section (void)
{
  static const size_t sizes[] = { 1, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12, 13,
                                  16, 31, 63, 100, 999, 1000, 4001 };
  size_t si;

  printf ("== floating point ==\n");

  for (si = 0; si < sizeof (sizes) / sizeof (sizes[0]); ++si)
    {
      size_t n = sizes[si];
      size_t i;
      double *d = malloc (n * sizeof (double));
      double *dw = malloc (3 * n * sizeof (double));
      int *dwi = malloc (5 * n * sizeof (int));
      float *f = malloc (n * sizeof (float));
      float *fw = malloc (3 * n * sizeof (float));
      int *fwi = malloc (5 * n * sizeof (int));
      long double *ld = malloc (n * sizeof (long double));
      long double *ldw = malloc (3 * n * sizeof (long double));
      int *ldwi = malloc (5 * n * sizeof (int));

      rng = 0x1234567 + n;
      for (i = 0; i < n; ++i)
        {
          d[i] = 20.0 + 1.5 * gaussian ();
          f[i] = (float) d[i];
          ld[i] = (long double) d[i];
        }

      gsl_sort (d, 1, n);
      gsl_sort_float (f, 1, n);
      gsl_sort_long_double (ld, 1, n);

      printf ("n=%zu dbl Qn0=%a Qn=%.17g Sn0=%a Sn=%.17g\n", n,
              gsl_stats_Qn0_from_sorted_data (d, 1, n, dw, dwi),
              gsl_stats_Qn_from_sorted_data (d, 1, n, dw, dwi),
              gsl_stats_Sn0_from_sorted_data (d, 1, n, dw),
              gsl_stats_Sn_from_sorted_data (d, 1, n, dw));
      printf ("n=%zu flt Qn0=%a Qn=%.17g Sn0=%a Sn=%.17g\n", n,
              (double) gsl_stats_float_Qn0_from_sorted_data (f, 1, n, fw, fwi),
              gsl_stats_float_Qn_from_sorted_data (f, 1, n, fw, fwi),
              (double) gsl_stats_float_Sn0_from_sorted_data (f, 1, n, fw),
              gsl_stats_float_Sn_from_sorted_data (f, 1, n, fw));
      printf ("n=%zu ld  Qn0=%Lg Qn=%.17g Sn0=%Lg Sn=%.17g\n", n,
              gsl_stats_long_double_Qn0_from_sorted_data (ld, 1, n, ldw, ldwi),
              (double) gsl_stats_long_double_Qn_from_sorted_data (ld, 1, n, ldw, ldwi),
              gsl_stats_long_double_Sn0_from_sorted_data (ld, 1, n, ldw),
              (double) gsl_stats_long_double_Sn_from_sorted_data (ld, 1, n, ldw));

      /* NaN and infinity inputs: must keep the legacy convention */
      if (n >= 10)
        {
          rng = 0xABCDEF + n;
          for (i = 0; i < n; ++i)
            d[i] = gaussian ();
          d[2] = NAN;
          d[n / 2] = INFINITY;
          d[n - 3] = -INFINITY;
          gsl_sort (d, 1, n);
          printf ("n=%zu nan dbl Qn=%.17g Sn=%.17g\n", n,
                  gsl_stats_Qn_from_sorted_data (d, 1, n, dw, dwi),
                  gsl_stats_Sn_from_sorted_data (d, 1, n, dw));
        }

      free (d); free (dw); free (dwi);
      free (f); free (fw); free (fwi);
      free (ld); free (ldw); free (ldwi);
    }
}

/* -------- integer vs double oracle, generic via macro table --------- */

#define INT_CASE(NAME, T, SORT, STATS, IMIN, IMAX)                          \
  do {                                                                      \
    size_t i;                                                               \
    T *x = malloc (cap * sizeof (T));                                       \
    T *work = malloc (3 * cap * sizeof (T));                                \
    int *wi = malloc (5 * cap * sizeof (int));                              \
    double *ref = malloc (cap * sizeof (double));                           \
    double *dwork = malloc (3 * cap * sizeof (double));                     \
    int *dwi = malloc (5 * cap * sizeof (int));                             \
    double iq0, is0, dq0, ds0, iq, is, dq, ds;                              \
                                                                            \
    printf ("== %s ==\n", NAME);                                            \
                                                                            \
    for (unsigned pat = 0; pat < 7; ++pat)                                  \
      {                                                                     \
        size_t n = (pat == 0) ? 3 : (pat == 1 ? 7 : (pat == 2 ? 37 :        \
                       (pat == 3 ? 1000 : (pat == 4 ? 4001 :                \
                       (pat == 5 ? 1234 : 64)))));                          \
        rng = 0xBEEF * (pat + 1) + 17;                                      \
        for (i = 0; i < n; ++i)                                             \
          {                                                                 \
            switch (pat)                                                    \
              {                                                             \
              case 0: /* tiny random */                                    \
                x[i] = (T) ((long long) (uniform () * 11.0) - 5);           \
                break;                                                      \
              case 1: /* small amplitude gaussian, type-safe */          \
                {                                                         \
                  double span = (double) IMAX - (double) IMIN;            \
                  x[i] = (T) ((long long) ((double) IMIN + span * 0.5     \
                               + span * 0.1 * gaussian ()));              \
                }                                                         \
                break;                                                      \
              case 2: /* alternating extremes */                            \
                x[i] = (i & 1) ? IMAX : IMIN;                               \
                break;                                                      \
              case 3: /* uniform over the full range */                     \
                x[i] = (T) ((long long) (uniform () *                      \
                               ((double) IMAX - (double) IMIN))             \
                            + (double) IMIN);                                \
                break;                                                      \
              case 4: /* half at each limit, few in middle */               \
                x[i] = (i % 4 == 0) ? IMIN : (i % 4 == 1) ? IMAX :          \
                       (T) ((long long) (uniform () * 9.0) - 4);            \
                break;                                                      \
              case 5: /* ramp across full range */                          \
                x[i] = (T) ((long long) ((double) IMIN +                    \
                               ((double) IMAX - (double) IMIN) *            \
                               (double) i / (double) n));                   \
                break;                                                      \
              default: /* all equal at limit, one outlier */                \
                x[i] = IMAX;                                                \
                if (i == n / 2) x[i] = IMIN;                                \
                break;                                                      \
              }                                                             \
          }                                                                 \
                                                                            \
        SORT (x, 1, n);                                                     \
        for (i = 0; i < n; ++i) ref[i] = (double) x[i];                     \
        gsl_sort (ref, 1, n);                                               \
                                                                            \
        iq0 = (double) STATS##_Qn0_from_sorted_data (x, 1, n, work, wi);    \
        dq0 = gsl_stats_Qn0_from_sorted_data (ref, 1, n, dwork, dwi);       \
        is0 = (double) STATS##_Sn0_from_sorted_data (x, 1, n, work);        \
        ds0 = gsl_stats_Sn0_from_sorted_data (ref, 1, n, dwork);            \
        iq = STATS##_Qn_from_sorted_data (x, 1, n, work, wi);               \
        dq = gsl_stats_Qn_from_sorted_data (ref, 1, n, dwork, dwi);         \
        is = STATS##_Sn_from_sorted_data (x, 1, n, work);                   \
        ds = gsl_stats_Sn_from_sorted_data (ref, 1, n, dwork);              \
                                                                            \
        check (iq0 == dq0, "%s pat%u n=%zu Qn0 %g != double %g",            \
                NAME, pat, n, iq0, dq0);                                    \
        check (is0 == ds0, "%s pat%u n=%zu Sn0 %g != double %g",            \
                NAME, pat, n, is0, ds0);                                    \
        check (iq == dq, "%s pat%u n=%zu Qn %.17g != double %.17g",         \
                NAME, pat, n, iq, dq);                                      \
        check (is == ds, "%s pat%u n=%zu Sn %.17g != double %.17g",         \
                NAME, pat, n, is, ds);                                      \
      }                                                                     \
                                                                            \
    /* exact gain scaling; base amplitude shrinks per gain so the
     * scaled data never leaves the type range */                        \
    for (unsigned g = 1; g <= 4; ++g)                                       \
      {                                                                     \
        static const long gains[4] = { 2, 3, 7, 100 };                      \
        long gain = gains[g - 1];                                           \
        size_t n = 2000;                                                    \
        long long amp;                                                      \
        T *y = malloc (n * sizeof (T));                                     \
        rng = 0x55 + g;                                                     \
        amp = ((long long) IMAX) / gain;                                    \
        if (amp < 1) amp = 1;                                               \
        for (i = 0; i < n; ++i)                                             \
          {                                                                 \
            long long v = (long long) (uniform () * (2.0 * (double) amp))  \
                          - amp;                                            \
            if (v < IMIN) v = IMIN;                                         \
            if (v > IMAX) v = IMAX;                                         \
            y[i] = (T) v;                                                   \
          }                                                                 \
        SORT (y, 1, n);                                                     \
        for (i = 0; i < n; ++i)                                             \
          x[i] = (T) ((long long) y[i] * gain);                             \
        SORT (x, 1, n);                                                     \
        {                                                                   \
          double q1 = (double) STATS##_Qn0_from_sorted_data (y, 1, n,       \
                                                             work, wi);      \
          double s1 = (double) STATS##_Sn0_from_sorted_data (y, 1, n,       \
                                                             work);         \
          double q2 = (double) STATS##_Qn0_from_sorted_data (x, 1, n,       \
                                                             work, wi);      \
          double s2 = (double) STATS##_Sn0_from_sorted_data (x, 1, n,       \
                                                             work);         \
          check (q2 == q1 * (double) gain,                                  \
                "%s gain%ld Qn0 not exact scaling", NAME, gain);            \
          check (s2 == s1 * (double) gain,                                  \
                "%s gain%ld Sn0 not exact scaling", NAME, gain);            \
        }                                                                   \
        free (y);                                                           \
      }                                                                     \
                                                                            \
    /* strided access */                                                    \
    {                                                                       \
      size_t n = 700, k;                                                    \
      T *sx = malloc (3 * n * sizeof (T));                                  \
      rng = 0x77;                                                           \
      for (k = 0; k < n; ++k)                                               \
        {                                                                   \
          double span = (double) IMAX - (double) IMIN;                      \
          sx[3 * k] = (T) ((long long) ((double) IMIN + span * 0.5          \
                             + span * 0.1 * gaussian ()));                   \
        }                                                                   \
      for (k = 0; k < n; ++k) x[k] = sx[3 * k];                             \
      SORT (x, 1, n);                                                       \
      SORT (sx, 3, n);                                                      \
      iq = STATS##_Qn_from_sorted_data (sx, 3, n, work, wi);                \
      dq = STATS##_Qn_from_sorted_data (x, 1, n, work, wi);                 \
      is = STATS##_Sn_from_sorted_data (sx, 3, n, work);                    \
      ds = STATS##_Sn_from_sorted_data (x, 1, n, work);                     \
      check (iq == dq && is == ds, "%s stride mismatch", NAME);             \
      free (sx);                                                            \
    }                                                                     \
                                                                            \
    free (x); free (work); free (wi);                                       \
    free (ref); free (dwork); free (dwi);                                   \
  } while (0)

int
main (void)
{
  const size_t cap = 5000;

  fp_section ();

  INT_CASE ("char", char, gsl_sort_char, gsl_stats_char,
            CHAR_MIN, CHAR_MAX);
  INT_CASE ("uchar", unsigned char, gsl_sort_uchar, gsl_stats_uchar,
            0, UCHAR_MAX);
  INT_CASE ("short", short, gsl_sort_short, gsl_stats_short,
            SHRT_MIN, SHRT_MAX);
  INT_CASE ("ushort", unsigned short, gsl_sort_ushort, gsl_stats_ushort,
            0, USHRT_MAX);
  INT_CASE ("int", int, gsl_sort_int, gsl_stats_int,
            INT_MIN, INT_MAX);
  INT_CASE ("uint", unsigned int, gsl_sort_uint, gsl_stats_uint,
            0, UINT_MAX);
  /* long: restricted to values exactly representable in double (< 2^53) */
  INT_CASE ("long", long, gsl_sort_long, gsl_stats_long,
            -(1L << 40), (1L << 40));
  INT_CASE ("ulong", unsigned long, gsl_sort_ulong, gsl_stats_ulong,
            0, (1UL << 40));

  if (failures == 0)
    printf ("ALL INTEGER CHECKS PASSED\n");
  else
    printf ("%d CHECK(S) FAILED\n", failures);

  return failures ? 1 : 0;
}
