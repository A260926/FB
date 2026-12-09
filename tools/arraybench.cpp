// Throughput of an 8-channel array chain (16th order low pass + 12th order
// high pass, 48 kHz) processed in 4096-sample blocks.  Prints CPU ns per
// sample frame (all channels).
#include "DspFilters/Dsp.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <sys/resource.h>

static double cpu ()
{
  rusage r; getrusage (RUSAGE_SELF, &r);
  return r.ru_utime.tv_sec + r.ru_utime.tv_usec * 1e-6;
}

int main (int argc, char** argv)
{
  long frames = argc > 1 ? atol (argv[1]) : 4000000;
  const int C = 8, B = 4096;
  Dsp::SimpleFilter <Dsp::Butterworth::LowPass <16>, C> lp;
  Dsp::SimpleFilter <Dsp::Butterworth::HighPass <16>, C> hp;
  lp.setup (16, 48000, 40);
  hp.setup (12, 48000, 5);
  std::vector<std::vector<double> > buf (C, std::vector<double> (B));
  unsigned s = 12345;
  double sink = 0;
  double t0 = cpu ();
  for (long done = 0; done < frames; done += B)
  {
    double* ch[C];
    for (int c = 0; c < C; ++c)
    {
      for (int i = 0; i < B; ++i)
      {
        s = s * 1664525u + 1013904223u;
        buf[c][i] = (s >> 8) * (1.0 / 16777216.0) - 0.5;
      }
      ch[c] = buf[c].data ();
    }
    lp.process (B, ch);
    hp.process (B, ch);
    sink += buf[0][B - 1];
  }
  double t1 = cpu ();
  printf ("frames=%ld cpu_ns_per_frame=%.2f (checksum %.6g)\n", frames, (t1 - t0) * 1e9 / frames, sink);
  return 0;
}
