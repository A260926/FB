# Deep volume compaction — `DeepImage::compactVolumes(epsilon)`

This document describes the in-place volume-sample reduction added to
`IlmImfUtil` (`ImfDeepImage.h`, `ImfDeepVolumeCompaction.h`,
`ImfDeepVolumeCompaction.cpp`).  The feature is exercised by
`task_tests/deep_reduce.cpp` and driven by `task_support/run.sh target`.

## What it does

A deep pixel in this task's input domain stores exactly the six `FLOAT`
channels `Z`, `ZBack`, `A`, `R`, `G`, `B` (sampling rate 1).  Each pixel's
samples are ordered by strictly increasing `Z` and their depth intervals
`[Z, ZBack]` do not overlap:

* `Z < ZBack` is a **uniform volume segment**: `0 <= A < 1`, the stored
  `R, G, B` are premultiplied colors with `0 <= R,G,B <= A`, and `A == 0`
  implies `R == G == B == 0`.
* `Z == ZBack` is a **surface sample**: `A <= 1` (including `A == 1`) with
  the same premultiplication rule.

`compactVolumes(epsilon)` replaces maximal runs of **end-to-end touching**
volume segments (`ZBack[k] == Z[k+1]` as stored floats) by the minimum
number of replacement uniform volume segments that satisfy the continuous
error bound below.  Gaps (`ZBack[k] < Z[k+1]`) and surface samples are
hard barriers: they are preserved unchanged, no sample is invented and no
merge ever crosses a barrier or a gap.

For every contiguous volume run the planner solves a shortest-path
partition over all legal groups:

* a group `[i..j]` is one candidate replacement segment spanning
  `[Z[i], ZBack[j]]`; its stored `Z`/`ZBack` are the untouched endpoint
  floats and its `A,R,G,B` are the front-to-back **over** result of the
  original group computed in `double`, then converted to the actual
  stored `FLOAT`;
* the group is legal only if the continuous comparison (next section)
  stays within `epsilon` for all four channels **and** the float-rounded
  candidate alpha is not exactly `1.0f` (a replacement volume with alpha
  `1` is not representable under the input contract; a single original
  segment is always kept as-is);
* the partition with the fewest output segments is chosen; ties are
  resolved by the lexicographically smallest sequence of original
  segment-end indices.  A farthest-prefix greedy pass is neither used nor
  sufficient, because group legality is not monotone in the span and the
  tie rule is global.

The whole image — every valid level of `ONE_LEVEL`, `MIPMAP_LEVELS`
(diagonal levels) and `RIPMAP_LEVELS` (all `(lx, ly)` levels), every
pixel including empty pixels and offset data windows — is validated and
planned in private storage before the image is touched.  Publication only
shrinks per-pixel sample counts through the existing
`SampleCountChannel::set` path and overwrites the six channel lists in the
existing buffers; no temporary `DeepImage` is created, no channel or level
is reparented and no sample pointer is replaced.  Any validation or
planning failure throws `Iex::ArgExc` with a message locating
`level (lx, ly)`, `pixel (x, y)` and `sample i`, and leaves sample counts,
all channel values, the data window, level mode, rounding mode and channel
attributes unchanged.

## Meaning of `epsilon`

`epsilon` is a **per-merge-segment** absolute tolerance on the four
premultiplied channels `A, R, G, B`.  For each candidate group the
library independently starts from transparent black and compares, at
every depth `d` in the group's merged interval
`[Z[begin], ZBack[end]]`, the prefix RGBA curve of the original group
against the prefix curve of the float-rounded candidate.  A merge is
accepted only when

```
max over d in [Z0, Z1], over k in {A,R,G,B} | P_orig,k(d) - P_cand,k(d)| <= epsilon
```

The tolerance is therefore a local, merge-by-merge bound.  It is **not** a
whole-pixel bound: several accepted merges are chained through later over
compositing and their small errors can accumulate, so the complete output
pixel can differ from the original pixel by more than `epsilon`.  The
report therefore carries a separate `globalMaxError` from a full
published-output vs original-pixel re-comparison.  Callers must report
`globalMaxError` (with its level/pixel/depth/channel/side) as the
whole-image fidelity figure and must not present the per-segment limit as
a pixel-wide guarantee.

`epsilon` must be a finite, non-negative `double`; `NaN`, infinities and
negative values throw.

## Continuous error computation

The prefix curve follows the deep-volume model exactly:

For an original volume segment with stored alpha `A` and premultiplied
color `RGB` (so the straight color is `RGB/A`), at fraction

```
f = (d - Z) / (ZBack - Z) in [0, 1]
```

the local accumulated alpha and premultiplied color are

```
a_local(f) = 1 - (1 - A)^f
c_local(f) = (RGB / A) * a_local(f)          (A == 0 -> zero contribution)
```

and this partial contribution is over-composited (front to back) onto the
prefix of earlier segments: for background premultiplied RGBA `(ba, bc)`
and a new local contribution `(la, lc)` with the new sample behind,

```
a_out = ba + (1 - ba) * la
c_out = bc + (1 - ba) * lc
```

A surface sample contributes its complete stored `(A, RGB)` at every
`d >= Z == ZBack`; the curve has a step there, so error maxima at surface
depths are evaluated as both left and right limits
(`DEEP_VOLUME_ERROR_LEFT_LIMIT` / `..._RIGHT_LIMIT`).

The maximum is not found by endpoint checks or fixed-density sampling.
The depth axis is split at every sample endpoint (and at both one-sided
limits of each breakpoint).  On each open interval between consecutive
breakpoints each curve is a constant background plus at most one active
exponential profile, so for each channel the signed difference is

```
delta(d) = D + alpha * exp(-rA*(d-zA)) + beta * exp(-rB*(d-zB))
```

whose stationary points satisfy `delta'(d) = 0`, an equation with at most
one solution per interval and channel (the two exponential derivative
terms have a monotone ratio).  The library evaluates both interval
endpoints (both sides at breakpoints) and every analytically located
interior root with the direct profile formula, so interior extrema that
endpoint-only or coarse sampling would miss are included.  The candidate
curve always uses the **FLOAT-converted** candidate values (promoted back
to `double`); a candidate that passes as a `double` but whose stored float
alpha becomes `1.0f` is rejected by the explicit gate above.

After publication the library re-reads the actual channel storage and runs
the same continuous comparison for the complete original pixel (all runs,
gaps and surfaces) against the complete compacted pixel; that result is
`DeepVolumeCompactionReport::globalMaxError`.

## Report and call usage

```cpp
#include <ImfDeepImage.h>      // brings in ImfDeepVolumeCompaction.h
#include <ImfDeepImageIO.h>
#include <ImfThreading.h>

using namespace Imf;

DeepImage image(Box2i(V2i(3, 5), V2i(9, 8)),
                MIPMAP_LEVELS, ROUND_DOWN);
for (const char *n : {"Z", "ZBack", "A", "R", "G", "B"})
    image.insertChannel(n, FLOAT);
// ... fill every level/pixel with valid samples ...

DeepVolumeCompactionReport report = image.compactVolumes(/*epsilon=*/1e-3);

std::cout << "samples " << report.originalSampleCount
          << " -> " << report.outputSampleCount
          << " (removed " << report.samplesRemoved() << ")\n";

for (const DeepVolumeSegmentRecord &s : report.segments)
{
    std::cout << "level (" << s.levelX << "," << s.levelY << ") pixel ("
              << s.x << "," << s.y << ") output #" << s.outputIndex
              << " covers original samples [" << s.originalBegin
              << ", " << s.originalEnd << "]"
              << (s.merged ? " MERGED" : " kept")
              << " stored Z=" << s.z << " ZBack=" << s.zBack
              << " A=" << s.alpha << " RGB=" << s.r << "," << s.g << "," << s.b
              << " localMaxErr=" << s.localMaxError
              << " at d=" << s.localErrorPoint.depth
              << " channel " << s.localErrorPoint.channel << "\n";
}

std::cout << "worst per-merge local error: "
          << report.localMaxError.error
          << " at level (" << report.localMaxError.levelX << ","
          << report.localMaxError.levelY << ") pixel ("
          << report.localMaxError.x << "," << report.localMaxError.y
          << ") d=" << report.localMaxError.depth
          << " channel " << report.localMaxError.channel << "\n";

std::cout << "whole-pixel global error: "
          << report.globalMaxError.error
          << " at level (" << report.globalMaxError.levelX << ","
          << report.globalMaxError.levelY << ") pixel ("
          << report.globalMaxError.x << "," << report.globalMaxError.y
          << ") d=" << report.globalMaxError.depth
          << " channel " << report.globalMaxError.channel
          << " side=" << report.globalMaxError.side << "\n";

// The image is now an ordinary DeepImage: save/reload, shiftPixels,
// sample-count changes, a second compactVolumes() call and
// CompositeDeepScanLine all work through the original channels/levels.
saveDeepImage("compacted.exr", image);
```

`report.levels` carries per-level windows and sample totals;
`report.segments` has one record per output sample in level / pixel /
output-index order with the inclusive original range and the stored
values.  The report is a plain value object; it is not serialized into the
EXR file (the compacted sample table and channels are, via the normal deep
I/O paths).

## Build integration

* CMake: `OpenEXR/IlmImfUtil/CMakeLists.txt` lists
  `ImfDeepVolumeCompaction.cpp` / `.h` in the `IlmImfUtil` library.
* Autotools: `OpenEXR/IlmImfUtil/Makefile.am` lists the same files.
* The task harness builds them through `task_support/CMakeLists.txt` and
  the acceptance command is `sh task_support/run.sh target`, which builds
  the existing baseline and `task_tests/deep_reduce.cpp` and checks the
  markers `DEPTH_REDUCTION_NORMAL_OK`, `CONTINUOUS_BOUND_OK`,
  `GLOBAL_MINIMUM_OK` and `DEEP_STORAGE_OK`.
