# IBC public contract

Keep task_support fixed. Add production common/ibc.h and common/ibc.c, include ibc.c in COMMON_SOURCES for both production executables, and add examples/ibc_demo.c. No IBC implementation or new example is supplied in the seed.

The new header includes <stdint.h> and <stddef.h> and declares:

```c
typedef struct thor_ibc_plane {
  const uint8_t *samples;
  const uint8_t *available;
  ptrdiff_t stride;
  ptrdiff_t available_stride;
  int width, height;
} thor_ibc_plane;
int thor_ibc_predict8(const thor_ibc_plane planes[3],
    int x, int y, int width, int height, int dx, int dy,
    uint8_t *dst[3], const ptrdiff_t dst_stride[3]);
```

This is the shared production I420 prediction entry used by real encoder and decoder copy blocks, with the actual current-frame prefilter samples and current-branch committed-sample maps. Each plane has its own byte-per-sample map (nonzero means committed). x/y/width/height/dx/dy are in full-resolution luma pixels and even. Planes have exact valid dimensions with no padding included. dst points to separate tightly or padded prediction blocks, not a full-frame origin; strides are in bytes. Return 0 only for a fully legal, nonoverlapping, wholly committed source rectangle in all three planes; otherwise return nonzero without changing any destination byte. Source origin is (x+dx,y+dy); chroma coordinates and sizes are halved. This API validates and predicts; residual reconstruction, RDO branch state, search and syntax remain the separate production requirements in the prompt. A test-only clone is not acceptable.

examples/ibc_demo.c exports int thor_ibc_example(void), no main, calls thor_ibc_predict8 on a deterministic legal sample, checks the result and returns 0. It is linked and invoked by fixed_consumer.c. Do not exit or print a completion marker instead of returning. task_support/ibc_cases.c still registers all four full test groups from the prompt.

For the read-only mode-count artifacts add -ibc_stats <path> to Thorenc, and accept Thordec <stream> <output> -ibc_stats <path>. After successful complete output, write exactly:

```
THOR_IBC_STATS_V1 width height frames copy_blocks nonzero_residual_blocks zero_residual_blocks max_abs_dx max_abs_dy
```

Replace the eight field names after the tag with unsigned decimal numbers. Counts are final selected/decoded copy blocks, not RDO candidates or API unit calls; residual categories partition copy_blocks. Maximum displacements count real committed copy blocks. Encoder/decoder reports must match. Ordinary production mode decisions stay enabled. Optional stats collection must not change coding behavior.

Use eight literal ASCII bytes THORIBC1 as the new sequence prefix, before the new format's remaining syntax. Old streams remain unprefixed and must still decode. The fixed consumer checks this prefix independently and compares -ibc 0 stream/reconstruction with frozen original legacy.bit/legacy.yuv. No other syntax layout is prescribed here.

run.sh target rebuilds fresh production, links the shared API and new example, runs fixed legal/invalid/mixed-plane sample cases, generates five 256x128 repeated-texture frames in C, calls actual Thorenc -ibc 1 with deblocking and CLPF and actual Thordec, and requires exact-size identical reconstruction, new-format prefix and matching positive copy/nonzero/zero residual counters with displacement reaching 64. It saves enabled.bit, enabled.recon.yuv, enabled.decoded.yuv and two stats files under .task-build. It also checks unsupported configurations fail before opening output, rejects a truncated new stream, checks the frozen old stream, and runs the four registered groups. The helper and stats interfaces do not replace integration, rollback, filter timing or illegal-copy syntax tests required by the prompt.
