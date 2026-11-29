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

#ifndef LIBASS_HIT_TEST_H
#define LIBASS_HIT_TEST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

#include "ass.h"
#include "ass_render.h"

/*
 * Internal interface between the renderer and the hit-testing helpers in
 * ass_hit_test.c. The public API lives in ass.h. Per-frame source types
 * (ASS_HitWord, ASS_HitPixelMap) live in ass_render.h.
 *
 * The small helpers below are inline so that the renderer can compile and
 * link without ass_hit_test.c (e.g. reduced/internal builds); ass_hit_test.c
 * provides the public snapshot API and the hit-frame driver.
 */

// Byte length of a UTF-8 encoded codepoint (at least 1).
static inline size_t ass_hit_utf8_len(const char *p)
{
    const unsigned char c = *p;
    if (!c)
        return 0;
    if (c < 0x80)
        return 1;
    if ((c & 0xE0) == 0xC0)
        return 2;
    if ((c & 0xF0) == 0xE0)
        return 3;
    if ((c & 0xF8) == 0xF0)
        return 4;
    return 1;
}

// Raw byte length of the escape/UTF-8 character at p, mirroring
// ass_get_next_char(). Returns 0 at the end of the string.
static inline size_t ass_hit_char_len(const char *p, int wrap_style)
{
    if (!*p)
        return 0;
    if (*p == '\t')
        return 1;
    if (*p == '\\') {
        if (p[1] == 'N' || (p[1] == 'n' && wrap_style == 2))
            return 2;
        if (p[1] == 'n' || p[1] == 'h' || p[1] == '{' || p[1] == '}')
            return 2;
    }
    return ass_hit_utf8_len(p);
}

// Allocate a new source word [byte_start, byte_end) for the given event.
// Returns the word id, or -1 on allocation failure.
static inline int ass_hit_word_begin(ASS_Renderer *render_priv, int read_order,
                                     size_t byte_start, size_t byte_end)
{
    if (render_priv->hit_n_words >= render_priv->hit_max_words) {
        size_t cap = render_priv->hit_max_words ? render_priv->hit_max_words * 2 : 64;
        ASS_HitWord *words = realloc(render_priv->hit_words, cap * sizeof(*words));
        if (!words)
            return -1;
        render_priv->hit_words = words;
        render_priv->hit_max_words = cap;
    }
    int id = (int) render_priv->hit_n_words++;
    ASS_HitWord *w = &render_priv->hit_words[id];
    w->byte_start = byte_start;
    w->byte_end = byte_end;
    w->read_order = read_order;
    return id;
}

// Allocate the per-pixel word map of a produced fill bitmap.
static inline ASS_HitPixelMap *ass_hit_map_new(int width, int height)
{
    if (width <= 0 || height <= 0 ||
        (size_t) width > SIZE_MAX / sizeof(int) / height)
        return NULL;
    ASS_HitPixelMap *map = malloc(sizeof(*map));
    if (!map)
        return NULL;
    map->data = malloc((size_t) width * height * sizeof(int));
    if (!map->data) {
        free(map);
        return NULL;
    }
    map->width = width;
    map->height = height;
    map->ref_count = 1;
    return map;
}

static inline void ass_hit_map_ref(ASS_HitPixelMap *map)
{
    if (map)
        map->ref_count++;
}

static inline void ass_hit_map_unref(ASS_HitPixelMap *map)
{
    if (!map || --map->ref_count)
        return;
    free(map->data);
    free(map);
}

// Drop the per-frame source table before a new hit render.
static inline void ass_hit_reset(ASS_Renderer *render_priv)
{
    render_priv->hit_n_words = 0;
    render_priv->hit_next_word = 0;
    render_priv->hit_failed = false;
}

// Release all hit state owned by a renderer.
static inline void ass_hit_free(ASS_Renderer *render_priv)
{
    ass_hit_reset(render_priv);
    free(render_priv->hit_words);
    render_priv->hit_words = NULL;
    render_priv->hit_max_words = 0;
}

/* --- implemented in ass_hit_test.c --- */

// Render one frame whose visible fills are resolved into the hit mask.
// Returns false if the frame could not be fully resolved (allocation
// failure), so no partial hit map is delivered.
bool ass_hit_render_frame(ASS_Renderer *renderer, ASS_Track *track,
                          long long now, int *fill);

#endif /* LIBASS_HIT_TEST_H */
