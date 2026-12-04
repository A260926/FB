#pragma once

// FlightMedium
//
// Non-exponential free-path volume scattering for the ToyPathTracer CPU path.
//
// The medium is the union of axis-aligned boxes (overlapping parts are counted
// once; boxes may be separated by true vacuum gaps).  d always denotes the
// world arc length spent inside that box union along the ray.
//
// Two free-path laws are provided (x = sigma * d):
//
//   CollisionOrigin (reset after every volume collision):
//       Sc(d) = (1 + sigma*d) * exp(-sigma*d)
//       pc(d) = sigma^2 * d * exp(-sigma*d)
//
//   SurfaceOrigin (camera rays and every real surface scattering reset):
//       Su(d) = (1 + sigma*d/2) * exp(-sigma*d)
//       pu(d) = (sigma/2) * (1 + sigma*d) * exp(-sigma*d)
//
// Exactly one uniform u is drawn per new start (from the existing
// RandomFloat01 stream and clamped to [2^-24, 1 - 2^-24]); the free path is
// recovered by CDF inversion.  The remaining medium-distance budget is carried
// across box exits/entries and is paused while travelling through vacuum; the
// sample is never redrawn at a boundary and the exponential law is never used.

#include "Maths.h"

#include <cstdint>
#include <vector>

// Origin class of the free-path law used for one ray segment.
enum FlightOrigin
{
    SurfaceOrigin = 0, // camera start or a ray born at a real surface scatter
    CollisionOrigin = 1 // ray born at a volume collision
};

// Axis-aligned box.  lo is the minimum corner and hi the maximum corner
// (componentwise lo <= hi); coordinates are world units.
struct FlightBox
{
    float3 lo;
    float3 hi;
};

// Survival function for the requested law at medium arc length `distance`.
// Throws std::invalid_argument for non-finite arguments, sigma <= 0 or
// negative distance.
double FlightSurvival(FlightOrigin origin, double sigma, double distance);

// Inverse CDF: returns the medium arc length d with CDF_origin(d) == u.
// Throws std::invalid_argument for non-finite arguments, sigma <= 0 or
// u not strictly inside (0, 1).
double FlightQuantile(FlightOrigin origin, double sigma, double u);

// Validate and install the medium configuration.  Every value is validated
// before the old configuration is touched: on illegal input the previous
// configuration is preserved and false is returned.  An empty box list is a
// valid configuration that disables the flight medium (the production Trace
// then follows its original code path and random stream).
bool ConfigureFlight(double sigma, const float3& albedo, const std::vector<FlightBox>& boxes);

// Real single-ray production entry.  Runs the integrated CPU Trace (surface
// spheres, lights, sky and the flight medium).  `state` is the xorshift RNG
// state used by RandomFloat01 and `rays` accumulates the same ray count as the
// production tracer.
float3 TraceFlight(const Ray& ray, uint32_t& state, int& rays);

// ---------------------------------------------------------------------------
// Read-only trajectory / segment inspection (for regression checks).
// These interfaces do not change the rendering semantics.
// ---------------------------------------------------------------------------

// One merged, ordered, non-overlapping medium interval in ray-parameter space
// (the ray direction is unit length, so t differences are world arc lengths).
struct FlightSegment
{
    double t0;
    double t1;
};

// One recorded decision of a single Trace segment (one new free-path sample).
struct FlightEventRecord
{
    int kind;                 // 1 = volume collision committed, 2 = endpoint (entity/sky)
    FlightOrigin startOrigin; // law used for this segment's free path
    double uRaw;              // value returned by RandomFloat01 before clamping
    double u;                 // clamped u actually inverted
    double freePath;          // inverted free path L, in medium arc length
    double mediumLength;      // total merged union length on [0, tEnd]
    double mediumConsumed;     // medium arc length travelled to the event
    double t;                 // ray parameter of the event point
    float3 position;          // world-space event position
    int segmentCount;         // number of merged medium segments on [0, tEnd]
    int collisionSegment;     // segment holding the collision, -1 for endpoint
    std::vector<FlightSegment> segments; // the merged plan for this segment
};

struct FlightTraceReport
{
    bool enabled = false;
    double sigma = 0.0;
    float3 albedo = float3(0.0f);
    int starts = 0;            // free-path samples drawn (one per Trace segment)
    int volumeCollisions = 0;
    int endpoints = 0;
    std::vector<FlightEventRecord> events;
};

// Run TraceFlight and additionally return the full trajectory report.
float3 TraceFlightRecorded(const Ray& ray, uint32_t& state, int& rays, FlightTraceReport& report);

// Single-ray entry with an explicit start law (used by regression checks for
// the CollisionOrigin law; production camera/surface entries use SurfaceOrigin).
float3 TraceFlightAs(const Ray& ray, FlightOrigin origin, uint32_t& state, int& rays,
                     FlightTraceReport* report);

// Report captured by the most recent TraceFlight call on this thread.
const FlightTraceReport& FlightLastReport();

// Configuration accessors (the configuration is read-only during a DrawTest).
bool FlightConfigEnabled();
double FlightConfigSigma();
float3 FlightConfigAlbedo();
int FlightConfigBoxCount();

// Build the merged box-union intervals of an explicit box list along `ray`,
// clipped to t in [0, tEnd].  Returns the total medium arc length and fills
// `outSegments` with ordered, non-overlapping intervals.
double FlightBuildUnionFor(const std::vector<FlightBox>& boxes, const Ray& ray,
                           double tEnd, std::vector<FlightSegment>* outSegments);

// Build the merged intervals of the currently configured boxes.
double FlightBuildUnion(const Ray& ray, double tEnd, std::vector<FlightSegment>* outSegments);

// Medium union arc length along a finite ray (used by shadow / direct-light
// rays).
double FlightUnionLength(const Ray& ray, double tEnd);

// Clamp a raw RandomFloat01 value to the mandated sample interval.
double FlightClampU(double u);

// Draw exactly one free-path sample for a new start using the production RNG.
struct FlightSample
{
    double uRaw;
    double u;
    double freePath;
};
FlightSample FlightDrawSample(FlightOrigin origin, uint32_t& state);

// Carry a sampled free-path budget through merged segments.  The budget is
// measured in medium arc length, so vacuum gaps between segments are not
// consumed.  On exhaustion `collision` is true and `t` is the collision ray
// parameter; otherwise the free path survived the whole plan and `t == tEnd`.
struct FlightAdvance
{
    bool collision;
    double t;
    double mediumUsed;
    int segmentIndex;
};
FlightAdvance FlightAdvanceThrough(const std::vector<FlightSegment>& segments,
                                    double tEnd, double freePath);

// Tie rule: a collision at (or numerically indistinguishable from) the entity
// endpoint loses, so the original entity/sky event is taken (entity priority
// on exact equal course).
bool FlightEndpointWins(double collisionT, double endpointT);

// One full per-Trace-step decision for an already chosen (clamped) u.
struct FlightStep
{
    bool volumeCollision;
    double t;
    double u;
    double freePath;
    double mediumLength;
    double mediumUsed;
    int segmentCount;
    int collisionSegment;
};
FlightStep FlightStepForU(const Ray& ray, double tEnd, FlightOrigin origin, double u,
                          FlightTraceReport* report);

// Draw the production sample and run one step.
FlightStep FlightMakeStep(const Ray& ray, double tEnd, FlightOrigin origin,
                          uint32_t& state, FlightTraceReport* report);

// ---------------------------------------------------------------------------
// Production CPU scene integration (implemented in Test.cpp).  These connect
// the flight module to the original sphere/material/light scene and Trace.
// ---------------------------------------------------------------------------

// Entry point used by TraceFlight: runs the integrated production Trace at
// depth 0 with the given start law and optional trajectory sink.
float3 FlightTraceEntry(const Ray& ray, FlightOrigin origin, uint32_t& state, int& rays,
                         FlightTraceReport* report);

// Test/regression hooks into the real sphere-light sampling and shadow ray
// machinery.  `FlightTestSphereLight` evaluates the Lambert surface direct
// light term (SurfaceOrigin Su transmission, surface cosine).
float3 FlightTestSphereLight(const float3& pos, const float3& normal, const float3& incomingDir,
                             FlightOrigin transmissionOrigin, const float3& brdfAlbedo,
                             uint32_t& state, int& rays);

// Volume collision direct light term (CollisionOrigin Sc transmission,
// isotropic phase 1/(4*pi), no surface cosine).
float3 FlightTestVolumeLight(const float3& pos, FlightOrigin origin,
                             uint32_t& state, int& rays);

// Wrap the production sphere intersection for regression geometry checks.
bool FlightTestHitWorld(const Ray& ray, float tMin, float tMax, Hit& outHit, int& outID);

// Optional constant environment sky (the Mitsuba-style constant color
// (0.15, 0.21, 0.3)); default is the original gradient sky.
void FlightSetConstantSky(int enabled);

// Deterministic CPU scene setup/restore for regression runs.  Installs a small
// explicit sphere scene (all unused production slots are neutralized) and
// rebuilds the SoA / emissive list / camera exactly like UpdateTest.
struct FlightTestSphereDesc
{
    float cx, cy, cz;
    float radius;
    int type;            // 0 = Lambert, 1 = Metal, 2 = Dielectric (Material::Type)
    float ar, ag, ab;    // albedo
    float er, eg, eb;    // emissive
    float roughness;
    float ri;
};
void FlightTestSceneInstall(const FlightTestSphereDesc* spheres, int count, int width, int height);
void FlightTestSceneRestore(int width, int height);
