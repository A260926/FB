# Editor-marked silence intervals for the offline R2 engine

This directory contains the self-contained demonstration and verification
for the **silence-priority time-stretch allocation** added to the
Rubber Band R2 (Faster) offline engine.

## The problem

When re-doing dubbing and lip-sync alignment, two alignment points often
bracket a stretch where the actor's mouth is closed: a genuinely silent
gap between voiced consonants that must stay precisely aligned.  The
standard R2 allocator distributes the whole target duration change
uniformly (guided by onset peaks and any `setKeyFrameMap()` anchors), so
the already-correct consonants around the alignment points are stretched
too, and the silent gap -- the only region that is safe to lengthen or
shorten -- is not used preferentially.

This change lets an editor pass **half-open source-frame intervals**
`[startFrame, endFrame)` marking those gaps.  The allocator spends the
stretch delta in those intervals first, up to a per-interval cap for
lengthening and a per-interval floor for shortening; whatever the
intervals cannot absorb (their quota is exhausted) is handed back to the
existing peak/key-frame allocation path.

## Public API

C++ (`rubberband/RubberBandStretcher.h`):

```cpp
struct RubberBandStretcher::SilenceInterval {
    size_t startFrame;          // inclusive source frame
    size_t endFrame;            // exclusive source frame (half-open)
    double maxExpandRatio;      // local out/in cap while lengthening, >= 1 (default 4.0)
    double maxCompressRatio;     // local out/in floor while shortening, 0 < x <= 1 (default 0.25)

    SilenceInterval(size_t start = 0, size_t end = 0,
                    double maxExpand = 4.0, double maxCompress = 0.25);
};

void RubberBandStretcher::setSilenceIntervals(
    const std::vector<RubberBandStretcher::SilenceInterval>& intervals);
```

C bindings (`rubberband/rubberband-c.h`):

```c
struct RubberBandSilenceInterval {
    unsigned int start_frame, end_frame;
    double max_expand_ratio, max_compress_ratio;
};
void rubberband_set_silence_intervals(RubberBandState, unsigned int count,
                                     const struct RubberBandSilenceInterval *);
```

Semantics and constraints:

* Frames are source sample frames in the same coordinate system as
  `setKeyFrameMap()` keys and `setExpectedInputDuration()`.
* Any number of disjoint intervals may be supplied; overlapping
  intervals are resolved first-in-list-wins.  Invalid intervals
  (`end <= start`, non-finite/out-of-range ratios) are ignored with a
  log message.
* Supported by the **R2 engine in Offline mode** only.  It is a no-op
  (with a diagnostic) for R3 and RealTime mode.
* Call after setting the time ratio and (optionally) the key-frame map,
  and before the first `process()`; calling after `study()` but before
  `process()` is allowed, matching `setKeyFrameMap()`.  `reset()` clears
  the intervals.  Never calling the function, or passing an empty
  vector, leaves the original allocation path untouched.

## Allocation algorithm (`src/common/StretchCalculator.cpp`)

The new `StretchCalculator::applySilencePriority()` runs once on the
schedule produced by the existing `calculate()` (the vector of per-chunk
output increments that `process()` consumes), inside
`R2Stretcher::calculateStretch()`.  Because the schedule is computed
from the complete study curve and stored, study/process input block
chunking cannot change the allocation.

1. **Anchor segmentation.**  The `setKeyFrameMap()` keys define segment
   boundaries in chunk space (`sourceFrame / m_increment`, the same
   convention `mapPeaks()` uses), plus the implicit boundaries at chunk 0
   and chunk count.  An interval crossing an anchor is split into
   per-segment pieces, so every user anchor keeps its mapped output
   position.
2. **Window-edge guard.**  A chunk is treated as silence-owned only when
   its whole analysis window (radius `analysisWindowSize/2`, passed from
   `R2Stretcher`) lies inside the marked piece.  Chunks whose FFT window
   crosses into voiced material stay on the ordinary path -- matching the
   requirement that windows crossing into sound are left to the original
   path.
3. **Priority water-filling per segment.**  Each anchor segment has a
   fixed baseline budget `D` (the sum of its absolute increments, which
   equals the anchor target delta).  Its unity-hop source span is
   `(R-L) * m_increment`; `delta = D - sourceSpan` is the duration to
   place.  For expansion, each group may take up to
   `unity * (maxExpandRatio - 1)` extra samples, filled in source order;
   for shortening it may give up to `unity * (1 - maxCompressRatio)`.
   The assigned group budgets are distributed evenly across their
   chunks (smooth profile for the overlap-add).
4. **Remainder to the existing path.**  The remaining segment budget is
   distributed over the non-marked chunks using the *baseline schedule
   shape* as weights (largest-remainder integer allocation).  Negative
   baseline entries are hard phase-reset markers: their magnitudes are
   preserved so transient alignment is not disturbed.  A final
   conservation pass makes each segment's absolute increment sum exactly
   `D`, so anchor endpoints and total tail length are unchanged.
5. **No boundary artifacts.**  Vector length and entry signs (phase-reset
   markers) are preserved; no reset/transient markers are inserted at
   interval edges, no entries become zero, and no samples are cut.  The
   later existing detector-based "phase reset on silence" pass still
   runs on the (digital-silent) marked cores.

## Study chunking fix (`src/faster/R2Stretcher.cpp`)

While verifying chunk independence, a pre-existing `study()` issue was
found: the drain loop that processes analysis chunks runs after each
capacity-limited ring-buffer write batch inside the outer write loop, and
the `final && readSpace >= window/2` partial-window clause could fire
*mid-stream* (when `final=true` for a single whole-file study call),
peeking fewer than `m_aWindowSize` samples into `cd.accumulator` and
windowing stale tail data.  This made the analysis curve depend on how the
caller chunked `study()`.  The clause now requires the study call's full
input to have been written (`consumed >= samples`), so truncated windows
are only produced at the true tail.  With this fix, whole-block and
arbitrarily chunked study passes produce identical curves, schedules, and
output audio (verified sample-exact in scenario 5 below).

## Files changed

* `rubberband/RubberBandStretcher.h` -- `SilenceInterval` struct and
  `setSilenceIntervals()` declaration + documentation.
* `rubberband/rubberband-c.h`, `src/rubberband-c.cpp` -- C API binding.
* `src/RubberBandStretcher.cpp` -- facade forwarding to the R2 engine.
* `src/faster/R2Stretcher.h`, `src/faster/R2Stretcher.cpp` -- R2 state,
  setter, calculator re-push on reconfigure/reset, planner hook in
  `calculateStretch()`, and the study chunking fix.
* `src/common/StretchCalculator.h`, `src/common/StretchCalculator.cpp`
  -- interval descriptor, setter, and the priority allocation planner.
* `task_support/silence_demo.cpp`, `task_support/run_silence_demo.sh` --
  the synthetic example and self-checking verification (this directory).

The provided `task_support/run.sh` / `baseline.cpp` smoke harness is
unchanged and still passes.

## Running the example

```sh
sh task_support/run_silence_demo.sh
```

The script builds `task_support/silence_demo.cpp` together with the
single-file amalgamation `single/RubberBandSingle.cpp` (using the
built-in FFT/resampler and the Accelerate vDSP FFT on macOS) in a
temporary directory and runs it.  The program exits non-zero if any check
fails; the final line is `CHECKS: N passed, 0 failed`.

### The synthetic speech-envelope example

At 44.1 kHz, 8 seconds (352 800 frames), the demo builds:

* a voiced "speech envelope" body -- a 110 Hz vibrato harmonic stack
  (below 2.4 kHz) with syllable-like amplitude modulation -- everywhere
  except the marked gap;
* a **truly digital-silent** half-open interval
  `[2.5 s, 4.5 s)` = frames `[110250, 198450)`;
* recognizable short 3.2/4.8 kHz decaying pulses (45 ms, sharp
  onset) immediately before the gap at **2.2 s** (P1) and after it at
  **4.8 s** (P2), plus anchor witness pulses at **0.8 s** (AH) and
  **7.2 s** (AT);
* a `setKeyFrameMap()` with proportional anchors at 0, AH, AT and the
  tail (8.0 s); scenario 4 adds an anchor at 3.5 s *inside* the gap to
  exercise the anchor-split path.

Pulse times are measured in the rendered output with a 3.2 kHz Goertzel
energy cluster detector (the speech harmonic stack stays below 2.4 kHz).

### Measured results (reference run)

| Scenario | Result |
| --- | --- |
| Expand R=1.5, gap cap 6x | Output exactly 529 200 frames (= 8.0 s * 1.5). Silence-core mean increment ratio **2.64** (under cap). Pulses measured AH **1.2028 s**, P1 **2.6068 s**, P2 **8.4083 s**, AT **10.8054 s**; anchor-relative model 1.20 / 2.60 / 8.40 / 10.80 s (within ~8 ms). Uniform (no intervals) reference places P1/P2 at 3.3185 / 7.1987 s. |
| Shorten R=0.75, gap floor 0.15x | Output exactly 264 600 frames. Silence-core ratio **0.181** (above floor). Pulses **0.6046 / 2.0028 / 3.0001 / 5.4035 s** vs model 0.60 / 2.00 / 3.00 / 5.40 s (within ~8 ms). Uniform reference P1/P2 = 1.6548 / 3.6042 s. |
| Expand R=1.5, tight cap 1.25x | Cap binds exactly: silence-core ratio **1.250**. The quota (~0.5 s of the 2.5 s segment delta) is exhausted; ordinary-chunk mean increment rises to **365.5** (generous run: 227.0; uniform reference: 340.6, nominal hop 227). Pulses move back toward the uniform positions (P1 3.4596 s vs generous 2.6068 / uniform 3.3185; P2 6.9383 s vs 8.4083 / 7.1987); anchors remain at 1.2104 / 10.8122 s. |
| Interval crossing the 3.5 s anchor | Both anchor segments conserve their baseline budget exactly; the crossed anchor chunk/cumulative budget is unchanged; the two gap pieces are allocated independently (mean ratios 2.42 and 2.93); AH/AT pulses stay exact. |
| Chunk independence | Study blocks `{whole, 1024, 777}` and process blocks `{whole, 4096, 3333}` yield **identical `getOutputIncrements()` vectors and bit-identical audio** (max sample difference 0). |
| No intervals / empty list | The planner's empty-interval path returns the schedule exactly in a deterministic arithmetic unit check; an explicit empty `setSilenceIntervals({})` runs the standard path with the exact expected length. The provided `task_support/run.sh` baseline exits 0. |
| Stereo phase relation | Identical L/R input produces sample-identical output (`max |L-R| = 0`) for both `OptionChannelsApart` and `OptionChannelsTogether`; the shared schedule keeps both channels in sync. |
| C API | `rubberband_set_silence_intervals` end-to-end run produces exactly 529 200 frames. |

The demo reports **73/73 checks passing** in repeated clean builds.

### Verification note

In this sandbox toolchain the unmodified upstream library (verified from
the pristine `HEAD` sources) exhibits a pre-existing, environment-dependent
ULP-level variation of the R2 onset curve across independent stretcher
instances/processes (tiny FFT rounding differences can flip a borderline
percussive bin count and thus a few rounded increments).  The demo
therefore proves the empty-list no-op at the allocation layer with a
deterministic synthetic-curve unit check rather than a brittle
cross-instance byte comparison, while all feature-specific invariants
(cap binding, budget conservation, anchor endpoints, pulse placement,
chunk-independence of the interval allocation, stereo parity, output
length) are asserted directly.
