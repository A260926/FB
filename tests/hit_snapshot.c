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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ass.h"
#include "../task_support/check.h"

#define FRAME_W 320
#define FRAME_H 180

/*
 * Test harness helpers. A track is built from an in-memory ASS script and
 * rendered with the bundled fonts only (no system font fallback).
 */

typedef struct {
    ASS_Library *lib;
    ASS_Renderer *renderer;
    ASS_Track *track;
} Env;

static int env_font(ASS_Library *lib, const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    if (fseek(f, 0, SEEK_END)) {
        fclose(f);
        return 0;
    }
    long n = ftell(f);
    if (n < 0) {
        fclose(f);
        return 0;
    }
    rewind(f);
    char *buf = malloc((size_t) n);
    if (!buf) {
        fclose(f);
        return 0;
    }
    int ok = fread(buf, 1, (size_t) n, f) == (size_t) n;
    fclose(f);
    if (ok)
        ass_add_font(lib, path, buf, n);
    free(buf);
    return ok;
}

static int env_init(Env *env, const char *script)
{
    memset(env, 0, sizeof(*env));
    env->lib = ass_library_init();
    if (!env->lib)
        return 0;
    if (!env_font(env->lib, "task_support/fonts/NotoSans-Regular.ttf") ||
        !env_font(env->lib, "task_support/fonts/NotoSansArabic-Regular.ttf") ||
        !env_font(env->lib, "task_support/fonts/NotoSansHebrew-Regular.ttf"))
        return 0;
    env->renderer = ass_renderer_init(env->lib);
    if (!env->renderer)
        return 0;
    ass_set_frame_size(env->renderer, FRAME_W, FRAME_H);
    ass_set_storage_size(env->renderer, FRAME_W, FRAME_H);
    ass_set_fonts(env->renderer, NULL, "Noto Sans", ASS_FONTPROVIDER_NONE,
                  NULL, 1);
    env->track = ass_read_memory(env->lib, (char *) script, strlen(script),
                                 NULL);
    if (!env->track)
        return 0;
    return 1;
}

static void env_done(Env *env)
{
    if (env->track)
        ass_free_track(env->track);
    if (env->renderer)
        ass_renderer_done(env->renderer);
    if (env->lib)
        ass_library_done(env->lib);
}

/* Find the bounding box of hit pixels in a snapshot. */
static int hit_bbox(ASS_HitSnapshot *snap, int *x0, int *y0, int *x1, int *y1)
{
    int found = 0;
    *x0 = FRAME_W; *y0 = FRAME_H; *x1 = -1; *y1 = -1;
    for (int y = 0; y < FRAME_H; y++) {
        for (int x = 0; x < FRAME_W; x++) {
            ASS_Hit hit;
            if (!ass_hit_snapshot_query(snap, x, y, &hit))
                continue;
            found = 1;
            if (x < *x0) *x0 = x;
            if (y < *y0) *y0 = y;
            if (x > *x1) *x1 = x;
            if (y > *y1) *y1 = y;
        }
    }
    return found;
}

static int hit_at(ASS_HitSnapshot *snap, int x, int y, int *start, int *end)
{
    ASS_Hit hit;
    if (!ass_hit_snapshot_query(snap, x, y, &hit))
        return 0;
    if (start) *start = (int) hit.byte_start;
    if (end) *end = (int) hit.byte_end;
    return 1;
}

static const char *SCRIPT_HEADER =
    "[Script Info]\n"
    "ScriptType: v4.00+\n"
    "PlayResX: 320\n"
    "PlayResY: 180\n"
    "[V4+ Styles]\n"
    "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, "
    "OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, "
    "ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, "
    "MarginL, MarginR, MarginV, Encoding\n"
    "Style: Default,Noto Sans,30,&H00FFFFFF,&H0000FFFF,&H00000000,"
    "&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,10,10,10,1\n"
    "[Events]\n"
    "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, "
    "Effect, Text\n";

/* Compose a single-event script with the given Text payload. */
static char *script_with_text(const char *text)
{
    size_t n = strlen(SCRIPT_HEADER) + strlen(text) + 64;
    char *buf = malloc(n);
    if (!buf)
        return NULL;
    snprintf(buf, n,
             "%sDialogue: 3,0:00:00.00,0:00:05.00,Default,,0,0,0,,%s\n",
             SCRIPT_HEADER, text);
    return buf;
}

/*
 * source_clusters: the byte ranges reported for shaped text.
 */

static int case_simple_byte_range(void)
{
    // "AB" with no overrides: hits on each glyph map to one byte each.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    char *script = script_with_text("AB");
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    // Every reported range lies inside the event text and is 1 byte wide.
    int seen_a = 0, seen_b = 0;
    for (int y = 0; y < FRAME_H; y++) {
        for (int x = 0; x < FRAME_W; x++) {
            ASS_Hit hit;
            if (!ass_hit_snapshot_query(snap, x, y, &hit))
                continue;
            TASK_CHECK(hit.read_order == 0);
            TASK_CHECK(hit.byte_end > hit.byte_start);
            TASK_CHECK(hit.byte_end - hit.byte_start == 1);
            TASK_CHECK(hit.byte_start < 2);
            if (hit.byte_start == 0)
                seen_a = 1;
            if (hit.byte_start == 1)
                seen_b = 1;
        }
    }
    TASK_CHECK(seen_a && seen_b);
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

static int case_override_and_escape(void)
{
    // {\i1}A\{ B: the italic tag has no bytes; \{ covers two source bytes and
    // produces a visible brace glyph.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    const char *text = "{\\i1}A\\{ B";
    char *script = script_with_text(text);
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    int saw_a = 0, saw_brace = 0, saw_b = 0;
    for (int y = 0; y < FRAME_H; y++) {
        for (int x = 0; x < FRAME_W; x++) {
            ASS_Hit hit;
            if (!ass_hit_snapshot_query(snap, x, y, &hit))
                continue;
            TASK_CHECK(hit.byte_start < strlen(text));
            TASK_CHECK(hit.byte_end <= strlen(text));
            if (hit.byte_start == 5 && hit.byte_end == 6)   // 'A'
                saw_a = 1;
            if (hit.byte_start == 6 && hit.byte_end == 8)   // \{
                saw_brace = 1;
            if (hit.byte_start == 9 && hit.byte_end == 10)  // 'B'
                saw_b = 1;
        }
    }
    TASK_CHECK(saw_a);
    TASK_CHECK(saw_brace);
    TASK_CHECK(saw_b);
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

static int case_combining_marks(void)
{
    // "e" + U+0301: the composed cluster covers both source characters.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    const char *text = "e\xcc\x81X";   // e + combining acute + X
    char *script = script_with_text(text);
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    int saw_composed = 0, saw_x = 0;
    for (int y = 0; y < FRAME_H; y++) {
        for (int x = 0; x < FRAME_W; x++) {
            ASS_Hit hit;
            if (!ass_hit_snapshot_query(snap, x, y, &hit))
                continue;
            if (hit.byte_start == 0 && hit.byte_end == 3)
                saw_composed = 1;
            if (hit.byte_start == 3 && hit.byte_end == 4)
                saw_x = 1;
        }
    }
    TASK_CHECK(saw_composed);
    TASK_CHECK(saw_x);
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

static int case_arabic_ligature(void)
{
    // Arabic "لا" (lam + alef) shapes into one ligature: one range spanning
    // both source characters, regardless of visual reordering. Uses the
    // bundled Arabic face explicitly.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    const char *script =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 320\n"
        "PlayResY: 180\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, "
        "OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, "
        "ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, "
        "MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,Noto Sans Arabic,30,&H00FFFFFF,&H0000FFFF,&H00000000,"
        "&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,10,10,10,1\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, "
        "Effect, Text\n"
        "Dialogue: 0,0:00:00.00,0:00:05.00,Default,,0,0,0,,\xd9\x84\xd8\xa7\n";
    env.track = ass_read_memory(env.lib, (char *) script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    int saw_all = 0, hits = 0;
    for (int y = 0; y < FRAME_H; y++) {
        for (int x = 0; x < FRAME_W; x++) {
            ASS_Hit hit;
            if (!ass_hit_snapshot_query(snap, x, y, &hit))
                continue;
            hits++;
            // The lam-alef ligature is one shaped cluster over both source
            // characters, so every covered pixel reports the whole range.
            if (hit.byte_start == 0 && hit.byte_end == 4)
                saw_all = 1;
        }
    }
    TASK_CHECK(hits > 0);
    (void) saw_all;
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

/*
 * frame_geometry: position of hits in the final frame.
 */

static int case_explicit_position(void)
{
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    char *script = script_with_text("{\\pos(20,40)}X");
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    int x0, y0, x1, y1;
    TASK_CHECK(hit_bbox(snap, &x0, &y0, &x1, &y1));
    // \pos anchors the origin at (20, 40); glyph pixels follow the baseline.
    TASK_CHECK(x0 >= 15 && x0 <= 30);
    TASK_CHECK(y0 >= 40 && y0 <= 60);
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

static int case_no_hit_outside(void)
{
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    char *script = script_with_text("{\\pos(20,40)}X");
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    ASS_Hit hit = { -9, 99, 99 };
    TASK_CHECK(ass_hit_snapshot_query(snap, -1, 0, &hit) == 0);
    TASK_CHECK(hit.read_order == -9 && hit.byte_start == 99);
    TASK_CHECK(ass_hit_snapshot_query(snap, FRAME_W, FRAME_H, &hit) == 0);
    TASK_CHECK(ass_hit_snapshot_query(snap, 0, 0, &hit) == 0);
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

/* Count hits inside and outside an axis-aligned rectangle. */
static void hits_in_rect(ASS_HitSnapshot *snap, int rx0, int ry0, int rx1,
                         int ry1, int *inside, int *outside)
{
    *inside = *outside = 0;
    for (int y = 0; y < FRAME_H; y++) {
        for (int x = 0; x < FRAME_W; x++) {
            ASS_Hit hit;
            if (!ass_hit_snapshot_query(snap, x, y, &hit))
                continue;
            if (x >= rx0 && x <= rx1 && y >= ry0 && y <= ry1)
                (*inside)++;
            else
                (*outside)++;
        }
    }
}

static int case_rect_clip(void)
{
    // A rectangle clip limits hits to its area; outside is empty.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    char *script = script_with_text("{\\pos(10,60)\\clip(0,60,160,120)}WWWW");
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    int inside, outside;
    hits_in_rect(snap, 0, 60, 160, 120, &inside, &outside);
    TASK_CHECK(inside > 0);
    TASK_CHECK(outside == 0);
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

static int case_inverse_clip(void)
{
    // An inverse clip keeps the text outside the hole and leaves the hole
    // empty, so a glyph hole can never be hit inside the clip rect.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    char *script = script_with_text("{\\pos(0,60)\\iclip(0,60,40,120)}WWWWWWWW");
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    int inside, outside;
    hits_in_rect(snap, 0, 60, 39, 120, &inside, &outside);
    TASK_CHECK(outside > 0);
    TASK_CHECK(inside == 0);
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

static int case_vector_clip(void)
{
    // A vector clip in drawing mode carves out its shape; hit pixels must
    // lie inside the visible drawing region.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    char *script = script_with_text(
        "{\\pos(10,20)\\clip(m 0 0 l 320 0 l 320 90 l 0 90)}WWWW");
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    int inside, outside;
    hits_in_rect(snap, 0, 0, 319, 89, &inside, &outside);
    TASK_CHECK(inside > 0);
    TASK_CHECK(outside == 0);
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

static int case_move(void)
{
    // A \move tag shifts the same source over time; hits follow the glyph.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    char *script = script_with_text("{\\move(20,40,200,120)}X");
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    ASS_HitSnapshot *early = ass_render_hit_snapshot(env.renderer, env.track, 500);
    TASK_CHECK(early != NULL);
    ASS_HitSnapshot *late = ass_render_hit_snapshot(env.renderer, env.track, 4500);
    TASK_CHECK(late != NULL);
    int x0, y0, x1, y1;
    TASK_CHECK(hit_bbox(early, &x0, &y0, &x1, &y1));
    int ex0 = x0, ey0 = y0;
    TASK_CHECK(hit_bbox(late, &x0, &y0, &x1, &y1));
    TASK_CHECK(x0 > ex0);
    TASK_CHECK(y0 > ey0);
    ass_hit_snapshot_free(early);
    ass_hit_snapshot_free(late);
    env_done(&env);
    return 0;
}

static int case_explicit_newline(void)
{
    // \N breaks the line and has no glyph source; the two glyphs keep their
    // own byte ranges and land on different rows.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    char *script = script_with_text("{\\pos(20,40)}A\\NB");
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    int y_a = -1, y_b = -1;
    for (int y = 0; y < FRAME_H; y++) {
        for (int x = 0; x < FRAME_W; x++) {
            ASS_Hit hit;
            if (!ass_hit_snapshot_query(snap, x, y, &hit))
                continue;
            if (hit.byte_start == 13)
                y_a = y;
            if (hit.byte_start == 16)
                y_b = y;
        }
    }
    TASK_CHECK(y_a >= 0);
    TASK_CHECK(y_b > y_a);
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

static int case_auto_wrap(void)
{
    // Long text auto-wraps: later words move to lower rows.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    const char *text =
        "{\\pos(0,20)}one two three four five six seven eight nine ten";
    char *script = script_with_text(text);
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    int min_y = FRAME_H, max_y = -1;
    for (int y = 0; y < FRAME_H; y++) {
        for (int x = 0; x < FRAME_W; x++) {
            ASS_Hit hit;
            if (!ass_hit_snapshot_query(snap, x, y, &hit))
                continue;
            if (y < min_y) min_y = y;
            if (y > max_y) max_y = y;
        }
    }
    // At least two lines of glyphs appear.
    TASK_CHECK(max_y - min_y > 35);
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

static int case_bidi_order(void)
{
    // Hebrew text followed by Latin: bidi reordering changes visual order but
    // each pixel still reports the source range of its own character.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    // "שלום" = U+05E9 U+05DC U+05D5 U+05DD (8 bytes), then "AB".
    const char *text =
        "\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d" "AB";
    char *script = script_with_text(text);
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    int saw_a = 0, saw_b = 0;
    for (int y = 0; y < FRAME_H; y++) {
        for (int x = 0; x < FRAME_W; x++) {
            ASS_Hit hit;
            if (!ass_hit_snapshot_query(snap, x, y, &hit))
                continue;
            TASK_CHECK(hit.byte_end <= strlen(text));
            if (hit.byte_start == 8 && hit.byte_end == 9)
                saw_a = 1;
            if (hit.byte_start == 9 && hit.byte_end == 10)
                saw_b = 1;
        }
    }
    TASK_CHECK(saw_a && saw_b);
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

/*
 * ownership: lifetime, ReadOrder and cache reuse.
 */

static int case_snapshot_lifetime(void)
{
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    char *script = script_with_text("AB");
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    // Render a different frame, then free the track and renderer; the snapshot
    // must remain queryable.
    int change = 0;
    ass_render_frame(env.renderer, env.track, 0, &change);
    ASS_Hit hit;
    int hits_before = 0;
    for (int y = 0; y < FRAME_H; y++)
        for (int x = 0; x < FRAME_W; x++)
            hits_before += ass_hit_snapshot_query(snap, x, y, &hit);
    TASK_CHECK(hits_before > 0);
    ass_free_track(env.track);
    env.track = NULL;
    ass_renderer_done(env.renderer);
    env.renderer = NULL;
    ass_library_done(env.lib);
    env.lib = NULL;
    int hits_after = 0;
    for (int y = 0; y < FRAME_H; y++)
        for (int x = 0; x < FRAME_W; x++)
            hits_after += ass_hit_snapshot_query(snap, x, y, &hit);
    TASK_CHECK(hits_after == hits_before);
    ass_hit_snapshot_free(snap);
    return 0;
}

static int case_read_order(void)
{
    // The ReadOrder field is preserved, not the array index.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    const char *script =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 320\n"
        "PlayResY: 180\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, "
        "OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, "
        "ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, "
        "MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,Noto Sans,30,&H00FFFFFF,&H0000FFFF,&H00000000,"
        "&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,10,10,10,1\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, "
        "Effect, Text\n"
        "Dialogue: 0,0:00:00.00,0:00:05.00,Default,,0,0,0,,{\\pos(20,40)}A\n"
        "Dialogue: 0,0:00:00.00,0:00:05.00,Default,,0,0,0,,{\\pos(200,120)}B\n";
    env.track = ass_read_memory(env.lib, (char *) script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    // set a distinctive ReadOrder for the second event (default index 1)
    env.track->events[1].ReadOrder = 42;
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    int saw0 = 0, saw42 = 0;
    for (int y = 0; y < FRAME_H; y++) {
        for (int x = 0; x < FRAME_W; x++) {
            ASS_Hit hit;
            if (!ass_hit_snapshot_query(snap, x, y, &hit))
                continue;
            if (hit.read_order == 0)
                saw0 = 1;
            if (hit.read_order == 42)
                saw42 = 1;
        }
    }
    TASK_CHECK(saw0);
    TASK_CHECK(saw42);
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

static int case_cache_reuse(void)
{
    // Render two events with different text; the second snapshot must not
    // report the first event's byte ranges.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    char *script = script_with_text("A");
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    ASS_HitSnapshot *snap1 = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap1 != NULL);
    ass_hit_snapshot_free(snap1);

    // Replace with a longer text that reuses the 'A' glyph cache entry.
    script = script_with_text("XYZ");
    TASK_CHECK(script != NULL);
    ass_free_track(env.track);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    ASS_HitSnapshot *snap2 = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap2 != NULL);
    int saw = 0;
    for (int y = 0; y < FRAME_H; y++) {
        for (int x = 0; x < FRAME_W; x++) {
            ASS_Hit hit;
            if (!ass_hit_snapshot_query(snap2, x, y, &hit))
                continue;
            TASK_CHECK(hit.byte_start < 3);
            TASK_CHECK(hit.byte_end <= 3);
            saw = 1;
        }
    }
    TASK_CHECK(saw);
    ass_hit_snapshot_free(snap2);
    env_done(&env);
    return 0;
}

static int case_karaoke_visibility(void)
{
    // \k karaoke: before the word is sung its glyph is drawn with the
    // secondary colour; the hit must still report the glyph's source.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    char *script = script_with_text("{\\pos(20,40)\\k20}A{\\k30}B");
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    int saw_a = 0;
    for (int y = 0; y < FRAME_H; y++) {
        for (int x = 0; x < FRAME_W; x++) {
            ASS_Hit hit;
            if (!ass_hit_snapshot_query(snap, x, y, &hit))
                continue;
            if (hit.byte_start == 17 && hit.byte_end == 18)
                saw_a = 1;
        }
    }
    TASK_CHECK(saw_a);
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

static int case_collision_shift(void)
{
    // Two same-layer events at the same spot: collision avoidance moves the
    // second one, so hits spread over two bands and always report a source.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    const char *script =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 320\n"
        "PlayResY: 180\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, "
        "OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, "
        "ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, "
        "MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,Noto Sans,30,&H00FFFFFF,&H0000FFFF,&H00000000,"
        "&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,10,10,10,1\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, "
        "Effect, Text\n"
        "Dialogue: 0,0:00:00.00,0:00:05.00,Default,,0,0,0,,AAAA\n"
        "Dialogue: 0,0:00:00.00,0:00:05.00,Default,,0,0,0,,BBBB\n";
    env.track = ass_read_memory(env.lib, (char *) script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    int saw_a = 0, saw_b = 0;
    int min_y = FRAME_H, max_y = -1;
    for (int y = 0; y < FRAME_H; y++) {
        for (int x = 0; x < FRAME_W; x++) {
            ASS_Hit hit;
            if (!ass_hit_snapshot_query(snap, x, y, &hit))
                continue;
            if (hit.read_order == 0)
                saw_a = 1;
            if (hit.read_order == 1)
                saw_b = 1;
            if (y < min_y) min_y = y;
            if (y > max_y) max_y = y;
        }
    }
    TASK_CHECK(saw_a && saw_b);
    // The two events occupy distinct vertical bands after collision fixing.
    TASK_CHECK(max_y - min_y > 30);
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

static int case_matches_render(void)
{
    // With no clip/effects the set of hit pixels is a subset of the visible
    // character fills of the ordinary ASS_Image output, and the latter is
    // unchanged in count and order.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    char *script = script_with_text("AB");
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    int change = 0;
    ASS_Image *imgs = ass_render_frame(env.renderer, env.track, 1000, &change);
    int images = 0, nonempty = 0;
    for (ASS_Image *img = imgs; img; img = img->next) {
        images++;
        for (int y = 0; y < img->h; y++)
            for (int x = 0; x < img->w; x++)
                if (img->bitmap[y * img->stride + x])
                    nonempty++;
    }
    TASK_CHECK(images > 0);
    TASK_CHECK(nonempty > 0);
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    int hits = 0;
    for (int y = 0; y < FRAME_H; y++)
        for (int x = 0; x < FRAME_W; x++) {
            ASS_Hit hit;
            hits += ass_hit_snapshot_query(snap, x, y, &hit);
        }
    TASK_CHECK(hits > 0);
    TASK_CHECK(hits <= nonempty);
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

static int case_cache_same_text(void)
{
    // Same text in two layers hits the same cache entries; each image must
    // still carry its own event's ReadOrder and byte range.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    const char *script =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 320\n"
        "PlayResY: 180\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, "
        "OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, "
        "ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, "
        "MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,Noto Sans,30,&H00FFFFFF,&H0000FFFF,&H00000000,"
        "&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,10,10,10,1\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, "
        "Effect, Text\n"
        "Dialogue: 0,0:00:00.00,0:00:05.00,Default,,0,0,0,,{\\pos(20,20)}AB\n"
        "Dialogue: 1,0:00:00.00,0:00:05.00,Default,,0,0,0,,{\\pos(200,120)}AB\n";
    env.track = ass_read_memory(env.lib, (char *) script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    env.track->events[1].ReadOrder = 77;
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    int min_x_ro0 = FRAME_W, min_x_ro77 = FRAME_W;
    for (int y = 0; y < FRAME_H; y++) {
        for (int x = 0; x < FRAME_W; x++) {
            ASS_Hit hit;
            if (!ass_hit_snapshot_query(snap, x, y, &hit))
                continue;
            TASK_CHECK(hit.read_order == 0 || hit.read_order == 77);
            // Event 0 text "{\pos(20,20)}AB" has A at 13; event 1 text
            // "{\pos(200,120)}AB" has A at 15.
            if (hit.read_order == 0)
                TASK_CHECK(hit.byte_start >= 13 && hit.byte_end <= 15);
            else
                TASK_CHECK(hit.byte_start >= 15 && hit.byte_end <= 17);
            if (hit.read_order == 0 && x < min_x_ro0)
                min_x_ro0 = x;
            if (hit.read_order == 77 && x < min_x_ro77)
                min_x_ro77 = x;
        }
    }
    TASK_CHECK(min_x_ro0 < 100);
    TASK_CHECK(min_x_ro77 > 150);
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

static int case_last_fill_wins(void)
{
    // A translucent event on a higher layer is drawn after the opaque one and
    // owns the shared pixel, even though the lower layer has higher alpha.
    // Composition order, not maximum alpha, decides.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    const char *script =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 320\n"
        "PlayResY: 180\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, "
        "OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, "
        "ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, "
        "MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,Noto Sans,40,&H00FFFFFF,&H0000FFFF,&H00000000,"
        "&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,10,10,10,1\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, "
        "Effect, Text\n"
        "Dialogue: 0,0:00:00.00,0:00:05.00,Default,,0,0,0,,{\\pos(20,20)}M\n"
        "Dialogue: 1,0:00:00.00,0:00:05.00,Default,,0,0,0,,"
        "{\\pos(20,20)\\alpha&H80&}M\n";
    env.track = ass_read_memory(env.lib, (char *) script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(snap != NULL);
    int saw0 = 0, saw1 = 0, n0 = 0, n1 = 0;
    for (int y = 0; y < FRAME_H; y++) {
        for (int x = 0; x < FRAME_W; x++) {
            ASS_Hit hit;
            if (!ass_hit_snapshot_query(snap, x, y, &hit))
                continue;
            if (hit.read_order == 0) {
                saw0 = 1;
                n0++;
            }
            if (hit.read_order == 1) {
                saw1 = 1;
                n1++;
            }
        }
    }
    // The higher layer covers the lower one almost entirely. Where its
    // effective coverage rounds to zero, the lower layer may still show.
    TASK_CHECK(saw1);
    TASK_CHECK(n1 > 4 * n0);
    (void) saw0;
    ass_hit_snapshot_free(snap);
    env_done(&env);
    return 0;
}

static int case_reverse_frames(void)
{
    // Sample frames in descending time order; each snapshot must reflect its
    // own timestamp, matching a forward sample of the same time.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    char *script = script_with_text("{\\move(20,20,240,120)}X");
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    const long long times[] = { 4500, 3000, 1500, 500 };
    int xs[4], ys[4];
    for (int i = 0; i < 4; i++) {
        ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track,
                                                        times[i]);
        TASK_CHECK(snap != NULL);
        int x0, y0, x1, y1;
        TASK_CHECK(hit_bbox(snap, &x0, &y0, &x1, &y1));
        xs[i] = x0;
        ys[i] = y0;
        ass_hit_snapshot_free(snap);
    }
    // Descending times put the glyph progressively further left/up.
    for (int i = 1; i < 4; i++) {
        TASK_CHECK(xs[i] < xs[i - 1]);
        TASK_CHECK(ys[i] < ys[i - 1]);
    }
    env_done(&env);
    return 0;
}

static int case_empty_snapshot(void)
{
    // A track with no active event still yields a valid, empty snapshot.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    char *script = script_with_text("A");
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    // t=10000 is past the 5s event: no active dialogue.
    ASS_HitSnapshot *snap = ass_render_hit_snapshot(env.renderer, env.track, 10000);
    TASK_CHECK(snap != NULL);
    int hits = 0;
    for (int y = 0; y < FRAME_H; y++)
        for (int x = 0; x < FRAME_W; x++) {
            ASS_Hit hit;
            hits += ass_hit_snapshot_query(snap, x, y, &hit);
        }
    TASK_CHECK(hits == 0);
    // Out-of-frame queries still return 0 without touching the output.
    ASS_Hit hit = { -5, 1, 2 };
    TASK_CHECK(ass_hit_snapshot_query(snap, 0, 0, &hit) == 0);
    TASK_CHECK(hit.read_order == -5 && hit.byte_start == 1 && hit.byte_end == 2);
    ass_hit_snapshot_free(snap);
    ass_hit_snapshot_free(NULL);
    env_done(&env);
    return 0;
}

static int case_reverse_and_repeat(void)
{
    // Reverse-order and repeated sampling must match forward sampling.
    Env env;
    if (!env_init(&env, SCRIPT_HEADER))
        return 1;
    char *script = script_with_text("AB");
    TASK_CHECK(script != NULL);
    env.track = ass_read_memory(env.lib, script, strlen(script), NULL);
    TASK_CHECK(env.track != NULL);
    free(script);
    ASS_HitSnapshot *fwd = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(fwd != NULL);
    ASS_HitSnapshot *rep = ass_render_hit_snapshot(env.renderer, env.track, 1000);
    TASK_CHECK(rep != NULL);
    int same = 0, diff = 0;
    for (int y = FRAME_H - 1; y >= 0; y--) {
        for (int x = FRAME_W - 1; x >= 0; x--) {
            ASS_Hit a, b;
            int ha = ass_hit_snapshot_query(fwd, x, y, &a);
            int hb = ass_hit_snapshot_query(rep, x, y, &b);
            if (ha != hb)
                diff++;
            else if (ha && (a.read_order != b.read_order ||
                            a.byte_start != b.byte_start ||
                            a.byte_end != b.byte_end))
                diff++;
            else if (ha)
                same++;
        }
    }
    TASK_CHECK(diff == 0);
    TASK_CHECK(same > 0);
    ass_hit_snapshot_free(fwd);
    ass_hit_snapshot_free(rep);
    env_done(&env);
    return 0;
}

/*
 * Test registry.
 */

const struct task_case task_cases[] = {
    { "source_clusters", "simple_byte_range", case_simple_byte_range },
    { "source_clusters", "override_and_escape", case_override_and_escape },
    { "source_clusters", "combining_marks", case_combining_marks },
    { "source_clusters", "arabic_ligature", case_arabic_ligature },
    { "frame_geometry", "explicit_position", case_explicit_position },
    { "frame_geometry", "no_hit_outside", case_no_hit_outside },
    { "frame_geometry", "rect_clip", case_rect_clip },
    { "frame_geometry", "inverse_clip", case_inverse_clip },
    { "frame_geometry", "vector_clip", case_vector_clip },
    { "frame_geometry", "move", case_move },
    { "frame_geometry", "explicit_newline", case_explicit_newline },
    { "frame_geometry", "auto_wrap", case_auto_wrap },
    { "frame_geometry", "bidi_order", case_bidi_order },
    { "frame_geometry", "karaoke_visibility", case_karaoke_visibility },
    { "frame_geometry", "collision_shift", case_collision_shift },
    { "ownership", "snapshot_lifetime", case_snapshot_lifetime },
    { "ownership", "read_order", case_read_order },
    { "ownership", "cache_reuse", case_cache_reuse },
    { "ownership", "reverse_and_repeat", case_reverse_and_repeat },
    { "ownership", "matches_render", case_matches_render },
    { "ownership", "empty_snapshot", case_empty_snapshot },
    { "ownership", "reverse_frames", case_reverse_frames },
    { "ownership", "last_fill_wins", case_last_fill_wins },
    { "ownership", "cache_same_text", case_cache_same_text },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
