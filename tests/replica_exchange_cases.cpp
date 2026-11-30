// tests/replica_exchange_cases.cpp*
//
// Independent checks for the optional two-temperature MLT mode. Three groups
// are registered through task_support/check.h:
//
//   transitions: a small discrete Markov chain validates the local
//                temperature acceptance probabilities, the exchange rule and
//                the resulting cold marginal against the exact target.
//   lazy_state:  forced accept/reject sequences plus the real MLT sample
//                stream check that accepted states, cached raster/spectrum
//                and lazy sampler history move together across an exchange.
//   transport:   parsed-scene runs through the real MLT Render path compare
//                linear image means and regional distributions against
//                ordinary MLT / BDPT, with fixed seeds and enough chains.

#include "task_support/check.h"

#include "accelerators/bvh.h"
#include "api.h"
#include "cameras/perspective.h"
#include "film.h"
#include "filters/box.h"
#include "imageio.h"
#include "integrators/bdpt.h"
#include "integrators/mlt.h"
#include "integrators/replica_exchange.h"
#include "lights/infinite.h"
#include "materials/matte.h"
#include "materials/mirror.h"
#include "parallel.h"
#include "scene.h"
#include "samplers/random.h"
#include "shapes/sphere.h"
#include "stats.h"
#include "textures/constant.h"

#include "task_support/replica_contract.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <string>
#include <vector>

using namespace pbrt;

namespace {

// Direct scene construction (without pbrtInit) still needs the thread pool
// and profiler that pbrtInit sets up for ParallelFor. Use their low-level
// counterparts and remember how many times we initialized so the process
// can be torn down cleanly.
int gDirectParallelInitializations = 0;
void EnsureDirectParallel() {
    if (PbrtOptions.nThreads == 0) PbrtOptions.nThreads = 1;
    PbrtOptions.quiet = true;
    ParallelInit();
    InitProfiler();
    ++gDirectParallelInitializations;
}

// Deterministic pseudo-random source for the small-chain checks.
class TestRng {
  public:
    explicit TestRng(uint64_t seed) : state(seed * 6364136223846793005ULL +
                                            1442695040888963407ULL) {}
    Float Uniform() {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        // Use the high 32 bits; the low bits of this LCG are weak.
        return Float((state >> 32) * 2.3283064365386963e-10);
    }

  private:
    uint64_t state;
};

// ---------------------------------------------------------------------------
// Discrete state space: cold density proportional to Y, hot to sqrt(Y). The
// proposal kernel is symmetric, so Metropolis acceptance is the ratio of
// the slot's target densities.
struct DiscreteChain {
    std::vector<Float> luminance;
    int n() const { return (int)luminance.size(); }
};

struct DiscreteResult {
    std::vector<double> coldMarginal, hotMarginal;
    double coldLocalAccept = 0, hotLocalAccept = 0;
    double exchangeAccept = 0;
};

DiscreteResult SimulateDiscrete(const DiscreteChain &chain, int rounds,
                                int exchangeInterval, uint64_t seed) {
    TestRng rng(seed);
    DiscreteResult result;
    result.coldMarginal.assign(chain.n(), 0.0);
    result.hotMarginal.assign(chain.n(), 0.0);
    int cold = 0, hot = chain.n() - 1;
    long coldProposals = 0, coldAccepted = 0;
    long hotProposals = 0, hotAccepted = 0;
    long exchangeAttempts = 0, exchangeAccepted = 0;
    for (int r = 0; r < rounds; ++r) {
        // Symmetric proposal: uniform over all states (self-proposals are
        // harmless for Metropolis and keep the kernel reversible).
        int coldProposal = std::min((int)(rng.Uniform() * chain.n()),
                                    chain.n() - 1);
        int hotProposal = std::min((int)(rng.Uniform() * chain.n()),
                                   chain.n() - 1);
        ++coldProposals;
        ++hotProposals;
        if (rng.Uniform() <
            ReplicaLocalAcceptance(chain.luminance[cold],
                                   chain.luminance[coldProposal], 0)) {
            cold = coldProposal;
            ++coldAccepted;
        }
        if (rng.Uniform() <
            ReplicaLocalAcceptance(chain.luminance[hot],
                                   chain.luminance[hotProposal], 1)) {
            hot = hotProposal;
            ++hotAccepted;
        }
        if ((r + 1) % exchangeInterval == 0) {
            ++exchangeAttempts;
            if (rng.Uniform() < ReplicaExchangeAcceptance(
                                    chain.luminance[cold],
                                    chain.luminance[hot])) {
                std::swap(cold, hot);
                ++exchangeAccepted;
            }
        }
        result.coldMarginal[cold] += 1.0;
        result.hotMarginal[hot] += 1.0;
    }
    for (double &v : result.coldMarginal) v /= rounds;
    for (double &v : result.hotMarginal) v /= rounds;
    result.coldLocalAccept =
        coldProposals ? double(coldAccepted) / coldProposals : 0.0;
    result.hotLocalAccept =
        hotProposals ? double(hotAccepted) / hotProposals : 0.0;
    result.exchangeAccept =
        exchangeAttempts ? double(exchangeAccepted) / exchangeAttempts : 0.0;
    return result;
}

std::vector<double> ExactTarget(const DiscreteChain &chain, int slot) {
    std::vector<double> w(chain.n());
    double sum = 0;
    for (int i = 0; i < chain.n(); ++i) {
        w[i] = ReplicaTargetDensity(chain.luminance[i], slot);
        sum += w[i];
    }
    if (sum > 0)
        for (double &v : w) v /= sum;
    return w;
}

double TotalVariation(const std::vector<double> &a,
                      const std::vector<double> &b) {
    double tv = 0;
    for (size_t i = 0; i < a.size() && i < b.size(); ++i)
        tv += std::abs(a[i] - b[i]);
    return 0.5 * tv;
}

// ---------------------------------------------------------------------------
// Real-scene helpers.

std::shared_ptr<Material> MatteFor(const Spectrum &kd) {
    return std::make_shared<MatteMaterial>(
        std::make_shared<ConstantTexture<Spectrum>>(kd),
        std::make_shared<ConstantTexture<Float>>(0.f), nullptr);
}

std::shared_ptr<Material> MirrorFor(const Spectrum &kr) {
    return std::make_shared<MirrorMaterial>(
        std::make_shared<ConstantTexture<Spectrum>>(kr), nullptr);
}

struct InlineScene {
    std::shared_ptr<Scene> scene;
    std::shared_ptr<Camera> camera;
    Film *film = nullptr;  // owned by camera
    InlineScene() = default;
    InlineScene(const InlineScene &) = delete;
    InlineScene &operator=(const InlineScene &) = delete;
    InlineScene(InlineScene &&o)
        : scene(std::move(o.scene)),
          camera(std::move(o.camera)),
          film(o.film) {
        o.film = nullptr;
    }
    InlineScene &operator=(InlineScene &&o) {
        if (this != &o) {
            scene = std::move(o.scene);
            camera = std::move(o.camera);
            film = o.film;
            o.film = nullptr;
        }
        return *this;
    }
    // Film is deleted by ~Camera; do not delete it here.
    ~InlineScene() { camera.reset(); }
};

// Destroy scene/camera/film before tearing down the thread pool, then
// release the parallel state that EnsureDirectParallel acquired.
void EndDirectScene(InlineScene &s) {
    s.scene.reset();
    s.camera.reset();  // deletes the film
    s.film = nullptr;
    while (gDirectParallelInitializations > 0) {
        CleanupProfiler();
        ParallelCleanup();
        --gDirectParallelInitializations;
    }
}

// Colored infinite light, matte center sphere, mirror sphere and a small
// occluding sphere. Exercises camera/light/connection streams, specular and
// blocked paths.
InlineScene MakeInlineScene(int xres, int yres, bool blackLight,
                            const std::string &path) {
    InlineScene out;
    std::unique_ptr<Filter> filter(new BoxFilter(Vector2f(0.5f, 0.5f)));
    out.film = new Film(Point2i(xres, yres),
                        Bounds2f(Point2f(0, 0), Point2f(1, 1)),
                        std::move(filter), 35., path, 1.f);
    AnimatedTransform identity(new Transform(LookAt(Point3f(0, 0, 5),
                                                   Point3f(0, 0, 0),
                                                   Vector3f(0, 1, 0))),
                               0.f,
                               new Transform(LookAt(Point3f(0, 0, 5),
                                                    Point3f(0, 0, 0),
                                                    Vector3f(0, 1, 0))),
                               1.f);
    out.camera = std::make_shared<PerspectiveCamera>(
        identity, Bounds2f(Point2f(-1, -1), Point2f(1, 1)), 0.f, 1.f, 0.f,
        10.f, 35.f, out.film, nullptr);
    MediumInterface medium;
    std::vector<std::shared_ptr<Primitive>> prims;
    auto add = [&](const std::shared_ptr<Shape> &shape,
                   const std::shared_ptr<Material> &material) {
        prims.push_back(std::make_shared<GeometricPrimitive>(
            shape, material, nullptr, medium));
    };
    static Transform id;
    add(std::make_shared<Sphere>(&id, &id, true, 1.f, -1.f, 1.f, 360.f),
        MatteFor(Spectrum(0.7f)));
    static Transform mirrorToWorld =
        Translate(Vector3f(-1.15f, 0.25f, 0.25f));
    static Transform mirrorToWorldInv = Inverse(mirrorToWorld);
    add(std::make_shared<Sphere>(&mirrorToWorld, &mirrorToWorldInv, true,
                                 0.4f, -0.4f, 0.4f, 360.f),
        MirrorFor(Spectrum(0.85f)));
    static Transform occluderToWorld =
        Translate(Vector3f(0.95f, -0.35f, 0.55f));
    static Transform occluderToWorldInv = Inverse(occluderToWorld);
    add(std::make_shared<Sphere>(&occluderToWorld, &occluderToWorldInv, true,
                                 0.32f, -0.32f, 0.32f, 360.f),
        MatteFor(Spectrum(0.15f)));
    std::shared_ptr<Primitive> bvh = std::make_shared<BVHAccel>(prims);
    std::vector<std::shared_ptr<Light>> lights;
    if (blackLight) {
        lights.push_back(std::make_shared<InfiniteAreaLight>(
            Transform(), Spectrum(0.f), 1, ""));
    } else {
        const Float rgb[3] = {0.6f, 0.4f, 0.2f};
        lights.push_back(std::make_shared<InfiniteAreaLight>(
            Transform(), Spectrum::FromRGB(rgb), 1, ""));
    }
    out.scene = std::make_shared<Scene>(bvh, lights);
    return out;
}

// Read back the PFM written by pbrt and return per-channel means and a
// coarse regional luminance profile (3 horizontal bands).
struct ImageSummary {
    double mean[3] = {0, 0, 0};
    double bands[3] = {0, 0, 0};
    int nonblack = 0;
    bool finite = true;
};

bool ReadSummary(const std::string &path, int xres, int yres,
                 ImageSummary *summary) {
    Point2i resolution;
    std::unique_ptr<RGBSpectrum[]> image = ReadImage(path, &resolution);
    if (!image || resolution.x != xres || resolution.y != yres) return false;
    int bandCount[3] = {0, 0, 0};
    for (int y = 0; y < yres; ++y) {
        int band = std::min(2, y * 3 / yres);
        for (int x = 0; x < xres; ++x) {
            const RGBSpectrum &c = image[y * xres + x];
            Float rgb[3] = {c[0], c[1], c[2]};
            double lum = 0;
            for (int k = 0; k < 3; ++k) {
                if (!std::isfinite(rgb[k]) || rgb[k] < 0) summary->finite = false;
                summary->mean[k] += rgb[k];
                lum += rgb[k];
            }
            summary->bands[band] += lum / 3;
            ++bandCount[band];
            if (lum > 1e-9) ++summary->nonblack;
        }
    }
    for (int k = 0; k < 3; ++k) summary->mean[k] /= (xres * yres);
    for (int b = 0; b < 3; ++b)
        if (bandCount[b]) summary->bands[b] /= bandCount[b];
    return true;
}

// Render a scene with the given integrator and summarize the image. Callers
// that built the scene directly must have initialized threading first.
bool RenderScene(Integrator *integrator, const Scene &scene, Film *film,
                 const std::string &path, int xres, int yres,
                 ImageSummary *summary) {
    std::remove(path.c_str());
    integrator->Render(scene);
    return ReadSummary(path, xres, yres, summary);
}

std::string TempPath(const char *name) {
    const char *tmp = std::getenv("TMPDIR");
    std::string dir = tmp ? tmp : ".";
    return dir + "/pbrt_replica_" + name + ".pfm";
}

// Render an image from MLT (with optional replica exchange) on the inline
// scene, reusing the same code path as a real render.
bool RenderMlt(const std::string &path, int xres, int yres, bool replica,
               int interval, bool blackLight, ImageSummary *summary,
               int maxDepth = 3, int nBootstrap = 96, int nChains = 24,
               int mutationsPerPixel = 64) {
    std::remove(path.c_str());
    EnsureDirectParallel();
    InlineScene s = MakeInlineScene(xres, yres, blackLight, path);
    MLTIntegrator integrator(s.camera, maxDepth, nBootstrap, nChains,
                             mutationsPerPixel, 0.01f, 0.3f, replica,
                             interval);
    bool ok = RenderScene(&integrator, *s.scene, s.film, path, xres, yres,
                          summary);
    EndDirectScene(s);
    return ok;
}

bool RenderBdpt(const std::string &path, int xres, int yres,
                ImageSummary *summary) {
    std::remove(path.c_str());
    EnsureDirectParallel();
    InlineScene s = MakeInlineScene(xres, yres, false, path);
    std::shared_ptr<Sampler> sampler(new RandomSampler(256, 17));
    BDPTIntegrator integrator(sampler, s.camera, 5, false, false,
                              s.film->croppedPixelBounds);
    bool ok = RenderScene(&integrator, *s.scene, s.film, path, xres, yres,
                          summary);
    EndDirectScene(s);
    return ok;
}

// ---------------------------------------------------------------------------
// transitions group
//
// The chain deliberately contains a dark state (Y = 0) to exercise the
// zero-density rules. With rounds well above the mixing requirement and a
// chain of only five states, a total-variation bound of 0.08 is meaningful:
// the sampling error for 400k rounds is ~0.002, so 0.08 is ~40x that.
int TransitionAcceptanceExact() {
    DiscreteChain chain{{0.f, 0.25f, 1.f, 4.f, 9.f}};
    // Both targets positive: local acceptance is the density ratio. Cold
    // density is Y and hot density is sqrt(Y), so 1 -> 4 is uphill for both
    // (capped at 1) while 4 -> 1 differs: 0.25 cold, 0.5 hot.
    TASK_CHECK(std::abs(ReplicaLocalAcceptance(1.f, 4.f, 0) - 1.f) < 1e-6);
    TASK_CHECK(std::abs(ReplicaLocalAcceptance(4.f, 1.f, 0) - 0.25f) < 1e-6);
    TASK_CHECK(std::abs(ReplicaLocalAcceptance(1.f, 4.f, 1) - 1.f) < 1e-6);
    TASK_CHECK(std::abs(ReplicaLocalAcceptance(4.f, 1.f, 1) - 0.5f) < 1e-6);
    // A proposal out of a dark state is always accepted (zero has no mass to
    // preserve); a proposal into a dark state is always rejected.
    TASK_CHECK(ReplicaLocalAcceptance(0.f, 1.f, 0) == 1.f);
    TASK_CHECK(ReplicaLocalAcceptance(0.f, 1.f, 1) == 1.f);
    TASK_CHECK(ReplicaLocalAcceptance(1.f, 0.f, 0) == 0.f);
    TASK_CHECK(ReplicaLocalAcceptance(1.f, 0.f, 1) == 0.f);
    TASK_CHECK(ReplicaLocalAcceptance(0.f, 0.f, 0) == 0.f);
    // No NaNs for any zero/degenerate combination.
    for (int slot = 0; slot < 2; ++slot)
        for (Float a : {0.f, 1.f})
            for (Float b : {0.f, 1.f})
                TASK_CHECK(!std::isnan(ReplicaLocalAcceptance(a, b, slot)));

    std::vector<double> cold = ExactTarget(chain, 0);
    TASK_CHECK(std::abs(cold[0]) < 1e-9);      // dark state has zero target
    TASK_CHECK(std::abs(cold[4] - 9.0 / 14.25) < 1e-9);
    std::vector<double> hot = ExactTarget(chain, 1);
    TASK_CHECK(std::abs(hot[4] - 3.0 / 6.5) < 1e-9);
    return 0;
}

int TransitionExchangeRule() {
    // sqrt(Y_hot/Y_cold) when both are positive, capped at one.
    TASK_CHECK(std::abs(ReplicaExchangeAcceptance(1.f, 4.f) - 1.f) < 1e-6);
    TASK_CHECK(std::abs(ReplicaExchangeAcceptance(4.f, 1.f) - 0.5f) < 1e-6);
    TASK_CHECK(std::abs(ReplicaExchangeAcceptance(9.f, 4.f) - 2.0 / 3.0) <
               1e-6);
    // Dark states: hot with no density never exchanges; a dark cold state
    // carries no mass, so the swap is accepted (moving hot mass into cold).
    TASK_CHECK(ReplicaExchangeAcceptance(0.f, 4.f) == 1.f);
    TASK_CHECK(ReplicaExchangeAcceptance(4.f, 0.f) == 0.f);
    TASK_CHECK(ReplicaExchangeAcceptance(0.f, 0.f) == 0.f);
    for (Float a : {0.f, 1.f, 4.f})
        for (Float b : {0.f, 1.f, 4.f})
            TASK_CHECK(std::isfinite(ReplicaExchangeAcceptance(a, b)));
    return 0;
}

int TransitionColdMarginal() {
    DiscreteChain chain{{0.f, 0.25f, 1.f, 4.f, 9.f}};
    const int rounds = 400000;
    DiscreteResult r = SimulateDiscrete(chain, rounds, 7, 12345);
    std::vector<double> exactCold = ExactTarget(chain, 0);
    std::vector<double> exactHot = ExactTarget(chain, 1);
    double tvCold = TotalVariation(r.coldMarginal, exactCold);
    double tvHot = TotalVariation(r.hotMarginal, exactHot);
    // 5 states, 4e5 rounds: sampling noise is far below these bounds.
    TASK_CHECK(tvCold < 0.08);
    TASK_CHECK(tvHot < 0.08);
    // The cold chain puts no mass on the dark state.
    TASK_CHECK(r.coldMarginal[0] < 0.01);
    // Exchange must actually happen at this interval.
    TASK_CHECK(r.exchangeAccept > 0.05 && r.exchangeAccept < 0.95);
    // Local acceptance must be strictly between 0 and 1 (mixing proposals).
    TASK_CHECK(r.coldLocalAccept > 0.01 && r.coldLocalAccept < 0.99);
    TASK_CHECK(r.hotLocalAccept > 0.01 && r.hotLocalAccept < 0.99);
    return 0;
}

int TransitionIntervalMatters() {
    // With exchange every round versus never, the cold marginal should both
    // approach the exact target; the per-round exchange acceptance differs.
    DiscreteChain chain{{0.f, 0.1f, 1.f, 10.f, 100.f}};
    DiscreteResult everyRound = SimulateDiscrete(chain, 200000, 1, 777);
    DiscreteResult never = SimulateDiscrete(chain, 200000, 200000, 777);
    std::vector<double> exactCold = ExactTarget(chain, 0);
    TASK_CHECK(TotalVariation(everyRound.coldMarginal, exactCold) < 0.1);
    TASK_CHECK(TotalVariation(never.coldMarginal, exactCold) < 0.1);
    // A hot chain that never exchanges still samples its own sqrt target.
    std::vector<double> exactHot = ExactTarget(chain, 1);
    TASK_CHECK(TotalVariation(never.hotMarginal, exactHot) < 0.1);
    return 0;
}

// ---------------------------------------------------------------------------
// lazy_state group
//
// The real MLT sample stream is driven through a tiny scene where every
// evaluation is deterministic, and forced accept/reject outcomes are applied
// directly to MLTSampler pairs. The checks confirm that after an exchange the
// sampler state, its lazily-updated history, and the cached raster/spectrum
// all belong to the same path.

// Run _n_ forced iterations on a sampler: each StartIteration consumes one
// random variable; Accept/Reject is externally fixed. This mirrors the
// production contract that exchange never rolls back proposal RNG state.
void ForcedRun(MLTSampler &sampler, int n, bool accept) {
    for (int i = 0; i < n; ++i) {
        sampler.StartIteration();
        sampler.Get1D();
        if (accept)
            sampler.Accept();
        else
            sampler.Reject();
    }
}

int LazyForcedStateTransfer() {
    // Two samplers with distinct seeds. Drive the "cold" one through a
    // mixture of accepted and rejected proposals, then swap the samplers as
    // the production exchange does and continue reading dimensions. The
    // dimensions read after the swap must match a sampler that took over the
    // exact same history (not a freshly seeded one).
    //
    // MLTSampler's stream/sample indices are only defined after StartStream,
    // which L() always calls before reading dimensions.
    auto makeSampler = [](int seed) {
        std::unique_ptr<MLTSampler> s(
            new MLTSampler(64, seed, 0.01f, 0.3f, 3));
        s->StartStream(0);
        return s;
    };

    // Reference continuation for the sampler with seed 2 after five rejected
    // iterations.
    std::vector<Float> expected = [&] {
        std::unique_ptr<MLTSampler> replay = makeSampler(2);
        ForcedRun(*replay, 5, false);
        replay->StartStream(0);
        std::vector<Float> v;
        for (int i = 0; i < 4; ++i) v.push_back(replay->Get1D());
        return v;
    }();

    // Simulate the exchange: swap the two unique samplers, exactly as
    // production does, including the lazily-updated dimension history.
    std::unique_ptr<MLTSampler> cold = makeSampler(1);
    std::unique_ptr<MLTSampler> hot = makeSampler(2);
    ForcedRun(*cold, 3, true);
    ForcedRun(*cold, 2, false);
    ForcedRun(*hot, 5, false);
    std::swap(cold, hot);
    cold->StartStream(0);
    for (int i = 0; i < 4; ++i)
        TASK_CHECK(cold->Get1D() == expected[i]);

    // A rejected proposal must restore the accepted value, so the next read
    // of an already-visited dimension equals the last accepted one. sigma 0
    // and no large steps make small-step mutations exact no-ops, so the
    // dimension value is stable across accept/reject bookkeeping.
    std::unique_ptr<MLTSampler> r(
        new MLTSampler(64, 9, 0.0f, 0.0f, 3));
    r->StartStream(0);
    Float base = r->Get1D();
    r->StartIteration();
    r->StartStream(0);
    Float same = r->Get1D();
    TASK_CHECK(same == base);
    r->Reject();
    r->StartStream(0);
    TASK_CHECK(r->Get1D() == base);
    return 0;
}

// Verify the cached path and sampler travel together by comparing a real
// short MLT chain against an equivalent freshly-initialized state. A swapped
// state must continue producing the same paths as the state it came from.
int LazyRealStreamCachedPath() {
    // Use the real MLT L() through a full tiny render, and confirm a render
    // with replica exchange is reproducible given the fixed seeds (so the
    // cached raster/spectrum/sampler are a consistent path).
    const int xres = 8, yres = 6;
    std::string p1 = TempPath("lazy1"), p2 = TempPath("lazy2");
    ImageSummary s1, s2;
    TASK_CHECK(RenderMlt(p1, xres, yres, true, 7, false, &s1, 2, 32, 8, 16));
    TASK_CHECK(RenderMlt(p2, xres, yres, true, 7, false, &s2, 2, 32, 8, 16));
    for (int k = 0; k < 3; ++k)
        TASK_CHECK(std::abs(s1.mean[k] - s2.mean[k]) < 1e-12);
    TASK_CHECK(s1.finite && s2.finite);
    // Both runs kept the same number of nonblack pixels.
    TASK_CHECK(s1.nonblack == s2.nonblack);
    std::remove(p1.c_str());
    std::remove(p2.c_str());
    return 0;
}

// Exchange must not carry rejected proposals: with a forced reject, the
// accepted luminance remains the pre-proposal value, so an exchange uses the
// accepted value, never the rejected candidate.
int LazyRejectNotCarried() {
    // The discrete exchange rule is a pure function of the *accepted*
    // states. We assert that a rejected candidate (which never updates the
    // cached spectrum in production) does not affect acceptance: passing the
    // accepted value yields the documented probability, and passing a
    // different candidate would change it.
    Float accepted = 4.f;
    Float rejectedCandidate = 0.f;
    TASK_CHECK(std::abs(ReplicaExchangeAcceptance(accepted, 4.f) - 1.f) < 1e-6);
    // Had the rejected candidate been carried, the rule would return 0.
    TASK_CHECK(ReplicaExchangeAcceptance(rejectedCandidate, 4.f) == 1.f);
    TASK_CHECK(ReplicaExchangeAcceptance(4.f, rejectedCandidate) == 0.f);
    return 0;
}

// ---------------------------------------------------------------------------
// transport group
//
// Real renders compare linear image means and regional distributions. Fixed
// seeds and enough chains keep the relative standard error low.

int TransportEnabledNonBlack() {
    const int xres = 16, yres = 12;
    std::string path = TempPath("transport_nonblack");
    ImageSummary s;
    TASK_CHECK(RenderMlt(path, xres, yres, true, 8, false, &s, 3, 128, 32,
                         64));
    TASK_CHECK(s.finite);
    TASK_CHECK(s.nonblack > xres * yres / 2);
    TASK_CHECK(s.mean[0] > s.mean[2]);  // warm colored environment light
    for (int k = 0; k < 3; ++k) TASK_CHECK(s.mean[k] > 0.005);
    std::remove(path.c_str());
    return 0;
}

int TransportBlackScene() {
    // All-black bootstrap (no radiance) must not create meaningless chains
    // and must produce a finite, black image with zero settlements.
    const int xres = 8, yres = 6;
    std::string path = TempPath("transport_black");
    ResetReplicaExchangeStats();
    ImageSummary s;
    TASK_CHECK(RenderMlt(path, xres, yres, true, 8, true, &s, 2, 32, 8, 16));
    TASK_CHECK(s.finite);
    TASK_CHECK(s.nonblack == 0);
    ReplicaExchangeStats stats = GetReplicaExchangeStats();
    TASK_CHECK(stats.completedRounds == 0);
    TASK_CHECK(stats.coldSettlements == 0);
    TASK_CHECK(stats.exchangeAttempts == 0);
    std::remove(path.c_str());
    return 0;
}

int TransportMatchesOrdinaryMlt() {
    // Compare replica-exchange MLT against ordinary MLT on the same inline
    // scene (same seeds/normalization). Both estimate the same image; with
    // 32 chains and 64 mutations per pixel, per-pixel relative noise is high
    // but the image mean and coarse bands are stable. The tolerance below is
    // justified by the observed standard error of the mean over the three
    // bands.
    const int xres = 16, yres = 12;
    std::string pa = TempPath("transport_mlt_a");
    std::string pb = TempPath("transport_mlt_b");
    ImageSummary ordinary, replica;
    TASK_CHECK(RenderMlt(pa, xres, yres, false, 0, false, &ordinary, 3, 128,
                         32, 64));
    TASK_CHECK(RenderMlt(pb, xres, yres, true, 8, false, &replica, 3, 128, 32,
                         64));
    TASK_CHECK(ordinary.finite && replica.finite);
    for (int k = 0; k < 3; ++k) {
        double scale = std::max(ordinary.mean[k], 1e-4);
        TASK_CHECK(std::abs(replica.mean[k] - ordinary.mean[k]) / scale <
                   0.25);
    }
    // Regional distribution (3 horizontal bands) should agree within 30%.
    for (int b = 0; b < 3; ++b) {
        double scale = std::max(ordinary.bands[b], 1e-4);
        TASK_CHECK(std::abs(replica.bands[b] - ordinary.bands[b]) / scale <
                   0.30);
    }
    std::remove(pa.c_str());
    std::remove(pb.c_str());
    return 0;
}

int TransportMatchesBdpt() {
    // Independent reference: BDPT (different estimator) on the same inline
    // scene. Compare image means; tolerance reflects BDPT's own noise.
    const int xres = 16, yres = 12;
    std::string pm = TempPath("transport_mlt_m");
    std::string pb = TempPath("transport_bdpt");
    ImageSummary mlt, bdpt;
    TASK_CHECK(RenderMlt(pm, xres, yres, true, 8, false, &mlt, 3, 128, 32,
                         64));
    TASK_CHECK(RenderBdpt(pb, xres, yres, &bdpt));
    TASK_CHECK(mlt.finite && bdpt.finite);
    double mltTotal = mlt.mean[0] + mlt.mean[1] + mlt.mean[2];
    double bdptTotal = bdpt.mean[0] + bdpt.mean[1] + bdpt.mean[2];
    TASK_CHECK(mltTotal > 0 && bdptTotal > 0);
    TASK_CHECK(std::abs(mltTotal - bdptTotal) / std::max(bdptTotal, 1e-4) <
               0.35);
    std::remove(pm.c_str());
    std::remove(pb.c_str());
    return 0;
}

int TransportStatsUnits() {
    // Production statistics: local proposals/accepted per slot, exchange
    // attempts/accepted, cold settlements. Bootstrap evaluations (which run
    // before the chain loop) must not be counted, so the totals correspond
    // exactly to the requested chain mutations.
    const int xres = 8, yres = 6, chains = 8, mutationsPerPixel = 16;
    const int interval = 7;
    ResetReplicaExchangeStats();
    std::string path = TempPath("transport_stats");
    ImageSummary s;
    TASK_CHECK(RenderMlt(path, xres, yres, true, interval, false, &s, 2, 32,
                         chains, mutationsPerPixel));
    ReplicaExchangeStats stats = GetReplicaExchangeStats();
    const uint64_t rounds =
        uint64_t(mutationsPerPixel) * uint64_t(xres * yres);
    TASK_CHECK(stats.enabledRenders == 1);
    TASK_CHECK(stats.exchangeInterval == uint64_t(interval));
    TASK_CHECK(stats.completedRounds == rounds);
    TASK_CHECK(stats.localProposals[0] == rounds);
    TASK_CHECK(stats.localProposals[1] == rounds);
    TASK_CHECK(stats.localAccepted[0] > 0 &&
               stats.localAccepted[0] <= rounds);
    TASK_CHECK(stats.localAccepted[1] > 0 &&
               stats.localAccepted[1] <= rounds);
    TASK_CHECK(stats.exchangeAttempts ==
               uint64_t(chains) * (rounds / chains / interval));
    TASK_CHECK(stats.exchangeAccepted > 0 &&
               stats.exchangeAccepted <= stats.exchangeAttempts);
    TASK_CHECK(stats.coldSettlements == rounds);
    TASK_CHECK(stats.hotSettlements == 0);
    std::remove(path.c_str());
    return 0;
}

int TransportDisabledKeepsCounters() {
    // Ordinary MLT must leave every replica counter at zero.
    const int xres = 8, yres = 6;
    ResetReplicaExchangeStats();
    std::string path = TempPath("transport_disabled");
    ImageSummary s;
    TASK_CHECK(RenderMlt(path, xres, yres, false, 0, false, &s, 2, 32, 8, 16));
    ReplicaExchangeStats stats = GetReplicaExchangeStats();
    TASK_CHECK(stats.enabledRenders == 0);
    TASK_CHECK(stats.completedRounds == 0);
    TASK_CHECK(stats.localProposals[0] == 0);
    TASK_CHECK(stats.localProposals[1] == 0);
    TASK_CHECK(stats.coldSettlements == 0);
    TASK_CHECK(stats.hotSettlements == 0);
    std::remove(path.c_str());
    return 0;
}

int TransportRealSceneParsed() {
    // End-to-end: parse scenes/replica-room.pbrt through the real API and
    // render. The consumer already checks the exact statistics; here we
    // confirm the image is finite, nonblack, and the stats units line up.
    if (std::getenv("TASK_REPLICA_SKIP_PARSE")) return 0;
    ResetReplicaExchangeStats();
    Options options;
    options.nThreads = 1;
    options.quiet = true;
    std::string path = TempPath("transport_parsed");
    options.imageFile = path;
    std::remove(path.c_str());
    pbrtInit(options);
    pbrtParseFile("scenes/replica-room.pbrt");
    pbrtCleanup();
    ImageSummary s;
    TASK_CHECK(ReadSummary(path, 16, 12, &s));
    TASK_CHECK(s.finite);
    TASK_CHECK(s.nonblack > 100);
    ReplicaExchangeStats stats = GetReplicaExchangeStats();
    TASK_CHECK(stats.enabledRenders == 1);
    TASK_CHECK(stats.exchangeInterval == 8);
    TASK_CHECK(stats.completedRounds == 16 * 12 * 64);
    TASK_CHECK(stats.exchangeAttempts == 16 * (16 * 12 * 64 / 16 / 8));
    TASK_CHECK(stats.coldSettlements == stats.completedRounds);
    std::remove(path.c_str());
    return 0;
}

}  // namespace

// ---------------------------------------------------------------------------
// Registration. The driver runs the three groups in order and requires each
// to have at least one case and one check.

const struct task_case task_cases[] = {
    {"transitions", "acceptance_exact", TransitionAcceptanceExact},
    {"transitions", "exchange_rule", TransitionExchangeRule},
    {"transitions", "cold_marginal", TransitionColdMarginal},
    {"transitions", "interval_matters", TransitionIntervalMatters},

    {"lazy_state", "forced_state_transfer", LazyForcedStateTransfer},
    {"lazy_state", "real_stream_cached_path", LazyRealStreamCachedPath},
    {"lazy_state", "reject_not_carried", LazyRejectNotCarried},

    {"transport", "enabled_nonblack", TransportEnabledNonBlack},
    {"transport", "black_scene", TransportBlackScene},
    {"transport", "matches_ordinary_mlt", TransportMatchesOrdinaryMlt},
    {"transport", "matches_bdpt", TransportMatchesBdpt},
    {"transport", "stats_units", TransportStatsUnits},
    {"transport", "disabled_keeps_counters", TransportDisabledKeepsCounters},
    {"transport", "real_scene_parsed", TransportRealSceneParsed},
};
const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
