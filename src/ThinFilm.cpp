#include "ThinFilm.h"

#include <cmath>
#include <complex>
#include <sstream>

namespace {

using cx = std::complex<double>;

constexpr double PI = 3.14159265358979323846;
constexpr double EPS_DENOM = 1.0e-300;

bool finiteDouble(double v) {
   return std::isfinite(v);
}

/** Power-level description of a mutually-incoherent stack module.
 *  R,T  : incidence from the entry side (left-going reflected power)
 *  Rp,Tp: incidence from the exit side, propagating backwards. */
struct PowerModule {
   double R, T, Rp, Tp;
};

/**
 * Optical calculation for one wavelength and one polarization.
 * The tangential optical wavevector kt = n_ambient * sin(theta) is conserved
 * across every planar interface, so for a medium with (complex) index m:
 *   s polarization: q = sqrt(m^2 - kt^2) = m cos(theta)
 *   p polarization: q = sqrt(m^2 - kt^2) / m^2 = cos(theta) / m
 * The square root takes the passive branch: Re(q) > 0, otherwise Im(q) >= 0.
 */
struct PolarizationCalc {
   bool pPol;
   double kt2;

   PolarizationCalc(bool p, double ktSquared) : pPol(p), kt2(ktSquared) {}

   cx q(cx index) const {
      cx qs = std::sqrt(index * index - cx(kt2, 0.0));
      if (qs.real() < 0.0 || (qs.real() == 0.0 && qs.imag() < 0.0)) {
         qs = -qs;
      }
      return pPol ? qs / (index * index) : qs;
   }
};

/** Fresnel power coefficients for one interface qLeft | qRight.
 *  T is normal power flux, Re(qR/qL) |t|^2, not |t|^2. */
void interfacePower(const cx& qLeft, const cx& qRight, double& R, double& T) {
   cx r = (qLeft - qRight) / (qLeft + qRight);
   cx t = (2.0 * qLeft) / (qLeft + qRight);
   R = std::norm(r);
   T = std::max(0.0, std::real(qRight / qLeft)) * std::norm(t);
}

/** Amplitude reflection/transmission of a fully coherent stack, computed by
 *  the generalized Airy recursion (equivalent to the Byrnes transfer matrix
 *  but numerically stable).
 *
 *  Backward recursion for the effective reflection at interface j:
 *    r_j = (r_{j,j+1} + r_{j+1} e^{2 i d_{j+1}}) /
 *          (1 + r_{j,j+1} r_{j+1} e^{2 i d_{j+1}})
 *  followed by a forward recursion for the transmitted amplitude.  The only
 *  exponential ever evaluated is e^{2 i delta}, whose magnitude is
 *  e^{-2 Im(delta)} <= 1 on the passive branch (Im(delta) >= 0), so a 1e6 nm
 *  absorbing or evanescent layer cannot overflow or produce NaN: the field
 *  simply decays.
 *
 *  @param qMedia q of every medium: entry medium, each layer, exit medium.
 *  @param delta  phase thickness of each internal layer (size qMedia-2). */
void coherentAmplitudes(const std::vector<cx>& qMedia,
 const std::vector<cx>& delta, cx& rOut, cx& tOut) {
   const int interfaceCount = static_cast<int>(qMedia.size()) - 1;

   // Backward sweep: effective reflection r_j at every interface.
   std::vector<cx> rEff(interfaceCount + 1, cx(0.0, 0.0));
   for (int j = interfaceCount - 1; j >= 0; --j) {
      cx rij = (qMedia[j] - qMedia[j + 1]) / (qMedia[j] + qMedia[j + 1]);
      cx phase = (j + 1 < interfaceCount) ?
       std::exp(2.0 * cx(0.0, 1.0) * delta[j]) : cx(1.0, 0.0);
      cx loaded = rEff[j + 1] * phase;
      rEff[j] = (rij + loaded) / (1.0 + rij * loaded);
   }
   rOut = rEff[0];

   // Forward sweep: right-going amplitude at each interface, unit incidence.
   // Crossing interface j contributes t_{j,j+1}/(1 + r_{j,j+1} r~_{j+1}
   // e^{2 i delta}) and each internal layer adds one single-pass factor
   // e^{i delta}.
   cx amplitude(1.0, 0.0);
   for (int j = 0; j < interfaceCount; ++j) {
      cx rij = (qMedia[j] - qMedia[j + 1]) / (qMedia[j] + qMedia[j + 1]);
      cx tij = (2.0 * qMedia[j]) / (qMedia[j] + qMedia[j + 1]);
      cx phase = (j + 1 < interfaceCount) ?
       std::exp(2.0 * cx(0.0, 1.0) * delta[j]) : cx(1.0, 0.0);
      amplitude *= tij / (1.0 + rij * rEff[j + 1] * phase);
      if (j + 1 < interfaceCount) {
         amplitude *= std::exp(cx(0.0, 1.0) * delta[j]);
      }
   }
   tOut = amplitude;
}

/** Coherent block module between (possibly absorbing) bounding media,
 *  evaluated in both propagation directions. */
PowerModule coherentBlock(const std::vector<ThinFilmLayer>& ordered,
 const std::vector<int>& active, int first, int last,
 const std::vector<cx>& qMedium, int slot, double k0,
 const PolarizationCalc& pol) {
   const int layerCount = last - first + 1;

   auto build = [&](int start, int direction, const cx& qEntry,
    const cx& qExit) {
      std::vector<cx> qMedia;
      std::vector<cx> delta;
      qMedia.reserve(layerCount + 2);
      delta.reserve(layerCount);
      qMedia.push_back(qEntry);
      for (int step = 0; step < layerCount; ++step) {
         int idx = start + direction * step;
         const ThinFilmLayer& layer = ordered[active[idx]];
         cx index(layer.n[slot], layer.k[slot]);
         cx qHere = pol.q(index);
         // delta = k0 d n cos(theta); n cos(theta) is the s-polarized q.
         cx nCosTheta = pol.pPol ? qHere * index * index : qHere;
         delta.push_back(cx(k0 * layer.thickness, 0.0) * nCosTheta);
         qMedia.push_back(qHere);
      }
      qMedia.push_back(qExit);

      cx r, t;
      coherentAmplitudes(qMedia, delta, r, t);
      double R = std::norm(r);
      double T = std::max(0.0, std::real(qExit / qEntry)) * std::norm(t);
      return PowerModule{R, T, 0.0, 0.0};
   };

   // Forward: entry medium sits before active[first], exit after active[last].
   PowerModule forward = build(first, 1, qMedium[first], qMedium[last + 2]);
   // Reverse: reversed layer order and swapped bounding media.
   PowerModule backward = build(last, -1, qMedium[last + 2], qMedium[first]);
   return PowerModule{forward.R, forward.T, backward.R, backward.T};
}

/** Fresnel power coefficients for one interface qLeft | qRight, returned as
 *  a two-direction power module.  T is normal power flux, not |t|^2. */
PowerModule interfaceModule(const cx& qLeft, const cx& qRight) {
   double R12, T12, R21, T21;
   interfacePower(qLeft, qRight, R12, T12);
   interfacePower(qRight, qLeft, R21, T21);
   return PowerModule{R12, T12, R21, T21};
}

/** Combine adjacent modules whose junction is phase-incoherent (Byrnes
 *  eq. 9.5).  A is on the entry side, B on the exit side, sharing one
 *  propagating medium.  Primes denote reverse-incidence coefficients. */
PowerModule addModules(const PowerModule& A, const PowerModule& B) {
   double denom = 1.0 - A.Rp * B.R;
   if (!(denom > EPS_DENOM)) {
      return PowerModule{A.R, 0.0, B.Rp, 0.0};
   }
   double R = A.R + A.T * A.Tp * B.R / denom;
   double T = A.T * B.T / denom;
   double Rp = B.Rp + B.Tp * B.T * A.Rp / denom;
   double Tp = A.Tp * B.Tp / denom;
   return PowerModule{R, T, Rp, Tp};
}

} // namespace

ThinFilm::ThinFilm(const std::vector<double>& wavelengths,
 const std::vector<ThinFilmLayer>& layers,
 const std::vector<double>& leftAmbientIndex,
 const std::vector<double>& rightAmbientIndex) {
   auto fail = [](const std::string& why) {
      throw std::invalid_argument(why);
   };

   if (wavelengths.empty() || wavelengths.size() > 64) {
      fail("ThinFilm: wavelength count must be between 1 and 64");
   }
   for (size_t i = 0; i < wavelengths.size(); ++i) {
      if (!finiteDouble(wavelengths[i])) {
         fail("ThinFilm: wavelength is not finite");
      }
      if (wavelengths[i] < 300.0 || wavelengths[i] > 900.0) {
         fail("ThinFilm: wavelength out of [300, 900] nm");
      }
      if (i > 0 && wavelengths[i] <= wavelengths[i - 1]) {
         fail("ThinFilm: wavelengths must be strictly increasing");
      }
   }

   if (layers.size() > 64) {
      fail("ThinFilm: at most 64 layers are supported");
   }
   const size_t n = wavelengths.size();
   for (size_t j = 0; j < layers.size(); ++j) {
      const ThinFilmLayer& layer = layers[j];
      if (layer.n.size() != n || layer.k.size() != n) {
         fail("ThinFilm: layer spectral vectors must match wavelength count");
      }
      if (!finiteDouble(layer.thickness) || layer.thickness < 0.0 ||
       layer.thickness > 1.0e6) {
         fail("ThinFilm: layer thickness out of [0, 1e6] nm");
      }
      for (size_t i = 0; i < n; ++i) {
         if (!finiteDouble(layer.n[i]) || !finiteDouble(layer.k[i])) {
            fail("ThinFilm: layer index is not finite");
         }
         if (layer.n[i] < 0.1 || layer.n[i] > 10.0) {
            fail("ThinFilm: layer n out of [0.1, 10]");
         }
         if (layer.k[i] < 0.0 || layer.k[i] > 10.0) {
            fail("ThinFilm: layer k out of [0, 10]");
         }
         if (!layer.coherent && layer.k[i] != 0.0) {
            fail("ThinFilm: incoherent layers must have k = 0 at every "
             "wavelength");
         }
      }
   }

   auto checkAmbient = [&](const std::vector<double>& ambient,
    const char* name) {
      if (ambient.size() != n) {
         fail(std::string("ThinFilm: ") + name +
          " ambient index vector must match wavelength count");
      }
      for (double v : ambient) {
         if (!finiteDouble(v) || v < 0.1 || v > 10.0) {
            fail(std::string("ThinFilm: ") + name +
             " ambient index out of [0.1, 10] or not finite");
         }
      }
   };
   checkAmbient(leftAmbientIndex, "left");
   checkAmbient(rightAmbientIndex, "right");

   wavelengths_ = wavelengths;
   layers_ = layers;
   leftAmbient_ = leftAmbientIndex;
   rightAmbient_ = rightAmbientIndex;
}

double ThinFilm::wavelength(int slot) const {
   if (slot < 0 || slot >= wavelengthCount()) {
      throw std::invalid_argument("ThinFilm::wavelength: slot out of range");
   }
   return wavelengths_[slot];
}

bool ThinFilm::validateQuery(int slot, double cosTheta, ThinFilmSide side,
 std::string& reason) const noexcept {
   if (slot < 0 || slot >= wavelengthCount()) {
      reason = "ThinFilm query: wavelength slot out of range";
      return false;
   }
   if (!finiteDouble(cosTheta) || cosTheta <= 0.0 || cosTheta > 1.0) {
      reason = "ThinFilm query: incident cosine must be finite and in (0, 1]";
      return false;
   }
   if (side != THINFILM_FROM_LEFT && side != THINFILM_FROM_RIGHT) {
      reason = "ThinFilm query: invalid incident side";
      return false;
   }
   return true;
}

bool ThinFilm::tryQuery(int slot, double cosTheta, ThinFilmSide side,
 FilmResponse& response, std::string& reason) const noexcept {
   if (!validateQuery(slot, cosTheta, side, reason)) {
      return false;
   }

   // Layers in propagation order, plus the ambient on the entry side.
   std::vector<ThinFilmLayer> ordered;
   double nEntryAmbient, nExitAmbient;
   if (side == THINFILM_FROM_LEFT) {
      ordered = layers_;
      nEntryAmbient = leftAmbient_[slot];
      nExitAmbient = rightAmbient_[slot];
   } else {
      // Right-side incidence: reverse layer order and swap ambients.
      ordered.reserve(layers_.size());
      for (auto it = layers_.rbegin(); it != layers_.rend(); ++it) {
         ordered.push_back(*it);
      }
      nEntryAmbient = rightAmbient_[slot];
      nExitAmbient = leftAmbient_[slot];
   }

   // Zero-thickness layers are ignored: no phase, no phase randomization.
   std::vector<int> active;
   active.reserve(ordered.size());
   for (int i = 0; i < static_cast<int>(ordered.size()); ++i) {
      if (ordered[i].thickness > 0.0) active.push_back(i);
   }
   const int activeCount = static_cast<int>(active.size());

   const double lambda = wavelengths_[slot];
   const double k0 = 2.0 * PI / lambda;
   const double sinTheta = std::sqrt(std::max(0.0,
    1.0 - cosTheta * cosTheta));
   const double kt = nEntryAmbient * sinTheta;
   const double ktSquared = kt * kt;

   double polR[2], polT[2];
   for (int polIndex = 0; polIndex < 2; ++polIndex) {
      PolarizationCalc pol(polIndex == 1, ktSquared);

      // Medium list: entry ambient, each active layer (complex), exit ambient.
      std::vector<cx> qMedium(activeCount + 2);
      qMedium[0] = pol.q(cx(nEntryAmbient, 0.0));
      for (int i = 0; i < activeCount; ++i) {
         const ThinFilmLayer& layer = ordered[active[i]];
         qMedium[i + 1] = pol.q(cx(layer.n[slot], layer.k[slot]));
      }
      qMedium[activeCount + 1] = pol.q(cx(nExitAmbient, 0.0));

      // Every incoherent slab must contain a propagating mode at this angle.
      for (int i = 0; i < activeCount; ++i) {
         if (!ordered[active[i]].coherent) {
            if (qMedium[i + 1].imag() != 0.0 ||
             qMedium[i + 1].real() <= 0.0) {
               reason = "ThinFilm query: incoherent layer has no propagating "
                "mode (evanescent / total internal reflection)";
               return false;
            }
         }
      }

      if (activeCount == 0) {
         // All layers are zero thickness: a single ambient|ambient interface.
         double directR, directT;
         interfacePower(qMedium[0], qMedium[1], directR, directT);
         polR[polIndex] = directR;
         polT[polIndex] = directT;
         continue;
      }

      // Coherent domains and incoherent phase-resetting junctions.
      //
      // A maximal coherent layer run [a..b] is one phase-locked module that
      // owns every interface a..b (multiple reflections keep their phase up
      // to the face of the neighbouring incoherent layer).  An incoherent
      // layer itself carries no phase: the modules meeting in it share its
      // (propagating) medium and are combined with intensity adding.  Its
      // two boundary interfaces are emitted as bare interface modules only
      // when they are not already owned by an adjacent coherent block, so
      // every physical interface is included exactly once.  Reflected light
      // is retained throughout the power-level round-trip sums.
      PowerModule accumulated{0.0, 1.0, 0.0, 1.0}; // identity module
      int cursor = 0;
      while (cursor < activeCount) {
         PowerModule module;
         if (ordered[active[cursor]].coherent) {
            // Maximal phase-locked coherent run.
            int last = cursor;
            while (last + 1 < activeCount &&
             ordered[active[last + 1]].coherent) {
               ++last;
            }
            module = coherentBlock(ordered, active, cursor, last, qMedium,
             slot, k0, pol);
            cursor = last + 1;
         } else {
            // Incoherent layer.  Its left interface belongs to the preceding
            // coherent block when one exists; otherwise emit it directly.
            if (cursor == 0 || !ordered[active[cursor - 1]].coherent) {
               module = interfaceModule(qMedium[cursor],
                qMedium[cursor + 1]);
            } else {
               ++cursor;
               continue;
            }
            ++cursor;
         }
         accumulated = addModules(accumulated, module);
      }
      // A trailing incoherent layer still owes its right-hand interface.
      if (activeCount > 0 &&
       !ordered[active[activeCount - 1]].coherent) {
         accumulated = addModules(accumulated,
          interfaceModule(qMedium[activeCount], qMedium[activeCount + 1]));
      }

      polR[polIndex] = accumulated.R;
      polT[polIndex] = accumulated.T;
   }

   response.Rs = polR[0];
   response.Ts = polT[0];
   response.As = 1.0 - response.Rs - response.Ts;
   response.Rp = polR[1];
   response.Tp = polT[1];
   response.Ap = 1.0 - response.Rp - response.Tp;
   response.R = 0.5 * (response.Rs + response.Rp);
   response.T = 0.5 * (response.Ts + response.Tp);
   response.A = 0.5 * (response.As + response.Ap);

   // Hygiene only: round off residual floating-point noise at the 1e-12
   // level.  Genuine physics errors are never clamped into [0, 1].
   double* values[9] = {&response.Rs, &response.Ts, &response.As,
    &response.Rp, &response.Tp, &response.Ap,
    &response.R, &response.T, &response.A};
   for (double* value : values) {
      if (*value < 0.0 && *value > -1.0e-12) {
         *value = 0.0;
      } else if (*value > 1.0 && *value < 1.0 + 1.0e-12) {
         *value = 1.0;
      }
   }
   return true;
}

FilmResponse ThinFilm::query(int slot, double cosTheta,
 ThinFilmSide side) const {
   FilmResponse response;
   std::string reason;
   if (!tryQuery(slot, cosTheta, side, response, reason)) {
      throw std::invalid_argument(reason);
   }
   return response;
}
