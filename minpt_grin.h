#ifndef MINPT_GRIN_H
#define MINPT_GRIN_H
// Gradient-index (GRIN) medium support for minpt.
//
// The medium depends only on the world coordinate y:
//   y <  y0            : n = n0
//   y0 <= y <= y1      : n = n0 * exp(k * (y - y0))
//   y >  y1            : n = n0 * exp(k * (y1 - y0))
// The index field is continuous, so rays cross y0/y1 without reflection,
// absorption or scattering. Outside the layer the trajectory is a straight
// line; inside it is the analytic ray of a stratified exponential index
// field, parameterised by true arc length s with |dx/ds| = |u| = 1.
#include "minpt_scene.h"
#include <cmath>
#include <vector>
#include <optional>
#include <stdexcept>

struct GrinConfig {
    double y0 = 0, y1 = 1;
    double n0 = 1, k = 0;
    double maxArc = 64;
};

struct GrinHit {
    H hit;           // hit point, interpolated normal/UV and object
    double arc;      // true arc length from the ray origin
    V tangent;       // unit propagation direction at arrival
    int object;      // original object index (Scene::os)
    int face;        // original triangle index inside the object (Obj::fs)
};

// Work counters of intersectGrin. Tests only read these; the counts come
// from real visits of the original Scene BVH (ns/ti/trs).
struct GrinWork {
    long long boundsTests = 0;
    long long triangleTests = 0;
};
extern thread_local GrinWork grinWork;
void resetGrinWork();

// Refractive index of the configured medium at height y.
double grinIndex(const GrinConfig& cfg, double y);

// Validates a configuration together with the arc window of a query.
// Throws std::invalid_argument on any violation of the documented limits.
void grinCheckConfig(const GrinConfig& cfg, double arcMin);

// Validates a query ray (finite origin, finite non-zero direction).
void grinCheckRay(const R& ray);

// One analytic piece of a trajectory: a straight segment in a
// constant-index region, or an exponential-layer segment.
struct GrinPiece {
    bool exp = false;
    double s0 = 0, s1 = 0;             // arc length interval
    // Straight piece
    V origin, dir;                     // unit direction
    double nConst = 1;
    // Exponential piece, all quantities measured at entry (arc s0)
    double kk = 0;                     // layer exponent
    double nE = 0, yE = 0;             // entry index and height
    double xE = 0, zE = 0;             // entry horizontal position
    double ux0 = 0, uz0 = 0;           // entry horizontal direction
    double q = 0;                      // |(ux, uz)| at entry
    double sig = 1;                    // entry vertical sign (vertical case)
    double C0 = 0;                     // asinh(uy/q), signed
    bool vertical = false;             // q == 0 special case
};

// A full piecewise analytic trajectory over [0, arcMax].
class GrinPath {
public:
    GrinPath() = default;
    GrinPath(const V& origin, const V& dir, const GrinConfig& cfg,
             double arcMax);

    const std::vector<GrinPiece>& pieces() const { return pieces_; }
    const B& bounds() const { return bounds_; }

    V point(double s) const;
    V tangent(double s) const;
    double indexAt(double s) const;
    bool valid() const { return !pieces_.empty(); }

private:
    std::vector<GrinPiece> pieces_;
    B bounds_;
    const GrinPiece& pieceAt(double s) const;
};

// Intersects the curved trajectory of a ray with the original scene BVH.
// The ray direction need not be unit length; arc length is always measured
// on the unit-speed curve, starting at the ray origin. Returns nothing when
// no triangle is hit within [arcMin, cfg.maxArc] (both ends included).
std::optional<GrinHit> intersectGrin(Scene& scene, const R& ray,
                                     const GrinConfig& cfg,
                                     double arcMin = Eps);

// GRIN path tracing transport, mirroring the original render loop but with
// explicit light sampling and MIS disabled: only the BSDF random
// continuation of the original materials is used, and emission hit through
// a path is accumulated with full weight. Every curved segment multiplies
// the throughput by (n_start/n_end)^2.
V traceGrin(Scene& scene, Rng& rng, V pixelUV, const GrinConfig& cfg,
            int maxBounces);

#endif
