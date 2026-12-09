# Well-conditioned Butterworth / Chebyshev I low & high pass filters

## Problem solved

The generic design route is

    analog pole/zero  ->  s-plane transform  ->  digital pole/zero
                        ->  biquad coefficients  ->  Direct Form runtime

For de-trending / DC-removal channels the normalized cutoff `fc/fs` is tiny
(`1e-4` and below). The digital poles then sit within a few ulp of `z = +/-1`,
so rebuilding the feedback coefficients `a1 ~= -2`, `a2 ~= 1` from those poles
throws away the small correction terms. On top of that, the Direct Form
realization accumulates round-off in its integrator state, which made the
reported filters drift:

* 8th-order Butterworth low pass unit-step gain read `1 + 5.4e-11 ... 1 - 2.6e-7`
  instead of exactly 1, and the result depended on the sample rate;
* the matching high pass settled at `1.16e-6` instead of 0;
* a 4th-order low pass at `fc=0.0001` had a `2.7e-5` step-response error.

The new realization keeps every reported case within `1e-9` of a 50-digit
reference, with high-pass settled floors around `1e-17..1e-50`.

## What changed

Only four classes are reimplemented; everything else is untouched and keeps
the legacy `PoleFilter`/`Cascade` path:

* `Dsp::Butterworth::LowPass` / `HighPass`
* `Dsp::ChebyshevI::LowPass` / `HighPass`

Band pass, band stop, shelves, Bessel, Chebyshev II, Elliptic, Legendre and the
RBJ biquads are unchanged. Public class names, template parameters and
`setup(...)` signatures are preserved, so existing call sites compile without
edits.

New files:

* `shared/DSPFilters/include/DspFilters/RobustFilter.h`
* `shared/DSPFilters/source/RobustFilter.cpp`

## How it works

### 1. Well-conditioned coefficients

Sections are built with closed-form factored formulas instead of reconstructing
them from the digital pole. For an analog conjugate pole `alpha +/- j*beta`,
`g = alpha^2 + beta^2` and prewarped `q = tan(pi fc/fs)`, the small feedback
corrections are evaluated directly:

    delta = 2 + a1 = 4 q (g q - alpha) / d0
    gamma = 1 - a2 = -4 alpha q / d0          (d0 = 1 - 2 alpha q + g q^2)

No nearly-equal numbers are ever subtracted. Low-pass numerators are built with
exact unit DC gain (`K = g q^2 / d0`); high-pass numerators use
`K(1-z^-1)^2` and the overall Nyquist gain is normalized by evaluating the
actual generated section gains at `z = -1` rather than trusting a fragile
closed-form product.

### 2. Three runtime engines, selected by normalized cutoff

| engine | when | property |
|---|---|---|
| fast Direct Form II | audio-range cutoffs | same cost as the legacy realization, compact 5-double section state |
| plain increment (backward difference) | middle band | a constant input yields zero differences, so the output freezes with no drift |
| full double-double increment | most extreme de-trending ratios | every delay keeps its low-order half; HP transient and long-run floor both stay below `1e-9` |

Boundaries live in `RobustFilter.cpp` (`robustFastCutoff*`, `robustDDCutoff*`),
scale with the filter order and, for Chebyshev I, with the higher pole Q. The
double-double state is allocated lazily, so audio-range filters carry only the
compact fast state.

## Verification

* `tools/golden_gen.py` builds 50-digit Decimal golden step responses for 30
  designs spanning orders 4-16, both prototypes, low/high pass, normalized
  cutoffs from `~1e-9` to `~1e-1`, and all three engines. Output is in `golden/`.
* `tools/validate_golden.cpp` runs the production filters against those vectors
  and additionally checks the long-run settled tail.
  `make check` runs the full suite plus the legacy/fast-path smoke tests.
* Current worst observed transient error vs the 50-digit reference: `2.1e-10`.

## Performance

`tools/arraybench96.cpp` is the target workload: 8 channels at 96 kHz, a 14th
order low pass plus a 10th order high pass in 4096-sample blocks
(`make bench96`). Both filters run the fast Direct Form II engine. On the
development machine the new engine measures roughly 10-15% less CPU than the
pristine legacy build on this workload, while the de-trending accuracy targets
are met by the increment engines that only engage at extreme cutoffs.
