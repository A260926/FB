#ifndef FILM_TRACER_H
#define FILM_TRACER_H

#include <array>
#include <cstddef>
#include <map>
#include <string>
#include <vector>

#include "ThinFilm.h"
#include "Vector.h"

class RayTracer;
class Object;
class Triangle;
class Ray;
class Image;

/** Counters and completion state for one FilmTracer::traceRay call. */
struct FilmTraceStats {
   unsigned long long bspQueries;  // real calls into the bound RayTracer BSP
   unsigned long long filmEvents;  // film sheet events actually processed
   bool complete;                 // false when a budget/query failure stopped the trace
   std::string error;

   FilmTraceStats() : bspQueries(0), filmEvents(0), complete(false) {}
};

/** Full result of one spectral preview ray. */
struct FilmTraceOutput {
   bool complete;                         // only valid when true
   std::string error;                     // reason when !complete
   std::vector<double> spectrum;          // one linear radiance value per wavelength slot
   std::array<double, 3> rgb;             // dot(spectrum, caller response weights)
   unsigned long long bspQueries;
   unsigned long long filmEvents;

   FilmTraceOutput() : complete(false), rgb{{0.0, 0.0, 0.0}},
                       bspQueries(0), filmEvents(0) {}
};

/**
 * FilmTracer -- material-preview path for ThinFilm sheets on top of the
 * existing production geometry (Triangle / Sphere / BSP intersection).
 *
 * The tracer binds to one already-read RayTracer whose BSP has been built and
 * to Object* bindings:
 *   - a Triangle bound to a ThinFilm is a zero-thickness film sheet whose
 *     winding normal points toward the resource's LEFT side;
 *   - any other bound Object is an emissive endpoint with a per-slot radiance
 *     spectrum; an unbound Object is black;
 *   - a miss returns the caller-supplied background spectrum.
 *
 * One trace carries the whole spectrum: each geometric branch performs exactly
 * one original BSP query and every wavelength slot then multiplies its own R/T
 * coefficient.  At a film the path splits into a reflected and a transmitted
 * branch merged as R*L_ref + T*L_trans; absorption is simply absent (no energy
 * renormalization).  Different film events only add radiance; propagation
 * phase is never shared between separate sheets.  At every film event the
 * unpolarized s/p average is used as a scalar (the scalar approximation called
 * out in the task).  RGB is formed only after the whole spectral tree has been
 * evaluated, using the three non-negative discrete response-weight groups.
 *
 * The tracer does not own the RayTracer, the ThinFilm resources or the bound
 * objects; their lifetimes must cover the tracer's use.  All spectra and
 * weights are copied into the tracer, and per-trace state is local, so two
 * FilmTracers interleaved on the same scene never share counters or results.
 */
class FilmTracer {
public:
   /**
    * @param scene       RayTracer with readScene()/BSP already built.
    * @param wavelengthsNm wavelength grid carried by this trace (copied);
    *                     every bound ThinFilm must use the identical grid.
    */
   FilmTracer(const RayTracer& scene, const std::vector<double>& wavelengthsNm);

   /** Bind a production Triangle to a ThinFilm resource (grid must match). */
   bool bindFilm(const Triangle* triangle, ThinFilm* film, std::string& reason);

   /** Bind any production Object as an emissive endpoint with a radiance spectrum. */
   bool bindEmitter(const Object* object, const std::vector<double>& radianceNm,
                    std::string& reason);

   /** Set the spectrum returned by rays that hit nothing (copied). */
   bool setBackground(const std::vector<double>& radianceNm, std::string& reason);

   /** Set the three non-negative discrete RGB response weight groups (copied). */
   bool setResponseWeights(const std::vector<double>& weightR,
                           const std::vector<double>& weightG,
                           const std::vector<double>& weightB,
                           std::string& reason);

   void setMaxFilmEvents(unsigned long long count) { maxFilmEvents_ = count; }
   void setMaxBspQueries(unsigned long long count) { maxBspQueries_ = count; }
   unsigned long long maxFilmEvents() const { return maxFilmEvents_; }
   unsigned long long maxBspQueries() const { return maxBspQueries_; }

   std::size_t wavelengthCount() const { return wavelengths_.size(); }

   /** Trace one camera/query ray; fills out.  Returns out.complete. */
   bool traceRay(const Vector& origin, const Vector& direction,
                 FilmTraceOutput& out) const;

   /**
    * Render into an existing Image (its width/height define the pixels) using
    * the bound scene camera and the pinhole mapping described in README.md.
    * Every pixel gets its own fresh budget/counters context.  On budget
    * exhaustion or an optics failure rendering stops and returns false.
    */
   bool renderToImage(Image& image, std::string& reason,
                      FilmTraceStats* aggregate = nullptr) const;

   /** Pinhole ray through the centre of pixel (x,y) for the given image size. */
   void cameraRay(int x, int y, int imageWidth, int imageHeight,
                  Vector& origin, Vector& direction) const;

private:
   struct Context {
      unsigned long long bspQueries;
      unsigned long long filmEvents;
      unsigned long long maxBspQueries;
      unsigned long long maxFilmEvents;
      bool complete;
      std::string error;

      Context(unsigned long long maxBsp, unsigned long long maxFilm)
         : bspQueries(0), filmEvents(0), maxBspQueries(maxBsp),
           maxFilmEvents(maxFilm), complete(true) {}
   };

   bool branch(const Ray& ray, std::vector<double>& radiance, Context& ctx) const;
   static bool validSpectrum(const std::vector<double>& v, std::size_t n);

   const RayTracer& scene_;
   std::vector<double> wavelengths_;
   std::map<const Object*, ThinFilm*> films_;
   std::map<const Object*, std::vector<double> > emitters_;
   std::vector<double> background_;
   std::vector<double> weightR_;
   std::vector<double> weightG_;
   std::vector<double> weightB_;
   bool weightsSet_;
   unsigned long long maxFilmEvents_;
   unsigned long long maxBspQueries_;
};

#endif
