// Smoke test: filters that must remain on the legacy path still construct,
// process, and expose coefficients/response exactly as before.
#include "DspFilters/Dsp.h"
#include <cmath>
#include <cstdio>
#include <vector>

static int failures = 0;
static void check (bool cond, const char* what)
{
  if (!cond) { printf ("FAIL: %s\n", what); ++failures; }
}

template <class F>
static void exercise (F& f, const char* name)
{
  std::vector<double> buf (256);
  for (int i = 0; i < 256; ++i) buf[i] = std::sin (i * 0.05);
  double* ch = buf.data ();
  f.process (256, &ch);
  bool finite = true;
  for (double v : buf) if (!std::isfinite (v)) finite = false;
  check (finite, name);
  Dsp::complex_t r = f.response (0.01);
  check (std::isfinite (r.real ()) && std::isfinite (r.imag ()), name);
}

int main ()
{
  const double sr = 48000;

  { Dsp::SimpleFilter <Dsp::Bessel::BandPass<8>, 1> f;
    f.setup (8, sr, 1000, 200); exercise (f, "Bessel BP"); }
  { Dsp::SimpleFilter <Dsp::ChebyshevII::BandStop<8>, 1> f;
    f.setup (8, sr, 1200, 300, 40); exercise (f, "ChebII BS"); }
  { Dsp::SimpleFilter <Dsp::Legendre::HighPass<8>, 1> f;
    f.setup (8, sr, 200); exercise (f, "Legendre HP"); }
  { Dsp::SimpleFilter <Dsp::RBJ::LowPass, 1> f;
    f.setup (sr, 1000, 1.0); exercise (f, "RBJ LP"); }
  { Dsp::SimpleFilter <Dsp::Bessel::LowShelf<8>, 1> f;
    f.setup (8, sr, 500, 6.0); exercise (f, "Bessel LowShelf"); }
  { Dsp::SimpleFilter <Dsp::Butterworth::BandPass<8>, 1> f;
    f.setup (8, sr, 1000, 200); exercise (f, "Butterworth BP (legacy)"); }
  { Dsp::SimpleFilter <Dsp::ChebyshevI::BandStop<8>, 1> f;
    f.setup (8, sr, 1200, 300, 0.5); exercise (f, "ChebI BS (legacy)"); }

  // coefficient introspection on a legacy Cascade filter
  { Dsp::SimpleFilter <Dsp::Bessel::BandPass<8>, 1> f;
    f.setup (8, sr, 1000, 200);
    check (f[0].getA0 () == 1.0, "legacy coefficient view"); }

  if (failures == 0) printf ("ALL LEGACY-PATH SMOKE TESTS PASSED\n");
  else printf ("%d FAILURES\n", failures);
  return failures ? 1 : 0;
}
