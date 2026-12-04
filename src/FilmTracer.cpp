#include "FilmTracer.h"

#include <algorithm>
#include <cmath>

#include "RayTracer.h"
#include "BSP.h"
#include "Ray.h"
#include "Intersection.h"
#include "Triangle.h"
#include "Image.h"
#include "Color.h"
#include "Object.h"

FilmTracer::FilmTracer(const RayTracer& scene,
                       const std::vector<double>& wavelengthsNm)
   : scene_(scene), wavelengths_(wavelengthsNm), weightsSet_(false),
     maxFilmEvents_(256), maxBspQueries_(1000000) {
   background_.assign(wavelengths_.size(), 0.0);
}

bool FilmTracer::validSpectrum(const std::vector<double>& v, std::size_t n) {
   if (v.size() != n) return false;
   for (std::size_t i = 0; i < n; ++i) {
      if (!std::isfinite(v[i]) || v[i] < 0.0) return false;
   }
   return true;
}

bool FilmTracer::bindFilm(const Triangle* triangle, ThinFilm* film,
                          std::string& reason) {
   reason.clear();
   if (triangle == nullptr) {
      reason = "cannot bind a film to a null Triangle";
      return false;
   }
   if (film == nullptr) {
      reason = "cannot bind a null ThinFilm resource";
      return false;
   }
   if (film->wavelengthCount() != wavelengths_.size()) {
      reason = "bound ThinFilm wavelength slot count does not match the tracer spectrum";
      return false;
   }
   for (std::size_t i = 0; i < wavelengths_.size(); ++i) {
      if (film->wavelengthNm(i) != wavelengths_[i]) {
         reason = "bound ThinFilm wavelength grid does not match the tracer wavelength grid";
         return false;
      }
   }
   const Object* key = static_cast<const Object*>(triangle);
   bool inScene = false;
   for (std::size_t i = 0; i < scene_.objects.size(); ++i) {
      if (static_cast<const Object*>(scene_.objects[i]) == key) {
         inScene = true;
         break;
      }
   }
   if (!inScene) {
      reason = "film Triangle is not part of the bound RayTracer object set";
      return false;
   }
   films_[key] = film;  // copied binding entry; resource itself remains caller-owned
   return true;
}

bool FilmTracer::bindEmitter(const Object* object,
                             const std::vector<double>& radianceNm,
                             std::string& reason) {
   reason.clear();
   if (object == nullptr) {
      reason = "cannot bind an emitter to a null Object";
      return false;
   }
   if (!validSpectrum(radianceNm, wavelengths_.size())) {
      reason = "emitter radiance must be a finite non-negative spectrum with one value per wavelength slot";
      return false;
   }
   bool inScene = false;
   for (std::size_t i = 0; i < scene_.objects.size(); ++i) {
      if (static_cast<const Object*>(scene_.objects[i]) == object) {
         inScene = true;
         break;
      }
   }
   if (!inScene) {
      reason = "emitter Object is not part of the bound RayTracer object set";
      return false;
   }
   emitters_[object] = radianceNm;  // copies the spectrum
   return true;
}

bool FilmTracer::setBackground(const std::vector<double>& radianceNm,
                              std::string& reason) {
   reason.clear();
   if (!validSpectrum(radianceNm, wavelengths_.size())) {
      reason = "background spectrum must be finite, non-negative and match the wavelength grid";
      return false;
   }
   background_ = radianceNm;  // copy
   return true;
}

bool FilmTracer::setResponseWeights(const std::vector<double>& weightR,
                                    const std::vector<double>& weightG,
                                    const std::vector<double>& weightB,
                                    std::string& reason) {
   reason.clear();
   if (!validSpectrum(weightR, wavelengths_.size()) ||
       !validSpectrum(weightG, wavelengths_.size()) ||
       !validSpectrum(weightB, wavelengths_.size())) {
      reason = "response weights must be three finite non-negative groups with one weight per wavelength slot";
      return false;
   }
   weightR_ = weightR;  // copies
   weightG_ = weightG;
   weightB_ = weightB;
   weightsSet_ = true;
   return true;
}

void FilmTracer::cameraRay(int x, int y, int imageWidth, int imageHeight,
                           Vector& origin, Vector& direction) const {
   const Camera& cam = scene_.camera;
   Vector forward = cam.lookAt - cam.position;
   forward = forward.normalize();
   Vector screenRight = forward.cross(cam.up).normalize();
   Vector screenUp = screenRight.cross(forward).normalize();

   double fullWidth = (cam.screenWidth > 0.0) ? cam.screenWidth
                                             : static_cast<double>(imageWidth);
   double nx = (static_cast<double>(x) + 0.5) / static_cast<double>(imageWidth) - 0.5;
   double ny = (static_cast<double>(y) + 0.5) / static_cast<double>(imageHeight) - 0.5;
   double planeHeight = fullWidth * static_cast<double>(imageHeight) /
                        static_cast<double>(imageWidth);

   Vector planePoint = cam.lookAt +
                       screenRight * (nx * fullWidth) +
                       screenUp * (ny * planeHeight);
   origin = cam.position;
   direction = (planePoint - cam.position).normalize();
}

bool FilmTracer::branch(const Ray& ray, std::vector<double>& radiance,
                        Context& ctx) const {
   // One geometric branch -> exactly one production BSP query.
   if (ctx.bspQueries >= ctx.maxBspQueries) {
      ctx.complete = false;
      ctx.error = "maximum BSP query count exhausted before a geometric branch could be queried";
      return false;
   }
   Intersection hit = scene_.bsp->getClosestIntersection(ray);
   ++ctx.bspQueries;  // count the real execution, wavelength count independent

   if (!hit.didIntersect) {
      radiance = background_;
      return true;
   }

   std::map<const Object*, ThinFilm*>::const_iterator filmIt = films_.find(hit.object);
   if (filmIt != films_.end()) {
      if (ctx.filmEvents >= ctx.maxFilmEvents) {
         ctx.complete = false;
         ctx.error = "maximum film event count exhausted before traversing a film sheet";
         return false;
      }
      ++ctx.filmEvents;  // count the real film event

      const ThinFilm* film = filmIt->second;

      // The Triangle winding normal faces the resource's LEFT side.  A ray
      // travelling against the normal hits the left face; a ray along the
      // normal hits the back (right) face and must use reversed film order.
      const Vector& normal = hit.normal;
      double facing = ray.direction.dot(normal);
      ThinFilmSide side;
      double cosIncidence;
      if (facing < 0.0) {
         side = ThinFilmSide::Left;
         cosIncidence = -facing;
      } else {
         side = ThinFilmSide::Right;
         cosIncidence = facing;
      }
      if (cosIncidence > 1.0) cosIncidence = 1.0;  // roundoff guard for unit vectors
      if (!std::isfinite(cosIncidence) || cosIncidence <= 0.0) {
         ctx.complete = false;
         ctx.error = "could not derive a valid incidence cosine at a film hit";
         return false;
      }

      std::vector<double> R, T;
      std::string opticsReason;
      if (!film->queryUnpolarizedAll(cosIncidence, side, R, T, opticsReason)) {
         ctx.complete = false;
         ctx.error = opticsReason;
         return false;
      }

      // Preview exterior media are both index 1 (air), so the net transmitted
      // direction is unchanged; the reflected direction uses the true hit
      // normal with the standard d_ref = d - 2 (d.n) n reflection.
      Vector reflectedDir = ray.direction - normal * (2.0 * ray.direction.dot(normal));
      Ray reflectedRay(hit.intersection, reflectedDir, 0, nullptr);
      Ray transmittedRay(hit.intersection, ray.direction, 0, nullptr);

      bool allRZero = true;
      bool allTZero = true;
      for (std::size_t s = 0; s < wavelengths_.size(); ++s) {
         if (R[s] != 0.0) allRZero = false;
         if (T[s] != 0.0) allTZero = false;
      }

      std::vector<double> reflectedRadiance;
      std::vector<double> transmittedRadiance;

      if (!allRZero) {
         if (!branch(reflectedRay, reflectedRadiance, ctx)) return false;
      } else {
         reflectedRadiance.assign(wavelengths_.size(), 0.0);
      }

      if (ctx.complete && !allTZero) {
         if (!branch(transmittedRay, transmittedRadiance, ctx)) return false;
      } else if (allTZero) {
         transmittedRadiance.assign(wavelengths_.size(), 0.0);
      }

      if (!ctx.complete) return false;

      radiance.resize(wavelengths_.size());
      for (std::size_t s = 0; s < wavelengths_.size(); ++s) {
         // Unpolarized scalar approximation: every film event re-averages
         // s/p fresh; absorption is dropped (R+T < 1) with no renormalization.
         radiance[s] = R[s] * reflectedRadiance[s] + T[s] * transmittedRadiance[s];
      }
      return true;
   }

   // Any other bound object is a spectral emissive endpoint; an unbound object
   // is black.  Production lighting / point lights are deliberately not used.
   std::map<const Object*, std::vector<double> >::const_iterator emitterIt =
      emitters_.find(hit.object);
   if (emitterIt != emitters_.end()) {
      radiance = emitterIt->second;
   } else {
      radiance.assign(wavelengths_.size(), 0.0);
   }
   return true;
}

bool FilmTracer::traceRay(const Vector& origin, const Vector& direction,
                          FilmTraceOutput& out) const {
   out = FilmTraceOutput();

   double dirLen2 = direction.x * direction.x + direction.y * direction.y +
                     direction.z * direction.z;
   if (!std::isfinite(origin.x) || !std::isfinite(origin.y) ||
       !std::isfinite(origin.z) || !std::isfinite(direction.x) ||
       !std::isfinite(direction.y) || !std::isfinite(direction.z) ||
       dirLen2 <= 0.0) {
      out.complete = false;
      out.error = "traceRay received a non-finite or zero-length ray";
      return false;
   }

   Ray initialRay(origin, direction, 0, nullptr);
   Context ctx(maxBspQueries_, maxFilmEvents_);
   std::vector<double> spectrum;
   branch(initialRay, spectrum, ctx);

   out.bspQueries = ctx.bspQueries;
   out.filmEvents = ctx.filmEvents;
   if (!ctx.complete) {
      out.complete = false;
      out.error = ctx.error;
      return false;
   }

   out.complete = true;
   out.spectrum = std::move(spectrum);
   if (weightsSet_) {
      double rr = 0.0, gg = 0.0, bb = 0.0;
      for (std::size_t s = 0; s < wavelengths_.size(); ++s) {
         rr += out.spectrum[s] * weightR_[s];
         gg += out.spectrum[s] * weightG_[s];
         bb += out.spectrum[s] * weightB_[s];
      }
      out.rgb[0] = rr;
      out.rgb[1] = gg;
      out.rgb[2] = bb;
   }
   return true;
}

bool FilmTracer::renderToImage(Image& image, std::string& reason,
                              FilmTraceStats* aggregate) const {
   reason.clear();
   int width = image.width();
   int height = image.height();
   if (width < 1 || height < 1) {
      reason = "renderToImage requires an Image with positive dimensions";
      return false;
   }

   unsigned long long totalBsp = 0;
   unsigned long long totalFilm = 0;

   for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
         Vector origin, direction;
         cameraRay(x, y, width, height, origin, direction);
         FilmTraceOutput pixel;
         if (!traceRay(origin, direction, pixel) || !pixel.complete) {
            reason = pixel.error.empty() ? "pixel trace did not complete" : pixel.error;
            return false;
         }
         image.pixel(x, y, Color(pixel.rgb[0], pixel.rgb[1], pixel.rgb[2]));
         totalBsp += pixel.bspQueries;
         totalFilm += pixel.filmEvents;
      }
   }

   if (aggregate != nullptr) {
      aggregate->bspQueries = totalBsp;
      aggregate->filmEvents = totalFilm;
      aggregate->complete = true;
      aggregate->error.clear();
   }
   return true;
}
