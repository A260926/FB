// flight_transport.cpp
//
// Regression suite for the non-exponential FlightMedium (ToyPathTracer CPU).
// Registers three groups through task_support/check.h + task_cases:
//   laws      - CDF/survival formulas verified by independent integration
//   segments  - ordered union segmentation, carried free path across boxes,
//               overlap deduplication and entity-first tie handling
//   transport - real TraceFlight / production Trace coverage: pure absorption
//               analytic transmission, multi-isotropic scattering under a
//               constant sky, finite sphere lights with Su/Sc transmission,
//               occlusion, emission attribution and the depth cutoff.
//
// The file has no main(); task_support/driver.c provides the runner.

#include "task_support/check.h"

#include "FlightMedium.h"
#include "Test.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iomanip>
#include <limits>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Small independent reference pieces (deliberately written separately from
// the FlightMedium implementation; the distribution formulas are the spec's).
// ---------------------------------------------------------------------------

static double refSx(FlightOrigin origin, double x)
{
    if (x <= 0.0)
        return 1.0;
    if (origin == CollisionOrigin)
        return (1.0 + x) * std::exp(-x);
    return (1.0 + 0.5 * x) * std::exp(-x);
}

static double refQuantile(FlightOrigin origin, double sigma, double u)
{
    const double s = 1.0 - u;
    double lo = 0.0, hi = 1.0;
    while (refSx(origin, hi) > s)
        hi *= 2.0;
    for (int i = 0; i < 90; ++i)
    {
        const double mid = 0.5 * (lo + hi);
        if (refSx(origin, mid) > s)
            lo = mid;
        else
            hi = mid;
    }
    return 0.5 * (lo + hi) / sigma;
}

static double refPdf(FlightOrigin origin, double sigma, double d)
{
    const double x = sigma * d;
    if (origin == CollisionOrigin)
        return sigma * sigma * d * std::exp(-x); // sigma^2 d e^-sigma d
    return 0.5 * sigma * (1.0 + x) * std::exp(-x); // (sigma/2)(1+sigma d)e^-sigma d
}

static double simpson(const std::function<double(double)>& f, double a, double b, int n)
{
    if (n & 1)
        ++n;
    const double h = (b - a) / n;
    double s = f(a) + f(b);
    for (int i = 1; i < n; ++i)
    {
        const double x = a + i * h;
        s += (i & 1) ? 4.0 * f(x) : 2.0 * f(x);
    }
    return s * h / 3.0;
}

static bool throwsInvalidArg(const std::function<void()>& fn)
{
    try
    {
        fn();
    }
    catch (const std::invalid_argument&)
    {
        return true;
    }
    catch (...)
    {
        return false;
    }
    return false;
}

static FlightBox makeBox(float x0, float y0, float z0, float x1, float y1, float z1)
{
    return FlightBox{ float3(x0, y0, z0), float3(x1, y1, z1) };
}

static uint32_t seededState(int i, uint32_t salt)
{
    return (uint32_t)(salt ^ (uint32_t)i * 265445761u) | 1u;
}

static void ensureArtifactDir()
{
    static bool done = false;
    if (!done)
    {
        std::system("mkdir -p .task-build/flight_artifacts >/dev/null 2>&1");
        done = true;
    }
}

static std::ofstream openArtifact(const std::string& name)
{
    ensureArtifactDir();
    std::ofstream f(std::string(".task-build/flight_artifacts/") + name,
                    std::ios::out | std::ios::trunc);
    if (!f.is_open())
        f.open(std::string(".task-build/") + name, std::ios::out | std::ios::trunc);
    return f;
}

// Installs an empty (all-spheres-neutralized) controlled CPU scene and restores
// the production scene + flight config on scope exit.
struct FlightSceneGuard
{
    int w, h;
    FlightSceneGuard(int w_ = 8, int h_ = 8) : w(w_), h(h_)
    {
        FlightTestSceneInstall(nullptr, 0, w, h);
    }
    ~FlightSceneGuard()
    {
        FlightSetConstantSky(0);
        FlightTestSceneRestore(w, h);
        ConfigureFlight(1.0, float3(1.0f, 1.0f, 1.0f), std::vector<FlightBox>{});
    }
};

// Independent slab interval for one box (double precision, unit direction).
static bool refBoxInterval(const double lo[3], const double hi[3],
                           const double o[3], const double d[3],
                           double& t0, double& t1)
{
    t0 = 0.0;
    t1 = 1.0e18;
    for (int a = 0; a < 3; ++a)
    {
        if (d[a] == 0.0)
        {
            if (o[a] < lo[a] || o[a] > hi[a])
                return false;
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
                return false;
        }
    }
    t0 = std::max(0.0, t0);
    return t1 > t0;
}

// Independent Monte Carlo walk of the empty-scene / one-box constant-sky
// transport described by the task.  Uses its own mt19937 stream and inversion.
static void refMultiScatterWalk(std::mt19937_64& rng, double sigma,
                                const double albedo[3], const double sky[3],
                                int maxDepth, double outColor[3], int& collisionCount)
{
    static const double lo[3] = {-2.0, -2.0, -2.0};
    static const double hi[3] = {2.0, 2.0, 2.0};
    std::uniform_real_distribution<double> uni(0.0, 1.0);

    double o[3] = {0.0, 0.0, 0.0};
    double d[3] = {1.0, 0.0, 0.0};
    FlightOrigin origin = SurfaceOrigin;
    double weight[3] = {1.0, 1.0, 1.0};
    int depth = 0;
    collisionCount = 0;

    for (;;)
    {
        double t0, t1;
        const bool hasMedium = refBoxInterval(lo, hi, o, d, t0, t1);
        const double mediumLen = hasMedium ? (t1 - t0) : 0.0;
        const double u = FlightClampU(uni(rng));
        const double freePath = refQuantile(origin, sigma, u);

        if (hasMedium && freePath <= mediumLen)
        {
            ++collisionCount;
            if (depth >= maxDepth)
            {
                outColor[0] = outColor[1] = outColor[2] = 0.0;
                return;
            }
            const double tc = t0 + freePath;
            for (int a = 0; a < 3; ++a)
                o[a] += d[a] * tc;
            for (int c = 0; c < 3; ++c)
                weight[c] *= albedo[c];
            if (weight[0] == 0.0 && weight[1] == 0.0 && weight[2] == 0.0)
            {
                outColor[0] = outColor[1] = outColor[2] = 0.0;
                return;
            }
            const double z = 2.0 * uni(rng) - 1.0;
            const double phi = 2.0 * std::acos(-1.0) * uni(rng);
            const double r = std::sqrt(std::max(0.0, 1.0 - z * z));
            d[0] = r * std::cos(phi);
            d[1] = r * std::sin(phi);
            d[2] = z;
            origin = CollisionOrigin;
            ++depth;
        }
        else
        {
            for (int c = 0; c < 3; ++c)
                outColor[c] = weight[c] * sky[c];
            return;
        }
    }
}

// ===========================================================================
// laws group
// ===========================================================================

static int case_laws_survival_formulas(void)
{
    const double e2 = std::exp(-2.0);
    TASK_CHECK(std::abs(FlightSurvival(SurfaceOrigin, 1.0, 2.0) - 2.0 * e2) < 1e-12);
    TASK_CHECK(std::abs(FlightSurvival(CollisionOrigin, 1.0, 2.0) - 3.0 * e2) < 1e-12);
    TASK_CHECK(std::abs(FlightSurvival(SurfaceOrigin, 1.0, 0.0) - 1.0) < 1e-15);
    TASK_CHECK(std::abs(FlightSurvival(CollisionOrigin, 1.0, 0.0) - 1.0) < 1e-15);

    const double sigmas[] = {0.25, 1.0, 2.0, 7.5};
    const double dists[] = {0.0, 0.7, 1.3, 3.3};
    for (double s : sigmas)
        for (double d : dists)
        {
            TASK_CHECK(std::abs(FlightSurvival(SurfaceOrigin, s, d) - refSx(SurfaceOrigin, s * d)) < 1e-11);
            TASK_CHECK(std::abs(FlightSurvival(CollisionOrigin, s, d) - refSx(CollisionOrigin, s * d)) < 1e-11);
        }

    // Both survivals are strictly decreasing in d.
    for (int oi = 0; oi < 2; ++oi)
    {
        FlightOrigin o = (FlightOrigin)oi;
        double prev = 1.0;
        for (int i = 1; i <= 24; ++i)
        {
            const double v = FlightSurvival(o, 1.0, i * 0.5);
            TASK_CHECK(v <= prev + 1e-15);
            prev = v;
        }
    }
    std::puts("FLIGHT_LAWS survival formula checks done");
    return 0;
}

static int case_laws_quantile_cdf_roundtrip(void)
{
    const double k24 = 1.0 / (double)(1u << 24);
    const double us[] = {
        1e-7, k24, 2.0 * k24, 0.01, 0.1, 0.25, 0.5, 0.75, 0.9, 0.99,
        1.0 - 2.0 * k24, 1.0 - k24, 1.0 - 1e-7
    };
    for (int oi = 0; oi < 2; ++oi)
    {
        FlightOrigin o = (FlightOrigin)oi;
        for (double sigma : {0.5, 1.0, 3.0})
        {
            for (double u : us)
            {
                const double q = FlightQuantile(o, sigma, u);
                TASK_CHECK(std::isfinite(q) && q >= 0.0);
                const double cdf = 1.0 - FlightSurvival(o, sigma, q);
                TASK_CHECK(std::abs(cdf - u) <= 1e-10);
                TASK_CHECK(std::abs(q - refQuantile(o, sigma, u)) < 1e-8 * std::max(1.0, q));
            }
            // Fixed-seed sweep through the production RNG clamp range.
            uint32_t st = 0xABCDEF01u;
            for (int k = 0; k < 300; ++k)
            {
                const double u = FlightClampU((double)RandomFloat01(st));
                const double q = FlightQuantile(o, sigma, u);
                const double cdf = 1.0 - FlightSurvival(o, sigma, q);
                TASK_CHECK(std::isfinite(q) && q >= 0.0);
                TASK_CHECK(std::abs(cdf - u) <= 1e-10);
            }
        }
    }
    // The fixed API consumer's median sanity bounds.
    const double qc = FlightQuantile(CollisionOrigin, 1.0, 0.5);
    TASK_CHECK(qc > 1.0 && qc < 2.0);
    const double qu = FlightQuantile(SurfaceOrigin, 1.0, 0.5);
    TASK_CHECK(qu > 0.9 && qu < 1.6);
    std::printf("FLIGHT_LAWS quantile roundtrip ok qCollisionMedian=%.9f qSurfaceMedian=%.9f\n", qc, qu);
    return 0;
}

static int case_laws_distribution_integral_moments(void)
{
    for (int oi = 0; oi < 2; ++oi)
    {
        FlightOrigin o = (FlightOrigin)oi;
        for (double sigma : {1.0, 2.0})
        {
            // Independent quadrature of the density over the tail-truncated axis.
            const double D = 40.0 / sigma;
            const double mass = simpson([&](double d) { return refPdf(o, sigma, d); }, 0.0, D, 20000);
            TASK_CHECK(std::abs(mass - 1.0) < 1e-7);

            const double cdfDs[] = {0.5 / sigma, 1.0 / sigma, 2.0 / sigma, 4.0 / sigma};
            for (double d : cdfDs)
            {
                const double cdfInt = simpson([&](double x) { return refPdf(o, sigma, x); }, 0.0, d, 4000);
                const double cdfAna = 1.0 - FlightSurvival(o, sigma, d);
                TASK_CHECK(std::abs(cdfInt - cdfAna) < 1e-7);
            }

            const double meanInt = simpson([&](double d) { return d * refPdf(o, sigma, d); }, 0.0, D, 20000);
            const double meanAna = (o == CollisionOrigin) ? 2.0 / sigma : 1.5 / sigma;
            TASK_CHECK(std::abs(meanInt - meanAna) < 1e-5);

            const double m2Int = simpson([&](double d) { return d * d * refPdf(o, sigma, d); }, 0.0, D, 20000);
            const double m2Ana = (o == CollisionOrigin) ? 6.0 / (sigma * sigma) : 4.0 / (sigma * sigma);
            TASK_CHECK(std::abs(m2Int - m2Ana) < 1e-4);

            std::printf("FLIGHT_LAWS integral origin=%d sigma=%.1f mass=%.10f mean=%.6f(ana %.6f) m2=%.6f(ana %.6f)\n",
                        (int)o, sigma, mass, meanInt, meanAna, m2Int, m2Ana);
        }
    }
    return 0;
}

static int case_laws_config_validation(void)
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();

    TASK_CHECK(throwsInvalidArg([&] { FlightSurvival(SurfaceOrigin, 0.0, 1.0); }));
    TASK_CHECK(throwsInvalidArg([&] { FlightSurvival(SurfaceOrigin, -1.0, 1.0); }));
    TASK_CHECK(throwsInvalidArg([&] { FlightSurvival(SurfaceOrigin, nan, 1.0); }));
    TASK_CHECK(throwsInvalidArg([&] { FlightSurvival(SurfaceOrigin, inf, 1.0); }));
    TASK_CHECK(throwsInvalidArg([&] { FlightSurvival(CollisionOrigin, 1.0, -0.1); }));
    TASK_CHECK(throwsInvalidArg([&] { FlightSurvival(CollisionOrigin, 1.0, nan); }));

    TASK_CHECK(throwsInvalidArg([&] { FlightQuantile(SurfaceOrigin, 1.0, 0.0); }));
    TASK_CHECK(throwsInvalidArg([&] { FlightQuantile(SurfaceOrigin, 1.0, 1.0); }));
    TASK_CHECK(throwsInvalidArg([&] { FlightQuantile(SurfaceOrigin, 1.0, -0.2); }));
    TASK_CHECK(throwsInvalidArg([&] { FlightQuantile(SurfaceOrigin, 1.0, 1.2); }));
    TASK_CHECK(throwsInvalidArg([&] { FlightQuantile(SurfaceOrigin, 0.0, 0.5); }));
    TASK_CHECK(throwsInvalidArg([&] { FlightQuantile(SurfaceOrigin, nan, 0.5); }));
    TASK_CHECK(throwsInvalidArg([&] { FlightQuantile(SurfaceOrigin, 1.0, nan); }));

    // A valid install.
    std::vector<FlightBox> oneBox{ makeBox(0, 0, 0, 1, 1, 1) };
    TASK_CHECK(ConfigureFlight(2.0, float3(0.5f, 0.5f, 0.5f), oneBox));
    TASK_CHECK(FlightConfigEnabled());
    TASK_CHECK(std::abs(FlightConfigSigma() - 2.0) < 1e-15);
    TASK_CHECK(FlightConfigBoxCount() == 1);

    // Every illegal configuration is rejected and leaves the old state intact.
    TASK_CHECK(!ConfigureFlight(0.0, float3(0.5f), std::vector<FlightBox>{}));
    TASK_CHECK(!ConfigureFlight(-3.0, float3(0.5f), std::vector<FlightBox>{}));
    TASK_CHECK(!ConfigureFlight(inf, float3(0.5f), std::vector<FlightBox>{}));
    TASK_CHECK(!ConfigureFlight(nan, float3(0.5f), std::vector<FlightBox>{}));
    TASK_CHECK(!ConfigureFlight(2.0, float3(1.5f, 0.0f, 0.0f), std::vector<FlightBox>{}));
    TASK_CHECK(!ConfigureFlight(2.0, float3(0.0f, -0.1f, 0.0f), std::vector<FlightBox>{}));
    TASK_CHECK(!ConfigureFlight(2.0, float3(nan, 0.5, 0.5), std::vector<FlightBox>{}));
    std::vector<FlightBox> inverted{ makeBox(1, 0, 0, 0, 1, 1) };
    TASK_CHECK(!ConfigureFlight(2.0, float3(0.5f), inverted));
    std::vector<FlightBox> nonFiniteBox{ FlightBox{ float3(0, 0, 0), float3(inf, 1, 1) } };
    TASK_CHECK(!ConfigureFlight(2.0, float3(0.5f), nonFiniteBox));
    TASK_CHECK(FlightConfigEnabled());
    TASK_CHECK(std::abs(FlightConfigSigma() - 2.0) < 1e-15);
    TASK_CHECK(FlightConfigBoxCount() == 1);

    // Empty list is valid and means disabled.
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f, 0.5f, 0.5f), std::vector<FlightBox>{}));
    TASK_CHECK(!FlightConfigEnabled());
    TASK_CHECK(FlightConfigBoxCount() == 0);
    return 0;
}

// ===========================================================================
// segments group
// ===========================================================================

static int case_segments_single_chord_and_inside(void)
{
    const std::vector<FlightBox> boxA{ makeBox(0, -1, -1, 4, 1, 1) };
    std::vector<FlightSegment> segs;

    double total = FlightBuildUnionFor(boxA, Ray(float3(-2, 0, 0), float3(1, 0, 0)), 1.0e7, &segs);
    TASK_CHECK(segs.size() == 1);
    TASK_CHECK(std::abs(segs[0].t0 - 2.0) < 1e-9);
    TASK_CHECK(std::abs(segs[0].t1 - 6.0) < 1e-9);
    TASK_CHECK(std::abs(total - 4.0) < 1e-9);

    total = FlightBuildUnionFor(boxA, Ray(float3(1, 0, 0), float3(1, 0, 0)), 1.0e7, &segs);
    TASK_CHECK(segs.size() == 1);
    TASK_CHECK(std::abs(segs[0].t0 - 0.0) < 1e-9); // start inside the box
    TASK_CHECK(std::abs(segs[0].t1 - 3.0) < 1e-9);
    TASK_CHECK(std::abs(total - 3.0) < 1e-9);

    // Endpoint clipping: tEnd cuts the segment.
    total = FlightBuildUnionFor(boxA, Ray(float3(-2, 0, 0), float3(1, 0, 0)), 3.0, &segs);
    TASK_CHECK(segs.size() == 1);
    TASK_CHECK(std::abs(segs[0].t0 - 2.0) < 1e-9);
    TASK_CHECK(std::abs(segs[0].t1 - 3.0) < 1e-9);
    TASK_CHECK(std::abs(total - 1.0) < 1e-9);
    return 0;
}

static int case_segments_parallel_and_boundary(void)
{
    const std::vector<FlightBox> boxA{ makeBox(0, -1, -1, 4, 1, 1) };
    std::vector<FlightSegment> segs;

    // Ray along +Y starting on the x=0 face and inside the y/z slabs.
    double total = FlightBuildUnionFor(boxA, Ray(float3(0, 0, 0), float3(0, 1, 0)), 1e7, &segs);
    TASK_CHECK(segs.size() == 1);
    TASK_CHECK(std::abs(segs[0].t0) < 1e-9 && std::abs(segs[0].t1 - 1.0) < 1e-9);
    TASK_CHECK(std::abs(total - 1.0) < 1e-9);

    // Parallel to the x faces but outside the slab: no intersection.
    total = FlightBuildUnionFor(boxA, Ray(float3(5, 0, 0), float3(0, 1, 0)), 1e7, &segs);
    TASK_CHECK(segs.empty() && total == 0.0);

    // Ray along +Z lying exactly on the x=0 boundary plane.
    total = FlightBuildUnionFor(boxA, Ray(float3(0, 0, 0), float3(0, 0, 1)), 1e7, &segs);
    TASK_CHECK(segs.size() == 1);
    TASK_CHECK(std::abs(segs[0].t1 - 1.0) < 1e-9);

    // Ray along +X on the y=1 upper face.
    total = FlightBuildUnionFor(boxA, Ray(float3(-2, 1, 0), float3(1, 0, 0)), 1e7, &segs);
    TASK_CHECK(segs.size() == 1);
    TASK_CHECK(std::abs(segs[0].t0 - 2.0) < 1e-9 && std::abs(segs[0].t1 - 6.0) < 1e-9);

    // Ray exactly on a box edge (x=0,y=0) travelling +X.
    total = FlightBuildUnionFor(boxA, Ray(float3(0, 0, 0), float3(1, 0, 0)), 1e7, &segs);
    TASK_CHECK(segs.size() == 1);
    TASK_CHECK(std::abs(segs[0].t0) < 1e-9 && std::abs(segs[0].t1 - 4.0) < 1e-9);
    return 0;
}

static int case_segments_reverse_and_ordering(void)
{
    const std::vector<FlightBox> boxes{ makeBox(0, -2, -2, 1, 2, 2), makeBox(3, -2, -2, 4, 2, 2) };
    std::vector<FlightSegment> segs;

    double total = FlightBuildUnionFor(boxes, Ray(float3(6, 0, 0), float3(-1, 0, 0)), 1e7, &segs);
    TASK_CHECK(segs.size() == 2);
    // Reverse ray visits the x=3..4 box first (t=2..3) then x=0..1 (t=5..6).
    TASK_CHECK(std::abs(segs[0].t0 - 2.0) < 1e-9 && std::abs(segs[0].t1 - 3.0) < 1e-9);
    TASK_CHECK(std::abs(segs[1].t0 - 5.0) < 1e-9 && std::abs(segs[1].t1 - 6.0) < 1e-9);
    TASK_CHECK(std::abs(total - 2.0) < 1e-9);

    // Input order shuffled: output stays ordered.
    const std::vector<FlightBox> shuffled{ makeBox(3, -2, -2, 4, 2, 2), makeBox(0, -2, -2, 1, 2, 2) };
    FlightBuildUnionFor(shuffled, Ray(float3(-1, 0, 0), float3(1, 0, 0)), 1e7, &segs);
    TASK_CHECK(segs.size() == 2);
    TASK_CHECK(segs[0].t0 < segs[1].t0);
    TASK_CHECK(std::abs(segs[0].t0 - 1.0) < 1e-9 && std::abs(segs[1].t0 - 4.0) < 1e-9);
    return 0;
}

static int case_segments_two_boxes_same_freepath(void)
{
    // Two separated boxes along +X: A x in [0,1] (ray t in [1,2]),
    // B x in [3,4] (ray t in [4,5]); vacuum gap t in (2,4) must not count.
    const std::vector<FlightBox> boxes{ makeBox(0, -2, -2, 1, 2, 2), makeBox(3, -2, -2, 4, 2, 2) };
    TASK_CHECK(ConfigureFlight(1.0, float3(1, 1, 1), boxes));
    const Ray r(float3(-1, 0, 0), float3(1, 0, 0));

    std::vector<FlightSegment> plan;
    const double total = FlightBuildUnion(r, 1e7, &plan);
    TASK_CHECK(plan.size() == 2);
    TASK_CHECK(std::abs(plan[0].t0 - 1.0) < 1e-9 && std::abs(plan[0].t1 - 2.0) < 1e-9);
    TASK_CHECK(std::abs(plan[1].t0 - 4.0) < 1e-9 && std::abs(plan[1].t1 - 5.0) < 1e-9);
    TASK_CHECK(std::abs(total - 2.0) < 1e-9);

    // Choose u so the CollisionOrigin free path is exactly L = 1.5 medium
    // units.  The single sample is carried across box A (1 unit), the vacuum
    // gap is paused, and the remaining 0.5 lands in box B at t = 4.5.
    const double u15 = 1.0 - refSx(CollisionOrigin, 1.5);
    const FlightStep st = FlightStepForU(r, 1e7, CollisionOrigin, u15, nullptr);
    TASK_CHECK(st.volumeCollision);
    TASK_CHECK(std::abs(st.freePath - 1.5) < 1e-9);
    TASK_CHECK(st.collisionSegment == 1);
    TASK_CHECK(std::abs(st.mediumUsed - 1.5) < 1e-9);
    TASK_CHECK(std::abs(st.t - 4.5) <= 2e-5);
    const float3 p = r.pointAt((float)st.t);
    TASK_CHECK(std::abs(p.getX() - 3.5f) <= 2e-5f);
    TASK_CHECK(std::abs(p.getY()) <= 2e-5f && std::abs(p.getZ()) <= 2e-5f);

    // L exactly equal to the total union length lands on the far boundary of
    // box B (t = 5); it is still a committed boundary collision here because
    // the endpoint is the sky far plane, not an entity at t = 5.
    const double u2 = 1.0 - refSx(CollisionOrigin, 2.0);
    const FlightStep st2 = FlightStepForU(r, 1e7, CollisionOrigin, u2, nullptr);
    TASK_CHECK(st2.volumeCollision);
    TASK_CHECK(std::abs(st2.t - 5.0) <= 2e-5);
    TASK_CHECK(st2.collisionSegment == 1);

    // The same carried-budget rule for the SurfaceOrigin law.
    const double us = 1.0 - refSx(SurfaceOrigin, 1.25);
    const FlightStep st3 = FlightStepForU(r, 1e7, SurfaceOrigin, us, nullptr);
    TASK_CHECK(st3.volumeCollision);
    TASK_CHECK(std::abs(st3.freePath - 1.25) < 1e-9);
    TASK_CHECK(std::abs(st3.t - (4.0 + 0.25)) <= 2e-5); // 1 consumed in A, .25 in B
    return 0;
}

static int case_segments_overlap_dedup(void)
{
    // Overlapping boxes A x[0,3], B x[2,5] union to [0,5] -> ray t [1,6],
    // length 5, counted once (the naive per-box sum would be 6).
    const std::vector<FlightBox> overlap{ makeBox(0, -2, -2, 3, 2, 2), makeBox(2, -2, -2, 5, 2, 2) };
    std::vector<FlightSegment> segs;
    double total = FlightBuildUnionFor(overlap, Ray(float3(-1, 0, 0), float3(1, 0, 0)), 1e7, &segs);
    TASK_CHECK(segs.size() == 1);
    TASK_CHECK(std::abs(segs[0].t0 - 1.0) < 1e-9);
    TASK_CHECK(std::abs(segs[0].t1 - 6.0) < 1e-9);
    TASK_CHECK(std::abs(total - 5.0) < 1e-9);

    // One box fully contained in another: the outer box x[0,5] gives the
    // ray O=(-1)+X the interval t in [1,6], length 5, counted once.
    const std::vector<FlightBox> contained{ makeBox(0, -2, -2, 5, 2, 2), makeBox(1, -1, -1, 2, 1, 1) };
    total = FlightBuildUnionFor(contained, Ray(float3(-1, 0, 0), float3(1, 0, 0)), 1e7, &segs);
    TASK_CHECK(segs.size() == 1);
    TASK_CHECK(std::abs(segs[0].t0 - 1.0) < 1e-9);
    TASK_CHECK(std::abs(segs[0].t1 - 6.0) < 1e-9);
    TASK_CHECK(std::abs(total - 5.0) < 1e-9);

    // Triple chain with partial overlaps still yields one interval.
    const std::vector<FlightBox> triple{
        makeBox(0, -2, -2, 2, 2, 2),
        makeBox(1, -2, -2, 3, 2, 2),
        makeBox(2, -2, -2, 5, 2, 2)
    };
    total = FlightBuildUnionFor(triple, Ray(float3(-1, 0, 0), float3(1, 0, 0)), 1e7, &segs);
    TASK_CHECK(segs.size() == 1);
    TASK_CHECK(std::abs(segs[0].t1 - 6.0) < 1e-9);
    TASK_CHECK(std::abs(total - 5.0) < 1e-9);
    return 0;
}

static int case_segments_entity_tie_priority(void)
{
    // Box x[0,2] gives the ray O=(-1,0,0)+X the medium segment t in [1,3].
    // The entity surface is at tEnd = 3 (same world course as the box exit).
    TASK_CHECK(ConfigureFlight(1.0, float3(1, 1, 1),
                              std::vector<FlightBox>{ makeBox(0, -1, -1, 2, 1, 1) }));
    const Ray r(float3(-1, 0, 0), float3(1, 0, 0));
    const double tEnd = 3.0;

    TASK_CHECK(FlightEndpointWins(3.0, 3.0));
    TASK_CHECK(FlightEndpointWins(3.0 + 5.0e-6, 3.0));
    TASK_CHECK(!FlightEndpointWins(3.0 - 1.0e-3, 3.0));

    // Sampled free path exactly equal to the medium length to the entity:
    // the collision and entity are on the same course -> entity priority.
    const double uTie = 1.0 - refSx(SurfaceOrigin, 2.0);
    const FlightStep tie = FlightStepForU(r, tEnd, SurfaceOrigin, uTie, nullptr);
    TASK_CHECK(!tie.volumeCollision);
    TASK_CHECK(std::abs(tie.t - tEnd) < 1e-12);

    // A free path visibly shorter than the medium reach commits the collision.
    const double uShort = 1.0 - refSx(SurfaceOrigin, 1.999);
    const FlightStep shortStep = FlightStepForU(r, tEnd, SurfaceOrigin, uShort, nullptr);
    TASK_CHECK(shortStep.volumeCollision);
    TASK_CHECK(shortStep.t < tEnd - 1.0e-6);
    TASK_CHECK(shortStep.t > tEnd - 2.0);
    return 0;
}

// ===========================================================================
// transport group (real production Trace)
// ===========================================================================

static int case_transport_disabled_draw_parity(void)
{
    // Same setup as task_support/baseline.cpp (16x12, 4 samples/pixel,
    // flags=0) with the flight explicitly disabled: the integrated
    // TraceRowJob/DrawTest must keep the original ray count and image sum.
    InitializeTest();
    const int w = 16, h = 12;
    std::vector<float> image((size_t)w * h * 4, 0.0f);
    UpdateTest(0, 0, w, h, 0);
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f, 0.5f, 0.5f), std::vector<FlightBox>{}));
    int rays = 0;
    DrawTest(0, 0, w, h, image.data(), rays, 0);
    ShutdownTest();

    double sum = 0.0;
    for (int i = 0; i < w * h; ++i)
        for (int c = 0; c < 3; ++c)
        {
            const float v = image[(size_t)4 * i + c];
            TASK_CHECK(std::isfinite(v) && v >= 0.0f);
            sum += v;
        }
    std::printf("FLIGHT_DISABLED_DRAW pixels=%d rays=%d linear_sum=%.9f (baseline rays=3830 sum=630.087393368)\n",
                w * h, rays, sum);
    TASK_CHECK(rays == 3830);
    TASK_CHECK(std::abs(sum - 630.087393368) < 1e-3);

    std::ofstream f = openArtifact("disabled_cpu_draw_16x12.txt");
    TASK_CHECK(f.is_open());
    f << "# flight disabled (empty ConfigureFlight) DrawTest " << w << "x" << h
      << " flags=0 samples=4\n";
    f << "# rays=" << rays << " linear_sum=" << std::setprecision(12) << sum << "\n";
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const float* px = &image[(size_t)(y * w + x) * 4];
            f << x << ' ' << y << ' ' << std::setprecision(9)
              << px[0] << ' ' << px[1] << ' ' << px[2] << ' ' << px[3] << '\n';
        }
    f.close();
    return 0;
}

static int case_transport_enabled_draw_threaded(void)
{
    // Exercise TraceRowJob + enkiTS with the flight enabled and a shared
    // read-only configuration (one box wrapping the default scene).
    InitializeTest();
    const int w = 8, h = 8;
    std::vector<float> image((size_t)w * h * 4, 0.0f);
    UpdateTest(0, 0, w, h, 0);
    std::vector<FlightBox> boxes{ makeBox(-6, -6, -6, 6, 6, 6), makeBox(8, -2, -2, 10, 2, 2) };
    TASK_CHECK(ConfigureFlight(1.5, float3(0.7f, 0.8f, 0.9f), boxes));
    int rays = 0;
    DrawTest(0, 0, w, h, image.data(), rays, 0);
    ShutdownTest();

    double sum = 0.0;
    for (size_t i = 0; i < image.size(); ++i)
    {
        TASK_CHECK(std::isfinite(image[i]) && image[i] >= 0.0f);
        if ((i % 4) < 3)
            sum += image[i];
    }
    std::printf("FLIGHT_ENABLED_DRAW_THREADED pixels=%d rays=%d linear_sum=%.6f\n", w * h, rays, sum);
    TASK_CHECK(rays >= w * h * 4);
    TASK_CHECK(sum > 0.0);

    std::ofstream f = openArtifact("enabled_cpu_draw_8x8.txt");
    TASK_CHECK(f.is_open());
    f << "# flight enabled threaded DrawTest " << w << "x" << h
      << " sigma=1.5 albedo=(.7,.8,.9) boxes=2\nrays=" << rays
      << " linear_sum=" << std::setprecision(10) << sum << "\n";
    f.close();
    return 0;
}

static int case_transport_absorption_analytic(void)
{
    FlightSceneGuard guard(8, 8);
    FlightSetConstantSky(1);
    const double sigma = 1.0;
    const double dChord = 2.0; // ray (-2,0,0)->+X crosses box x[0,2]
    TASK_CHECK(ConfigureFlight(sigma, float3(0.0f, 0.0f, 0.0f),
                               std::vector<FlightBox>{ makeBox(0, -1, -1, 2, 1, 1) }));
    const Ray ray(float3(-2, 0, 0), float3(1, 0, 0));
    const double analytic = FlightSurvival(SurfaceOrigin, sigma, dChord); // Su(2)

    // Deterministic fixed-seed real Trace ensemble.  With albedo zero every
    // committed collision contributes exactly zero; otherwise the constant
    // sky (0.15,0.21,0.3) is reached.  The ensemble mean is the analytic
    // pure-absorption transmission Su(d).
    const int N = 4000;
    int passReal = 0;
    double ratioSum = 0.0;
    int exactChecks = 0;
    for (int i = 0; i < N; ++i)
    {
        uint32_t predictedState = seededState(i, 0x51A7u);
        uint32_t copy = predictedState;
        const float raw = RandomFloat01(copy);
        const double uPred = FlightClampU((double)raw);
        const double lPred = refQuantile(SurfaceOrigin, sigma, uPred);
        const bool predictedPass = lPred > dChord;
        if (std::abs(lPred - dChord) > 1e-9)
        {
            ++exactChecks;
        }

        uint32_t st = predictedState;
        int rays = 0;
        const float3 c = TraceFlight(ray, st, rays);
        TASK_CHECK(rays >= 1);
        const double y = (double)c.getY();
        TASK_CHECK(std::isfinite(y) && y >= 0.0);
        const bool bright = y > 0.1;
        const bool black = y < 1e-4;
        TASK_CHECK(bright || black);
        if (std::abs(lPred - dChord) > 1e-9)
            TASK_CHECK(bright == predictedPass); // exact per-sample RNG/law wiring
        if (bright)
        {
            ++passReal;
            ratioSum += y / 0.21;
        }
    }
    const double pReal = (double)passReal / N;
    const double meanReal = ratioSum / N;
    const double seAna = std::sqrt(analytic * (1.0 - analytic) / N);
    std::printf("FLIGHT_REF absorption REAL n=%d pass=%.6f meanRatio=%.6f analytic_Su2=%.7f se=%.6f z=%.2f exactWiring=%d\n",
                N, pReal, meanReal, analytic, seAna, (pReal - analytic) / seAna, exactChecks);
    TASK_CHECK(exactChecks > N - 10);
    TASK_CHECK(std::abs(pReal - analytic) < 5.0 * seAna + 0.01);

    // Independent mt19937 random-flight reference (own stream + inversion).
    std::mt19937_64 rng(0xF17E20261205ULL);
    std::uniform_real_distribution<double> uni(0.0, 1.0);
    const int Nr = 20000;
    int passRef = 0;
    for (int i = 0; i < Nr; ++i)
    {
        const double u = FlightClampU(uni(rng));
        const double L = refQuantile(SurfaceOrigin, sigma, u);
        if (L > dChord)
            ++passRef;
    }
    const double pRef = (double)passRef / Nr;
    const double seRef = std::sqrt(pRef * (1.0 - pRef) / Nr);
    std::printf("FLIGHT_REF absorption INDEPENDENT n=%d mean=%.6f analytic=%.7f se=%.6f err_sigma=%.2f\n",
                Nr, pRef, analytic, seRef, (pRef - analytic) / seRef);
    TASK_CHECK(std::abs(pRef - analytic) < 4.0 * seRef);
    TASK_CHECK(std::abs(pReal - pRef) < 5.0 * std::sqrt(pReal * (1 - pReal) / N + pRef * (1 - pRef) / Nr));

    std::ofstream f = openArtifact("absorption_ensemble.txt");
    f << "# Pure absorption (albedo=0) single box chord d=" << dChord << " sigma=" << sigma << "\n";
    f << "law=SurfaceOrigin analytic_Su(d)=" << std::setprecision(12) << analytic << "\n";
    f << "real_trace_n=" << N << " pass_fraction=" << pReal << " mean_ratio=" << meanReal << "\n";
    f << "independent_mt_n=" << Nr << " mean=" << pRef << "\n";
    f << "real_z_vs_analytic=" << (pReal - analytic) / seAna << "\n";
    f.close();
    return 0;
}

static int case_transport_surface_vs_collision_laws(void)
{
    FlightSceneGuard guard(8, 8);
    FlightSetConstantSky(1);
    const double sigma = 1.0;
    const double d = 2.0; // ray starts on the x=0 face, chord to x=2
    TASK_CHECK(ConfigureFlight(sigma, float3(0.0f, 0.0f, 0.0f),
                               std::vector<FlightBox>{ makeBox(0, -1, -1, 2, 1, 1) }));
    const Ray ray(float3(0, 0, 0), float3(1, 0, 0));

    const int N = 3000;
    double pSurface = 0.0, pCollision = 0.0;
    for (int variant = 0; variant < 2; ++variant)
    {
        const FlightOrigin origin = variant == 0 ? SurfaceOrigin : CollisionOrigin;
        const uint32_t salt = variant == 0 ? 0x1111u : 0x2222u;
        int pass = 0;
        for (int i = 0; i < N; ++i)
        {
            uint32_t st = seededState(i, salt);
            int rays = 0;
            const float3 c = TraceFlightAs(ray, origin, st, rays, nullptr);
            TASK_CHECK(rays >= 1);
            if (c.getY() > 0.1)
                ++pass;
        }
        const double p = (double)pass / N;
        if (origin == SurfaceOrigin)
            pSurface = p;
        else
            pCollision = p;
        const double ana = FlightSurvival(origin, sigma, d);
        const double se = std::sqrt(ana * (1 - ana) / N);
        std::printf("FLIGHT_REF lawstart origin=%d n=%d pass=%.6f analytic=%.7f se=%.6f z=%.2f\n",
                    (int)origin, N, p, ana, se, (p - ana) / se);
        TASK_CHECK(std::abs(p - ana) < 5.0 * se + 0.01);
    }
    // At d=2 the collision-start survival Sc(2)=0.406 is clearly above the
    // surface-start Su(2)=0.271: the two laws are genuinely different.
    TASK_CHECK(pCollision - pSurface > 0.07);

    // The trajectory report records the real start origin of each entry.
    FlightTraceReport repC, repS;
    uint32_t stC = 777, stS = 888;
    int raysC = 0, raysS = 0;
    TraceFlightAs(ray, CollisionOrigin, stC, raysC, &repC);
    TraceFlightAs(ray, SurfaceOrigin, stS, raysS, &repS);
    TASK_CHECK(!repC.events.empty() && repC.events[0].startOrigin == CollisionOrigin);
    TASK_CHECK(!repS.events.empty() && repS.events[0].startOrigin == SurfaceOrigin);
    return 0;
}

static int case_transport_multi_scatter_constant_sky(void)
{
    FlightSceneGuard guard(8, 8);
    FlightSetConstantSky(1);
    const double sigma = 1.0;
    const double albedo[3] = {0.6, 0.6, 0.6};
    const double sky[3] = {0.15, 0.21, 0.30};
    TASK_CHECK(ConfigureFlight(sigma, float3(0.6f, 0.6f, 0.6f),
                               std::vector<FlightBox>{ makeBox(-2, -2, -2, 2, 2, 2) }));
    const Ray ray(float3(0, 0, 0), float3(1, 0, 0));

    // Real production Trace ensemble.
    const int N = 1200;
    double mean[3] = {0, 0, 0};
    double varAcc[3] = {0, 0, 0};
    int collisionStartSeen = 0;
    for (int i = 0; i < N; ++i)
    {
        uint32_t st = seededState(i, 0xBEEFu);
        int rays = 0;
        FlightTraceReport rep;
        const float3 c = TraceFlightRecorded(ray, st, rays, rep);
        TASK_CHECK(std::isfinite(c.getX()) && std::isfinite(c.getY()) && std::isfinite(c.getZ()));
        TASK_CHECK(c.getX() >= 0 && c.getY() >= 0 && c.getZ() >= 0);
        for (int ch = 0; ch < 3; ++ch)
        {
            const double v = ch == 0 ? c.getX() : ch == 1 ? c.getY() : c.getZ();
            mean[ch] += v;
            varAcc[ch] += v * v;
        }
        for (const FlightEventRecord& e : rep.events)
            if (e.startOrigin == CollisionOrigin)
                ++collisionStartSeen;
    }
    for (int ch = 0; ch < 3; ++ch)
        mean[ch] /= N;
    double seReal[3];
    for (int ch = 0; ch < 3; ++ch)
    {
        const double variance = std::max(0.0, varAcc[ch] / N - mean[ch] * mean[ch]);
        seReal[ch] = std::sqrt(variance / N);
    }
    TASK_CHECK(collisionStartSeen > 0); // real paths perform multiple isotropic scatters

    // Independent reference ensemble.
    std::mt19937_64 rng(0xCAFEBABE12345678ULL);
    const int Nr = 8000;
    double refMean[3] = {0, 0, 0};
    double refSq[3] = {0, 0, 0};
    int totalCollisions = 0;
    for (int i = 0; i < Nr; ++i)
    {
        double col[3] = {0, 0, 0};
        int cc = 0;
        refMultiScatterWalk(rng, sigma, albedo, sky, 10, col, cc);
        totalCollisions += cc;
        for (int ch = 0; ch < 3; ++ch)
        {
            refMean[ch] += col[ch];
            refSq[ch] += col[ch] * col[ch];
        }
    }
    for (int ch = 0; ch < 3; ++ch)
        refMean[ch] /= Nr;
    double seRef[3];
    for (int ch = 0; ch < 3; ++ch)
    {
        const double variance = std::max(0.0, refSq[ch] / Nr - refMean[ch] * refMean[ch]);
        seRef[ch] = std::sqrt(variance / Nr);
    }
    std::printf("FLIGHT_REF multiscatter REAL mean=(%.5f,%.5f,%.5f) se=(%.5f,%.5f,%.5f)\n",
                mean[0], mean[1], mean[2], seReal[0], seReal[1], seReal[2]);
    std::printf("FLIGHT_REF multiscatter INDEP mean=(%.5f,%.5f,%.5f) se=(%.5f,%.5f,%.5f) avgCollisions=%.3f\n",
                refMean[0], refMean[1], refMean[2], seRef[0], seRef[1], seRef[2],
                (double)totalCollisions / Nr);
    for (int ch = 0; ch < 3; ++ch)
    {
        const double combinedSE = std::sqrt(seReal[ch] * seReal[ch] + seRef[ch] * seRef[ch]);
        TASK_CHECK(std::abs(mean[ch] - refMean[ch]) < 5.0 * combinedSE + 0.005);
    }
    TASK_CHECK(mean[1] > 0.01); // multiple scattering yields visible signal

    std::ofstream f = openArtifact("multiscatter_means.txt");
    f << "# constant sky (0.15,0.21,0.30), one box [-2,2]^3, sigma=1, albedo=.6, depth cap 10\n";
    f << "real_n=" << N << " mean=" << std::setprecision(9)
      << mean[0] << ' ' << mean[1] << ' ' << mean[2] << "\n";
    f << "independent_n=" << Nr << " mean=" << refMean[0] << ' ' << refMean[1] << ' ' << refMean[2]
      << " avg_collisions=" << (double)totalCollisions / Nr << "\n";
    f.close();
    return 0;
}

static int case_transport_depth_cutoff(void)
{
    FlightSceneGuard guard(8, 8);
    FlightSetConstantSky(1);
    // Huge box + large sigma: every clamped free path is far shorter than the
    // distance to any box face, so every segment commits a volume collision and
    // the chain reaches the depth endpoint before escaping.
    TASK_CHECK(ConfigureFlight(100.0, float3(0.8f, 0.2f, 0.2f),
                               std::vector<FlightBox>{ makeBox(-100, -100, -100, 100, 100, 100) }));
    const Ray ray(float3(0, 0, 0), float3(1, 0, 0));

    uint32_t st = 20261205u;
    int rays = 0;
    FlightTraceReport rep;
    const float3 c = TraceFlightRecorded(ray, st, rays, rep);

    std::printf("FLIGHT_DEPTH_CUTOFF color=(%.6f,%.6f,%.6f) rays=%d starts=%d collisions=%d events=%zu\n",
                c.getX(), c.getY(), c.getZ(), rays, rep.starts, rep.volumeCollisions, rep.events.size());
    TASK_CHECK(c.getX() == 0.0f && c.getY() == 0.0f && c.getZ() == 0.0f);
    TASK_CHECK(rays == 11); // depths 0..10, one production ray count per Trace call
    TASK_CHECK(rep.starts == 11);
    TASK_CHECK(rep.events.size() == 11);
    TASK_CHECK(rep.volumeCollisions == 11);
    TASK_CHECK(rep.endpoints == 0);
    TASK_CHECK(rep.events[0].startOrigin == SurfaceOrigin);
    for (int i = 1; i < 11; ++i)
    {
        TASK_CHECK(rep.events[i].startOrigin == CollisionOrigin);
        TASK_CHECK(rep.events[i].kind == 1);
        TASK_CHECK(rep.events[i].freePath < 1.0); // sigma=100 keeps L tiny
    }
    return 0;
}

// Controlled light scene: receiver Lambert sphere at origin and one emissive
// sphere up-right; a thin box crosses the receiver->light shadow corridor.
static const FlightTestSphereDesc kLightScene[2] = {
    // cx cy cz radius type        albedo rgb            emissive rgb       rough ri
    { 0.0f, 0.0f, 0.0f, 0.5f, 0,   0.8f, 0.8f, 0.8f,   0.0f, 0.0f, 0.0f,  0.0f, 0.0f },
    { 2.5f, 2.5f, 0.0f, 0.5f, 0,   0.8f, 0.8f, 0.8f,   40.0f, 80.0f, 160.0f, 0.0f, 0.0f },
};
static const FlightBox kLightCorridorBox = makeBox(0.2f, 0.9f, -1.2f, 2.2f, 2.0f, 1.2f);

static int case_transport_light_surface_su_exact(void)
{
    FlightSceneGuard guard(8, 8);
    FlightTestSceneInstall(kLightScene, 2, 8, 8);
    FlightSetConstantSky(1);
    const double sigma = 0.1;
    TASK_CHECK(ConfigureFlight(sigma, float3(1, 1, 1), std::vector<FlightBox>{ kLightCorridorBox }));

    const float3 pos(0.0f, 0.5f, 0.0f);   // top of the receiver sphere
    const float3 normal(0.0f, 1.0f, 0.0f);
    const float3 incoming(0.0f, -1.0f, 0.0f); // camera ray direction (from above)
    const float3 brdf(0.8f, 0.8f, 0.8f);
    const float3 emissive(40.0f, 80.0f, 160.0f);

    for (int k = 0; k < 8; ++k)
    {
        const uint32_t seed = 0xC0FFEEu ^ (uint32_t)k * 0x9E3779B9u;
        // Independent replication of the production light sampling RNG + math.
        uint32_t copy = seed;
        const float eps1 = RandomFloat01(copy);
        const float eps2 = RandomFloat01(copy);
        const float3 sc(2.5f, 2.5f, 0.0f);
        const float radius = 0.5f;
        const float3 sw = normalize(sc - pos);
        const float3 su = normalize(cross(fabs(sw.getX()) > 0.01f ? float3(0, 1, 0) : float3(1, 0, 0), sw));
        const float3 sv = cross(sw, su);
        const float cosAMax = sqrtf(1.0f - radius * radius / sqLength(pos - sc));
        const float cosA = 1.0f - eps1 + eps1 * cosAMax;
        const float sinA = sqrtf(1.0f - cosA * cosA);
        const float phi = 2.0f * kPI * eps2;
        const float3 l = su * (cosf(phi) * sinA) + sv * (sinf(phi) * sinA) + sw * cosA;

        Hit lightHit;
        int hitID = -1;
        const bool hit = FlightTestHitWorld(Ray(pos, l), 0.001f, 1.0e7f, lightHit, hitID);
        TASK_CHECK(hit && hitID == 1); // sampled cap direction reaches the light
        const double dMed = FlightUnionLength(Ray(pos, l), (double)lightHit.t);
        TASK_CHECK(dMed > 0.5); // the corridor box really is on the shadow segment
        const double trans = FlightSurvival(SurfaceOrigin, sigma, dMed);
        TASK_CHECK(trans > 0.8 && trans < 0.95);

        const float omega = 2.0f * kPI * (1.0f - cosAMax);
        const float3 nl = dot(normal, incoming) < 0.0f ? normal : -normal;
        const float geo = std::max(0.0f, dot(l, nl)) * omega / kPI;
        const float3 expected0 = (brdf * emissive) * geo;
        const float3 expected = expected0 * (float)trans;

        uint32_t runState = seed;
        int rays = 0;
        const float3 got = FlightTestSphereLight(pos, normal, incoming, SurfaceOrigin, brdf, runState, rays);
        TASK_CHECK(rays >= 1);
        const float tol = 1e-4f * std::max(1.0f, std::max(std::abs(expected.getX()),
                                        std::max(std::abs(expected.getY()), std::abs(expected.getZ()))));
        TASK_CHECK(std::abs(got.getX() - expected.getX()) <= tol + 1e-6f);
        TASK_CHECK(std::abs(got.getY() - expected.getY()) <= tol + 1e-6f);
        TASK_CHECK(std::abs(got.getZ() - expected.getZ()) <= tol + 1e-6f);
        if (k == 0)
            std::printf("FLIGHT_LIGHT surface-Su exact dMed=%.6f T=%.7f expected=(%.5f,%.5f,%.5f) got=(%.5f,%.5f,%.5f)\n",
                        dMed, trans, expected.getX(), expected.getY(), expected.getZ(),
                        got.getX(), got.getY(), got.getZ());
    }
    return 0;
}

static int case_transport_light_volume_sc_phase(void)
{
    FlightSceneGuard guard(8, 8);
    FlightTestSceneInstall(kLightScene, 2, 8, 8);
    FlightSetConstantSky(1);
    const double sigma = 0.1;
    TASK_CHECK(ConfigureFlight(sigma, float3(1, 1, 1), std::vector<FlightBox>{ kLightCorridorBox }));

    const float3 pos(1.2f, 1.2f, 0.3f); // a notional volume collision point
    const float3 medAlbedo(1.0f, 1.0f, 1.0f);
    const float3 emissive(40.0f, 80.0f, 160.0f);

    for (int k = 0; k < 8; ++k)
    {
        const uint32_t seed = 0x1234ABCDu ^ (uint32_t)k * 0x85EBCA6Bu;
        uint32_t copy = seed;
        const float eps1 = RandomFloat01(copy);
        const float eps2 = RandomFloat01(copy);
        const float3 sc(2.5f, 2.5f, 0.0f);
        const float radius = 0.5f;
        const float3 sw = normalize(sc - pos);
        const float3 su = normalize(cross(fabs(sw.getX()) > 0.01f ? float3(0, 1, 0) : float3(1, 0, 0), sw));
        const float3 sv = cross(sw, su);
        const float cosAMax = sqrtf(std::max(0.0f, 1.0f - radius * radius / sqLength(pos - sc)));
        const float cosA = 1.0f - eps1 + eps1 * cosAMax;
        const float sinA = sqrtf(std::max(0.0f, 1.0f - cosA * cosA));
        const float phi = 2.0f * kPI * eps2;
        const float3 l = su * (cosf(phi) * sinA) + sv * (sinf(phi) * sinA) + sw * cosA;

        Hit lightHit;
        int hitID = -1;
        FlightTestHitWorld(Ray(pos, l), 0.001f, 1.0e7f, lightHit, hitID);
        if (hitID != 1)
            continue; // only compare samples that reach the light (the helper agrees)
        const double dMed = FlightUnionLength(Ray(pos, l), (double)lightHit.t);
        const double transC = FlightSurvival(CollisionOrigin, sigma, dMed);
        const double transU = FlightSurvival(SurfaceOrigin, sigma, dMed);
        TASK_CHECK(transC != transU); // the two laws differ on the light segment too

        const float omega = 2.0f * kPI * (1.0f - cosAMax);
        const float phaseWeight = omega / (4.0f * kPI); // isotropic phase 1/(4pi), no cosine
        const float3 expected = (medAlbedo * emissive) * phaseWeight * (float)transC;

        uint32_t runState = seed;
        int rays = 0;
        const float3 got = FlightTestVolumeLight(pos, CollisionOrigin, runState, rays);
        TASK_CHECK(rays >= 1);
        const float tol = 1e-4f * std::max(1.0f, std::max(std::abs(expected.getX()),
                                        std::max(std::abs(expected.getY()), std::abs(expected.getZ()))));
        TASK_CHECK(std::abs(got.getX() - expected.getX()) <= tol + 1e-6f);
        TASK_CHECK(std::abs(got.getY() - expected.getY()) <= tol + 1e-6f);
        TASK_CHECK(std::abs(got.getZ() - expected.getZ()) <= tol + 1e-6f);
        if (k == 0)
            std::printf("FLIGHT_LIGHT volume-Sc exact dMed=%.6f TSc=%.7f TSu=%.7f expected=(%.5f,%.5f,%.5f) got=(%.5f,%.5f,%.5f)\n",
                        dMed, transC, transU, expected.getX(), expected.getY(), expected.getZ(),
                        got.getX(), got.getY(), got.getZ());
    }
    return 0;
}

static int case_transport_occlusion_blocks_light(void)
{
    FlightSceneGuard guard(8, 8);
    // Receiver, light, and a large occluder filling the whole light cap from
    // the receiver's top hit point (and clear of the vertical camera ray).
    const FlightTestSphereDesc scene[3] = {
        { 0.0f, 0.0f, 0.0f, 0.5f, 0,  0.8f, 0.8f, 0.8f,  0, 0, 0, 0, 0 },
        { 2.5f, 2.5f, 0.0f, 0.5f, 0,  0.8f, 0.8f, 0.8f,  40.0f, 80.0f, 160.0f, 0, 0 },
        { 1.5f, 1.5f, 0.0f, 0.85f, 0, 0.2f, 0.2f, 0.2f,  0, 0, 0, 0, 0 },
    };
    FlightTestSceneInstall(scene, 3, 8, 8);
    FlightSetConstantSky(1);
    TASK_CHECK(ConfigureFlight(0.1, float3(1, 1, 1), std::vector<FlightBox>{ kLightCorridorBox }));

    const float3 pos(0.0f, 0.5f, 0.0f);
    const float3 normal(0.0f, 1.0f, 0.0f);
    const float3 incoming(0.0f, -1.0f, 0.0f);
    const float3 brdf(0.8f, 0.8f, 0.8f);

    for (int k = 0; k < 16; ++k)
    {
        uint32_t st = 0x0CC1u ^ (uint32_t)k * 0x27D4EB2Fu;
        int rays = 0;
        const float3 got = FlightTestSphereLight(pos, normal, incoming, SurfaceOrigin, brdf, st, rays);
        // Every cap shadow ray hits the occluder first (hitID != light), so the
        // direct term is exactly zero regardless of the sampled direction.
        TASK_CHECK(got.getX() == 0.0f && got.getY() == 0.0f && got.getZ() == 0.0f);
        TASK_CHECK(rays >= 1);
    }

    // The real camera ray still reaches the receiver (occluder is off the
    // x=0 camera line); the integrated Trace runs and stays finite.
    for (int k = 0; k < 8; ++k)
    {
        uint32_t st = seededState(k, 0x0CC1u);
        int rays = 0;
        const float3 c = TraceFlight(Ray(float3(0, 4, 0), float3(0, -1, 0)), st, rays);
        TASK_CHECK(std::isfinite(c.getX()) && std::isfinite(c.getY()) && std::isfinite(c.getZ()));
        TASK_CHECK(c.getX() >= 0 && c.getY() >= 0 && c.getZ() >= 0);
        TASK_CHECK(rays >= 2);
    }
    std::puts("FLIGHT_OCCLUSION blocked light term zero for 16 fixed seeds");
    return 0;
}

static int case_transport_emission_attribution_and_light_trace(void)
{
    // (a) Direct emission on a hit sphere is attributed and preserved.
    {
        FlightSceneGuard guard(8, 8);
        const FlightTestSphereDesc emitter[1] = {
            { 0.0f, 0.0f, 0.0f, 0.5f, 0, 0.8f, 0.8f, 0.8f, 30.0f, 25.0f, 15.0f, 0.0f, 0.0f },
        };
        FlightTestSceneInstall(emitter, 1, 8, 8);
        FlightSetConstantSky(1);
        // Box far from every local ray: zero medium length on all segments.
        TASK_CHECK(ConfigureFlight(1.0, float3(1, 1, 1),
                                    std::vector<FlightBox>{ makeBox(50, -50, -50, 60, 50, 50) }));
        uint32_t st = 424242u;
        int rays = 0;
        const float3 c = TraceFlight(Ray(float3(0, -4, 0), float3(0, 1, 0)), st, rays);
        std::printf("FLIGHT_EMISSION direct-hit color=(%.4f,%.4f,%.4f) rays=%d\n",
                    c.getX(), c.getY(), c.getZ(), rays);
        TASK_CHECK(std::isfinite(c.getX()) && std::isfinite(c.getY()) && std::isfinite(c.getZ()));
        TASK_CHECK(c.getX() > 29.0f && c.getY() > 24.0f && c.getZ() > 14.0f);
    }

    // (b) Receiver + visible finite colored sphere light through the corridor
    // box: every fixed seed gets the strong blue direct term in the real Trace.
    {
        FlightSceneGuard guard(8, 8);
        FlightTestSceneInstall(kLightScene, 2, 8, 8);
        FlightSetConstantSky(1);
        TASK_CHECK(ConfigureFlight(0.1, float3(1, 1, 1), std::vector<FlightBox>{ kLightCorridorBox }));
        const Ray camRay(float3(0, 4, 0), float3(0, -1, 0));
        int strongBlue = 0;
        for (int k = 0; k < 64; ++k)
        {
            uint32_t st = seededState(k, 0xE11u);
            int rays = 0;
            FlightTraceReport rep;
            const float3 c = TraceFlightRecorded(camRay, st, rays, rep);
            TASK_CHECK(std::isfinite(c.getZ()) && c.getZ() >= 0.0f);
            TASK_CHECK(rays >= 2); // primary + at least one light shadow ray
            TASK_CHECK(!rep.events.empty() && rep.events[0].kind == 2); // camera reaches entity
            if (c.getZ() > 1.0f)
                ++strongBlue;
        }
        std::printf("FLIGHT_EMISSION receiver+light traces with blue>1.0: %d/64\n", strongBlue);
        TASK_CHECK(strongBlue >= 60);
    }
    return 0;
}

static int case_transport_trajectory_oneshot_vs_segmented(void)
{
    FlightSceneGuard guard(8, 8);
    FlightSetConstantSky(1);
    const std::vector<FlightBox> boxes{ makeBox(0, -2, -2, 1, 2, 2), makeBox(3, -2, -2, 4, 2, 2) };
    TASK_CHECK(ConfigureFlight(1.0, float3(0.6f, 0.6f, 0.6f), boxes));
    const Ray ray(float3(-1, 0, 0), float3(1, 0, 0));

    uint32_t st = 20261205u;
    int rays = 0;
    FlightTraceReport rep;
    const float3 c = TraceFlightRecorded(ray, st, rays, rep);
    TASK_CHECK(!rep.events.empty());
    TASK_CHECK(std::isfinite(c.getX()) && std::isfinite(c.getY()) && std::isfinite(c.getZ()));

    std::ofstream f = openArtifact("trajectory_oneshot_vs_segmented.txt");
    TASK_CHECK(f.is_open());
    f << "# One-shot production step vs independent segment-by-segment carry\n";
    f << "# ray origin=(-1,0,0) dir=(1,0,0) sigma=1 seed=" << st << "\n";
    double maxTErr = 0.0;
    for (size_t ei = 0; ei < rep.events.size(); ++ei)
    {
        const FlightEventRecord& e = rep.events[ei];
        // Independent segmented advancement using the SAME recorded sample.
        double rem = e.freePath;
        double used = 0.0;
        int segHit = -1;
        double segT = e.t;
        for (int i = 0; i < (int)e.segments.size(); ++i)
        {
            const double a = e.segments[i].t0;
            const double b = e.segments[i].t1;
            const double len = b - a;
            f << "event=" << ei << " seg=" << i << " t0=" << std::setprecision(12) << a
              << " t1=" << b << " len=" << len << " budgetBefore=" << rem << "\n";
            if (rem <= len)
            {
                segHit = i;
                segT = a + rem;
                used += rem;
                break;
            }
            rem -= len;
            used += len;
        }
        if (e.kind == 1)
        {
            TASK_CHECK(segHit == e.collisionSegment);
            TASK_CHECK(std::abs(segT - e.t) <= 2e-5);
            TASK_CHECK(std::abs(used - e.mediumConsumed) < 1e-8);
            maxTErr = std::max(maxTErr, std::abs(segT - e.t));
        }
        else
        {
            TASK_CHECK(segHit == -1);
            TASK_CHECK(std::abs(e.mediumConsumed - e.mediumLength) < 1e-8);
        }
        // Re-derive the free path from the recorded clamped u and law.
        const double reL = FlightQuantile(e.startOrigin, rep.sigma, e.u);
        TASK_CHECK(std::abs(reL - e.freePath) < 1e-9);
        TASK_CHECK(e.u >= 1.0 / (double)(1u << 24) - 1e-15);
        TASK_CHECK(e.u <= 1.0 - 1.0 / (double)(1u << 24) + 1e-15);

        f << "event=" << ei << " kind=" << e.kind << " origin=" << (int)e.startOrigin
          << " uRaw=" << std::setprecision(12) << e.uRaw << " u=" << e.u
          << " freePath=" << e.freePath << " mediumLength=" << e.mediumLength
          << " consumed=" << e.mediumConsumed << " t=" << e.t
          << " pos=(" << e.position.getX() << ',' << e.position.getY() << ',' << e.position.getZ() << ")\n";
        f << "  segmented: segHit=" << segHit << " t=" << segT
          << " oneshotSegmentMatchErr=" << std::abs(segT - e.t) << "\n";
    }
    f << "maxOneshotSegmentedTError=" << maxTErr << " (limit 2e-5)\n";
    f << "traceColor=(" << std::setprecision(9) << c.getX() << ',' << c.getY() << ',' << c.getZ() << ")\n";
    f.close();
    std::printf("FLIGHT_TRAJECTORY events=%zu maxSegmentCarryErr=%.3e artifact=.task-build/flight_artifacts/trajectory_oneshot_vs_segmented.txt\n",
                rep.events.size(), maxTErr);
    TASK_CHECK(maxTErr <= 2e-5);
    return 0;
}

// ===========================================================================
// Registration: three groups, no main.
// ===========================================================================

const struct task_case task_cases[] = {
    // laws
    { "laws", "survival_formulas",             case_laws_survival_formulas },
    { "laws", "quantile_cdf_roundtrip",       case_laws_quantile_cdf_roundtrip },
    { "laws", "distribution_integral_moments", case_laws_distribution_integral_moments },
    { "laws", "config_validation",             case_laws_config_validation },

    // segments
    { "segments", "single_chord_and_inside",    case_segments_single_chord_and_inside },
    { "segments", "parallel_and_boundary",      case_segments_parallel_and_boundary },
    { "segments", "reverse_and_ordering",       case_segments_reverse_and_ordering },
    { "segments", "two_boxes_same_freepath",    case_segments_two_boxes_same_freepath },
    { "segments", "overlap_dedup",              case_segments_overlap_dedup },
    { "segments", "entity_tie_priority",        case_segments_entity_tie_priority },

    // transport (disabled draw parity first so it owns the scheduler startup)
    { "transport", "disabled_draw_parity",          case_transport_disabled_draw_parity },
    { "transport", "enabled_draw_threaded",         case_transport_enabled_draw_threaded },
    { "transport", "absorption_analytic",          case_transport_absorption_analytic },
    { "transport", "surface_vs_collision_laws",    case_transport_surface_vs_collision_laws },
    { "transport", "multi_scatter_constant_sky",   case_transport_multi_scatter_constant_sky },
    { "transport", "depth_cutoff",                  case_transport_depth_cutoff },
    { "transport", "light_surface_su_exact",        case_transport_light_surface_su_exact },
    { "transport", "light_volume_sc_phase",         case_transport_light_volume_sc_phase },
    { "transport", "occlusion_blocks_light",         case_transport_occlusion_blocks_light },
    { "transport", "emission_attribution_light",   case_transport_emission_attribution_and_light_trace },
    { "transport", "trajectory_oneshot_segmented",  case_transport_trajectory_oneshot_vs_segmented },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
