# Near-lossless ALAC encoding

`ALACEncoder` gained a bounded-error mode for 16-bit signed mono PCM. It is
configured with

```cpp
int32_t ALACEncoder::SetNearLossless(unsigned maxError, unsigned beamWidth);
```

which must be called before `InitializeEncoder()`.

## Semantics

* `maxError` is the largest allowed absolute reconstruction error, **in units
  of one 16-bit PCM sample (one LSB)**. It is validated to `0..3`; `0` is the
  default and keeps every pre-existing mode byte-for-byte identical.
* `beamWidth` is the number of search paths retained at each sample position.
  It is validated to `1..64`.
* Both arguments are validated together. A legal pair returns `0`; an illegal
  pair returns `kALAC_ParamError` and leaves the previous configuration
  unchanged.
* With `maxError > 0` only 16-bit signed integer, single-channel PCM is
  supported. Any other bit depth or channel count makes `InitializeEncoder()`
  return `kALAC_ParamError`. The frame length must be `8..4096`, and each
  packet's sample count must be `8..frameLength`.
* Near-lossless takes precedence over fast mode.
* `Encode()` keeps its existing signature and byte-count convention. The
  caller still supplies the output buffer; its size must accommodate the
  ordinary upper bound (the same `mMaxOutputBytes` the legacy encoder uses).

## Output format

The output is an ordinary ALAC packet. It is a mono `ID_SCE` element with
`mode = 0`, `denShift = 9`, `pbFactor = 4`, no shift-off, a fourth-order
predictor whose initial coefficients are `init_coefs(DENSHIFT_DEFAULT)` written
into the packet header, and the cookie's default Rice parameters. The
unmodified `ALACDecoder` reads it; no decoder change was made or is needed.

If no safe path exists the encoder returns an error without touching the
output buffer, `ioNumBytes`, or any encoding history. A corrected retry after
a failed call behaves exactly as if the failure had never happened.

## Search and cost

The search advances one sample at a time. At position `i` each surviving path
tries every int16 reconstruction value within `maxError` of `x[i]`, derives
the residual that makes the standard decoder reproduce that value, advances
the adaptive predictor and entropy state, and keeps the best `beamWidth` paths
ordered by

1. the prefix's effective bit count when its residual prefix is handed to
   `dyn_comp` as a complete entropy block (this includes the truncated
   remainder, the nine-bit escape, the running mean, and the zero-run / `zmode`
   coding; it never substitutes a raw magnitude sum),
2. the cumulative squared reconstruction error,
3. the lexicographic order of the reconstructed sequence.

A zero run that has not yet ended remains open when the path is extended; the
hypothetical run coding is only counted in the pruning cost, never fixed as
permanent state. Paths are never merged.

At the end of a packet the surviving paths are ranked by the real complete
packet size (header, residual bits, `END` tag, partial-frame field, and byte
alignment), then squared error, then lexicographic order. The winner is
compared against a raw-PCM escape packet; if the escape packet is shorter or
equally long, it is chosen. The residual that is written, the code-length
accounting, and the reconstruction the decoder produces all come from this
same selected path.

Each candidate needs its own predictor and entropy state; the implementation
never re-runs a whole prefix or calls the full `Encode()` per candidate. Aside
from the backtrack record, active state is bounded by
`beamWidth * (2 * maxError + 1)`, and the backtrack record grows with one packet
length times `beamWidth`.

## What this costs, and what it loses

* Cost: roughly `beamWidth * (2 * maxError + 1)` candidate expansions per
  sample, each updating a short fourth-order predictor and entropy state, plus
  one entropy-block evaluation per surviving path at the packet end.
* The result is **no longer lossless sample by sample**: every decoded sample
  may differ from the original by up to `maxError` LSBs. Squared error, not
  exactness, is the secondary criterion. Files produced this way should not be
  treated as bit-exact archives; `maxError = 0` restores exact lossless
  behaviour.

## Example and tests

* `examples/near_lossless.cpp` builds `x[i] = (i % 3) - 1` (4096 samples) with
  `maxError = 1`, `beamWidth = 64`, writes the packet to the file named on the
  command line, and prints the packet size versus the ordinary lossless
  encoder and the largest decoded error.
* `tests/near_lossless.cpp` registers `predictor`, `entropy`, and `packets`
  cases for `bash task_support/run.sh target`. The predictor/entropy cases
  compare the production path against a small independent integer model of the
  same pruning rules (final PCM and packet residual), and cover full-scale
  values, the initial differential stage, coefficient-update early stopping, a
  zero run that continues into non-zero values of both signs, and a
  magnitude-only counterexample. The packets cases check long and short
  consecutive packets, two interleaved instances, silence, high-entropy
  signals, the error bound and packet sizes via the original decoder,
  invalid settings, retry-after-failure, and the byte-identical legacy output
  when the switch is off.
