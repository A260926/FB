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

#include "config.h"
#include "ass_compat.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "ass_karaoke.h"
#include "ass_parse.h"
#include "ass_utils.h"

/*
 * Local-plane \kf implementation notes
 * -----------------------------------
 *
 * Legacy libass puts the karaoke boundary at a fixed screen x coordinate
 * (see CombinedBitmapInfo.effect_timing) and, for frz in (90, 270), swaps
 * the primary and secondary colors of the whole word.  In local mode the
 * boundary instead lives at one x coordinate on the untransformed text
 * plane of each karaoke word; every glyph carries the exact projective
 * matrix that maps its local outline plane to the screen.  A fill pixel is
 * colored primary iff the inverse-mapped x of its center is below the
 * boundary, secondary otherwise.
 *
 * Classification uses each glyph's own plane even when several glyphs were
 * combined into one cached bitmap; glyphs from different split planes are
 * stored separately and never merged before classification.  Cached
 * bitmaps stay shared and read-only: every mask produced here is a private
 * allocation released together with the ASS_Image that owns it.
 */

// One source glyph that contributed fill coverage to a combined bitmap.
typedef struct {
    ASS_KaraokePlane plane;
    // Fill bitmap rectangle of this glyph on the screen (pixel units).
    double sx0, sy0, sx1, sy1;
} KaraokeSubBitmap;

struct karaoke_local_planes {
    KaraokeSubBitmap *items;
    size_t count;
    size_t max_count;
};
void ass_set_karaoke_local(ASS_Renderer *render_priv, int enabled)
{
    if (!render_priv)
        return;
    render_priv->settings.karaoke_local = !!enabled;
}

bool ass_karaoke_local_enabled(const ASS_Renderer *render_priv)
{
    return render_priv && render_priv->settings.karaoke_local;
}

/*
 * \kf counterpart of ass_process_karaoke_effects().  The word boundaries and
 * all timing accumulation are identical to the legacy pass (so \k, \ko and
 * mixed events keep working); karaoke timing still comes from the shaped
 * horizontal advances and from the time relative to the Dialogue start.
 * Only \kf words are rewritten: progress always sweeps along the local text
 * plane, independently of any rotation, and the primary/secondary colors are
 * never exchanged.
 */
void ass_karaoke_local_prepare(RenderContext *state)
{
    TextInfo *text_info = &state->text_info;
    long long tm_current = state->renderer->time - state->event->Start;

    int32_t timing = 0, skip_timing = 0;
    Effect effect_type = EF_NONE;
    GlyphInfo *last_boundary = NULL;
    bool has_reset = false;

    for (int i = 0; i <= text_info->length; i++) {
        if (i < text_info->length &&
            !text_info->glyphs[i].starts_new_run) {
            if (text_info->glyphs[i].reset_effect) {
                has_reset = true;
                skip_timing = 0;
            }
            skip_timing +=
                (uint32_t) text_info->glyphs[i].effect_skip_timing;
            continue;
        }

        GlyphInfo *start = last_boundary;
        GlyphInfo *end = text_info->glyphs + i;
        last_boundary = end;
        if (!start)
            continue;

        if (start->effect_type != EF_NONE)
            effect_type = start->effect_type;
        if (effect_type == EF_NONE)
            continue;

        if (start->reset_effect)
            timing = 0;

        long long tm_start = timing + start->effect_skip_timing;
        long long tm_end = tm_start + start->effect_timing;
        if (effect_type != EF_KARAOKE_KF)
            tm_end = tm_start;
        timing = !has_reset * tm_end + skip_timing;
        skip_timing = 0;
        has_reset = false;

        if (effect_type != EF_KARAOKE_KF)
            continue;   // \k / \ko results from the legacy pass stay valid

        double boundary;
        if (tm_current <= tm_start) {
            // At (and before) the start the whole word uses the secondary
            // color, including any ink extending past the glyph origin.
            boundary = KARAOKE_LOCAL_NONE;
        } else if (tm_current >= tm_end) {
            // At (and after) the end the whole word uses the primary color.
            boundary = KARAOKE_LOCAL_ALL;
        } else {
            GlyphInfo *first_visible = start, *last_visible = end - 1;
            while (first_visible < last_visible && first_visible->skip)
                ++first_visible;
            while (first_visible < last_visible && last_visible->skip)
                --last_visible;

            // A single boundary per word, in local text plane coordinates.
            int x_start = first_visible->pos.x;
            int x_end = last_visible->pos.x + last_visible->advance.x;
            double dt =
                (double) (tm_current - tm_start) / (tm_end - tm_start);
            boundary = x_start + (x_end - x_start) * dt;
        }

        // The glyph transform maps outline coordinates (26.6 units relative
        // to the glyph origin) to the screen, so the boundary is stored
        // relative to each glyph origin.  This relative value is invariant
        // under the uniform line shifts applied by later alignment.
        // The legacy pass keeps the colors untouched in local mode, so no
        // primary/secondary swap needs to be undone here.
        for (GlyphInfo *info = start; info < end; info++) {
            info->effect_type = EF_KARAOKE_KF;
            info->karaoke_boundary = boundary - (double) info->pos.x;
        }
    }
}

void ass_karaoke_local_attach_glyph(GlyphInfo *info, const double m[3][3])
{
    if (!info->karaoke_plane) {
        info->karaoke_plane = calloc(1, sizeof(ASS_KaraokePlane));
        if (!info->karaoke_plane)
            return;
    }
    memcpy(info->karaoke_plane->m, m, sizeof(info->karaoke_plane->m));
    info->karaoke_plane->boundary_x = 0;
    info->karaoke_plane->active = false;
}

void ass_karaoke_local_add(CombinedBitmapInfo *combined,
                           const GlyphInfo *glyph, const Bitmap *bm,
                           ASS_Vector pos)
{
    if (!glyph->karaoke_plane || !glyph->karaoke_plane->m[2][2] || !bm)
        return;

    struct karaoke_local_planes *planes = combined->karaoke;
    if (!planes) {
        planes = calloc(1, sizeof(*planes));
        if (!planes)
            return;
        combined->karaoke = planes;
    }
    if (planes->count == planes->max_count) {
        size_t new_max = planes->max_count ? 2 * planes->max_count : 8;
        KaraokeSubBitmap *items =
            realloc(planes->items, new_max * sizeof(KaraokeSubBitmap));
        if (!items)
            return;
        planes->items = items;
        planes->max_count = new_max;
    }

    KaraokeSubBitmap *sub = &planes->items[planes->count++];
    sub->plane = *glyph->karaoke_plane;
    sub->plane.active = true;
    // One boundary per karaoke word.  karaoke_boundary is relative to the
    // glyph origin in 26.6 scaled layout units; the transform matrix maps
    // raw outline units, so convert with the glyph's x scale (the same
    // scale already folded into the matrix columns).
    if (glyph->transform.scale.x != 0.0)
        sub->plane.boundary_x =
            glyph->karaoke_boundary * 64.0 / glyph->transform.scale.x;
    else
        sub->plane.boundary_x = glyph->karaoke_boundary;

    sub->sx0 = pos.x + bm->left;
    sub->sy0 = pos.y + bm->top;
    sub->sx1 = sub->sx0 + bm->w;
    sub->sy1 = sub->sy0 + bm->h;
}

void ass_karaoke_local_clear(CombinedBitmapInfo *combined)
{
    if (!combined->karaoke)
        return;
    free(combined->karaoke->items);
    free(combined->karaoke);
    combined->karaoke = NULL;
}

// Inverse-map a screen pixel center through a glyph plane.
// Returns false for degenerate matrices; the caller then keeps the pixel
// on the secondary side, which only happens outside the supported range.
static bool inverse_map(const ASS_KaraokePlane *plane,
                        double screen_x, double screen_y,
                        double *local_x, double *local_y)
{
    const double (*m)[3] = plane->m;
    double a = m[0][0], b = m[0][1], c = m[0][2];
    double d = m[1][0], e = m[1][1], f = m[1][2];
    double g = m[2][0], h = m[2][1], ii = m[2][2];

    // M * (x, y, 1)^T is proportional to (screen_x, screen_y, 1)^T:
    // (a - g*sx) x + (b - h*sx) y = i*sx - c,
    // (d - g*sy) x + (e - h*sy) y = i*sy - f.
    double A = a - g * screen_x;
    double B = b - h * screen_x;
    double C = ii * screen_x - c;
    double D = d - g * screen_y;
    double E = e - h * screen_y;
    double F = ii * screen_y - f;

    double det = A * E - B * D;
    if (!(fabs(det) > 1e-12))
        return false;
    *local_x = (C * E - B * F) / det;
    *local_y = (A * F - C * D) / det;
    return true;
}

static bool pixel_is_primary(const ASS_KaraokePlane *plane,
                             double screen_x, double screen_y)
{
    // +/-HUGE_VAL boundaries naturally yield an all-secondary/all-primary fill.
    if (plane->boundary_x == KARAOKE_LOCAL_NONE)
        return false;
    if (plane->boundary_x == KARAOKE_LOCAL_ALL)
        return true;

    double local_x, local_y;
    if (!inverse_map(plane, screen_x, screen_y, &local_x, &local_y))
        return false;
    return local_x < plane->boundary_x;
}

bool ass_karaoke_inverse_map(const ASS_KaraokePlane *plane,
                             double screen_x, double screen_y,
                             double *local_x, double *local_y)
{
    return inverse_map(plane, screen_x, screen_y, local_x, local_y);
}

int ass_karaoke_classify(const ASS_KaraokePlane *plane,
                         double screen_x, double screen_y)
{
    if (plane->boundary_x == KARAOKE_LOCAL_NONE)
        return 0;
    if (plane->boundary_x == KARAOKE_LOCAL_ALL)
        return 1;
    return pixel_is_primary(plane, screen_x, screen_y) ? 1 : 0;
}

// Choose the glyph plane that owns a screen pixel center: the containing
// source bitmap rectangle wins; blur/be padding may sit outside every
// rectangle, in which case the nearest rectangle is used.
static const ASS_KaraokePlane *
choose_plane(const struct karaoke_local_planes *planes,
             double screen_x, double screen_y)
{
    const ASS_KaraokePlane *fallback = &planes->items[0].plane;
    double best_dist = 1e300;

    for (size_t k = 0; k < planes->count; k++) {
        const KaraokeSubBitmap *sub = &planes->items[k];
        if (screen_x >= sub->sx0 && screen_x < sub->sx1 &&
            screen_y >= sub->sy0 && screen_y < sub->sy1)
            return &sub->plane;

        double dx = FFMAX(FFMAX(sub->sx0 - screen_x, screen_x - sub->sx1), 0);
        double dy = FFMAX(FFMAX(sub->sy0 - screen_y, screen_y - sub->sy1), 0);
        double dist = dx * dx + dy * dy;
        if (dist < best_dist) {
            best_dist = dist;
            fallback = &sub->plane;
        }
    }
    return fallback;
}

// Partition the fill coverage into primary/secondary masks.  Every
// coverage byte lands in exactly one mask, so the merged coverage equals
// the single-color coverage byte for byte.
static bool build_split_masks(RenderContext *state,
                              const CombinedBitmapInfo *info,
                              unsigned char **primary_out,
                              unsigned char **secondary_out)
{
    const Bitmap *bm = info->bm;
    const struct karaoke_local_planes *planes = info->karaoke;
    size_t size = (size_t) bm->stride * bm->h;
    unsigned align = 1u << state->renderer->engine.align_order;

    unsigned char *primary = ass_aligned_alloc(align, size, true);
    unsigned char *secondary = ass_aligned_alloc(align, size, true);
    if (!primary || !secondary) {
        ass_aligned_free(primary);
        ass_aligned_free(secondary);
        return false;
    }

    // Combined bitmap origin on the screen.
    double origin_x = info->x + bm->left;
    double origin_y = info->y + bm->top;

    for (int y = 0; y < bm->h; y++) {
        const unsigned char *row = bm->buffer + (size_t) y * bm->stride;
        unsigned char *prow = primary + (size_t) y * bm->stride;
        unsigned char *srow = secondary + (size_t) y * bm->stride;
        for (int x = 0; x < bm->w; x++) {
            unsigned char cov = row[x];
            if (!cov)
                continue;

            double sx = origin_x + x + 0.5;
            double sy = origin_y + y + 0.5;
            const ASS_KaraokePlane *plane = choose_plane(planes, sx, sy);
            if (pixel_is_primary(plane, sx, sy))
                prow[x] = cov;
            else
                srow[x] = cov;
        }
    }

    *primary_out = primary;
    *secondary_out = secondary;
    return true;
}

// Bitmap-local clip rectangle (pixel ranges, half-open).
typedef struct {
    int x0, y0, x1, y1;
} KaraokeRect;

// Compute the bitmap-local rectangles that survive rectangle clipping.
// This mirrors render_glyph()/render_glyph_i() geometry exactly, including
// screen boundary clipping, so coverage conservation holds for regular,
// rectangle and inverse clips.  Returns the number of rectangles (0..4).
static int clip_rectangles(RenderContext *state, const Bitmap *bm,
                           int dst_x, int dst_y, KaraokeRect *out)
{
    ASS_Renderer *render_priv = state->renderer;

    dst_x += bm->left;
    dst_y += bm->top;

    int zx, zy, sx, sy;
    if (state->clip_mode) {
        // render_glyph_i() always clips against the script screen rect.
        zx = (int) (render_priv->settings.left_margin + 0.5);
        zy = (int) (render_priv->settings.top_margin + 0.5);
        sx = zx + render_priv->frame_content_width;
        sy = zy + render_priv->frame_content_height;
    } else if (state->explicit || !render_priv->settings.use_margins) {
        zx = render_priv->settings.left_margin;
        zy = render_priv->settings.top_margin;
        sx = zx + render_priv->frame_content_width;
        sy = zy + render_priv->frame_content_height;
    } else {
        zx = 0;
        zy = 0;
        sx = render_priv->width;
        sy = render_priv->height;
    }

    int n = 0;
    if (state->clip_mode) {
        // Inverse clip: the four rectangles around the clip area.
        int x0 = 0, y0 = 0, x1 = bm->w, y1 = bm->h;
        int cx0 = state->clip_x0 - dst_x, cy0 = state->clip_y0 - dst_y;
        int cx1 = state->clip_x1 - dst_x, cy1 = state->clip_y1 - dst_y;

        KaraokeRect raw[4];
        raw[0] = (KaraokeRect) {x0, y0, (cx0 > x1) ? x1 : cx0, y1};
        raw[1] = (KaraokeRect) {(cx0 < 0) ? x0 : cx0, y0,
                                (cx1 > x1) ? x1 : cx1,
                                (cy0 > y1) ? y1 : cy0};
        raw[2] = (KaraokeRect) {(cx0 < 0) ? x0 : cx0,
                                (cy1 < 0) ? y0 : cy1,
                                (cx1 > x1) ? x1 : cx1, y1};
        raw[3] = (KaraokeRect) {(cx1 < 0) ? x0 : cx1, y0, x1, y1};

        for (int i = 0; i < 4; i++) {
            if (raw[i].x1 <= raw[i].x0 || raw[i].y1 <= raw[i].y0)
                continue;
            out[n++] = raw[i];
        }
    } else {
        int bx0 = 0, by0 = 0, bx1 = bm->w, by1 = bm->h;
        int tmp;
        tmp = dst_x - state->clip_x0;
        if (tmp < 0)
            bx0 = -tmp;
        tmp = dst_y - state->clip_y0;
        if (tmp < 0)
            by0 = -tmp;
        tmp = state->clip_x1 - dst_x - bm->w;
        if (tmp < 0)
            bx1 = bm->w + tmp;
        tmp = state->clip_y1 - dst_y - bm->h;
        if (tmp < 0)
            by1 = bm->h + tmp;
        if (bx1 > bx0 && by1 > by0)
            out[n++] = (KaraokeRect) {bx0, by0, bx1, by1};
    }

    // Clip every rectangle to the visible screen area.
    int kept = 0;
    for (int i = 0; i < n; i++) {
        KaraokeRect r = out[i];
        int left = dst_x + r.x0, top = dst_y + r.y0;
        int right = dst_x + r.x1, bottom = dst_y + r.y1;
        if (right <= zx || bottom <= zy || left >= sx || top >= sy)
            continue;
        if (left < zx) r.x0 += zx - left;
        if (top < zy) r.y0 += zy - top;
        if (right > sx) r.x1 -= right - sx;
        if (bottom > sy) r.y1 -= bottom - sy;
        if (r.x1 > r.x0 && r.y1 > r.y0)
            out[kept++] = r;
    }
    return kept;
}

// Emit the non-empty clip rectangles of one mask.  Takes ownership of base
// and releases it once: the last emitted image owns the allocation, the
// other images only reference sub-ranges of it (the whole frame shares one
// lifetime).  If no rectangle carries coverage, base is freed here.
static ASS_Image **emit_mask(unsigned char *base, const Bitmap *bm,
                             int dst_x, int dst_y, uint32_t color,
                             ASS_Image **tail, unsigned type,
                             const KaraokeRect *rects, int n_rects)
{
    int picked[4];
    int n_picked = 0;
    for (int i = 0; i < n_rects && n_picked < 4; i++) {
        const KaraokeRect *r = &rects[i];
        for (int y = r->y0; y < r->y1; y++) {
            const unsigned char *row =
                base + (size_t) y * bm->stride + r->x0;
            bool nonempty = false;
            for (int x = 0; x < r->x1 - r->x0; x++) {
                if (row[x]) {
                    nonempty = true;
                    break;
                }
            }
            if (nonempty) {
                picked[n_picked++] = i;
                break;
            }
        }
    }

    if (!n_picked) {
        ass_aligned_free(base);
        return tail;
    }

    for (int k = 0; k < n_picked; k++) {
        const KaraokeRect *r = &rects[picked[k]];
        int w = r->x1 - r->x0;
        int h = r->y1 - r->y0;
        unsigned char *sample =
            base + (size_t) r->y0 * bm->stride + r->x0;
        // Only the final image owns the underlying allocation.
        unsigned char *owner = (k == n_picked - 1) ? base : NULL;

        ASS_Image *img = ass_draw_karaoke_bitmap(
            sample, owner, w, h, bm->stride,
            dst_x + bm->left + r->x0, dst_y + bm->top + r->y0, color);
        if (!img) {
            // Keep the allocation alive for the images already emitted
            // (which reference sub-ranges of it); only the final image may
            // own and release it, so here it is intentionally leaked rather
            // than leaving dangling bitmap pointers.
            return tail;
        }
        img->type = type;
        *tail = img;
        tail = &img->next;
    }
    return tail;
}

ASS_Image **ass_karaoke_local_render_glyph(
    RenderContext *state, const CombinedBitmapInfo *info,
    Bitmap *bm, int dst_x, int dst_y,
    uint32_t color, uint32_t color2, ASS_Image **tail,
    unsigned type, CompositeHashValue *source)
{
    (void) source;
    if (!info->karaoke || !info->karaoke->count || !bm || !bm->buffer)
        return tail;

    unsigned char *primary = NULL, *secondary = NULL;
    if (!build_split_masks(state, info, &primary, &secondary))
        return tail;

    KaraokeRect rects[4];
    int n_rects = clip_rectangles(state, bm, dst_x, dst_y, rects);
    if (!n_rects) {
        ass_aligned_free(primary);
        ass_aligned_free(secondary);
        return tail;
    }

    // emit_mask takes ownership of each mask base.
    tail = emit_mask(primary, bm, dst_x, dst_y, color, tail, type,
                     rects, n_rects);
    tail = emit_mask(secondary, bm, dst_x, dst_y, color2, tail, type,
                     rects, n_rects);
    return tail;
}
