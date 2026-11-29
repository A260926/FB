CPU baseline: bash task_support/run.sh baseline
Target: bash task_support/run.sh target

The runner builds the fixed CPU production sources and embedded enkiTS directly with C++17 and pthread. No GPU, assets, package manager or downloads are used. It uses fresh object compilation on each invocation. The -include cstring flag supplies the standard memcpy declaration without changing upstream sources.

Add Cpp/Source/FlightMedium.h/.cpp and tests/flight_transport.cpp as requested. The header must include Maths.h and vector and declare the exact public API described in the request. The target forcibly includes this header, links the new implementation and a fixed API consumer, then runs laws/segments/transport through task_cases and TASK_CHECK. Each registered case must reach its return and contain a real assertion. The fixed consumer verifies two survival values and invokes the actual disabled-mode single-ray path; it is scaffolding, not a volume implementation. The CPU scene setup/restore and trace-history interface may be designed by the implementer and documented here.

SOURCE_MANIFEST.json records upstream commit, original git modes, blob IDs, SHA256 and omitted files. The complete Cpp/Source tree, embedded dependency notices, and license.md are preserved without production edits. The task support files are provided scaffolding.

## Flight medium (implemented)

Non-exponential free-path volume scattering on the CPU path, in
Cpp/Source/FlightMedium.h/.cpp, hooked into the production Trace, Scatter,
TraceRowJob and DrawTest in Cpp/Source/Test.cpp. C++17 standard library and the
in-tree enkiTS only.

Medium model: the union of axis-aligned FlightBox volumes (overlaps counted
once, vacuum gaps allowed between boxes), a finite positive sigma and an RGB
scattering albedo in [0, 1]. Solid spheres stay ordinary surfaces. Free-path
laws over the medium arc length d (world units, union of boxes only):

- CollisionOrigin: Sc(d) = (1 + sigma*d) * exp(-sigma*d), pc = sigma^2 d e^{-sigma d}
- SurfaceOrigin:   Su(d) = (1 + sigma*d/2) * exp(-sigma*d), pu = sigma/2 (1 + sigma d) e^{-sigma d}

The camera and every real surface scatter are surface origins; every volume
collision resets to a collision origin. Each new origin draws exactly one u
(RandomFloat01 clamped to [2^-24, 1-2^-24]) inverted through the matching CDF;
the remaining medium distance is carried across box exits/entries (pausing in
vacuum) without resampling. Collisions and solid events share the same scatter
depth; box boundaries consume no depth, emit nothing and draw no randoms; an
exact collision/solid tie goes to the solid. At a collision the throughput
only multiplies the scattering albedo (phase 1/(4*pi) cancels the uniform
sphere pdf; no extra density/survival factor). Collision direct lighting
reuses the sphere-lamp direction/solid-angle sampling with Sc transmittance
over the finite lamp segment; Lambert lamp terms use Su the same way; any
solid blocking the lamp gives no contribution. Continuation never multiplies
Sc/Su again (survival sampling already decided arrival). Lamp emission hit
right after a collision/Lambert (which already did direct estimates) is
suppressed; specular events and the sky are unaffected. At the depth end only
endpoint emission/sky is accumulated.

Public API (FlightMedium.h): FlightOrigin { SurfaceOrigin, CollisionOrigin },
FlightBox { lo, hi }, FlightSurvival, FlightQuantile (both throw
std::invalid_argument on non-finite sigma, sigma <= 0, negative/non-finite
distance or u outside (0, 1)), ConfigureFlight, TraceFlight. ConfigureFlight
validates sigma/albedo/boxes and rejects invalid configurations before
changing the old state; an empty box list disables the medium (the default).
Configure between draws only; the configuration is read-only while drawing.

Integration: FlightMedium.cpp registers a FlightHooks table with the
production tracer at static-init time (FlightRegisterHooks, defined in
Test.cpp). When the implementation is not linked (baseline mode) or the
medium is disabled, Trace/Scatter keep the original code path, random stream
and image; the target-built baseline binary prints the same
CPU_BASELINE_COMPLETE linear_sum as the pure baseline.

Read-only query/recording interfaces:
- FlightMediumEnabled/Sigma/Albedo/BoxCount: current configuration.
- FlightMediumSegments(ray, t0, t1, out, capacity): ordered, non-overlapping
  medium segments of the box union clipped to a finite ray window (one-shot
  form; sum of lengths is the total medium length).
- FlightAdvance(ray, t0, t1, freePath, &available): the segmented advance used
  by production; returns the collision ray parameter or a negative value on
  survival (an exact tie with the remaining medium length survives). The
  one-shot segment list and the segmented walk are directly comparable, and
  tests compare both against the recorded trajectories.
- FlightSetEventLog(events, capacity, count): per-thread trajectory log. Each
  FlightEvent records the real origin type, the clamped sample u, the sampled
  free path, the available/consumed medium lengths and the collision position
  (valid when collided). Used single-threaded with TraceFlight; worker threads
  never record.

CPU scene setup/restore for tests (declared in FlightMedium.h, implemented by
the production tracer in Test.cpp):
- FlightSceneSnapshotSize/FlightSaveScene/FlightRestoreScene: opaque full
  scene snapshot (spheres, materials, camera, emissive list, sky state);
  restore rebuilds the derived data.
- FlightSphereCount/FlightSetSphere/FlightSetMaterial: reposition a sphere or
  replace a material (FlightMatLambert/Metal/Dielectric mirror the production
  material types) and rebuild the derived scene data.
- FlightSetConstantSky(enable, color): constant sky override used by Trace
  instead of the gradient (default off).
- TraceFlight(ray, state, rays): real single-ray entry into the production
  tracer (depth 0, doMaterialE true, surface origin), the same code path that
  TraceRowJob/DrawTest use. TraceFlightProduction is the shared entry with
  explicit depth/origin. Call UpdateTest once before tracing so the derived
  scene data exists.

Regression tests (tests/flight_transport.cpp, groups laws/segments/transport):
distribution laws checked against independent density quadrature (CDF,
moments) and an independent bisection inversion; segment geometry (inside
origins, reversed/parallel rays, overlap dedup, touching boxes, vacuum gaps,
tangents, window clipping, solid-first and exact ties); end-to-end transport
with fixed seeds: pure-absorption transmittance against the analytic Su,
multiple isotropic scattering under a constant sky, surface- versus
collision-origin survival laws read back from the trajectory log, finite
sphere lamp with occlusion, emission attribution, depth cutoff, and an
independent random-flight reference implementation that prints sample counts,
means and standard errors for every statistical comparison. Disabled-mode
results are kept comparable: the transport tests assert the original
16x12-draw ray count and linear sum, and the baseline binary prints them too.
