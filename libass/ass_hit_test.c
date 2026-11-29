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

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "ass_render.h"
#include "ass_hit_test.h"
#include "ass_parse.h"
#include "ass_utils.h"

struct ass_hit_snapshot {
    int width, height;
    int *fill;              // row-major; -1 = no source, else word id
    ASS_HitWord *words;
    size_t n_words;
};

/*
 * On-screen hit rendering. The renderer keeps the ordinary output intact;
 * this pass only records, per produced fill image, which source word each
 * pixel came from, and then writes the final overwrite order to fill[].
 */

static void hit_fill_image(int *fill, int width, int height,
                           const ASS_Image *img, const ASS_HitPixelMap *map,
                           int ox, int oy)
{
    const unsigned alpha = _a(img->color);
    for (int y = 0; y < img->h; y++) {
        int py = img->dst_y + y;
        if (py < 0 || py >= height)
            continue;
        const unsigned char *row = img->bitmap + y * img->stride;
        for (int x = 0; x < img->w; x++) {
            const unsigned cov = row[x];
            if (!cov)
                continue;
            // Effective fill coverage after multiplying by the shape's alpha.
            const unsigned cov2 = (cov * (255 - alpha) + 127) / 255;
            if (!cov2)
                continue;
            int px = img->dst_x + x;
            if (px < 0 || px >= width)
                continue;
            int mx = img->dst_x - ox + x;
            int my = img->dst_y - oy + y;
            int word = -1;
            if (mx >= 0 && mx < map->width && my >= 0 && my < map->height)
                word = map->data[my * map->width + mx];
            fill[py * width + px] = word;
        }
    }
}

bool ass_hit_render_frame(ASS_Renderer *renderer, ASS_Track *track,
                          long long now, int *fill)
{
    const int w = renderer->settings.frame_width;
    const int h = renderer->settings.frame_height;
    if (w <= 0 || h <= 0)
        return false;
    for (int i = 0; i < w * h; i++)
        fill[i] = -1;

    renderer->hit = true;

    ass_render_frame(renderer, track, now, NULL);

    // Overwrite in the renderer's composition order: each effective fill
    // replaces whatever was there, including with "no source".
    for (ASS_Image *img = renderer->images_root; img; img = img->next) {
        ASS_ImagePriv *priv = (ASS_ImagePriv *) img;
        if (priv->hit_map)
            hit_fill_image(fill, w, h, img, priv->hit_map,
                           priv->hit_map_x, priv->hit_map_y);
    }

    bool ok = !renderer->hit_failed;
    renderer->hit = false;
    return ok;
}

/*
 * Public API
 */

ASS_HitSnapshot *ass_render_hit_snapshot(ASS_Renderer *priv, ASS_Track *track,
                                         long long now)
{
    if (!priv)
        return NULL;
    const int w = priv->settings.frame_width;
    const int h = priv->settings.frame_height;

    ASS_HitSnapshot *snap = calloc(1, sizeof(*snap));
    if (!snap)
        return NULL;
    ass_hit_reset(priv);
    snap->width = w;
    snap->height = h;
    if (w > 0 && h > 0) {
        if ((size_t) w > SIZE_MAX / sizeof(int) / h) {
            free(snap);
            return NULL;
        }
        snap->fill = malloc((size_t) w * h * sizeof(int));
        if (!snap->fill) {
            free(snap);
            return NULL;
        }
        if (!ass_hit_render_frame(priv, track, now, snap->fill)) {
            free(snap->fill);
            free(snap);
            return NULL;
        }
    }

    snap->n_words = priv->hit_n_words;
    if (snap->n_words) {
        snap->words = malloc(snap->n_words * sizeof(*snap->words));
        if (!snap->words) {
            ass_hit_reset(priv);
            free(snap->fill);
            free(snap);
            return NULL;
        }
        memcpy(snap->words, priv->hit_words, snap->n_words * sizeof(*snap->words));
    }
    ass_hit_reset(priv);
    return snap;
}

int ass_hit_snapshot_query(const ASS_HitSnapshot *snapshot, int x, int y,
                           ASS_Hit *out)
{
    if (!snapshot || !snapshot->fill || !out)
        return 0;
    if (x < 0 || y < 0 || x >= snapshot->width || y >= snapshot->height)
        return 0;
    int word = snapshot->fill[(size_t) y * snapshot->width + x];
    if (word < 0 || (size_t) word >= snapshot->n_words)
        return 0;
    out->read_order = snapshot->words[word].read_order;
    out->byte_start = snapshot->words[word].byte_start;
    out->byte_end = snapshot->words[word].byte_end;
    return 1;
}

void ass_hit_snapshot_free(ASS_HitSnapshot *snapshot)
{
    if (!snapshot)
        return;
    free(snapshot->fill);
    free(snapshot->words);
    free(snapshot);
}
