# Bilateral motion refinement (bilateral_refine)

This document describes the optional bilateral subblock motion refinement added
to the xvc codec, its bitstream version/mode identifier, the eligibility and
algorithm rules, the public API and the reproduction command.

## New version and mode identifier

The feature is opt-in through the public encoder parameter
`xvc_encoder_parameters.bilateral_refine` (appended to the parameter struct,
default `0`; only `0` and `1` are accepted by `parameters_check`).

* `bilateral_refine = 0` (default): the encoder writes the unchanged
  **major version 2 / minor version 0** segment header and runs the original
  prediction path. Output bytes are identical to the previous baseline
  (verified by `task_support/run.sh target`, which byte-compares the off-mode
  stream against `task_support/legacy.nals`).
* `bilateral_refine = 1`: the encoder writes **major version 3 / minor
  version 0** (`constants::kXvcMajorVersion = 3`) and one additional segment
  header mode bit `SegmentHeader.bilateral_refine` immediately after the
  existing `low_delay / leading_pictures / source_padding` bits (only present
  for major version `>= 3`). The existing 8-byte segment prefix layout is
  retained: NAL header byte, 24-bit big-endian codec identifier
  (`0x787663` = 7894627), then 16-bit big-endian major and minor version
  (`00 03 00 00`).

A decoder built before this change has `kXvcMajorVersion = 2` and rejects a
major-3 segment header with `kDecoderVersionTooLow`
(`XVC_DEC_BITSTREAM_VERSION_HIGHER_THAN_DECODER`). The current decoder accepts
major 3 with the mode bit and still decodes the original 1.0 and 2.0 streams
(the supported old-version table now contains `{1,0}` and `{2,0}`).

The refinement offsets are **not signaled**: they are derived deterministically
from the ordinary base motion vectors, the reconstructed reference pictures and
the same production interpolation, so encoder and decoder reach identical
per-subblock choices.

## Eligibility

The refinement only replaces the prediction of ordinary translational
bi-prediction CUs. A CU is eligible exactly when all of the following hold
(`xvc::BilateralRefineEligible` in
`src/xvc_common_lib/bilateral_refine.cc`):

1. `InterDir::kBi` (ordinary L0+L1 bi-prediction; regular inter, merge and
   skip CUs share the same rule).
2. Neither affine nor local illumination compensation (`use_affine`,
   `use_lic`) is active.
3. Luma width and height are both at least 8.
4. The current POC lies strictly between the POCs of the two referenced
   pictures and is equidistant from them:
   `low < poc_current < high` and `poc_current - low == high - poc_current`.
   The reference identity is taken from the real reference picture lists via
   the CU reference indices (`GetRefPoc(list, idx)`), never from list index
   positions. Two references with the same POC do not qualify.

All other CUs keep the original prediction exactly.

## Algorithm

For every eligible CU, an 8x8 luma subblock grid is laid out from the CU
top-left corner; edge subblocks use their actual size (1..8). For each
subblock:

1. Nine symmetric displacements `(dx, dy)` with `dx, dy in {-1, 0, 1}` whole
   luma pixels are evaluated. Candidate index is `(dy + 1) * 3 + dx + 1`.
   The L0 base MV is shifted by `(+dx, +dy)` and the L1 base MV by
   `(-dx, -dy)` in 1/16 luma-pel units (`MotionVector::kScale = 16`), so the
   original fractional part is preserved.
2. Each candidate goes through the unchanged production path: motion vector
   clipping (`InterPrediction::ClipMv`), reference border extension (padded
   `YuvPicture` borders) and the production luma/chroma interpolation
   filters. The two uni predictions are rounded and clipped to the sample
   range exactly as ordinary uni-prediction (`MotionCompUniPred` into a
   `SampleBuffer`).
3. The displacement is selected by the minimum SAD between the two rounded
   luma candidate blocks of the same candidate. The original picture is never
   read. Ties prefer zero displacement first; remaining ties are ordered by
   smaller `dy`, then smaller `dx` (`xvc::SelectBilateralOffset` in
   `src/xvc_common_lib/bilateral_refine.cc`, used by both production libraries
   via `XVC_COMMON_LIB_SOURCES`).
4. The final CU prediction is rebuilt with the selected per-subblock
   displacements through the original **internal-precision** bi pipeline
   (`FilterLumaBipred`/`FilterChromaBipred` into `int16_t` buffers and
   `InterPrediction::AddAvgBiBlock`, the same rounding/clip as `AddAvgBi`).
   The rounded SAD candidate buffers are never averaged directly.
5. U and V reuse the luma-selected `(dx, dy)`; the existing chroma sampling
   rules convert the whole-luma-pixel shift through the component size shifts
   in `GetSubblockFullpelRef` (e.g. 4:2:0 maps one luma pixel to the
   half-resolution chroma grid). Chroma is not searched separately.

The base CU motion vectors are never modified: all shifts are applied to local
copies, so motion candidates, temporal motion prediction, deblocking and the
written syntax still use the original base vectors. Refinement results only
change pixel prediction, which then enters the encoder final RDO cost, residual
generation and reconstruction, and the decoder reconstruction. Reconstructed
pictures are filtered and enter the reference chain unchanged; delayed output
and flush behavior are unaffected.

## Statistics

`src/xvc_common_lib/bilateral_refine.h` declares the read-only counters

```cpp
struct xvc_bilateral_stats {
  uint64_t eligible_blocks;    // eligible committed CUs
  uint64_t refined_blocks;     // their 8x8 (edge-sized) subblocks
  uint64_t nonzero_offsets;    // subblocks with nonzero selected displacement
  uint64_t residual_blocks;    // refined CUs with nonzero coded residual
  uint64_t base_mv_changes;    // refinement-induced base MV overwrites (always 0)
};
int xvc_encoder_get_bilateral_stats(const xvc_encoder *, xvc_bilateral_stats *);
int xvc_decoder_get_bilateral_stats(const xvc_decoder *, xvc_bilateral_stats *);
```

Both return 0 on success and nonzero for invalid pointers; querying does not
mutate state. The production CTU observation walks
(`CuEncoder::ObserveBilateralTree`, `CuDecoder::ObserveBilateralTree`) count
only committed final blocks (never rejected RDO trials) and keep encoder and
decoder records aligned for the same coded stream. The shared prediction path
also records luma search observations through
`xvc_bilateral_record_luma`. Off-mode counts stay zero.

## New files

* `src/xvc_common_lib/bilateral_refine.h` / `.cc` — contract selector
  `xvc::SelectBilateralOffset`, eligibility predicate and stats/observation
  entry points; added to `XVC_COMMON_LIB_SOURCES`.
* `src/xvc_common_lib/bilateral_refine_internal.h` — internal constants and
  `BilateralRefineEligible`.
* `examples/bilateral_refine_demo.cc` — defines
  `int bilateral_refine_example(void)` (no `main`), calls the same public
  selector on a deterministic sample and is linked/called by
  `task_support/fixed_consumer.cc`.
* `task_support/refine_cases.cc` — registered `matching`, `chroma`,
  `rdo_chain`, `compat` groups consumed by `task_support/driver.c`.
* `docs/bilateral_refine.md` — this document.

## Reproduction

From the repository root:

```bash
bash task_support/run.sh target
```

This rebuilds the production libraries from current source with
`-DBUILD_TESTS=OFF -DBUILD_APPS=OFF -DENABLE_ASSEMBLY=OFF`, builds and runs
the fixed API consumer plus the example, runs the enabled nine-frame
`sub_gop_length=4` public-API codec consumer (version/product checks, encoder
reconstruction vs decoded I420, complete flush), decodes the bundled 2.0
fixture, byte-compares the off-mode output with `task_support/legacy.nals` /
`legacy.yuv`, and runs the four `refine_cases` groups. Artifacts are written
under `.task-build/` (`enabled.nals`, `enabled.recon.yuv`,
`enabled.decoded.yuv`, logs).

The baseline (feature untouched) build/run is:

```bash
bash task_support/run.sh baseline
```
