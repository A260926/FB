/* edgefuzz.c -- tiny samples and termination fuzz vs the double oracle */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <signal.h>
#include <unistd.h>
#include <gsl/gsl_statistics.h>
#include <gsl/gsl_sort.h>

static unsigned long long rng = 12345;

static double
uniform (void)
{
  rng ^= rng << 13;
  rng ^= rng >> 7;
  rng ^= rng << 17;
  return ((rng >> 11) + 0.5) / 9007199254740992.0;
}

static int fails = 0;

static void
cmp_double (const char *tag, long long iv, double dv)
{
  if ((double) iv != dv)
    {
      printf ("FAIL %s: int %lld != double %.17g\n", tag, iv, dv);
      ++fails;
    }
}

int
main (void)
{
  size_t trial, n, i;

  /* watchdog: a genuine hang kills the process */
  signal (SIGALRM, SIG_DFL);
  alarm (60);

  /* 1. tiny samples n = 0,1,2 for short/int, vs double oracle */
  for (size_t nn = 0; nn <= 2; ++nn)
    {
      short xs[4] = { 5, -7, 3, -9 };
      int xi[4] = { 500000, -700000, 300000, -900000 };
      double dref[4];
      double dw[12];
      int dwi[20];
      short sw[12];
      int swi[20];
      int iw[12];
      int iwi[20];

      for (i = 0; i < nn; ++i) dref[i] = (double) xs[i];
      gsl_sort (dref, 1, nn);
      gsl_sort_short (xs, 1, nn);
      cmp_double ("short Qn0 tiny",
                  gsl_stats_short_Qn0_from_sorted_data (xs, 1, nn, sw, swi),
                  nn < 2 ? 0.0
                  : gsl_stats_Qn0_from_sorted_data (dref, 1, nn, dw, dwi));
      cmp_double ("short Sn0 tiny",
                  gsl_stats_short_Sn0_from_sorted_data (xs, 1, nn, sw),
                  nn < 2 ? 0.0
                  : gsl_stats_Sn0_from_sorted_data (dref, 1, nn, dw));

      for (i = 0; i < nn; ++i) dref[i] = (double) xi[i];
      gsl_sort (dref, 1, nn);
      gsl_sort_int (xi, 1, nn);
      cmp_double ("int Qn0 tiny",
                  gsl_stats_int_Qn0_from_sorted_data (xi, 1, nn, iw, iwi),
                  nn < 2 ? 0.0
                  : gsl_stats_Qn0_from_sorted_data (dref, 1, nn, dw, dwi));
      cmp_double ("int Sn0 tiny",
                  gsl_stats_int_Sn0_from_sorted_data (xi, 1, nn, iw),
                  nn < 2 ? 0.0
                  : gsl_stats_Sn0_from_sorted_data (dref, 1, nn, dw));

      printf ("n=%zu short Qn=%.6f Sn=%.6f | int Qn=%.6f Sn=%.6f\n", nn,
              gsl_stats_short_Qn_from_sorted_data (xs, 1, nn, sw, swi),
              gsl_stats_short_Sn_from_sorted_data (xs, 1, nn, sw),
              gsl_stats_int_Qn_from_sorted_data (xi, 1, nn, iw, iwi),
              gsl_stats_int_Sn_from_sorted_data (xi, 1, nn, iw));
    }

  /* 2. fuzz: 300 random int and short datasets, full range, odd/even n */
  for (trial = 0; trial < 300; ++trial)
    {
      n = 1 + (size_t) (uniform () * 3000.0);
      {
        int *x = malloc (n * sizeof (int));
        int *w = malloc (3 * n * sizeof (int));
        int *wi = malloc (5 * n * sizeof (int));
        double *d = malloc (n * sizeof (double));
        double *dw = malloc (3 * n * sizeof (double));
        int *dwi = malloc (5 * n * sizeof (int));

        for (i = 0; i < n; ++i)
          x[i] = (int) ((long) (uniform () * 4294967295.0) - 2147483648L);
        gsl_sort_int (x, 1, n);
        for (i = 0; i < n; ++i) d[i] = (double) x[i];
        gsl_sort (d, 1, n);

        if (n >= 2)
          {
            cmp_double ("fuzz int Qn0",
                        gsl_stats_int_Qn0_from_sorted_data (x, 1, n, w, wi),
                        gsl_stats_Qn0_from_sorted_data (d, 1, n, dw, dwi));
            cmp_double ("fuzz int Sn0",
                        gsl_stats_int_Sn0_from_sorted_data (x, 1, n, w),
                        gsl_stats_Sn0_from_sorted_data (d, 1, n, dw));
          }

        free (x); free (w); free (wi);
        free (d); free (dw); free (dwi);
      }
      {
        short *x = malloc (n * sizeof (short));
        short *w = malloc (3 * n * sizeof (short));
        int *wi = malloc (5 * n * sizeof (int));
        double *d = malloc (n * sizeof (double));
        double *dw = malloc (3 * n * sizeof (double));
        int *dwi = malloc (5 * n * sizeof (int));

        for (i = 0; i < n; ++i)
          x[i] = (short) ((long) (uniform () * 65535.0) - 32768);
        gsl_sort_short (x, 1, n);
        for (i = 0; i < n; ++i) d[i] = (double) x[i];
        gsl_sort (d, 1, n);

        if (n >= 2)
          {
            cmp_double ("fuzz short Qn0",
                        gsl_stats_short_Qn0_from_sorted_data (x, 1, n, w, wi),
                        gsl_stats_Qn0_from_sorted_data (d, 1, n, dw, dwi));
            cmp_double ("fuzz short Sn0",
                        gsl_stats_short_Sn0_from_sorted_data (x, 1, n, w),
                        gsl_stats_Sn0_from_sorted_data (d, 1, n, dw));
          }

        free (x); free (w); free (wi);
        free (d); free (dw); free (dwi);
      }
    }

  if (fails == 0)
    printf ("EDGE/FUZZ OK\n");
  else
    printf ("%d FAILURE(S)\n", fails);

  return fails ? 1 : 0;
}
