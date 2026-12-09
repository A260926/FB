/* robust_report.c -- quick field report for the robust scale estimators
 *
 * Part 1 times the estimators on a large batch of readings.
 * Part 2 runs them on 16-bit counts from a two-level line signal at
 * several amplitudes and prints every estimate divided by the amplitude.
 *
 * usage: robust_report [n_large] [n_counts]
 */

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include <signal.h>
#include <unistd.h>
#include <sys/wait.h>
#include <gsl/gsl_statistics.h>
#include <gsl/gsl_sort.h>

static unsigned long long rng_state = 0x9E3779B97F4A7C15ULL;

static double
uniform (void)
{
  rng_state ^= rng_state << 13;
  rng_state ^= rng_state >> 7;
  rng_state ^= rng_state << 17;
  return ((rng_state >> 11) + 0.5) / 9007199254740992.0;
}

static double
gaussian (void)
{
  return sqrt (-2.0 * log (uniform ())) * cos (2.0 * M_PI * uniform ());
}

static double
cpu_seconds (void)
{
  return (double) clock () / CLOCKS_PER_SEC;
}

static void
large_batch (size_t n)
{
  double *x = malloc (n * sizeof (double));
  double *work = malloc (3 * n * sizeof (double));
  int *work_int = malloc (5 * n * sizeof (int));
  double t0, qn, sn, mad, tq, ts, tm;
  size_t i;

  for (i = 0; i < n; ++i)
    x[i] = 20.0 + 1.5 * gaussian ();

  gsl_sort (x, 1, n);

  t0 = cpu_seconds ();
  qn = gsl_stats_Qn_from_sorted_data (x, 1, n, work, work_int);
  tq = cpu_seconds () - t0;

  t0 = cpu_seconds ();
  sn = gsl_stats_Sn_from_sorted_data (x, 1, n, work);
  ts = cpu_seconds () - t0;

  t0 = cpu_seconds ();
  mad = gsl_stats_mad (x, 1, n, work);
  tm = cpu_seconds () - t0;

  printf ("large batch, n = %zu readings (true sigma 1.5)\n", n);
  printf ("  Qn  = %.6f   cpu %.3f s\n", qn, tq);
  printf ("  Sn  = %.6f   cpu %.3f s\n", sn, ts);
  printf ("  MAD = %.6f   cpu %.3f s\n\n", mad, tm);

  free (x);
  free (work);
  free (work_int);
}

/* run one estimator in a child so a bad call does not end the report */
static void
run_isolated (const char *label, double (*fn) (const short *, size_t, short *, int *),
              const short *x, size_t n, short *work, int *work_int, double amp)
{
  int fd[2];
  pid_t pid;
  int status;
  double value;

  if (pipe (fd) != 0)
    return;

  fflush (stdout);
  pid = fork ();
  if (pid == 0)
    {
      close (fd[0]);
      alarm (5);
      value = fn (x, n, work, work_int);
      if (write (fd[1], &value, sizeof (value)) != (ssize_t) sizeof (value))
        _exit (2);
      _exit (0);
    }

  close (fd[1]);
  waitpid (pid, &status, 0);
  if (WIFEXITED (status) && WEXITSTATUS (status) == 0
      && read (fd[0], &value, sizeof (value)) == (ssize_t) sizeof (value))
    printf ("  %s/amp = %8.5f", label, value / amp);
  else if (WIFSIGNALED (status))
    printf ("  %s: no result (signal %d)", label, WTERMSIG (status));
  else
    printf ("  %s: no result", label);
  close (fd[0]);
}

static double
call_qn (const short *x, size_t n, short *work, int *work_int)
{
  return gsl_stats_short_Qn_from_sorted_data (x, 1, n, work, work_int);
}

static double
call_sn (const short *x, size_t n, short *work, int *work_int)
{
  (void) work_int;
  return gsl_stats_short_Sn_from_sorted_data (x, 1, n, work);
}

static void
two_level_counts (size_t n)
{
  const double amps[] = { 2000.0, 6000.0, 10000.0, 14000.0, 20000.0, 28000.0 };
  short *x = malloc (n * sizeof (short));
  short *work = malloc (3 * n * sizeof (short));
  int *work_int = malloc (5 * n * sizeof (int));
  double *dwork = malloc (n * sizeof (double));
  size_t i, a;

  printf ("two-level line, n = %zu 16-bit counts, levels at +/-amp\n", n);

  for (a = 0; a < sizeof (amps) / sizeof (amps[0]); ++a)
    {
      const double amp = amps[a];

      rng_state = 0x243F6A8885A308D3ULL;
      for (i = 0; i < n; ++i)
        {
          double level = (uniform () < 0.5) ? -amp : amp;
          double v = level + 0.02 * amp * gaussian ();
          if (v > 32767.0) v = 32767.0;
          if (v < -32768.0) v = -32768.0;
          x[i] = (short) lrint (v);
        }

      gsl_sort_short (x, 1, n);

      printf ("  amp %6.0f:", amp);
      run_isolated ("Qn", call_qn, x, n, work, work_int, amp);
      run_isolated ("Sn", call_sn, x, n, work, work_int, amp);
      printf ("  MAD/amp = %8.5f\n", gsl_stats_short_mad (x, 1, n, dwork) / amp);
    }

  free (x);
  free (work);
  free (work_int);
  free (dwork);
}

int
main (int argc, char *argv[])
{
  size_t n_large = (argc > 1) ? (size_t) strtoul (argv[1], NULL, 10) : 200000;
  size_t n_counts = (argc > 2) ? (size_t) strtoul (argv[2], NULL, 10) : 4001;

  large_batch (n_large);
  two_level_counts (n_counts);

  return 0;
}
