#ifndef __THIN_FILM_H__
#define __THIN_FILM_H__

#include <string>
#include <vector>

/**
 * Optical resource describing a stack of planar, isotropic, non-magnetic
 * layers arranged from left to right, sandwiched between two semi-infinite
 * ambient media.
 *
 * Units: wavelengths and thicknesses are nanometres.  The time convention is
 * exp(-i*omega*t), so a wave travelling in the positive direction carries the
 * amplitude factor exp(i*2*pi*n*cos(theta)*d/lambda) and a passive medium has
 * a non-negative extinction coefficient (n + i*k, k >= 0).
 *
 * The phase/R/T conventions follow Steven J. Byrnes, "Multilayer optical
 * calculations", https://arxiv.org/abs/1603.02720.
 */

/** Which side of the stack the incident light comes from. */
enum ThinFilmSide {
   THINFILM_FROM_LEFT = -1,
   THINFILM_FROM_RIGHT = 1
};

/** One finite planar layer.  Every spectral vector has one entry per vacuum
 *  wavelength slot owned by the ThinFilm. */
struct ThinFilmLayer {
   std::vector<double> n;          ///< real part of the refractive index
   std::vector<double> k;          ///< extinction coefficient (imag(n) = k)
   double thickness;               ///< physical thickness in nm, [0, 1e6]
   bool coherent;                  ///< keep phase (true) or randomize it (false)

   ThinFilmLayer() : thickness(0.0), coherent(true) {}
};

/** Polarization-resolved response of a full stack.  All values are power
 *  fractions of the incident normal irradiance; R + T + A = 1. */
struct FilmResponse {
   double Rs, Ts, As;              ///< s (TE, perpendicular) polarization
   double Rp, Tp, Ap;              ///< p (TM, parallel) polarization
   double R, T, A;                 ///< unpolarized averages

   FilmResponse() : Rs(0), Ts(0), As(0), Rp(0), Tp(0), Ap(0),
    R(0), T(0), A(0) {}
};

class ThinFilm {
public:
   /**
    * Copies all input.  Throws std::invalid_argument (with a reason) when:
    *  - wavelengths are not 1..64 strictly increasing finite values in
    *    [300, 900] nm,
    *  - there are more than 64 layers, a layer spectral vector has the wrong
    *    length, n is outside [0.1, 10], k outside [0, 10], thickness outside
    *    [0, 1e6] nm, or any value is non-finite,
    *  - an incoherent layer has k != 0 at any wavelength,
    *  - either ambient index vector has the wrong length, non-finite values
    *    or values outside [0.1, 10].
    */
   ThinFilm(const std::vector<double>& wavelengths,
    const std::vector<ThinFilmLayer>& layers,
    const std::vector<double>& leftAmbientIndex,
    const std::vector<double>& rightAmbientIndex);

   int wavelengthCount() const { return static_cast<int>(wavelengths_.size()); }
   int layerCount() const { return static_cast<int>(layers_.size()); }

   /// Vacuum wavelength of slot @p slot in nm.  Throws on an invalid slot.
   double wavelength(int slot) const;

   /**
    * Computes R/T/A for one wavelength slot, incident cosine cos(theta) in
    * the incident ambient (strictly (0, 1]) and incident side.  Right-side
    * incidence reverses the layer order and swaps the two ambients.
    * Throws std::invalid_argument with a reason on an invalid slot/cosine/
    * side, or when an incoherent layer has no propagating mode (total
    * internal reflection / evanescence).
    */
   FilmResponse query(int slot, double cosTheta, ThinFilmSide side) const;

   /// Non-throwing variant: returns false and fills @p reason instead.
   bool tryQuery(int slot, double cosTheta, ThinFilmSide side,
    FilmResponse& response, std::string& reason) const noexcept;

private:
   std::vector<double> wavelengths_;
   std::vector<ThinFilmLayer> layers_;
   std::vector<double> leftAmbient_;
   std::vector<double> rightAmbient_;

   bool validateQuery(int slot, double cosTheta, ThinFilmSide side,
    std::string& reason) const noexcept;
};

#endif
