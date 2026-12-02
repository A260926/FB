#ifndef __FILM_TRACER_H__
#define __FILM_TRACER_H__

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ThinFilm.h"
#include "Vector.h"

class RayTracer;
class Object;
class Triangle;

/**
 * Material-preview tracer for multilayer thin films.
 *
 * It reuses the production Triangle/Sphere intersection code and the already
 * built BSP of a RayTracer (no point lights, ambient terms or environment
 * terms are evaluated).  A single trace carries the whole wavelength grid:
 * each geometric branch queries the BSP exactly once and every wavelength is
 * scaled by its own unpolarized R or T.
 *
 * Scalar approximation (stated explicitly): at every film event the incident
 * light is treated as unpolarized, so the s and p responses are averaged into
 * scalar R and T power coefficients before the reflected and transmitted
 * branches are continued.  Polarization is therefore not propagated between
 * film events; different films only add radiance and never share propagation
 * phase.
 */
class FilmTracer {
public:
   /** Binds to a tracer whose scene has been read and whose BSP is built.
    *  @p wavelengthCount fixes the shared spectral grid (1..64). */
   FilmTracer(RayTracer& tracer, int wavelengthCount);

   /** Binds a production triangle to an independent film resource.  The
    *  triangle winding normal faces the left side of the resource.  The
    *  resource is held by shared ownership, so the caller may release its
    *  copy.  Throws if the object is not a Triangle or the wavelength count
    *  does not match the tracer grid. */
   void bindFilm(const Object* triangle,
    std::shared_ptr<const ThinFilm> film);

   /** Binds an object (typically a sphere) as an emissive terminal with the
    *  given spectral radiance (finite, non-negative, one value per grid
    *  slot).  An unbound terminal is black. */
   void bindTerminal(const Object* object,
    const std::vector<double>& spectrum);

   int wavelengthCount() const { return wavelengthCount_; }

   /** Result of one spectral trace.  When complete is false the trace ran
    *  out of a budget; rgb and spectrum are intentionally left empty rather
    *  than returning a plausible but incomplete image. */
   struct TraceResult {
      bool complete;
      unsigned long long bspQueries;
      unsigned long long filmEvents;
      std::vector<double> spectrum; ///< accumulated radiance per wavelength
      double rgb[3];
      std::string reason;

      TraceResult() : complete(false), bspQueries(0), filmEvents(0),
       rgb{0.0, 0.0, 0.0} {}
   };

   /**
    * Traces one ray through the film/terminal scene.
    *
    * @param origin, direction  geometric ray (direction is normalized)
    * @param backgroundSpectrum radiance returned when no object is hit
    * @param rgbWeights         three non-negative discrete response weight
    *                           vectors (R, G, B), one weight per grid slot
    * @param maxFilmEvents      maximum number of film events; 0 still allows
    *                           direct terminals/background but no crossing
    * @param maxBspQueries      maximum number of production BSP queries
    *
    * Throws std::invalid_argument on malformed spectra/weights.  Returns an
    * incomplete result (with a reason) when a budget is exhausted.
    */
   TraceResult trace(const Vector& origin, const Vector& direction,
    const std::vector<double>& backgroundSpectrum,
    const std::vector<std::vector<double> >& rgbWeights,
    unsigned long long maxFilmEvents,
    unsigned long long maxBspQueries) const;

private:
   RayTracer& tracer_;
   int wavelengthCount_;
   std::map<const Object*, std::shared_ptr<const ThinFilm> > films_;
   std::map<const Object*, std::vector<double> > terminals_;

   void checkSpectrum(const std::vector<double>& spectrum,
    const char* what) const;
};

#endif
