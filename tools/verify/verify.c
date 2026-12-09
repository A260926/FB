/* verify: acceptance tests + benchmark for libdither error-diffusion fixes.
 *
 *   verify accuracy   - flat-patch perceived-average tests (palettes x matrices x serpentine x modes)
 *   verify monogray   - gray sweep through the mono ditherer
 *   verify white      - all-white mono strips must not produce black pixels
 *   verify exact      - palette colors pass through unchanged; transparency preserved
 *   verify oog        - out-of-gamut flat colors: local vs global average within 3% FS
 *   verify bench [W H]- memory / CPU benchmark, photo-like image -> 16 color palette
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <sys/resource.h>
#include <time.h>
#include "libdither.h"

/* ---------------- sRGB <-> linear helpers (reference, double precision) ---------------- */
static double srgb_decode(double c) {
    if (c <= 0.04045) return c / 12.92;
    return pow((c + 0.055) / 1.055, 2.4);
}
static double srgb_encode(double c) {
    if (c <= 0.0031308) return 12.92 * c;
    return 1.055 * pow(c, 1.0 / 2.4) - 0.055;
}

/* ---------------- palettes ---------------- */
typedef struct { const char* name; int n; uint8_t c[16][3]; } Pal;
static const Pal PALS[] = {
    {"bw", 2, {{0,0,0},{255,255,255}}},
    {"gray4", 4, {{0,0,0},{85,85,85},{170,170,170},{255,255,255}}},
    {"rgb8", 8, {{0,0,0},{255,0,0},{0,255,0},{0,0,255},{255,255,0},{255,0,255},{0,255,255},{255,255,255}}},
    {"cga16", 16, {{0,0,0},{0,0,170},{0,170,0},{0,170,170},{170,0,0},{170,0,170},{170,85,0},{170,170,170},
                   {85,85,85},{85,85,255},{85,255,85},{85,255,255},{255,85,85},{255,85,255},{255,255,85},{255,255,255}}},
};
#define NPAL (int)(sizeof(PALS)/sizeof(PALS[0]))

static BytePalette* make_bytepal(const Pal* p) {
    BytePalette* bp = BytePalette_new((size_t)p->n);
    for (int i = 0; i < p->n; i++) {
        ByteColor bc = {p->c[i][0], p->c[i][1], p->c[i][2], 255};
        BytePalette_set(bp, (size_t)i, &bc);
    }
    return bp;
}

/* ---------------- matrices ---------------- */
typedef ErrorDiffusionMatrix* (*MatFn)(void);
static const struct { const char* name; MatFn fn; } MATS[] = {
    {"xot", get_xot_matrix}, {"diagonal", get_diagonal_matrix},
    {"floyd-steinberg", get_floyd_steinberg_matrix}, {"shiaufan3", get_shiaufan3_matrix},
    {"shiaufan2", get_shiaufan2_matrix}, {"shiaufan1", get_shiaufan1_matrix},
    {"stucki", get_stucki_matrix}, {"diffusion-1d", get_diffusion_1d_matrix},
    {"diffusion-2d", get_diffusion_2d_matrix}, {"fake-fs", get_fake_floyd_steinberg_matrix},
    {"jarvis-judice-ninke", get_jarvis_judice_ninke_matrix}, {"atkinson", get_atkinson_matrix},
    {"burkes", get_burkes_matrix}, {"sierra3", get_sierra_3_matrix},
    {"sierra-2row", get_sierra_2row_matrix}, {"sierra-lite", get_sierra_lite_matrix},
    {"steve-pigeon", get_steve_pigeon_matrix}, {"robert-kist", get_robert_kist_matrix},
    {"stevenson-arce", get_stevenson_arce_matrix},
};
#define NMAT (int)(sizeof(MATS)/sizeof(MATS[0]))

/* ---------------- modes (all except LAB) ---------------- */
static const struct { const char* name; enum ColorComparisonMode mode; } MODES[] = {
    {"luminance", LUMINANCE}, {"srgb", SRGB}, {"linear", LINEAR}, {"hsv", HSV},
    {"srgb-ccir", SRGB_CCIR}, {"linear-ccir", LINEAR_CCIR}, {"tetrapal", TETRAPAL},
};
#define NMODE (int)(sizeof(MODES)/sizeof(MODES[0]))

/* ---------------- convex hull containment in linear RGB ---------------- */
static void lin_of(const Pal* p, int i, double out[3]) {
    for (int c = 0; c < 3; c++) out[c] = srgb_decode(p->c[i][c] / 255.0);
}
/* barycentric test: is p inside tetrahedron a,b,c,d? (Carathéodory: p is in the convex hull
 * of a 3D point set iff it is inside some tetrahedron/triangle/segment/point of the set) */
static int in_tetra(const double p[3], const double a[3], const double b[3],
                    const double c[3], const double d[3]) {
    double m[3][3] = {{b[0]-a[0], c[0]-a[0], d[0]-a[0]},
                      {b[1]-a[1], c[1]-a[1], d[1]-a[1]},
                      {b[2]-a[2], c[2]-a[2], d[2]-a[2]}};
    double det = m[0][0]*(m[1][1]*m[2][2]-m[1][2]*m[2][1]) - m[0][1]*(m[1][0]*m[2][2]-m[1][2]*m[2][0])
               + m[0][2]*(m[1][0]*m[2][1]-m[1][1]*m[2][0]);
    if (fabs(det) < 1e-12) return 0; /* degenerate: covered by lower-dim tests */
    double rhs[3] = {p[0]-a[0], p[1]-a[1], p[2]-a[2]};
    double l1 = (rhs[0]*(m[1][1]*m[2][2]-m[1][2]*m[2][1]) - m[0][1]*(rhs[1]*m[2][2]-m[1][2]*rhs[2])
               + m[0][2]*(rhs[1]*m[2][1]-m[1][1]*rhs[2])) / det;
    double l2 = (m[0][0]*(rhs[1]*m[2][2]-m[1][2]*rhs[2]) - rhs[0]*(m[1][0]*m[2][2]-m[1][2]*m[2][0])
               + m[0][2]*(m[1][0]*rhs[2]-rhs[1]*m[2][0])) / det;
    double l3 = (m[0][0]*(m[1][1]*rhs[2]-rhs[1]*m[2][1]) - m[0][1]*(m[1][0]*rhs[2]-rhs[1]*m[2][0])
               + rhs[0]*(m[1][0]*m[2][1]-m[1][1]*m[2][0])) / det;
    const double eps = 1e-9;
    return l1 >= -eps && l2 >= -eps && l3 >= -eps && l1 + l2 + l3 <= 1.0 + eps;
}
static int in_triangle(const double p[3], const double a[3], const double b[3], const double c[3]) {
    double u[3] = {b[0]-a[0], b[1]-a[1], b[2]-a[2]};
    double v[3] = {c[0]-a[0], c[1]-a[1], c[2]-a[2]};
    double n[3] = {u[1]*v[2]-u[2]*v[1], u[2]*v[0]-u[0]*v[2], u[0]*v[1]-u[1]*v[0]};
    double nn = n[0]*n[0]+n[1]*n[1]+n[2]*n[2];
    if (nn < 1e-24) return 0; /* degenerate: covered by segment tests */
    double w[3] = {p[0]-a[0], p[1]-a[1], p[2]-a[2]};
    if (fabs(w[0]*n[0]+w[1]*n[1]+w[2]*n[2]) > 1e-9 * sqrt(nn)) return 0; /* off the plane */
    double uu = u[0]*u[0]+u[1]*u[1]+u[2]*u[2], uv = u[0]*v[0]+u[1]*v[1]+u[2]*v[2];
    double vv = v[0]*v[0]+v[1]*v[1]+v[2]*v[2], wu = w[0]*u[0]+w[1]*u[1]+w[2]*u[2];
    double wv = w[0]*v[0]+w[1]*v[1]+w[2]*v[2];
    double den = uv*uv - uu*vv;
    double s = (uv*wv - vv*wu) / den, t = (uv*wu - uu*wv) / den;
    const double eps = 1e-9;
    return s >= -eps && t >= -eps && s + t <= 1.0 + eps;
}
static int in_segment(const double p[3], const double a[3], const double b[3]) {
    double u[3] = {b[0]-a[0], b[1]-a[1], b[2]-a[2]};
    double uu = u[0]*u[0]+u[1]*u[1]+u[2]*u[2];
    if (uu < 1e-24) return 0;
    double t = ((p[0]-a[0])*u[0] + (p[1]-a[1])*u[1] + (p[2]-a[2])*u[2]) / uu;
    if (t < -1e-9 || t > 1.0 + 1e-9) return 0;
    double q[3] = {a[0]+t*u[0], a[1]+t*u[1], a[2]+t*u[2]};
    double d2 = (p[0]-q[0])*(p[0]-q[0]) + (p[1]-q[1])*(p[1]-q[1]) + (p[2]-q[2])*(p[2]-q[2]);
    return d2 < 1e-12;
}
static int in_hull(const double pal[][3], int n, const double pt[3]) {
    for (int i = 0; i < n; i++) {
        double d2 = 0;
        for (int c = 0; c < 3; c++) d2 += (pt[c]-pal[i][c])*(pt[c]-pal[i][c]);
        if (d2 < 1e-12) return 1;
    }
    for (int i = 0; i < n; i++) for (int j = i+1; j < n; j++)
        if (in_segment(pt, pal[i], pal[j])) return 1;
    for (int i = 0; i < n; i++) for (int j = i+1; j < n; j++) for (int k = j+1; k < n; k++)
        if (in_triangle(pt, pal[i], pal[j], pal[k])) return 1;
    for (int i = 0; i < n; i++) for (int j = i+1; j < n; j++) for (int k = j+1; k < n; k++)
        for (int l = k+1; l < n; l++)
            if (in_tetra(pt, pal[i], pal[j], pal[k], pal[l])) return 1;
    return 0;
}

/* deterministic rng */
static uint32_t rng_state = 0x12345678u;
static uint32_t xr(void) {
    rng_state ^= rng_state << 13; rng_state ^= rng_state >> 17; rng_state ^= rng_state << 5;
    return rng_state;
}

#define PATCH 96

/* dither one flat patch via color path; returns max per-channel perceived error (in 8-bit levels) */
static double patch_error(const Pal* p, CachedPalette* cp, ErrorDiffusionMatrix* m, bool serp,
                          uint8_t r, uint8_t g, uint8_t b) {
    ColorImage* img = ColorImage_new(PATCH, PATCH);
    for (int i = 0; i < PATCH * PATCH; i++) ColorImage_set_rgb(img, (size_t)i, r, g, b, 255);
    int* out = calloc((size_t)(PATCH * PATCH), sizeof(int));
    error_diffusion_dither_color(img, m, cp, serp, out);
    double sum[3] = {0, 0, 0};
    for (int i = 0; i < PATCH * PATCH; i++) {
        int idx = out[i];
        if (idx < 0 || idx >= p->n) { printf("FATAL: bad index %d\n", idx); exit(2); }
        for (int c = 0; c < 3; c++) sum[c] += srgb_decode(p->c[idx][c] / 255.0);
    }
    uint8_t ob[3] = {r, g, b};
    double worst = 0;
    for (int c = 0; c < 3; c++) {
        double lvl = srgb_encode(sum[c] / (PATCH * PATCH)) * 255.0;
        double d = fabs(lvl - ob[c]);
        if (d > worst) worst = d;
    }
    free(out); ColorImage_free(img);
    return worst;
}

static int test_accuracy(void) {
    int fails = 0, checks = 0, skipped = 0;
    double global_worst = 0;
    for (int pi = 0; pi < NPAL; pi++) {
        const Pal* p = &PALS[pi];
        double linpal[16][3];
        for (int i = 0; i < p->n; i++) lin_of(p, i, linpal[i]);
        /* build test color list */
        uint8_t cols[512][3]; int nc = 0;
        for (int v = 0; v < 256; v += 8) { cols[nc][0]=cols[nc][1]=cols[nc][2]=(uint8_t)v; nc++; }
        int extra[][3] = {{64,64,64},{72,72,72},{128,128,128},{250,250,250},{254,254,254},
                          {250,248,240},{224,172,105},{90,150,220},{128,128,0},{60,160,160},
                          {220,120,140},{56,60,90},{187,187,187},{144,144,144}};
        for (size_t e = 0; e < sizeof(extra)/sizeof(extra[0]); e++) {
            cols[nc][0]=(uint8_t)extra[e][0]; cols[nc][1]=(uint8_t)extra[e][1]; cols[nc][2]=(uint8_t)extra[e][2]; nc++;
        }
        rng_state = 0xC0FFEEu + (uint32_t)pi;
        for (int r = 0; r < 24; r++) {
            cols[nc][0]=(uint8_t)(xr()%256); cols[nc][1]=(uint8_t)(xr()%256); cols[nc][2]=(uint8_t)(xr()%256); nc++;
        }
        /* filter: in-hull only */
        uint8_t incl[512][3]; int ni = 0;
        for (int i = 0; i < nc; i++) {
            double pt[3] = {srgb_decode(cols[i][0]/255.0), srgb_decode(cols[i][1]/255.0), srgb_decode(cols[i][2]/255.0)};
            if (in_hull(linpal, p->n, pt)) { memcpy(incl[ni], cols[i], 3); ni++; }
            else skipped++;
        }
        BytePalette* bp = make_bytepal(p);
        for (int mi = 0; mi < NMODE; mi++) {
            CachedPalette* cp = CachedPalette_new();
            CachedPalette_from_BytePalette(cp, bp);
            CachedPalette_update_cache(cp, MODES[mi].mode, NULL);
            for (int ti = 0; ti < NMAT; ti++) {
                ErrorDiffusionMatrix* m = MATS[ti].fn();
                for (int s = 0; s < 2; s++) {
                    double worst = 0; int wi = 0;
                    for (int i = 0; i < ni; i++) {
                        double d = patch_error(p, cp, m, s != 0, incl[i][0], incl[i][1], incl[i][2]);
                        checks++;
                        if (d > worst) { worst = d; wi = i; }
                    }
                    if (worst > 1.0) {
                        fails++;
                        printf("FAIL %-6s %-10s %-18s serp=%d worst=%.3f levels at (%d,%d,%d)\n",
                               p->name, MODES[mi].name, MATS[ti].name, s, worst,
                               incl[wi][0], incl[wi][1], incl[wi][2]);
                    }
                    if (worst > global_worst) global_worst = worst;
                }
                ErrorDiffusionMatrix_free(m);
            }
            CachedPalette_free(cp);
        }
        BytePalette_free(bp);
        printf("palette %-6s: %d in-gamut colors tested (%d out-of-gamut skipped)\n", p->name, ni, skipped);
    }
    printf("accuracy: %d checks, %d failures, worst=%.3f levels (limit 1.0)\n", checks, fails, global_worst);
    return fails ? 1 : 0;
}

/* mono path: gray sweep through DitherImage */
static int test_mono_gray(void) {
    int fails = 0;
    ErrorDiffusionMatrix* m = get_floyd_steinberg_matrix();
    for (int v = 1; v < 255; v++) {
        DitherImage* img = DitherImage_new(64, 64);
        for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++)
            DitherImage_set_pixel_rgba(img, x, y, v, v, v, 255, true);
        uint8_t* out = calloc(64 * 64, 1);
        error_diffusion_dither(img, m, true, 0.0, out);
        double sum = 0;
        for (int i = 0; i < 64 * 64; i++) sum += srgb_decode(out[i] / 255.0);
        double lvl = srgb_encode(sum / (64.0 * 64.0)) * 255.0;
        if (fabs(lvl - v) > 1.0) { fails++; printf("FAIL mono gray %d -> perceived %.3f\n", v, lvl); }
        free(out); DitherImage_free(img);
    }
    ErrorDiffusionMatrix_free(m);
    printf("mono gray sweep: %s\n", fails ? "FAILURES" : "all within 1 level");
    return fails ? 1 : 0;
}

static int test_white(void) {
    int fails = 0;
    struct { int w, h; } sizes[] = {{96, 3072}, {384, 16384}, {97, 5003}};
    for (int mi = 0; mi < NMAT; mi++) {
        ErrorDiffusionMatrix* m = MATS[mi].fn();
        for (int s = 0; s < 2; s++) {
            for (size_t zi = 0; zi < sizeof(sizes)/sizeof(sizes[0]); zi++) {
                int W = sizes[zi].w, H = sizes[zi].h;
                DitherImage* img = DitherImage_new(W, H);
                for (int y = 0; y < H; y++) for (int x = 0; x < W; x++)
                    DitherImage_set_pixel_rgba(img, x, y, 255, 255, 255, 255, true);
                uint8_t* out = calloc((size_t)(W * H), 1);
                error_diffusion_dither(img, m, s != 0, 0.0, out);
                long dots = 0;
                for (int i = 0; i < W * H; i++) if (out[i] != 0xff) dots++;
                if (dots) { fails++; printf("FAIL white %dx%d %s serp=%d: %ld non-white\n", W, H, MATS[mi].name, s, dots); }
                free(out); DitherImage_free(img);
            }
        }
        ErrorDiffusionMatrix_free(m);
    }
    /* also: white through the color path with bw palette */
    const Pal* p = &PALS[0];
    BytePalette* bp = make_bytepal(p);
    CachedPalette* cp = CachedPalette_new();
    CachedPalette_from_BytePalette(cp, bp);
    CachedPalette_update_cache(cp, LINEAR, NULL);
    ErrorDiffusionMatrix* m = get_floyd_steinberg_matrix();
    ColorImage* img = ColorImage_new(128, 8192);
    for (int i = 0; i < 128 * 8192; i++) ColorImage_set_rgb(img, (size_t)i, 255, 255, 255, 255);
    int* out = calloc((size_t)(128 * 8192), sizeof(int));
    error_diffusion_dither_color(img, m, cp, true, out);
    long dots = 0;
    for (int i = 0; i < 128 * 8192; i++) if (out[i] != 1) dots++;
    if (dots) { fails++; printf("FAIL white color-path: %ld non-white\n", dots); }
    printf("white: %s\n", fails ? "FAILURES" : "no black dots");
    free(out); ColorImage_free(img); ErrorDiffusionMatrix_free(m); CachedPalette_free(cp); BytePalette_free(bp);
    return fails ? 1 : 0;
}

static int test_exact(void) {
    int fails = 0;
    ErrorDiffusionMatrix* m = get_floyd_steinberg_matrix();
    for (int pi = 0; pi < NPAL; pi++) {
        const Pal* p = &PALS[pi];
        BytePalette* bp = make_bytepal(p);
        CachedPalette* cp = CachedPalette_new();
        CachedPalette_from_BytePalette(cp, bp);
        CachedPalette_update_cache(cp, LINEAR, NULL);
        /* each palette color as a flat image */
        for (int i = 0; i < p->n; i++) {
            ColorImage* img = ColorImage_new(32, 32);
            for (int k = 0; k < 32 * 32; k++)
                ColorImage_set_rgb(img, (size_t)k, p->c[i][0], p->c[i][1], p->c[i][2], 255);
            int* out = calloc(32 * 32, sizeof(int));
            error_diffusion_dither_color(img, m, cp, true, out);
            for (int k = 0; k < 32 * 32; k++)
                if (out[k] != i) { fails++; printf("FAIL exact %s color %d: px %d -> %d\n", p->name, i, k, out[k]); break; }
            free(out); ColorImage_free(img);
        }
        /* mixed image: horizontal stripes of each palette color + a transparent stripe */
        int W = 64, H = 8 * (p->n + 1);
        ColorImage* img = ColorImage_new(W, H);
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            int stripe = y / 8;
            if (stripe >= p->n) ColorImage_set_rgb(img, (size_t)(y * W + x), 10, 20, 30, 0);
            else ColorImage_set_rgb(img, (size_t)(y * W + x), p->c[stripe][0], p->c[stripe][1], p->c[stripe][2], 255);
        }
        int* out = calloc((size_t)(W * H), sizeof(int));
        error_diffusion_dither_color(img, m, cp, true, out);
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            int stripe = y / 8, o = out[y * W + x];
            if (stripe >= p->n) { if (o != -1) { fails++; printf("FAIL transparency %s at %d,%d: %d\n", p->name, x, y, o); } }
            else if (o != stripe) { fails++; printf("FAIL mixed %s stripe %d at %d,%d: %d\n", p->name, stripe, x, y, o); }
        }
        free(out); ColorImage_free(img);
        CachedPalette_free(cp); BytePalette_free(bp);
    }
    /* mono transparency convention: 128 */
    {
        DitherImage* img = DitherImage_new(16, 16);
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++)
            DitherImage_set_pixel_rgba(img, x, y, 255, 255, 255, (x < 8) ? 255 : 0, true);
        uint8_t* out = calloc(16 * 16, 1);
        error_diffusion_dither(img, m, true, 0.0, out);
        for (int y = 0; y < 16; y++) for (int x = 8; x < 16; x++)
            if (out[y * 16 + x] != 128) { fails++; printf("FAIL mono transparency at %d,%d: %d\n", x, y, out[y*16+x]); }
        free(out); DitherImage_free(img);
    }
    ErrorDiffusionMatrix_free(m);
    printf("exact: %s\n", fails ? "FAILURES" : "palette colors & transparency preserved");
    return fails ? 1 : 0;
}

static int test_oog(void) {
    /* out-of-gamut flat colors on cga16: local 24x24 block luminance vs global within 3% FS */
    const Pal* p = &PALS[3];
    uint8_t cols[][3] = {{255,0,0},{0,0,90},{0,255,0},{255,180,0},{120,0,200}};
    int fails = 0;
    BytePalette* bp = make_bytepal(p);
    CachedPalette* cp = CachedPalette_new();
    CachedPalette_from_BytePalette(cp, bp);
    CachedPalette_update_cache(cp, LINEAR, NULL);
    ErrorDiffusionMatrix* m = get_floyd_steinberg_matrix();
    double lin[16][3];
    for (int i = 0; i < p->n; i++) lin_of(p, i, lin[i]);
    for (size_t ci = 0; ci < sizeof(cols)/sizeof(cols[0]); ci++) {
        int W = 192, H = 192;
        ColorImage* img = ColorImage_new(W, H);
        for (int i = 0; i < W * H; i++) ColorImage_set_rgb(img, (size_t)i, cols[ci][0], cols[ci][1], cols[ci][2], 255);
        int* out = calloc((size_t)(W * H), sizeof(int));
        error_diffusion_dither_color(img, m, cp, true, out);
        double glob = 0;
        for (int i = 0; i < W * H; i++) {
            double* L = lin[out[i]];
            glob += 0.2126 * L[0] + 0.7152 * L[1] + 0.0722 * L[2];
        }
        glob /= (W * H);
        double worst = 0;
        for (int by = 0; by < H; by += 24) for (int bx = 0; bx < W; bx += 24) {
            double s = 0;
            for (int y = by; y < by + 24; y++) for (int x = bx; x < bx + 24; x++) {
                double* L = lin[out[y * W + x]];
                s += 0.2126 * L[0] + 0.7152 * L[1] + 0.0722 * L[2];
            }
            s /= (24 * 24);
            if (fabs(s - glob) > worst) worst = fabs(s - glob);
        }
        printf("oog (%3d,%3d,%3d): global=%.4f worst local deviation=%.4f (limit 0.03) %s\n",
               cols[ci][0], cols[ci][1], cols[ci][2], glob, worst, worst > 0.03 ? "FAIL" : "ok");
        if (worst > 0.03) fails++;
        free(out); ColorImage_free(img);
    }
    ErrorDiffusionMatrix_free(m); CachedPalette_free(cp); BytePalette_free(bp);
    printf("oog: %s\n", fails ? "FAILURES" : "uniform");
    return fails ? 1 : 0;
}

/* ---------------- benchmark ---------------- */
static double rss_now(void) {
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
#if defined(__APPLE__)
    return (double)ru.ru_maxrss / (1024.0 * 1024.0); /* bytes on macOS */
#else
    return (double)ru.ru_maxrss / 1024.0;            /* KB on Linux */
#endif
}
static double cpu_now(void) {
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    return ru.ru_utime.tv_sec + ru.ru_utime.tv_usec / 1e6 + ru.ru_stime.tv_sec + ru.ru_stime.tv_usec / 1e6;
}

static int bench(int W, int H) {
    const Pal* p = &PALS[3]; /* cga16 */
    double rss0 = rss_now();
    ColorImage* img = ColorImage_new(W, H);
    rng_state = 0xBEE5u;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        uint32_t h = xr();
        int r = (int)(128 + 90 * sin(x * 0.011) + 55 * cos(y * 0.017) + (int)(h % 41) - 20);
        int g = (int)(120 + 80 * sin((x + y) * 0.009) + 50 * cos(x * 0.021) + (int)((h >> 8) % 37) - 18);
        int b = (int)(110 + 70 * cos(y * 0.013) + 60 * sin((x - y) * 0.007) + (int)((h >> 16) % 43) - 21);
        if (r < 0) r = 0; if (r > 255) r = 255;
        if (g < 0) g = 0; if (g > 255) g = 255;
        if (b < 0) b = 0; if (b > 255) b = 255;
        ColorImage_set_rgb(img, (size_t)(y * W + x), (uint8_t)r, (uint8_t)g, (uint8_t)b, 255);
    }
    BytePalette* bp = make_bytepal(p);
    CachedPalette* cp = CachedPalette_new();
    CachedPalette_from_BytePalette(cp, bp);
    CachedPalette_update_cache(cp, LINEAR, NULL);
    ErrorDiffusionMatrix* m = get_floyd_steinberg_matrix();
    int* out = calloc((size_t)(W * H), sizeof(int));
    memset(out, 0, (size_t)(W * H) * sizeof(int)); /* commit pages before measuring */
    double rss1 = rss_now();
    double t0 = cpu_now();
    error_diffusion_dither_color(img, m, cp, true, out);
    double t1 = cpu_now();
    double rss2 = rss_now();
    /* touch output so it counts */
    long s = 0; for (int i = 0; i < W * H; i += 4096) s += out[i];
    printf("bench %dx%d (%s, LINEAR, FS serpentine)\n", W, H, p->name);
    printf("  image+palette setup rss: %8.1f MB\n", rss1 - rss0);
    printf("  dither extra rss:        %8.1f MB\n", rss2 - rss1);
    printf("  process peak rss:        %8.1f MB\n", rss2);
    printf("  dither cpu time:         %8.3f s  (checksum %ld)\n", t1 - t0, s);
    free(out); ErrorDiffusionMatrix_free(m); CachedPalette_free(cp); BytePalette_free(bp); ColorImage_free(img);
    return 0;
}

int main(int argc, char** argv) {
    const char* mode = argc > 1 ? argv[1] : "all";
    int rc = 0;
    if (!strcmp(mode, "accuracy")) rc |= test_accuracy();
    else if (!strcmp(mode, "monogray")) rc |= test_mono_gray();
    else if (!strcmp(mode, "white")) rc |= test_white();
    else if (!strcmp(mode, "exact")) rc |= test_exact();
    else if (!strcmp(mode, "oog")) rc |= test_oog();
    else if (!strcmp(mode, "bench")) {
        int W = argc > 2 ? atoi(argv[2]) : 3000;
        int H = argc > 3 ? atoi(argv[3]) : 2000;
        rc |= bench(W, H);
    } else {
        rc |= test_accuracy();
        rc |= test_mono_gray();
        rc |= test_white();
        rc |= test_exact();
        rc |= test_oog();
    }
    return rc;
}
