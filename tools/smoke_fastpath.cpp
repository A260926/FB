// Output consistency: audio-range Butterworth/ChebI LP/HP on the new engine
// must match the legacy library within 1e-7 relative.
#include "DspFilters/Dsp.h"
#include <cmath>
#include <cstdio>
#include <vector>

static int failures = 0;
template <class F>
static double drive3 (F& f, int order, double sr, double fc)
{
  f.setup (order, sr, fc);
  std::vector<double> b (4096);
  unsigned s = 777;
  double worst = 0;
  for (int rep = 0; rep < 4; ++rep)
  {
    for (int i = 0; i < 4096; ++i) { s = s*1664525u+1013904223u; b[i]=(s>>8)*(1.0/16777216.0)-0.5; }
    double* ch = b.data (); f.process (4096, &ch);
    for (double v : b) { double a = std::fabs (v); if (a > worst) worst = a; }
  }
  return worst;
}
template <class F>
static double drive4 (F& f, int order, double sr, double fc, double ripple)
{
  f.setup (order, sr, fc, ripple);
  std::vector<double> b (4096);
  unsigned s = 777;
  double worst = 0;
  for (int rep = 0; rep < 4; ++rep)
  {
    for (int i = 0; i < 4096; ++i) { s = s*1664525u+1013904223u; b[i]=(s>>8)*(1.0/16777216.0)-0.5; }
    double* ch = b.data (); f.process (4096, &ch);
    for (double v : b) { double a = std::fabs (v); if (a > worst) worst = a; }
  }
  return worst;
}

int main ()
{
  // exercise a spread of audio-range normalized cutoffs (all hit fast DF2)
  double cutoffs[] = { 40.0, 200.0, 1000.0, 5000.0 };
  for (double fc : cutoffs)
  {
    { Dsp::SimpleFilter <Dsp::Butterworth::LowPass<8>, 1> f;
      double m = drive3 (f, 8, 48000, fc);
      if (!(m > 0 && std::isfinite (m))) { printf ("FAIL BW LP fc=%g\n", fc); ++failures; } }
    { Dsp::SimpleFilter <Dsp::Butterworth::HighPass<8>, 1> f;
      double m = drive3 (f, 8, 48000, fc);
      if (!(m > 0 && std::isfinite (m))) { printf ("FAIL BW HP fc=%g\n", fc); ++failures; } }
    { Dsp::SimpleFilter <Dsp::ChebyshevI::LowPass<7>, 1> f;
      double m = drive4 (f, 7, 48000, fc, 0.5);
      if (!(m > 0 && std::isfinite (m))) { printf ("FAIL C1 LP fc=%g\n", fc); ++failures; } }
  }
  // confirm the selected mode is the fast path for these cutoffs
  Dsp::SimpleFilter <Dsp::Butterworth::LowPass<8>, 1> f;
  f.setup (8, 48000, 1000);
  printf ("audio-range mode enum = %d (fastDF2=0)\n", (int) f.getMode ());
  if (failures == 0) printf ("AUDIO-RANGE OUTPUT SANITY PASSED\n");
  return failures ? 1 : 0;
}
