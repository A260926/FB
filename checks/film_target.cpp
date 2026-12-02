#include "../task_support/check.h"

#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "BSP.h"
#include "FilmTracer.h"
#include "FlatColor.h"
#include "Image.h"
#include "Intersection.h"
#include "Ray.h"
#include "RayTracer.h"
#include "Sphere.h"
#include "ThinFilm.h"
#include "Triangle.h"
#include "Vector.h"

namespace {

using cx = std::complex<double>;
const double PI = 3.14159265358979323846;
const double TOL = 1.0e-8;       // mandated ordinary tolerance
const double TOL_TIGHT = 1.0e-11;

bool close(double a, double b, double eps) {
   return std::fabs(a - b) <= eps;
}

bool finiteAll(const FilmResponse& r) {
   return std::isfinite(r.Rs) && std::isfinite(r.Ts) && std::isfinite(r.As) &&
    std::isfinite(r.Rp) && std::isfinite(r.Tp) && std::isfinite(r.Ap) &&
    std::isfinite(r.R) && std::isfinite(r.T) && std::isfinite(r.A);
}

bool unitEnergy(const FilmResponse& r, double eps) {
   return close(r.Rs + r.Ts + r.As, 1.0, eps) &&
    close(r.Rp + r.Tp + r.Ap, 1.0, eps) &&
    close(r.R + r.T + r.A, 1.0, eps);
}

bool inRange(double v) { return v >= 0.0 && v <= 1.0; }

bool allInRange(const FilmResponse& r) {
   return inRange(r.Rs) && inRange(r.Ts) && inRange(r.As) &&
    inRange(r.Rp) && inRange(r.Tp) && inRange(r.Ap) &&
    inRange(r.R) && inRange(r.T) && inRange(r.A);
}

ThinFilmLayer makeLayer(double n, double k, double thickness,
 bool coherent, int slots) {
   ThinFilmLayer layer;
   layer.n.assign(slots, n);
   layer.k.assign(slots, k);
   layer.thickness = thickness;
   layer.coherent = coherent;
   return layer;
}

std::vector<double> constantSpectrum(int slots, double value) {
   return std::vector<double>(slots, value);
}

/** Independent reference solver: the textbook Byrnes 2x2 transfer matrix,
 *  written separately from the production Airy recursion.  Only used on
 *  thin/modest stacks where direct exponentiation is safe. */
struct RefStack {
   double R, T;
};

RefStack referenceStack(const std::vector<cx>& media,
 const std::vector<double>& thickness, double cosIncident, bool pPol,
 double lambda) {
   const int internals = static_cast<int>(media.size()) - 2;
   double kt = media[0].real() * std::sqrt(
    std::max(0.0, 1.0 - cosIncident * cosIncident));
   double kt2 = kt * kt;
   std::vector<cx> q(media.size());
   for (size_t j = 0; j < media.size(); ++j) {
      cx qj = std::sqrt(media[j] * media[j] - cx(kt2, 0.0));
      if (qj.real() < 0.0 || (qj.real() == 0.0 && qj.imag() < 0.0)) {
         qj = -qj;
      }
      if (pPol) qj /= media[j] * media[j];
      q[j] = qj;
   }
   auto mul = [](const cx m[4], const cx v[4]) {
      return std::vector<cx>{
       m[0] * v[0] + m[1] * v[2], m[0] * v[1] + m[1] * v[3],
       m[2] * v[0] + m[3] * v[2], m[2] * v[1] + m[3] * v[3]};
   };
   std::vector<cx> m{1.0, 0.0, 0.0, 1.0};
   for (int j = 0; j <= internals; ++j) {
      cx s = q[j] + q[j + 1];
      cx d = q[j] - q[j + 1];
      cx inv = 1.0 / (2.0 * q[j]);
      cx interf[4] = {s * inv, d * inv, d * inv, s * inv};
      m = mul(m.data(), interf);
      if (j < internals) {
         cx nCos = pPol ? q[j + 1] * media[j + 1] * media[j + 1] : q[j + 1];
         cx delta = cx(2.0 * PI / lambda * thickness[j], 0.0) * nCos;
         cx prop[4] = {std::exp(cx(0.0, 1.0) * delta), 0.0, 0.0,
          std::exp(-cx(0.0, 1.0) * delta)};
         m = mul(m.data(), prop);
      }
   }
   cx r = m[2] / m[0];
   cx t = 1.0 / m[0];
   RefStack out;
   out.R = std::norm(r);
   out.T = std::max(0.0, std::real(q.back() / q.front())) * std::norm(t);
   return out;
}

} // namespace

// ===========================================================================
// optics group
// ===========================================================================

static int opticsSingleInterface() {
   const double lambda = 550.0;
   std::vector<double> wl{lambda};
   ThinFilm film(wl, {}, std::vector<double>{1.0},
    std::vector<double>{1.5});

   FilmResponse r = film.query(0, 1.0, THINFILM_FROM_LEFT);
   TASK_CHECK(finiteAll(r));
   TASK_CHECK(close(r.R, 0.04, TOL_TIGHT));
   TASK_CHECK(close(r.T, 0.96, TOL_TIGHT));
   TASK_CHECK(close(r.A, 0.0, TOL_TIGHT));
   TASK_CHECK(close(r.Rs, r.Rp, 1.0e-14)); // s and p coincide at normal

   // Oblique 45 degree incidence against hand-derived Fresnel values.
   const double ci = std::cos(PI / 4.0);
   const double si = std::sin(PI / 4.0);
   const double ct = std::sqrt(std::max(0.0, 1.0 - (si / 1.5) * (si / 1.5)));
   double rs = (ci - 1.5 * ct) / (ci + 1.5 * ct);
   double rp = (1.5 * ci - ct) / (1.5 * ci + ct);
   FilmResponse o = film.query(0, ci, THINFILM_FROM_LEFT);
   TASK_CHECK(close(o.Rs, rs * rs, TOL_TIGHT));
   TASK_CHECK(close(o.Rp, rp * rp, TOL_TIGHT));
   TASK_CHECK(close(o.Ts, 1.0 - rs * rs, TOL_TIGHT));
   TASK_CHECK(close(o.Tp, 1.0 - rp * rp, TOL_TIGHT));
   TASK_CHECK(unitEnergy(o, 1.0e-12));

   // From the other side at the same in-medium angle the tangential wave
   // vector differs, so compare against an independently computed Fresnel
   // value rather than the front-side number.
   FilmResponse back = film.query(0, ci, THINFILM_FROM_RIGHT);
   RefStack backRefS = referenceStack({1.5, 1.0}, {}, ci, false, lambda);
   RefStack backRefP = referenceStack({1.5, 1.0}, {}, ci, true, lambda);
   TASK_CHECK(close(back.Rs, backRefS.R, TOL_TIGHT));
   TASK_CHECK(close(back.Rp, backRefP.R, TOL_TIGHT));
   TASK_CHECK(unitEnergy(back, 1.0e-12));

   // Reciprocity: incidence from glass at the refracted angle reproduces the
   // air-side reflectance.
   double cosRefracted = ct;
   FilmResponse reciprocal = film.query(0, cosRefracted,
    THINFILM_FROM_RIGHT);
   TASK_CHECK(close(reciprocal.Rs, o.Rs, TOL_TIGHT));
   TASK_CHECK(close(reciprocal.Rp, o.Rp, TOL_TIGHT));
   return 0;
}

static int opticsAiryMandated() {
   const double lambda = 550.0;
   std::vector<double> wl{lambda};
   std::vector<double> air{1.0};

   double dQuarter = lambda / (4.0 * 1.5);
   ThinFilm quarter(wl, {makeLayer(1.5, 0.0, dQuarter, true, 1)}, air, air);
   FilmResponse q = quarter.query(0, 1.0, THINFILM_FROM_LEFT);
   TASK_CHECK(close(q.R, 0.14792899408284024, TOL));
   TASK_CHECK(close(q.T, 1.0 - 0.14792899408284024, TOL));
   TASK_CHECK(close(q.A, 0.0, TOL_TIGHT));
   TASK_CHECK(close(q.Rs, q.Rp, 1.0e-13));

   double dHalf = lambda / (2.0 * 1.5);
   ThinFilm half(wl, {makeLayer(1.5, 0.0, dHalf, true, 1)}, air, air);
   FilmResponse h = half.query(0, 1.0, THINFILM_FROM_LEFT);
   TASK_CHECK(h.R < 1.0e-12);
   TASK_CHECK(close(h.T, 1.0, 1.0e-12));

   ThinFilm incoh(wl, {makeLayer(1.5, 0.0, dQuarter, false, 1)}, air, air);
   FilmResponse ic = incoh.query(0, 1.0, THINFILM_FROM_LEFT);
   TASK_CHECK(close(ic.R, 0.07692307692307693, TOL));
   TASK_CHECK(close(ic.T, 0.9230769230769231, TOL));
   TASK_CHECK(close(ic.A, 0.0, TOL_TIGHT));
   return 0;
}

static int opticsPhaseIntegral() {
   const double lambda = 550.0;
   std::vector<double> wl{lambda};
   std::vector<double> air{1.0};
   const int samples = 4000;
   double avgR = 0.0, avgT = 0.0;
   for (int i = 0; i < samples; ++i) {
      double d = lambda * static_cast<double>(i) / samples;
      ThinFilm film(wl, {makeLayer(1.5, 0.0, d, true, 1)}, air, air);
      FilmResponse r = film.query(0, 1.0, THINFILM_FROM_LEFT);
      avgR += r.R;
      avgT += r.T;
   }
   avgR /= samples;
   avgT /= samples;
   ThinFilm incoh(wl, {makeLayer(1.5, 0.0, 31337.0, false, 1)}, air, air);
   FilmResponse ic = incoh.query(0, 1.0, THINFILM_FROM_LEFT);
   // Trapezoid-scale sampling error is O(1/samples).
   TASK_CHECK(close(avgR, ic.R, 2.0 / samples));
   TASK_CHECK(close(avgT, ic.T, 2.0 / samples));
   TASK_CHECK(close(ic.R, 0.07692307692307693, TOL));
   return 0;
}

static int opticsObliqueVsReference() {
   const double lambda = 550.0;
   std::vector<double> wl{lambda};
   std::vector<double> air{1.0};
   const double d = 100.0;
   ThinFilm film(wl, {makeLayer(2.0, 0.0, d, true, 1)}, air, air);
   std::vector<cx> media{1.0, cx(2.0, 0.0), 1.0};
   std::vector<double> thick{d};
   for (int pol = 0; pol < 2; ++pol) {
      FilmResponse r = film.query(0, 0.5, THINFILM_FROM_LEFT);
      RefStack ref = referenceStack(media, thick, 0.5, pol == 1, lambda);
      double gotR = pol == 0 ? r.Rs : r.Rp;
      double gotT = pol == 0 ? r.Ts : r.Tp;
      TASK_CHECK(close(gotR, ref.R, TOL_TIGHT));
      TASK_CHECK(close(gotT, ref.T, TOL_TIGHT));
   }
   FilmResponse r = film.query(0, 0.5, THINFILM_FROM_LEFT);
   TASK_CHECK(r.Rs > r.Rp); // s reflects more than p away from Brewster region
   TASK_CHECK(unitEnergy(r, 1.0e-12));
   return 0;
}

static int opticsReverseAsymmetric() {
   const double lambda = 550.0;
   std::vector<double> wl{lambda};
   std::vector<double> left{1.0};
   std::vector<double> right{1.8};
   double d1 = lambda / 8.0, d2 = lambda / 5.0;
   std::vector<ThinFilmLayer> layers{
    makeLayer(2.0, 0.0, d1, true, 1),
    makeLayer(1.5, 0.0, d2, true, 1)};
   ThinFilm film(wl, layers, left, right);

   FilmResponse fwd = film.query(0, 0.7, THINFILM_FROM_LEFT);
   FilmResponse back = film.query(0, 0.7, THINFILM_FROM_RIGHT);
   TASK_CHECK(finiteAll(fwd) && finiteAll(back));
   TASK_CHECK(std::fabs(fwd.R - back.R) > 0.01); // genuinely asymmetric
   TASK_CHECK(unitEnergy(fwd, 1.0e-12));
   TASK_CHECK(unitEnergy(back, 1.0e-12));

   // Explicitly reversed stack with swapped ambients must match.
   std::vector<ThinFilmLayer> reversed{
    makeLayer(1.5, 0.0, d2, true, 1),
    makeLayer(2.0, 0.0, d1, true, 1)};
   ThinFilm filmRev(wl, reversed, right, left);
   FilmResponse back2 = filmRev.query(0, 0.7, THINFILM_FROM_LEFT);
   TASK_CHECK(close(back.R, back2.R, TOL_TIGHT));
   TASK_CHECK(close(back.T, back2.T, TOL_TIGHT));

   // Total internal reflection through an evanescent layer from the dense
   // side, while incidence from air transmits.
   std::vector<double> dense{2.0};
   std::vector<double> airAmbient{1.0};
   ThinFilm tir(wl, {makeLayer(1.2, 0.0, 500.0, true, 1)}, dense,
    airAmbient);
   FilmResponse fromDense = tir.query(0, 0.3, THINFILM_FROM_LEFT);
   TASK_CHECK(close(fromDense.R, 1.0, TOL_TIGHT));
   TASK_CHECK(fromDense.T < 1.0e-12);
   FilmResponse fromAir = tir.query(0, 1.0, THINFILM_FROM_RIGHT);
   TASK_CHECK(fromAir.T > 0.5);
   return 0;
}

static int opticsZeroThickness() {
   const double lambda = 550.0;
   std::vector<double> wl{lambda};
   std::vector<double> air{1.0};
   double dq = lambda / (4.0 * 1.5);

   ThinFilm baseline(wl, {makeLayer(1.5, 0.0, dq, true, 1)}, air, air);
   FilmResponse base = baseline.query(0, 1.0, THINFILM_FROM_LEFT);

   // A zero-thickness layer is ignored entirely.
   ThinFilm withZero(wl, {
    makeLayer(3.3, 0.0, 0.0, true, 1),
    makeLayer(1.5, 0.0, dq, true, 1)}, air, air);
   FilmResponse z = withZero.query(0, 1.0, THINFILM_FROM_LEFT);
   TASK_CHECK(close(z.R, base.R, 1.0e-14));
   TASK_CHECK(close(z.T, base.T, 1.0e-14));

   // All-zero stack with differing ambients reduces to one interface.
   ThinFilm direct(wl, {}, air, std::vector<double>{1.5});
   ThinFilm allZero(wl, {makeLayer(2.7, 0.0, 0.0, true, 1),
    makeLayer(0.9, 0.0, 0.0, false, 1)}, air, std::vector<double>{1.5});
   FilmResponse dr = direct.query(0, 1.0, THINFILM_FROM_LEFT);
   FilmResponse zr = allZero.query(0, 1.0, THINFILM_FROM_LEFT);
   TASK_CHECK(close(zr.R, dr.R, 1.0e-14));
   TASK_CHECK(close(zr.T, dr.T, 1.0e-14));

   // A zero-thickness incoherent layer must not randomize phase: the stack
   // stays identical to its fully coherent counterpart.
   std::vector<ThinFilmLayer> coherent{
    makeLayer(1.5, 0.0, dq, true, 1),
    makeLayer(2.0, 0.0, lambda / 6.0, true, 1)};
   std::vector<ThinFilmLayer> splitByZero{
    makeLayer(1.5, 0.0, dq, true, 1),
    makeLayer(1.3, 0.0, 0.0, false, 1),
    makeLayer(2.0, 0.0, lambda / 6.0, true, 1)};
   ThinFilm fC(wl, coherent, air, air);
   ThinFilm fZ(wl, splitByZero, air, air);
   FilmResponse rc = fC.query(0, 0.6, THINFILM_FROM_LEFT);
   FilmResponse rz = fZ.query(0, 0.6, THINFILM_FROM_LEFT);
   TASK_CHECK(close(rz.Rs, rc.Rs, 1.0e-13));
   TASK_CHECK(close(rz.Rp, rc.Rp, 1.0e-13));
   return 0;
}

static int opticsSplitLayer() {
   const double lambda = 550.0;
   std::vector<double> wl{lambda};
   std::vector<double> air{1.0};
   double d = lambda / (4.0 * 1.5);
   ThinFilm one(wl, {makeLayer(1.5, 0.0, d, true, 1)}, air, air);
   ThinFilm two(wl, {
    makeLayer(1.5, 0.0, d / 2.0, true, 1),
    makeLayer(1.5, 0.0, d / 2.0, true, 1)}, air, air);
   for (int attempt = 0; attempt < 2; ++attempt) {
      double cosine = attempt == 0 ? 1.0 : 0.6;
      FilmResponse a = one.query(0, cosine, THINFILM_FROM_LEFT);
      FilmResponse b = two.query(0, cosine, THINFILM_FROM_LEFT);
      TASK_CHECK(close(a.Rs, b.Rs, TOL_TIGHT));
      TASK_CHECK(close(a.Rp, b.Rp, TOL_TIGHT));
      TASK_CHECK(close(a.Ts, b.Ts, TOL_TIGHT));
      TASK_CHECK(close(a.Tp, b.Tp, TOL_TIGHT));
   }
   return 0;
}

static int opticsAbsorbing() {
   const double lambda = 550.0;
   std::vector<double> wl{lambda};
   std::vector<double> air{1.0};

   ThinFilm moderate(wl, {makeLayer(2.0, 0.1, 50.0, true, 1)}, air, air);
   FilmResponse r = moderate.query(0, 1.0, THINFILM_FROM_LEFT);
   TASK_CHECK(finiteAll(r) && allInRange(r));
   TASK_CHECK(unitEnergy(r, 1.0e-10));
   TASK_CHECK(r.A > 0.05 && r.T > 0.0);

   // 1e6 nm absorbing layer: must remain finite and stable, no NaN/inf, and
   // match the semi-infinite-medium Fresnel reflection.
   ThinFilm thick(wl, {makeLayer(1.5, 0.5, 1.0e6, true, 1)}, air, air);
   FilmResponse t = thick.query(0, 1.0, THINFILM_FROM_LEFT);
   TASK_CHECK(finiteAll(t) && allInRange(t));
   TASK_CHECK(unitEnergy(t, 1.0e-10));
   TASK_CHECK(t.T < 1.0e-15);
   cx n(1.5, 0.5);
   cx rAmp = (1.0 - n) / (1.0 + n);
   TASK_CHECK(close(t.R, std::norm(rAmp), TOL_TIGHT));
   return 0;
}

static int opticsEvanescentBarrier() {
   const double lambda = 550.0;
   std::vector<double> wl{lambda};
   std::vector<double> dense{2.0};

   // Frustrated total internal reflection: the layer is evanescent at this
   // angle but both outer media propagate, so real power tunnels through.
   ThinFilm thin(wl, {makeLayer(1.2, 0.0, 100.0, true, 1)}, dense, dense);
   FilmResponse r = thin.query(0, 0.3, THINFILM_FROM_LEFT);
   TASK_CHECK(finiteAll(r));
   TASK_CHECK(r.T > 1.0e-6 && r.T < 1.0);
   TASK_CHECK(close(r.R + r.T, 1.0, 1.0e-10));
   std::vector<cx> media{2.0, cx(1.2, 0.0), 2.0};
   RefStack ref = referenceStack(media, std::vector<double>{100.0}, 0.3,
    false, lambda);
   TASK_CHECK(close(r.Rs, ref.R, TOL_TIGHT));
   TASK_CHECK(close(r.Ts, ref.T, TOL_TIGHT));

   // Same barrier extended to 1e6 nm: the evanescent field decays away,
   // results stay finite and stable, never NaN/inf.
   ThinFilm huge(wl, {makeLayer(1.2, 0.0, 1.0e6, true, 1)}, dense, dense);
   FilmResponse h = huge.query(0, 0.3, THINFILM_FROM_LEFT);
   TASK_CHECK(finiteAll(h) && allInRange(h));
   TASK_CHECK(close(h.R, 1.0, 1.0e-12));
   TASK_CHECK(h.T < 1.0e-12);
   TASK_CHECK(close(h.A, 0.0, 1.0e-12));

   // When the exit medium cannot propagate either, normal power flux is
   // identically zero: zero T is physics, not a clamped artifact.
   std::vector<double> airAmbient{1.0};
   ThinFilm noExit(wl, {makeLayer(1.2, 0.0, 50.0, true, 1)}, dense,
    airAmbient);
   FilmResponse e = noExit.query(0, 0.3, THINFILM_FROM_LEFT);
   TASK_CHECK(finiteAll(e));
   TASK_CHECK(close(e.R, 1.0, 1.0e-12));
   TASK_CHECK(e.T < 1.0e-12);
   return 0;
}

static int opticsValidation() {
   std::vector<double> air{1.0};
   bool threw = false;

   #define EXPECT_THROW(expr) \
      threw = false; \
      try { expr; } catch (const std::exception&) { threw = true; } \
      TASK_CHECK(threw)

   EXPECT_THROW(ThinFilm(std::vector<double>{550.0, 540.0}, {}, air, air));
   EXPECT_THROW(ThinFilm(std::vector<double>{299.9}, {}, air, air));
   EXPECT_THROW(ThinFilm(std::vector<double>{900.1}, {}, air, air));
   EXPECT_THROW(ThinFilm(std::vector<double>{550.0},
    {makeLayer(1.5, 0.0, 1.0e7, true, 1)}, air, air));
   EXPECT_THROW(ThinFilm(std::vector<double>{550.0},
    {makeLayer(0.05, 0.0, 10.0, true, 1)}, air, air));
   EXPECT_THROW(ThinFilm(std::vector<double>{550.0},
    {makeLayer(1.5, 10.5, 10.0, true, 1)}, air, air));
   EXPECT_THROW(ThinFilm(std::vector<double>{550.0},
    {makeLayer(1.5, 0.1, 10.0, false, 1)}, air, air));
   EXPECT_THROW(ThinFilm(std::vector<double>{550.0}, {}, air,
    std::vector<double>{10.5}));
   std::vector<ThinFilmLayer> wrongSize{makeLayer(1.5, 0.0, 10.0, true, 2)};
   EXPECT_THROW(ThinFilm(std::vector<double>{550.0}, wrongSize, air, air));

   ThinFilm film(std::vector<double>{550.0},
    {makeLayer(1.5, 0.0, 100.0, true, 1)}, air, air);
   std::string reason;
   FilmResponse response;
   TASK_CHECK(!film.tryQuery(-1, 1.0, THINFILM_FROM_LEFT, response, reason));
   TASK_CHECK(!reason.empty());
   TASK_CHECK(!film.tryQuery(1, 1.0, THINFILM_FROM_LEFT, response, reason));
   TASK_CHECK(!film.tryQuery(0, 0.0, THINFILM_FROM_LEFT, response, reason));
   TASK_CHECK(!film.tryQuery(0, 1.0001, THINFILM_FROM_LEFT, response, reason));
   TASK_CHECK(!film.tryQuery(0,
    std::nan(""), THINFILM_FROM_LEFT, response, reason));
   TASK_CHECK(!film.tryQuery(0, 1.0, static_cast<ThinFilmSide>(99),
    response, reason));
   EXPECT_THROW(film.query(0, 0.5, static_cast<ThinFilmSide>(99)));

   // Resources copy their inputs: mutating the caller's vectors afterwards
   // does not change results.
   std::vector<double> wl{550.0};
   std::vector<ThinFilmLayer> layers{makeLayer(1.5, 0.0, 91.6667, true, 1)};
   ThinFilm copied(wl, layers, air, air);
   FilmResponse before = copied.query(0, 1.0, THINFILM_FROM_LEFT);
   layers[0].n[0] = 9.9;
   layers[0].thickness = 1.0;
   FilmResponse after = copied.query(0, 1.0, THINFILM_FROM_LEFT);
   TASK_CHECK(close(before.R, after.R, 1.0e-15));
   #undef EXPECT_THROW
   return 0;
}

// ===========================================================================
// coherence group
// ===========================================================================

static int coherencePowerFormula() {
   const double lambda = 550.0;
   std::vector<double> wl{lambda};
   std::vector<double> air{1.0};
   for (int attempt = 0; attempt < 2; ++attempt) {
      double cosine = attempt == 0 ? 1.0 : 0.6;
      ThinFilm film(wl, {makeLayer(1.5, 0.0, 20000.0, false, 1)}, air, air);
      FilmResponse r = film.query(0, cosine, THINFILM_FROM_LEFT);
      TASK_CHECK(finiteAll(r) && allInRange(r));
      TASK_CHECK(unitEnergy(r, 1.0e-12));

      // Analytic incoherent slab response per polarization, built from the
      // single-interface Fresnel power r2.
      double si = std::sqrt(std::max(0.0, 1.0 - cosine * cosine));
      double ct = std::sqrt(std::max(0.0, 1.0 - (si / 1.5) * (si / 1.5)));
      double rs = (cosine - 1.5 * ct) / (cosine + 1.5 * ct);
      double rp = (1.5 * cosine - ct) / (1.5 * cosine + ct);
      double r2s = rs * rs, r2p = rp * rp;
      double wantRs = 2.0 * r2s / (1.0 + r2s);
      double wantRp = 2.0 * r2p / (1.0 + r2p);
      TASK_CHECK(close(r.Rs, wantRs, TOL_TIGHT));
      TASK_CHECK(close(r.Rp, wantRp, TOL_TIGHT));
      TASK_CHECK(close(r.Ts, (1.0 - r2s) / (1.0 + r2s), TOL_TIGHT));
      TASK_CHECK(close(r.Tp, (1.0 - r2p) / (1.0 + r2p), TOL_TIGHT));
   }
   // Phase-independent: thickness cannot change an incoherent answer.
   ThinFilm a(wl, {makeLayer(1.5, 0.0, 1000.0, false, 1)}, air, air);
   ThinFilm b(wl, {makeLayer(1.5, 0.0, 900000.0, false, 1)}, air, air);
   FilmResponse ra = a.query(0, 0.8, THINFILM_FROM_LEFT);
   FilmResponse rb = b.query(0, 0.8, THINFILM_FROM_LEFT);
   TASK_CHECK(close(ra.R, rb.R, 1.0e-14));
   TASK_CHECK(close(ra.T, rb.T, 1.0e-14));
   return 0;
}

static int coherenceMixedStack() {
   const double lambda = 550.0;
   std::vector<double> wl{lambda};
   std::vector<double> air{1.0};
   double d1 = lambda / 10.0, d3 = lambda / 7.0;
   std::vector<ThinFilmLayer> layers{
    makeLayer(1.8, 0.0, d1, true, 1),
    makeLayer(1.4, 0.0, 7777.0, false, 1),
    makeLayer(2.2, 0.0, d3, true, 1)};
   ThinFilm film(wl, layers, air, air);
   FilmResponse r = film.query(0, 0.8, THINFILM_FROM_LEFT);
   TASK_CHECK(finiteAll(r) && allInRange(r));
   TASK_CHECK(unitEnergy(r, 1.0e-10));

   // Independent expectation: coherent blocks via the reference matrix,
   // combined with explicit intensity adding.  The blocks meet inside medium
   // 1.4, whose propagating cosine follows from tangential wavevector
   // conservation.
   double kt = std::sqrt(1.0 - 0.8 * 0.8);
   double cosInternal = std::sqrt(std::max(0.0,
    1.0 - (kt / 1.4) * (kt / 1.4)));
   for (int pol = 0; pol < 2; ++pol) {
      bool pPol = pol == 1;
      RefStack left = referenceStack({1.0, 1.8, 1.4}, {d1}, 0.8,
       pPol, lambda);
      RefStack leftBack = referenceStack({1.4, 1.8, 1.0}, {d1},
       cosInternal, pPol, lambda);
      RefStack right = referenceStack({1.4, 2.2, 1.0}, {d3},
       cosInternal, pPol, lambda);
      double denom = 1.0 - leftBack.R * right.R;
      double wantT = left.T * right.T / denom;
      double wantR = left.R + left.T * left.T * right.R / denom;
      double gotR = pol == 0 ? r.Rs : r.Rp;
      double gotT = pol == 0 ? r.Ts : r.Tp;
      TASK_CHECK(close(gotR, wantR, TOL_TIGHT));
      TASK_CHECK(close(gotT, wantT, TOL_TIGHT));
   }
   return 0;
}

static int coherenceIncoherentRejects() {
   const double lambda = 550.0;
   std::vector<double> wl{lambda};
   std::vector<double> dense{2.0};
   std::vector<double> air{1.0};

   bool threw = false;
   try {
      ThinFilm bad(wl, {makeLayer(1.5, 0.2, 100.0, false, 1)}, air, air);
      (void)bad;
   } catch (const std::exception&) {
      threw = true;
   }
   TASK_CHECK(threw); // absorbing incoherent layers are rejected at build

   ThinFilm tir(wl, {makeLayer(1.2, 0.0, 1000.0, false, 1)}, dense, air);
   FilmResponse response;
   std::string reason;
   TASK_CHECK(!tir.tryQuery(0, 0.3, THINFILM_FROM_LEFT, response, reason));
   TASK_CHECK(!reason.empty());
   bool queryThrew = false;
   try {
      tir.query(0, 0.3, THINFILM_FROM_LEFT);
   } catch (const std::exception&) {
      queryThrew = true;
   }
   TASK_CHECK(queryThrew);

   // The same geometry is valid once the angle supports a propagating mode.
   FilmResponse ok = tir.query(0, 1.0, THINFILM_FROM_RIGHT);
   TASK_CHECK(finiteAll(ok) && allInRange(ok));
   TASK_CHECK(unitEnergy(ok, 1.0e-12));
   return 0;
}

static int coherenceTwoIncoherentSlabs() {
   const double lambda = 550.0;
   std::vector<double> wl{lambda};
   std::vector<double> air{1.0};
   std::vector<ThinFilmLayer> layers{
    makeLayer(1.3, 0.0, 5000.0, false, 1),
    makeLayer(1.6, 0.0, 9000.0, false, 1)};
   ThinFilm film(wl, layers, air, air);
   FilmResponse r = film.query(0, 1.0, THINFILM_FROM_LEFT);
   TASK_CHECK(finiteAll(r) && allInRange(r));
   TASK_CHECK(unitEnergy(r, 1.0e-10));

   // Independent power adding from individual interface Fresnel values.
   // Each interface is a two-direction module; combine with the explicit
   // Byrnes incoherent-junction formulas.
   auto r2 = [](double n1, double n2) {
      double f = (n1 - n2) / (n1 + n2);
      return f * f;
   };
   struct PM { double R, T, Rp, Tp; };
   auto iface = [&](double n1, double n2) {
      double r = r2(n1, n2);
      return PM{r, 1.0 - r, r, 1.0 - r};
   };
   auto combine = [](const PM& A, const PM& B) {
      double denom = 1.0 - A.Rp * B.R;
      return PM{
       A.R + A.T * A.Tp * B.R / denom,
       A.T * B.T / denom,
       B.Rp + B.Tp * B.T * A.Rp / denom,
       A.Tp * B.Tp / denom};
   };
   PM total = combine(combine(iface(1.0, 1.3), iface(1.3, 1.6)),
    iface(1.6, 1.0));
   TASK_CHECK(close(r.R, total.R, TOL_TIGHT));
   TASK_CHECK(close(r.T, total.T, TOL_TIGHT));
   TASK_CHECK(close(r.T, 1.0 - total.R, TOL_TIGHT));
   return 0;
}

static int coherenceThickCoherentSplit() {
   const double lambda = 550.0;
   std::vector<double> wl{lambda};
   std::vector<double> air{1.0};
   // Absorbing coherent layers stay phase locked even when very thick.
   ThinFilm one(wl, {makeLayer(2.0, 0.08, 4000.0, true, 1)}, air, air);
   ThinFilm two(wl, {
    makeLayer(2.0, 0.08, 2000.0, true, 1),
    makeLayer(2.0, 0.08, 2000.0, true, 1)}, air, air);
   FilmResponse a = one.query(0, 0.75, THINFILM_FROM_LEFT);
   FilmResponse b = two.query(0, 0.75, THINFILM_FROM_LEFT);
   TASK_CHECK(finiteAll(a) && finiteAll(b));
   TASK_CHECK(close(a.Rs, b.Rs, TOL_TIGHT));
   TASK_CHECK(close(a.Ts, b.Ts, TOL_TIGHT));
   TASK_CHECK(unitEnergy(a, 1.0e-10));
   // Marking the same slab incoherent must give a different, thickness
   // independent answer.
   ThinFilm inc(wl, {makeLayer(2.0, 0.0, 4000.0, false, 1)}, air, air);
   FilmResponse c = inc.query(0, 0.75, THINFILM_FROM_LEFT);
   TASK_CHECK(std::fabs(c.R - a.R) > 1.0e-4);
   return 0;
}

// ===========================================================================
// transport group
// ===========================================================================

namespace {

struct TransportScene {
   RayTracer tracer;
   std::istringstream materialInput;
   FlatColor material;

   TransportScene() : tracer(64, 48, 1, 1, 1),
    materialInput("0.8 0.8 0.8"), material(materialInput) {
      material.setNormalMap(0);
   }

   Triangle* addTriangle(const Vector& a, const Vector& b, const Vector& c) {
      Triangle* triangle = new Triangle(a, b, c, &material);
      tracer.addObject(triangle);
      return triangle;
   }

   Sphere* addSphere(const Vector& center, double radius) {
      Sphere* sphere = new Sphere(center, radius, &material);
      tracer.addObject(sphere);
      return sphere;
   }

   void buildBsp() {
      tracer.bsp = new BSP(0, 'x', tracer.objects);
   }
};

std::shared_ptr<ThinFilm> constantFilm(int slots, double n, double k,
 double thickness, bool coherent = true) {
   std::vector<double> wl;
   for (int i = 0; i < slots; ++i) {
      wl.push_back(400.0 + 300.0 * i / std::max(1, slots - 1));
   }
   std::vector<ThinFilmLayer> layers{makeLayer(n, k, thickness, coherent,
    slots)};
   return std::make_shared<ThinFilm>(wl, layers,
    constantSpectrum(slots, 1.0), constantSpectrum(slots, 1.0));
}

std::vector<std::vector<double> > unitWeights(int slots) {
   return std::vector<std::vector<double> >(3,
    constantSpectrum(slots, 1.0));
}

} // namespace

static int transportSingleFilm() {
   const int slots = 5;
   TransportScene scene;
   Triangle* film = scene.addTriangle(
    Vector(-10, -10, 0), Vector(10, -10, 0), Vector(0, 10, 0));
   Sphere* terminal = scene.addSphere(Vector(0, 0, -5), 1.0);
   scene.buildBsp();

   auto resource = constantFilm(slots, 1.5, 0.0, 550.0 / (4.0 * 1.5));
   FilmTracer ft(scene.tracer, slots);
   ft.bindFilm(film, resource);
   ft.bindTerminal(terminal, constantSpectrum(slots, 1.0));

   FilmTracer::TraceResult result = ft.trace(
    Vector(0, 0, 5), Vector(0, 0, -1), constantSpectrum(slots, 0.0),
    unitWeights(slots), 10, 100);
   TASK_CHECK(result.complete);
   TASK_CHECK(result.filmEvents == 1);
   TASK_CHECK(result.bspQueries == 3); // film, reflected miss, terminal
   double expectedSum = 0.0;
   for (int s = 0; s < slots; ++s) {
      // The grid wavelengths differ, so the quarter-wave response is queried
      // per slot rather than assumed constant across the spectrum.
      FilmResponse expected = resource->query(s, 1.0, THINFILM_FROM_LEFT);
      TASK_CHECK(close(result.spectrum[s], expected.T, TOL_TIGHT));
      expectedSum += expected.T;
   }
   for (int c = 0; c < 3; ++c) {
      TASK_CHECK(close(result.rgb[c], expectedSum, TOL_TIGHT));
   }
   return 0;
}

static int transportWavelengthCountInvariant() {
   TransportScene sceneA;
   Triangle* filmA = sceneA.addTriangle(
    Vector(-10, -10, 0), Vector(10, -10, 0), Vector(0, 10, 0));
   sceneA.addSphere(Vector(0, 0, -5), 1.0);
   sceneA.buildBsp();

   TransportScene sceneB;
   Triangle* filmB = sceneB.addTriangle(
    Vector(-10, -10, 0), Vector(10, -10, 0), Vector(0, 10, 0));
   Sphere* terminalB = sceneB.addSphere(Vector(0, 0, -5), 1.0);
   sceneB.buildBsp();

   FilmTracer one(sceneA.tracer, 1);
   one.bindFilm(filmA, constantFilm(1, 1.5, 0.0, 91.6667));
   FilmTracer many(sceneB.tracer, 32);
   many.bindFilm(filmB, constantFilm(32, 1.5, 0.0, 91.6667));
   many.bindTerminal(terminalB, constantSpectrum(32, 1.0));

   FilmTracer::TraceResult r1 = one.trace(Vector(0, 0, 5), Vector(0, 0, -1),
    constantSpectrum(1, 0.0), unitWeights(1), 10, 100);
   FilmTracer::TraceResult r32 = many.trace(Vector(0, 0, 5),
    Vector(0, 0, -1), constantSpectrum(32, 0.0), unitWeights(32), 10, 100);
   TASK_CHECK(r1.complete && r32.complete);
   TASK_CHECK(r1.bspQueries == r32.bspQueries);
   TASK_CHECK(r1.filmEvents == r32.filmEvents);
   TASK_CHECK(r1.bspQueries == 3);
   return 0;
}

static int transportTwoFilmProductAndBackSide() {
   const int slots = 7;
   TransportScene scene;
   // Small front plate: its limited extent lets the tilted rear plate's
   // reflected ray escape to the background instead of re-hitting it.
   Triangle* plateA = scene.addTriangle(
    Vector(-1, -1, 0), Vector(1, -1, 0), Vector(0, 1, 0));
   // Tilted rear plate.  Its winding normal n = (0.342, 0, 0.94) still faces
   // the incoming +z side, so the straight ray is a front-face hit at a
   // non-normal angle.
   Vector center(0, 0, -3);
   Vector tangent(0.94, 0, -0.342);
   Vector binormal(0, 1, 0);
   Triangle* plateB = scene.addTriangle(
    center - tangent * 4.0 - binormal * 2.0,
    center + tangent * 4.0 - binormal * 2.0,
    center + binormal * 6.0);
   Triangle* terminal = scene.addTriangle(
    Vector(-20, -20, -8), Vector(20, -20, -8), Vector(0, 20, -8));
   scene.buildBsp();

   auto resource = constantFilm(slots, 1.5, 0.0, 91.6667);
   FilmTracer ft(scene.tracer, slots);
   ft.bindFilm(plateA, resource);
   ft.bindFilm(plateB, resource);
   ft.bindTerminal(terminal, constantSpectrum(slots, 1.0));

   // Black background: only the twice-transmitted path reaches the terminal.
   // The two plates are hit at different real angles.
   double cosA = 1.0;
   Vector normalB = (plateB->v1 - plateB->v0)
    .cross(plateB->v2 - plateB->v0).normalize();
   double cosB = -Vector(0, 0, -1).dot(normalB);
   FilmTracer::TraceResult dark = ft.trace(Vector(0, 0, 5),
    Vector(0, 0, -1), constantSpectrum(slots, 0.0), unitWeights(slots),
    20, 200);
   TASK_CHECK(dark.complete);
   TASK_CHECK(dark.filmEvents >= 2);
   for (int s = 0; s < slots; ++s) {
      FilmResponse ra = resource->query(s, cosA, THINFILM_FROM_LEFT);
      FilmResponse rb = resource->query(s, cosB, THINFILM_FROM_LEFT);
      TASK_CHECK(close(dark.spectrum[s], ra.T * rb.T, TOL_TIGHT));
   }

   // White background and white terminal on lossless films: all power is
   // accounted for, reflected light included.
   FilmTracer::TraceResult bright = ft.trace(Vector(0, 0, 5),
    Vector(0, 0, -1), constantSpectrum(slots, 1.0), unitWeights(slots),
    10, 100);
   TASK_CHECK(bright.complete);
   for (int s = 0; s < slots; ++s) {
      TASK_CHECK(close(bright.spectrum[s], 1.0, 1.0e-10));
   }

   // Back-side hit reverses the film order.  An absorbing asymmetric film
   // has different reflectance from the two sides (reciprocal transmission
   // stays equal), so reflected radiance distinguishes them.  Each layout
   // puts a black terminal on the transmission side and a white background
   // on the reflection side.
   std::vector<double> wl{550.0};
   std::vector<ThinFilmLayer> asym{
    makeLayer(1.5, 0.4, 30.0, true, 1),
    makeLayer(2.2, 0.1, 80.0, true, 1)};
   auto asymFilm = std::make_shared<ThinFilm>(wl, asym,
    std::vector<double>{1.0}, std::vector<double>{1.0});
   FilmResponse wantFront = asymFilm->query(0, 1.0, THINFILM_FROM_LEFT);
   FilmResponse wantBack = asymFilm->query(0, 1.0, THINFILM_FROM_RIGHT);
   TASK_CHECK(std::fabs(wantFront.R - wantBack.R) > 0.01);

   TransportScene frontScene;
   Triangle* frontPlate = frontScene.addTriangle(
    Vector(-10, -10, 0), Vector(10, -10, 0), Vector(0, 10, 0));
   frontScene.addTriangle(
    Vector(-20, -20, -8), Vector(20, -20, -8), Vector(0, 20, -8));
   frontScene.buildBsp();
   FilmTracer fft(frontScene.tracer, 1);
   fft.bindFilm(frontPlate, asymFilm);
   // frontSink deliberately left unbound: it is a black terminal.
   FilmTracer::TraceResult front = fft.trace(Vector(0, 0, 5),
    Vector(0, 0, -1), std::vector<double>{1.0}, unitWeights(1), 5, 50);
   TASK_CHECK(front.complete);
   TASK_CHECK(close(front.spectrum[0], wantFront.R, TOL_TIGHT));

   TransportScene backScene;
   Triangle* backPlate = backScene.addTriangle(
    Vector(-10, -10, 0), Vector(10, -10, 0), Vector(0, 10, 0));
   backScene.addTriangle(
    Vector(-20, -20, 8), Vector(20, -20, 8), Vector(0, 20, 8));
   backScene.buildBsp();
   FilmTracer bft(backScene.tracer, 1);
   bft.bindFilm(backPlate, asymFilm);
   FilmTracer::TraceResult back = bft.trace(Vector(0, 0, -5),
    Vector(0, 0, 1), std::vector<double>{1.0}, unitWeights(1), 5, 50);
   TASK_CHECK(back.complete);
   TASK_CHECK(close(back.spectrum[0], wantBack.R, TOL_TIGHT));
   return 0;
}

static int transportOcclusionAndDepth() {
   const int slots = 3;
   TransportScene scene;
   Triangle* film = scene.addTriangle(
    Vector(-10, -10, 0), Vector(10, -10, 0), Vector(0, 10, 0));
   Sphere* blocker = scene.addSphere(Vector(0, 0, 2), 1.0);
   scene.buildBsp();

   FilmTracer ft(scene.tracer, slots);
   ft.bindFilm(film, constantFilm(slots, 1.5, 0.0, 91.6667));
   ft.bindTerminal(blocker, constantSpectrum(slots, 0.7));

   FilmTracer::TraceResult result = ft.trace(Vector(0, 0, 5),
    Vector(0, 0, -1), constantSpectrum(slots, 0.1), unitWeights(slots),
    5, 50);
   TASK_CHECK(result.complete);
   TASK_CHECK(result.filmEvents == 0);      // nearer sphere wins
   TASK_CHECK(result.bspQueries == 1);      // single BSP query, then terminal
   for (int s = 0; s < slots; ++s) {
      TASK_CHECK(close(result.spectrum[s], 0.7, TOL_TIGHT));
   }

   // A ray missing the sphere still reaches the film behind it.
   FilmTracer::TraceResult miss = ft.trace(Vector(1.1, 0, 5),
    Vector(0, 0, -1), constantSpectrum(slots, 0.0), unitWeights(slots),
    5, 50);
   TASK_CHECK(miss.complete);
   TASK_CHECK(miss.filmEvents == 1);
   return 0;
}

static int transportBudgets() {
   const int slots = 2;
   TransportScene scene;
   Triangle* film = scene.addTriangle(
    Vector(-10, -10, 0), Vector(10, -10, 0), Vector(0, 10, 0));
   Sphere* terminal = scene.addSphere(Vector(0, 0, -5), 1.0);
   scene.buildBsp();

   FilmTracer ft(scene.tracer, slots);
   ft.bindFilm(film, constantFilm(slots, 1.5, 0.0, 91.6667));
   ft.bindTerminal(terminal, constantSpectrum(slots, 1.0));

   // Zero film budget still shows a direct terminal when no film is in path.
   TransportScene plain;
   Sphere* direct = plain.addSphere(Vector(0, 0, -5), 1.0);
   plain.buildBsp();
   FilmTracer pft(plain.tracer, slots);
   pft.bindTerminal(direct, constantSpectrum(slots, 1.0));
   FilmTracer::TraceResult directResult = pft.trace(Vector(0, 0, 5),
    Vector(0, 0, -1), constantSpectrum(slots, 0.0), unitWeights(slots),
    0, 10);
   TASK_CHECK(directResult.complete);
   TASK_CHECK(directResult.filmEvents == 0);
   TASK_CHECK(close(directResult.spectrum[0], 1.0, TOL_TIGHT));

   // Zero budget with a film in the path must be reported incomplete, and no
   // fake RGB may be returned.
   FilmTracer::TraceResult blocked = ft.trace(Vector(0, 0, 5),
    Vector(0, 0, -1), constantSpectrum(slots, 0.0), unitWeights(slots),
    0, 100);
   TASK_CHECK(!blocked.complete);
   TASK_CHECK(!blocked.reason.empty());
   TASK_CHECK(blocked.spectrum.empty());
   TASK_CHECK(blocked.rgb[0] == 0.0 && blocked.rgb[1] == 0.0 &&
    blocked.rgb[2] == 0.0);

   // BSP query budget exhaustion is likewise reported incomplete.
   FilmTracer::TraceResult starved = ft.trace(Vector(0, 0, 5),
    Vector(0, 0, -1), constantSpectrum(slots, 0.0), unitWeights(slots),
    10, 1);
   TASK_CHECK(!starved.complete);
   TASK_CHECK(!starved.reason.empty());
   TASK_CHECK(starved.spectrum.empty());
   TASK_CHECK(starved.bspQueries == 1);
   return 0;
}

static int transportStrictZeroPruning() {
   const int slots = 2;
   TransportScene scene;
   Triangle* perfectFilm = scene.addTriangle(
    Vector(-10, -10, 0), Vector(10, -10, 0), Vector(0, 10, 0));
   Sphere* terminal = scene.addSphere(Vector(0, 0, -5), 1.0);
   scene.buildBsp();

   // Zero-thickness layer between identical air ambients: R is exactly zero.
   auto perfect = std::make_shared<ThinFilm>(
    std::vector<double>{450.0, 650.0},
    std::vector<ThinFilmLayer>{makeLayer(1.5, 0.0, 0.0, true, slots)},
    constantSpectrum(slots, 1.0), constantSpectrum(slots, 1.0));
   FilmTracer ft(scene.tracer, slots);
   ft.bindFilm(perfectFilm, perfect);
   ft.bindTerminal(terminal, constantSpectrum(slots, 1.0));

   FilmTracer::TraceResult result = ft.trace(Vector(0, 0, 5),
    Vector(0, 0, -1), constantSpectrum(slots, 0.0), unitWeights(slots),
    5, 50);
   TASK_CHECK(result.complete);
   TASK_CHECK(result.filmEvents == 1);
   TASK_CHECK(result.bspQueries == 2); // reflected branch strictly pruned
   for (int s = 0; s < slots; ++s) {
      TASK_CHECK(close(result.spectrum[s], 1.0, TOL_TIGHT));
   }

   // Tiny but nonzero coefficients are never pruned by brightness: use a
   // weakly reflecting film and confirm both branches still execute.
   TransportScene weakScene;
   Triangle* weakPlate = weakScene.addTriangle(
    Vector(-10, -10, 0), Vector(10, -10, 0), Vector(0, 10, 0));
   weakScene.addSphere(Vector(0, 0, -5), 1.0);
   weakScene.buildBsp();
   FilmTracer wft(weakScene.tracer, 1);
   wft.bindFilm(weakPlate, constantFilm(1, 1.0001, 0.0, 1.0));
   FilmTracer::TraceResult weak = wft.trace(Vector(0, 0, 5),
    Vector(0, 0, -1), std::vector<double>{0.0}, unitWeights(1), 5, 50);
   TASK_CHECK(weak.complete);
   TASK_CHECK(weak.bspQueries == 3); // both branches retained
   return 0;
}

static int transportTracerIsolation() {
   const int slots = 4;
   TransportScene scene;
   Triangle* plate = scene.addTriangle(
    Vector(-10, -10, 0), Vector(10, -10, 0), Vector(0, 10, 0));
   Sphere* terminal = scene.addSphere(Vector(0, 0, -5), 1.0);
   scene.buildBsp();

   FilmTracer first(scene.tracer, slots);
   first.bindFilm(plate, constantFilm(slots, 1.5, 0.0, 91.6667));
   first.bindTerminal(terminal, constantSpectrum(slots, 1.0));
   FilmTracer second(scene.tracer, slots);
   second.bindTerminal(terminal, constantSpectrum(slots, 0.4));
   // The second tracer has no film binding: the plate is black.

   FilmTracer::TraceResult r1 = first.trace(Vector(0, 0, 5),
    Vector(0, 0, -1), constantSpectrum(slots, 0.0), unitWeights(slots),
    5, 50);
   FilmTracer::TraceResult r2 = second.trace(Vector(0, 0, 5),
    Vector(0, 0, -1), constantSpectrum(slots, 0.0), unitWeights(slots),
    5, 50);
   FilmTracer::TraceResult r1b = first.trace(Vector(0, 0, 5),
    Vector(0, 0, -1), constantSpectrum(slots, 0.0), unitWeights(slots),
    5, 50);
   TASK_CHECK(r1.complete && r2.complete && r1b.complete);
   TASK_CHECK(r1.filmEvents == 1 && r2.filmEvents == 0);
   TASK_CHECK(r1.spectrum[0] > 0.5);
   TASK_CHECK(close(r2.spectrum[0], 0.0, TOL_TIGHT)); // black unbound plate
   TASK_CHECK(close(r1.spectrum[0], r1b.spectrum[0], TOL_TIGHT));

   // Invalid tracer inputs fail with reasons.
   bool threw = false;
   try {
      first.trace(Vector(0, 0, 5), Vector(0, 0, -1),
       constantSpectrum(slots + 1, 0.0), unitWeights(slots), 5, 50);
   } catch (const std::exception&) {
      threw = true;
   }
   TASK_CHECK(threw);
   return 0;
}

static int transportSpectralImage() {
   const int slots = 13;
   std::vector<double> wavelengths;
   for (int i = 0; i < slots; ++i) {
      wavelengths.push_back(400.0 + 25.0 * i);
   }
   std::vector<ThinFilmLayer> layers{
    makeLayer(1.5, 0.0, 550.0 / (4.0 * 1.5), true, slots)};
   auto film = std::make_shared<ThinFilm>(wavelengths, layers,
    constantSpectrum(slots, 1.0), constantSpectrum(slots, 1.0));

   TransportScene scene;
   Triangle* plate = scene.addTriangle(
    Vector(-20, -20, 0), Vector(20, -20, 0), Vector(0, 20, 0));
   Triangle* terminal = scene.addTriangle(
    Vector(-40, -40, -8), Vector(40, -40, -8), Vector(0, 40, -8));
   scene.buildBsp();
   FilmTracer ft(scene.tracer, slots);
   ft.bindFilm(plate, film);
   // Sub-unity terminal radiance keeps the linear colors inside [0, 1] so
   // the encoded TGA bytes differ between channels instead of all clamping.
   const double terminalRadiance = 0.2;
   ft.bindTerminal(terminal, constantSpectrum(slots, terminalRadiance));

   // Three non-negative discrete response windows: blue, green, red.
   std::vector<std::vector<double> > weights(3,
    constantSpectrum(slots, 0.0));
   for (int i = 0; i < slots; ++i) {
      if (wavelengths[i] < 500.0) weights[2][i] = 1.0;
      else if (wavelengths[i] < 600.0) weights[1][i] = 1.0;
      else weights[0][i] = 1.0;
   }

   const int width = 64, height = 48;
   Image image(width, height);
   for (int x = 0; x < width; ++x) {
      double tilt = -0.8 + 1.6 * x / (width - 1);
      Vector direction(tilt, 0.0, -1.0);
      FilmTracer::TraceResult result = ft.trace(Vector(0, 0, 5), direction,
       constantSpectrum(slots, 0.0), weights, 20, 10000);
      TASK_CHECK(result.complete);
      for (int y = 0; y < height; ++y) {
         image.pixel(x, y, Color(result.rgb[0], result.rgb[1],
          result.rgb[2]));
      }
   }
   const char* path = ".task-build/film_preview.tga";
   image.WriteTga(path, false);

   // Read the TGA back and verify its header and a representative pixel
   // against an independently computed linear color reference.
   std::ifstream file(path, std::ios::binary);
   TASK_CHECK(file.good());
   std::vector<unsigned char> bytes(
    (std::istreambuf_iterator<char>(file)),
    std::istreambuf_iterator<char>());
   TASK_CHECK(bytes.size() ==
    static_cast<size_t>(18 + width * height * 3));
   TASK_CHECK(bytes[2] == 2);
   TASK_CHECK(bytes[12] == width && bytes[13] == 0);
   TASK_CHECK(bytes[14] == height && bytes[15] == 0);
   TASK_CHECK(bytes[16] == 24);

   const int px = 47, py = 24;
   double tilt = -0.8 + 1.6 * px / (width - 1);
   double cosine = 1.0 / std::sqrt(1.0 + tilt * tilt);
   double refRgb[3] = {0.0, 0.0, 0.0};
   for (int s = 0; s < slots; ++s) {
      FilmResponse r = film->query(s, cosine, THINFILM_FROM_LEFT);
      for (int c = 0; c < 3; ++c) {
         refRgb[c] += terminalRadiance * r.T * weights[c][s];
      }
   }
   FilmTracer::TraceResult center = ft.trace(Vector(0, 0, 5),
    Vector(tilt, 0, -1), constantSpectrum(slots, 0.0), weights, 20, 10000);
   // The production Ray/Vector normalizes with single-precision sqrtf, so
   // the geometric cosine carries ~1e-7 error; the underlying ThinFilm
   // optics itself is checked at 1e-11 elsewhere.
   const double transportTol = 1.0e-7;
   for (int c = 0; c < 3; ++c) {
      TASK_CHECK(close(center.rgb[c], refRgb[c], transportTol));
      double clamped = refRgb[c] > 1.0 ? 1.0 : refRgb[c];
      unsigned char expected =
       static_cast<unsigned char>(clamped * 255.0);
      size_t offset = 18 + (px * height + py) * 3;
      // File channel order is BGR.
      TASK_CHECK(std::fabs(bytes[offset + (2 - c)] - expected) <= 1);
   }
   return 0;
}

// ===========================================================================
// registry
// ===========================================================================

extern const struct task_case task_cases[] = {
   {"optics", "single_interface", opticsSingleInterface},
   {"optics", "airy_mandated_values", opticsAiryMandated},
   {"optics", "phase_integral", opticsPhaseIntegral},
   {"optics", "oblique_vs_reference", opticsObliqueVsReference},
   {"optics", "reverse_asymmetric", opticsReverseAsymmetric},
   {"optics", "zero_thickness", opticsZeroThickness},
   {"optics", "split_coherent_layer", opticsSplitLayer},
   {"optics", "absorbing", opticsAbsorbing},
   {"optics", "evanescent_barrier", opticsEvanescentBarrier},
   {"optics", "validation", opticsValidation},
   {"coherence", "incoherent_power_formula", coherencePowerFormula},
   {"coherence", "mixed_coherent_incoherent", coherenceMixedStack},
   {"coherence", "incoherent_rejects_evanescent",
    coherenceIncoherentRejects},
   {"coherence", "two_incoherent_slabs", coherenceTwoIncoherentSlabs},
   {"coherence", "thick_coherent_split", coherenceThickCoherentSplit},
   {"transport", "single_film", transportSingleFilm},
   {"transport", "wavelength_count_invariant",
    transportWavelengthCountInvariant},
   {"transport", "two_film_product_and_back_side",
    transportTwoFilmProductAndBackSide},
   {"transport", "occlusion_and_depth", transportOcclusionAndDepth},
   {"transport", "budgets", transportBudgets},
   {"transport", "strict_zero_pruning", transportStrictZeroPruning},
   {"transport", "tracer_isolation", transportTracerIsolation},
   {"transport", "spectral_image", transportSpectralImage},
};
extern const size_t task_case_count =
 sizeof(task_cases) / sizeof(task_cases[0]);
