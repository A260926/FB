/* smallamp.c -- small-amplitude integer regression, printed for diffing */

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <limits.h>
#include <gsl/gsl_statistics.h>
#include <gsl/gsl_sort.h>

static unsigned long long rng = 777;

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

#define CASE(NAME, T, SORT, STATS, CENTER, SCALE)                           \
  do {                                                                      \
    static const size_t ns[] = { 2, 3, 5, 9, 13, 100, 999, 4001 };          \
    size_t k;                                                               \
    for (k = 0; k < sizeof (ns) / sizeof (ns[0]); ++k)                      \
      {                                                                     \
        size_t n = ns[k], i;                                                \
        T *x = malloc (n * sizeof (T));                                     \
        T *w = malloc (3 * n * sizeof (T));                                  \
        int *wi = malloc (5 * n * sizeof (int));                            \
        rng = 0x333 + n;                                                    \
        for (i = 0; i < n; ++i)                                             \
          x[i] = (T) ((long long) ((CENTER) + (SCALE) * gaussian ()));      \
        SORT (x, 1, n);                                                     \
        printf ("%s n=%zu Qn0=%lld Sn0=%lld Qn=%.17g Sn=%.17g\n", NAME, n,  \
                (long long) STATS##_Qn0_from_sorted_data (x, 1, n, w, wi),  \
                (long long) STATS##_Sn0_from_sorted_data (x, 1, n, w),      \
                STATS##_Qn_from_sorted_data (x, 1, n, w, wi),               \
                STATS##_Sn_from_sorted_data (x, 1, n, w));                  \
        free (x); free (w); free (wi);                                      \
      }                                                                     \
  } while (0)

int
main (void)
{
  CASE ("char", char, gsl_sort_char, gsl_stats_char, 0.0, 20.0);
  CASE ("uchar", unsigned char, gsl_sort_uchar, gsl_stats_uchar, 128.0, 20.0);
  CASE ("short", short, gsl_sort_short, gsl_stats_short, 0.0, 1000.0);
  CASE ("ushort", unsigned short, gsl_sort_ushort, gsl_stats_ushort,
        30000.0, 1000.0);
  CASE ("int", int, gsl_sort_int, gsl_stats_int, 0.0, 10000.0);
  CASE ("uint", unsigned int, gsl_sort_uint, gsl_stats_uint,
        1000000.0, 10000.0);
  CASE ("long", long, gsl_sort_long, gsl_stats_long, 0.0, 100000.0);
  CASE ("ulong", unsigned long, gsl_sort_ulong, gsl_stats_ulong,
        1000000.0, 100000.0);
  return 0;
}
