// film_target.cpp -- TASK_CHECK registration for the ThinFilm / FilmTracer task.
//
// Three groups are registered for task_support/driver.c:
//   optics     : independent interfaces, Airy/phase references, oblique and
//                reversed stacks, zero thickness, layer splitting, thick
//                absorbing/evanescent stability, input/query validation
//   coherence  : coherent vs incoherent anchors, complete power round trips,
//                hybrid coherent-block / incoherent-gap composition
//   transport  : real Triangle film sheets + Sphere endpoints through the
//                production BSP, product merging, back-side order, occlusion,
//                budgets, wavelength-count query invariance, interleaved
//                tracers and a 96x64 TGA preview read back and checked
//
// This file defines no main(); task_support/driver.c provides it.

#include "task_support/check.h"

#include "ThinFilm.h"
#include "FilmTracer.h"
#include "RayTracer.h"
#include "Image.h"
#include "Triangle.h"
#include "Sphere.h"
#include "Ray.h"
#include "Vector.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace {

const double kPi = 3.14159265358979323846;

bool nearEq(double a, double b, double tol) {
   if (!std::isfinite(a) || !std::isfinite(b)) return false;
   return std::fabs(a - b) <= tol;
}

bool inUnit(double x, double tol = 1.0e-9) {
   return std::isfinite(x) && x >= -tol && x <= 1.0 + tol;
}

std::vector<double> wlGrid(const double* values, int n) {
   return std::vector<double>(values, values + n);
}

std::vector<double> constantSpectrum(std::size_t n, double v) {
   return std::vector<double>(n, v);
}

std::vector<double> normalizedWeights(const double* raw, int n) {
   double sum = 0.0;
   for (int i = 0; i < n; ++i) sum += raw[i];
   std::vector<double> w(n);
   for (int i = 0; i < n; ++i) w[i] = raw[i] / sum;
   return w;
}

ThinFilm* createFilmOrNull(const std::vector<double>& wl,
                           const std::vector<double>& nL,
                           const std::vector<double>& nR,
                           const std::vector<ThinFilmLayer>& layers) {
   std::string reason;
   ThinFilm* film = ThinFilm::create(wl, nL, nR, layers, reason);
   if (film == nullptr) {
      std::fprintf(stderr, "unexpected ThinFilm create failure: %s\n", reason.c_str());
   }
   return film;
}

RayTracer* makeScene(const std::string& text) {
   RayTracer* scene = new RayTracer(96, 64, 4, 1, 1);
   std::istringstream in(text);
   scene->readScene(in);  // builds scene->bsp
   return scene;
}

// ---------------------------------------------------------------------------
// Independent numerical references (written separately from ThinFilm.cpp).
// ---------------------------------------------------------------------------

namespace ref {

using Cx = std::complex<double>;

Cx forwardG(Cx N, double q) {
   Cx g = std::sqrt(N * N - Cx(q * q, 0.0));
   if (g.imag() < 0.0 || (g.imag() == 0.0 && g.real() < 0.0)) g = -g;
   return g;
}

struct RT { double R; double T; };

// Direct Byrnes characteristic-matrix reference using cos/sin.  Only used
// for stacks whose complex phase arguments stay moderate (all test layers
// here are thin or weakly absorbing), so the large-exponent issue never
// arises in the reference itself.
RT transferMatrix(const std::vector<ThinFilmLayer>& layers,
                  double nL, double nR, double lambdaNm,
                  double cos0, int pol) {
   double q = nL * std::sqrt(std::max(0.0, 1.0 - cos0 * cos0));
   Cx NL(nL, 0.0), NR(nR, 0.0), cL(cos0, 0.0);
   Cx etaL = (pol == 0) ? NL * cL : NL / cL;
   Cx cR = forwardG(NR, q) / NR;
   Cx etaR = (pol == 0) ? NR * cR : NR / cR;

   Cx M11(1, 0), M12(0, 0), M21(0, 0), M22(1, 0);
   for (std::size_t i = 0; i < layers.size(); ++i) {
      Cx N(layers[i].n, layers[i].k);
      Cx g = forwardG(N, q);
      Cx c = g / N;
      Cx eta = (pol == 0) ? g : N / c;
      double scale = 2.0 * kPi * layers[i].thicknessNm / lambdaNm;
      Cx delta = g * scale;
      Cx cd = std::cos(delta);
      Cx sd = std::sin(delta);
      Cx A = cd;
      Cx B = Cx(0, 1) * sd / eta;
      Cx C = Cx(0, 1) * eta * sd;
      Cx D = cd;
      // M_total = M_layer * M_total
      Cx n11 = A * M11 + B * M21;
      Cx n12 = A * M12 + B * M22;
      Cx n21 = C * M11 + D * M21;
      Cx n22 = C * M12 + D * M22;
      M11 = n11; M12 = n12; M21 = n21; M22 = n22;
   }

   Cx den = (M21 - etaL * M22) - etaR * (M11 - etaL * M12);
   Cx r = (etaR * (M11 + etaL * M12) - (M21 + etaL * M22)) / den;
   Cx t = Cx(-2, 0) * etaL / den;
   double R = std::norm(r);
   double fi = etaL.real();
   double fo = etaR.real();
   double T = (fi > 0.0 && fo > 0.0) ? std::norm(t) * fo / fi : 0.0;
   return RT{R, T};
}

// Direct power Fresnel coefficients for a lossless interface with real cosines.
// The amplitude t is the tangential electric-field coefficient used by the
// recurrence; the normal power flux ratio is (nB*cB)/(nA*cA) for s and
// (nB*cA)/(nA*cB) for p (eta_s = n*c, eta_p = n/c).
RT interfacePower(double nA, double cA, double nB, double cB, int pol) {
   Cx r, t;
   double fluxRatio;
   if (pol == 0) {
      r = Cx(nA * cA - nB * cB, 0.0) / Cx(nA * cA + nB * cB, 0.0);
      t = Cx(2.0 * nA * cA, 0.0) / Cx(nA * cA + nB * cB, 0.0);
      fluxRatio = (nB * cB) / (nA * cA);
   } else {
      r = Cx(nA * cB - nB * cA, 0.0) / Cx(nA * cB + nB * cA, 0.0);
      t = Cx(2.0 * nA * cB, 0.0) / Cx(nA * cB + nB * cA, 0.0);
      fluxRatio = (nB * cA) / (nA * cB);
   }
   double R = std::norm(r);
   double T = fluxRatio * std::norm(t);
   return RT{R, T};
}

// Analytic Airy reflectance of a symmetric air|n|air coherent slab at normal.
double airyNormalR(double n, double dNm, double lambdaNm) {
   double r0 = (n - 1.0) / (n + 1.0);
   double R0 = r0 * r0;
   double delta = 2.0 * kPi * n * dNm / lambdaNm;
   double sin2 = std::sin(delta);
   sin2 *= sin2;
   double F = 4.0 * R0 / (1.0 - R0) / (1.0 - R0);
   return F * sin2 / (1.0 + F * sin2);
}

// Independent incoherent slab power series (all round trips summed).
RT incoherentSlab(double n, double lambdaNm, double c0,
                  double nL, double nR, int pol) {
   (void)lambdaNm;  // thickness phase is randomized; power result is d-independent
   double q = nL * std::sqrt(std::max(0.0, 1.0 - c0 * c0));
   double cL = c0;
   double cG = std::sqrt(std::max(0.0, 1.0 - (q / n) * (q / n)));
   double cR = (q <= nR) ? std::sqrt(std::max(0.0, 1.0 - (q / nR) * (q / nR))) : 0.0;

   RT rAL = interfacePower(nL, cL, n, cG, pol);
   RT tAL = interfacePower(nL, cL, n, cG, pol);
   RT rAR = interfacePower(n, cG, nL, cL, pol);
   RT tAR = interfacePower(n, cG, nL, cL, pol);
   RT rBL = (q <= nR) ? interfacePower(n, cG, nR, cR, pol) : RT{1.0, 0.0};
   RT tBL = (q <= nR) ? interfacePower(n, cG, nR, cR, pol) : RT{0.0, 0.0};

   double D = 1.0 - rAR.R * rBL.R;
   double R = rAL.R + tAL.T * tAR.T * rBL.R / D;
   double T = tAL.T * tBL.T / D;
   return RT{R, T};
}

// Independent hybrid fold: coherent blocks solved by the TM reference,
// incoherent gaps combined with the same directional power series convention.
RT hybridFold(const std::vector<ThinFilmLayer>& ordered,
              double nL, double nR, double lambdaNm, double c0, int pol) {
   double q = nL * std::sqrt(std::max(0.0, 1.0 - c0 * c0));
   std::vector<std::vector<ThinFilmLayer> > blocks;
   std::vector<ThinFilmLayer> gaps;
   std::vector<ThinFilmLayer> cur;
   for (std::size_t i = 0; i < ordered.size(); ++i) {
      if (ordered[i].coherent) {
         cur.push_back(ordered[i]);
      } else {
         blocks.push_back(cur);
         cur.clear();
         gaps.push_back(ordered[i]);
      }
   }
   blocks.push_back(cur);
   int m = static_cast<int>(gaps.size());
   if (m == 0) return transferMatrix(ordered, nL, nR, lambdaNm, c0, pol);

   struct PC { double Rl, Tl, Rr, Tr; };
   std::vector<PC> pc(blocks.size());
   for (int k = 0; k <= m; ++k) {
      double bl = (k == 0) ? nL : gaps[k - 1].n;
      double br = (k == m) ? nR : gaps[k].n;
      double cosL = std::sqrt(std::max(0.0, 1.0 - (q / bl) * (q / bl)));
      RT f = transferMatrix(blocks[k], bl, br, lambdaNm, cosL, pol);
      std::vector<ThinFilmLayer> rev(blocks[k].rbegin(), blocks[k].rend());
      double cosR = std::sqrt(std::max(0.0, 1.0 - (q / br) * (q / br)));
      RT b = transferMatrix(rev, br, bl, lambdaNm, cosR, pol);
      pc[k] = {f.R, f.T, b.R, b.T};
   }
   double Rl = pc[0].Rl, Tl = pc[0].Tl, Rr = pc[0].Rr, Tr = pc[0].Tr;
   for (int k = 0; k < m; ++k) {
      const PC& b = pc[k + 1];
      double D = 1.0 - Rr * b.Rl;
      double nRl = Rl + Tl * Tr * b.Rl / D;
      double nTl = Tl * b.Tl / D;
      double nRr = b.Rr + b.Tr * b.Tl * Rr / D;
      double nTr = b.Tr * Tr / D;
      Rl = nRl; Tl = nTl; Rr = nRr; Tr = nTr;
   }
   return RT{Rl, Tl};
}

Cx interfaceR0(Cx NA, Cx cA, Cx NB, Cx cB, int pol) {
   if (pol == 0) {
      Cx a = NA * cA, b = NB * cB;
      return (a - b) / (a + b);
   }
   Cx a = NA * cB, b = NB * cA;
   return (a - b) / (a + b);
}

// Independent power Fresnel reflectance at a single absorbing interface,
// used as the thick-absorber limiting reference.
double absorbingInterfaceR(double nInc, double cInc,
                           double n, double k, double lambdaNm, int pol) {
   (void)lambdaNm;
   Cx NI(nInc, 0.0);
   Cx N(n, k);
   double q = nInc * std::sqrt(std::max(0.0, 1.0 - cInc * cInc));
   Cx cI(cInc, 0.0);
   Cx g = forwardG(N, q);
   Cx c = g / N;
   Cx r = interfaceR0(NI, cI, N, c, pol);
   return std::norm(r);
}

}  // namespace ref

// ===========================================================================
// GROUP optics
// ===========================================================================

static int case_optics_single_interface(void) {
   const double wl[1] = {550.0};
   std::vector<double> W = wlGrid(wl, 1);
   std::vector<double> nL(1, 1.0), nR(1, 1.5);
   // A zero-thickness layer is ignored -> the resource is the bare air|1.5 interface.
   std::vector<ThinFilmLayer> layers;
   layers.push_back(ThinFilmLayer(1.0, 0.0, 0.0, true));
   ThinFilm* film = createFilmOrNull(W, nL, nR, layers);
   TASK_CHECK(film != nullptr);
   if (!film) return 1;

   std::string reason;
   ThinFilmQueryResult q;

   // Normal incidence: R = ((1-1.5)/(1+1.5))^2 = 0.04, T power = 0.96.
   TASK_CHECK(film->query(0, 1.0, ThinFilmSide::Left, q, reason));
   TASK_CHECK(reason.empty());
   TASK_CHECK(nearEq(q.s.R, 0.04, 1e-12));
   TASK_CHECK(nearEq(q.p.R, 0.04, 1e-12));
   TASK_CHECK(nearEq(q.s.T, 0.96, 1e-12));
   TASK_CHECK(nearEq(q.p.T, 0.96, 1e-12));
   TASK_CHECK(nearEq(q.R, 0.04, 1e-12) && nearEq(q.T, 0.96, 1e-12));
   TASK_CHECK(nearEq(q.s.A, 0.0, 1e-12) && nearEq(q.p.A, 0.0, 1e-12));
   TASK_CHECK(inUnit(q.s.R) && inUnit(q.s.T) && inUnit(q.s.A));
   TASK_CHECK(nearEq(q.s.R + q.s.T + q.s.A, 1.0, 1e-12));

   // Oblique c = 0.6 against independent power Fresnel.
   const double c = 0.6;
   double qtan = 1.0 * std::sqrt(1.0 - c * c);
   double cT = std::sqrt(std::max(0.0, 1.0 - (qtan / 1.5) * (qtan / 1.5)));
   TASK_CHECK(film->query(0, c, ThinFilmSide::Left, q, reason));
   for (int pol = 0; pol < 2; ++pol) {
      ref::RT expect = ref::interfacePower(1.0, c, 1.5, cT, pol);
      double gotR = (pol == 0) ? q.s.R : q.p.R;
      double gotT = (pol == 0) ? q.s.T : q.p.T;
      TASK_CHECK(nearEq(gotR, expect.R, 1e-12));
      TASK_CHECK(nearEq(gotT, expect.T, 1e-12));
      TASK_CHECK(nearEq(gotR + gotT + ((pol == 0) ? q.s.A : q.p.A), 1.0, 1e-12));
   }
   // Near-Brewster p reflectance is small and clearly below s.
   TASK_CHECK(q.p.R < q.s.R * 0.2);

   // Right side at normal sees the 1.5 | air interface (same power R=0.04).
   TASK_CHECK(film->query(0, 1.0, ThinFilmSide::Right, q, reason));
   TASK_CHECK(nearEq(q.R, 0.04, 1e-12) && nearEq(q.T, 0.96, 1e-12));

   delete film;
   return 0;
}

static int case_optics_airy_anchors(void) {
   const double wl[1] = {550.0};
   std::vector<double> W = wlGrid(wl, 1);
   std::vector<double> air(1, 1.0);
   std::string reason;

   // Mandated quarter-wave anchor: air | 1.5 layer, d = 550/(4*1.5) | air.
   {
      std::vector<ThinFilmLayer> layers;
      layers.push_back(ThinFilmLayer(1.5, 0.0, 550.0 / (4.0 * 1.5), true));
      ThinFilm* film = createFilmOrNull(W, air, air, layers);
      TASK_CHECK(film != nullptr);
      ThinFilmQueryResult q;
      TASK_CHECK(film->query(0, 1.0, ThinFilmSide::Left, q, reason));
      TASK_CHECK(nearEq(q.R, 0.14792899408284024, 1e-12));
      TASK_CHECK(nearEq(q.s.R, 0.14792899408284024, 1e-12));
      TASK_CHECK(nearEq(q.p.R, 0.14792899408284024, 1e-12));
      TASK_CHECK(nearEq(q.T, 1.0 - 0.14792899408284024, 1e-12));
      TASK_CHECK(inUnit(q.R) && inUnit(q.T) && inUnit(q.A));
      TASK_CHECK(nearEq(q.R + q.T + q.A, 1.0, 1e-12));
      // Stated task tolerance is 1e-8; our agreement is far tighter.
      TASK_CHECK(std::fabs(q.R - 0.14792899408284024) <= 1e-8);
      delete film;
   }

   // Half-wave thickness -> the layer is optically absent: R == 0.
   {
      std::vector<ThinFilmLayer> layers;
      layers.push_back(ThinFilmLayer(1.5, 0.0, 550.0 / (2.0 * 1.5), true));
      ThinFilm* film = createFilmOrNull(W, air, air, layers);
      TASK_CHECK(film != nullptr);
      ThinFilmQueryResult q;
      TASK_CHECK(film->query(0, 1.0, ThinFilmSide::Left, q, reason));
      TASK_CHECK(q.R < 1e-12);
      TASK_CHECK(nearEq(q.T, 1.0, 1e-12));
      delete film;
   }

   // Same quarter layer declared incoherent -> power-merged slab R = 1/13.
   {
      std::vector<ThinFilmLayer> layers;
      layers.push_back(ThinFilmLayer(1.5, 0.0, 550.0 / (4.0 * 1.5), false));
      ThinFilm* film = createFilmOrNull(W, air, air, layers);
      TASK_CHECK(film != nullptr);
      ThinFilmQueryResult q;
      TASK_CHECK(film->query(0, 1.0, ThinFilmSide::Left, q, reason));
      TASK_CHECK(nearEq(q.R, 0.07692307692307693, 1e-10));
      TASK_CHECK(nearEq(q.T, 12.0 / 13.0, 1e-10));
      TASK_CHECK(nearEq(q.R + q.T, 1.0, 1e-12));
      TASK_CHECK(std::fabs(q.R - 0.07692307692307693) <= 1e-8);
      delete film;
   }
   return 0;
}

static int case_optics_phase_reference(void) {
   const double wl[1] = {550.0};
   std::vector<double> W = wlGrid(wl, 1);
   std::vector<double> air(1, 1.0);
   std::string reason;

   // Analytic Airy phase integration over a thickness sweep at normal.
   const double dSet[] = {550.0 / (4.0 * 1.5), 550.0 / (2.0 * 1.5), 137.3, 250.0, 400.0, 61.7};
   for (std::size_t i = 0; i < sizeof(dSet) / sizeof(dSet[0]); ++i) {
      std::vector<ThinFilmLayer> layers;
      layers.push_back(ThinFilmLayer(1.5, 0.0, dSet[i], true));
      ThinFilm* film = createFilmOrNull(W, air, air, layers);
      TASK_CHECK(film != nullptr);
      ThinFilmQueryResult q;
      TASK_CHECK(film->query(0, 1.0, ThinFilmSide::Left, q, reason));
      double expect = ref::airyNormalR(1.5, dSet[i], 550.0);
      TASK_CHECK(nearEq(q.R, expect, 1e-10));
      TASK_CHECK(nearEq(q.R + q.T + q.A, 1.0, 1e-10));
      delete film;
   }
   // Phase periodicity: d and d + lambda/(2n) give the same reflectance.
   {
      double d0 = 90.0;
      double d1 = d0 + 550.0 / (2.0 * 1.5);
      std::vector<ThinFilmLayer> l0, l1;
      l0.push_back(ThinFilmLayer(1.5, 0.0, d0, true));
      l1.push_back(ThinFilmLayer(1.5, 0.0, d1, true));
      ThinFilm* f0 = createFilmOrNull(W, air, air, l0);
      ThinFilm* f1 = createFilmOrNull(W, air, air, l1);
      TASK_CHECK(f0 && f1);
      ThinFilmQueryResult q0, q1;
      TASK_CHECK(f0->query(0, 1.0, ThinFilmSide::Left, q0, reason));
      TASK_CHECK(f1->query(0, 1.0, ThinFilmSide::Left, q1, reason));
      TASK_CHECK(nearEq(q0.R, q1.R, 1e-10));
      delete f0; delete f1;
   }

   // Independent transfer-matrix reference for a multi-layer stack with
   // oblique incidence and asymmetric external media.
   std::vector<ThinFilmLayer> stack;
   stack.push_back(ThinFilmLayer(1.5, 0.0, 90.0, true));
   stack.push_back(ThinFilmLayer(2.0, 0.0, 60.0, true));
   stack.push_back(ThinFilmLayer(1.38, 0.0, 110.0, true));
   std::vector<double> nL(1, 1.0), nR(1, 1.5);
   ThinFilm* film = createFilmOrNull(W, nL, nR, stack);
   TASK_CHECK(film != nullptr);
   const double angles[] = {0.9, 0.6, 0.3};
   for (std::size_t a = 0; a < sizeof(angles) / sizeof(angles[0]); ++a) {
      ThinFilmQueryResult q;
      TASK_CHECK(film->query(0, angles[a], ThinFilmSide::Left, q, reason));
      for (int pol = 0; pol < 2; ++pol) {
         ref::RT expect = ref::transferMatrix(stack, 1.0, 1.5, 550.0, angles[a], pol);
         double gotR = (pol == 0) ? q.s.R : q.p.R;
         double gotT = (pol == 0) ? q.s.T : q.p.T;
         TASK_CHECK(nearEq(gotR, expect.R, 1e-9));
         TASK_CHECK(nearEq(gotT, expect.T, 1e-9));
         TASK_CHECK(inUnit(gotR) && inUnit(gotT));
      }
      TASK_CHECK(nearEq(q.s.R + q.s.T + q.s.A, 1.0, 1e-9));
      TASK_CHECK(nearEq(q.p.R + q.p.T + q.p.A, 1.0, 1e-9));
   }
   delete film;
   return 0;
}

static int case_optics_oblique_polarization(void) {
   const double wl[1] = {550.0};
   std::vector<double> W = wlGrid(wl, 1);
   std::vector<double> air(1, 1.0);
   std::vector<ThinFilmLayer> stack;
   stack.push_back(ThinFilmLayer(1.5, 0.0, 550.0 / (4.0 * 1.5), true));
   ThinFilm* film = createFilmOrNull(W, air, air, stack);
   TASK_CHECK(film != nullptr);
   std::string reason;
   const double angles[] = {0.95, 0.7, 0.5, 0.3};
   for (std::size_t a = 0; a < sizeof(angles) / sizeof(angles[0]); ++a) {
      ThinFilmQueryResult q;
      TASK_CHECK(film->query(0, angles[a], ThinFilmSide::Left, q, reason));
      for (int pol = 0; pol < 2; ++pol) {
         ref::RT e = ref::transferMatrix(stack, 1.0, 1.0, 550.0, angles[a], pol);
         double gotR = (pol == 0) ? q.s.R : q.p.R;
         double gotT = (pol == 0) ? q.s.T : q.p.T;
         TASK_CHECK(nearEq(gotR, e.R, 1e-10));
         TASK_CHECK(nearEq(gotT, e.T, 1e-10));
         TASK_CHECK(gotR >= -1e-12 && gotR <= 1.0 + 1e-12);
         TASK_CHECK(gotT >= -1e-12 && gotT <= 1.0 + 1e-12);
      }
      // Unpolarized average is exactly the mean of the two polarizations.
      TASK_CHECK(nearEq(q.R, 0.5 * (q.s.R + q.p.R), 1e-15));
      TASK_CHECK(nearEq(q.T, 0.5 * (q.s.T + q.p.T), 1e-15));
      TASK_CHECK(nearEq(q.A, 0.5 * (q.s.A + q.p.A), 1e-15));
   }
   delete film;
   return 0;
}

static int case_optics_reverse_asymmetric(void) {
   const double wl[1] = {550.0};
   std::vector<double> W = wlGrid(wl, 1);
   std::string reason;

   // Lossless asymmetric stack between identical air media: each direction
   // must match the TM reference built on the reversed order; transmission is
   // reciprocal (T_left == T_right) even though the layer order is asymmetric.
   std::vector<ThinFilmLayer> stack;
   stack.push_back(ThinFilmLayer(2.0, 0.0, 40.0, true));
   stack.push_back(ThinFilmLayer(1.4, 0.0, 70.0, true));
   std::vector<double> air(1, 1.0);
   ThinFilm* film = createFilmOrNull(W, air, air, stack);
   TASK_CHECK(film != nullptr);
   const double c = 0.8;
   ThinFilmQueryResult qL, qR;
   TASK_CHECK(film->query(0, c, ThinFilmSide::Left, qL, reason));
   TASK_CHECK(film->query(0, c, ThinFilmSide::Right, qR, reason));
   std::vector<ThinFilmLayer> rev(stack.rbegin(), stack.rend());
   for (int pol = 0; pol < 2; ++pol) {
      ref::RT eL = ref::transferMatrix(stack, 1.0, 1.0, 550.0, c, pol);
      ref::RT eR = ref::transferMatrix(rev, 1.0, 1.0, 550.0, c, pol);
      double lR = (pol == 0) ? qL.s.R : qL.p.R;
      double lT = (pol == 0) ? qL.s.T : qL.p.T;
      double rR = (pol == 0) ? qR.s.R : qR.p.R;
      double rT = (pol == 0) ? qR.s.T : qR.p.T;
      TASK_CHECK(nearEq(lR, eL.R, 1e-10) && nearEq(lT, eL.T, 1e-10));
      TASK_CHECK(nearEq(rR, eR.R, 1e-10) && nearEq(rT, eR.T, 1e-10));
      TASK_CHECK(nearEq(lT, rT, 1e-10));  // reciprocal power transmission
   }

   // Different external media: a Right query at cos cR (in the right medium)
   // must reverse order AND swap the media, matching the reversed TM stack.
   std::vector<double> nL(1, 1.0), nR(1, 1.5);
   ThinFilm* film2 = createFilmOrNull(W, nL, nR, stack);
   TASK_CHECK(film2 != nullptr);
   const double cLq = 0.9;
   double qtan = 1.0 * std::sqrt(1.0 - cLq * cLq);
   double cRq = std::sqrt(std::max(0.0, 1.0 - (qtan / 1.5) * (qtan / 1.5)));
   ThinFilmQueryResult qLeft, qRight;
   TASK_CHECK(film2->query(0, cLq, ThinFilmSide::Left, qLeft, reason));
   TASK_CHECK(film2->query(0, cRq, ThinFilmSide::Right, qRight, reason));
   for (int pol = 0; pol < 2; ++pol) {
      ref::RT eLeft = ref::transferMatrix(stack, 1.0, 1.5, 550.0, cLq, pol);
      ref::RT eRight = ref::transferMatrix(rev, 1.5, 1.0, 550.0, cRq, pol);
      double gLR = (pol == 0) ? qLeft.s.R : qLeft.p.R;
      double gLT = (pol == 0) ? qLeft.s.T : qLeft.p.T;
      double gRR = (pol == 0) ? qRight.s.R : qRight.p.R;
      double gRT = (pol == 0) ? qRight.s.T : qRight.p.T;
      TASK_CHECK(nearEq(gLR, eLeft.R, 1e-9) && nearEq(gLT, eLeft.T, 1e-9));
      TASK_CHECK(nearEq(gRR, eRight.R, 1e-9) && nearEq(gRT, eRight.T, 1e-9));
   }
   delete film;
   delete film2;
   return 0;
}

static int case_optics_zero_thickness(void) {
   const double wl[1] = {550.0};
   std::vector<double> W = wlGrid(wl, 1);
   std::vector<double> air(1, 1.0);
   std::string reason;

   // A zero-thickness coherent layer in the middle must be ignored entirely.
   std::vector<ThinFilmLayer> withZero;
   withZero.push_back(ThinFilmLayer(1.5, 0.0, 0.0, true));
   withZero.push_back(ThinFilmLayer(2.0, 0.0, 80.0, true));
   std::vector<ThinFilmLayer> withoutZero;
   withoutZero.push_back(ThinFilmLayer(2.0, 0.0, 80.0, true));
   ThinFilm* fz = createFilmOrNull(W, air, air, withZero);
   ThinFilm* fw = createFilmOrNull(W, air, air, withoutZero);
   TASK_CHECK(fz != nullptr && fw != nullptr);
   TASK_CHECK(fz->layerCount() == 1);  // zero layer removed at construction
   const double angles[] = {1.0, 0.7, 0.4};
   for (std::size_t a = 0; a < sizeof(angles) / sizeof(angles[0]); ++a) {
      ThinFilmQueryResult qz, qw;
      TASK_CHECK(fz->query(0, angles[a], ThinFilmSide::Left, qz, reason));
      TASK_CHECK(fw->query(0, angles[a], ThinFilmSide::Left, qw, reason));
      TASK_CHECK(nearEq(qz.R, qw.R, 1e-12) && nearEq(qz.T, qw.T, 1e-12));
      TASK_CHECK(nearEq(qz.s.R, qw.s.R, 1e-12) && nearEq(qz.p.T, qw.p.T, 1e-12));
   }

   // A zero-thickness INCOHERENT layer is discarded before the propagating-mode
   // check: with n=0.5 at c=0.5 its would-be q > n, but the resource is just air|air.
   std::vector<ThinFilmLayer> zeroIncoh;
   zeroIncoh.push_back(ThinFilmLayer(0.5, 0.0, 0.0, false));
   ThinFilm* fi = createFilmOrNull(W, air, air, zeroIncoh);
   TASK_CHECK(fi != nullptr);
   ThinFilmQueryResult qi;
   TASK_CHECK(fi->query(0, 0.5, ThinFilmSide::Left, qi, reason));
   TASK_CHECK(reason.empty());
   TASK_CHECK(nearEq(qi.R, 0.0, 1e-12) && nearEq(qi.T, 1.0, 1e-12));

   delete fz; delete fw; delete fi;
   return 0;
}

static int case_optics_split_layer(void) {
   const double wl[1] = {550.0};
   std::vector<double> W = wlGrid(wl, 1);
   std::vector<double> air(1, 1.0);
   std::string reason;

   // Split one complex (absorbing) coherent layer into two, then into three.
   const double Nn = 1.5, Nk = 0.35, D = 123.4;
   std::vector<ThinFilmLayer> whole;
   whole.push_back(ThinFilmLayer(Nn, Nk, D, true));
   std::vector<ThinFilmLayer> two;
   two.push_back(ThinFilmLayer(Nn, Nk, 40.0, true));
   two.push_back(ThinFilmLayer(Nn, Nk, D - 40.0, true));
   std::vector<ThinFilmLayer> three;
   three.push_back(ThinFilmLayer(Nn, Nk, 37.0, true));
   three.push_back(ThinFilmLayer(Nn, Nk, 51.0, true));
   three.push_back(ThinFilmLayer(Nn, Nk, D - 88.0, true));
   ThinFilm* fw = createFilmOrNull(W, air, air, whole);
   ThinFilm* f2 = createFilmOrNull(W, air, air, two);
   ThinFilm* f3 = createFilmOrNull(W, air, air, three);
   TASK_CHECK(fw && f2 && f3);
   const double angles[] = {1.0, 0.75, 0.5};
   for (std::size_t a = 0; a < sizeof(angles) / sizeof(angles[0]); ++a) {
      ThinFilmQueryResult qw, q2, q3;
      TASK_CHECK(fw->query(0, angles[a], ThinFilmSide::Left, qw, reason));
      TASK_CHECK(f2->query(0, angles[a], ThinFilmSide::Left, q2, reason));
      TASK_CHECK(f3->query(0, angles[a], ThinFilmSide::Left, q3, reason));
      TASK_CHECK(nearEq(qw.s.R, q2.s.R, 1e-12) && nearEq(qw.s.T, q2.s.T, 1e-12));
      TASK_CHECK(nearEq(qw.p.R, q2.p.R, 1e-12) && nearEq(qw.p.T, q2.p.T, 1e-12));
      TASK_CHECK(nearEq(qw.R, q3.R, 1e-12) && nearEq(qw.T, q3.T, 1e-12));
   }
   delete fw; delete f2; delete f3;
   return 0;
}

static int case_optics_thick_stability(void) {
   const double wl[1] = {550.0};
   std::vector<double> W = wlGrid(wl, 1);
   std::vector<double> air(1, 1.0);
   std::string reason;

   // Thick strongly absorbing coherent layer at the 1e6 nm limit: must stay
   // finite/stable, behave like the front absorbing interface, T -> 0.
   {
      std::vector<ThinFilmLayer> layers;
      layers.push_back(ThinFilmLayer(1.5, 10.0, 1.0e6, true));
      ThinFilm* film = createFilmOrNull(W, air, air, layers);
      TASK_CHECK(film != nullptr);
      const double angles[] = {1.0, 0.7};
      for (std::size_t a = 0; a < sizeof(angles) / sizeof(angles[0]); ++a) {
         ThinFilmQueryResult q;
         TASK_CHECK(film->query(0, angles[a], ThinFilmSide::Left, q, reason));
         TASK_CHECK(std::isfinite(q.R) && std::isfinite(q.T) && std::isfinite(q.A));
         TASK_CHECK(inUnit(q.R, 1e-9) && inUnit(q.T, 1e-9) && inUnit(q.A, 1e-9));
         TASK_CHECK(nearEq(q.R + q.T + q.A, 1.0, 1e-8));
         TASK_CHECK(q.T < 1e-20);
         double expectS = ref::absorbingInterfaceR(1.0, angles[a], 1.5, 10.0, 550.0, 0);
         double expectP = ref::absorbingInterfaceR(1.0, angles[a], 1.5, 10.0, 550.0, 1);
         TASK_CHECK(nearEq(q.s.R, expectS, 1e-9));
         TASK_CHECK(nearEq(q.p.R, expectP, 1e-9));
         TASK_CHECK(q.A > 0.0);  // absorbed light leaves the reflected/transmitted power
      }
      delete film;
   }

   // Thick lossless EVANESCENT layer (n=0.5 at c=0.5, q=0.866 > n): R = 1, T = 0.
   {
      std::vector<ThinFilmLayer> layers;
      layers.push_back(ThinFilmLayer(0.5, 0.0, 1.0e6, true));
      ThinFilm* film = createFilmOrNull(W, air, air, layers);
      TASK_CHECK(film != nullptr);
      ThinFilmQueryResult q;
      TASK_CHECK(film->query(0, 0.5, ThinFilmSide::Left, q, reason));
      TASK_CHECK(std::isfinite(q.R) && std::isfinite(q.T));
      TASK_CHECK(nearEq(q.R, 1.0, 1e-10));
      TASK_CHECK(q.T < 1e-20);
      TASK_CHECK(nearEq(q.A, 0.0, 1e-9));
      TASK_CHECK(nearEq(q.s.R, 1.0, 1e-10) && nearEq(q.p.R, 1.0, 1e-10));
      delete film;
   }

   // Thick propagating lossless layer stays finite and conserves power.
   {
      std::vector<ThinFilmLayer> layers;
      layers.push_back(ThinFilmLayer(1.5, 0.0, 1.0e6, true));
      ThinFilm* film = createFilmOrNull(W, air, air, layers);
      TASK_CHECK(film != nullptr);
      ThinFilmQueryResult q;
      TASK_CHECK(film->query(0, 0.7, ThinFilmSide::Left, q, reason));
      TASK_CHECK(std::isfinite(q.R) && std::isfinite(q.T) && std::isfinite(q.A));
      TASK_CHECK(inUnit(q.R) && inUnit(q.T));
      TASK_CHECK(nearEq(q.R + q.T + q.A, 1.0, 1e-8));
      delete film;
   }

   // Moderate absorbing layer vs the direct matrix reference (safe phase args).
   {
      std::vector<ThinFilmLayer> layers;
      layers.push_back(ThinFilmLayer(1.5, 0.5, 50.0, true));
      ThinFilm* film = createFilmOrNull(W, air, air, layers);
      TASK_CHECK(film != nullptr);
      ThinFilmQueryResult q;
      TASK_CHECK(film->query(0, 0.6, ThinFilmSide::Left, q, reason));
      for (int pol = 0; pol < 2; ++pol) {
         ref::RT e = ref::transferMatrix(layers, 1.0, 1.0, 550.0, 0.6, pol);
         double gotR = (pol == 0) ? q.s.R : q.p.R;
         double gotT = (pol == 0) ? q.s.T : q.p.T;
         TASK_CHECK(nearEq(gotR, e.R, 1e-10));
         TASK_CHECK(nearEq(gotT, e.T, 1e-10));
      }
      delete film;
   }
   return 0;
}

static int case_optics_validation(void) {
   std::string reason;
   std::vector<double> wl1(1, 550.0);
   std::vector<double> one(1, 1.0);
   std::vector<ThinFilmLayer> oneLayer;
   oneLayer.push_back(ThinFilmLayer(1.5, 0.0, 100.0, true));

   auto expectCreateFail = [&](const std::vector<double>& w,
                               const std::vector<double>& nL,
                               const std::vector<double>& nR,
                               const std::vector<ThinFilmLayer>& ls) {
      std::string r;
      ThinFilm* f = ThinFilm::create(w, nL, nR, ls, r);
      bool ok = (f == nullptr && !r.empty());
      if (f) delete f;
      return ok;
   };

   TASK_CHECK(expectCreateFail(std::vector<double>(), one, one, oneLayer));
   {
      std::vector<double> w65(65);
      for (int i = 0; i < 65; ++i) w65[i] = 300.0 + 9.0 * i;
      TASK_CHECK(expectCreateFail(w65, std::vector<double>(65, 1.0),
                                 std::vector<double>(65, 1.0), oneLayer));
   }
   TASK_CHECK(expectCreateFail(std::vector<double>(1, 299.0), one, one, oneLayer));
   TASK_CHECK(expectCreateFail(std::vector<double>(1, 901.0), one, one, oneLayer));
   TASK_CHECK(expectCreateFail(std::vector<double>(2, 500.0),
                              std::vector<double>(2, 1.0), std::vector<double>(2, 1.0),
                              std::vector<ThinFilmLayer>{ThinFilmLayer(), ThinFilmLayer()}));
   TASK_CHECK(expectCreateFail(std::vector<double>{550.0, 550.0},
                              std::vector<double>(2, 1.0), std::vector<double>(2, 1.0),
                              std::vector<ThinFilmLayer>{ThinFilmLayer()}));
   TASK_CHECK(expectCreateFail(std::vector<double>(1, std::nan("")), one, one, oneLayer));
   TASK_CHECK(expectCreateFail(wl1, std::vector<double>(1, 0.05), one, oneLayer));
   TASK_CHECK(expectCreateFail(wl1, std::vector<double>(1, 10.5), one, oneLayer));
   TASK_CHECK(expectCreateFail(wl1, std::vector<double>(1, std::nan("")), one, oneLayer));
   TASK_CHECK(expectCreateFail(wl1, one, std::vector<double>(1, -0.2), oneLayer));
   TASK_CHECK(expectCreateFail(wl1, wl1, wl1, oneLayer));  // index arrays wrong length
   TASK_CHECK(expectCreateFail(wl1, one, one, std::vector<ThinFilmLayer>()));
   {
      std::vector<ThinFilmLayer> many(65, ThinFilmLayer());
      TASK_CHECK(expectCreateFail(wl1, one, one, many));
   }
   TASK_CHECK(expectCreateFail(wl1, one, one,
                              std::vector<ThinFilmLayer>{ThinFilmLayer(0.05, 0.0, 100.0, true)}));
   TASK_CHECK(expectCreateFail(wl1, one, one,
                              std::vector<ThinFilmLayer>{ThinFilmLayer(11.0, 0.0, 100.0, true)}));
   TASK_CHECK(expectCreateFail(wl1, one, one,
                              std::vector<ThinFilmLayer>{ThinFilmLayer(1.5, -0.1, 100.0, true)}));
   TASK_CHECK(expectCreateFail(wl1, one, one,
                              std::vector<ThinFilmLayer>{ThinFilmLayer(1.5, 10.1, 100.0, true)}));
   TASK_CHECK(expectCreateFail(wl1, one, one,
                              std::vector<ThinFilmLayer>{ThinFilmLayer(1.5, 0.0, -1.0, true)}));
   TASK_CHECK(expectCreateFail(wl1, one, one,
                              std::vector<ThinFilmLayer>{ThinFilmLayer(1.5, 0.0, 1.0e6 + 1.0, true)}));
   TASK_CHECK(expectCreateFail(wl1, one, one,
                              std::vector<ThinFilmLayer>{ThinFilmLayer(1.5, 0.1, 100.0, false)}));

   // Valid resource plus illegal queries must fail with a reason, not zero light.
   ThinFilm* film = createFilmOrNull(wl1, one, one, oneLayer);
   TASK_CHECK(film != nullptr);
   ThinFilmQueryResult q;
   TASK_CHECK(!film->query(1, 1.0, ThinFilmSide::Left, q, reason) && !reason.empty());
   TASK_CHECK(!film->query(0, 0.0, ThinFilmSide::Left, q, reason) && !reason.empty());
   TASK_CHECK(!film->query(0, -0.3, ThinFilmSide::Left, q, reason) && !reason.empty());
   TASK_CHECK(!film->query(0, 1.0001, ThinFilmSide::Left, q, reason) && !reason.empty());
   TASK_CHECK(!film->query(0, std::nan(""), ThinFilmSide::Left, q, reason) && !reason.empty());
   TASK_CHECK(!film->query(0, 1.0, static_cast<ThinFilmSide>(9), q, reason) && !reason.empty());
   delete film;

   // Incoherent layer without a propagating mode at the query angle is illegal.
   std::vector<ThinFilmLayer> incohLow;
   incohLow.push_back(ThinFilmLayer(0.5, 0.0, 100.0, false));
   ThinFilm* fi = createFilmOrNull(wl1, one, one, incohLow);
   TASK_CHECK(fi != nullptr);
   TASK_CHECK(!fi->query(0, 0.5, ThinFilmSide::Left, q, reason) && !reason.empty());
   TASK_CHECK(!fi->query(0, 0.5, ThinFilmSide::Right, q, reason) && !reason.empty());
   TASK_CHECK(fi->query(0, 1.0, ThinFilmSide::Left, q, reason));  // q=0 propagates
   TASK_CHECK(reason.empty());
   delete fi;

   // Resource copies its inputs: mutating the caller vectors afterwards is safe.
   std::vector<double> wl2 = {450.0, 550.0};
   std::vector<double> nL2 = {1.0, 1.0};
   std::vector<double> nR2 = {1.0, 1.0};
   std::vector<ThinFilmLayer> ls2;
   ls2.push_back(ThinFilmLayer(1.5, 0.0, 91.6666666667, true));
   ThinFilm* fc = createFilmOrNull(wl2, nL2, nR2, ls2);
   TASK_CHECK(fc != nullptr);
   ThinFilmQueryResult qa, qb;
   TASK_CHECK(fc->query(1, 0.8, ThinFilmSide::Left, qa, reason));
   wl2[0] = 300.0; wl2[1] = 900.0; nL2[1] = 9.0; nR2[0] = 0.2; ls2[0].n = 9.0;
   TASK_CHECK(fc->query(1, 0.8, ThinFilmSide::Left, qb, reason));
   TASK_CHECK(nearEq(qa.R, qb.R, 1e-15) && nearEq(qa.T, qb.T, 1e-15));
   TASK_CHECK(fc->wavelengthCount() == 2 && nearEq(fc->wavelengthNm(1), 550.0, 0.0));
   delete fc;
   return 0;
}

// ===========================================================================
// GROUP coherence
// ===========================================================================

static int case_coherence_anchor_modes(void) {
   const double wl[1] = {550.0};
   std::vector<double> W = wlGrid(wl, 1);
   std::vector<double> air(1, 1.0);
   std::string reason;

   std::vector<ThinFilmLayer> coh;
   coh.push_back(ThinFilmLayer(1.5, 0.0, 550.0 / (4.0 * 1.5), true));
   std::vector<ThinFilmLayer> incoh;
   incoh.push_back(ThinFilmLayer(1.5, 0.0, 550.0 / (4.0 * 1.5), false));
   ThinFilm* fc = createFilmOrNull(W, air, air, coh);
   ThinFilm* fi = createFilmOrNull(W, air, air, incoh);
   TASK_CHECK(fc && fi);
   ThinFilmQueryResult qc, qi;
   TASK_CHECK(fc->query(0, 1.0, ThinFilmSide::Left, qc, reason));
   TASK_CHECK(fi->query(0, 1.0, ThinFilmSide::Left, qi, reason));
   TASK_CHECK(nearEq(qc.R, 0.14792899408284024, 1e-12));
   TASK_CHECK(nearEq(qi.R, 0.07692307692307693, 1e-10));
   TASK_CHECK(std::fabs(qc.R - qi.R) > 0.05);  // interference vs power merge differ

   // Incoherent power result is independent of thickness (phase randomized).
   const double dSet[] = {1.0, 91.6666666667, 500.0, 1.0e6};
   double refR = -1.0, refT = -1.0;
   for (std::size_t i = 0; i < sizeof(dSet) / sizeof(dSet[0]); ++i) {
      std::vector<ThinFilmLayer> ls;
      ls.push_back(ThinFilmLayer(1.5, 0.0, dSet[i], false));
      ThinFilm* f = createFilmOrNull(W, air, air, ls);
      TASK_CHECK(f != nullptr);
      ThinFilmQueryResult q;
      TASK_CHECK(f->query(0, 1.0, ThinFilmSide::Left, q, reason));
      if (i == 0) { refR = q.R; refT = q.T; }
      TASK_CHECK(nearEq(q.R, refR, 1e-12) && nearEq(q.T, refT, 1e-12));
      TASK_CHECK(nearEq(q.R + q.T, 1.0, 1e-12));
      delete f;
   }

   // Coherent response keeps the thickness fringe (quarter vs half differ).
   {
      std::vector<ThinFilmLayer> qd, hd;
      qd.push_back(ThinFilmLayer(1.5, 0.0, 550.0 / (4.0 * 1.5), true));
      hd.push_back(ThinFilmLayer(1.5, 0.0, 550.0 / (2.0 * 1.5), true));
      ThinFilm* fq = createFilmOrNull(W, air, air, qd);
      ThinFilm* fh = createFilmOrNull(W, air, air, hd);
      ThinFilmQueryResult qq, qh;
      TASK_CHECK(fq->query(0, 1.0, ThinFilmSide::Left, qq, reason));
      TASK_CHECK(fh->query(0, 1.0, ThinFilmSide::Left, qh, reason));
      TASK_CHECK(qq.R > 0.14 && qh.R < 1e-12);
      delete fq; delete fh;
   }
   delete fc; delete fi;
   return 0;
}

static int case_coherence_power_roundtrips(void) {
   const double wl[1] = {550.0};
   std::vector<double> W = wlGrid(wl, 1);
   std::vector<double> air(1, 1.0);
   std::vector<ThinFilmLayer> ls;
   ls.push_back(ThinFilmLayer(1.5, 0.0, 1234.0, false));  // thickness irrelevant
   ThinFilm* film = createFilmOrNull(W, air, air, ls);
   TASK_CHECK(film != nullptr);
   std::string reason;
   const double angles[] = {1.0, 0.8, 0.55};
   for (std::size_t a = 0; a < sizeof(angles) / sizeof(angles[0]); ++a) {
      ThinFilmQueryResult q;
      TASK_CHECK(film->query(0, angles[a], ThinFilmSide::Left, q, reason));
      for (int pol = 0; pol < 2; ++pol) {
         ref::RT e = ref::incoherentSlab(1.5, 550.0, angles[a], 1.0, 1.0, pol);
         double gotR = (pol == 0) ? q.s.R : q.p.R;
         double gotT = (pol == 0) ? q.s.T : q.p.T;
         TASK_CHECK(nearEq(gotR, e.R, 1e-10));
         TASK_CHECK(nearEq(gotT, e.T, 1e-10));
         TASK_CHECK(nearEq(gotR + gotT, 1.0, 1e-10));
      }
      // The full geometric series includes the light reflected back from the
      // far interface and returning; the first-bounce-only reflectance is the
      // bare air->n interface and is strictly smaller than the merged R.
      double qtan = std::sqrt(1.0 - angles[a] * angles[a]);
      double cG = std::sqrt(std::max(0.0, 1.0 - (qtan / 1.5) * (qtan / 1.5)));
      ref::RT first = ref::interfacePower(1.0, angles[a], 1.5, cG, 0);
      TASK_CHECK(q.s.R > first.R + 1e-6);
   }
   delete film;
   return 0;
}

static int case_coherence_hybrid_stack(void) {
   const double wl[1] = {550.0};
   std::vector<double> W = wlGrid(wl, 1);
   std::vector<double> air(1, 1.0);
   std::string reason;

   // Coherent block | incoherent gap | coherent block.
   std::vector<ThinFilmLayer> hybrid;
   hybrid.push_back(ThinFilmLayer(1.5, 0.0, 30.0, true));
   hybrid.push_back(ThinFilmLayer(2.0, 0.0, 500.0, false));
   hybrid.push_back(ThinFilmLayer(1.8, 0.0, 45.0, true));
   ThinFilm* film = createFilmOrNull(W, air, air, hybrid);
   TASK_CHECK(film != nullptr);
   for (std::size_t a = 0; a < 3; ++a) {
      const double c = (a == 0) ? 1.0 : (a == 1 ? 0.7 : 0.45);
      ThinFilmQueryResult q;
      TASK_CHECK(film->query(0, c, ThinFilmSide::Left, q, reason));
      for (int pol = 0; pol < 2; ++pol) {
         ref::RT e = ref::hybridFold(hybrid, 1.0, 1.0, 550.0, c, pol);
         double gotR = (pol == 0) ? q.s.R : q.p.R;
         double gotT = (pol == 0) ? q.s.T : q.p.T;
         TASK_CHECK(nearEq(gotR, e.R, 1e-9));
         TASK_CHECK(nearEq(gotT, e.T, 1e-9));
         TASK_CHECK(inUnit(gotR) && inUnit(gotT));
         TASK_CHECK(nearEq(gotR + gotT, 1.0, 1e-9));
      }
   }

   // Two incoherent gaps chained with three coherent blocks.
   std::vector<ThinFilmLayer> chained;
   chained.push_back(ThinFilmLayer(1.5, 0.0, 25.0, true));
   chained.push_back(ThinFilmLayer(2.0, 0.0, 400.0, false));
   chained.push_back(ThinFilmLayer(1.7, 0.0, 35.0, true));
   chained.push_back(ThinFilmLayer(1.35, 0.0, 600.0, false));
   chained.push_back(ThinFilmLayer(1.9, 0.0, 20.0, true));
   ThinFilm* film2 = createFilmOrNull(W, air, air, chained);
   TASK_CHECK(film2 != nullptr);
   ThinFilmQueryResult q2;
   TASK_CHECK(film2->query(0, 0.6, ThinFilmSide::Left, q2, reason));
   for (int pol = 0; pol < 2; ++pol) {
      ref::RT e = ref::hybridFold(chained, 1.0, 1.0, 550.0, 0.6, pol);
      double gotR = (pol == 0) ? q2.s.R : q2.p.R;
      double gotT = (pol == 0) ? q2.s.T : q2.p.T;
      TASK_CHECK(nearEq(gotR, e.R, 1e-9));
      TASK_CHECK(nearEq(gotT, e.T, 1e-9));
      TASK_CHECK(nearEq(gotR + gotT, 1.0, 1e-9));
   }
   delete film; delete film2;
   return 0;
}

// ===========================================================================
// GROUP transport
// ===========================================================================

static const char* kSingleFilmScene =
   "triangle -1.5 -1.5 0  1.5 -1.5 0  0 1.5 0  FlatColor 1 1 1 null\n"
   "sphere 0 0 -4 1  FlatColor 1 1 1 null\n";

static const char* kObliqueTwoFilmScene =
   "triangle -3 -2 0  3 -2 0  0 3 0  FlatColor 1 1 1 null\n"
   "triangle -0.6 -2 -3.2  5.4 -2 -3.2  2.4 3 -3.2  FlatColor 1 1 1 null\n"
   "sphere 4.8 0 -6.4 1.5  FlatColor 1 1 1 null\n";

static const char* kBackScene =
   "triangle -1 -1 0  1 -1 0  0 1 0  FlatColor 1 1 1 null\n"
   "sphere 0 0 -6 0.5  FlatColor 1 1 1 null\n";

static const char* kOcclusionScene =
   "triangle -1.5 -1.5 0  1.5 -1.5 0  0 1.5 0  FlatColor 1 1 1 null\n"
   "sphere 0 0 -3 0.6  FlatColor 1 1 1 null\n"
   "sphere 0 0 -6 1.0  FlatColor 1 1 1 null\n";

static const char* kSphereOnlyScene =
   "sphere 0 0 -4 1  FlatColor 1 1 1 null\n";

static std::vector<double> wl3() {
   const double w[3] = {450.0, 550.0, 650.0};
   return wlGrid(w, 3);
}

// Air/air single quarter-wave n=1.5 film on the W=3 grid (d tuned at 550).
static std::vector<ThinFilmLayer> quarterLayers() {
   std::vector<ThinFilmLayer> l;
   l.push_back(ThinFilmLayer(1.5, 0.0, 550.0 / (4.0 * 1.5), true));
   return l;
}

static int case_transport_single_film_merge(void) {
   std::vector<double> W = wl3();
   RayTracer scene(96, 64, 4, 1, 1);
   { std::istringstream in(kSingleFilmScene); scene.readScene(in); }
   TASK_CHECK(scene.bsp != nullptr);
   TASK_CHECK(scene.objects.size() == 2);
   Triangle* filmTri = static_cast<Triangle*>(scene.objects[0]);
   Sphere* sphere = static_cast<Sphere*>(scene.objects[1]);

   ThinFilm* film = createFilmOrNull(W, constantSpectrum(3, 1.0),
                                     constantSpectrum(3, 1.0), quarterLayers());
   TASK_CHECK(film != nullptr);
   FilmTracer tracer(scene, W);
   std::string reason;
   TASK_CHECK(tracer.bindFilm(filmTri, film, reason));
   TASK_CHECK(reason.empty());
   std::vector<double> emitter = {1.0, 1.0, 1.0};
   std::vector<double> background = {0.2, 0.3, 0.4};
   TASK_CHECK(tracer.bindEmitter(sphere, emitter, reason));
   TASK_CHECK(tracer.setBackground(background, reason));
   TASK_CHECK(tracer.setResponseWeights(constantSpectrum(3, 1.0),
                                        constantSpectrum(3, 1.0),
                                        constantSpectrum(3, 1.0), reason));

   FilmTraceOutput out;
   TASK_CHECK(tracer.traceRay(Vector(0, 0, 5), Vector(0, 0, -1), out));
   TASK_CHECK(out.complete);
   TASK_CHECK(out.bspQueries == 3);   // film branch + reflected miss + transmitted sphere
   TASK_CHECK(out.filmEvents == 1);
   TASK_CHECK(out.spectrum.size() == 3);

   for (std::size_t s = 0; s < 3; ++s) {
      ThinFilmQueryResult q;
      TASK_CHECK(film->query(s, 1.0, ThinFilmSide::Left, q, reason));
      double expected = q.R * background[s] + q.T * emitter[s];
      TASK_CHECK(nearEq(out.spectrum[s], expected, 1e-10));
   }
   // RGB is the dot product with the three weight groups, evaluated only now.
   for (int c = 0; c < 3; ++c) {
      double expected = out.spectrum[0] + out.spectrum[1] + out.spectrum[2];
      TASK_CHECK(nearEq(out.rgb[c], expected, 1e-12));
   }

   // Binding validation: a foreign/null binding is rejected with a reason.
   FilmTracer tracer2(scene, W);
   TASK_CHECK(!tracer2.bindFilm(nullptr, film, reason) && !reason.empty());
   TASK_CHECK(!tracer2.bindFilm(filmTri, nullptr, reason) && !reason.empty());
   TASK_CHECK(!tracer2.bindEmitter(reinterpret_cast<Object*>(0x1), emitter, reason) &&
              !reason.empty());
   std::vector<double> badSpec = {1.0, 2.0};
   TASK_CHECK(!tracer2.bindEmitter(sphere, badSpec, reason) && !reason.empty());

   delete film;
   return 0;
}

static int case_transport_two_film_products(void) {
   std::vector<double> W = wl3();
   RayTracer scene(96, 64, 4, 1, 1);
   { std::istringstream in(kObliqueTwoFilmScene); scene.readScene(in); }
   TASK_CHECK(scene.objects.size() == 3);
   Triangle* f1 = static_cast<Triangle*>(scene.objects[0]);
   Triangle* f2 = static_cast<Triangle*>(scene.objects[1]);
   Sphere* endpoint = static_cast<Sphere*>(scene.objects[2]);

   ThinFilm* film1 = createFilmOrNull(W, constantSpectrum(3, 1.0),
                                      constantSpectrum(3, 1.0), quarterLayers());
   std::vector<ThinFilmLayer> coat2;
   coat2.push_back(ThinFilmLayer(2.0, 0.0, 55.0, true));
   coat2.push_back(ThinFilmLayer(1.4, 0.0, 80.0, true));
   ThinFilm* film2 = createFilmOrNull(W, constantSpectrum(3, 1.0),
                                      constantSpectrum(3, 1.0), coat2);
   TASK_CHECK(film1 && film2);

   FilmTracer tracer(scene, W);
   std::string reason;
   TASK_CHECK(tracer.bindFilm(f1, film1, reason));
   TASK_CHECK(tracer.bindFilm(f2, film2, reason));
   TASK_CHECK(tracer.bindEmitter(endpoint, constantSpectrum(3, 1.0), reason));
   TASK_CHECK(tracer.setBackground(constantSpectrum(3, 0.0), reason));
   TASK_CHECK(tracer.setResponseWeights(constantSpectrum(3, 1.0 / 3.0),
                                        constantSpectrum(3, 1.0 / 3.0),
                                        constantSpectrum(3, 1.0 / 3.0), reason));

   // Oblique ray D=(0.6,0,-0.8) meets both +z-wound films at c=0.8 (Left).
   Vector origin(-3.0, 0.0, 4.0);
   Vector dir(0.6, 0.0, -0.8);
   FilmTraceOutput out;
   TASK_CHECK(tracer.traceRay(origin, dir, out));
   TASK_CHECK(out.complete);
   TASK_CHECK(out.filmEvents == 2);
   TASK_CHECK(out.bspQueries == 5);  // root F1, R1 miss, T1->F2, R2 miss, T2->sphere

   for (std::size_t s = 0; s < 3; ++s) {
      ThinFilmQueryResult q1, q2;
      TASK_CHECK(film1->query(s, 0.8, ThinFilmSide::Left, q1, reason));
      TASK_CHECK(film2->query(s, 0.8, ThinFilmSide::Left, q2, reason));
      double product = q1.T * q2.T;  // zero background + white endpoint
      TASK_CHECK(nearEq(out.spectrum[s], product, 1e-7));
      TASK_CHECK(out.spectrum[s] > 0.0 && out.spectrum[s] < 1.0);
   }

   // Non-zero background exercises the reflected branches too; the full tree
   // is L = R1*B + T1*(R2*B + T2*E) for this geometry (both R branches miss).
   std::vector<double> bg = {0.1, 0.2, 0.3};
   TASK_CHECK(tracer.setBackground(bg, reason));
   FilmTraceOutput out2;
   TASK_CHECK(tracer.traceRay(origin, dir, out2));
   TASK_CHECK(out2.complete && out2.bspQueries == 5 && out2.filmEvents == 2);
   for (std::size_t s = 0; s < 3; ++s) {
      ThinFilmQueryResult q1, q2;
      TASK_CHECK(film1->query(s, 0.8, ThinFilmSide::Left, q1, reason));
      TASK_CHECK(film2->query(s, 0.8, ThinFilmSide::Left, q2, reason));
      double expect = q1.R * bg[s] + q1.T * (q2.R * bg[s] + q2.T * 1.0);
      TASK_CHECK(nearEq(out2.spectrum[s], expect, 1e-7));
   }

   delete film1; delete film2;
   return 0;
}

static int case_transport_back_order(void) {
   std::vector<double> W = wl3();
   RayTracer scene(96, 64, 4, 1, 1);
   { std::istringstream in(kBackScene); scene.readScene(in); }
   TASK_CHECK(scene.objects.size() == 2);
   Triangle* filmTri = static_cast<Triangle*>(scene.objects[0]);
   Sphere* sphere = static_cast<Sphere*>(scene.objects[1]);

   // Absorbing asymmetric coating: the two sides have clearly different R.
   std::vector<ThinFilmLayer> coat;
   coat.push_back(ThinFilmLayer(2.0, 0.8, 40.0, true));
   coat.push_back(ThinFilmLayer(1.4, 0.0, 70.0, true));
   ThinFilm* film = createFilmOrNull(W, constantSpectrum(3, 1.0),
                                     constantSpectrum(3, 1.0), coat);
   TASK_CHECK(film != nullptr);
   FilmTracer tracer(scene, W);
   std::string reason;
   TASK_CHECK(tracer.bindFilm(filmTri, film, reason));
   TASK_CHECK(tracer.bindEmitter(sphere, constantSpectrum(3, 1.0), reason));
   TASK_CHECK(tracer.setBackground(constantSpectrum(3, 0.0), reason));
   TASK_CHECK(tracer.setResponseWeights(constantSpectrum(3, 1.0),
                                        constantSpectrum(3, 1.0),
                                        constantSpectrum(3, 1.0), reason));

   // Ray from z=-5 travelling +z hits the +z-wound triangle on its BACK face
   // (D . N > 0); the reflected ray goes back to -z and hits the sphere.
   FilmTraceOutput out;
   TASK_CHECK(tracer.traceRay(Vector(0, 0, -5), Vector(0, 0, 1), out));
   TASK_CHECK(out.complete);
   TASK_CHECK(out.bspQueries == 3);
   TASK_CHECK(out.filmEvents == 1);

   for (std::size_t s = 0; s < 3; ++s) {
      ThinFilmQueryResult qR, qL;
      TASK_CHECK(film->query(s, 1.0, ThinFilmSide::Right, qR, reason));
      TASK_CHECK(film->query(s, 1.0, ThinFilmSide::Left, qL, reason));
      // Background is black and the transmitted branch escapes to background;
      // the reflected branch hits the white sphere -> spectrum == R_right.
      TASK_CHECK(nearEq(out.spectrum[s], qR.R, 1e-10));
      TASK_CHECK(std::fabs(qR.R - qL.R) > 0.1);  // reversal really changes the answer
   }
   // At the 550 nm slot the back-side R (~0.064) must NOT equal the wrong
   // left-order R (~0.281); the traced value tracks the reversed order.
   ThinFilmQueryResult q550;
   TASK_CHECK(film->query(1, 1.0, ThinFilmSide::Right, q550, reason));
   TASK_CHECK(out.spectrum[1] < 0.12 && out.spectrum[1] > 0.02);
   TASK_CHECK(nearEq(out.spectrum[1], q550.R, 1e-10));

   delete film;
   return 0;
}

static int case_transport_occlusion(void) {
   std::vector<double> W = wl3();
   RayTracer scene(96, 64, 4, 1, 1);
   { std::istringstream in(kOcclusionScene); scene.readScene(in); }
   TASK_CHECK(scene.objects.size() == 3);
   Triangle* filmTri = static_cast<Triangle*>(scene.objects[0]);
   Sphere* nearSphere = static_cast<Sphere*>(scene.objects[1]);
   Sphere* farSphere = static_cast<Sphere*>(scene.objects[2]);

   ThinFilm* film = createFilmOrNull(W, constantSpectrum(3, 1.0),
                                     constantSpectrum(3, 1.0), quarterLayers());
   TASK_CHECK(film != nullptr);
   FilmTracer tracer(scene, W);
   std::string reason;
   TASK_CHECK(tracer.bindFilm(filmTri, film, reason));
   std::vector<double> eNear = {0.1, 0.2, 0.3};
   std::vector<double> eFar = {0.9, 0.8, 0.7};
   TASK_CHECK(tracer.bindEmitter(nearSphere, eNear, reason));
   TASK_CHECK(tracer.bindEmitter(farSphere, eFar, reason));
   TASK_CHECK(tracer.setBackground(constantSpectrum(3, 0.0), reason));
   TASK_CHECK(tracer.setResponseWeights(constantSpectrum(3, 1.0),
                                        constantSpectrum(3, 1.0),
                                        constantSpectrum(3, 1.0), reason));

   FilmTraceOutput out;
   TASK_CHECK(tracer.traceRay(Vector(0, 0, 5), Vector(0, 0, -1), out));
   TASK_CHECK(out.complete);
   TASK_CHECK(out.bspQueries == 3);  // BSP nearest-hit picks the near sphere
   TASK_CHECK(out.filmEvents == 1);
   for (std::size_t s = 0; s < 3; ++s) {
      ThinFilmQueryResult q;
      TASK_CHECK(film->query(s, 1.0, ThinFilmSide::Left, q, reason));
      // Transmitted branch sees only the nearer sphere; the far one is occluded.
      TASK_CHECK(nearEq(out.spectrum[s], q.T * eNear[s], 1e-10));
      TASK_CHECK(!nearEq(out.spectrum[s], q.T * eFar[s], 1e-6));
   }
   delete film;
   return 0;
}

static int case_transport_budgets(void) {
   std::vector<double> W = wl3();
   std::string reason;

   // --- Event quota 0: direct endpoint and background still visible. ---
   {
      RayTracer scene(96, 64, 4, 1, 1);
      { std::istringstream in(kSphereOnlyScene); scene.readScene(in); }
      Sphere* sphere = static_cast<Sphere*>(scene.objects[0]);
      FilmTracer tracer(scene, W);
      std::vector<double> e = {0.7, 0.8, 0.9};
      TASK_CHECK(tracer.bindEmitter(sphere, e, reason));
      TASK_CHECK(tracer.setBackground(constantSpectrum(3, 0.5), reason));
      tracer.setMaxFilmEvents(0);
      tracer.setMaxBspQueries(100);

      FilmTraceOutput out;
      TASK_CHECK(tracer.traceRay(Vector(0, 0, 5), Vector(0, 0, -1), out));
      TASK_CHECK(out.complete);
      TASK_CHECK(out.filmEvents == 0);
      TASK_CHECK(out.bspQueries == 1);
      TASK_CHECK(nearEq(out.spectrum[0], 0.7, 1e-12) &&
                 nearEq(out.spectrum[2], 0.9, 1e-12));

      FilmTraceOutput bg;
      TASK_CHECK(tracer.traceRay(Vector(0, 0, 10), Vector(0, 1, 0), bg));
      TASK_CHECK(bg.complete && bg.bspQueries == 1 && bg.filmEvents == 0);
      TASK_CHECK(nearEq(bg.spectrum[1], 0.5, 1e-12));
   }

   // --- Film event cap on the two-film chain. ---
   {
      RayTracer scene(96, 64, 4, 1, 1);
      { std::istringstream in(kObliqueTwoFilmScene); scene.readScene(in); }
      Triangle* f1 = static_cast<Triangle*>(scene.objects[0]);
      Triangle* f2 = static_cast<Triangle*>(scene.objects[1]);
      Sphere* ep = static_cast<Sphere*>(scene.objects[2]);
      ThinFilm* film1 = createFilmOrNull(W, constantSpectrum(3, 1.0),
                                         constantSpectrum(3, 1.0), quarterLayers());
      std::vector<ThinFilmLayer> coat2;
      coat2.push_back(ThinFilmLayer(2.0, 0.0, 55.0, true));
      coat2.push_back(ThinFilmLayer(1.4, 0.0, 80.0, true));
      ThinFilm* film2 = createFilmOrNull(W, constantSpectrum(3, 1.0),
                                         constantSpectrum(3, 1.0), coat2);
      TASK_CHECK(film1 && film2);
      FilmTracer tracer(scene, W);
      TASK_CHECK(tracer.bindFilm(f1, film1, reason));
      TASK_CHECK(tracer.bindFilm(f2, film2, reason));
      TASK_CHECK(tracer.bindEmitter(ep, constantSpectrum(3, 1.0), reason));
      TASK_CHECK(tracer.setBackground(constantSpectrum(3, 0.0), reason));
      Vector origin(-3.0, 0.0, 4.0), dir(0.6, 0.0, -0.8);

      tracer.setMaxFilmEvents(2);
      FilmTraceOutput ok;
      TASK_CHECK(tracer.traceRay(origin, dir, ok));
      TASK_CHECK(ok.complete && ok.filmEvents == 2 && ok.bspQueries == 5);

      tracer.setMaxFilmEvents(1);
      FilmTraceOutput limited;
      TASK_CHECK(!tracer.traceRay(origin, dir, limited));
      TASK_CHECK(!limited.complete && !limited.error.empty());
      TASK_CHECK(limited.filmEvents == 1);   // first sheet processed
      TASK_CHECK(limited.bspQueries == 3);   // root + R1 miss + T1->F2 query
      delete film1; delete film2;
   }

   // --- BSP query quota: exhaustion reports incomplete, never a fake RGB. ---
   {
      RayTracer scene(96, 64, 4, 1, 1);
      { std::istringstream in(kSingleFilmScene); scene.readScene(in); }
      Triangle* filmTri = static_cast<Triangle*>(scene.objects[0]);
      Sphere* sphere = static_cast<Sphere*>(scene.objects[1]);
      ThinFilm* film = createFilmOrNull(W, constantSpectrum(3, 1.0),
                                        constantSpectrum(3, 1.0), quarterLayers());
      TASK_CHECK(film != nullptr);
      FilmTracer tracer(scene, W);
      TASK_CHECK(tracer.bindFilm(filmTri, film, reason));
      TASK_CHECK(tracer.bindEmitter(sphere, constantSpectrum(3, 1.0), reason));
      TASK_CHECK(tracer.setBackground(constantSpectrum(3, 0.1), reason));
      TASK_CHECK(tracer.setResponseWeights(constantSpectrum(3, 1.0),
                                           constantSpectrum(3, 1.0),
                                           constantSpectrum(3, 1.0), reason));
      Vector o(0, 0, 5), d(0, 0, -1);

      tracer.setMaxBspQueries(1);
      FilmTraceOutput q1;
      TASK_CHECK(!tracer.traceRay(o, d, q1));
      TASK_CHECK(!q1.complete && !q1.error.empty());
      TASK_CHECK(q1.bspQueries == 1 && q1.filmEvents == 1);

      tracer.setMaxBspQueries(2);
      FilmTraceOutput q2;
      TASK_CHECK(!tracer.traceRay(o, d, q2));
      TASK_CHECK(!q2.complete);
      TASK_CHECK(q2.bspQueries == 2 && q2.filmEvents == 1);

      tracer.setMaxBspQueries(3);
      FilmTraceOutput q3;
      TASK_CHECK(tracer.traceRay(o, d, q3));
      TASK_CHECK(q3.complete && q3.bspQueries == 3 && q3.filmEvents == 1);
      ThinFilmQueryResult q;
      TASK_CHECK(film->query(1, 1.0, ThinFilmSide::Left, q, reason));
      TASK_CHECK(nearEq(q3.spectrum[1], q.T * 1.0 + q.R * 0.1, 1e-10));
      delete film;
   }
   return 0;
}

static int case_transport_wavelength_count(void) {
   // Same geometry tree, W=1 vs W=3 must perform identical BSP query counts.
   RayTracer scene(96, 64, 4, 1, 1);
   { std::istringstream in(kSingleFilmScene); scene.readScene(in); }
   Triangle* filmTri = static_cast<Triangle*>(scene.objects[0]);
   Sphere* sphere = static_cast<Sphere*>(scene.objects[1]);
   std::string reason;
   Vector o(0, 0, 5), d(0, 0, -1);

   {
      std::vector<double> w1(1, 550.0);
      ThinFilm* f1 = createFilmOrNull(w1, constantSpectrum(1, 1.0),
                                     constantSpectrum(1, 1.0), quarterLayers());
      TASK_CHECK(f1 != nullptr);
      FilmTracer tr1(scene, w1);
      TASK_CHECK(tr1.bindFilm(filmTri, f1, reason));
      TASK_CHECK(tr1.bindEmitter(sphere, constantSpectrum(1, 1.0), reason));
      TASK_CHECK(tr1.setBackground(constantSpectrum(1, 0.0), reason));
      TASK_CHECK(tr1.setResponseWeights(constantSpectrum(1, 1.0),
                                         constantSpectrum(1, 1.0),
                                         constantSpectrum(1, 1.0), reason));
      FilmTraceOutput out;
      TASK_CHECK(tr1.traceRay(o, d, out));
      TASK_CHECK(out.complete && out.bspQueries == 3 && out.filmEvents == 1);
      ThinFilmQueryResult q;
      TASK_CHECK(f1->query(0, 1.0, ThinFilmSide::Left, q, reason));
      TASK_CHECK(nearEq(out.spectrum[0], q.T, 1e-10));
      delete f1;
   }
   {
      std::vector<double> w3 = wl3();
      ThinFilm* f3 = createFilmOrNull(w3, constantSpectrum(3, 1.0),
                                      constantSpectrum(3, 1.0), quarterLayers());
      TASK_CHECK(f3 != nullptr);
      FilmTracer tr3(scene, w3);
      TASK_CHECK(tr3.bindFilm(filmTri, f3, reason));
      TASK_CHECK(tr3.bindEmitter(sphere, constantSpectrum(3, 1.0), reason));
      TASK_CHECK(tr3.setBackground(constantSpectrum(3, 0.0), reason));
      TASK_CHECK(tr3.setResponseWeights(constantSpectrum(3, 1.0 / 3.0),
                                         constantSpectrum(3, 1.0 / 3.0),
                                         constantSpectrum(3, 1.0 / 3.0), reason));
      FilmTraceOutput out;
      TASK_CHECK(tr3.traceRay(o, d, out));
      TASK_CHECK(out.complete && out.bspQueries == 3 && out.filmEvents == 1);
      ThinFilmQueryResult q;
      TASK_CHECK(f3->query(1, 1.0, ThinFilmSide::Left, q, reason));
      TASK_CHECK(nearEq(out.spectrum[1], q.T, 1e-10));
      delete f3;
   }

   // And on the two-film oblique tree: W=1 and W=3 both query the BSP 5 times.
   RayTracer scene2(96, 64, 4, 1, 1);
   { std::istringstream in(kObliqueTwoFilmScene); scene2.readScene(in); }
   Triangle* f1o = static_cast<Triangle*>(scene2.objects[0]);
   Triangle* f2o = static_cast<Triangle*>(scene2.objects[1]);
   Sphere* ep = static_cast<Sphere*>(scene2.objects[2]);
   Vector oo(-3.0, 0.0, 4.0), dd(0.6, 0.0, -0.8);
   {
      std::vector<double> w1(1, 550.0);
      ThinFilm* a = createFilmOrNull(w1, constantSpectrum(1, 1.0),
                                     constantSpectrum(1, 1.0), quarterLayers());
      std::vector<ThinFilmLayer> coat2;
      coat2.push_back(ThinFilmLayer(2.0, 0.0, 55.0, true));
      coat2.push_back(ThinFilmLayer(1.4, 0.0, 80.0, true));
      ThinFilm* b = createFilmOrNull(w1, constantSpectrum(1, 1.0),
                                     constantSpectrum(1, 1.0), coat2);
      FilmTracer tr(scene2, w1);
      TASK_CHECK(tr.bindFilm(f1o, a, reason) && tr.bindFilm(f2o, b, reason));
      TASK_CHECK(tr.bindEmitter(ep, constantSpectrum(1, 1.0), reason));
      TASK_CHECK(tr.setBackground(constantSpectrum(1, 0.0), reason));
      FilmTraceOutput out;
      TASK_CHECK(tr.traceRay(oo, dd, out));
      TASK_CHECK(out.complete && out.bspQueries == 5 && out.filmEvents == 2);
      delete a; delete b;
   }
   return 0;
}

static int case_transport_interleaved(void) {
   std::vector<double> W = wl3();
   RayTracer scene(96, 64, 4, 1, 1);
   { std::istringstream in(kSingleFilmScene); scene.readScene(in); }
   Triangle* filmTri = static_cast<Triangle*>(scene.objects[0]);
   Sphere* sphere = static_cast<Sphere*>(scene.objects[1]);
   std::string reason;
   Vector o(0, 0, 5), d(0, 0, -1);

   ThinFilm* anchor = createFilmOrNull(W, constantSpectrum(3, 1.0),
                                       constantSpectrum(3, 1.0), quarterLayers());
   std::vector<ThinFilmLayer> hi;
   hi.push_back(ThinFilmLayer(3.0, 0.0, 200.0, true));
   ThinFilm* highR = createFilmOrNull(W, constantSpectrum(3, 1.0),
                                      constantSpectrum(3, 1.0), hi);
   TASK_CHECK(anchor && highR);

   FilmTracer limited(scene, W);  // budget-limited tracer on the same scene
   TASK_CHECK(limited.bindFilm(filmTri, anchor, reason));
   TASK_CHECK(limited.bindEmitter(sphere, constantSpectrum(3, 1.0), reason));
   limited.setMaxBspQueries(1);

   FilmTracer normal(scene, W);  // independent full tracer, anchor film
   TASK_CHECK(normal.bindFilm(filmTri, anchor, reason));
   TASK_CHECK(normal.bindEmitter(sphere, constantSpectrum(3, 1.0), reason));
   TASK_CHECK(normal.setBackground(constantSpectrum(3, 0.0), reason));
   TASK_CHECK(normal.setResponseWeights(constantSpectrum(3, 1.0 / 3.0),
                                        constantSpectrum(3, 1.0 / 3.0),
                                        constantSpectrum(3, 1.0 / 3.0), reason));

   FilmTracer otherFilm(scene, W);  // same geometry, different resource binding
   TASK_CHECK(otherFilm.bindFilm(filmTri, highR, reason));
   TASK_CHECK(otherFilm.bindEmitter(sphere, constantSpectrum(3, 1.0), reason));
   TASK_CHECK(otherFilm.setBackground(constantSpectrum(3, 0.0), reason));
   TASK_CHECK(otherFilm.setResponseWeights(constantSpectrum(3, 0.5),
                                           constantSpectrum(3, 0.3),
                                           constantSpectrum(3, 0.2), reason));

   // Interleave the tracers repeatedly; each keeps its own counters/state.
   for (int i = 0; i < 4; ++i) {
      FilmTraceOutput lo, no;
      TASK_CHECK(!limited.traceRay(o, d, lo));
      TASK_CHECK(!lo.complete && lo.bspQueries == 1);
      TASK_CHECK(normal.traceRay(o, d, no));
      TASK_CHECK(no.complete && no.bspQueries == 3 && no.filmEvents == 1);
   }

   FilmTraceOutput na, nb;
   TASK_CHECK(normal.traceRay(o, d, na));
   TASK_CHECK(otherFilm.traceRay(o, d, nb));
   TASK_CHECK(na.complete && nb.complete);
   // Different film resources -> different spectra, each matching its own optics.
   TASK_CHECK(!nearEq(na.spectrum[1], nb.spectrum[1], 1e-6));
   ThinFilmQueryResult qa, qb;
   TASK_CHECK(anchor->query(1, 1.0, ThinFilmSide::Left, qa, reason));
   TASK_CHECK(highR->query(1, 1.0, ThinFilmSide::Left, qb, reason));
   TASK_CHECK(nearEq(na.spectrum[1], qa.T, 1e-10));  // black bg, white emitter
   TASK_CHECK(nearEq(nb.spectrum[1], qb.T, 1e-10));

   // Same spectrum through a tracer with different weights -> different RGB,
   // proving accumulated RGB is per-tracer and formed only after the spectrum.
   FilmTracer weighted(scene, W);
   TASK_CHECK(weighted.bindFilm(filmTri, anchor, reason));
   TASK_CHECK(weighted.bindEmitter(sphere, constantSpectrum(3, 1.0), reason));
   TASK_CHECK(weighted.setBackground(constantSpectrum(3, 0.0), reason));
   std::vector<double> wr = {1.0, 0.0, 0.0};
   std::vector<double> wg = {0.0, 1.0, 0.0};
   std::vector<double> wb = {0.0, 0.0, 1.0};
   TASK_CHECK(weighted.setResponseWeights(wr, wg, wb, reason));
   FilmTraceOutput wc;
   TASK_CHECK(weighted.traceRay(o, d, wc));
   TASK_CHECK(wc.complete);
   TASK_CHECK(nearEq(wc.rgb[0], wc.spectrum[0], 1e-12));
   TASK_CHECK(nearEq(wc.rgb[1], wc.spectrum[1], 1e-12));
   TASK_CHECK(nearEq(wc.rgb[2], wc.spectrum[2], 1e-12));
   TASK_CHECK(!nearEq(wc.rgb[0], na.rgb[0], 1e-9) ||
              !nearEq(wc.rgb[1], na.rgb[1], 1e-9));

   delete anchor; delete highR;
   return 0;
}

static int case_transport_render_tga(void) {
   const int kW = 96, kH = 64;
   const double wlRaw[9] = {400.0, 440.0, 480.0, 520.0, 560.0, 600.0, 640.0, 680.0, 720.0};
   std::vector<double> W = wlGrid(wlRaw, 9);

   // 3-pair quarter-wave Bragg coating centered at 560 nm: strong spectral and
   // angular color shift across the sheet.
   std::vector<ThinFilmLayer> coat;
   double dH = 560.0 / (4.0 * 2.1);
   double dL = 560.0 / (4.0 * 1.38);
   for (int p = 0; p < 3; ++p) {
      coat.push_back(ThinFilmLayer(2.1, 0.0, dH, true));
      coat.push_back(ThinFilmLayer(1.38, 0.0, dL, true));
   }

   static const char* kImageScene =
      "cameraPosition 0 0 3\n"
      "cameraLookAt 0 0 0\n"
      "cameraUp 0 1 0\n"
      "cameraScreenWidth 6\n"
      "triangle -8 -6 0  8 -6 0  0 6 0  FlatColor 1 1 1 null\n"
      "triangle -30 -30 -6  30 -30 -6  0 30 -6  FlatColor 1 1 1 null\n";

   RayTracer scene(kW, kH, 2, 1, 1);
   { std::istringstream in(kImageScene); scene.readScene(in); }
   TASK_CHECK(scene.objects.size() == 2);
   Triangle* filmTri = static_cast<Triangle*>(scene.objects[0]);
   Triangle* emitterTri = static_cast<Triangle*>(scene.objects[1]);

   ThinFilm* film = createFilmOrNull(W, constantSpectrum(9, 1.0),
                                     constantSpectrum(9, 1.0), coat);
   TASK_CHECK(film != nullptr);

   const double wRraw[9] = {0.05, 0.05, 0.10, 0.20, 0.40, 0.70, 0.90, 1.00, 0.90};
   const double wGraw[9] = {0.10, 0.30, 0.60, 0.90, 1.00, 0.90, 0.60, 0.30, 0.10};
   const double wBraw[9] = {0.90, 1.00, 0.90, 0.70, 0.40, 0.20, 0.10, 0.05, 0.05};
   std::vector<double> wR = normalizedWeights(wRraw, 9);
   std::vector<double> wG = normalizedWeights(wGraw, 9);
   std::vector<double> wB = normalizedWeights(wBraw, 9);
   std::vector<double> background(9, 0.05);
   std::vector<double> white(9, 1.0);

   FilmTracer tracer(scene, W);
   std::string reason;
   TASK_CHECK(tracer.bindFilm(filmTri, film, reason));
   TASK_CHECK(tracer.bindEmitter(emitterTri, white, reason));
   TASK_CHECK(tracer.setBackground(background, reason));
   TASK_CHECK(tracer.setResponseWeights(wR, wG, wB, reason));

   Image image(kW, kH);
   FilmTraceStats agg;
   TASK_CHECK(tracer.renderToImage(image, reason, &agg));
   TASK_CHECK(reason.empty());
   TASK_CHECK(agg.complete);
   // Every pixel: 1 root BSP query; film pixels add a reflected + transmitted
   // branch (2 more queries); non-film corner pixels hit the emitter directly.
   TASK_CHECK(agg.bspQueries >= static_cast<unsigned long long>(kW * kH));
   TASK_CHECK(agg.filmEvents > 0);

   const char* tgaPath = ".task-build/film_preview.tga";
   image.WriteTga(tgaPath, false);

   // Read the file back and verify the TGA container.
   std::ifstream file(tgaPath, std::ios::binary);
   TASK_CHECK(file.good());
   std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)),
                                    std::istreambuf_iterator<char>());
   TASK_CHECK(bytes.size() == 18 + static_cast<std::size_t>(kW) * kH * 3);
   TASK_CHECK(bytes[2] == 2);                       // uncompressed true-color
   TASK_CHECK(static_cast<int>(bytes[12]) | (static_cast<int>(bytes[13]) << 8) == kW);
   TASK_CHECK(static_cast<int>(bytes[14]) | (static_cast<int>(bytes[15]) << 8) == kH);
   TASK_CHECK(bytes[16] == 24);

   // Independent linear-color reference for selected centre-row pixels using
   // the documented pinhole mapping and direct ThinFilm queries.
   struct PixelRef { int x, y; double rgb[3]; unsigned char bgr[3]; };
   const int sampleXY[][2] = {{48, 32}, {12, 32}, {84, 32}, {40, 32},
                              {56, 32}, {48, 16}, {48, 48}};
   std::vector<PixelRef> refs;
   for (std::size_t p = 0; p < sizeof(sampleXY) / sizeof(sampleXY[0]); ++p) {
      int x = sampleXY[p][0], y = sampleXY[p][1];
      double nx = (static_cast<double>(x) + 0.5) / kW - 0.5;
      double ny = (static_cast<double>(y) + 0.5) / kH - 0.5;
      double px = nx * 6.0;
      double py = ny * (6.0 * kH / kW);
      double cosInc = 3.0 / std::sqrt(9.0 + px * px + py * py);  // N = +z
      double lin[3] = {0.0, 0.0, 0.0};
      for (std::size_t s = 0; s < 9; ++s) {
         ThinFilmQueryResult q;
         TASK_CHECK(film->query(s, cosInc, ThinFilmSide::Left, q, reason));
         double radiance = q.R * background[s] + q.T * white[s];
         lin[0] += radiance * wR[s];
         lin[1] += radiance * wG[s];
         lin[2] += radiance * wB[s];
      }
      PixelRef pr;
      pr.x = x; pr.y = y;
      for (int c = 0; c < 3; ++c) {
         pr.rgb[c] = lin[c];
         double clamped = std::min(1.0, std::max(0.0, lin[c]));
         pr.bgr[2 - c] = static_cast<unsigned char>(clamped * 255.0);  // store BGR
      }
      refs.push_back(pr);

      Color stored = image.pixel(x, y);
      TASK_CHECK(nearEq(stored.r, lin[0], 1e-4));
      TASK_CHECK(nearEq(stored.g, lin[1], 1e-4));
      TASK_CHECK(nearEq(stored.b, lin[2], 1e-4));

      std::size_t off = 18 + (static_cast<std::size_t>(y) * kW + x) * 3;
      for (int c = 0; c < 3; ++c) {
         int fileByte = bytes[off + c];          // c=0 B, 1 G, 2 R
         int refByte = pr.bgr[c];
         TASK_CHECK(std::abs(fileByte - refByte) <= 2);
      }
   }

   // The same film at different angles must produce visibly different colours.
   const PixelRef& center = refs[0];   // (48,32) near normal
   const PixelRef& edgeL = refs[1];    // (12,32) wide angle
   const PixelRef& edgeR = refs[2];    // (84,32) wide angle
   double spreadR = std::fabs(center.rgb[0] - edgeL.rgb[0]);
   double spreadB = std::fabs(center.rgb[2] - edgeL.rgb[2]);
   TASK_CHECK(spreadR > 0.05 && spreadB > 0.05);
   std::size_t offC = 18 + (32 * kW + 48) * 3;
   std::size_t offE = 18 + (32 * kW + 12) * 3;
   TASK_CHECK(std::abs(static_cast<int>(bytes[offC + 2]) -
                       static_cast<int>(bytes[offE + 2])) >= 12);  // R bytes differ
   TASK_CHECK(std::abs(static_cast<int>(bytes[offC + 0]) -
                       static_cast<int>(bytes[offE + 0])) >= 10);  // B bytes differ
   // Left/right symmetry of the centered layout.
   TASK_CHECK(nearEq(edgeL.rgb[0], edgeR.rgb[0], 0.02));
   TASK_CHECK(nearEq(edgeL.rgb[2], edgeR.rgb[2], 0.02));

   std::printf("FILM_TGA wrote %s %dx%d bytes=%zu centerRGB=(%.4f,%.4f,%.4f) "
               "edgeRGB=(%.4f,%.4f,%.4f)\n",
               tgaPath, kW, kH, bytes.size(),
               center.rgb[0], center.rgb[1], center.rgb[2],
               edgeL.rgb[0], edgeL.rgb[1], edgeL.rgb[2]);

   delete film;
   return 0;
}

}  // namespace

// ---------------------------------------------------------------------------
// Registration consumed by task_support/driver.c
// ---------------------------------------------------------------------------

const struct task_case task_cases[] = {
   {"optics", "single_interface",        case_optics_single_interface},
   {"optics", "airy_anchors",             case_optics_airy_anchors},
   {"optics", "phase_transfer_reference", case_optics_phase_reference},
   {"optics", "oblique_polarization",     case_optics_oblique_polarization},
   {"optics", "reverse_asymmetric",       case_optics_reverse_asymmetric},
   {"optics", "zero_thickness",           case_optics_zero_thickness},
   {"optics", "split_layer",              case_optics_split_layer},
   {"optics", "thick_stability",          case_optics_thick_stability},
   {"optics", "validation_and_copy",      case_optics_validation},

   {"coherence", "anchor_modes",          case_coherence_anchor_modes},
   {"coherence", "power_roundtrips",      case_coherence_power_roundtrips},
   {"coherence", "hybrid_stack",          case_coherence_hybrid_stack},

   {"transport", "single_film_merge",     case_transport_single_film_merge},
   {"transport", "two_film_products",     case_transport_two_film_products},
   {"transport", "back_order",            case_transport_back_order},
   {"transport", "occlusion",             case_transport_occlusion},
   {"transport", "budgets",               case_transport_budgets},
   {"transport", "wavelength_count",      case_transport_wavelength_count},
   {"transport", "interleaved_tracers",   case_transport_interleaved},
   {"transport", "render_tga_preview",   case_transport_render_tga},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
