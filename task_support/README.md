Run the fixed CPU baseline with bash task_support/run.sh baseline.
Run the future regression suite with bash task_support/run.sh target.

C++17, NO_OMP, and the standard library are sufficient; no package manager, GPU, assets or downloads are needed. Every build compiles the current source directly. No CMake/Make incremental objects are reused. In target mode, both the suite and the baseline link the new photon_budget object, so a real VertexCM call into it is supported.

Add src/photon_budget.hxx/.cxx and tests/photon_budget.cpp. The header must be self-contained and declare PhotonBudgetStats and PhotonInclusionScale exactly as described in the request; VertexCM must expose SetPhotonBudget and GetPhotonBudgetStats. The fixed consumer runs the real VertexCM and checks a small normal result. reservoir/replay/render cases register via task_cases/task_case_count and TASK_CHECK. A case must execute an assertion and reach its normal return. No implementation of the requested feature is included here.

Document the production path observer, RNG cursors and all stats units here when implementing. SOURCE_MANIFEST.json lists the original MIT source, modes, blob IDs, SHA256 and excluded unused project/build frontend files. src, LICENSE and README are preserved from the pinned commit without production changes.

================================================================================
IMPLEMENTATION NOTES: FIXED PHOTON CAPACITY FOR VCM
================================================================================

The feature is implemented in src/photon_budget.hxx / src/photon_budget.cxx and
integrated into src/vertexcm.hxx. It is enabled only for VertexCM with
AlgorithmType == kVcm.

--------------------------------------------------------------------------------
Public API
--------------------------------------------------------------------------------

struct PhotonBudgetStats {
    uint64_t capacity;             // K as configured (0 == disabled)
    uint64_t seen;                 // M: non-delta vertices the unbudgeted
                                   //    renderer would have stored this round
    uint64_t kept;                 // min(K, M) actually retained in the pool
    uint64_t generatedPaths;       // full light paths generated on pass 1 (N)
    uint64_t replayedPaths;        // full light paths regenerated on pass 2 (N)
    uint64_t peakLiveVertices;     // peak vertex slots held in memory
    uint64_t pathEndEntries;       // persistent per-path end-table entries
    double   inclusionProbability; // q = min(1, K / M); 0 when M == 0
};

void      VertexCM::SetPhotonBudget(std::size_t capacity, uint64_t reservoirSeed);
PhotonBudgetStats VertexCM::GetPhotonBudgetStats() const;

void      VertexCM::SetPhotonBudgetObserver(PhotonBudgetObserver*);
PhotonBudgetObserver* VertexCM::GetPhotonBudgetObserver() const;

double    PhotonInclusionScale(uint64_t total, uint64_t kept);   // photon_budget.cxx

Configuration rules
  * SetPhotonBudget may only be called before the first RunIteration(); after
    that it throws std::logic_error. capacity == 0 disables the budget.
  * A non-zero capacity on anything other than kVcm throws
    std::invalid_argument. capacity == 0 is accepted by every algorithm and
    leaves it on the original code path.
  * When disabled, the PT / BPT / VCM / BPM / PPM code paths, their RNG
    consumption and the resulting images are bit-identical to the original.

PhotonInclusionScale(total, kept)
  * (0, 0)                -> 0
  * 0 < kept <= total     -> total / kept
  * anything else         -> std::invalid_argument
  It is the inverse inclusion probability used by production merging; it is
  never K and never the stored count.

--------------------------------------------------------------------------------
Statistics units and provenance
--------------------------------------------------------------------------------

All statistics are reset at the start of every RunIteration().

  capacity      The configured value.
  seen (M)      Incremented once for every non-delta light vertex that the
                unbudgeted renderer would store, over all N first-pass light
                paths.  Independent of K and of the reservoir draw.
  kept          reservoir.Items().size(); the real container size.
  generatedPaths N = width * height, incremented once per first-pass path,
                including paths that stored no vertex.
  replayedPaths  Incremented once per full path regenerated on the connection
                pass (one replay per eye path).
  peakLiveVertices
                Peak of (reservoir.Items().capacity() +
                replayScratch.capacity()), sampled after every vertex is
                inserted/staged.  These are genuine allocation capacities of
                the containers that hold LightVertex objects; the value is not
                derived from the configuration.
  pathEndEntries
                0 while the budget is enabled, because no persistent per-path
                vertex range table (mPathEnds) exists in that mode.  When the
                budget is disabled it reports mPathEnds.size().
  inclusionProbability
                Reservoir.InclusionProbability() = min(1, K / M); 0 when M = 0.

--------------------------------------------------------------------------------
Storage and complexity
--------------------------------------------------------------------------------

  * Pass 1 stores only the reservoir, O(K) vertex slots.  It never stores N RNG
    snapshots, full paths, mPathEnds, per-vertex N-sized indices, or anything
    else that grows with N.
  * Replay keeps one scratch vector with the vertices of the single path being
    replayed, O(D) where D is the path vertex limit (mMaxPathLength).
  * The hash grid indexes only the kept vertices, O(K).
  * Peak memory is therefore O(K + D).  No disk I/O is used.
  * Time: pass 1 generates N paths; the connection pass regenerates the N
    light paths and the N eye paths, so O(N * D) emission/scattering work in
    each pass.  Replay does not re-splat and does not re-offer photons.

--------------------------------------------------------------------------------
Reservoir (uniform, unbiased)
--------------------------------------------------------------------------------

PhotonReservoir<T> implements Vitter's Algorithm R.

  * Every non-delta light vertex is offered in first-pass order, over the whole
    round.  The kept set is a uniform min(K, M)-subset of the stream; selection
    does not use luminance, path length or position.
  * The bounded random integer uses rejection sampling (UniformBelow) and a
    private std::mt19937_64, so there is no modulo bias and the renderer's main
    RNG (mRng) is not touched.
  * Inclusion probability q = min(1, K / M); the merge estimate is scaled by
    PhotonInclusionScale(M, kept) = M / kept.  Averaged over reservoir draws
    this is a random sum whose expectation is the full-set contribution.  No
    separate MIS derivation is introduced: each kept vertex reuses exactly the
    same per-photon MIS weight as in the unbudgeted renderer.

--------------------------------------------------------------------------------
Two-pass round and RNG cursors
--------------------------------------------------------------------------------

The random unit of Rng::GetFloat() is one float in [0, 1); GetVec2f/GetVec3f
consume two/three of them in a fixed order.  Replay reproduces a path exactly
because it issues the same calls in the same order.

Pass 1 (light paths, same order as the original):
    mainRngAtRoundStart = mRng;          // snapshot before path 0
    for path 0..N-1:
        GenerateLightSample(mRng) ... SampleScattering(mRng) ...
        non-delta vertices -> reservoir.Offer(...)
        ConnectToCamera(...)             // splats exactly once, as before
  mRng ends exactly where the original light pass left it.

Pass 2 (eye paths + paired replay):
    replayCursor = mainRngAtRoundStart;  // independent copy, never mRng
    for eye path 0..N-1:
        ReplayLightPath(replayCursor, pathIdx);   // regenerates light path
                                                  // pathIdx with its own
                                                  // cursor, no splat/offer
        GenerateCameraSample(mRng) ... SampleScattering(mRng) ...
        VC: connect to the replayed complete light path
        VM: unique-visit merge against the kept reservoir
  mRng is only used for the eye path and its stream is therefore identical to
  the original run.  The replay cursor advances once per light path; no
  per-path RNG snapshot is stored.

The replay calls the same production helpers as pass 1
(GenerateLightSampleWith / SampleScatteringWith, parameterised by an Rng&).
GenerateLightSample and SampleScattering keep their original signatures and
delegate to those helpers with mRng, so the first pass is the original code.

ConnectToCamera takes an explicit aAllowSplat flag: pass 1 passes true, replay
does not call it at all.  Consequently replay cannot splat, re-enter the pool,
or be counted as another emission; generatedPaths stays N and replayedPaths is
N.

--------------------------------------------------------------------------------
Vertex connection vs vertex merging
--------------------------------------------------------------------------------

  * Vertex connection (VC) always uses the complete light path paired with the
    current eye path, regenerated by replay.  It is completely unaffected by
    the reservoir selection.  The first pass is the only place that splats.
  * Vertex merging (VM) sums the per-photon contribution of every kept vertex
    inside the radius, each multiplied by the shared inclusion scale
    M / kept.  The original N * pi * r^2 normalisation (mVmNormalization) and
    the competition MIS weights mMisVcWeightFactor / mMisVmWeightFactor are
    unchanged; K is never substituted for N or for the stored count.
  * Budgeted merging uses HashGrid::ProcessUnique.  It deduplicates the eight
    neighbouring hashed buckets before walking them, so each photon is visited
    at most once even when K = 1 or 2 produces bucket collisions, and it uses
    a radius-expanded bounding-box reject so queries near a small kept set are
    not dropped.  The legacy HashGrid::Process is left untouched and is still
    used by disabled mode.

--------------------------------------------------------------------------------
Production path observer
--------------------------------------------------------------------------------

PhotonBudgetObserver (in photon_budget.hxx) is the production observation
interface used by tests and tools.  Install it with SetPhotonBudgetObserver;
the renderer does not own it.

  OnLightPathBegin(pathId, replay)
      Once per light path, before tracing.  replay is false on pass 1, true on
      the connection pass.

  OnLightPathVertex(PhotonBudgetVertexRecord)
      Once for every non-delta vertex the unbudgeted renderer would store, in
      path order and vertex order.  The record carries:
        pathId      original full light path index
        vertexId    index among the stored vertices of that path
        pathLength  number of segments, including this vertex
        position    world hit point
        direction   world incoming direction (BSDF WorldDirFix)
        throughput  path throughput at the vertex
        dVCM, dVC, dVM   the three MIS quantities
        flags       kPhotonBudgetReplay, kPhotonBudgetSpecularPath,
                    kPhotonBudgetDeltaVertex
      Pass 1 and replay emit the same records for the same path, so a test can
      compare the two streams state by state.

  OnLightPathEnd(pathId, replay, storedVertices)
      Once per light path; storedVertices is the number of vertex callbacks.

  OnCameraSplat(pathId, rasterX, rasterY, r, g, b)
      Only from pass 1, when ConnectToCamera really writes the framebuffer.

  OnVertexConnection(eyePathId, lightPathId, lightVertexId, r, g, b)
      Per accepted VC contribution (already multiplied by the eye throughput).

  OnVertexMerge(eyePathId, eyeVertexId, lightPathId, lightVertexId, r, g, b,
                scale)
      Per accepted VM photon contribution, before the inclusion scale is
      applied to the accumulated sum; scale is M / kept for the round.

--------------------------------------------------------------------------------
Test suite (tests/photon_budget.cpp)
--------------------------------------------------------------------------------

Groups and cases are registered through task_cases / task_case_count and
assert with TASK_CHECK.

reservoir
  small-subsets            Uniform subsets of an enumerable stream, coverage of
                           all K-subsets, inclusion counts.
  inclusion-probability    q and the M/kept scale for M>K, K>=M and M=0.
  unbiased-subsets         Independent enumeration of every subset weighted by
                           its M/K expectation equals the full-set estimate.
  small-k-convergence      Small K: mean over many seeds equals the exact
                           finite merge sum; reports samples, variance, stderr.
  empty-stream             M=0: empty pool, q=0, scale 0.
  scale-errors             0/0=0, invalid pairs throw invalid_argument.
  independent-seed         Reproducible for one seed, different across seeds,
                           and does not consume the renderer RNG.

replay
  state-matches-first-pass First-pass and replay vertices agree on position,
                           direction, throughput, original IDs and MIS.
  splat-only-first-pass    Splats and VC are bit-identical to the reference;
                           replay does not splat.
  seed-invariance          Same main seed with different K / reservoirSeed
                           leaves pass 1, replay and VC unchanged.
  main-rng-untouched       The eye stream is unaffected by replay; reruns are
                           reproducible.
  instances-isolated       Interleaved instances do not share state.
  multiple-iterations      Stats reset per iteration and replay is correct in
                           every round.

render
  disabled-mode-identical  capacity 0 matches the original PT/BPT/VCM/BPM/PPM
                           bit for bit; non-VCM rejects non-zero capacity.
  full-pool-reference      K >= M keeps every vertex and reproduces the
                           reference per-photon merge stream (scale 1).
  unique-visits-small-k    K=1/2: each (eye vertex, photon) pair merged at most
                           once; never the full pool; scale is M/kept.
  mean-converges           Mean over reservoir seeds converges to the
                           independent full-pool reference; reports sample
                           count, variance and standard error.
  budget-statistics        Units, per-iteration reset, peak allocation bound,
                           post-run configuration rejection.
  mirror-caustic-buckets   Mirror/glass scene with small K; direct same-bucket
                           collision test of ProcessUnique.
  m-zero-bucket-candidates M=0 module checks plus a small-K render.

Builds are compiled fresh each time; no incremental objects are reused.
