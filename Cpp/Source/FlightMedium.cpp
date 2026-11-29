#include "FlightMedium.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace
{

struct FlightConfig
{
    double sigma = 1.0;
    float albedo[3] = {1.0f, 1.0f, 1.0f};
    std::vector<FlightBox> boxes;
    bool active = false;
};

// Written by ConfigureFlight between draws, read-only during draws.
FlightConfig g_Config;

double OriginCoeff(FlightOrigin origin)
{
    // Collision law: (1 + x) * exp(-x); surface law: (1 + x/2) * exp(-x).
    return origin == CollisionOrigin ? 1.0 : 0.5;
}

void ValidateOrigin(FlightOrigin origin)
{
    if (origin != SurfaceOrigin && origin != CollisionOrigin)
        throw std::invalid_argument("FlightOrigin value out of range");
}

void ValidateSigma(double sigma)
{
    if (!std::isfinite(sigma) || sigma <= 0.0)
        throw std::invalid_argument("sigma must be finite and positive");
}

double SurvivalImpl(FlightOrigin origin, double sigma, double distance)
{
    const double x = sigma * distance;
    return (1.0 + OriginCoeff(origin) * x) * std::exp(-x);
}

// Solve (1 + a*x) * exp(-x) == s for x >= 0, with a in {1, 1/2} and s in (0, 1).
// Safeguarded Newton on g(x) = log1p(a*x) - x - log(s), which is strictly
// decreasing for x > 0; converges to machine precision.
double SolveDecay(double a, double s)
{
    const double logs = std::log(s);
    double lo = 0.0, hi = 1.0;
    while (std::log1p(a * hi) - hi - logs > 0.0)
        hi *= 2.0; // g(hi) -> -inf, so this terminates quickly
    double x = 0.5 * (lo + hi);
    for (int it = 0; it < 100; ++it)
    {
        const double g = std::log1p(a * x) - x - logs;
        if (g > 0.0)
            lo = x;
        else
            hi = x;
        const double gp = a / (1.0 + a * x) - 1.0;
        double xn = x - g / gp;
        if (!(xn > lo && xn < hi))
            xn = 0.5 * (lo + hi);
        x = xn;
        if (hi - lo <= 4.0 * std::numeric_limits<double>::epsilon() * (1.0 + x))
            break;
    }
    return x;
}

double QuantileImpl(FlightOrigin origin, double sigma, double u)
{
    // CDF(d) = 1 - (1 + a*sigma*d) * exp(-sigma*d) == u, solved in x = sigma*d.
    return SolveDecay(OriginCoeff(origin), 1.0 - u) / sigma;
}

// Slab intersection of a ray with one box, in double precision. Handles rays
// parallel to box faces, reversed directions and origins inside the box.
// Returns the unclipped entry/exit ray parameters when the ray meets the box
// (a tangential touch reports t0 == t1 and is dropped by the caller).
bool RayBox(const Ray& r, const FlightBox& b, double& outT0, double& outT1)
{
    const double o[3] = {r.orig.getX(), r.orig.getY(), r.orig.getZ()};
    const double d[3] = {r.dir.getX(), r.dir.getY(), r.dir.getZ()};
    const double lo[3] = {b.lo.getX(), b.lo.getY(), b.lo.getZ()};
    const double hi[3] = {b.hi.getX(), b.hi.getY(), b.hi.getZ()};
    double t0 = -std::numeric_limits<double>::infinity();
    double t1 = std::numeric_limits<double>::infinity();
    for (int axis = 0; axis < 3; ++axis)
    {
        if (d[axis] == 0.0)
        {
            if (o[axis] < lo[axis] || o[axis] > hi[axis])
                return false;
            continue;
        }
        double ta = (lo[axis] - o[axis]) / d[axis];
        double tb = (hi[axis] - o[axis]) / d[axis];
        if (ta > tb)
            std::swap(ta, tb);
        t0 = std::max(t0, ta);
        t1 = std::min(t1, tb);
        if (t0 > t1)
            return false;
    }
    outT0 = t0;
    outT1 = t1;
    return true;
}

typedef std::pair<double, double> Segment;

// Ordered, non-overlapping medium segments of the box union clipped to [t0, t1].
// Overlapping and exactly touching boxes merge into continuous segments.
void BuildSegments(const Ray& r, double t0, double t1, std::vector<Segment>& out)
{
    out.clear();
    if (!g_Config.active || !(t1 > t0))
        return;
    for (size_t i = 0; i < g_Config.boxes.size(); ++i)
    {
        double a, b;
        if (!RayBox(r, g_Config.boxes[i], a, b))
            continue;
        a = std::max(a, t0);
        b = std::min(b, t1);
        if (b > a)
            out.push_back(Segment(a, b));
    }
    std::sort(out.begin(), out.end());
    size_t w = 0;
    for (size_t i = 0; i < out.size(); ++i)
    {
        if (w > 0 && out[i].first <= out[w - 1].second)
        {
            if (out[i].second > out[w - 1].second)
                out[w - 1].second = out[i].second;
        }
        else
        {
            out[w++] = out[i];
        }
    }
    out.resize(w);
}

double AdvanceImpl(const Ray& r, double t0, double t1, double freePath, double* outAvailable)
{
    std::vector<Segment> segs;
    BuildSegments(r, t0, t1, segs);
    double total = 0.0;
    for (size_t i = 0; i < segs.size(); ++i)
        total += segs[i].second - segs[i].first;
    if (outAvailable)
        *outAvailable = total;
    // Walk segment by segment, carrying the remaining medium distance; an
    // exact tie with the end of the union counts as survival (solid first).
    double d = freePath;
    for (size_t i = 0; i < segs.size(); ++i)
    {
        const double len = segs[i].second - segs[i].first;
        if (d < len)
            return segs[i].first + d;
        d -= len;
    }
    return -1.0;
}

double LengthImpl(const Ray& r, double t0, double t1)
{
    std::vector<Segment> segs;
    BuildSegments(r, t0, t1, segs);
    double total = 0.0;
    for (size_t i = 0; i < segs.size(); ++i)
        total += segs[i].second - segs[i].first;
    return total;
}

// ---------------------------------------------------------------------------
// Hook callbacks consumed by the production tracer (Test.cpp).
// ---------------------------------------------------------------------------

bool HookActive()
{
    return g_Config.active;
}

double HookQuantile(FlightOrigin origin, double u)
{
    return QuantileImpl(origin, g_Config.sigma, u);
}

double HookSurvival(FlightOrigin origin, double distance)
{
    return SurvivalImpl(origin, g_Config.sigma, distance);
}

double HookAdvance(const Ray& r, double t0, double t1, double freePath, double* outAvailable)
{
    return AdvanceImpl(r, t0, t1, freePath, outAvailable);
}

double HookLength(const Ray& r, double t0, double t1)
{
    return LengthImpl(r, t0, t1);
}

void HookAlbedo(float* rgb)
{
    rgb[0] = g_Config.albedo[0];
    rgb[1] = g_Config.albedo[1];
    rgb[2] = g_Config.albedo[2];
}

struct EventLog
{
    FlightEvent* events = 0;
    int capacity = 0;
    int* count = 0;
};

thread_local EventLog g_Log;

void HookRecord(const FlightEvent& ev)
{
    if (!g_Log.count)
        return;
    const int idx = (*g_Log.count)++;
    if (g_Log.events && idx < g_Log.capacity)
        g_Log.events[idx] = ev;
}

struct HookRegistration
{
    HookRegistration()
    {
        FlightHooks hooks;
        hooks.active = &HookActive;
        hooks.quantile = &HookQuantile;
        hooks.survival = &HookSurvival;
        hooks.advance = &HookAdvance;
        hooks.length = &HookLength;
        hooks.albedo = &HookAlbedo;
        hooks.record = &HookRecord;
        FlightRegisterHooks(&hooks);
    }
};

HookRegistration g_HookRegistration;

} // namespace

double FlightSurvival(FlightOrigin origin, double sigma, double distance)
{
    ValidateOrigin(origin);
    ValidateSigma(sigma);
    if (!std::isfinite(distance) || distance < 0.0)
        throw std::invalid_argument("distance must be finite and >= 0");
    return SurvivalImpl(origin, sigma, distance);
}

double FlightQuantile(FlightOrigin origin, double sigma, double u)
{
    ValidateOrigin(origin);
    ValidateSigma(sigma);
    if (!std::isfinite(u) || !(u > 0.0) || !(u < 1.0))
        throw std::invalid_argument("u must be inside the open interval (0, 1)");
    return QuantileImpl(origin, sigma, u);
}

bool ConfigureFlight(double sigma, const float3& albedo, const std::vector<FlightBox>& boxes)
{
    // Validate everything before touching the current configuration.
    if (!std::isfinite(sigma) || sigma <= 0.0)
        return false;
    const float a[3] = {albedo.getX(), albedo.getY(), albedo.getZ()};
    for (int c = 0; c < 3; ++c)
    {
        if (!std::isfinite(a[c]) || a[c] < 0.0f || a[c] > 1.0f)
            return false;
    }
    for (size_t i = 0; i < boxes.size(); ++i)
    {
        const float lo[3] = {boxes[i].lo.getX(), boxes[i].lo.getY(), boxes[i].lo.getZ()};
        const float hi[3] = {boxes[i].hi.getX(), boxes[i].hi.getY(), boxes[i].hi.getZ()};
        for (int axis = 0; axis < 3; ++axis)
        {
            if (!std::isfinite(lo[axis]) || !std::isfinite(hi[axis]) || lo[axis] > hi[axis])
                return false;
        }
    }
    g_Config.sigma = sigma;
    g_Config.albedo[0] = a[0];
    g_Config.albedo[1] = a[1];
    g_Config.albedo[2] = a[2];
    g_Config.boxes = boxes;
    g_Config.active = !boxes.empty();
    return true;
}

bool FlightMediumEnabled()
{
    return g_Config.active;
}

double FlightMediumSigma()
{
    return g_Config.sigma;
}

float3 FlightMediumAlbedo()
{
    return float3(g_Config.albedo[0], g_Config.albedo[1], g_Config.albedo[2]);
}

int FlightMediumBoxCount()
{
    return (int)g_Config.boxes.size();
}

int FlightMediumSegments(const Ray& r, double t0, double t1, FlightSegment* out, int capacity)
{
    std::vector<Segment> segs;
    BuildSegments(r, t0, t1, segs);
    if (out && capacity > 0)
    {
        const int n = (int)std::min(segs.size(), (size_t)capacity);
        for (int i = 0; i < n; ++i)
        {
            out[i].t0 = segs[i].first;
            out[i].t1 = segs[i].second;
        }
    }
    return (int)segs.size();
}

double FlightAdvance(const Ray& r, double t0, double t1, double freePath, double* outAvailable)
{
    return AdvanceImpl(r, t0, t1, freePath, outAvailable);
}

void FlightSetEventLog(FlightEvent* events, int capacity, int* count)
{
    g_Log.events = events;
    g_Log.capacity = events ? capacity : 0;
    g_Log.count = events ? count : 0;
}

float3 TraceFlight(const Ray& r, uint32_t& state, int& rays)
{
    return TraceFlightProduction(r, 0, rays, state, true, SurfaceOrigin);
}
