/*
 * Copyright (C) 2026 libass contributors
 *
 * This file is part of libass.
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

/*
 * Local-plane karaoke (\kf) fill splitting.
 *
 * In the legacy mode the \kf color boundary is a vertical line in screen
 * coordinates.  After a rotation (or any 3D transform) that line no longer
 * follows the text itself, and the primary/secondary colors are swapped for
 * rotations between 90 and 270 degrees to compensate.
 *
 * The local mode instead keeps a single vertical boundary on the
 * untransformed text plane of every karaoke word, transforms it together
 * with each glyph and classifies every *fill* pixel by inverse-mapping the
 * pixel center through the glyph's own scale/shear/rotation/perspective
 * transform.  Geometry, coverage, outlines, shadows, blur and alpha are left
 * untouched; only the primary/secondary fill color assignment changes.
 */

#ifndef LIBASS_KARAOKE_H
#define LIBASS_KARAOKE_H

#include <stdbool.h>
#include <stdint.h>

#include "ass_render.h"

// Sentinel karaoke-plane x coordinates (local text plane, 1/64 px units).
// They mirror the far-left/far-right timing values used by the legacy
// screen-space split and guarantee a whole-word secondary/primary fill.
#include <math.h>
#define KARAOKE_LOCAL_NONE (-HUGE_VAL)
#define KARAOKE_LOCAL_ALL  (+HUGE_VAL)

// ASS_KaraokePlane, struct karaoke_local_planes and the per-frame pointers
// are declared in ass_render.h together with GlyphInfo/CombinedBitmapInfo.

// One renderer-global switch; stored next to the other ASS_Settings.
void ass_set_karaoke_local(ASS_Renderer *render_priv, int enabled);

// True when the renderer runs the local-plane karaoke mode.
bool ass_karaoke_local_enabled(const ASS_Renderer *render_priv);

//
// Frame pipeline hooks, called from ass_render.c.  The state stored on the
// glyph/combined bitmap structs is valid only for the duration of one frame.
//

// Replace the VSFilter angle-range color swap of
// ass_process_karaoke_effects() for \kf words: progress always advances
// along the local text plane and the primary/secondary glyph colors are
// never exchanged.
void ass_karaoke_local_prepare(RenderContext *state);

// Attach the exact (unquantized) screen transform of a glyph to its
// classification plane.  Called from get_bitmap_glyph(); only \kf glyphs
// are later marked active.
void ass_karaoke_local_attach_glyph(GlyphInfo *info, const double m[3][3]);

// Record one source glyph plane in the combined bitmap.  Planes are kept
// separate (never merged), so glyphs from different split planes stay
// distinguishable and the shared cached bitmap is never modified.
// pos/bm describe the glyph fill bitmap placement inside the combined one.
void ass_karaoke_local_add(CombinedBitmapInfo *combined,
                           const GlyphInfo *glyph, const Bitmap *bm,
                           ASS_Vector pos);

// Release the per-frame plane storage of a combined bitmap.
void ass_karaoke_local_clear(CombinedBitmapInfo *combined);

// Split the fill coverage of one combined character bitmap into primary and
// secondary ASS_Image chains, classifying every pixel by inverse-mapping
// its center through its source glyph plane.  The union of the two
// produced coverages is identical to the coverage of a single-color render
// of the same bitmap; rectangle and vector clips are applied by the caller
// afterwards exactly as for the legacy path.
ASS_Image **ass_karaoke_local_render_glyph(
    RenderContext *state, const CombinedBitmapInfo *info,
    Bitmap *bm, int dst_x, int dst_y,
    uint32_t color, uint32_t color2, ASS_Image **tail,
    unsigned type, CompositeHashValue *source);

// Create an ASS_Image referencing a private (non-cached) coverage buffer.
// data is the bitmap data pointer; owner is the underlying allocation to
// release when the image is freed (NULL for images that only reference a
// sub-range owned by another image of the same frame).
// Declared here, implemented in ass_render.c next to my_draw_bitmap().
ASS_Image *ass_draw_karaoke_bitmap(unsigned char *data,
                                   unsigned char *owner,
                                   int bitmap_w, int bitmap_h, int stride,
                                   int dst_x, int dst_y, uint32_t color);

// Internal geometry helpers (not part of the exported ABI).
// Inverse-map a screen pixel center to the local text plane.
bool ass_karaoke_inverse_map(const ASS_KaraokePlane *plane,
                             double screen_x, double screen_y,
                             double *local_x, double *local_y);
// Classify a pixel center: 1 = primary, 0 = secondary, -1 = degenerate.
int ass_karaoke_classify(const ASS_KaraokePlane *plane,
                         double screen_x, double screen_y);

#endif /* LIBASS_KARAOKE_H */
