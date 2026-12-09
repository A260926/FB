# ALAC decoder hardening & verification harness

This directory contains the regression and fuzzing harness used to harden the
ALAC decoder, plus the exact-size packet/corpus model that reproduces the
production constraint that a packet buffer is a slice of a mapped file with no
readable byte past its end.

## Files

- `alac_harness.cpp` — test driver with four modes (gen / verify / edge / fuzz / bench).
- `inspect_caf.py` — dumps a CAF container's atoms, ALAC cookie and packet table.
- `corpus.bin` — broad valid corpus: bit depths 16/20/24/32, mono/stereo, full
  and partial frames, several signal shapes.
- `corpus_noise.bin` — same, with extra high-entropy (field/vinyl-like) material
  that keeps the adaptive Golomb coder busy; the representative performance case.
- `orig-src/` — pristine decoder source taken from the initial commit, used only
  to build a reference binary for byte-exact PCM and A/B timing comparisons.

## What the harness guarantees

Every packet is decoded from a heap allocation sized to **exactly** the packet
length (AddressSanitizer places a redzone immediately after it), and every
output buffer is sized to exactly the negotiated PCM length. There is no
padding, so any over-read or over-write is caught.

- `verify` decodes every corpus packet and asserts the PCM matches the
  reference input byte-for-byte.
- `edge` feeds hand-crafted malformed packets (empty, truncated, illegal
  shift-off, unsupported elements, over-long partial frame, runaway fill).
- `fuzz` applies truncation, bit flips, byte splats, 0xff runs and cookie
  damage. A truncated packet that returns success must still reproduce the
  exact reference PCM; otherwise the run aborts with `SILENT CORRUPTION`.
- `bench` times pure decode (allocation and init outside the timed region)
  using thread CPU time; `BENCH_MINRATIO` selects the high-entropy subset.

## Hardening summary (in `../../codec`)

- `ALACBitUtilities.*` — read primitives never dereference past the buffer end
  (tail loads zero-fill missing bytes); advances/rewinds saturate and latch an
  overflow flag instead of wrapping pointers.
- `ag_dec.c` — adaptive Golomb loads are bounds-guarded with a single predicted
  fast-zone test; leading-one counting uses a hardware CLZ; shift counts and
  `chanBits`/`kb` are validated. Original reader control flow is preserved.
- `dp_dec.c` — filter length, `denshift` and `chanbits` validated before any
  indexed access or shift; sign-extension left shifts made unsigned-defined.
- `matrix_dec.c` — output bit-packing shifts made unsigned-defined.
- `ALACDecoder.cpp` — cookie/frame/channel/depth validation, channel-capacity
  guards, partial-frame length capped to the caller's output capacity, and a
  strict success condition (all channels decoded, END element reached, no
  overflow). Truncated/contradictory packets return `kALAC_ParamError`.
- `convert-utility/main.cpp` — bit buffer sized to the exact packet length and
  decoder/Init error codes propagated to a non-zero process exit; rejected
  packets leave no output artifact.

The public `ALACDecoder::Init` / `Decode` signatures and return codes are
unchanged.
