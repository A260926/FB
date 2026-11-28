# Decorrelation reference tests

This document describes `tests/decorr_reference.c`, `tests/decorr_blocks.c` and the driver
`task_support/check_decorrelation.sh`.  The goal is an *independent* certification of the
WavPack lossless integer decorrelator, so that the portable C implementation can be modified
later and the modifications proved correct without relying solely on "encode then decode with
the same code" round trips.

Scope: lossless, 16- and 24-bit integer PCM only.  Assembly, worker threads, floating point,
DSD and hybrid correction are out of scope and are disabled for these tests.

## What is independent

The tests never call the production `apply_weight`, `update_weight`,
`update_weight_clip`, `decorr_mono_pass`, `decorr_stereo_pass`, `store_weight`,
`restore_weight`, `wp_log2s` or `wp_exp2s`, and they do not copy the production ring-buffer
indexing.  Instead `tests/decorr_common.h` provides:

* its own weight arithmetic (`dref_predict64`, `dref_update_weight`,
  `dref_update_weight_clip`) using 64-bit intermediates and
  `floor((weight * source + 512) / 1024)`;
* its own recovery of the 8-bit logarithmic history and cheap weight representation, built
  from the mathematical definitions of the log/exp tables with the system math library (the
  generation formulas were checked against the reference codepaths over their whole range,
  but the tests do not call them);
* a **natural-time model**: every pass keeps its history in chronological order (oldest first,
  newest last) and only ever appends.  Nothing is rotated, and the production ring layout is
  not duplicated.

The only part of the library the generator reuses is the *entropy writer*
(`send_words_lossless` / `flush_word`), because the residual bitstream is explicitly allowed
to be produced by the existing entropy encoder.  The decorrelation terms, the weights, the
history and the residual values are all chosen by the plan; no encoder decides them.

## Prediction, update and the negative terms

For every pass, the prediction source is turned into a contribution
`floor((weight * source + 512) / 1024)`, and the reconstructed sample is residual + contribution.
All intermediate products (`weight * source`), rounded products (`+ 512`) and results are range
checked with `dref_check_i32`; a test fails if any intermediate leaves `int32` instead of
letting overflow define the result.

The weight update looks at the **prediction source and this frame's residual**, never at the
reconstructed sample:

* positive terms (`1..8`) and the two-point extrapolators `17` / `18`: if both source and
  residual are non-zero, the weight moves by `±delta` according to the sign of
  `source ^ residual`, with no clip;
* terms `17` and `18` predict `2*n - o` and `n + (n - o)/2` from the two newest history
  entries, where the division is floor division.

Negative terms are stereo-only and have distinct left/right dependencies:

| term | left channel prediction source | right channel prediction source | saved for next frame |
|------|--------------------------------|----------------------------------|----------------------|
| `-1` | saved previous right (`prev_A`) | **this frame's reconstructed left** | left saved to `prev_A` |
| `-2` | **this frame's reconstructed right** | saved previous left (`prev_B`) | right saved to `prev_B` |
| `-3` | saved previous right (`prev_A`) | saved previous left (`prev_B`) | left→`prev_B`, right→`prev_A` |

Negative-term weight updates are clipped to `±1024` after every update.  Ordinary positive
terms must not use that clipping rule, and the arithmetic self-check in `decorr_reference.c`
verifies both behaviours explicitly.

## Bitstream plan and block construction

A *plan* (`dref_plan`) names, in declaration order:

* the number of channels, bit depth, block length, absolute `block_index` and sample rate;
* the terms and their deltas;
* the initial weights for every declared term (stored for the first `weight_count` terms,
  zero for the omitted tail);
* the initial history (positive/special samples, or the saved previous opposite values for
  negative terms) for the first `sample_count` terms, zero for the omitted tail;
* the residual value of every sample.

`dref_build_block` emits a legal WavPack block:

1. header (`wvpk`, version `0x410`, correct `ckSize`, total samples, block index, block
   length, flags including `MONO_FLAG` / magnitude / sample rate / `INITIAL_BLOCK` /
   `FINAL_BLOCK`, and the audio CRC);
2. `ID_DECORR_TERMS` in declaration order;
3. `ID_DECORR_WEIGHTS` in declaration order, omitting a zero tail;
4. `ID_DECORR_SAMPLES` in declaration order, omitting a zero tail;
5. `ID_ENTROPY_VARS` with all-zero medians;
6. `ID_WV_BITSTREAM` containing the entropy-coded residual plan.

The **block CRC is computed from the model PCM**, exactly as the decoder accumulates it
(`crc = crc*3 + sample` per mono frame, `crc += (crc<<3) + (L<<1) + L + R` per stereo frame).
The expected PCM itself is always produced by the natural-time model, never by the decoder.

The decoder executes the declared terms in **reverse declaration order**; the model does the
same.  The multi-level chain in `decorr_blocks.c` declares `18, 3, -3, 2, -1, 17` and therefore
executes `17, -1, 2, -3, 3, 18`.  Because the weights are stored with the cheap rounding, a
chain that executed in declaration order would begin from different recovered weights and
produce different PCM; swapping the execution order has been confirmed to fail the numeric
assertions.

### Blocks, the model, and block boundaries

The decoder reinitialises its per-block state from each block's metadata.  The model mirrors
this: on every new `block_index` (and on any backward jump such as a seek) it re-reads the
terms, weights and history from that block's metadata and starts from position zero.  Reads
that begin mid-block are advanced silently through the model so its natural-time history is
correct.

For term values `1..8` the production decoder *normalises* its ring at the end of every call so
that `samples_A[0]` is the just-decoded sample, `samples_A[1]` the previous one, and so on.
The model does not rotate anything; it compares against the newest entries of its append-only
history.  This is exactly the correspondence checked by the read-only observation hook.

## Read-only observation hook

The library reports two things when compiled with `-DWAVPACK_DECORR_OBSERVE`:

* the entropy residuals of each call, immediately after entropy decoding and before any
  decorrelation (`WAVPACK_DECORR_OBS_RESIDUALS`);
* the full decorrelation state (term, delta, weights and normalised history for every pass) at
  the end of `unpack_samples` (`WAVPACK_DECORR_OBS_PASSES`).

Both are read-only, add no state or callbacks to a normal build, and expand to `((void)0)`
when the macro is absent.  The tests use the observed residuals to prove the generated
bitstream decoded to the planned values, and the observed state to prove the reconstructed
history and weights match the natural-time model.

Every comparison reports the first deviation as
`DECORR_MISMATCH block=… pass=… channel=… sample=… field=… got=… want=…`, where `pass` is the
declared index.

## Test coverage

`decorr_reference.c` isolates each construct:

* each positive delay `1..8`, mono and stereo, with asymmetric history and a residual sequence
  containing zeros and negative half-grid rounding cases;
* `17` and `18` with a prediction source larger than 16 bits;
* `-1`, `-2`, `-3` with zero residuals and independent left/right saved values;
* explicit saturation of negative-term weights at `+1024` and `-1024`;
* a positive term whose prediction source exceeds 16 bits;
* arithmetic self-checks of `floor((w*s+512)/1024)` at both clamping ends and around negative
  half-grids, and of both update rules.

`decorr_blocks.c` covers the end-to-end behaviour:

* a three-block stereo chain and a three-block mono chain, decoded whole-block and with a
  repeating `1, 7, 17`-frame schedule; both must equal the same model sequence;
* a truncated weight/history block whose omitted tail is zero-padded;
* cross-block reinitialisation from metadata (each block stores its own history);
* a public `WavpackSeekSample64` followed by re-reads, both backward and forward;
* two decoder instances interleaved frame-by-frame over the same wire;
* a chain whose negative-term weights saturate;
* real-encoder mono, stereo and six-channel streams as a compatibility cross-check (the
  planned blocks above remain the primary evidence).

## The check script

`task_support/check_decorrelation.sh`:

1. builds a private observation-enabled copy of the library at `-O0` and at `-O2`;
2. runs both test programs at each level and prints the number of frames compared for each
   term and for the multi-level chain;
3. copies the sources into a temporary tree and applies two mutations to the portable C
   decoder:
   * term `-3` uses the current opposite channel instead of the saved previous opposite value;
   * the negative-term weight clip is removed;
4. requires each mutation to be rejected by a **numeric field assertion** (a PCM, weight,
   history, source, prediction or output mismatch).  A compile failure, a crash, or a
   CRC-only report does not count.

Both mutations are rejected by both test programs with concrete `field=` mismatches, at both
optimisation levels.

## Mapping summary

| Concept | Bitstream / decoder | Model |
|---------|--------------------|-------|
| Term order | declared forward, executed reverse | same |
| Weight metadata | cheap 8-bit rounding of `±1024` | `dref_store_weight` / `dref_restore_weight` |
| History metadata | signed 16-bit log with no exact inverse | `dref_wp_log2s` / `dref_wp_exp2s` |
| Missing tail | zero weights / zero history | same |
| Positive history order | ring normalised so `[0]` is newest | append-only, newest last |
| Extrapolation history | `[0]` newer, `[1]` older | `hist[len-1]` newer, `hist[len-2]` older |
| Negative history | `samples_A[0]`/`samples_B[0]` saved opposite | `prev_A`/`prev_B` |
| Block boundary | reinitialise from metadata | reload from metadata |
| Seek | reinitialise from destination block | reload + silent catch-up |
| Prediction | `floor((weight*source+512)/1024)` | same, computed in 64 bits |
| Update sign | `source ^ residual` | same |
