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
 * Render task_support/hit_fixture.ass at t=1000ms and write a 320x180 P5 PGM
 * where pixels with a textual hit are 255 and all others are 0.
 *
 * Usage: hit_preview OUTPUT.pgm
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ass.h"

#define WIDTH 320
#define HEIGHT 180

static int load_font(ASS_Library *lib, const char *path)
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

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const char *out_path = argv[1];

    ASS_Library *lib = ass_library_init();
    if (!lib)
        return 3;
    if (!load_font(lib, "task_support/fonts/NotoSans-Regular.ttf") ||
        !load_font(lib, "task_support/fonts/NotoSansArabic-Regular.ttf") ||
        !load_font(lib, "task_support/fonts/NotoSansHebrew-Regular.ttf")) {
        ass_library_done(lib);
        return 4;
    }
    ASS_Renderer *renderer = ass_renderer_init(lib);
    if (!renderer) {
        ass_library_done(lib);
        return 5;
    }
    ass_set_frame_size(renderer, WIDTH, HEIGHT);
    ass_set_storage_size(renderer, WIDTH, HEIGHT);
    ass_set_fonts(renderer, NULL, "Noto Sans", ASS_FONTPROVIDER_NONE, NULL, 1);

    ASS_Track *track = ass_read_file(lib, "task_support/hit_fixture.ass", NULL);
    if (!track) {
        ass_renderer_done(renderer);
        ass_library_done(lib);
        return 6;
    }

    ASS_HitSnapshot *snap = ass_render_hit_snapshot(renderer, track, 1000);
    if (!snap) {
        ass_free_track(track);
        ass_renderer_done(renderer);
        ass_library_done(lib);
        return 7;
    }

    unsigned char *pixels = malloc((size_t) WIDTH * HEIGHT);
    if (!pixels) {
        ass_hit_snapshot_free(snap);
        ass_free_track(track);
        ass_renderer_done(renderer);
        ass_library_done(lib);
        return 8;
    }
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            ASS_Hit hit;
            pixels[y * WIDTH + x] =
                ass_hit_snapshot_query(snap, x, y, &hit) ? 0xFF : 0x00;
        }
    }

    FILE *out = fopen(out_path, "wb");
    if (!out) {
        free(pixels);
        ass_hit_snapshot_free(snap);
        ass_free_track(track);
        ass_renderer_done(renderer);
        ass_library_done(lib);
        return 9;
    }
    fprintf(out, "P5\n%d %d\n255\n", WIDTH, HEIGHT);
    int ok = fwrite(pixels, 1, (size_t) WIDTH * HEIGHT, out) ==
             (size_t) WIDTH * HEIGHT;
    if (fclose(out))
        ok = 0;

    free(pixels);
    ass_hit_snapshot_free(snap);
    ass_free_track(track);
    ass_renderer_done(renderer);
    ass_library_done(lib);
    return ok ? 0 : 10;
}
