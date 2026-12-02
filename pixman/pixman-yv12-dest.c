/*
 * Copyright © 2026 Pixman task contributors
 *
 * Permission to use, copy, modify, distribute, and sell this software and its
 * documentation for any purpose is hereby granted without fee, provided that
 * the above copyright notice appear in all copies and that both that
 * copyright notice and this permission notice appear in supporting
 * documentation, and that the name of the copyright holders not be used in
 * advertising or publicity pertaining to distribution of the software without
 * specific, written prior permission.  The copyright holders make no
 * representations about the suitability of this software for any purpose.  It
 * is provided "as is" without express or implied warranty.
 *
 * THE COPYRIGHT HOLDERS DISCLAIM ALL WARRANTIES WITH REGARD TO THIS
 * SOFTWARE, INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND
 * FITNESS, IN NO EVENT SHALL THE COPYRIGHT HOLDERS BE LIABLE FOR ANY
 * SPECIAL, INDIRECT OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER
 * RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF
 * CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN
 * CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#ifdef HAVE_CONFIG_H
#include <config.h>
#endif

#include <stdlib.h>
#include <string.h>

#include "pixman-private.h"

/*
 * Block-aware YV12 destination compositing
 * ========================================
 *
 * PIXMAN_yv12 stores a Y plane followed by the V and U 4:2:0 chroma
 * planes (the order is Y, V, U, see YV12_SETUP()/YV12_Y()/YV12_U()/
 * YV12_V() in pixman-access.c).  Every destination 2x2 pixel block
 * shares one U and one V sample, so a normal scanline-at-a-time store
 * cannot express the required write-back rules:
 *
 *   - at the start of a composite call the four opaque RGB pixels of
 *     every 2x2 block are reconstructed from the OLD YUV bytes using
 *     the exact integer conversion and clamping of
 *     fetch_scanline_yv12();
 *   - the ordinary internal source/mask iterators and the 32-bit
 *     premultiplied SRC/OVER combiners produce the final pixels for
 *     the pixels covered by the computed region (requested rectangle
 *     intersected with the destination region32 clip and the image
 *     bounds); uncovered pixels keep their reconstructed RGB;
 *   - Y is re-encoded and written only for covered pixels;
 *   - U and V are the average of the four unquantized block values
 *     and are quantized once per block, then shared by the whole
 *     block;
 *   - a block that no fragment touches keeps all three planes and all
 *     padding bytes untouched;
 *   - chroma for a block is committed only after every region
 *     rectangle fragment intersecting that block has been composited,
 *     so clipping a block into top/bottom or several disjoint pieces
 *     cannot make a later fragment decode chroma written by an
 *     earlier one, and the rectangle decomposition of the region
 *     cannot change the result.
 *
 * The traversal is organized in horizontal two-row strips aligned to
 * the chroma blocks.  Only O(width) 32-bit pixels and coverage bytes
 * are live: the two strip rows, the source/mask scanline scratch
 * buffers and one coverage record per pixel.  No full-frame RGB copy
 * is made and the public composite API is not re-entered.
 *
 * The supported scope is intentionally narrow (see
 * _pixman_yv12_dest_composite32()): PIXMAN_OP_SRC and PIXMAN_OP_OVER,
 * a solid / PIXMAN_a8r8g8b8 / PIXMAN_yv12 source, a NULL or
 * PIXMAN_a8 mask, nearest/bilinear filtering and the usual
 * transform/repeat/source-clip semantics delivered by the shared
 * iterators.  The destination must be a plain YV12 bits image with
 * positive even dimensions, a positive byte stride that is a multiple
 * of 8 and at least the width, and no alpha map, custom accessors,
 * dither or transform; source/mask storage must not alias the
 * destination.  Anything outside this scope is left to the ordinary
 * dispatch chain by returning FALSE.
 */

/*
 * Plane addressing.  This is the byte-exact equivalent of the
 * YV12_SETUP / YV12_Y / YV12_U / YV12_V macros in pixman-access.c
 * for the positive-stride case used by this path.  Note that
 * bits_image_t.rowstride is measured in uint32_t words, while the
 * public pixman_image_create_bits() rowstride argument is in bytes.
 */
static uint8_t *
yv12_y_row (const bits_image_t *bi, int line)
{
    return (uint8_t *) bi->bits + (size_t) bi->rowstride * 4 * line;
}

static uint8_t *
yv12_v_row (const bits_image_t *bi, int line)
{
    int stride = bi->rowstride;
    int offset0 = stride * bi->height;

    return (uint8_t *) bi->bits +
           ((size_t) (offset0 + (stride >> 1) * (line >> 1)) << 2);
}

static uint8_t *
yv12_u_row (const bits_image_t *bi, int line)
{
    int stride = bi->rowstride;
    int offset0 = stride * bi->height;
    int offset1 = offset0 + (offset0 >> 2);

    return (uint8_t *) bi->bits +
           ((size_t) (offset1 + (stride >> 1) * (line >> 1)) << 2);
}

static int
yv12_clamp (int value, int low, int high)
{
    if (value < low)
        return low;
    if (value > high)
        return high;
    return value;
}

/* floor(a / b) for b > 0, where the C division truncates towards zero */
static int
yv12_floor_div (int a, int b)
{
    if (a >= 0)
        return a / b;
    return -((-a + b - 1) / b);
}

/*
 * Encode one final (premultiplied) RGB pixel to the limited-range Y
 * sample.  The specification asks for floor(value + 0.5) rounding of
 * the exact rational formula
 *
 *     Y = 16 + (66 R + 129 G + 25 B) / 256
 *
 * which is 16 + floor((N + 128) / 256) for the non-negative numerator
 * N = 66R + 129G + 25B.
 */
static int
yv12_encode_y (uint32_t pixel)
{
    int r = (int) ((pixel >> 16) & 0xff);
    int g = (int) ((pixel >>  8) & 0xff);
    int b = (int) ( pixel        & 0xff);
    int n = 66 * r + 129 * g + 25 * b;
    int y = 16 + (n + 128) / 256;

    return yv12_clamp (y, 16, 235);
}

/*
 * Quantize the average of four unquantized chroma values.  For U:
 *
 *     U_i = 128 + n_i / 256,  n_i = -38 R_i - 74 G_i + 112 B_i
 *
 * so the block average is 128 + S / 1024 with S = sum(n_i), and
 * floor(avg + 0.5) = 128 + floor((S + 512) / 1024).  V is analogous
 * with n_i = 112 R_i - 94 G_i - 18 B_i.
 */
static int
yv12_encode_chroma_average (int sum_numerators)
{
    int q = 128 + yv12_floor_div (sum_numerators + 512, 1024);

    return yv12_clamp (q, 16, 240);
}

/*
 * Return TRUE when the call fits the supported YV12 destination
 * scope.  Everything here is a property of the images and the
 * requested operator; the region and offsets are handled by the
 * caller's strip traversal.
 */
static pixman_bool_t
yv12_dest_supported (pixman_op_t              requested_op,
                     const pixman_composite_info_t *info)
{
    pixman_image_t *src = info->src_image;
    pixman_image_t *mask = info->mask_image;
    pixman_image_t *dest = info->dest_image;
    bits_image_t *dbi;
    int byte_stride;

    if (requested_op != PIXMAN_OP_SRC && requested_op != PIXMAN_OP_OVER)
        return FALSE;

    if (!dest || dest->type != BITS)
        return FALSE;

    dbi = &dest->bits;

    if (dbi->format != PIXMAN_yv12)
        return FALSE;

    /* The destination must be a plain CPU YV12 surface. */
    if (dbi->read_func || dbi->write_func)
        return FALSE;
    if (dest->common.alpha_map || dest->common.transform)
        return FALSE;
    if (dbi->dither != PIXMAN_DITHER_NONE)
        return FALSE;

    /* The block model requires positive even dimensions. */
    if (dbi->width <= 0 || dbi->height <= 0 ||
        (dbi->width & 1) || (dbi->height & 1))
        return FALSE;

    /*
     * The public stride is in bytes and must be a positive multiple
     * of 8 and at least the width, so the Y row and the half-stride
     * chroma rows have room for every sample (including padding).
     */
    byte_stride = dbi->rowstride * (int) sizeof (uint32_t);
    if (byte_stride <= 0 || byte_stride < dbi->width || (byte_stride & 7))
        return FALSE;

    /* Source: solid fill or a plain a8r8g8b8 / YV12 bits image. */
    if (src->type == SOLID)
    {
        /* Solid fills have no per-pixel storage and the solid
         * iterator replicates the color for every scanline. */
    }
    else if (src->type == BITS)
    {
        bits_image_t *sbi = &src->bits;

        if (sbi->format != PIXMAN_a8r8g8b8 && sbi->format != PIXMAN_yv12)
            return FALSE;
        if (sbi->read_func || sbi->write_func)
            return FALSE;
        if (src->common.alpha_map)
            return FALSE;
        if (src->common.filter != PIXMAN_FILTER_NEAREST &&
            src->common.filter != PIXMAN_FILTER_BILINEAR)
            return FALSE;
        /* Source and destination must not share storage. */
        if (sbi->bits == dbi->bits)
            return FALSE;
    }
    else
    {
        return FALSE;
    }

    /* Mask: NULL or a plain a8 bits image. */
    if (mask != NULL)
    {
        if (mask->type != BITS || mask->bits.format != PIXMAN_a8)
            return FALSE;
        if (mask->common.alpha_map || mask->common.component_alpha)
            return FALSE;
        if (mask->bits.read_func || mask->bits.write_func)
            return FALSE;
        if (mask->common.filter != PIXMAN_FILTER_NEAREST &&
            mask->common.filter != PIXMAN_FILTER_BILINEAR)
            return FALSE;
        if (mask->bits.bits == dbi->bits)
            return FALSE;
    }

    return TRUE;
}

/*
 * Composite one intersection of a region rectangle with one two-row
 * strip through the real source/mask iterators and the narrow 32-bit
 * combiner.  The destination scanline is the corresponding slice of
 * the strip's O(width) final-RGB buffer; the combiner reads the old
 * reconstructed values on the first (and only) visit to each pixel and
 * writes the premultiplied result back in place.
 */
static void
yv12_process_segment (pixman_implementation_t *top,
                      pixman_combine_32_func_t  compose,
                      pixman_composite_info_t  *info,
                      int                       y0,
                      const pixman_box32_t     *box,
                      int                       ry0,
                      int                       ry1,
                      int32_t                   src_x,
                      int32_t                   src_y,
                      int32_t                   mask_x,
                      int32_t                   mask_y,
                      int32_t                   dest_x,
                      int32_t                   dest_y,
                      uint32_t                 *final_rows[2],
                      uint8_t                  *covered_rows[2],
                      uint32_t                 *src_scratch,
                      uint32_t                 *mask_scratch)
{
    pixman_image_t *src_image = info->src_image;
    pixman_image_t *mask_image = info->mask_image;
    pixman_iter_t src_iter;
    pixman_iter_t mask_iter;
    iter_flags_t src_iter_flags;
    int seg_x = box->x1;
    int seg_w = box->x2 - box->x1;
    int seg_h = ry1 - ry0;
    int j;

    /* Same flag selection as general_composite_rect() for the narrow
     * (32-bit) path; only SRC/OVER can reach here. */
    src_iter_flags = ITER_NARROW | ITER_SRC;
    if (info->op == PIXMAN_OP_SRC)
        src_iter_flags |= ITER_LOCALIZED_ALPHA;

    _pixman_implementation_iter_init (
        top, &src_iter, src_image,
        seg_x + src_x - dest_x,
        ry0 + src_y - dest_y,
        seg_w, seg_h,
        (uint8_t *) src_scratch,
        src_iter_flags, info->src_flags);

    if (mask_image != NULL)
    {
        _pixman_implementation_iter_init (
            top, &mask_iter, mask_image,
            seg_x + mask_x - dest_x,
            ry0 + mask_y - dest_y,
            seg_w, seg_h,
            (uint8_t *) mask_scratch,
            ITER_NARROW | ITER_SRC | ITER_IGNORE_RGB,
            info->mask_flags);
    }

    for (j = 0; j < seg_h; ++j)
    {
        uint32_t *m = NULL;
        uint32_t *s;
        uint32_t *d;
        int strip_row = ry0 + j - y0;

        if (mask_image != NULL)
            m = mask_iter.get_scanline (&mask_iter, NULL);

        s = src_iter.get_scanline (&src_iter, m);

        d = final_rows[strip_row] + seg_x;
        compose (top, info->op, d, s, m, seg_w);

        memset (covered_rows[strip_row] + seg_x, 1, (size_t) seg_w);
    }

    if (src_iter.fini)
        src_iter.fini (&src_iter);
    if (mask_image != NULL && mask_iter.fini)
        mask_iter.fini (&mask_iter);
}

pixman_bool_t
_pixman_yv12_dest_composite32 (pixman_composite_info_t *info,
                              const pixman_region32_t *region,
                              pixman_op_t               requested_op,
                              int32_t                   src_x,
                              int32_t                   src_y,
                              int32_t                   mask_x,
                              int32_t                   mask_y,
                              int32_t                   dest_x,
                              int32_t                   dest_y)
{
    pixman_image_t *dest_image = info->dest_image;
    bits_image_t *dbi = &dest_image->bits;
    pixman_implementation_t *top;
    pixman_combine_32_func_t compose;
    const pixman_box32_t *boxes;
    int n_boxes;
    int width = dbi->width;
    int height = dbi->height;
    uint32_t *final_buf;
    uint8_t *covered_buf;
    uint32_t *src_scratch;
    uint32_t *mask_scratch;
    uint32_t *final_rows[2];
    uint8_t *covered_rows[2];
    int y0;

    if (!yv12_dest_supported (requested_op, info))
        return FALSE;

    top = get_implementation ();

    /* All supported combinations are narrow, non-component-alpha
     * 32-bit operations; info->op already carries the same operator
     * optimization as the ordinary dispatch chain. */
    compose = _pixman_implementation_lookup_combiner (
        top, info->op, FALSE /* component_alpha */, TRUE /* narrow */);

    /* O(width) live storage: two strip rows of final premultiplied
     * RGB, two coverage records per pixel, and iterator scratch. */
    final_buf = malloc ((size_t) 2 * width * sizeof (uint32_t));
    covered_buf = malloc ((size_t) 2 * width);
    src_scratch = malloc ((size_t) width * sizeof (uint32_t));
    mask_scratch = malloc ((size_t) width * sizeof (uint32_t));

    if (!final_buf || !covered_buf || !src_scratch || !mask_scratch)
    {
        free (final_buf);
        free (covered_buf);
        free (src_scratch);
        free (mask_scratch);
        /* Out of memory: behave like the rest of pixman and skip the
         * rendering rather than recursing or corrupting the planes. */
        return TRUE;
    }

    final_rows[0] = final_buf;
    final_rows[1] = final_buf + width;
    covered_rows[0] = covered_buf;
    covered_rows[1] = covered_buf + width;

    boxes = pixman_region32_rectangles (region, &n_boxes);

    /* Walk destination-coordinate two-row strips aligned to the
     * 2x2 chroma blocks.  Every fragment of a block is processed
     * within the same strip iteration and the block is committed only
     * afterwards. */
    for (y0 = 0; y0 < height; y0 += 2)
    {
        int y1 = y0 + 1;
        int bi;
        int bx;
        uint8_t *y_row0;
        uint8_t *y_row1;
        uint8_t *u_row;
        uint8_t *v_row;

        /* Reconstruct the old opaque RGB of both strip rows from the
         * bytes as they were at call start.  The planes are not
         * modified until the block commit below, so these fetches see
         * the pre-call YUV for every strip. */
        dbi->fetch_scanline_32 (dbi, 0, y0, width, final_rows[0], NULL);
        dbi->fetch_scanline_32 (dbi, 0, y1, width, final_rows[1], NULL);
        memset (covered_buf, 0, (size_t) 2 * width);

        /* Composite every region fragment intersecting this strip.
         * Region rectangles are disjoint and partition the covered
         * pixels, so each pixel is fed to the combiner exactly once
         * and the traversal order cannot affect the result. */
        for (bi = 0; bi < n_boxes; ++bi)
        {
            const pixman_box32_t *box = &boxes[bi];
            int ry0 = MAX (box->y1, y0);
            int ry1 = MIN (box->y2, y0 + 2);

            if (ry0 >= ry1)
                continue;

            yv12_process_segment (top, compose, info, y0, box,
                                  ry0, ry1,
                                  src_x, src_y, mask_x, mask_y,
                                  dest_x, dest_y,
                                  final_rows, covered_rows,
                                  src_scratch, mask_scratch);
        }

        y_row0 = yv12_y_row (dbi, y0);
        y_row1 = yv12_y_row (dbi, y1);
        u_row = yv12_u_row (dbi, y0);
        v_row = yv12_v_row (dbi, y0);

        /* Commit each 2x2 chroma block as a whole. */
        for (bx = 0; bx < width / 2; ++bx)
        {
            int x0 = bx * 2;
            int covered;
            int su = 0;
            int sv = 0;
            int ry;
            int rx;

            covered = covered_rows[0][x0]        |
                      covered_rows[0][x0 + 1]    |
                      covered_rows[1][x0]        |
                      covered_rows[1][x0 + 1];

            if (!covered)
            {
                /* Completely untouched block: preserve every plane
                 * byte, including chroma padding. */
                continue;
            }

            /* Y is written per covered pixel only; uncovered Y bytes
             * keep their original encoded values. */
            for (ry = 0; ry < 2; ++ry)
            {
                uint8_t *y_row = (ry == 0) ? y_row0 : y_row1;

                for (rx = 0; rx < 2; ++rx)
                {
                    int x = x0 + rx;

                    if (covered_rows[ry][x])
                        y_row[x] = (uint8_t) yv12_encode_y (
                            final_rows[ry][x]);
                }
            }

            /* Chroma averages the four final RGB values (covered
             * results plus the reconstructed values of uncovered
             * pixels) and is quantized once for the whole block. */
            for (ry = 0; ry < 2; ++ry)
            {
                for (rx = 0; rx < 2; ++rx)
                {
                    uint32_t p = final_rows[ry][x0 + rx];
                    int r = (int) ((p >> 16) & 0xff);
                    int g = (int) ((p >>  8) & 0xff);
                    int b = (int) ( p        & 0xff);

                    su += -38 * r - 74 * g + 112 * b;
                    sv +=  112 * r - 94 * g - 18 * b;
                }
            }

            u_row[bx] = (uint8_t) yv12_encode_chroma_average (su);
            v_row[bx] = (uint8_t) yv12_encode_chroma_average (sv);
        }
    }

    free (final_buf);
    free (covered_buf);
    free (src_scratch);
    free (mask_scratch);

    return TRUE;
}
