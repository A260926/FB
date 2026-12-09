/* proof: renders a small proofing card through libdither and reports what the
 * dithered output is made of.
 *
 *   proof [outdir]
 *
 * For every patch it prints the input colour and how many pixels of each
 * palette colour the ditherer used; the dithered cards are also written as
 * binary PPM files into outdir (default: proof-out) so they can be viewed or
 * printed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#include "libdither.h"

#define PATCH 96
#define COLS 4

typedef struct { const char* name; int n; uint8_t c[16][3]; } Pal;
static const Pal PALS[] = {
    {"bw", 2, {{0,0,0},{255,255,255}}},
    {"rgb8", 8, {{0,0,0},{255,0,0},{0,255,0},{0,0,255},{255,255,0},{255,0,255},{0,255,255},{255,255,255}}},
    {"cga16", 16, {{0,0,0},{0,0,170},{0,170,0},{0,170,170},{170,0,0},{170,0,170},{170,85,0},{170,170,170},
                   {85,85,85},{85,85,255},{85,255,85},{85,255,255},{255,85,85},{255,85,255},{255,255,85},{255,255,255}}},
};

static const struct { const char* name; uint8_t r, g, b; } PATCHES[] = {
    {"black", 0, 0, 0}, {"gray 64", 64, 64, 64}, {"gray 128", 128, 128, 128}, {"gray 192", 192, 192, 192},
    {"paper", 250, 248, 240}, {"white", 255, 255, 255}, {"skin", 224, 172, 105}, {"sky", 90, 150, 220},
    {"olive", 128, 128, 0}, {"teal", 60, 160, 160}, {"rose", 220, 120, 140}, {"ink", 56, 60, 90},
};
#define NPATCH (int)(sizeof(PATCHES) / sizeof(PATCHES[0]))

static void write_ppm(const char* path, const Pal* p, const int* idx, int w, int h) {
    FILE* f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int i = 0; i < w * h; i++) {
        uint8_t px[3] = {0, 0, 0};
        if (idx[i] >= 0) memcpy(px, p->c[idx[i]], 3);
        fwrite(px, 1, 3, f);
    }
    fclose(f);
}

int main(int argc, char** argv) {
    const char* outdir = argc > 1 ? argv[1] : "proof-out";
    mkdir(outdir, 0755);
    int rows = (NPATCH + COLS - 1) / COLS, W = COLS * PATCH, H = rows * PATCH;

    ColorImage* card = ColorImage_new(W, H);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        int k = (y / PATCH) * COLS + x / PATCH;
        if (k >= NPATCH) k = NPATCH - 1;
        ColorImage_set_rgb(card, (size_t)(y * W + x), PATCHES[k].r, PATCHES[k].g, PATCHES[k].b, 255);
    }

    for (size_t pi = 0; pi < sizeof(PALS) / sizeof(PALS[0]); pi++) {
        const Pal* p = &PALS[pi];
        BytePalette* bp = BytePalette_new((size_t)p->n);
        for (int i = 0; i < p->n; i++) { ByteColor bc = {p->c[i][0], p->c[i][1], p->c[i][2], 255}; BytePalette_set(bp, (size_t)i, &bc); }
        CachedPalette* cp = CachedPalette_new();
        CachedPalette_from_BytePalette(cp, bp);
        BytePalette_free(bp);
        CachedPalette_update_cache(cp, LINEAR, NULL);
        ErrorDiffusionMatrix* m = get_floyd_steinberg_matrix();
        int* out = calloc((size_t)(W * H), sizeof(int));
        error_diffusion_dither_color(card, m, cp, true, out);

        printf("== palette %s (Floyd-Steinberg, serpentine)\n", p->name);
        for (int k = 0; k < NPATCH; k++) {
            long cnt[16] = {0};
            int px0 = (k % COLS) * PATCH, py0 = (k / COLS) * PATCH;
            for (int y = py0; y < py0 + PATCH; y++) for (int x = px0; x < px0 + PATCH; x++) {
                int i = out[y * W + x]; if (i >= 0 && i < p->n) cnt[i]++;
            }
            printf("  %-9s (%3d,%3d,%3d):", PATCHES[k].name, PATCHES[k].r, PATCHES[k].g, PATCHES[k].b);
            for (int i = 0; i < p->n; i++) if (cnt[i])
                printf(" #%02x%02x%02x %5.1f%%", p->c[i][0], p->c[i][1], p->c[i][2], 100.0 * cnt[i] / (PATCH * PATCH));
            printf("\n");
        }
        char path[512];
        snprintf(path, sizeof path, "%s/card-%s.ppm", outdir, p->name);
        write_ppm(path, p, out, W, H);
        free(out); ErrorDiffusionMatrix_free(m); CachedPalette_free(cp);
    }
    ColorImage_free(card);

    /* monochrome path: a long white receipt strip */
    int RW = 96, RH = 3072;
    DitherImage* strip = DitherImage_new(RW, RH);
    for (int y = 0; y < RH; y++) for (int x = 0; x < RW; x++) DitherImage_set_pixel_rgba(strip, x, y, 255, 255, 255, 255, true);
    ErrorDiffusionMatrix* m = get_floyd_steinberg_matrix();
    uint8_t* mono = calloc((size_t)(RW * RH), 1);
    error_diffusion_dither(strip, m, true, 0.0, mono);
    long dots = 0;
    for (int i = 0; i < RW * RH; i++) if (mono[i] != 0xff) dots++;
    printf("== mono receipt %dx%d, all-white input: %ld non-white pixels\n", RW, RH, dots);
    free(mono); ErrorDiffusionMatrix_free(m); DitherImage_free(strip);
    return 0;
}
