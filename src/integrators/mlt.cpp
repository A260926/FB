
/*
    pbrt source code is Copyright(c) 1998-2016
                        Matt Pharr, Greg Humphreys, and Wenzel Jakob.

    This file is part of pbrt.

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions are
    met:

    - Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.

    - Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS
    IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
    TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
    PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
    HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
    SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
    LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
    DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
    THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
    (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
    OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

 */


// integrators/mlt.cpp*
#include "integrators/mlt.h"
#include "integrators/bdpt.h"
#include "integrators/replica_exchange.h"
#include "scene.h"
#include "film.h"
#include "sampler.h"
#include "integrator.h"
#include "camera.h"
#include "stats.h"
#include "filters/box.h"
#include "paramset.h"
#include "sampling.h"
#include "progressreporter.h"
#include "../../task_support/replica_contract.h"
#include <cmath>
#include <limits>
#include <mutex>

namespace pbrt {

STAT_PERCENT("Integrator/Acceptance rate", acceptedMutations, totalMutations);

// MLTSampler Constants
static const int cameraStreamIndex = 0;
static const int lightStreamIndex = 1;
static const int connectionStreamIndex = 2;
static const int nSampleStreams = 3;

// Replica-exchange transfer rules are declared in
// integrators/replica_exchange.h and implemented in
// integrators/replica_exchange.cpp so that tests can exercise them
// independently of any rendering.


// MLTSampler Method Definitions
Float MLTSampler::Get1D() {
    ProfilePhase _(Prof::GetSample);
    int index = GetNextIndex();
    EnsureReady(index);
    return X[index].value;
}

Point2f MLTSampler::Get2D() { return {Get1D(), Get1D()}; }

std::unique_ptr<Sampler> MLTSampler::Clone(int seed) {
    LOG(FATAL) << "MLTSampler::Clone() is not implemented";
    return nullptr;
}

void MLTSampler::StartIteration() {
    currentIteration++;
    largeStep = rng.UniformFloat() < largeStepProbability;
}

void MLTSampler::Accept() {
    if (largeStep) lastLargeStepIteration = currentIteration;
}

void MLTSampler::EnsureReady(int index) {
    // Enlarge _MLTSampler::X_ if necessary and get current $\VEC{X}_i$
    if (index >= X.size()) X.resize(index + 1);
    PrimarySample &Xi = X[index];

    // Reset $\VEC{X}_i$ if a large step took place in the meantime
    if (Xi.lastModificationIteration < lastLargeStepIteration) {
        Xi.value = rng.UniformFloat();
        Xi.lastModificationIteration = lastLargeStepIteration;
    }

    // Apply remaining sequence of mutations to _sample_
    Xi.Backup();
    if (largeStep) {
        Xi.value = rng.UniformFloat();
    } else {
        int64_t nSmall = currentIteration - Xi.lastModificationIteration;
        // Apply _nSmall_ small step mutations

        // Sample the standard normal distribution $N(0, 1)$
        Float normalSample = Sqrt2 * ErfInv(2 * rng.UniformFloat() - 1);

        // Compute the effective standard deviation and apply perturbation to
        // $\VEC{X}_i$
        Float effSigma = sigma * std::sqrt((Float)nSmall);
        Xi.value += normalSample * effSigma;
        Xi.value -= std::floor(Xi.value);
    }
    Xi.lastModificationIteration = currentIteration;
}

void MLTSampler::Reject() {
    for (auto &Xi : X)
        if (Xi.lastModificationIteration == currentIteration) Xi.Restore();
    --currentIteration;
}

void MLTSampler::StartStream(int index) {
    CHECK_LT(index, streamCount);
    streamIndex = index;
    sampleIndex = 0;
}

// MLT Method Definitions
Spectrum MLTIntegrator::L(const Scene &scene, MemoryArena &arena,
                          const std::unique_ptr<Distribution1D> &lightDistr,
                          const std::unordered_map<const Light *, size_t> &lightToIndex,
                          MLTSampler &sampler, int depth, Point2f *pRaster) {
    sampler.StartStream(cameraStreamIndex);
    // Determine the number of available strategies and pick a specific one
    int s, t, nStrategies;
    if (depth == 0) {
        nStrategies = 1;
        s = 0;
        t = 2;
    } else {
        nStrategies = depth + 2;
        s = std::min((int)(sampler.Get1D() * nStrategies), nStrategies - 1);
        t = nStrategies - s;
    }

    // Generate a camera subpath with exactly _t_ vertices
    Vertex *cameraVertices = arena.Alloc<Vertex>(t);
    Bounds2f sampleBounds = (Bounds2f)camera->film->GetSampleBounds();
    *pRaster = sampleBounds.Lerp(sampler.Get2D());
    if (GenerateCameraSubpath(scene, sampler, arena, t, *camera, *pRaster,
                              cameraVertices) != t)
        return Spectrum(0.f);

    // Generate a light subpath with exactly _s_ vertices
    sampler.StartStream(lightStreamIndex);
    Vertex *lightVertices = arena.Alloc<Vertex>(s);
    if (GenerateLightSubpath(scene, sampler, arena, s, cameraVertices[0].time(),
                             *lightDistr, lightToIndex, lightVertices) != s)
        return Spectrum(0.f);

    // Execute connection strategy and return the radiance estimate
    sampler.StartStream(connectionStreamIndex);
    return ConnectBDPT(scene, lightVertices, cameraVertices, s, t, *lightDistr,
                       lightToIndex, *camera, sampler, pRaster) *
           nStrategies;
}

void MLTIntegrator::Render(const Scene &scene) {
    std::unique_ptr<Distribution1D> lightDistr =
        ComputeLightPowerDistribution(scene);

    // Compute a reverse mapping from light pointers to offsets into the
    // scene lights vector (and, equivalently, offsets into
    // lightDistr). Added after book text was finalized; this is critical
    // to reasonable performance with 100s+ of light sources.
    std::unordered_map<const Light *, size_t> lightToIndex;
    for (size_t i = 0; i < scene.lights.size(); ++i)
        lightToIndex[scene.lights[i].get()] = i;

    // Generate bootstrap samples and compute normalization constant $b$
    int nBootstrapSamples = nBootstrap * (maxDepth + 1);
    std::vector<Float> bootstrapWeights(nBootstrapSamples, 0);
    if (scene.lights.size() > 0) {
        ProgressReporter progress(nBootstrap / 256,
                                  "Generating bootstrap paths");
        std::vector<MemoryArena> bootstrapThreadArenas(MaxThreadIndex());
        int chunkSize = Clamp(nBootstrap / 128, 1, 8192);
        ParallelFor([&](int i) {
            // Generate _i_th bootstrap sample
            MemoryArena &arena = bootstrapThreadArenas[ThreadIndex];
            for (int depth = 0; depth <= maxDepth; ++depth) {
                int rngIndex = i * (maxDepth + 1) + depth;
                MLTSampler sampler(mutationsPerPixel, rngIndex, sigma,
                                   largeStepProbability, nSampleStreams);
                Point2f pRaster;
                bootstrapWeights[rngIndex] =
                    L(scene, arena, lightDistr, lightToIndex, sampler, depth, &pRaster).y();
                arena.Reset();
            }
            if ((i + 1) % 256 == 0) progress.Update();
        }, nBootstrap, chunkSize);
        progress.Done();
    }
    Distribution1D bootstrap(&bootstrapWeights[0], nBootstrapSamples);
    Float b = bootstrap.funcInt * (maxDepth + 1);

    // Run _nChains_ Markov chains in parallel
    Film &film = *camera->film;
    int64_t nTotalMutations =
        (int64_t)mutationsPerPixel * (int64_t)film.GetSampleBounds().Area();
    if (scene.lights.size() > 0) {
        const int progressFrequency = 32768;
        ProgressReporter progress(nTotalMutations / progressFrequency,
                                  "Rendering");

        if (replicaExchange) {
            // Optional two-temperature mode: every original work chain keeps
            // its bootstrap-selected depth and carries independent cold and
            // hot samples of that state through the same number of local
            // proposals as ordinary MLT. Only the cold slot settles to film.
            std::mutex statsMutex;
            ReplicaExchangeStats localStats;
            localStats.enabledRenders = 1;
            localStats.exchangeInterval = (uint64_t)exchangeInterval;

            // Do not enter meaningless chains when the bootstrap has no
            // radiance at all (no usable lights or an all-black scene).
            if (!(b > 0)) {
                AccumulateReplicaExchangeStats(localStats);
                camera->film->WriteImage(b / mutationsPerPixel);
                return;
            }

            // Hot initial states are drawn, per depth, from the bootstrap
            // samples of that depth with probability proportional to
            // sqrt(Y). Precompute one distribution per depth.
            std::vector<std::unique_ptr<Distribution1D>> hotDepthDistr(
                maxDepth + 1);
            for (int d = 0; d <= maxDepth; ++d) {
                std::vector<Float> weights(nBootstrapSamples, 0);
                for (int k = d; k < nBootstrapSamples; k += maxDepth + 1)
                    weights[k] = ReplicaTargetDensity(bootstrapWeights[k], 1);
                hotDepthDistr[d].reset(
                    new Distribution1D(&weights[0], nBootstrapSamples));
            }

            // Independent random sources for exchange decisions, one per
            // chain, so they cannot disturb (or be disturbed by) the
            // per-chain proposal/acceptance RNG.
            struct ReplicaState {
                // MLTSampler is non-movable (virtual destructor), so hold it
                // behind a pointer; exchanging states swaps the two unique
                // pointers along with the cached raster and spectrum.
                std::unique_ptr<MLTSampler> sampler;
                Point2f p;
                Spectrum L;
                ReplicaState(int mutationsPerPixel, int rngIndex, Float sigma,
                             Float largeStepProbability, int streamCount)
                    : sampler(new MLTSampler(mutationsPerPixel, rngIndex,
                                             sigma, largeStepProbability,
                                             streamCount)) {}
            };

            ParallelFor([&](int i) {
                int64_t nChainMutations =
                    std::min((i + 1) * nTotalMutations / nChains,
                             nTotalMutations) -
                    i * nTotalMutations / nChains;
                MemoryArena arena;

                // Cold replica: same bootstrap state selection as MLT. The
                // hot replica draws its own bootstrap state, weighted by
                // sqrt(Y) within the same depth.
                RNG rng(i);
                RNG exchangeRng(uint64_t(0x9e3779b97f4a7c15ULL) *
                                uint64_t(i + 1));
                int bootstrapIndex =
                    bootstrap.SampleDiscrete(rng.UniformFloat());
                int depth = bootstrapIndex % (maxDepth + 1);
                // Draw the hot initial state from the same depth with
                // probability proportional to sqrt(Y), using an independent
                // RNG so the cold bootstrap choice and the proposal stream
                // are unaffected. If no sample of this depth carries
                // radiance there is no meaningful hot state; fall back to
                // the cold state (its target density is zero, so the local
                // rule simply accepts every proposal until one is lit).
                RNG hotRng(uint64_t(0xd1b54a32d192ed03ULL) * uint64_t(i + 1));
                int hotBootstrapIndex = bootstrapIndex;
                if (hotDepthDistr[depth]->funcInt > 0)
                    hotBootstrapIndex = hotDepthDistr[depth]->SampleDiscrete(
                        hotRng.UniformFloat());

                ReplicaState cold(mutationsPerPixel, bootstrapIndex, sigma,
                                  largeStepProbability, nSampleStreams);
                {
                    Point2f pCold;
                    cold.L = L(scene, arena, lightDistr, lightToIndex,
                               *cold.sampler, depth, &pCold);
                    cold.p = pCold;
                }
                ReplicaState hot(mutationsPerPixel, hotBootstrapIndex, sigma,
                                 largeStepProbability, nSampleStreams);
                {
                    Point2f pHot;
                    hot.L = L(scene, arena, lightDistr, lightToIndex,
                              *hot.sampler, depth, &pHot);
                    hot.p = pHot;
                }

                // Each replica's local acceptance tests use its own target
                // density. Neither slot's sampler-handling RNG is touched by
                // exchange decisions.
                auto localStep = [&](ReplicaState &state, int slot,
                                     uint64_t &accepted) {
                    state.sampler->StartIteration();
                    Point2f pProposed;
                    Spectrum LProposed = L(scene, arena, lightDistr,
                                           lightToIndex, *state.sampler,
                                           depth, &pProposed);
                    Float accept = ReplicaLocalAcceptance(
                        state.L.y(), LProposed.y(), slot);
                    if (rng.UniformFloat() < accept) {
                        state.p = pProposed;
                        state.L = LProposed;
                        state.sampler->Accept();
                        ++accepted;
                        if (slot == 0) ++acceptedMutations;
                    } else
                        state.sampler->Reject();
                    if (slot == 0) ++totalMutations;
                };

                uint64_t localProposed[2] = {0, 0};
                uint64_t localAccepted[2] = {0, 0};
                uint64_t exchangeAttempts = 0, exchangeAccepted = 0;
                uint64_t coldSettlements = 0;

                for (int64_t j = 0; j < nChainMutations; ++j) {
                    localStep(cold, 0, localAccepted[0]);
                    localStep(hot, 1, localAccepted[1]);
                    ++localProposed[0];
                    ++localProposed[1];

                    // Every exchangeInterval composite rounds, after both
                    // local proposals have completed, optionally exchange
                    // the two accepted states. Temperatures stay with slots.
                    if ((j + 1) % exchangeInterval == 0) {
                        ++exchangeAttempts;
                        Float pExchange = ReplicaExchangeAcceptance(
                            cold.L.y(), hot.L.y());
                        if (exchangeRng.UniformFloat() < pExchange) {
                            ++exchangeAccepted;
                            std::swap(cold.sampler, hot.sampler);
                            std::swap(cold.L, hot.L);
                            std::swap(cold.p, hot.p);
                        }
                    }

                    // Settle only the cold replica once per composite round,
                    // after the local transitions (and any exchange).
                    film.AddSplat(cold.p,
                                  cold.L.y() > 0 ? cold.L * (1 / cold.L.y())
                                                 : Spectrum(0.f));
                    ++coldSettlements;

                    if ((i * nTotalMutations / nChains + j) %
                            progressFrequency ==
                        0)
                        progress.Update();
                    arena.Reset();
                }

                {
                    std::lock_guard<std::mutex> lock(statsMutex);
                    localStats.completedRounds += nChainMutations;
                    localStats.localProposals[0] += localProposed[0];
                    localStats.localProposals[1] += localProposed[1];
                    localStats.localAccepted[0] += localAccepted[0];
                    localStats.localAccepted[1] += localAccepted[1];
                    localStats.exchangeAttempts += exchangeAttempts;
                    localStats.exchangeAccepted += exchangeAccepted;
                    localStats.coldSettlements += coldSettlements;
                }
            }, nChains);
            progress.Done();
            AccumulateReplicaExchangeStats(localStats);
        } else {
        ParallelFor([&](int i) {
            int64_t nChainMutations =
                std::min((i + 1) * nTotalMutations / nChains, nTotalMutations) -
                i * nTotalMutations / nChains;
            // Follow {i}th Markov chain for _nChainMutations_
            MemoryArena arena;

            // Select initial state from the set of bootstrap samples
            RNG rng(i);
            int bootstrapIndex = bootstrap.SampleDiscrete(rng.UniformFloat());
            int depth = bootstrapIndex % (maxDepth + 1);

            // Initialize local variables for selected state
            MLTSampler sampler(mutationsPerPixel, bootstrapIndex, sigma,
                               largeStepProbability, nSampleStreams);
            Point2f pCurrent;
            Spectrum LCurrent =
                L(scene, arena, lightDistr, lightToIndex, sampler, depth, &pCurrent);

            // Run the Markov chain for _nChainMutations_ steps
            for (int64_t j = 0; j < nChainMutations; ++j) {
                sampler.StartIteration();
                Point2f pProposed;
                Spectrum LProposed =
                    L(scene, arena, lightDistr, lightToIndex, sampler, depth, &pProposed);
                // Compute acceptance probability for proposed sample
                Float accept = std::min((Float)1, LProposed.y() / LCurrent.y());

                // Splat both current and proposed samples to _film_
                if (accept > 0)
                    film.AddSplat(pProposed,
                                  LProposed * accept / LProposed.y());
                film.AddSplat(pCurrent, LCurrent * (1 - accept) / LCurrent.y());

                // Accept or reject the proposal
                if (rng.UniformFloat() < accept) {
                    pCurrent = pProposed;
                    LCurrent = LProposed;
                    sampler.Accept();
                    ++acceptedMutations;
                } else
                    sampler.Reject();
                ++totalMutations;
                if ((i * nTotalMutations / nChains + j) % progressFrequency ==
                    0)
                    progress.Update();
                arena.Reset();
            }
        }, nChains);
        progress.Done();
        }
    }

    // Store final image computed with MLT
    camera->film->WriteImage(b / mutationsPerPixel);
}

MLTIntegrator *CreateMLTIntegrator(const ParamSet &params,
                                   std::shared_ptr<const Camera> camera) {
    int maxDepth = params.FindOneInt("maxdepth", 5);
    int nBootstrap = params.FindOneInt("bootstrapsamples", 100000);
    int64_t nChains = params.FindOneInt("chains", 1000);
    int mutationsPerPixel = params.FindOneInt("mutationsperpixel", 100);
    Float largeStepProbability =
        params.FindOneFloat("largestepprobability", 0.3f);
    Float sigma = params.FindOneFloat("sigma", .01f);
    bool replicaExchange = params.FindOneBool("replicaexchange", false);
    int exchangeInterval = params.FindOneInt("exchangeinterval", 8);
    if (PbrtOptions.quickRender) {
        mutationsPerPixel = std::max(1, mutationsPerPixel / 16);
        nBootstrap = std::max(1, nBootstrap / 16);
    }
    if (replicaExchange && exchangeInterval <= 0) {
        Error("\"exchangeinterval\" must be positive when "
              "\"replicaexchange\" is enabled; got %d.",
              exchangeInterval);
        return nullptr;
    }
    if (replicaExchange && camera && camera->film &&
        std::isfinite(camera->film->GetMaxSampleLuminance())) {
        Error("Replica-exchange MLT requires an image film without a finite "
              "\"maxsampleluminance\" (got %f): the single-stay settlement "
              "cannot preserve the old two-state splat's per-item clamping.",
              camera->film->GetMaxSampleLuminance());
        return nullptr;
    }
    return new MLTIntegrator(camera, maxDepth, nBootstrap, nChains,
                             mutationsPerPixel, sigma, largeStepProbability,
                             replicaExchange, exchangeInterval);
}

}  // namespace pbrt
