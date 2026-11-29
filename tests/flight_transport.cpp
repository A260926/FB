// Regression tests for the non-exponential free-path medium (FlightMedium).
// Registered with the task driver as the laws/segments/transport groups.
#include "task_support/check.h"
#include "FlightMedium.h"
#include "Test.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <vector>

namespace
{

// ---------------------------------------------------------------------------
// Independent reference math: density/survival/quantile re-implemented here so
// the checks do not just compare the two new production functions against each
// other.
// ---------------------------------------------------------------------------

double RefSurvival(FlightOrigin origin, double sigma, double d)
{
    const double x = sigma * d;
    const double a = (origin == CollisionOrigin) ? 1.0 : 0.5;
    return (1.0 + a * x) * std::exp(-x);
}

double RefDensity(FlightOrigin origin, double sigma, double d)
{
    const double x = sigma * d;
    if (origin == CollisionOrigin)
        return sigma * x * std::exp(-x); // sigma^2 * d * exp(-sigma d)
    return 0.5 * sigma * (1.0 + x) * std::exp(-x); // sigma/2 * (1 + sigma d) * exp(-sigma d)
}

template <typename F>
double Simpson(F f, double a, double b, int n)
{
    if (!(b > a))
        return 0.0;
    if (n & 1)
        ++n;
    const double h = (b - a) / n;
    double s = f(a) + f(b);
    for (int i = 1; i < n; i += 2)
        s += 4.0 * f(a + i * h);
    for (int i = 2; i < n; i += 2)
        s += 2.0 * f(a + i * h);
    return s * h / 3.0;
}

// Independent CDF inversion by bisection on 1 - RefSurvival.
double RefQuantile(FlightOrigin origin, double sigma, double u)
{
    double lo = 0.0, hi = 1.0 / sigma;
    while (1.0 - RefSurvival(origin, sigma, hi) < u)
        hi *= 2.0;
    for (int it = 0; it < 200; ++it)
    {
        const double mid = 0.5 * (lo + hi);
        if (1.0 - RefSurvival(origin, sigma, mid) < u)
            lo = mid;
        else
            hi = mid;
    }
    return 0.5 * (lo + hi);
}

double ClampU(double u)
{
    const double e = 1.0 / 16777216.0; // 2^-24
    if (u < e)
        u = e;
    else if (u > 1.0 - e)
        u = 1.0 - e;
    return u;
}

struct Accum
{
    double n = 0, sum = 0, sum2 = 0;
    void add(double v) { n += 1; sum += v; sum2 += v * v; }
    double mean() const { return sum / n; }
    double stderr() const
    {
        const double var = (sum2 - sum * sum / n) / (n - 1);
        return std::sqrt(var > 0.0 ? var : 0.0) / std::sqrt(n);
    }
};

template <typename F>
bool ThrowsInvalidArgument(F f)
{
    try
    {
        f();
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

FlightBox Box(float x0, float y0, float z0, float x1, float y1, float z1)
{
    FlightBox b = {float3(x0, y0, z0), float3(x1, y1, z1)};
    return b;
}

// ---------------------------------------------------------------------------
// Independent random-flight reference tracer (own RNG, own box code, own CDF
// inversion). Mirrors the estimator rules: one free-path sample per origin,
// segmented advance without resampling, albedo throughput at collisions,
// uniform-sphere scatter, direct lamp estimates with Sc/Su transmittance,
// emission suppression after direct estimates, shared scatter depth.
// ---------------------------------------------------------------------------

uint64_t RefNext(uint64_t& s)
{
    uint64_t z = (s += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

double Ref01(uint64_t& s)
{
    return (double)(RefNext(s) >> 11) * (1.0 / 9007199254740992.0);
}

struct RefScene
{
    struct Sphere
    {
        double c[3];
        double r;
        int mat;
    };
    struct Mat
    {
        double albedo[3];
        double emissive[3];
    };
    std::vector<FlightBox> boxes;
    std::vector<Sphere> spheres;
    std::vector<Mat> mats;
    double sigma = 1.0;
    double albedo[3] = {1, 1, 1};
    double sky[3] = {0, 0, 0};
    bool medium = false;
};

const double kRefPi = 3.1415926; // matches the production kPI constant
const double kRefMinT = 0.001;
const double kRefMaxT = 1.0e7;
const int kRefMaxDepth = 10;

int RefHit(const RefScene& sc, const double ro[3], const double rd[3], double tMin, double tMax, double& outT)
{
    int id = -1;
    double hitT = tMax;
    for (size_t i = 0; i < sc.spheres.size(); ++i)
    {
        const RefScene::Sphere& s = sc.spheres[i];
        const double co[3] = {s.c[0] - ro[0], s.c[1] - ro[1], s.c[2] - ro[2]};
        const double nb = co[0] * rd[0] + co[1] * rd[1] + co[2] * rd[2];
        const double c = co[0] * co[0] + co[1] * co[1] + co[2] * co[2] - s.r * s.r;
        const double discr = nb * nb - c;
        if (discr > 0.0)
        {
            const double sq = std::sqrt(discr);
            double t = nb - sq;
            if (t <= tMin)
                t = nb + sq;
            if (t > tMin && t < hitT)
            {
                hitT = t;
                id = (int)i;
            }
        }
    }
    outT = hitT;
    return id;
}

typedef std::pair<double, double> RefSeg;

void RefSegments(const RefScene& sc, const double ro[3], const double rd[3], double t0, double t1, std::vector<RefSeg>& out)
{
    out.clear();
    for (size_t i = 0; i < sc.boxes.size(); ++i)
    {
        const double lo[3] = {sc.boxes[i].lo.getX(), sc.boxes[i].lo.getY(), sc.boxes[i].lo.getZ()};
        const double hi[3] = {sc.boxes[i].hi.getX(), sc.boxes[i].hi.getY(), sc.boxes[i].hi.getZ()};
        double a = -1e300, b = 1e300;
        bool ok = true;
        for (int ax = 0; ax < 3 && ok; ++ax)
        {
            if (rd[ax] == 0.0)
            {
                if (ro[ax] < lo[ax] || ro[ax] > hi[ax])
                    ok = false;
                continue;
            }
            double ta = (lo[ax] - ro[ax]) / rd[ax];
            double tb = (hi[ax] - ro[ax]) / rd[ax];
            if (ta > tb)
            {
                const double tmp = ta;
                ta = tb;
                tb = tmp;
            }
            if (ta > a)
                a = ta;
            if (tb < b)
                b = tb;
            if (a > b)
                ok = false;
        }
        if (!ok)
            continue;
        if (a < t0)
            a = t0;
        if (b > t1)
            b = t1;
        if (b > a)
            out.push_back(RefSeg(a, b));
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

double RefMediumLength(const RefScene& sc, const double ro[3], const double rd[3], double t0, double t1)
{
    std::vector<RefSeg> segs;
    RefSegments(sc, ro, rd, t0, t1, segs);
    double total = 0.0;
    for (size_t i = 0; i < segs.size(); ++i)
        total += segs[i].second - segs[i].first;
    return total;
}

void RefTrace(const RefScene& sc, uint64_t& rng, const double ro[3], const double rd[3], int depth, FlightOrigin origin, bool doMaterialE, double out[3])
{
    out[0] = out[1] = out[2] = 0.0;
    double hitT;
    const int hitId = RefHit(sc, ro, rd, kRefMinT, kRefMaxT, hitT);
    if (sc.medium)
    {
        const double u = ClampU(Ref01(rng));
        const double freePath = RefQuantile(origin, sc.sigma, u);
        std::vector<RefSeg> segs;
        RefSegments(sc, ro, rd, kRefMinT, hitId >= 0 ? hitT : kRefMaxT, segs);
        double d = freePath, tColl = -1.0;
        for (size_t i = 0; i < segs.size(); ++i)
        {
            const double len = segs[i].second - segs[i].first;
            if (d < len)
            {
                tColl = segs[i].first + d;
                break;
            }
            d -= len;
        }
        if (tColl >= 0.0)
        {
            if (depth >= kRefMaxDepth)
                return; // depth end: medium has no endpoint emission
            const double pos[3] = {ro[0] + rd[0] * tColl, ro[1] + rd[1] * tColl, ro[2] + rd[2] * tColl};
            double lightE[3] = {0, 0, 0};
            for (size_t i = 0; i < sc.spheres.size(); ++i)
            {
                const RefScene::Sphere& s = sc.spheres[i];
                const RefScene::Mat& smat = sc.mats[s.mat];
                if (smat.emissive[0] <= 0 && smat.emissive[1] <= 0 && smat.emissive[2] <= 0)
                    continue;
                const double dc[3] = {s.c[0] - pos[0], s.c[1] - pos[1], s.c[2] - pos[2]};
                const double d2 = dc[0] * dc[0] + dc[1] * dc[1] + dc[2] * dc[2];
                if (d2 <= s.r * s.r)
                    continue;
                const double dist = std::sqrt(d2);
                const double sw[3] = {dc[0] / dist, dc[1] / dist, dc[2] / dist};
                const double up[3] = {std::fabs(sw[0]) > 0.01 ? 0.0 : 1.0, std::fabs(sw[0]) > 0.01 ? 1.0 : 0.0, 0.0};
                double su[3] = {up[1] * sw[2] - up[2] * sw[1], up[2] * sw[0] - up[0] * sw[2], up[0] * sw[1] - up[1] * sw[0]};
                const double sl = std::sqrt(su[0] * su[0] + su[1] * su[1] + su[2] * su[2]);
                su[0] /= sl; su[1] /= sl; su[2] /= sl;
                const double sv[3] = {sw[1] * su[2] - sw[2] * su[1], sw[2] * su[0] - sw[0] * su[2], sw[0] * su[1] - sw[1] * su[0]};
                const double cosAMax = std::sqrt(1.0 - s.r * s.r / d2);
                const double eps1 = Ref01(rng), eps2 = Ref01(rng);
                const double cosA = 1.0 - eps1 + eps1 * cosAMax;
                const double sinA = std::sqrt(1.0 - cosA * cosA);
                const double phi = 2.0 * kRefPi * eps2;
                const double l[3] = {
                    su[0] * (std::cos(phi) * sinA) + sv[0] * (std::sin(phi) * sinA) + sw[0] * cosA,
                    su[1] * (std::cos(phi) * sinA) + sv[1] * (std::sin(phi) * sinA) + sw[1] * cosA,
                    su[2] * (std::cos(phi) * sinA) + sv[2] * (std::sin(phi) * sinA) + sw[2] * cosA};
                double lt;
                if (RefHit(sc, pos, l, kRefMinT, kRefMaxT, lt) == (int)i)
                {
                    const double omega = 2.0 * kRefPi * (1.0 - cosAMax);
                    const double dm = RefMediumLength(sc, pos, l, kRefMinT, lt);
                    const double trans = RefSurvival(CollisionOrigin, sc.sigma, dm);
                    for (int k = 0; k < 3; ++k)
                        lightE[k] += smat.emissive[k] * (omega / (4.0 * kRefPi)) * trans;
                }
            }
            // uniform sphere direction
            const double z = 2.0 * Ref01(rng) - 1.0;
            const double a = 2.0 * kRefPi * Ref01(rng);
            const double r = std::sqrt(1.0 - z * z);
            const double dir[3] = {r * std::cos(a), r * std::sin(a), z};
            double sub[3];
            RefTrace(sc, rng, pos, dir, depth + 1, CollisionOrigin, false, sub);
            for (int k = 0; k < 3; ++k)
                out[k] = sc.albedo[k] * (lightE[k] + sub[k]);
            return;
        }
    }
    if (hitId >= 0)
    {
        const RefScene::Sphere& s = sc.spheres[hitId];
        const RefScene::Mat& mat = sc.mats[s.mat];
        if (depth < kRefMaxDepth)
        {
            const double pos[3] = {ro[0] + rd[0] * hitT, ro[1] + rd[1] * hitT, ro[2] + rd[2] * hitT};
            const double n[3] = {(pos[0] - s.c[0]) / s.r, (pos[1] - s.c[1]) / s.r, (pos[2] - s.c[2]) / s.r};
            // cosine-weighted scatter: normalize(normal + uniform unit vector)
            const double z = 2.0 * Ref01(rng) - 1.0;
            const double a = 2.0 * kRefPi * Ref01(rng);
            const double rr = std::sqrt(1.0 - z * z);
            double dir[3] = {n[0] + rr * std::cos(a), n[1] + rr * std::sin(a), n[2] + z};
            const double dl = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
            dir[0] /= dl; dir[1] /= dl; dir[2] /= dl;
            double lightE[3] = {0, 0, 0};
            for (size_t i = 0; i < sc.spheres.size(); ++i)
            {
                if ((int)i == hitId)
                    continue; // skip self
                const RefScene::Sphere& ls = sc.spheres[i];
                const RefScene::Mat& smat = sc.mats[ls.mat];
                if (smat.emissive[0] <= 0 && smat.emissive[1] <= 0 && smat.emissive[2] <= 0)
                    continue;
                const double dc[3] = {ls.c[0] - pos[0], ls.c[1] - pos[1], ls.c[2] - pos[2]};
                const double d2 = dc[0] * dc[0] + dc[1] * dc[1] + dc[2] * dc[2];
                const double dist = std::sqrt(d2);
                const double sw[3] = {dc[0] / dist, dc[1] / dist, dc[2] / dist};
                const double up[3] = {std::fabs(sw[0]) > 0.01 ? 0.0 : 1.0, std::fabs(sw[0]) > 0.01 ? 1.0 : 0.0, 0.0};
                double su[3] = {up[1] * sw[2] - up[2] * sw[1], up[2] * sw[0] - up[0] * sw[2], up[0] * sw[1] - up[1] * sw[0]};
                const double sl = std::sqrt(su[0] * su[0] + su[1] * su[1] + su[2] * su[2]);
                su[0] /= sl; su[1] /= sl; su[2] /= sl;
                const double sv[3] = {sw[1] * su[2] - sw[2] * su[1], sw[2] * su[0] - sw[0] * su[2], sw[0] * su[1] - sw[1] * su[0]};
                const double cosAMax = std::sqrt(1.0 - ls.r * ls.r / d2);
                const double eps1 = Ref01(rng), eps2 = Ref01(rng);
                const double cosA = 1.0 - eps1 + eps1 * cosAMax;
                const double sinA = std::sqrt(1.0 - cosA * cosA);
                const double phi = 2.0 * kRefPi * eps2;
                const double l[3] = {
                    su[0] * (std::cos(phi) * sinA) + sv[0] * (std::sin(phi) * sinA) + sw[0] * cosA,
                    su[1] * (std::cos(phi) * sinA) + sv[1] * (std::sin(phi) * sinA) + sw[1] * cosA,
                    su[2] * (std::cos(phi) * sinA) + sv[2] * (std::sin(phi) * sinA) + sw[2] * cosA};
                double lt;
                if (RefHit(sc, pos, l, kRefMinT, kRefMaxT, lt) == (int)i)
                {
                    const double omega = 2.0 * kRefPi * (1.0 - cosAMax);
                    double trans = 1.0;
                    if (sc.medium)
                        trans = RefSurvival(SurfaceOrigin, sc.sigma, RefMediumLength(sc, pos, l, kRefMinT, lt));
                    const double nl[3] = {n[0], n[1], n[2]};
                    double cosv = l[0] * nl[0] + l[1] * nl[1] + l[2] * nl[2];
                    if (cosv < 0.0)
                        cosv = 0.0;
                    for (int k = 0; k < 3; ++k)
                        lightE[k] += mat.albedo[k] * smat.emissive[k] * (cosv * omega / kRefPi) * trans;
                }
            }
            double sub[3];
            RefTrace(sc, rng, pos, dir, depth + 1, SurfaceOrigin, false, sub);
            for (int k = 0; k < 3; ++k)
                out[k] = (doMaterialE ? mat.emissive[k] : 0.0) + lightE[k] + mat.albedo[k] * sub[k];
        }
        else
        {
            for (int k = 0; k < 3; ++k)
                out[k] = mat.emissive[k];
        }
    }
    else
    {
        for (int k = 0; k < 3; ++k)
            out[k] = sc.sky[k];
    }
}

// ---------------------------------------------------------------------------
// Scene fixture: saves/restores the CPU scene, disables the medium on exit.
// ---------------------------------------------------------------------------

struct Fixture
{
    void* snap;
    Fixture()
    {
        InitializeTest();
        UpdateTest(0, 0, 8, 8, 0);
        snap = std::malloc(FlightSceneSnapshotSize());
        FlightSaveScene(snap);
    }
    ~Fixture()
    {
        FlightRestoreScene(snap);
        std::free(snap);
        ConfigureFlight(1.0, float3(0.5f), std::vector<FlightBox>());
        FlightSetConstantSky(0, float3(0, 0, 0));
        FlightSetEventLog(0, 0, 0);
        ShutdownTest();
    }
};

void ParkAllSpheres()
{
    const int n = FlightSphereCount();
    for (int i = 0; i < n; ++i)
        FlightSetSphere(i, float3(0.0f, 10000.0f + 100.0f * i, 0.0f), 0.5f);
}

void ZeroEmissives()
{
    const int n = FlightSphereCount();
    for (int i = 0; i < n; ++i)
        FlightSetMaterial(i, FlightMatLambert, float3(0.5f, 0.5f, 0.5f), float3(0, 0, 0), 0, 0);
}

// ---------------------------------------------------------------------------
// laws
// ---------------------------------------------------------------------------

int laws_cdf_moments()
{
    const FlightOrigin origins[2] = {SurfaceOrigin, CollisionOrigin};
    const double sigmas[3] = {0.5, 1.0, 2.5};
    const double mean1[2] = {1.5, 2.0}; // E[D] * sigma
    const double mom2[2] = {4.0, 6.0};  // E[D^2] * sigma^2
    const double ds[7] = {0.0, 1e-3, 0.05, 0.3, 1.0, 2.7, 8.0};
    for (int oi = 0; oi < 2; ++oi)
    {
        for (int si = 0; si < 3; ++si)
        {
            const FlightOrigin org = origins[oi];
            const double sigma = sigmas[si];
            // CDF from an independent quadrature of the density
            for (int di = 0; di < 7; ++di)
            {
                const double d = ds[di];
                const double q = Simpson([&](double t) { return RefDensity(org, sigma, t); }, 0.0, d, 100000);
                const double cdf = 1.0 - FlightSurvival(org, sigma, d);
                TASK_CHECK(std::fabs(q - cdf) < 1e-8);
                TASK_CHECK(FlightSurvival(org, sigma, d) >= 0.0 && FlightSurvival(org, sigma, d) <= 1.0);
            }
            // total probability and moments over the effective support
            const double D = 30.0 / sigma;
            const double total = Simpson([&](double t) { return RefDensity(org, sigma, t); }, 0.0, D, 200000);
            TASK_CHECK(std::fabs(total - 1.0) < 1e-8);
            TASK_CHECK(std::fabs(total - (1.0 - FlightSurvival(org, sigma, D))) < 1e-8);
            const double m1 = Simpson([&](double t) { return t * RefDensity(org, sigma, t); }, 0.0, D, 200000);
            const double m2 = Simpson([&](double t) { return t * t * RefDensity(org, sigma, t); }, 0.0, D, 200000);
            TASK_CHECK(std::fabs(m1 - mean1[oi] / sigma) < 1e-7);
            TASK_CHECK(std::fabs(m2 - mom2[oi] / (sigma * sigma)) < 1e-6);
        }
    }
    return 0;
}

int laws_quantile_inverse()
{
    const FlightOrigin origins[2] = {SurfaceOrigin, CollisionOrigin};
    const double sigmas[3] = {0.5, 1.0, 2.5};
    const double us[11] = {1.0 / 16777216.0, 1e-4, 0.01, 0.1, 0.3, 0.5, 0.7, 0.9, 0.99, 0.999999, 1.0 - 1.0 / 16777216.0};
    for (int oi = 0; oi < 2; ++oi)
    {
        for (int si = 0; si < 3; ++si)
        {
            const FlightOrigin org = origins[oi];
            const double sigma = sigmas[si];
            double prev = -1.0;
            for (int ui = 0; ui < 11; ++ui)
            {
                const double u = us[ui];
                const double d = FlightQuantile(org, sigma, u);
                TASK_CHECK(d >= 0.0);
                // spec: CDF of the returned quantile matches u to 1e-10
                TASK_CHECK(std::fabs(1.0 - FlightSurvival(org, sigma, d) - u) <= 1e-10);
                // independent check: quadrature of the density up to d
                const double q = Simpson([&](double t) { return RefDensity(org, sigma, t); }, 0.0, d, 100000);
                TASK_CHECK(std::fabs(q - u) < 1e-7 + 1e-6 * u);
                // independent bisection inversion
                const double dr = RefQuantile(org, sigma, u);
                TASK_CHECK(std::fabs(dr - d) <= 1e-8 * (1.0 + d));
                // strictly increasing in u
                TASK_CHECK(d > prev);
                prev = d;
            }
        }
    }
    return 0;
}

int laws_sampling_moments()
{
    const FlightOrigin origins[2] = {SurfaceOrigin, CollisionOrigin};
    const double mean1[2] = {1.5, 2.0};
    const double mom2[2] = {4.0, 6.0};
    const double sigma = 1.7;
    const int N = 100000;
    for (int oi = 0; oi < 2; ++oi)
    {
        uint32_t state = 12345u + 977u * (uint32_t)oi;
        Accum a1, a2;
        for (int i = 0; i < N; ++i)
        {
            const double u = ClampU(RandomFloat01(state));
            const double d = FlightQuantile(origins[oi], sigma, u);
            a1.add(d);
            a2.add(d * d);
        }
        std::printf("laws_sampling_moments origin=%d N=%d mean=%.8f expect=%.8f stderr=%.3g m2=%.8f expect=%.8f stderr=%.3g\n",
                    (int)origins[oi], N, a1.mean(), mean1[oi] / sigma, a1.stderr(), a2.mean(), mom2[oi] / (sigma * sigma), a2.stderr());
        TASK_CHECK(std::fabs(a1.mean() - mean1[oi] / sigma) < 5.0 * a1.stderr());
        TASK_CHECK(std::fabs(a2.mean() - mom2[oi] / (sigma * sigma)) < 5.0 * a2.stderr());
    }
    return 0;
}

int laws_invalid_args()
{
    const double nan = std::nan("");
    const double inf = std::numeric_limits<double>::infinity();
    // FlightSurvival validation
    TASK_CHECK(ThrowsInvalidArgument([] { FlightSurvival(SurfaceOrigin, 0.0, 1.0); }));
    TASK_CHECK(ThrowsInvalidArgument([] { FlightSurvival(SurfaceOrigin, -1.0, 1.0); }));
    TASK_CHECK(ThrowsInvalidArgument([nan] { FlightSurvival(SurfaceOrigin, nan, 1.0); }));
    TASK_CHECK(ThrowsInvalidArgument([inf] { FlightSurvival(SurfaceOrigin, inf, 1.0); }));
    TASK_CHECK(ThrowsInvalidArgument([] { FlightSurvival(SurfaceOrigin, 1.0, -1.0); }));
    TASK_CHECK(ThrowsInvalidArgument([nan] { FlightSurvival(SurfaceOrigin, 1.0, nan); }));
    TASK_CHECK(ThrowsInvalidArgument([inf] { FlightSurvival(SurfaceOrigin, 1.0, inf); }));
    TASK_CHECK(ThrowsInvalidArgument([] { FlightSurvival((FlightOrigin)7, 1.0, 1.0); }));
    // FlightQuantile validation
    TASK_CHECK(ThrowsInvalidArgument([] { FlightQuantile(SurfaceOrigin, 0.0, 0.5); }));
    TASK_CHECK(ThrowsInvalidArgument([] { FlightQuantile(SurfaceOrigin, -2.0, 0.5); }));
    TASK_CHECK(ThrowsInvalidArgument([nan] { FlightQuantile(SurfaceOrigin, nan, 0.5); }));
    TASK_CHECK(ThrowsInvalidArgument([] { FlightQuantile(SurfaceOrigin, 1.0, 0.0); }));
    TASK_CHECK(ThrowsInvalidArgument([] { FlightQuantile(SurfaceOrigin, 1.0, 1.0); }));
    TASK_CHECK(ThrowsInvalidArgument([] { FlightQuantile(SurfaceOrigin, 1.0, -0.5); }));
    TASK_CHECK(ThrowsInvalidArgument([] { FlightQuantile(SurfaceOrigin, 1.0, 1.5); }));
    TASK_CHECK(ThrowsInvalidArgument([nan] { FlightQuantile(SurfaceOrigin, 1.0, nan); }));
    TASK_CHECK(ThrowsInvalidArgument([inf] { FlightQuantile(SurfaceOrigin, 1.0, inf); }));
    TASK_CHECK(ThrowsInvalidArgument([] { FlightQuantile((FlightOrigin)-1, 1.0, 0.5); }));
    // valid edge inputs work
    TASK_CHECK(FlightSurvival(SurfaceOrigin, 1.0, 0.0) == 1.0);
    TASK_CHECK(FlightSurvival(CollisionOrigin, 2.0, 0.0) == 1.0);
    TASK_CHECK(FlightQuantile(CollisionOrigin, 1.0, 1e-12) > 0.0);
    // ConfigureFlight validation, rejecting before changing the old state
    std::vector<FlightBox> one;
    one.push_back(Box(0, 0, 0, 1, 1, 1));
    TASK_CHECK(ConfigureFlight(0.8, float3(0.5f), one));
    TASK_CHECK(FlightMediumEnabled() && FlightMediumBoxCount() == 1);
    TASK_CHECK(!ConfigureFlight(0.0, float3(0.5f), one));
    TASK_CHECK(!ConfigureFlight(-1.0, float3(0.5f), one));
    TASK_CHECK(!ConfigureFlight(nan, float3(0.5f), one));
    TASK_CHECK(!ConfigureFlight(inf, float3(0.5f), one));
    TASK_CHECK(!ConfigureFlight(1.0, float3(-0.1f), one));
    TASK_CHECK(!ConfigureFlight(1.0, float3(1.1f), one));
    TASK_CHECK(!ConfigureFlight(1.0, float3((float)nan), one));
    std::vector<FlightBox> bad;
    bad.push_back(Box(1, 0, 0, 0, 1, 1)); // lo > hi on x
    TASK_CHECK(!ConfigureFlight(1.0, float3(0.5f), bad));
    bad[0] = Box((float)nan, 0, 0, 1, 1, 1);
    TASK_CHECK(!ConfigureFlight(1.0, float3(0.5f), bad));
    // old configuration survived every rejected call
    TASK_CHECK(FlightMediumEnabled());
    TASK_CHECK(FlightMediumBoxCount() == 1);
    TASK_CHECK(FlightMediumSigma() == 0.8);
    float3 alb = FlightMediumAlbedo();
    TASK_CHECK(std::fabs(alb.getX() - 0.5) < 1e-7 && std::fabs(alb.getY() - 0.5) < 1e-7 && std::fabs(alb.getZ() - 0.5) < 1e-7);
    // empty list disables
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), std::vector<FlightBox>()));
    TASK_CHECK(!FlightMediumEnabled());
    TASK_CHECK(FlightMediumBoxCount() == 0);
    return 0;
}

// ---------------------------------------------------------------------------
// segments
// ---------------------------------------------------------------------------

int segments_single_box()
{
    std::vector<FlightBox> boxes;
    boxes.push_back(Box(2, -1, -1, 5, 1, 1));
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), boxes));
    FlightSegment s[4];

    // straight through
    TASK_CHECK(FlightMediumSegments(Ray(float3(0, 0, 0), float3(1, 0, 0)), 0.001, 100.0, s, 4) == 1);
    TASK_CHECK(std::fabs(s[0].t0 - 2.0) < 1e-12 && std::fabs(s[0].t1 - 5.0) < 1e-12);
    // reversed ray: same world interval
    TASK_CHECK(FlightMediumSegments(Ray(float3(7, 0, 0), float3(-1, 0, 0)), 0.001, 100.0, s, 4) == 1);
    TASK_CHECK(std::fabs(s[0].t0 - 2.0) < 1e-12 && std::fabs(s[0].t1 - 5.0) < 1e-12);
    // origin inside the box: clipped at the window start
    TASK_CHECK(FlightMediumSegments(Ray(float3(3, 0, 0), float3(1, 0, 0)), 0.001, 100.0, s, 4) == 1);
    TASK_CHECK(std::fabs(s[0].t0 - 0.001) < 1e-12 && std::fabs(s[0].t1 - 2.0) < 1e-12);
    // ray parallel to box faces, origin inside the other two slabs
    TASK_CHECK(FlightMediumSegments(Ray(float3(3, 0.5f, 0), float3(0, 0, 1)), 0.001, 100.0, s, 4) == 1);
    TASK_CHECK(std::fabs(s[0].t0 - 0.001) < 1e-12 && std::fabs(s[0].t1 - 1.0) < 1e-12);
    // parallel but outside one slab: no segment
    TASK_CHECK(FlightMediumSegments(Ray(float3(6, 0.5f, 0), float3(0, 0, 1)), 0.001, 100.0, s, 4) == 0);
    // missing the box entirely
    TASK_CHECK(FlightMediumSegments(Ray(float3(0, 5, 0), float3(1, 0, 0)), 0.001, 100.0, s, 4) == 0);
    // grazing the corner exactly: zero-length touch is dropped
    TASK_CHECK(FlightMediumSegments(Ray(float3(0, 1, 0), normalize(float3(1, -1, 0))), 0.001, 100.0, s, 4) == 0);
    // window clipping
    TASK_CHECK(FlightMediumSegments(Ray(float3(0, 0, 0), float3(1, 0, 0)), 3.0, 4.0, s, 4) == 1);
    TASK_CHECK(std::fabs(s[0].t0 - 3.0) < 1e-12 && std::fabs(s[0].t1 - 4.0) < 1e-12);
    TASK_CHECK(FlightMediumSegments(Ray(float3(0, 0, 0), float3(1, 0, 0)), 0.001, 2.5, s, 4) == 1);
    TASK_CHECK(std::fabs(s[0].t0 - 2.0) < 1e-12 && std::fabs(s[0].t1 - 2.5) < 1e-12);
    TASK_CHECK(FlightMediumSegments(Ray(float3(0, 0, 0), float3(1, 0, 0)), 6.0, 100.0, s, 4) == 0);
    TASK_CHECK(FlightMediumSegments(Ray(float3(0, 0, 0), float3(1, 0, 0)), 5.0, 2.0, s, 4) == 0);
    // capacity smaller than the count: total count still reported
    boxes.push_back(Box(8, -1, -1, 9, 1, 1));
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), boxes));
    TASK_CHECK(FlightMediumSegments(Ray(float3(0, 0, 0), float3(1, 0, 0)), 0.001, 100.0, s, 1) == 2);
    TASK_CHECK(std::fabs(s[0].t0 - 2.0) < 1e-12 && std::fabs(s[0].t1 - 5.0) < 1e-12);
    // disabled medium reports no segments
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), std::vector<FlightBox>()));
    TASK_CHECK(FlightMediumSegments(Ray(float3(0, 0, 0), float3(1, 0, 0)), 0.001, 100.0, s, 4) == 0);
    return 0;
}

int segments_overlap_merge()
{
    FlightSegment s[8];
    // overlapping boxes merge and the overlap counts once
    std::vector<FlightBox> boxes;
    boxes.push_back(Box(2, -1, -1, 5, 1, 1));
    boxes.push_back(Box(4, -1, -1, 8, 1, 1));
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), boxes));
    TASK_CHECK(FlightMediumSegments(Ray(float3(0, 0, 0), float3(1, 0, 0)), 0.001, 100.0, s, 8) == 1);
    TASK_CHECK(std::fabs(s[0].t0 - 2.0) < 1e-12 && std::fabs(s[0].t1 - 8.0) < 1e-12);
    // nested box adds nothing
    boxes.push_back(Box(3, -0.5f, -0.5f, 4, 0.5f, 0.5f));
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), boxes));
    TASK_CHECK(FlightMediumSegments(Ray(float3(0, 0, 0), float3(1, 0, 0)), 0.001, 100.0, s, 8) == 1);
    TASK_CHECK(std::fabs(s[0].t0 - 2.0) < 1e-12 && std::fabs(s[0].t1 - 8.0) < 1e-12);
    // identical boxes count once
    boxes.clear();
    boxes.push_back(Box(2, -1, -1, 5, 1, 1));
    boxes.push_back(Box(2, -1, -1, 5, 1, 1));
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), boxes));
    TASK_CHECK(FlightMediumSegments(Ray(float3(0, 0, 0), float3(1, 0, 0)), 0.001, 100.0, s, 8) == 1);
    TASK_CHECK(std::fabs(s[0].t1 - 5.0) < 1e-12);
    // boxes sharing a face merge into one continuous union
    boxes.clear();
    boxes.push_back(Box(2, -1, -1, 5, 1, 1));
    boxes.push_back(Box(5, -1, -1, 8, 1, 1));
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), boxes));
    TASK_CHECK(FlightMediumSegments(Ray(float3(0, 0, 0), float3(1, 0, 0)), 0.001, 100.0, s, 8) == 1);
    TASK_CHECK(std::fabs(s[0].t0 - 2.0) < 1e-12 && std::fabs(s[0].t1 - 8.0) < 1e-12);
    // partial overlap in a crossing direction still merges
    boxes.clear();
    boxes.push_back(Box(2, -1, -1, 5, 1, 1));
    boxes.push_back(Box(4, -2, -2, 6, 2, 2));
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), boxes));
    TASK_CHECK(FlightMediumSegments(Ray(float3(0, 0, 0), float3(1, 0, 0)), 0.001, 100.0, s, 8) == 1);
    TASK_CHECK(std::fabs(s[0].t0 - 2.0) < 1e-12 && std::fabs(s[0].t1 - 6.0) < 1e-12);
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), std::vector<FlightBox>()));
    return 0;
}

int segments_separated_gap()
{
    FlightSegment s[8];
    std::vector<FlightBox> boxes;
    boxes.push_back(Box(4, -1, -1, 6, 1, 1));
    boxes.push_back(Box(1, -1, -1, 2, 1, 1));
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), boxes));
    // two ordered, non-overlapping segments with the vacuum gap excluded
    TASK_CHECK(FlightMediumSegments(Ray(float3(0, 0, 0), float3(1, 0, 0)), 0.001, 100.0, s, 8) == 2);
    TASK_CHECK(std::fabs(s[0].t0 - 1.0) < 1e-12 && std::fabs(s[0].t1 - 2.0) < 1e-12);
    TASK_CHECK(std::fabs(s[1].t0 - 4.0) < 1e-12 && std::fabs(s[1].t1 - 6.0) < 1e-12);
    TASK_CHECK(s[1].t0 > s[0].t1);
    // shuffled box order gives the same segments
    boxes.clear();
    boxes.push_back(Box(1, -1, -1, 2, 1, 1));
    boxes.push_back(Box(4, -1, -1, 6, 1, 1));
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), boxes));
    TASK_CHECK(FlightMediumSegments(Ray(float3(0, 0, 0), float3(1, 0, 0)), 0.001, 100.0, s, 8) == 2);
    TASK_CHECK(std::fabs(s[0].t0 - 1.0) < 1e-12 && std::fabs(s[1].t1 - 6.0) < 1e-12);
    // total union length across the gap
    double avail = -1.0;
    TASK_CHECK(FlightAdvance(Ray(float3(0, 0, 0), float3(1, 0, 0)), 0.001, 100.0, 1000.0, &avail) < 0.0);
    TASK_CHECK(std::fabs(avail - 3.0) < 1e-12);
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), std::vector<FlightBox>()));
    return 0;
}

int segments_advance_walk()
{
    std::vector<FlightBox> boxes;
    boxes.push_back(Box(1, -1, -1, 2, 1, 1));
    boxes.push_back(Box(4, -1, -1, 6, 1, 1));
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), boxes));
    const Ray r(float3(0, 0, 0), float3(1, 0, 0));
    double avail = -1.0;
    // collision inside the first box
    TASK_CHECK(FlightAdvance(r, 0.001, 100.0, 0.5, &avail) == 1.5);
    TASK_CHECK(avail == 3.0);
    // free path exactly equal to the first box length carries into the next box
    TASK_CHECK(FlightAdvance(r, 0.001, 100.0, 1.0, 0) == 4.0);
    // the same free path continues across the vacuum gap without resampling
    TASK_CHECK(FlightAdvance(r, 0.001, 100.0, 1.5, 0) == 4.5);
    TASK_CHECK(FlightAdvance(r, 0.001, 100.0, 2.5, 0) == 5.5);
    // exact tie with the end of the union: survival
    TASK_CHECK(FlightAdvance(r, 0.001, 100.0, 3.0, 0) < 0.0);
    TASK_CHECK(FlightAdvance(r, 0.001, 100.0, 3.5, 0) < 0.0);
    // solid surface clips the walk: solid arrives first
    avail = -1.0;
    TASK_CHECK(FlightAdvance(r, 0.001, 4.5, 2.0, &avail) < 0.0);
    TASK_CHECK(avail == 1.5);
    // collision strictly before the solid still happens
    TASK_CHECK(FlightAdvance(r, 0.001, 4.5, 1.25, 0) == 4.25);
    // exact tie between collision distance and the solid: solid wins
    TASK_CHECK(FlightAdvance(r, 0.001, 4.5, 1.5, 0) < 0.0);
    // disabled medium: no collision, zero available length
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), std::vector<FlightBox>()));
    avail = -1.0;
    TASK_CHECK(FlightAdvance(r, 0.001, 100.0, 1.0, &avail) < 0.0);
    TASK_CHECK(avail == 0.0);
    return 0;
}

int segments_one_shot_vs_walk()
{
    uint32_t st = 99;
    FlightSegment segs[16];
    for (int iter = 0; iter < 200; ++iter)
    {
        const int nBoxes = 1 + (int)(RandomFloat01(st) * 4.0f) % 4;
        std::vector<FlightBox> boxes;
        for (int i = 0; i < nBoxes; ++i)
        {
            const float cx = 10.0f * RandomFloat01(st) - 5.0f;
            const float cy = 10.0f * RandomFloat01(st) - 5.0f;
            const float cz = 10.0f * RandomFloat01(st) - 5.0f;
            const float ex = 3.0f * RandomFloat01(st);
            const float ey = 3.0f * RandomFloat01(st);
            const float ez = 3.0f * RandomFloat01(st);
            boxes.push_back(Box(cx, cy, cz, cx + ex, cy + ey, cz + ez));
        }
        TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), boxes));
        float3 org(12.0f * RandomFloat01(st) - 6.0f, 12.0f * RandomFloat01(st) - 6.0f, 12.0f * RandomFloat01(st) - 6.0f);
        float3 dir(2.0f * RandomFloat01(st) - 1.0f, 2.0f * RandomFloat01(st) - 1.0f, 2.0f * RandomFloat01(st) - 1.0f);
        if (sqLength(dir) < 0.01f)
            dir = float3(1, 0, 0);
        const Ray r(org, normalize(dir));
        const int n = FlightMediumSegments(r, 0.001, 50.0, segs, 16);
        TASK_CHECK(n <= 16);
        // segments are ordered and non-overlapping
        double total = 0.0;
        for (int i = 0; i < n; ++i)
        {
            TASK_CHECK(segs[i].t1 > segs[i].t0);
            if (i > 0)
                TASK_CHECK(segs[i].t0 > segs[i - 1].t1);
            total += segs[i].t1 - segs[i].t0;
        }
        // one-shot total versus the segmented walk's available length
        const double fp = 10.0 * RandomFloat01(st);
        double avail = -1.0;
        const double tc = FlightAdvance(r, 0.001, 50.0, fp, &avail);
        TASK_CHECK(std::fabs(avail - total) < 1e-12);
        // test-side one-shot walk over the merged segments agrees with the
        // segmented advance, including the survival outcome
        double d = fp, tExpect = -1.0;
        for (int i = 0; i < n; ++i)
        {
            const double len = segs[i].t1 - segs[i].t0;
            if (d < len)
            {
                tExpect = segs[i].t0 + d;
                break;
            }
            d -= len;
        }
        if (tExpect < 0.0)
            TASK_CHECK(tc < 0.0);
        else
            TASK_CHECK(std::fabs(tc - tExpect) < 1e-12);
    }
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), std::vector<FlightBox>()));
    return 0;
}

// ---------------------------------------------------------------------------
// transport
// ---------------------------------------------------------------------------

int transport_config_gates()
{
    Fixture fx;
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), std::vector<FlightBox>()));
    TASK_CHECK(!FlightMediumEnabled());
    // disabled medium: the single-ray entry reproduces the original sky
    uint32_t state = 17;
    int rays = 0;
    float3 c = TraceFlight(Ray(float3(0, 100, 0), float3(0, 1, 0)), state, rays);
    TASK_CHECK(rays > 0);
    TASK_CHECK(std::fabs(c.getX() - 0.15f) < 1e-6f);
    TASK_CHECK(std::fabs(c.getY() - 0.21f) < 1e-6f);
    TASK_CHECK(std::fabs(c.getZ() - 0.3f) < 1e-6f);
    // enabling and disabling
    std::vector<FlightBox> boxes;
    boxes.push_back(Box(-6, -6, -6, 6, 6, 6));
    TASK_CHECK(ConfigureFlight(1.5, float3(0.9f, 0.9f, 0.9f), boxes));
    TASK_CHECK(FlightMediumEnabled());
    // full DrawTest path with the medium on
    const int w = 16, h = 12;
    std::vector<float> img(w * h * 4, 0.0f);
    UpdateTest(0, 0, w, h, 0);
    int raysOn = 0;
    DrawTest(0, 0, w, h, img.data(), raysOn, 0);
    double sumOn = 0.0;
    for (int i = 0; i < w * h; ++i)
    {
        for (int k = 0; k < 3; ++k)
        {
            const double v = img[4 * i + k];
            TASK_CHECK(std::isfinite(v) && v >= 0.0);
            sumOn += v;
        }
    }
    TASK_CHECK(raysOn > w * h);
    TASK_CHECK(sumOn > 0.0);
    // disabled again: the draw must match the original CPU baseline exactly
    TASK_CHECK(ConfigureFlight(1.0, float3(0.5f), std::vector<FlightBox>()));
    std::vector<float> img2(w * h * 4, 0.0f);
    int raysOff = 0;
    DrawTest(0, 0, w, h, img2.data(), raysOff, 0);
    double sumOff = 0.0;
    for (int i = 0; i < w * h; ++i)
        for (int k = 0; k < 3; ++k)
            sumOff += img2[4 * i + k];
    std::printf("transport_config_gates medium_sum=%.9f disabled_sum=%.9f rays_on=%d rays_off=%d\n", sumOn, sumOff, raysOn, raysOff);
    // disabled mode reproduces the original CPU draw (this toolchain prints
    // rays_off == 3830 and disabled_sum == 630.087393368, exactly the pure
    // baseline); tolerances absorb cross-toolchain float noise only
    TASK_CHECK(std::abs(raysOff - 3830) <= 64);
    TASK_CHECK(std::fabs(sumOff - 630.087393368) < 1e-3);
    TASK_CHECK(sumOn != sumOff);
    return 0;
}

int transport_absorption_analytic()
{
    Fixture fx;
    ParkAllSpheres();
    ZeroEmissives();
    const float3 sky(0.15f, 0.21f, 0.3f);
    FlightSetConstantSky(1, sky);
    const double sigma = 0.7;
    std::vector<FlightBox> boxes;
    boxes.push_back(Box(-1, 102, -1, 1, 104, 1));
    boxes.push_back(Box(-1, 106, -1, 1, 109, 1));
    TASK_CHECK(ConfigureFlight(sigma, float3(0.0f), boxes)); // albedo 0: pure absorption
    // analytic transmittance for a surface-origin ray: Su(sigma * L), L = 5
    const double p = (1.0 + sigma * 5.0 / 2.0) * std::exp(-sigma * 5.0);
    const Ray cam(float3(0, 100, 0), float3(0, 1, 0));
    const int N = 20000;
    Accum acc[3];
    uint32_t state = 777;
    for (int i = 0; i < N; ++i)
    {
        int rays = 0;
        const float3 c = TraceFlight(cam, state, rays);
        acc[0].add(c.getX());
        acc[1].add(c.getY());
        acc[2].add(c.getZ());
    }
    const double expect[3] = {0.15 * p, 0.21 * p, 0.3 * p};
    std::printf("transport_absorption_analytic N=%d mean=(%.6f %.6f %.6f) expect=(%.6f %.6f %.6f) stderr=(%.3g %.3g %.3g)\n",
                N, acc[0].mean(), acc[1].mean(), acc[2].mean(), expect[0], expect[1], expect[2],
                acc[0].stderr(), acc[1].stderr(), acc[2].stderr());
    for (int k = 0; k < 3; ++k)
        TASK_CHECK(std::fabs(acc[k].mean() - expect[k]) < 5.0 * acc[k].stderr() + 1e-5);
    // trajectory of one sample: the camera segment sees the full union length
    FlightEvent ev[8];
    int count = 0;
    FlightSetEventLog(ev, 8, &count);
    uint32_t st2 = 55;
    int rays = 0;
    TraceFlight(cam, st2, rays);
    FlightSetEventLog(0, 0, 0);
    TASK_CHECK(count >= 1);
    TASK_CHECK(ev[0].origin == SurfaceOrigin);
    TASK_CHECK(std::fabs(ev[0].available - 5.0) < 1e-9);
    if (!ev[0].collided)
        TASK_CHECK(std::fabs(ev[0].consumed - 5.0) < 1e-9);
    else
        TASK_CHECK(std::fabs(ev[0].consumed - ev[0].freePath) < 1e-12);
    return 0;
}

int transport_multi_scatter_sky()
{
    Fixture fx;
    ParkAllSpheres();
    ZeroEmissives();
    const float3 sky(0.15f, 0.21f, 0.3f);
    FlightSetConstantSky(1, sky);
    // thin, weak box: paths scatter a few times but essentially always escape
    const double sigma = 0.5;
    std::vector<FlightBox> boxes;
    boxes.push_back(Box(-1, 100.5f, -1, 1, 101, 1));
    TASK_CHECK(ConfigureFlight(sigma, float3(1.0f, 1.0f, 1.0f), boxes)); // albedo 1
    const Ray cam(float3(0, 100, 0), float3(0, 1, 0));
    const int N = 20000;
    std::vector<FlightEvent> events(64 * 1024);
    int count = 0;
    FlightSetEventLog(events.data(), (int)events.size(), &count);
    uint32_t state = 4242;
    int maxEventsInSample = 0;
    int prevCount = 0;
    for (int i = 0; i < N; ++i)
    {
        int rays = 0;
        const float3 c = TraceFlight(cam, state, rays);
        // albedo 1 and no lamps: every escaping path returns the sky exactly
        TASK_CHECK(std::fabs(c.getX() - 0.15f) < 1e-6f);
        TASK_CHECK(std::fabs(c.getY() - 0.21f) < 1e-6f);
        TASK_CHECK(std::fabs(c.getZ() - 0.3f) < 1e-6f);
        const int inSample = count - prevCount;
        if (inSample > maxEventsInSample)
            maxEventsInSample = inSample;
        prevCount = count;
    }
    FlightSetEventLog(0, 0, 0);
    TASK_CHECK(count <= (int)events.size());
    const int nEvents = count < (int)events.size() ? count : (int)events.size();
    int collisions = 0;
    for (int i = 0; i < nEvents; ++i)
        if (events[i].collided)
            ++collisions;
    std::printf("transport_multi_scatter_sky N=%d events=%d collisions=%d max_chain=%d\n", N, count, collisions, maxEventsInSample - 1);
    TASK_CHECK(collisions > 0);
    // multiple isotropic scattering happened: some sample collided 3+ times
    TASK_CHECK(maxEventsInSample - 1 >= 3);
    return 0;
}

int transport_origin_laws()
{
    Fixture fx;
    ParkAllSpheres();
    ZeroEmissives();
    FlightSetConstantSky(1, float3(0.15f, 0.21f, 0.3f));
    const double sigma = 1.3;
    std::vector<FlightBox> boxes;
    boxes.push_back(Box(-1, 100.5f, -1, 1, 103.5f, 1));
    TASK_CHECK(ConfigureFlight(sigma, float3(1.0f, 1.0f, 1.0f), boxes));
    const Ray cam(float3(0, 100, 0), float3(0, 1, 0));
    const int N = 5000;
    std::vector<FlightEvent> events(128 * 1024);
    int count = 0;
    FlightSetEventLog(events.data(), (int)events.size(), &count);
    uint32_t state = 8181;
    for (int i = 0; i < N; ++i)
    {
        int rays = 0;
        TraceFlight(cam, state, rays);
    }
    FlightSetEventLog(0, 0, 0);
    TASK_CHECK(count > N);
    TASK_CHECK(count <= (int)events.size());
    const int nEvents = count < (int)events.size() ? count : (int)events.size();
    Accum surf, coll;
    int lawViolations = 0;
    int firstOrigin = -1;
    for (int i = 0; i < nEvents; ++i)
    {
        const FlightEvent& ev = events[i];
        // the recorded sample must satisfy the recorded origin's CDF
        if (std::fabs(1.0 - RefSurvival(ev.origin, sigma, ev.freePath) - ev.u) > 1e-9)
            ++lawViolations;
        if (ev.origin == SurfaceOrigin)
            surf.add(ev.freePath);
        else
            coll.add(ev.freePath);
        if (i == 0)
            firstOrigin = ev.origin;
    }
    TASK_CHECK(lawViolations == 0);
    TASK_CHECK(firstOrigin == SurfaceOrigin); // camera rays are surface origins
    // collision events dominate in a thick box
    TASK_CHECK(coll.n > surf.n);
    const double meanS = surf.mean(), meanC = coll.mean();
    std::printf("transport_origin_laws N=%d events=%d surface_mean=%.6f expect=%.6f collision_mean=%.6f expect=%.6f\n",
                N, count, meanS, 1.5 / sigma, meanC, 2.0 / sigma);
    TASK_CHECK(std::fabs(meanS - 1.5 / sigma) < 5.0 * surf.stderr());
    TASK_CHECK(std::fabs(meanC - 2.0 / sigma) < 5.0 * coll.stderr());
    // the two laws are genuinely different in the production stream
    TASK_CHECK(std::fabs(meanS - meanC) > 0.2 / sigma);
    return 0;
}

int transport_reference_compare()
{
    Fixture fx;
    ParkAllSpheres();
    ZeroEmissives();
    const float3 sky(0.15f, 0.21f, 0.3f);
    FlightSetConstantSky(1, sky);
    const double sigma = 0.9;
    std::vector<FlightBox> boxes;
    boxes.push_back(Box(-1.5f, 100.5f, -1.5f, 1.5f, 103.5f, 1.5f));
    TASK_CHECK(ConfigureFlight(sigma, float3(0.5f, 0.5f, 0.5f), boxes));
    const Ray cam(float3(0, 100, 0), float3(0, 1, 0));
    const int N = 50000;
    Accum prod[3];
    uint32_t state = 90210;
    for (int i = 0; i < N; ++i)
    {
        int rays = 0;
        const float3 c = TraceFlight(cam, state, rays);
        prod[0].add(c.getX());
        prod[1].add(c.getY());
        prod[2].add(c.getZ());
    }
    // independent random-flight reference: same scene, own stream and code
    RefScene sc;
    sc.boxes = boxes;
    sc.sigma = sigma;
    sc.albedo[0] = sc.albedo[1] = sc.albedo[2] = 0.5;
    sc.sky[0] = 0.15;
    sc.sky[1] = 0.21;
    sc.sky[2] = 0.3;
    sc.medium = true;
    Accum ref[3];
    uint64_t rng = 555;
    const double ro[3] = {0, 100, 0};
    const double rd[3] = {0, 1, 0};
    for (int i = 0; i < N; ++i)
    {
        double out[3];
        RefTrace(sc, rng, ro, rd, 0, SurfaceOrigin, true, out);
        ref[0].add(out[0]);
        ref[1].add(out[1]);
        ref[2].add(out[2]);
    }
    std::printf("transport_reference_compare N=%d prod=(%.6f %.6f %.6f) ref=(%.6f %.6f %.6f) prod_stderr=%.3g ref_stderr=%.3g\n",
                N, prod[0].mean(), prod[1].mean(), prod[2].mean(), ref[0].mean(), ref[1].mean(), ref[2].mean(),
                prod[0].stderr(), ref[0].stderr());
    for (int k = 0; k < 3; ++k)
    {
        const double tol = 5.0 * std::sqrt(prod[k].stderr() * prod[k].stderr() + ref[k].stderr() * ref[k].stderr()) + 1e-5;
        TASK_CHECK(std::fabs(prod[k].mean() - ref[k].mean()) < tol);
    }
    return 0;
}

int transport_lamp_occlusion()
{
    Fixture fx;
    ParkAllSpheres();
    ZeroEmissives();
    // one lambert sphere and one finite sphere lamp
    FlightSetSphere(1, float3(0, 0, 0), 0.5f);
    FlightSetMaterial(1, FlightMatLambert, float3(0.8f, 0.4f, 0.4f), float3(0, 0, 0), 0, 0);
    FlightSetSphere(8, float3(0, 5, 0), 0.5f);
    FlightSetMaterial(8, FlightMatLambert, float3(0, 0, 0), float3(30, 25, 15), 0, 0);
    FlightSetConstantSky(1, float3(0, 0, 0)); // black sky: only the lamp contributes
    const double sigma = 0.8;
    std::vector<FlightBox> boxes;
    boxes.push_back(Box(-2, 1.5f, -2, 2, 4, 2));
    TASK_CHECK(ConfigureFlight(sigma, float3(0.7f, 0.7f, 0.7f), boxes));
    // camera ray hits the lambert sphere without crossing the medium box
    const Ray cam(float3(0.2f, 1.0f, 0), float3(0, -1, 0));
    // the solid arrives before any medium: the camera segment has no medium
    {
        FlightEvent ev[4];
        int count = 0;
        FlightSetEventLog(ev, 4, &count);
        uint32_t st = 99;
        int rays = 0;
        TraceFlight(cam, st, rays);
        FlightSetEventLog(0, 0, 0);
        TASK_CHECK(count >= 1);
        TASK_CHECK(ev[0].origin == SurfaceOrigin);
        TASK_CHECK(ev[0].available == 0.0);
        TASK_CHECK(ev[0].collided == 0);
    }
    const int N = 60000;
    Accum prod[3];
    uint32_t state = 31337;
    for (int i = 0; i < N; ++i)
    {
        int rays = 0;
        const float3 c = TraceFlight(cam, state, rays);
        prod[0].add(c.getX());
        prod[1].add(c.getY());
        prod[2].add(c.getZ());
    }
    // independent reference with the same scene
    RefScene sc;
    sc.boxes = boxes;
    sc.sigma = sigma;
    sc.albedo[0] = sc.albedo[1] = sc.albedo[2] = 0.7;
    sc.medium = true;
    RefScene::Sphere lambert = {{0, 0, 0}, 0.5, 0};
    RefScene::Sphere lamp = {{0, 5, 0}, 0.5, 1};
    sc.spheres.push_back(lambert);
    sc.spheres.push_back(lamp);
    RefScene::Mat mLambert = {{0.8, 0.4, 0.4}, {0, 0, 0}};
    RefScene::Mat mLamp = {{0, 0, 0}, {30, 25, 15}};
    sc.mats.push_back(mLambert);
    sc.mats.push_back(mLamp);
    Accum ref[3];
    uint64_t rng = 777777;
    const double ro[3] = {0.2, 1.0, 0};
    const double rd[3] = {0, -1, 0};
    for (int i = 0; i < N; ++i)
    {
        double out[3];
        RefTrace(sc, rng, ro, rd, 0, SurfaceOrigin, true, out);
        ref[0].add(out[0]);
        ref[1].add(out[1]);
        ref[2].add(out[2]);
    }
    std::printf("transport_lamp_occlusion N=%d prod=(%.6f %.6f %.6f) ref=(%.6f %.6f %.6f) prod_stderr=%.3g ref_stderr=%.3g\n",
                N, prod[0].mean(), prod[1].mean(), prod[2].mean(), ref[0].mean(), ref[1].mean(), ref[2].mean(),
                prod[0].stderr(), ref[0].stderr());
    TASK_CHECK(prod[0].mean() + prod[1].mean() + prod[2].mean() > 0.01);
    for (int k = 0; k < 3; ++k)
    {
        const double tol = 5.0 * std::sqrt(prod[k].stderr() * prod[k].stderr() + ref[k].stderr() * ref[k].stderr()) + 1e-5;
        TASK_CHECK(std::fabs(prod[k].mean() - ref[k].mean()) < tol);
    }
    // occlusion: an absorbing sphere fully enclosing the lamp blocks it from
    // everywhere, so every sample is exactly zero
    FlightSetSphere(3, float3(0, 5, 0), 1.0f);
    FlightSetMaterial(3, FlightMatLambert, float3(0, 0, 0), float3(0, 0, 0), 0, 0);
    uint32_t st2 = 4141;
    for (int i = 0; i < 2000; ++i)
    {
        int rays = 0;
        const float3 c = TraceFlight(cam, st2, rays);
        TASK_CHECK(c.getX() == 0.0f && c.getY() == 0.0f && c.getZ() == 0.0f);
    }
    return 0;
}

int transport_emission_attribution()
{
    Fixture fx;
    ParkAllSpheres();
    ZeroEmissives();
    // big lamp above a thin medium slab
    FlightSetSphere(8, float3(0, 5, 0), 3.0f);
    FlightSetMaterial(8, FlightMatLambert, float3(0, 0, 0), float3(30, 25, 15), 0, 0);
    const float3 sky(0.15f, 0.21f, 0.3f);
    FlightSetConstantSky(1, sky);
    const double sigma = 5.0;
    std::vector<FlightBox> boxes;
    boxes.push_back(Box(-3, 1, -3, 3, 1.5f, 3));
    TASK_CHECK(ConfigureFlight(sigma, float3(1.0f, 1.0f, 1.0f), boxes));
    // the sky is never suppressed, even after direct estimates
    {
        uint32_t st = 5;
        int rays = 0;
        const float3 csky = TraceFlight(Ray(float3(0, 0, 0), float3(1, 0, 0)), st, rays);
        TASK_CHECK(std::fabs(csky.getX() - 0.15f) < 1e-6f);
        TASK_CHECK(std::fabs(csky.getY() - 0.21f) < 1e-6f);
        TASK_CHECK(std::fabs(csky.getZ() - 0.3f) < 1e-6f);
    }
    const Ray cam(float3(0, 0, 0), float3(0, 1, 0));
    const int N = 40000;
    Accum prod[3];
    uint32_t state = 2024;
    for (int i = 0; i < N; ++i)
    {
        int rays = 0;
        const float3 c = TraceFlight(cam, state, rays);
        prod[0].add(c.getX());
        prod[1].add(c.getY());
        prod[2].add(c.getZ());
    }
    // reference: lamp emission hit right after a collision belongs to the
    // collision's direct estimate and is not counted again
    RefScene sc;
    sc.boxes = boxes;
    sc.sigma = sigma;
    sc.albedo[0] = sc.albedo[1] = sc.albedo[2] = 1.0;
    sc.sky[0] = 0.15;
    sc.sky[1] = 0.21;
    sc.sky[2] = 0.3;
    sc.medium = true;
    RefScene::Sphere lamp = {{0, 5, 0}, 3.0, 0};
    sc.spheres.push_back(lamp);
    RefScene::Mat mLamp = {{0, 0, 0}, {30, 25, 15}};
    sc.mats.push_back(mLamp);
    Accum ref[3];
    uint64_t rng = 131313;
    const double ro[3] = {0, 0, 0};
    const double rd[3] = {0, 1, 0};
    for (int i = 0; i < N; ++i)
    {
        double out[3];
        RefTrace(sc, rng, ro, rd, 0, SurfaceOrigin, true, out);
        ref[0].add(out[0]);
        ref[1].add(out[1]);
        ref[2].add(out[2]);
    }
    std::printf("transport_emission_attribution N=%d prod=(%.6f %.6f %.6f) ref=(%.6f %.6f %.6f) prod_stderr=%.3g ref_stderr=%.3g\n",
                N, prod[0].mean(), prod[1].mean(), prod[2].mean(), ref[0].mean(), ref[1].mean(), ref[2].mean(),
                prod[0].stderr(), ref[0].stderr());
    TASK_CHECK(prod[0].mean() > 1.0); // direct lamp hits plus collision estimates
    for (int k = 0; k < 3; ++k)
    {
        const double tol = 5.0 * std::sqrt(prod[k].stderr() * prod[k].stderr() + ref[k].stderr() * ref[k].stderr()) + 1e-5;
        TASK_CHECK(std::fabs(prod[k].mean() - ref[k].mean()) < tol);
    }
    return 0;
}

int transport_depth_cutoff()
{
    Fixture fx;
    ParkAllSpheres();
    ZeroEmissives();
    FlightSetConstantSky(1, float3(0.2f, 0.4f, 0.6f));
    const double sigma = 2.0;
    std::vector<FlightBox> boxes;
    boxes.push_back(Box(-50, -50, -50, 50, 50, 50));
    TASK_CHECK(ConfigureFlight(sigma, float3(1.0f, 1.0f, 1.0f), boxes));
    // with the medium everywhere and no lamps, paths starting deep inside the
    // box collide until the shared scatter depth is exhausted (the sky is
    // unreachable): every sample is exactly zero
    const Ray cam(float3(0, 0, 0), float3(0, 0, -1));
    uint32_t st = 60606;
    for (int i = 0; i < 2000; ++i)
    {
        int rays = 0;
        const float3 c = TraceFlight(cam, st, rays);
        TASK_CHECK(c.getX() == 0.0f && c.getY() == 0.0f && c.getZ() == 0.0f);
    }
    // adding a lamp near the path gives positive direct estimates up to the
    // depth end
    FlightSetSphere(8, float3(0, 0, -3), 1.5f);
    FlightSetMaterial(8, FlightMatLambert, float3(0, 0, 0), float3(30, 25, 15), 0, 0);
    const int N = 40000;
    Accum prod[3];
    uint32_t state = 11223;
    for (int i = 0; i < N; ++i)
    {
        int rays = 0;
        const float3 c = TraceFlight(cam, state, rays);
        prod[0].add(c.getX());
        prod[1].add(c.getY());
        prod[2].add(c.getZ());
    }
    RefScene sc;
    sc.boxes = boxes;
    sc.sigma = sigma;
    sc.albedo[0] = sc.albedo[1] = sc.albedo[2] = 1.0;
    sc.sky[0] = 0.2;
    sc.sky[1] = 0.4;
    sc.sky[2] = 0.6;
    sc.medium = true;
    RefScene::Sphere lamp = {{0, 0, -3}, 1.5, 0};
    sc.spheres.push_back(lamp);
    RefScene::Mat mLamp = {{0, 0, 0}, {30, 25, 15}};
    sc.mats.push_back(mLamp);
    Accum ref[3];
    uint64_t rng = 989898;
    const double ro[3] = {0, 0, 0};
    const double rd[3] = {0, 0, -1};
    for (int i = 0; i < N; ++i)
    {
        double out[3];
        RefTrace(sc, rng, ro, rd, 0, SurfaceOrigin, true, out);
        ref[0].add(out[0]);
        ref[1].add(out[1]);
        ref[2].add(out[2]);
    }
    std::printf("transport_depth_cutoff N=%d prod=(%.6f %.6f %.6f) ref=(%.6f %.6f %.6f) prod_stderr=%.3g ref_stderr=%.3g\n",
                N, prod[0].mean(), prod[1].mean(), prod[2].mean(), ref[0].mean(), ref[1].mean(), ref[2].mean(),
                prod[0].stderr(), ref[0].stderr());
    TASK_CHECK(prod[0].mean() > 0.0);
    for (int k = 0; k < 3; ++k)
    {
        const double tol = 5.0 * std::sqrt(prod[k].stderr() * prod[k].stderr() + ref[k].stderr() * ref[k].stderr()) + 1e-5;
        TASK_CHECK(std::fabs(prod[k].mean() - ref[k].mean()) < tol);
    }
    return 0;
}

int transport_event_log_consistency()
{
    Fixture fx;
    ParkAllSpheres();
    ZeroEmissives();
    FlightSetConstantSky(1, float3(0.15f, 0.21f, 0.3f));
    const double sigma = 1.1;
    std::vector<FlightBox> boxes;
    boxes.push_back(Box(-2, 100.5f, -2, 2, 101.5f, 2));
    boxes.push_back(Box(-2, 103, -2, 2, 104, 2));
    boxes.push_back(Box(-2, 105, -2, 2, 108, 2));
    TASK_CHECK(ConfigureFlight(sigma, float3(0.6f, 0.6f, 0.6f), boxes));
    const Ray cam(float3(0, 100, 0), float3(0, 1, 0));
    // one-shot segmentation of the camera ray
    FlightSegment segs[8];
    TASK_CHECK(FlightMediumSegments(cam, 0.001, 1.0e7, segs, 8) == 3);
    double total = 0.0;
    for (int i = 0; i < 3; ++i)
        total += segs[i].t1 - segs[i].t0;
    TASK_CHECK(std::fabs(total - 5.0) < 1e-12);
    // trace samples and compare every camera-segment event with the one-shot
    // form and with the public segmented advance
    std::vector<FlightEvent> events(4096);
    int count = 0;
    FlightSetEventLog(events.data(), (int)events.size(), &count);
    const int M = 300;
    uint32_t state = 8888;
    int starts[300];
    for (int i = 0; i < M; ++i)
    {
        starts[i] = count;
        int rays = 0;
        TraceFlight(cam, state, rays);
    }
    FlightSetEventLog(0, 0, 0);
    TASK_CHECK(count <= (int)events.size());
    int collisions = 0, survivals = 0;
    for (int i = 0; i < M; ++i)
    {
        const FlightEvent& ev = events[starts[i]];
        TASK_CHECK(ev.origin == SurfaceOrigin);
        // production segmented walk versus the one-shot union length
        TASK_CHECK(std::fabs(ev.available - total) < 1e-12);
        // public segmented advance of the same free path
        double avail2 = -1.0;
        const double tc = FlightAdvance(cam, 0.001, 1.0e7, ev.freePath, &avail2);
        TASK_CHECK(std::fabs(avail2 - total) < 1e-12);
        // test-side one-shot walk over the merged segments
        double d = ev.freePath, tExpect = -1.0;
        for (int s = 0; s < 3; ++s)
        {
            const double len = segs[s].t1 - segs[s].t0;
            if (d < len)
            {
                tExpect = segs[s].t0 + d;
                break;
            }
            d -= len;
        }
        if (ev.collided)
        {
            ++collisions;
            TASK_CHECK(tc >= 0.0 && tExpect >= 0.0);
            TASK_CHECK(std::fabs(tc - tExpect) < 1e-12);
            // recorded collision position matches the walked distance
            const double px = 0.0, py = 100.0 + tExpect, pz = 0.0;
            TASK_CHECK(std::fabs(ev.position.getX() - px) < 2e-5);
            TASK_CHECK(std::fabs(ev.position.getY() - py) < 2e-5);
            TASK_CHECK(std::fabs(ev.position.getZ() - pz) < 2e-5);
            TASK_CHECK(ev.consumed == ev.freePath);
        }
        else
        {
            ++survivals;
            TASK_CHECK(tc < 0.0 && tExpect < 0.0);
            TASK_CHECK(ev.consumed == ev.available);
        }
    }
    TASK_CHECK(collisions > 0 && survivals > 0);
    std::printf("transport_event_log_consistency M=%d collisions=%d survivals=%d\n", M, collisions, survivals);
    return 0;
}

} // namespace

const struct task_case task_cases[] = {
    {"laws", "cdf_moments", &laws_cdf_moments},
    {"laws", "quantile_inverse", &laws_quantile_inverse},
    {"laws", "sampling_moments", &laws_sampling_moments},
    {"laws", "invalid_args", &laws_invalid_args},
    {"segments", "single_box", &segments_single_box},
    {"segments", "overlap_merge", &segments_overlap_merge},
    {"segments", "separated_gap", &segments_separated_gap},
    {"segments", "advance_walk", &segments_advance_walk},
    {"segments", "one_shot_vs_walk", &segments_one_shot_vs_walk},
    {"transport", "config_gates", &transport_config_gates},
    {"transport", "absorption_analytic", &transport_absorption_analytic},
    {"transport", "multi_scatter_sky", &transport_multi_scatter_sky},
    {"transport", "origin_laws", &transport_origin_laws},
    {"transport", "reference_compare", &transport_reference_compare},
    {"transport", "lamp_occlusion", &transport_lamp_occlusion},
    {"transport", "emission_attribution", &transport_emission_attribution},
    {"transport", "depth_cutoff", &transport_depth_cutoff},
    {"transport", "event_log_consistency", &transport_event_log_consistency},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
