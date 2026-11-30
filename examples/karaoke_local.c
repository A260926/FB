/*
 * Local-plane karaoke example.
 *
 * Renders a rotated, two-color \kf karaoke line at the 500 ms timestamp
 * with ass_set_karaoke_local() enabled and composites the ASS_Image list
 * into a 640x360 binary (P6) PPM file given on the command line.
 *
 * Exit status is non-zero on any failure.
 */

#include "task_support/fixture.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 640
#define HEIGHT 360

static uint8_t canvas[HEIGHT][WIDTH][3];

static uint8_t channel(uint32_t color, int shift)
{
    return (uint8_t) (color >> shift);
}

// Composite one libass coverage image over the canvas (straight alpha).
static void blend_image(const ASS_Image *img)
{
    // ASS colors are RGBA; alpha 0 means fully opaque.
    double color_a = 1.0 - (double) (img->color & 0xFF) / 255.0;
    uint8_t cr = channel(img->color, 24);
    uint8_t cg = channel(img->color, 16);
    uint8_t cb = channel(img->color, 8);

    for (int y = 0; y < img->h; y++) {
        int dy = img->dst_y + y;
        if (dy < 0 || dy >= HEIGHT)
            continue;
        for (int x = 0; x < img->w; x++) {
            int dx = img->dst_x + x;
            if (dx < 0 || dx >= WIDTH)
                continue;
            double a = color_a * img->bitmap[y * img->stride + x] / 255.0;
            if (a <= 0.0)
                continue;
            double inv = 1.0 - a;
            uint8_t *px = canvas[dy][dx];
            px[0] = (uint8_t) (cr * a + px[0] * inv);
            px[1] = (uint8_t) (cg * a + px[1] * inv);
            px[2] = (uint8_t) (cb * a + px[2] * inv);
        }
    }
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s output.ppm\n", argv[0]);
        return 1;
    }

    ASS_Library *lib = ass_library_init();
    if (!lib)
        return 2;
    ASS_Renderer *renderer = make_renderer(lib);
    // Rotated \kf line; at 500 ms of a 1 s sweep both colors are visible.
    ASS_Track *track =
        make_track(lib, "{\\pos(320,180)\\frz35\\kf100}Karaoke");
    if (!renderer || !track)
        return 3;

    // Enable the local-plane split: the fill follows the rotated text.
    ass_set_karaoke_local(renderer, 1);

    int change = 0;
    ASS_Image *images = ass_render_frame(renderer, track, 500, &change);
    if (!images)
        return 4;

    // White background.
    memset(canvas, 255, sizeof(canvas));
    for (ASS_Image *img = images; img; img = img->next)
        blend_image(img);

    FILE *out = fopen(argv[1], "wb");
    if (!out) {
        perror("fopen");
        return 5;
    }
    if (fprintf(out, "P6\n%d %d\n255\n", WIDTH, HEIGHT) < 0 ||
        fwrite(canvas, 1, sizeof(canvas), out) != sizeof(canvas) ||
        fclose(out) != 0)
        return 6;

    ass_free_track(track);
    ass_renderer_done(renderer);
    ass_library_done(lib);
    return 0;
}
