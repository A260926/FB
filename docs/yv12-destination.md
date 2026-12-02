# YV12 as a compositing destination

This document describes the supported `PIXMAN_yv12` destination path added
for `pixman_image_composite32()` (implementation:
[`pixman/pixman-yv12-dest.c`](../pixman/pixman-yv12-dest.c), wired into the
dispatch in [`pixman/pixman.c`](../pixman/pixman.c)).

## Format support scope

`pixman_format_supported_destination(PIXMAN_yv12)` now returns `TRUE`.
The YV12 destination is not handled by the generic scanline store path
(YV12 has no `store_scanline_32` accessor) because its 4:2:0 chroma
samples are shared by aligned `2×2` pixel blocks and therefore need
block-aware write-back.  Instead, a dedicated two-row strip path is used
when all of the following hold:

* Operator is `PIXMAN_OP_SRC` or `PIXMAN_OP_OVER` (the same operator
  optimization and flag promotion as the ordinary dispatch is applied
  first, so an `OVER` that the regular chain would reduce to `SRC` is
  handled with the reduced operator).
* Source is one of:
  * a solid fill (`pixman_image_create_solid_fill`);
  * a plain `PIXMAN_a8r8g8b8` bits image;
  * a plain `PIXMAN_yv12` bits image.
* Mask is `NULL` or a plain `PIXMAN_a8` bits image (unified alpha, no
  component alpha, no alpha map, no custom accessor).
* Source and mask use the existing nearest/bilinear filtering and the
  existing transform / repeat / source-clip machinery; their sampling is
  performed by the normal internal iterators and the narrow 32-bit
  premultiplied `combine_32[]` combiners (`combine_src_u`,
  `combine_over_u` and the unified-alpha mask branches).
* The destination is a plain YV12 bits image: no alpha map, no custom
  read/write accessor, no dithering and no transform.
* Destination width and height are positive and even.
* The public byte row stride (the `rowstride_bytes` argument of
  `pixman_image_create_bits`) is positive, a multiple of 8 and at least
  the width.  With Pixman's internal word stride this means the Y row
  stride is `stride` bytes and each chroma row stride is `stride / 2`
  bytes, matching the existing `YV12_SETUP()` / `YV12_Y()` /
  `YV12_U()` / `YV12_V()` layout: Y plane first, then V plane, then U
  plane.  The caller must provide a buffer large enough for
  `stride * height * 3 / 2` bytes plus any padding.
* Source/mask storage does not alias the destination storage.
* The effective region is the ordinary composite region: the requested
  rectangle clipped to the destination bounds and to the destination
  `pixman_region32_t` clip set with `pixman_image_set_clip_region32()`
  (and the 16-bit `pixman_image_set_clip_region()` API).

Calls outside this scope fall back to the unchanged generic dispatch
chain; behavior for all other formats is untouched.

## Block and chroma write-back rules

Destination coordinates are grouped into aligned `2×2` chroma blocks;
block `(bx, by)` covers pixels `(2*bx, 2*by)`, `(2*bx+1, 2*by)`,
`(2*bx, 2*by+1)`, `(2*bx+1, 2*by+1)` and one U/V sample at chroma
position `(bx, by)`.

For each composite call the path processes horizontal two-row strips
aligned to these blocks and, per strip:

1. **Reconstruct the old block RGB once.**  Both strip rows are fetched
   from the YV12 planes that existed at call start with the exact
   integer conversion and clamping of `fetch_scanline_yv12()`
   (`Y = Y' - 16`, `U = U' - 128`, `V = V' - 128` with the
   `0x012b27 / 0x019a2e / 0x00d0f2 / 0x00647e / 0x0206a2` fixed-point
   coefficients and the `[0, 0xffffff]` channel clamp).  The reconstructed
   pixels are opaque `0xffRRGGBB`.
2. **Composite covered pixels only.**  Every region rectangle fragment
   intersecting the strip is run through the real source/mask iterators
   and the premultiplied SRC/OVER combiner against the strip's working
   RGB buffer (initialized from the reconstruction).  Pixels in the
   requested region ∩ effective clip are marked covered; all other
   pixels keep their reconstructed RGB.  For `SRC`, the combiner result
   is used directly as premultiplied RGB — transparent source content
   therefore contributes black without any unpremultiply step.
3. **Commit the whole block after all fragments.**  A block can be
   intersected by several region rectangles (for example a clip splits
   its top and bottom rows into separate segments, or leaves a gap), but
   its U/V sample is written only once, after every fragment of the call
   touching that block has been composited.  Chroma is never written
   between rectangles or scanlines, so a later fragment can never decode
   chroma produced by an earlier fragment of the same call.  Because the
   traversal is driven by the per-pixel region coverage and commits per
   aligned block, the rectangle decomposition of the region cannot change
   the result.
4. **Encode Y per covered pixel.**  For each covered pixel with final
   RGB `(R, G, B)`:

   ```
   Y = 16 + (66*R + 129*G + 25*B) / 256
   Yq = clamp(floor(Y_exact + 0.5), 16, 235)
   ```

   and only the covered pixel's Y byte is written.  Uncovered pixels' Y
   bytes are left exactly as they were.
5. **Reduce and quantize chroma once per block.**  For the four final
   RGB values of the block (covered composite results plus reconstructed
   values for uncovered pixels), compute the four unquantized values

   ```
   U_i = 128 + (-38*R_i - 74*G_i + 112*B_i) / 256
   V_i = 128 + (112*R_i - 94*G_i -  18*B_i) / 256
   ```

   average the four unquantized values and quantize the average once:

   ```
   Uq = clamp(floor(avg(U_i) + 0.5), 16, 240)
   Vq = clamp(floor(avg(V_i) + 0.5), 16, 240)
   ```

   In integer form, with `SU = Σ(-38R - 74G + 112B)` and
   `SV = Σ(112R - 94G - 18B)` over the four pixels:

   ```
   Uq = clamp(128 + floor((SU + 512) / 1024), 16, 240)
   Vq = clamp(128 + floor((SV + 512) / 1024), 16, 240)
   ```

   The new shared U/V bytes are written for every block with at least
   one covered pixel; a partially covered block therefore shares the new
   chroma across all four pixels while its uncovered Y bytes are not
   re-encoded.
6. **Preserve untouched data.**  A block with no covered pixel keeps
   all three plane bytes (Y row samples and its U/V sample) unchanged.
   Bytes outside the valid sample area — Y and chroma padding produced
   by a stride larger than the width/half-width, and any caller-owned
   tail buffer — are never written.

Two successive `pixman_image_composite32()` calls are independent: each
call reconstructs from the plane bytes committed by the previous call
(including its quantized chroma), composites, and commits again.

## Memory and integration

The strip path keeps only `O(width)` live data: two rows of `uint32_t`
final RGB, two coverage records per pixel, and one scanline scratch
buffer per iterator.  It does not expand a full-frame RGB image and does
not call the public composite API recursively to build a converter.  It
sits between `pixman_image_composite32()`'s region/flag setup and the
library's internal iterator/combiner machinery; the test
`test/yv12_target.c` (groups `blocks`, `clips`, `sampling`,
`sequence`, driven by `task_support/harness.c` via
`bash task_support/run.sh target`) checks the rules against an
independent per-pixel reference model, including split clips, odd
origins and edges, padded strides, transformed repeated sources with an
a8 mask, and two consecutive overlays.

The chroma bytes produced by this path may differ by at most one
quantization step from an independently rounded reference; uncovered Y
bytes, completely untouched blocks and all padding bytes are required to
be byte-identical.
