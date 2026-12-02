# vline~ / block~ host-time alignment

## Problem

The same envelope message drives two `vline~` objects: one in an ordinary
gain chain, one inside an FFT subpatch using `block~` overlap.  A `vline~`
scheduled its samples against the *local* sample rate of its own signal, and
reconstructed each block's time origin from the wall clock.  Inside an
overlapped block the local timeline therefore drifted relative to the host,
so two overlapping windows covering the same physical sample could start at
different envelope positions.  A jump immediately followed by a ramp then
produced an extra edge in the spectral gate.

## Model (implemented in `src/d_ugen.c`, `src/d_ctl.c`)

* The host logical clock (`pd_systime`, exposed in milliseconds via
  `clock_gettimesince`) is the single time axis for every `vline~`.
* A `block~` overlap only **repeats window executions** over overlapping
  host intervals; it does not change the physical sample rate, so the
  milliseconds between two adjacent local samples are unchanged by overlap.
  Each window execution pushes a `t_vlinewindow` giving the host time of
  local sample 0 and the physical ms/local-sample onto a per-instance stack.
* Integer up-/downsampling instead **changes the physical spacing** of local
  samples; the window mapping multiplies the spacing by down/up while window
  starts still advance by one hop per repetition.
* Window start points advance by
  `calcsize * downsample / (overlap * upsample)` parent samples per
  repetition, so nested block~ contexts compose.
* Each DSP tick gets a generation number.  The scheduling boundary is the
  host logical time at which a message is admitted: segment start/stop times
  are absolute host times, so samples strictly before the boundary keep the
  schedule in force when they were first computed and samples from it onward
  use the new schedule.  Already delivered audio is never recomputed.
* `vline~` keeps two execution paths, selected by whether the object has ever
  run inside a block~ window:
  * a **legacy path** for objects that have never been windowed: the original
    incremental, segment-consuming algorithm verbatim, so ordinary patches keep
    bit-identical sample output (verified against stock Pd, 0 differences);
  * a **pure host-time path** for any object that has been windowed (the flag
    is sticky).  Each execution — including repeated overlap windows, and even
    a later rebuild that moves the object back to the top level — seeks to the
    window origin and walks the segments without consuming them, so the same
    physical sample always yields the same value regardless of which window
    computes it and the envelope can always be recomputed for any interval.
* On a DSP graph rebuild the `vline~` object and its pending segments survive
  because the segment list is never consumed by the pure path; the live
  block~ prolog/epilog own the window stack, so old local windows cannot push
  mappings or advance the clock.  Still-running ramps and future segments
  continue on host time across the rebuild.

`stop`, negative-delay immediate jumps, plain float targets, duration and
delay inlets, and same-time jump-then-slide are all preserved.

## Headless verification (libpd)

`harness.c` registers a test-only `[vprobe~ <tag>]` object that snapshots,
per window execution, the generation, host time of local sample 0, physical
ms/sample and the whole output vector.

`run.sh` builds libpd + the harness, generates the patches below and runs the
assertion suite:

| patch        | block~ geometry                    | exercises |
|--------------|------------------------------------|-----------|
| plain        | none (top level)                   | ordinary chain |
| identity     | `64 1 1` (reblock=0)               | no-op subpatch path |
| ov2 / ov4    | `64 2` / `64 4`                    | 2x / 4x overlap |
| big          | `256 1`                            | larger local block |
| up2          | `64 1 2`                           | integer upsampling |
| down2        | `64 1 0.5`                         | integer downsampling |
| nested       | two `64 2` subcanvases             | stacked windows (total 4x) |
| ov4_rebuild  | `64 4`, geometry changed at runtime| DSP graph rebuild |

The scenario places jump-then-slide transitions one host sample before and
after a tick edge, a long ramp crossing a graph rebuild, a `stop`, a
negative-delay jump and a delayed future segment.

Checks (`analyze.py`):

* **A** repeated overlap windows within the same DSP generation agree exactly
  on every covered physical sample;
* **B** every block configuration matches the plain chain at every shared
  `(physical sample, generation)`;
* **C** the plain chain matches an independent pure-Python reimplementation of
  the segment semantics, sample by sample;
* **D** the envelope is identical before/after a DSP graph rebuild, with no
  gaps in the reconstructed timeline;
* **E** `stop` freezes the envelope and a negative delay jumps immediately.

Run:

    ./task_vline/run.sh

The stock-Pd bit-exactness check for the ordinary chain is done separately by
building a library from the original `src/d_ctl.c` (see the final comparison
in the development notes); it reports 0 differing samples.
