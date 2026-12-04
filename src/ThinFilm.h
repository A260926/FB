#ifndef THINFILM_H
#define THINFILM_H

#include <cstddef>
#include <string>
#include <vector>

/**
 * ThinFilm -- independent multilayer thin-film optics resource.
 *
 * The resource stores isotropic, non-magnetic plane-parallel layers ordered
 * from left to right.  Every wavelength slot carries its own vacuum wavelength
 * (nm), the real refractive indices of the two semi-infinite external media and
 * the complex index n + i*k of every layer.
 *
 * Phase convention (Byrnes, "Multilayer optical calculations",
 * https://arxiv.org/abs/1603.02720): time dependence exp(-i*omega*t); a wave
 * propagating in the forward direction accumulates the amplitude factor
 * exp(i*2*pi*n*cos(theta)*d/lambda).  The passive branch of every complex
 * normal wave vector is selected so forward waves attenuate.
 *
 * Coherent layers keep complex amplitudes and all multiple-round-trip
 * interference through a stable Airy recurrence (only the bounded one-way
 * factor exp(i*delta), |.| <= 1, is ever exponentiated).  Incoherent layers
 * (restricted to k == 0 and required to support a propagating mode at the
 * queried angle) merge every round trip in power and are never phase-locked to
 * the coherent stacks on either side.  Zero-thickness layers are discarded.
 *
 * T is the normal power flux ratio across the stack, never |t_amplitude|^2
 * by itself.
 */

enum class ThinFilmSide {
   Left = 0,   // incidence from the side the stored layer order starts at
   Right = 1   // incidence from the opposite side: order reversed, media swapped
};

struct ThinFilmLayer {
   double n;             // real part of the complex index n + i*k, [0.1, 10]
   double k;             // imaginary (extinction) part, [0, 10]
   double thicknessNm;   // physical thickness in nm, [0, 1e6]
   bool coherent;        // true: coherent amplitude layer; false: incoherent power slab (k must be 0)

   ThinFilmLayer(double n_ = 1.0, double k_ = 0.0, double thicknessNm_ = 0.0,
                 bool coherent_ = true)
      : n(n_), k(k_), thicknessNm(thicknessNm_), coherent(coherent_) {}
};

struct ThinFilmPolarResult {
   double R;   // power reflectance for this polarization, [0, 1] in normal conditions
   double T;   // normal power transmittance for this polarization, [0, 1]
   double A;   // absorptance = 1 - R - T (total stack absorption)
};

struct ThinFilmQueryResult {
   ThinFilmPolarResult s;   // s (TE) polarization
   ThinFilmPolarResult p;   // p (TM) polarization
   double R;                // unpolarized average (R_s + R_p) / 2
   double T;                // unpolarized average (T_s + T_p) / 2
   double A;                // unpolarized average absorptance
};

class ThinFilm {
public:
   /**
    * Validate all inputs and build a resource.  Input vectors and layer
    * descriptions are copied; later mutation of the caller's vectors does not
    * affect the resource.  Returns nullptr and fills reason on any invalid
    * input (the caller must not use a null resource).
    */
   static ThinFilm* create(const std::vector<double>& wavelengthsNm,
                           const std::vector<double>& leftIndex,
                           const std::vector<double>& rightIndex,
                           const std::vector<ThinFilmLayer>& layers,
                           std::string& reason);

   std::size_t wavelengthCount() const { return wavelengths_.size(); }
   double wavelengthNm(std::size_t slot) const;
   const std::vector<double>& wavelengthsNm() const { return wavelengths_; }

   /** Number of layers actually participating after zero-thickness removal. */
   std::size_t layerCount() const { return layers_.size(); }

   /**
    * Query one wavelength slot.
    *  - slot: index in [0, wavelengthCount())
    *  - cosIncidence: cosine of the incidence angle in the incident external
    *    medium, strictly in (0, 1]
    *  - side: Left uses the stored order; Right reverses the layer order and
    *    swaps the two external media
    *
    * On illegal arguments or an incoherent layer without a propagating mode
    * at this angle, returns false with a non-empty reason and leaves out
    * untouched (no fabricated zero light).
    */
   bool query(std::size_t slot, double cosIncidence, ThinFilmSide side,
              ThinFilmQueryResult& out, std::string& reason) const;

   /**
    * Query the unpolarized R/T for every wavelength slot at one angle/side.
    * Used by the spectral preview tracer so a geometric branch is evaluated
    * once while every slot gets its own coefficient.  R/T vectors are resized
    * to wavelengthCount(); returns false + reason on the first bad slot.
    */
   bool queryUnpolarizedAll(double cosIncidence, ThinFilmSide side,
                            std::vector<double>& R, std::vector<double>& T,
                            std::string& reason) const;

private:
   ThinFilm() {}

   std::vector<double> wavelengths_;
   std::vector<double> leftN_;
   std::vector<double> rightN_;
   std::vector<ThinFilmLayer> layers_;  // copies, zero-thickness layers removed
};

#endif
