# ToyPathTracer CPU — FlightMedium (non-exponential free path)

CPU baseline: `bash task_support/run.sh baseline`
Target (new module + fixed API consumer + three regression groups + original CPU draw):
`bash task_support/run.sh target`

The runner builds the fixed CPU production sources and embedded enkiTS directly
with C++17 and pthread. No GPU, assets, package manager or downloads are used. It
uses fresh object compilation on each invocation. The `-include cstring` flag
supplies the standard `memcpy` declaration without changing upstream sources.

## What was added

* `Cpp/Source/FlightMedium.h` / `Cpp/Source/FlightMedium.cpp` — the flight
  medium: the two non-exponential free-path laws, CDF inversion, axis-aligned
  box-union segmentation (ordered, non-overlapping, overlaps counted once),
  the single-sample carry march, configuration and the public single-ray
  entry. C++17 standard library only; the existing enkiTS scheduler is reused
  unchanged by `DrawTest`.
* `tests/flight_transport.cpp` — regression suite (no `main`), includes
  `task_support/check.h` and registers the `laws`, `segments`, `transport`
  groups through `task_cases` / `task_case_count`; all content assertions use
  `TASK_CHECK`.
* `task_support/README.md` — this document.
* `task_support/run.sh` — the `target` flow is unchanged; the baseline branch
  now also builds/links `FlightMedium.o` when the new sources are present so
  the integrated `Test.cpp` links in either mode.

The provided `task_support/api_consumer.cpp` is the fixed API consumer: it
checks the two survival values, calls `InitializeTest/UpdateTest`, installs an
**empty** (disabled) flight configuration and invokes the real single-ray
entry `TraceFlight`; it must print `FLIGHT_API_CONSUMER_COMPLETE`.

`SOURCE_MANIFEST.json` records the upstream commit, original git modes, blob
IDs, SHA256 and omitted files. The GPU `Material`/`GetSceneDesc` layout,
`Test.h`, `Config.h`, the maths/SIMD sources and the embedded enkiTS tree are
not changed in their layouts; the old (flight-disabled) Trace/Scatter random
stream and the 16x12 CPU image are unchanged (the regression asserts
`rays=3830` and `linear_sum=630.087393368`, identical to the pre-change
baseline).

## Public API (`Cpp/Source/FlightMedium.h`)

```cpp
enum FlightOrigin { SurfaceOrigin = 0, CollisionOrigin = 1 };
struct FlightBox { float3 lo; float3 hi; };

double FlightSurvival(FlightOrigin origin, double sigma, double distance);
double FlightQuantile(FlightOrigin origin, double sigma, double u);
bool   ConfigureFlight(double sigma, const float3& albedo,
                        const std::vector<FlightBox>& boxes);
float3 TraceFlight(const Ray& ray, uint32_t& state, int& rays);
```

* Laws, with `d` = world arc length inside the **box union** only:
  * Collision start (reset after every volume collision):
    `Sc(d) = (1 + sigma*d) * exp(-sigma*d)`,
    `pc(d) = sigma^2*d*exp(-sigma*d)`.
  * Surface start (camera rays and every real surface scattering reset):
    `Su(d) = (1 + sigma*d/2) * exp(-sigma*d)`,
    `pu(d) = (sigma/2)*(1 + sigma*d)*exp(-sigma*d)`.
* `FlightSurvival`/`FlightQuantile` throw `std::invalid_argument` on
  non-finite parameters, `sigma <= 0`, negative `distance`, or `u` not
  strictly in `(0,1)`. Quantiles are computed by bracketed bisection in
  double; the CDF round-trip error is at round-off level (the suite asserts
  `|CDF(F^-1(u)) - u| <= 1e-10` and geometry/collision positions agree within
  `2e-5` world units).
* `ConfigureFlight` validates sigma (finite, > 0), the RGB albedo (finite,
  each component in `[0,1]`) and every box (finite corners, `lo <= hi`) into a
  local candidate and only then commits; an illegal configuration returns
  `false` and leaves the previous configuration untouched. An empty box list
  is valid and **disables** the medium (default state is disabled too).
  Configuration is set before rendering and only read during `DrawTest`;
  worker threads never mutate it.
* Per new start exactly one `u` is drawn from the existing
  `RandomFloat01` (xorshift) and clamped to `[2^-24, 1-2^-24]`; the free path
  is inverted from the matching CDF. The remaining medium-distance budget is
  carried through merged segments: box exits/entries and repeated advances
  preserve it, vacuum gaps pause the count, and the sample is never redrawn at
  a boundary or replaced by an exponential draw.

## How the transport is integrated

`Cpp/Source/Test.cpp` now includes `FlightMedium.h` and the existing
`Trace` dispatches to `FlightTrace` when `FlightConfigEnabled()`; with the
medium off the original `Trace`/`Scatter` bodies run verbatim (same RNG call
order, same arithmetic). `TraceRowJob` and `DrawTest` are the unchanged
production entry points, so a configured flight is rendered by the same
enkiTS parallel row jobs.

For each `Trace` segment the finite ray is split into ordered, non-overlapping
merged box-union segments on `[0, tEnd]`, where `tEnd` is the original sphere
hit (`HitWorld`, `kMinT..kMaxT`) or `kMaxT` for the sky. The sampled free path
is marched through that plan: exhaustion before the endpoint commits a volume
collision; otherwise the original entity/sky event is reached. A collision and
an entity at the same course resolve to the entity (tie tolerance at the
`2e-5` accuracy scale). Box boundaries themselves never consume depth, emit
light or draw random numbers. Volume collisions and entity events share
`kMaxDepth = 10`; at the depth endpoint only the due endpoint emission/sky is
returned (no scatter or direct estimate).

At a volume collision the throughput is multiplied by the configured RGB
scattering albedo (albedo zero is exact pure absorption), the continuation
direction is uniform on the unit sphere and the phase is `1/(4*pi)`; no extra
density/survival factor is applied to the main continuation (survival sampling
already decided reachability). Both volume collisions and Lambert surface
hits run the real sphere-light direction/solid-angle sampling:

* surface Lambert shadow terms multiply the finite light segment by
  `Su(d)` with `d` = box-union length to the sampled sphere hit;
* volume direct-light terms use the same cap sampling with isotropic phase
  `1/(4*pi)` and multiply the finite light segment by `Sc(d)`;
* any entity blocking the sampled shadow ray (`hitID != light`) gives no
  contribution.

The volume/Lambert direct terms own emissive attribution for hits reached by
the continuation without another scatter (the continuation is launched with
the existing `doMaterialE = false` convention); Metal/Dielectric reflection
and refraction and later new scatters are decided again per event, and the sky
is never removed.

## CPU scene setup / restore, constant sky, single-ray entry

All extra entry points are declared in `Cpp/Source/FlightMedium.h` and
implemented in `Cpp/Source/Test.cpp` (the production scene sources stay the
same files):

* `InitializeTest()` / `ShutdownTest()` — create/delete the embedded enkiTS
  scheduler (already used by the fixed consumer and the draw cases).
* `UpdateTest(time, frame, w, h, flags)` — rebuilds the SoA sphere layout,
  the emissive-sphere list and the camera from `s_Spheres`/`s_SphereMats`.
  Call this after any scene change and before `TraceFlight`/`DrawTest`.
* `FlightTestSceneInstall(const FlightTestSphereDesc* spheres, int count,
  int width, int height)` — deterministic regression scene setup: snapshots the
  original 46-sphere production scene once, neutralizes every unused slot
  (impossible far spheres / black materials) and installs the small explicit
  sphere list (type 0 Lambert / 1 Metal / 2 Dielectric, albedo, emissive,
  roughness, ri), then syncs the SoA/emissives/camera exactly like
  `UpdateTest`.
* `FlightTestSceneRestore(int width, int height)` — restores the snapshotted
  production spheres/materials/camera/emissive list and calls `UpdateTest`.
  The regression suite uses an RAII guard around every transport case.
* `FlightSetConstantSky(int enabled)` — when enabled the flight path's
  no-hit color is the constant environment `(0.15, 0.21, 0.3)` (the
  Mitsuba-style sky used by the analytic/reference checks); default is the
  original gradient sky. The disabled legacy `Trace` sky branch is untouched.
* `TraceFlight(const Ray&, uint32_t& state, int& rays)` — the real single-ray
  production entry at depth 0 with the `SurfaceOrigin` law; it enters the
  integrated production `Trace` (and therefore the same `Scatter`, sphere lights
  and depth rules as `DrawTest`). `TraceFlightRecorded` and
  `TraceFlightAs(..., origin, report)` add a trajectory sink / explicit start
  law for regression; `FlightLastReport()` returns the thread-local report of
  the latest `TraceFlight` on the calling thread.
* Read-only trajectory interface: `FlightTraceReport` / `FlightEventRecord`
  expose the real start origin (`SurfaceOrigin`/`CollisionOrigin`), the raw and
  clamped `u`, the inverted free path, the merged segment plan, the consumed
  medium length, the event ray parameter and the exact world position used by
  the renderer, plus per-trace sample/start/collision counters. Lower-level
  inspectors `FlightBuildUnionFor`, `FlightBuildUnion`, `FlightUnionLength`,
  `FlightStepForU`, `FlightMakeStep`, `FlightAdvanceThrough`,
  `FlightEndpointWins`, `FlightDrawSample` are also public for the segment
  checks. `FlightTestSphereLight`, `FlightTestVolumeLight` and
  `FlightTestHitWorld` expose the real light-sampling/shadow machinery for
  exact formula checks.

## Regression groups and preserved comparable outputs

`bash task_support/run.sh target` builds `tests/flight_transport.cpp` with
`task_support/driver.c` and requires, for each group, a
`^GROUP <group> cases=... checks=... COMPLETE$` line and a final
`^TARGET_COMPLETE cases=...$`. The current suite registers 21 cases / tens of
thousands of assertions:

* `laws` — exact survival values; CDF round-trip for both laws over a fixed
  u grid and a 300-sample RNG sweep; independent Simpson quadrature of the
  densities verifying CDFs, total mass and the analytic moments
  (surface mean `1.5/sigma`, collision mean `2/sigma`; second moments
  `4/sigma^2` and `6/sigma^2`); invalid-argument throwing and atomic
  `ConfigureFlight` rejection.
* `segments` — single-box chords, start-inside, boundary/parallel faces,
  reverse rays, shuffled input ordering, one sampled free path carried across
  two separated boxes with the vacuum gap uncounted (collision at the
  hand-computed position), overlap/contained/triple union deduplication, and
  exact same-course entity priority.
* `transport` — the real `TraceFlight` path with fixed seeds: albedo-zero
  pure absorption checked per sample against the independently inverted law
  and by a 4000-ray ensemble vs `Su(2)=2e^-2` plus a 20000-sample
  independent `mt19937` reference (printed with n/mean/standard error/z);
  surface-vs-collision law ensembles at d=2 (`Su(2)=0.2707` vs
  `Sc(2)=0.4060`); constant-sky multi-isotropic scattering matched against
  an independent double-precision random-walk reference (means and standard
  errors printed); the depth cutoff giving an exact black 11-call chain
  (depth 0..10) with the correct origin sequence; exact bit-close checks of
  the real Lambert `Su` sphere-light term and the volume `Sc`/`1/(4pi)` term
  against independently replicated RNG + geometry; occlusion forcing the
  light term to zero for 16 seeds; direct emissive attribution
  `(30.12, 25.168, 15.24)` for a direct light hit and 64/64 strong blue
  direct terms through the corridor box; threaded enabled `DrawTest`; and
  the one-shot-vs-segmented trajectory carry agreement.

Comparable artifacts are written under `.task-build/flight_artifacts/`
(created by the run; not source):

* `trajectory_oneshot_vs_segmented.txt` — per-segment budget table, the
  recorded one-shot event and an independent segment-by-segment carry with
  the match error (limit `2e-5`).
* `disabled_cpu_draw_16x12.txt` — the disabled-mode 16x12 RGBA image, ray
  count and linear sum, directly comparable to the original baseline output
  (`CPU_BASELINE_COMPLETE pixels=192 rays=3830 linear_sum=630.087393368`).
* `absorption_ensemble.txt`, `multiscatter_means.txt`,
  `enabled_cpu_draw_8x8.txt` — the fixed-seed reference statistics and the
  threaded flight draw summary.

The test run prints `FLIGHT_REF ...` lines with the independent reference
sample counts, means and error basis (analytic value, standard error and
sigma deviation), and `FLIGHT_ARTIFACT`-style paths are recorded in the
artifact headers.

## Verified result of `bash task_support/run.sh target`

The delivered tree is green with the fixed toolchain (`Apple clang`,
`-std=c++17 -O1 -pthread`, arm64):

```
FLIGHT_API_CONSUMER_COMPLETE
GROUP laws      cases=4  checks=3980 COMPLETE
GROUP segments  cases=6  checks=67   COMPLETE
GROUP transport cases=11 checks=25663 COMPLETE
TARGET_COMPLETE cases=21
CPU_BASELINE_COMPLETE pixels=192 rays=3830 linear_sum=630.087393368
```

The final `CPU_BASELINE_COMPLETE` line is exactly the pre-change baseline
(flight disabled by default / empty configuration), confirming the old
Material/GetSceneDesc GPU layout, the legacy random stream and the original
CPU image are unchanged. Representative transport evidence from the fixed
seeds: absorption ensemble `0.2685` vs analytic `Su(2)=0.2706706`
(z=-0.31; independent mt reference n=20000 mean=0.2750, z=1.37); surface vs
collision starts at d=2 give `0.2700` vs `Su(2)=0.27067` and `0.4113` vs
`Sc(2)=0.40601`; the constant-sky multi-scatter ensemble matches the
independent reference channel-by-channel (`(0.08165,0.11431,0.16331)` vs
`(0.08187,0.11462,0.16375)`); the depth-cutoff chain is an exact black
11-call trace with the `Surface -> Collision...` origin sequence; the exact
`Su`/`Sc` light-term checks match the independently replicated formulas to
printed 5 digits; the one-shot vs segmented trajectory carry error is `0`.

Note: the target runner keeps the regression output in
`.task-build/target_output.log` instead of `mktemp` under the system temp
directory, because sandboxed execution may deny `mkstemp` in the user temp
folder; the build directory is created by the script and is writable.

