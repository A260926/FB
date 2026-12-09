// Feed a unit step through one channel of a designed filter and report the
// settled output.  Low pass designs should settle at their DC gain (1 for
// Butterworth and odd-order Chebyshev I), high pass designs at 0.
#include "DspFilters/Dsp.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

template <class F>
static double settle (F& f, long n)
{
  std::vector<double> buf (4096);
  double last = 0;
  for (long done = 0; done < n; )
  {
    int m = (int) std::min<long> (4096, n - done);
    for (int i = 0; i < m; ++i) buf[i] = 1.0;
    double* ch[1] = { buf.data() };
    f.process (m, ch);
    last = buf[m - 1];
    done += m;
  }
  return last;
}

int main (int argc, char** argv)
{
  if (argc < 6)
  {
    fprintf (stderr, "usage: %s lp|hp|cheb1 order fs_hz fc_hz seconds [ripple_db]\n", argv[0]);
    return 2;
  }
  const char* kind = argv[1];
  int order = atoi (argv[2]);
  double fs = atof (argv[3]), fc = atof (argv[4]), sec = atof (argv[5]);
  double ripple = argc > 6 ? atof (argv[6]) : 0.5;
  long n = (long) (sec * fs);
  double y, expect;
  if (!strcmp (kind, "lp"))
  {
    Dsp::SimpleFilter <Dsp::Butterworth::LowPass <16>, 1> f;
    f.setup (order, fs, fc);
    y = settle (f, n); expect = 1;
  }
  else if (!strcmp (kind, "hp"))
  {
    Dsp::SimpleFilter <Dsp::Butterworth::HighPass <16>, 1> f;
    f.setup (order, fs, fc);
    y = settle (f, n); expect = 0;
  }
  else
  {
    Dsp::SimpleFilter <Dsp::ChebyshevI::LowPass <16>, 1> f;
    f.setup (order, fs, fc, ripple);
    y = settle (f, n); expect = (order & 1) ? 1 : std::pow (10., -ripple / 20);
  }
  printf ("%-5s order=%-2d fs=%-8g fc=%-8g t=%-7gs  y=%.15f  y-expected=%+.3e\n",
          kind, order, fs, fc, sec, y, y - expect);
  return 0;
}
