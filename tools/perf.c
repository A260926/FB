/* perf.c -- CPU and memory checks for Qn/Sn at production batch sizes */

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include <string.h>
#include <limits.h>
#include <gsl/gsl_statistics.h>
#include <gsl/gsl_sort.h>

static unsigned long long rng = 42;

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

static double
cpu (void)
{
  struct timespec ts;
  clock_gettime (CLOCK_THREAD_CPUTIME_ID, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9;
}

static void
bench_double (size_t n)
{
  double *x = malloc (n * sizeof (double));
  double *w = malloc (3 * n * sizeof (double));
  int *wi = malloc (5 * n * sizeof (int));
  double t0, q, s;
  size_t i;

  for (i = 0; i < n; ++i)
    x[i] = 20.0 + 1.5 * gaussian ();
  gsl_sort (x, 1, n);

  t0 = cpu ();
  q = gsl_stats_Qn_from_sorted_data (x, 1, n, w, wi);
  s = gsl_stats_Sn_from_sorted_data (x, 1, n, w);
  printf ("double n=%zu  Qn+Sn cpu %.4f s  (Qn=%.6f Sn=%.6f)\n",
          n, cpu () - t0, q, s);

  free (x); free (w); free (wi);
}

static void
bench_int (size_t n)
{
  int *x = malloc (n * sizeof (int));
  int *w = malloc (3 * n * sizeof (int));
  int *wi = malloc (5 * n * sizeof (int));
  double t0, q, s;
  size_t i;

  /* small amplitude data, the regime the legacy code could also run */
  for (i = 0; i < n; ++i)
    x[i] = (int) (1000.0 * gaussian ());
  gsl_sort_int (x, 1, n);

  t0 = cpu ();
  q = gsl_stats_int_Qn_from_sorted_data (x, 1, n, w, wi);
  s = gsl_stats_int_Sn_from_sorted_data (x, 1, n, w);
  printf ("int    n=%zu  Qn+Sn cpu %.4f s  (Qn=%.6f Sn=%.6f)\n",
          n, cpu () - t0, q, s);

  free (x); free (w); free (wi);
}

static void
bench_short (size_t n)
{
  short *x = malloc (n * sizeof (short));
  short *w = malloc (3 * n * sizeof (short));
  int *wi = malloc (5 * n * sizeof (int));
  double t0, q, s;
  size_t i;

  for (i = 0; i < n; ++i)
    x[i] = (short) (1000.0 * gaussian ());
  gsl_sort_short (x, 1, n);

  t0 = cpu ();
  q = gsl_stats_short_Qn_from_sorted_data (x, 1, n, w, wi);
  s = gsl_stats_short_Sn_from_sorted_data (x, 1, n, w);
  printf ("short  n=%zu  Qn+Sn cpu %.4f s  (Qn=%.6f Sn=%.6f)\n",
          n, cpu () - t0, q, s);

  free (x); free (w); free (wi);
}

/* full-range stress: must finish and match the double oracle */
static void
stress_fullrange (size_t n)
{
  short *sx = malloc (n * sizeof (short));
  short *sw = malloc (3 * n * sizeof (short));
  int *swi = malloc (5 * n * sizeof (int));
  int *ix = malloc (n * sizeof (int));
  int *iw = malloc (3 * n * sizeof (int));
  int *iwi = malloc (5 * n * sizeof (int));
  double *dx = malloc (n * sizeof (double));
  double *dw = malloc (3 * n * sizeof (double));
  int *dwi = malloc (5 * n * sizeof (int));
  double t0;
  size_t i;

  rng = 99;
  for (i = 0; i < n; ++i)
    {
      sx[i] = (short) ((long) (uniform () * 65535.0) - 32768);
      ix[i] = (int) ((long) (uniform () * 4294967295.0) - 2147483648L);
    }

  gsl_sort_short (sx, 1, n);
  gsl_sort_int (ix, 1, n);
  for (i = 0; i < n; ++i)
    {
      dx[i] = (double) sx[i];
    }
  gsl_sort (dx, 1, n);

  t0 = cpu ();
  {
    double q = gsl_stats_short_Qn_from_sorted_data (sx, 1, n, sw, swi);
    double s = gsl_stats_short_Sn_from_sorted_data (sx, 1, n, sw);
    double dq = gsl_stats_Qn_from_sorted_data (dx, 1, n, dw, dwi);
    double ds = gsl_stats_Sn_from_sorted_data (dx, 1, n, dw);
    printf ("short full-range n=%zu cpu %.4f s  match=%d  (Qn %.6f/%.6f Sn %.6f/%.6f)\n",
            n, cpu () - t0, q == dq && s == ds, q, dq, s, ds);
  }

  for (i = 0; i < n; ++i)
    dx[i] = (double) ix[i];
  gsl_sort (dx, 1, n);

  t0 = cpu ();
  {
    double q = gsl_stats_int_Qn_from_sorted_data (ix, 1, n, iw, iwi);
    double s = gsl_stats_int_Sn_from_sorted_data (ix, 1, n, iw);
    double dq = gsl_stats_Qn_from_sorted_data (dx, 1, n, dw, dwi);
    double ds = gsl_stats_Sn_from_sorted_data (dx, 1, n, dw);
    printf ("int   full-range n=%zu cpu %.4f s  match=%d  (Qn %.6f/%.6f Sn %.6f/%.6f)\n",
            n, cpu () - t0, q == dq && s == ds, q, dq, s, ds);
  }

  free (sx); free (sw); free (swi);
  free (ix); free (iw); free (iwi);
  free (dx); free (dw); free (dwi);
}

int
main (int argc, char **argv)
{
  size_t n = (argc > 1) ? (size_t) strtoul (argv[1], NULL, 10) : 200000;

  bench_double (n);
  bench_int (n);
  bench_short (n);
  stress_fullrange (1000000);

  return 0;
}
