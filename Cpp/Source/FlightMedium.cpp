// FlightMedium implementation: distribution laws, CDF inversion, box-union
// segmentation and the shared free-path advance used by the production Trace.

#include "FlightMedium.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

namespace
{
constexpr double kUClampLow = 1.0 / (double)(1u << 24);          // 2^-24
constexpr double kUClampHigh = 1.0 - 1.0 / (double)(1u << 24);   // 1 - 2^-24
constexpr double kMergeEps = 1.0e-12;
constexpr double kTieEps = 2.0e-5; // world units; same-course entity wins

struct FlightConfig
{
    bool enabled = false; // true only when at least one box is present
    double sigma = 0.0;
    float3 albedo = float3(1.0f, 1.0f, 1.0f);
    std::vector<FlightBox> boxes;
};

FlightConfig g_config;
thread_local FlightTraceReport g_lastReport;

bool finiteFloat3(const float3& v)
{
    return std::isfinite((double)v.getX()) && std::isfinite((double)v.getY()) &&
           std::isfinite((double)v.getZ());
}

// Survival evaluated at dimensionless x = sigma*d with a stable log form so
// large arguments underflow to 0 instead of producing NaN from (1+x)*exp(-x).
double survivalX(FlightOrigin origin, double x)
{
    if (!std::isfinite(x))
        return 0.0;
    if (x <= 0.0)
        return 1.0;
    if (origin == CollisionOrigin)
        return std::exp(-x + std::log1p(x));       // (1+x) e^-x
    return std::exp(-x + std::log1p(0.5 * x));    // (1 + x/2) e^-x
}

// Invert S_origin(x) = s (S is the decreasing survival) by bracketed
// bisection in double.  The CDF round-trip error stays at round-off level.
double invertSurvivalX(FlightOrigin origin, double s)
{
    double lo = 0.0;
    double hi = 1.0;
    while (survivalX(origin, hi) > s)
    {
        hi *= 2.0;
        if (hi > 1.0e300)
        {
            hi = 1.0e300;
            break;
        }
    }
    for (int i = 0; i < 180; ++i)
    {
        const double mid = 0.5 * (lo + hi);
        if (mid == lo || mid == hi)
            break;
        if (survivalX(origin, mid) > s)
            lo = mid; // S decreasing: the root lies above mid
        else
            hi = mid;
    }
    return 0.5 * (lo + hi);
}

// Core planning + advance for a clamped sample u.  Returns the step and the
// merged segment plan (the latter is also attached to report events).
FlightStep computeStep(const Ray& ray, double tEnd, FlightOrigin origin, double uClamped,
                       std::vector<FlightSegment>& segments)
{
    const double mediumLength = FlightBuildUnion(ray, tEnd, &segments);
    const double freePath = FlightQuantile(origin, g_config.sigma, uClamped);
    const FlightAdvance adv = FlightAdvanceThrough(segments, tEnd, freePath);

    FlightStep step;
    step.volumeCollision = adv.collision && !FlightEndpointWins(adv.t, tEnd);
    step.t = step.volumeCollision ? adv.t : tEnd;
    step.u = uClamped;
    step.freePath = freePath;
    step.mediumLength = mediumLength;
    step.mediumUsed = adv.mediumUsed;
    step.segmentCount = (int)segments.size();
    step.collisionSegment = step.volumeCollision ? adv.segmentIndex : -1;
    return step;
}

void recordEvent(FlightTraceReport* report, FlightOrigin origin, double uRaw,
                 const FlightStep& step, const std::vector<FlightSegment>& segments,
                 const Ray& ray)
{
    if (report == nullptr)
        return;
    if (!report->enabled)
    {
        report->enabled = true;
        report->sigma = g_config.sigma;
        report->albedo = g_config.albedo;
    }
    FlightEventRecord rec;
    rec.kind = step.volumeCollision ? 1 : 2;
    rec.startOrigin = origin;
    rec.uRaw = uRaw;
    rec.u = step.u;
    rec.freePath = step.freePath;
    rec.mediumLength = step.mediumLength;
    rec.mediumConsumed = step.mediumUsed;
    rec.t = step.t;
    rec.position = ray.pointAt((float)step.t);
    rec.segmentCount = step.segmentCount;
    rec.collisionSegment = step.collisionSegment;
    rec.segments = segments;
    report->events.push_back(std::move(rec));
    ++report->starts;
    if (step.volumeCollision)
        ++report->volumeCollisions;
    else
        ++report->endpoints;
}
} // namespace

double FlightSurvival(FlightOrigin origin, double sigma, double distance)
{
    if (!std::isfinite(sigma) || sigma <= 0.0)
        throw std::invalid_argument("FlightSurvival: sigma must be finite and positive");
    if (!std::isfinite(distance) || distance < 0.0)
        throw std::invalid_argument("FlightSurvival: distance must be finite and non-negative");
    return survivalX(origin, sigma * distance);
}

double FlightQuantile(FlightOrigin origin, double sigma, double u)
{
    if (!std::isfinite(sigma) || sigma <= 0.0)
        throw std::invalid_argument("FlightQuantile: sigma must be finite and positive");
    if (!std::isfinite(u) || u <= 0.0 || u >= 1.0)
        throw std::invalid_argument("FlightQuantile: u must be strictly inside (0,1)");
    const double x = invertSurvivalX(origin, 1.0 - u);
    return x / sigma;
}

bool ConfigureFlight(double sigma, const float3& albedo, const std::vector<FlightBox>& boxes)
{
    // Validate into a local candidate first; only commit when everything is
    // legal, so a rejected configuration never mutates the old state.
    if (!std::isfinite(sigma) || sigma <= 0.0)
        return false;
    if (!finiteFloat3(albedo))
        return false;
    for (int c = 0; c < 3; ++c)
    {
        const float a = c == 0 ? albedo.getX() : c == 1 ? albedo.getY() : albedo.getZ();
        if (a < 0.0f || a > 1.0f)
            return false;
    }
    for (const FlightBox& b : boxes)
    {
        if (!finiteFloat3(b.lo) || !finiteFloat3(b.hi))
            return false;
        if (b.lo.getX() > b.hi.getX() || b.lo.getY() > b.hi.getY() || b.lo.getZ() > b.hi.getZ())
            return false;
    }

    FlightConfig next;
    next.enabled = !boxes.empty();
    next.sigma = sigma;
    next.albedo = albedo;
    next.boxes = boxes;
    g_config = std::move(next);
    return true;
}

bool FlightConfigEnabled() { return g_config.enabled; }
double FlightConfigSigma() { return g_config.sigma; }
float3 FlightConfigAlbedo() { return g_config.albedo; }
int FlightConfigBoxCount() { return (int)g_config.boxes.size(); }

double FlightClampU(double u)
{
    if (!std::isfinite(u))
        u = 0.5;
    return std::max(kUClampLow, std::min(kUClampHigh, u));
}

double FlightBuildUnionFor(const std::vector<FlightBox>& boxes, const Ray& ray,
                           double tEnd, std::vector<FlightSegment>* outSegments)
{
    std::vector<FlightSegment> raw;
    const double o[3] = {(double)ray.orig.getX(), (double)ray.orig.getY(), (double)ray.orig.getZ()};
    const double d[3] = {(double)ray.dir.getX(), (double)ray.dir.getY(), (double)ray.dir.getZ()};

    for (const FlightBox& box : boxes)
    {
        const double lo[3] = {(double)box.lo.getX(), (double)box.lo.getY(), (double)box.lo.getZ()};
        const double hi[3] = {(double)box.hi.getX(), (double)box.hi.getY(), (double)box.hi.getZ()};

        double t0 = 0.0;
        double t1 = tEnd;
        bool insideSlab = true;
        for (int a = 0; a < 3; ++a)
        {
            if (d[a] == 0.0)
            {
                // Parallel to this pair of faces: the ray intersects the slab
                // only when its origin lies between the planes.
                if (o[a] < lo[a] || o[a] > hi[a])
                {
                    insideSlab = false;
                    break;
                }
            }
            else
            {
                double ta = (lo[a] - o[a]) / d[a];
                double tb = (hi[a] - o[a]) / d[a];
                if (ta > tb)
                    std::swap(ta, tb);
                t0 = std::max(t0, ta);
                t1 = std::min(t1, tb);
                if (t0 > t1)
                {
                    insideSlab = false;
                    break;
                }
            }
        }
        if (insideSlab)
        {
            const double a = std::max(0.0, t0);
            const double b = std::min(tEnd, t1);
            if (b > a)
                raw.push_back(FlightSegment{a, b});
        }
    }

    std::sort(raw.begin(), raw.end(), [](const FlightSegment& a, const FlightSegment& b) {
        if (a.t0 != b.t0)
            return a.t0 < b.t0;
        return a.t1 < b.t1;
    });

    // Union merge: overlapping or essentially touching intervals count once.
    std::vector<FlightSegment> merged;
    merged.reserve(raw.size());
    for (const FlightSegment& s : raw)
    {
        if (merged.empty() || s.t0 > merged.back().t1 + kMergeEps)
            merged.push_back(s);
        else
            merged.back().t1 = std::max(merged.back().t1, s.t1);
    }

    double total = 0.0;
    for (const FlightSegment& s : merged)
        total += s.t1 - s.t0;
    if (outSegments != nullptr)
        *outSegments = std::move(merged);
    return total;
}

double FlightBuildUnion(const Ray& ray, double tEnd, std::vector<FlightSegment>* outSegments)
{
    return FlightBuildUnionFor(g_config.boxes, ray, tEnd, outSegments);
}

double FlightUnionLength(const Ray& ray, double tEnd)
{
    return FlightBuildUnionFor(g_config.boxes, ray, tEnd, nullptr);
}

FlightSample FlightDrawSample(FlightOrigin origin, uint32_t& state)
{
    FlightSample sample;
    sample.uRaw = (double)RandomFloat01(state);
    sample.u = FlightClampU(sample.uRaw);
    sample.freePath = FlightQuantile(origin, g_config.sigma, sample.u);
    return sample;
}

FlightAdvance FlightAdvanceThrough(const std::vector<FlightSegment>& segments,
                                    double tEnd, double freePath)
{
    FlightAdvance adv{false, tEnd, 0.0, -1};
    double remaining = freePath;
    double used = 0.0;
    for (int i = 0; i < (int)segments.size(); ++i)
    {
        const double a = segments[i].t0;
        const double b = segments[i].t1;
        const double len = b - a;
        if (remaining <= len)
        {
            adv.collision = true;
            adv.t = a + remaining; // t maps 1:1 to medium arc inside a segment
            adv.mediumUsed = used + remaining;
            adv.segmentIndex = i;
            return adv;
        }
        remaining -= len; // vacuum gaps between segments are never counted
        used += len;
    }
    adv.mediumUsed = used;
    return adv;
}

bool FlightEndpointWins(double collisionT, double endpointT)
{
    // Exact (or float-noise indistinguishable) same course: the entity/sky
    // endpoint has priority over the volume collision.
    return collisionT >= endpointT - kTieEps;
}

FlightStep FlightStepForU(const Ray& ray, double tEnd, FlightOrigin origin, double u,
                          FlightTraceReport* report)
{
    const double uClamped = FlightClampU(u);
    std::vector<FlightSegment> segments;
    FlightStep step = computeStep(ray, tEnd, origin, uClamped, segments);
    recordEvent(report, origin, uClamped, step, segments, ray);
    return step;
}

FlightStep FlightMakeStep(const Ray& ray, double tEnd, FlightOrigin origin,
                          uint32_t& state, FlightTraceReport* report)
{
    const FlightSample sample = FlightDrawSample(origin, state);
    std::vector<FlightSegment> segments;
    FlightStep step = computeStep(ray, tEnd, origin, sample.u, segments);
    recordEvent(report, origin, sample.uRaw, step, segments, ray);
    return step;
}

float3 TraceFlight(const Ray& ray, uint32_t& state, int& rays)
{
    FlightTraceReport report;
    const float3 color = FlightTraceEntry(ray, SurfaceOrigin, state, rays, &report);
    g_lastReport = std::move(report);
    return color;
}

float3 TraceFlightRecorded(const Ray& ray, uint32_t& state, int& rays, FlightTraceReport& report)
{
    report = FlightTraceReport();
    return FlightTraceEntry(ray, SurfaceOrigin, state, rays, &report);
}

float3 TraceFlightAs(const Ray& ray, FlightOrigin origin, uint32_t& state, int& rays,
                     FlightTraceReport* report)
{
    if (report != nullptr)
        *report = FlightTraceReport();
    return FlightTraceEntry(ray, origin, state, rays, report);
}

const FlightTraceReport& FlightLastReport() { return g_lastReport; }
