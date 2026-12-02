#include "FilmTracer.h"

#include <cmath>
#include <sstream>

#include "BSP.h"
#include "Intersection.h"
#include "Ray.h"
#include "RayTracer.h"
#include "Triangle.h"

namespace {

struct Branch {
   Vector origin;
   Vector direction;
   std::vector<double> coefficient; // spectral weight carried by this branch
};

} // namespace

FilmTracer::FilmTracer(RayTracer& tracer, int wavelengthCount)
 : tracer_(tracer), wavelengthCount_(wavelengthCount) {
   if (wavelengthCount < 1 || wavelengthCount > 64) {
      throw std::invalid_argument(
       "FilmTracer: wavelength count must be between 1 and 64");
   }
   if (tracer_.bsp == NULL) {
      throw std::invalid_argument(
       "FilmTracer: RayTracer BSP must be built before binding");
   }
}

void FilmTracer::bindFilm(const Object* object,
 std::shared_ptr<const ThinFilm> film) {
   const Triangle* triangle = dynamic_cast<const Triangle*>(object);
   if (triangle == NULL) {
      throw std::invalid_argument(
       "FilmTracer::bindFilm: films may only be bound to triangles");
   }
   if (film == NULL) {
      throw std::invalid_argument("FilmTracer::bindFilm: film is null");
   }
   if (film->wavelengthCount() != wavelengthCount_) {
      throw std::invalid_argument(
       "FilmTracer::bindFilm: film wavelength count does not match tracer");
   }
   films_[object] = film;
}

void FilmTracer::bindTerminal(const Object* object,
 const std::vector<double>& spectrum) {
   checkSpectrum(spectrum, "FilmTracer::bindTerminal");
   terminals_[object] = spectrum;
}

void FilmTracer::checkSpectrum(const std::vector<double>& spectrum,
 const char* what) const {
   if (static_cast<int>(spectrum.size()) != wavelengthCount_) {
      throw std::invalid_argument(
       std::string(what) + ": spectrum length must match wavelength count");
   }
   for (double value : spectrum) {
      if (!std::isfinite(value) || value < 0.0) {
         throw std::invalid_argument(
          std::string(what) + ": spectral values must be finite and >= 0");
      }
   }
}

FilmTracer::TraceResult FilmTracer::trace(const Vector& origin,
 const Vector& direction, const std::vector<double>& backgroundSpectrum,
 const std::vector<std::vector<double> >& rgbWeights,
 unsigned long long maxFilmEvents,
 unsigned long long maxBspQueries) const {
   checkSpectrum(backgroundSpectrum, "FilmTracer::trace background");
   if (rgbWeights.size() != 3) {
      throw std::invalid_argument(
       "FilmTracer::trace: exactly three RGB response weight sets required");
   }
   for (int channel = 0; channel < 3; ++channel) {
      if (static_cast<int>(rgbWeights[channel].size()) != wavelengthCount_) {
         throw std::invalid_argument(
          "FilmTracer::trace: RGB weight length must match wavelength count");
      }
      for (double weight : rgbWeights[channel]) {
         if (!std::isfinite(weight) || weight < 0.0) {
            throw std::invalid_argument(
             "FilmTracer::trace: RGB weights must be finite and >= 0");
         }
      }
   }
   if (!std::isfinite(direction.x) || !std::isfinite(direction.y) ||
    !std::isfinite(direction.z) ||
    (direction.x == 0.0 && direction.y == 0.0 && direction.z == 0.0)) {
      throw std::invalid_argument(
       "FilmTracer::trace: direction must be a finite non-zero vector");
   }

   TraceResult result;
   std::vector<double> radiance(wavelengthCount_, 0.0);
   std::vector<Branch> stack;
   stack.reserve(64);

   Branch root;
   root.origin = origin;
   root.direction = direction;
   root.coefficient.assign(wavelengthCount_, 1.0);
   stack.push_back(root);

   unsigned long long bspQueries = 0;
   unsigned long long filmEvents = 0;

   auto failBudget = [&](const std::string& reason) {
      result.complete = false;
      result.bspQueries = bspQueries;
      result.filmEvents = filmEvents;
      result.reason = reason;
      // spectrum and rgb are intentionally left empty/zero: never return a
      // plausible-looking but incomplete linear RGB.
   };

   while (!stack.empty()) {
      Branch branch = stack.back();
      stack.pop_back();

      if (bspQueries >= maxBspQueries) {
         failBudget("FilmTracer: BSP query budget exhausted");
         return result;
      }
      // One geometric branch performs exactly one production BSP query,
      // regardless of how many wavelengths the branch carries.
      Ray ray(branch.origin, branch.direction, -1, NULL);
      ++bspQueries;
      Intersection hit = tracer_.bsp->getClosestIntersection(ray);

      if (!hit.didIntersect) {
         for (int slot = 0; slot < wavelengthCount_; ++slot) {
            radiance[slot] += branch.coefficient[slot] *
             backgroundSpectrum[slot];
         }
         continue;
      }

      typename std::map<const Object*,
       std::shared_ptr<const ThinFilm> >::const_iterator filmBinding =
       films_.find(hit.object);

      if (filmBinding == films_.end()) {
         // Emissive terminal.  Unbound objects are black.
         typename std::map<const Object*,
          std::vector<double> >::const_iterator terminal =
          terminals_.find(hit.object);
         if (terminal != terminals_.end()) {
            for (int slot = 0; slot < wavelengthCount_; ++slot) {
               radiance[slot] += branch.coefficient[slot] *
                terminal->second[slot];
            }
         }
         continue;
      }

      // Film event: the bound object is guaranteed to be a triangle.
      if (filmEvents >= maxFilmEvents) {
         failBudget("FilmTracer: film event budget exhausted");
         return result;
      }
      ++filmEvents;

      // Triangle::intersect stores the winding normal (facing the resource's
      // left side) in hit.normal.
      const Vector& windingNormal = hit.normal;

      // The production ray direction is normalized.  A front-face hit travels
      // against the winding normal and enters from the resource's left side.
      bool frontFace = hit.ray.direction.dot(windingNormal) < 0.0;
      Vector hitNormal = frontFace ? windingNormal :
       windingNormal * -1.0;
      double cosTheta = -hit.ray.direction.dot(hitNormal);
      if (cosTheta > 1.0) {
         cosTheta = 1.0; // guard against rounding above unity
      }

      const ThinFilm& film = *filmBinding->second;
      std::vector<double> reflectWeight(wavelengthCount_, 0.0);
      std::vector<double> transmitWeight(wavelengthCount_, 0.0);
      for (int slot = 0; slot < wavelengthCount_; ++slot) {
         // Each event re-averages s and p for incident unpolarized light;
         // polarization state is not carried between film events.
         FilmResponse response = film.query(slot, cosTheta,
          frontFace ? THINFILM_FROM_LEFT : THINFILM_FROM_RIGHT);
         reflectWeight[slot] = response.R;
         transmitWeight[slot] = response.T;
      }

      // Reflected branch, oriented by the real hit normal.
      Vector reflected = hit.ray.direction -
       hitNormal * (2.0 * hit.ray.direction.dot(hitNormal));

      Branch reflectedBranch;
      reflectedBranch.origin = hit.intersection;
      reflectedBranch.direction = reflected;
      reflectedBranch.coefficient.resize(wavelengthCount_);
      Branch transmittedBranch;
      transmittedBranch.origin = hit.intersection;
      transmittedBranch.direction = hit.ray.direction; // external media are
      transmittedBranch.coefficient.resize(wavelengthCount_); // both index 1

      bool reflectionAlive = false;
      bool transmissionAlive = false;
      for (int slot = 0; slot < wavelengthCount_; ++slot) {
         double rWeight = branch.coefficient[slot] * reflectWeight[slot];
         double tWeight = branch.coefficient[slot] * transmitWeight[slot];
         reflectedBranch.coefficient[slot] = rWeight;
         transmittedBranch.coefficient[slot] = tWeight;
         // Pruning is allowed only when the whole spectrum is strictly zero.
         if (rWeight != 0.0) reflectionAlive = true;
         if (tWeight != 0.0) transmissionAlive = true;
      }

      if (transmissionAlive) {
         stack.push_back(transmittedBranch);
      }
      if (reflectionAlive) {
         stack.push_back(reflectedBranch);
      }
      // Absorbed power (A) simply leaves the path; no renormalization.
   }

   result.complete = true;
   result.bspQueries = bspQueries;
   result.filmEvents = filmEvents;
   result.spectrum = radiance;
   for (int channel = 0; channel < 3; ++channel) {
      double value = 0.0;
      for (int slot = 0; slot < wavelengthCount_; ++slot) {
         value += radiance[slot] * rgbWeights[channel][slot];
      }
      result.rgb[channel] = value;
   }
   return result;
}
