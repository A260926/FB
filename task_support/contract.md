# Bilateral refinement public contract

Keep task_support fixed. Implement the requested production feature, the four registered groups, and examples/bilateral_refine_demo.cc. No target implementation is supplied in the seed.

Add src/xvc_common_lib/bilateral_refine.h and bilateral_refine.cc and include the latter in XVC_COMMON_LIB_SOURCES so both production libraries use the same selector. The header includes <cstddef>, <cstdint>, xvc_enc_lib/xvcenc.h and xvc_dec_lib/xvcdec.h and declares:

```cpp
namespace xvc {
struct BilateralOffset { int dx; int dy; uint64_t sad; };
BilateralOffset SelectBilateralOffset(const uint16_t *const l0[9],
    const uint16_t *const l1[9], ptrdiff_t stride, int width, int height);
}
struct xvc_bilateral_stats {
  uint64_t eligible_blocks, refined_blocks, nonzero_offsets, residual_blocks;
  uint64_t base_mv_changes;
};
extern "C" int xvc_encoder_get_bilateral_stats(const xvc_encoder *, xvc_bilateral_stats *);
extern "C" int xvc_decoder_get_bilateral_stats(const xvc_decoder *, xvc_bilateral_stats *);
```

Selector inputs are nine pairs of already unidirectionally rounded/clipped luma candidate blocks; stride is in uint16_t samples, width/height are 1..8. Candidate index is (dy+1)*3+dx+1. Return the selected displacement and full uint64_t SAD under the prompt's tie order. Real MotionCompensation must call this selector after producing candidates with production clipping/interpolation; final prediction still uses internal precision. This interface does not change the required production algorithm or replace whole-codec integration.

Append int bilateral_refine to xvc_encoder_parameters with default 0, only 0/1 valid. Both statistics functions return 0 on success, nonzero for invalid pointers; the record is per encoder/decoder instance and starts at zero. Counters describe committed final blocks, never rejected RDO trials: eligible_blocks counts eligible CUs, refined_blocks their refined subblocks, nonzero_offsets subblocks with nonzero displacement, residual_blocks refined CUs with nonzero coded residual, base_mv_changes any refinement-induced overwrite of a CU's base MV (must stay zero). Decode statistics refer to actual parsed/reconstructed blocks. Off-mode counts are zero. Querying does not mutate state. Implement API adapters in the normal encoder/decoder translation units as needed.

The new major version must be greater than 2; retain the existing 8-byte segment prefix (NAL header + 24-bit identifier + 16-bit big-endian major/minor) so the fixed consumer can inspect version gates independently. Old 2.0 bytes and decoding remain supported.

examples/bilateral_refine_demo.cc defines int bilateral_refine_example(void), has no main, calls the same public selector on a small deterministic sample and returns 0 only after checking the result. It is linked and called by fixed_consumer.cc; no printing or early exit can replace returning. The registered refine_cases.cc must still cover the full prompt, including precision/chroma/RDO/compatibility cases.

run.sh target compiles current production from scratch, links and executes fixed_consumer + the new example, runs a fixed nine-frame enabled public-API codec consumer, checks committed use/nonzero offsets/residuals/base-MV counters, new stream version, encoder/decoder equality and complete flush, saves enabled.nals/recon.yuv/decoded.yuv, decodes the original 2.0 fixture, checks off-mode bytes against that fixture, then runs all four additional groups. Artifacts live in .task-build. NAL files use uint32 little-endian lengths followed by raw NAL bytes; I420 files are display ordered.
