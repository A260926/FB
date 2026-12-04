#include "ThinFilm.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <sstream>

namespace {

const double kPi = 3.141592653589793238462643383279502884;
const double kMinLambda = 300.0;
const double kMaxLambda = 900.0;
const double kMinIndex = 0.1;
const double kMaxIndex = 10.0;
const double kMaxThickness = 1.0e6;
const std::size_t kMaxWavelengths = 64;
const std::size_t kMaxLayers = 64;

bool finiteDouble(double x) {
   return std::isfinite(x);
}

bool inRange(double x, double lo, double hi) {
   return finiteDouble(x) && x >= lo && x <= hi;
}

bool complexFinite(const std::complex<double>& z) {
   return std::isfinite(z.real()) && std::isfinite(z.imag());
}

/**
 * Normal component of the wave vector in units of vacuum k0:
 *   g = N * cos(theta) = sqrt(N^2 - q^2),
 * where q = n_inc * sin(theta_inc) is the conserved tangential component.
 * The branch with Im(g) >= 0 is the passive forward-decaying branch under the
 * exp(-i omega t) / exp(i k_z z) convention.
 */
std::complex<double> forwardNormalFactor(std::complex<double> N, double q) {
   std::complex<double> g = std::sqrt(N * N - std::complex<double>(q * q, 0.0));
   if (g.imag() < 0.0 || (g.imag() == 0.0 && g.real() < 0.0)) {
      g = -g;
   }
   return g;
}

// Polarization ids: 0 = s (TE), 1 = p (TM).
// Interface amplitude coefficients for tangential electric field components,
// written directly in terms of N and the (possibly complex) cosine c so that
// no division by a vanishing cosine is needed at grazing/critical angles.
std::complex<double> interfaceR(std::complex<double> NA, std::complex<double> cA,
                                std::complex<double> NB, std::complex<double> cB,
                                int pol) {
   if (pol == 0) {
      std::complex<double> a = NA * cA;
      std::complex<double> b = NB * cB;
      return (a - b) / (a + b);
   } else {
      std::complex<double> a = NA * cB;
      std::complex<double> b = NB * cA;
      return (a - b) / (a + b);
   }
}

std::complex<double> interfaceT(std::complex<double> NA, std::complex<double> cA,
                                std::complex<double> NB, std::complex<double> cB,
                                int pol) {
   if (pol == 0) {
      std::complex<double> a = NA * cA;
      std::complex<double> b = NB * cB;
      return std::complex<double>(2.0, 0.0) * a / (a + b);
   } else {
      std::complex<double> a = NA * cB;
      std::complex<double> b = NB * cA;
      return std::complex<double>(2.0, 0.0) * a / (a + b);
   }
}

struct CoherentResponse {
   double R;
   double T;
   bool ok;
   std::string error;
};

/**
 * Stable coherent response of an ordered run of coherent layers between real
 * external media nL (left) and nR (right) at wavelength lambdaNm and conserved
 * tangential wave vector q.
 *
 * The right-to-left Airy recurrence only uses the one-way propagation factor
 * p = exp(i * 2*pi*d*g/lambda) with |p| <= 1 for passive media; no cos/sin of
 * a large complex phase is ever evaluated, so 1e6 nm absorbing/evanescent
 * layers stay finite (the round-trip factor simply underflows to zero).
 */
CoherentResponse coherentResponse(const std::vector<ThinFilmLayer>& layers,
                                   double nL, double nR, double lambdaNm,
                                   double q, int pol) {
   std::complex<double> NL(nL, 0.0);
   std::complex<double> NR(nR, 0.0);
   std::complex<double> gL = forwardNormalFactor(NL, q);
   std::complex<double> cL = gL / NL;
   std::complex<double> gR = forwardNormalFactor(NR, q);
   std::complex<double> cR = gR / NR;

   std::vector<std::complex<double> > Ns(layers.size());
   std::vector<std::complex<double> > cs(layers.size());
   std::vector<std::complex<double> > gs(layers.size());
   for (std::size_t i = 0; i < layers.size(); ++i) {
      Ns[i] = std::complex<double>(layers[i].n, layers[i].k);
      gs[i] = forwardNormalFactor(Ns[i], q);
      cs[i] = gs[i] / Ns[i];
   }

   std::complex<double> rho;  // total tangential-E reflection amplitude at left plane
   std::complex<double> tau;  // total tangential-E transmission amplitude at right plane

   if (layers.empty()) {
      rho = interfaceR(NL, cL, NR, cR, pol);
      tau = interfaceT(NL, cL, NR, cR, pol);
   } else {
      // Base load: the exit interface of the last layer into the right medium.
      rho = interfaceR(Ns.back(), cs.back(), NR, cR, pol);
      tau = interfaceT(Ns.back(), cs.back(), NR, cR, pol);

      for (int idx = static_cast<int>(layers.size()) - 1; idx >= 0; --idx) {
         std::complex<double> NA = (idx == 0) ? NL : Ns[static_cast<std::size_t>(idx - 1)];
         std::complex<double> cA = (idx == 0) ? cL : cs[static_cast<std::size_t>(idx - 1)];

         std::complex<double> r = interfaceR(NA, cA, Ns[static_cast<std::size_t>(idx)],
                                             cs[static_cast<std::size_t>(idx)], pol);
         std::complex<double> ta = interfaceT(NA, cA, Ns[static_cast<std::size_t>(idx)],
                                              cs[static_cast<std::size_t>(idx)], pol);

         double scale = 2.0 * kPi * layers[static_cast<std::size_t>(idx)].thicknessNm / lambdaNm;
         std::complex<double> delta = gs[static_cast<std::size_t>(idx)] * scale;
         std::complex<double> p = std::exp(std::complex<double>(0.0, 1.0) * delta);
         std::complex<double> p2 = p * p;

         std::complex<double> den = std::complex<double>(1.0, 0.0) + r * p2 * rho;
         if (!complexFinite(den) || std::abs(den) < 1.0e-300) {
            return CoherentResponse{0.0, 0.0, false,
                                    "coherent recurrence reached a singular denominator"};
         }

         rho = r + (std::complex<double>(1.0, 0.0) - r * r) * p2 * rho / den;
         tau = ta * p * tau / den;

         if (!complexFinite(rho) || !complexFinite(tau)) {
            return CoherentResponse{0.0, 0.0, false,
                                    "coherent recurrence produced non-finite amplitudes"};
         }
      }
   }

   double R = std::abs(rho);
   R *= R;

   // Normal power flux ratio.  For the tangential electric amplitude used by
   // the recurrence the normalized admittance is eta = N*c for s and
   // eta = N/c for p, and S_z ~ |E_t|^2 Re(eta).  An evanescent outer medium
   // has Re(eta) == 0 and therefore transmits no normal power.
   std::complex<double> etaL = (pol == 0) ? NL * cL : NL / cL;
   std::complex<double> etaR = (pol == 0) ? NR * cR : NR / cR;
   double fluxIn = etaL.real();
   double fluxOut = etaR.real();
   double T = 0.0;
   if (finiteDouble(fluxIn) && fluxIn > 0.0 &&
       finiteDouble(fluxOut) && fluxOut > 0.0) {
      double at = std::abs(tau);
      T = at * at * fluxOut / fluxIn;
   }

   if (!finiteDouble(R) || !finiteDouble(T)) {
      return CoherentResponse{0.0, 0.0, false,
                              "coherent response produced non-finite power coefficients"};
   }
   return CoherentResponse{R, T, true, ""};
}

/** Round only floating-point dust at the [0,1] boundaries; never hides errors. */
double roundPowerDust(double x) {
   if (!finiteDouble(x)) return x;
   if (x < 0.0 && x > -1.0e-12) return 0.0;
   if (x > 1.0 && x < 1.0 + 1.0e-12) return 1.0;
   return x;
}

struct BlockCoefficients {
   double Rl, Tl;  // incidence from the block's left boundary medium
   double Rr, Tr;  // incidence from the block's right boundary medium
};

/**
 * Evaluate one maximal coherent run (possibly empty, in which case it is the
 * single interface between its two boundary media) in both directions at the
 * same conserved q.
 */
bool blockCoefficients(const std::vector<ThinFilmLayer>& block,
                        double nLeft, double nRight, double lambdaNm,
                        double q, int pol, BlockCoefficients& out,
                        std::string& reason) {
   CoherentResponse fwd = coherentResponse(block, nLeft, nRight, lambdaNm, q, pol);
   if (!fwd.ok) { reason = fwd.error; return false; }

   std::vector<ThinFilmLayer> reversed(block.rbegin(), block.rend());
   CoherentResponse rev = coherentResponse(reversed, nRight, nLeft, lambdaNm, q, pol);
   if (!rev.ok) { reason = rev.error; return false; }

   out.Rl = roundPowerDust(fwd.R);
   out.Tl = roundPowerDust(fwd.T);
   out.Rr = roundPowerDust(rev.R);
   out.Tr = roundPowerDust(rev.T);
   return true;
}

/**
 * Full stack evaluation for one polarization in incident orientation.
 *
 * The ordered layers are split into maximal coherent blocks separated by
 * incoherent layers.  Each incoherent layer is a lossless phase-randomizing
 * gap: the interfaces at its faces are owned by the adjacent coherent blocks
 * (an empty block is the bare interface), and all round trips inside the gap
 * are summed in power via the geometric factor R_left * R_right.  Two
 * neighbouring gaps are chained with the same directional power recursion.
 */
bool evaluateHybrid(const std::vector<ThinFilmLayer>& ordered,
                    double nIncident, double nExit, double lambdaNm,
                    double cosIncidence, int pol,
                    double& R, double& T, std::string& reason) {
   double sin2 = 1.0 - cosIncidence * cosIncidence;
   if (sin2 < 0.0) sin2 = 0.0;  // cos <= 1 by construction; guard roundoff
   double q = nIncident * std::sqrt(sin2);

   // An incoherent layer is only meaningful when it supports a propagating
   // mode at the query angle (normal wave vector component strictly real).
   for (std::size_t i = 0; i < ordered.size(); ++i) {
      const ThinFilmLayer& layer = ordered[i];
      if (!layer.coherent && !(q < layer.n)) {
         std::ostringstream os;
         os << "incoherent layer " << i << " (n=" << layer.n
            << ") has no propagating mode at cos(theta)=" << cosIncidence
            << " (tangential q=" << q << ")";
         reason = os.str();
         return false;
      }
   }

   std::vector<std::vector<ThinFilmLayer> > blocks;
   std::vector<ThinFilmLayer> gaps;
   std::vector<ThinFilmLayer> current;
   for (std::size_t i = 0; i < ordered.size(); ++i) {
      if (ordered[i].coherent) {
         current.push_back(ordered[i]);
      } else {
         blocks.push_back(current);
         current.clear();
         gaps.push_back(ordered[i]);
      }
   }
   blocks.push_back(current);

   int gapCount = static_cast<int>(gaps.size());

   if (gapCount == 0) {
      CoherentResponse cr = coherentResponse(ordered, nIncident, nExit, lambdaNm, q, pol);
      if (!cr.ok) { reason = cr.error; return false; }
      R = cr.R;
      T = cr.T;
      return true;
   }

   std::vector<BlockCoefficients> pc(blocks.size());
   for (int k = 0; k <= gapCount; ++k) {
      double nLeft = (k == 0) ? nIncident : gaps[static_cast<std::size_t>(k - 1)].n;
      double nRight = (k == gapCount) ? nExit : gaps[static_cast<std::size_t>(k)].n;
      if (!blockCoefficients(blocks[static_cast<std::size_t>(k)], nLeft, nRight,
                             lambdaNm, q, pol, pc[static_cast<std::size_t>(k)], reason)) {
         return false;
      }
   }

   // Fold the first block (the left prefix) with gap 0, then each next block.
   double Rl = pc[0].Rl;
   double Tl = pc[0].Tl;
   double Rr = pc[0].Rr;
   double Tr = pc[0].Tr;

   for (int k = 0; k < gapCount; ++k) {
      const BlockCoefficients& b = pc[static_cast<std::size_t>(k + 1)];
      double denominator = 1.0 - Rr * b.Rl;
      if (!finiteDouble(denominator) || denominator < 1.0e-300) {
         reason = "incoherent power combination reached a singular round-trip denominator";
         return false;
      }

      double newRl = Rl + Tl * Tr * b.Rl / denominator;
      double newTl = Tl * b.Tl / denominator;
      double newRr = b.Rr + b.Tr * b.Tl * Rr / denominator;
      double newTr = b.Tr * Tr / denominator;

      Rl = newRl;
      Tl = newTl;
      Rr = newRr;
      Tr = newTr;
   }

   if (!finiteDouble(Rl) || !finiteDouble(Tl)) {
      reason = "incoherent combination produced non-finite coefficients";
      return false;
   }
   R = Rl;
   T = Tl;
   return true;
}

}  // namespace

ThinFilm* ThinFilm::create(const std::vector<double>& wavelengthsNm,
                           const std::vector<double>& leftIndex,
                           const std::vector<double>& rightIndex,
                           const std::vector<ThinFilmLayer>& layers,
                           std::string& reason) {
   reason.clear();
   if (wavelengthsNm.empty() || wavelengthsNm.size() > kMaxWavelengths) {
      reason = "ThinFilm requires between 1 and 64 wavelength slots";
      return nullptr;
   }
   for (std::size_t i = 0; i < wavelengthsNm.size(); ++i) {
      if (!inRange(wavelengthsNm[i], kMinLambda, kMaxLambda)) {
         reason = "wavelength slot " + std::to_string(i) +
                  " is outside the finite [300,900] nm range";
         return nullptr;
      }
      if (i > 0 && !(wavelengthsNm[i] > wavelengthsNm[i - 1])) {
         reason = "wavelengths must be strictly increasing";
         return nullptr;
      }
   }
   if (leftIndex.size() != wavelengthsNm.size() ||
       rightIndex.size() != wavelengthsNm.size()) {
      reason = "left/right external index arrays must have one entry per wavelength slot";
      return nullptr;
   }
   for (std::size_t i = 0; i < wavelengthsNm.size(); ++i) {
      if (!inRange(leftIndex[i], kMinIndex, kMaxIndex)) {
         reason = "left external index at slot " + std::to_string(i) +
                  " must be a finite real number in [0.1,10]";
         return nullptr;
      }
      if (!inRange(rightIndex[i], kMinIndex, kMaxIndex)) {
         reason = "right external index at slot " + std::to_string(i) +
                  " must be a finite real number in [0.1,10]";
         return nullptr;
      }
   }
   if (layers.empty() || layers.size() > kMaxLayers) {
      reason = "ThinFilm requires between 1 and 64 layers";
      return nullptr;
   }
   for (std::size_t i = 0; i < layers.size(); ++i) {
      const ThinFilmLayer& l = layers[i];
      if (!inRange(l.n, kMinIndex, kMaxIndex)) {
         reason = "layer " + std::to_string(i) + " n must be finite in [0.1,10]";
         return nullptr;
      }
      if (!inRange(l.k, 0.0, kMaxIndex)) {
         reason = "layer " + std::to_string(i) + " k must be finite in [0,10]";
         return nullptr;
      }
      if (!inRange(l.thicknessNm, 0.0, kMaxThickness)) {
         reason = "layer " + std::to_string(i) +
                  " thickness must be finite in [0,1e6] nm";
         return nullptr;
      }
      if (!l.coherent && l.k != 0.0) {
         reason = "layer " + std::to_string(i) +
                  " is marked incoherent but has k != 0; incoherent layers are limited to k=0";
         return nullptr;
      }
   }

   ThinFilm* film = new ThinFilm();
   film->wavelengths_ = wavelengthsNm;       // copy input
   film->leftN_ = leftIndex;                // copy input
   film->rightN_ = rightIndex;              // copy input
   for (std::size_t i = 0; i < layers.size(); ++i) {
      if (layers[i].thicknessNm != 0.0) {    // zero-thickness layers are ignored
         film->layers_.push_back(layers[i]);  // copy layer descriptions
      }
   }
   return film;
}

double ThinFilm::wavelengthNm(std::size_t slot) const {
   return wavelengths_.at(slot);
}

bool ThinFilm::query(std::size_t slot, double cosIncidence, ThinFilmSide side,
                     ThinFilmQueryResult& out, std::string& reason) const {
   reason.clear();
   if (slot >= wavelengths_.size()) {
      reason = "wavelength slot " + std::to_string(slot) + " is out of range [0," +
               std::to_string(wavelengths_.size()) + ")";
      return false;
   }
   if (!finiteDouble(cosIncidence) || cosIncidence <= 0.0 || cosIncidence > 1.0) {
      reason = "incident cosine must be finite and strictly in (0,1]";
      return false;
   }
   if (side != ThinFilmSide::Left && side != ThinFilmSide::Right) {
      reason = "incident side must be ThinFilmSide::Left or ThinFilmSide::Right";
      return false;
   }

   const std::vector<ThinFilmLayer>* ordered = &layers_;
   std::vector<ThinFilmLayer> reversed;
   double nIncident;
   double nExit;
   if (side == ThinFilmSide::Left) {
      nIncident = leftN_[slot];
      nExit = rightN_[slot];
   } else {
      // Right incidence: reverse layer order and swap the two external media.
      reversed.assign(layers_.rbegin(), layers_.rend());
      ordered = &reversed;
      nIncident = rightN_[slot];
      nExit = leftN_[slot];
   }

   double lambda = wavelengths_[slot];
   double Rs = 0.0, Ts = 0.0, Rp = 0.0, Tp = 0.0;
   if (!evaluateHybrid(*ordered, nIncident, nExit, lambda, cosIncidence, 0,
                       Rs, Ts, reason)) {
      return false;
   }
   if (!evaluateHybrid(*ordered, nIncident, nExit, lambda, cosIncidence, 1,
                       Rp, Tp, reason)) {
      return false;
   }

   out.s.R = Rs;
   out.s.T = Ts;
   out.s.A = 1.0 - Rs - Ts;
   out.p.R = Rp;
   out.p.T = Tp;
   out.p.A = 1.0 - Rp - Tp;
   out.R = 0.5 * (Rs + Rp);
   out.T = 0.5 * (Ts + Tp);
   out.A = 0.5 * (out.s.A + out.p.A);
   return true;
}

bool ThinFilm::queryUnpolarizedAll(double cosIncidence, ThinFilmSide side,
                                   std::vector<double>& R, std::vector<double>& T,
                                   std::string& reason) const {
   R.assign(wavelengths_.size(), 0.0);
   T.assign(wavelengths_.size(), 0.0);
   for (std::size_t slot = 0; slot < wavelengths_.size(); ++slot) {
      ThinFilmQueryResult result;
      if (!query(slot, cosIncidence, side, result, reason)) {
         R.clear();
         T.clear();
         return false;
      }
      R[slot] = result.R;
      T[slot] = result.T;
   }
   return true;
}
