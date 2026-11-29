#ifndef MINPT_GRIN_H
#define MINPT_GRIN_H

// Gradient-index extension for minpt.
//
// The medium only depends on the world y coordinate:
//   y <  y0              n = n0
//   y0 <= y <= y1        n = n0 * exp(k * (y - y0))
//   y >  y1              n = n0 * exp(k * (y1 - y0))
// so the refractive index is continuous everywhere.  There is no boundary
// reflection, absorption or scattering.
//
// A light path obeys the ray equation
//   dx/ds = u,  du/ds = (grad(n) - u * dot(u, grad(n))) / n
// with unit u and s the true arc length; outside the layer it is a straight
// line.  Inside the layer the horizontal optical momentum
// n * (u.x, u.z) is conserved.  The vertical component obeys
// d u_y / ds = k * (1 - u_y^2), so a path can descend in y, turn around
// (u_y = 0) and climb back without leaving the medium; a turn is not a
// boundary event.  The trajectory has a closed form for this exponential
// index profile (see src/grin.cpp).
//
// Tests can read the real amount of work performed by the queries from
// BoundsTests (BVH node boxes tested, counted on the original tree) and
// TriangleTests (triangles whose intersection against the bent trajectory
// was evaluated).  Both counters accumulate across calls.

#include "minpt_scene.h"

#include <optional>

struct GrinConfig {
    double y0, y1, n0, k, maxArc;
};

// Throws std::invalid_argument unless the configuration is finite and
// y1 > y0, maxArc > 0, |k| <= 2 and the layer index stays in [0.25, 4].
void validateGrinConfig(const GrinConfig& cfg);

// Refractive index of the layer at height y.  No validation is performed.
double grinIndexAt(const GrinConfig& cfg, double y);

struct GrinHit {
    H hit;          // surface point with the original object's UV / normal
    double arc;     // true arc length measured from the ray origin
    V tangent;      // unit propagation direction at arrival
    int object;     // index into Scene::os of the original object
    int face;       // first index of the triangle inside that object's fs
};

// Diagnostics: full trajectory state at an arbitrary arc length.  This is the
// same analytic trajectory used by intersectGrin; it is useful for tests and
// for callers that need the far end of a clipped segment.
struct GrinState {
    V p;        // position
    V tangent;  // unit direction
    double n;   // refractive index at p
};
GrinState grinStateAt(const R& r, const GrinConfig& cfg, double arc);

// Intersects the bent trajectory starting at r.o in direction normalize(r.d)
// with the scene triangles.  r.d need not be normalized.  The search covers
// the arc interval [arcMin, maxArc] (both ends inclusive).  Returned arc
// values are true arc lengths measured from r.o.  Ties are resolved by
// original object index and then triangle order inside the object.
// Throws std::invalid_argument for non-finite input, a zero direction or an
// invalid configuration.
std::optional<GrinHit> intersectGrin(Scene& scene, const R& r,
                                     const GrinConfig& cfg,
                                     double arcMin = Eps);

extern long long BoundsTests;    // BVH node boxes tested
extern long long TriangleTests;  // triangles tested against the trajectory

// Production transport used by the CLI and the example.  It reproduces the
// original path-tracing loop (camera, Obj::samp, materials, Russian
// roulette) but replaces straight ray casts with bent ones and multiplies
// every segment by (n_start / n_end)^2.  NEE and MIS are disabled.  Returns
// the radiance accumulator; the caller divides by the sample count.
V traceGrin(Scene& scene, Rng& rng, V pixelUV, const GrinConfig& cfg,
            int maxBounces);

#endif
