# Bilateral Motion Refinement

This document describes the bilateral symmetric motion-refinement feature
added on top of the conventional xvc bi-prediction.

## 1. Public configuration and statistics

A new encoder parameter `bilateral_refine` is exposed through
`xvc_encoder_parameters` (see `xvc_enc_lib/xvcenc.h`):

| Value | Meaning |
| ----- | ------- |
| 0 (default) | Feature disabled, output is the legacy 2.0 bitstream |
| 1 | Feature enabled, a version-3 segment with the bilateral mode flag is emitted |

`parameters_check` rejects any value other than 0 or 1 with
`XVC_ENC_INVALID_PARAMETER`.

Per-instance, read-only statistics are available through two C entry points
declared in `xvc_common_lib/bilateral_refine.h`:

```c
int xvc_encoder_get_bilateral_stats(const xvc_encoder *, xvc_bilateral_stats *);
int xvc_decoder_get_bilateral_stats(const xvc_decoder *, xvc_bilateral_stats *);
```

Both return 0 on success and a non-zero value when either pointer is null.
The record contains:

* `eligible_blocks` - committed final CUs that satisfy the eligibility rules
* `refined_blocks` - number of luma (edge-clipped) subblocks refined for them
* `nonzero_offsets` - committed eligible CUs containing a non-zero displacement
* `residual_blocks` - committed eligible CUs that carry a coded residual
* `base_mv_changes` - always zero, refinement never writes back subblock MVs

Querying statistics never mutates codec state. When the feature is disabled
all counters read zero.

## 2. Segment version and mode identifier

The segment header major version is bumped from 2 to 3 and a new one-bit
`bilateral_refine` field is appended after the existing version-1 fields
(`src/xvc_enc_lib/segment_header_writer.cc`,
`src/xvc_dec_lib/segment_header_reader.cc`).

* Enabled streams carry `major_version = 3`, `minor_version = 0` and the
  bilateral flag set to one.
* Disabled streams keep the exact legacy `major_version = 2`, `minor_version = 0`
  layout and do not write the extra bit, so their bytes are identical to the
  original encoder output.
* A decoder whose supported major version is below 3 still rejects a version-3
  stream with `XVC_DEC_BITSTREAM_VERSION_HIGHER_THAN_DECODER`, while version 1
  and 2 streams remain fully decodable
  (`constants::kSupportedOldBitstreamVersions`).

The first eight bytes of every segment NAL keep the original layout
(NAL header, 24-bit codec identifier, 16-bit major/minor versions).

## 3. Eligibility rules

A CU uses bilateral refinement only when all of the following hold
(`InterPrediction::IsBilateralEligible`):

1. it is an inter, conventional bi-prediction CU (`InterDir::kBi`);
2. it is neither affine nor LIC based;
3. its luma width and height are at least the codec minimum CU size;
4. the two reference pictures are distinct identities whose POCs are on
   opposite sides of the current picture POC;
5. the distances to the two reference POCs are equal.

The POC comparison uses the actual reference picture identities, never the
reference list indices. Uni-predicted, affine, LIC, unequal-distance and
same-reference CUs fall back to the original prediction unchanged.

## 4. Subblock search

Each eligible CU is partitioned from its luma top-left corner into nominal
8x8 luma subblocks; subblocks touching the right or bottom CU edge are clipped
to the remaining size. For every subblock nine candidate displacements are
evaluated, indexed as `(dy + 1) * 3 + (dx + 1)` for `dx, dy in {-1, 0, 1}`:

* the L0 candidate MV is the base MV plus the displacement in full luma pixels;
* the L1 candidate MV is the base MV minus the same displacement;
* the fractional part of the base MV is preserved.

Each displaced MV goes through the production motion clipping, reference
border extension and interpolation. The two uni predictions are rounded and
clipped to the sample range using the ordinary uni-prediction rules, then a
sum of absolute differences is computed on those rounded luma blocks. The
current picture is never read as a search target.

The displacement is selected by
`xvc::SelectBilateralOffset` (`xvc_common_lib/bilateral_refine.cc`):

1. the zero displacement is preferred;
2. otherwise candidates are ordered by increasing `dy`, then increasing `dx`;
3. the first candidate reaching the minimum SAD wins.

The final bi prediction still uses the internal 14-bit precision path: two
internal-precision uni predictions are combined with the production
`AddAvgBi` averaging. The rounded SAD buffers are never reused for the final
average, so no rounded-average intermediate is introduced.

Chroma components reuse the luma-selected displacement of the corresponding
subblock, converting the 8x8 luma cell to the chroma sampling grid (4x4 for
4:2:0, 8x8 for 4:4:4).

## 5. Encoder/decoder integration and RDO

* The base CU motion vectors used for merge candidate derivation, temporal
  MV prediction and deblocking are never modified. Refinement only changes
  prediction samples.
* CU mode and motion-vector search run on the conventional prediction
  (`BilateralContext::SetSearchPhase`), so enabling the feature does not change
  which CU modes and MVs are selected.
* After the mode decisions for a CTU are committed, every eligible leaf CU is
  reconstructed with the refined prediction and its already coded residual
  (`CuEncoder::FinalizeBilateralForCtu` /
  `TransformEncoder::ReconstructFromPrediction`), which is the same inverse
  path the decoder executes. Residual generation and reconstruction therefore
  correspond to the refined prediction and encoder/decoder output matches.
* The decoder derives the identical deterministic selection from the reference
  pictures and parsed base MVs; no subblock MVs are signaled.
* Statistics are published only for committed final blocks, never for rejected
  RDO candidates, and the encoder and decoder counters agree for a stream.

## 6. Reproduction

All commands run from the repository root and use the task harness:

```bash
# Full build plus fixed consumers, nine-frame deterministic codec test,
# legacy 2.0 decode, off-mode byte comparison and the four refine test groups.
bash task_support/run.sh target
```

The selector is also demonstrated standalone by
`examples/bilateral_refine_demo.cc`, which is linked and invoked by the fixed
API consumer. The regression cases live in
`task_support/refine_cases.cc` and are registered in the four required groups
`matching`, `chroma`, `rdo_chain` and `compat`.
