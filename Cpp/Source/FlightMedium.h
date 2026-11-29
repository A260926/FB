#pragma once

// FlightMedium: non-exponential free-path volume scattering for the CPU path.
//
// The medium is the union of axis-aligned boxes (overlaps counted once, vacuum
// gaps allowed between boxes) with a finite positive sigma and an RGB
// scattering albedo. Two free-path laws are used, depending on the origin of
// the current ray segment (d = world arc length inside the box union only):
//
//   CollisionOrigin: survival Sc(d) = (1 + sigma*d)   * exp(-sigma*d)
//                    density  pc(d) = sigma^2 * d     * exp(-sigma*d)
//   SurfaceOrigin:   survival Su(d) = (1 + sigma*d/2) * exp(-sigma*d)
//                    density  pu(d) = sigma/2 * (1 + sigma*d) * exp(-sigma*d)
//
// The camera and every real surface scatter reset to SurfaceOrigin; every
// volume collision resets to CollisionOrigin. Each new origin draws exactly one
// u (from RandomFloat01, clamped to [2^-24, 1-2^-24]) which is inverted through
// the matching CDF; the sampled medium distance is then carried across box
// exits/entries (pausing in vacuum) without resampling.
//
// The medium is configured before drawing and is read-only while drawing.
// An empty box list disables the medium (default); when disabled the original
// random stream and image are unchanged.

#include "Maths.h"
#include <stdint.h>
#include <vector>

enum FlightOrigin
{
    SurfaceOrigin = 0,   // camera ray or any real surface scatter
    CollisionOrigin = 1, // continuation after a volume collision
};

struct FlightBox
{
    float3 lo;
    float3 hi;
};

// Survival probability S(d) for the given origin law.
// Throws std::invalid_argument on non-finite sigma, sigma <= 0, non-finite or
// negative distance, or an unknown origin value.
double FlightSurvival(FlightOrigin origin, double sigma, double distance);

// Inverse CDF: returns the free path d >= 0 with CDF(d) == u.
// Throws std::invalid_argument on non-finite sigma, sigma <= 0, u not in the
// open interval (0, 1), or an unknown origin value.
double FlightQuantile(FlightOrigin origin, double sigma, double u);

// Configure the medium. sigma must be finite and > 0, every albedo channel
// finite and inside [0, 1], and every box finite with lo <= hi per component
// (degenerate boxes are allowed and contribute nothing). An empty box list
// switches the medium off. Returns false and leaves the previous configuration
// untouched when the new one is invalid. Must be called between draws, never
// concurrently with DrawTest/TraceFlight.
bool ConfigureFlight(double sigma, const float3& albedo, const std::vector<FlightBox>& boxes);

// Read-only views of the current configuration.
bool FlightMediumEnabled();
double FlightMediumSigma();
float3 FlightMediumAlbedo();
int FlightMediumBoxCount();

// Single-ray entry into the production CPU tracer (same code path that
// TraceRowJob/DrawTest use). Traces one ray with depth 0, doMaterialE = true
// and a SurfaceOrigin free-path law.
float3 TraceFlight(const Ray& r, uint32_t& state, int& rays);

// Ordered, non-overlapping medium segments of the configured box union along
// ray r, clipped to ray parameters [t0, t1]. Writes up to capacity segments
// and returns the total merged segment count (which may exceed capacity, in
// which case the first capacity segments are filled). Returns 0 when the
// medium is disabled or the window is empty.
struct FlightSegment
{
    double t0;
    double t1;
};
int FlightMediumSegments(const Ray& r, double t0, double t1, FlightSegment* out, int capacity);

// Advance one sampled free path through the configured medium along ray r over
// [t0, t1]. Returns the ray parameter of the volume collision when the free
// path exhausts strictly inside the medium, or a negative value when the ray
// survives (a free path exactly equal to the remaining medium length counts as
// survival, so a solid surface at the same distance wins). When outAvailable
// is non-null it receives the total medium length inside [t0, t1].
double FlightAdvance(const Ray& r, double t0, double t1, double freePath, double* outAvailable);

// Read-only trajectory recording for regression checks. Each entry describes
// one free-path advance of a traced ray: the real origin type, the clamped
// sample u, the sampled medium distance, the total medium length available on
// the finite ray, the medium length actually consumed, and the collision
// position (valid only when collided != 0). Recording is per-thread and meant
// for single-threaded TraceFlight use; worker threads never record.
struct FlightEvent
{
    FlightOrigin origin;
    double u;
    double freePath;
    double available;
    double consumed;
    float3 position;
    int collided;
};
// Installs (or, with events == 0, removes) the calling thread's event log.
// Events are appended while *count < capacity; *count always reflects the
// total number of events seen, so callers can size a second pass.
void FlightSetEventLog(FlightEvent* events, int capacity, int* count);

// ---------------------------------------------------------------------------
// CPU scene setup/restore for tests (implemented by the production tracer).
// ---------------------------------------------------------------------------

// Snapshot of the full CPU scene (spheres, materials, camera, emissive list,
// constant-sky state). Buffers are opaque; restore with FlightRestoreScene and
// re-run UpdateTest only if the camera should be rebuilt from its parameters.
int FlightSceneSnapshotSize();
void FlightSaveScene(void* dst);
void FlightRestoreScene(const void* src);

int FlightSphereCount();
// Material types mirror the production Material::Type enum.
enum FlightMatType
{
    FlightMatLambert = 0,
    FlightMatMetal = 1,
    FlightMatDielectric = 2,
};
// Reposition one sphere and rebuild the derived scene data.
void FlightSetSphere(int index, const float3& center, float radius);
// Replace one material and rebuild the derived scene data (emissive list too).
void FlightSetMaterial(int index, int type, const float3& albedo, const float3& emissive, float roughness, float ri);
// Switch to a constant sky (used instead of the gradient when enabled).
void FlightSetConstantSky(int enable, const float3& color);

// ---------------------------------------------------------------------------
// Integration between FlightMedium.cpp and the CPU production tracer.
// ---------------------------------------------------------------------------

// Production trace entry implemented by the CPU renderer (Test.cpp).
// TraceFlight forwards to it; tests may call it directly to pick the initial
// origin law or depth.
float3 TraceFlightProduction(const Ray& r, int depth, int& rays, uint32_t& state, bool doMaterialE, FlightOrigin origin);

// Hook table registered by FlightMedium.cpp at static-init time. When no table
// is registered (FlightMedium.cpp not linked) or active() returns false, the
// production tracer takes its original code path with an unchanged random
// stream. All callbacks read the current configuration only.
struct FlightHooks
{
    bool (*active)();
    // Free path for one clamped u in (0, 1) under the configured sigma.
    double (*quantile)(FlightOrigin origin, double u);
    // Survival of the configured medium for a medium distance.
    double (*survival)(FlightOrigin origin, double distance);
    // Segmented advance; see FlightAdvance.
    double (*advance)(const Ray& r, double t0, double t1, double freePath, double* outAvailable);
    // Total medium length of the box union along r inside [t0, t1].
    double (*length)(const Ray& r, double t0, double t1);
    // Configured RGB scattering albedo written to rgb[0..2].
    void (*albedo)(float* rgb);
    // Optional trajectory sink; may be null.
    void (*record)(const FlightEvent& ev);
};
// Defined by the production tracer (Test.cpp).
void FlightRegisterHooks(const FlightHooks* hooks);
