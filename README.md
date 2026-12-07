# Distance-driven animation workspace

Production animation core is copied from GameAnimationProgramming, Chapter12/Sample03/Code. See LICENSE. No GL, cgltf, texture loader, network or binary assets are used.

Requires a C++17 compiler and bash. Run `bash task_support/run.sh baseline` to sample the generated turning/pause clip, test the end versus loop boundary, a zero-origin FastClip, ordinary CrossFadeController, and actual Pose palette times Skeleton inverse-bind.

`checks/fixture.h` builds three joints and a root position path with keys at 2,3,4,5 seconds: (10,0,3), (11,.2,3), (11,0,3), (11,0,5). The XZ path length is 3, with a stationary interval. A second input scales its root XZ coordinates by two. These are authored fixtures, not a distance-mode implementation.

`bash task_support/run.sh target` requires the new `tests/distance_motion.cpp`. It compiles all animation .cpp files and checks four nonempty assertion groups (`distance`, `handoff`, `palette`, `invalid`) through `TASK_CHECK`, then builds and runs `examples/distance_motion.cpp`. Missing, empty, skipped or early-exit tests must fail.

## Distance-driven playback

`CrossFadeController` gained a second playback path that is driven by signed path length instead of elapsed seconds. The original `Play` / `FadeTo` / `Update` seconds-based path is unchanged and the two modes never advance each other: in distance mode `Update` is a no-op and only `AdvanceDistance` moves the state.

```cpp
bool PlayDistance(Clip* clip, unsigned int root, const Transform& world);
bool FadeToDistance(Clip* clip, double fadeDistance);
bool AdvanceDistance(double ds);
Transform GetRootWorld();
double    GetSourceTime();
```

- **Units.** Distances use exactly the same units as the root position track's XZ keys. `ds` is a signed path length: positive walks forward, negative walks backward, and a single call may cross several loop boundaries. Y is never counted as distance; it stays in the pose as the root bounce.
- **Per-cycle length.** The cycle length `L` is the XZ arc length accumulated over adjacent root position keys, so a turn costs its real path length rather than the start-to-end chord. Total distance splits as `d = k*L + r` with `k = floor(d/L)` and `r` in `[0, L)`; exact multiples of `L` land back on the cycle start, including for negative `d`.
- **Eligible clips.** The clip must loop with positive duration, the named root joint must be the skeleton's parentless root, the root position track must use `Linear` interpolation with at least two keys covering `[start, end]`, root rotation keys must be Y-only unit quaternions (a missing rotation track falls back to the rest-pose root rotation) and root scale must stay one. Zero XZ path length, non-finite data or a negative fade distance make the call return `false` without changing any controller state. The clip itself is only read; its looping flag and tracks are never modified, so clips and skeletons can be shared between controllers.
- **Output.** `GetCurrentPose()` is the ordinary `Pose`, sampled from the rest pose each step and then de-rooted: the source root rigid body `G(u)` is removed from the root's local transform, keeping the Y bounce while zeroing planar translation and rotation. `GetRootWorld()` returns the accumulated world root; combine it with joint 0 of the de-rooted pose and feed the result to the existing `Pose::GetMatrixPalette` and `Skeleton::GetInvBindPose`. Root motion accumulates as rigid-body composition `W * inverse(E(d_old)) * E(d)` with `E(d) = C^k * Q(u)`, so turning is carried across loops instead of adding per-loop coordinates.
- **Cross-fades.** `FadeToDistance` freezes the currently output de-rooted pose (the blended result if a fade was already running), places the new clip on the same normalized phase `r/L` without moving the world root, and blends with the existing `Blend` using weight `sum(abs(ds)) / fadeDistance`, clamped to one. Reverse motion consumes fade distance too; `ds == 0` consumes none. Zero fade distance swaps the pose immediately while the world root stays fixed. Every call, including a switch to the same clip, restarts the transition and discards any unfinished one without queuing.
- **Switching back.** Calling `Play` leaves distance mode and restores the ordinary seconds-based path; calling `PlayDistance` again starts a fresh distance session.
- **Range.** Accumulated distances up to 10000 loop lengths in magnitude are accepted and stay within the 2e-5 tolerance; larger steps are rejected.

Portability changes only: explicit template class instantiations in Track.cpp, TransformTrack.cpp and Clip.cpp moved after definitions and written with the class keyword. The runner preincludes vec3.h, quat.h and cstring, which the original MSVC build obtained indirectly. No animation algorithm is changed. FastClip with nonzero start has an existing lookup limitation; distance mode targets Clip only.
