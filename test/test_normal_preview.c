/* test/test_normal_preview.c

   Tests for bcdec_normal_preview.h - the BC5 normal preview entry point.

   Known tangent-space directions are generated from two endpoints and
   different compression indices; every pixel is then verified as a full
   3-component preview-space direction (never just the two decoded
   channels), including mirrored TBN frames, reversed tangents and sixteen
   different directions in one block.

   Build (from the repository root):
     cc -std=c11 -Wall -Wextra test/test_normal_preview.c -lm -o test_normal_preview

   Uses only C and the math library.
*/

#include <math.h>
#include <stdio.h>
#include <string.h>

#define BCDEC_BC4BC5_PRECISE
#define BCDEC_IMPLEMENTATION
#include "../bcdec.h"
#define BCDEC_NORMAL_PREVIEW_IMPLEMENTATION
#include "../bcdec_normal_preview.h"

static int g_checks = 0;
static int g_failures = 0;

static void check_true(int cond, const char* what) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        printf("FAIL: %s\n", what);
    }
}

static void check_float(float got, float want, float tol, const char* what) {
    ++g_checks;
    if (!(fabsf(got - want) <= tol)) {
        ++g_failures;
        printf("FAIL: %s: got %.7g want %.7g\n", what, (double)got, (double)want);
    }
}

static void check_vec3(const float* got, const float* want, float tol, const char* what) {
    ++g_checks;
    if (!(fabsf(got[0] - want[0]) <= tol &&
          fabsf(got[1] - want[1]) <= tol &&
          fabsf(got[2] - want[2]) <= tol)) {
        ++g_failures;
        printf("FAIL: %s: got (%.6f, %.6f, %.6f) want (%.6f, %.6f, %.6f)\n",
               what, (double)got[0], (double)got[1], (double)got[2],
               (double)want[0], (double)want[1], (double)want[2]);
    }
}

static void check_unit(const float* v, const char* what) {
    float len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    check_float(len, 1.0f, 1e-4f, what);
}

static void check_finite3(const float* v, const char* what) {
    check_true(isfinite(v[0]) && isfinite(v[1]) && isfinite(v[2]), what);
}

static const float N_Z[3]     = {  0.0f, 0.0f, 1.0f };
static const float T_X[3]     = {  1.0f, 0.0f, 0.0f };
static const float T_NEG_X[3] = { -1.0f, 0.0f, 0.0f };
static const float ZERO3[3]   = {  0.0f, 0.0f, 0.0f };

/* ------------------------------------------------------------------ */
/* reference machinery (independent implementations of the spec)       */
/* ------------------------------------------------------------------ */

/* packs one BC4 block from two endpoints and sixteen 3-bit indices */
static void encode_bc4(unsigned char* dst, int end0, int end1, const unsigned char* indices) {
    unsigned long long bits = 0;
    int i;
    dst[0] = (unsigned char)end0;
    dst[1] = (unsigned char)end1;
    for (i = 0; i < 16; ++i) {
        bits |= (unsigned long long)(indices[i] & 7u) << (3 * i);
    }
    for (i = 0; i < 6; ++i) {
        dst[2 + i] = (unsigned char)(bits & 0xFFu);
        bits >>= 8;
    }
}

/* independent reference: the 8 selectable values of one BC4 channel */
static void ref_channel_values(int end0, int end1, int isSigned, float* values) {
    if (isSigned) {
        int s0 = (signed char)(unsigned char)end0;
        int s1 = (signed char)(unsigned char)end1;
        if (s0 < -127) s0 = -127;
        if (s1 < -127) s1 = -127;
        values[0] = s0 / 127.0f;
        values[1] = s1 / 127.0f;
    } else {
        values[0] = (end0 & 0xFF) / 255.0f;
        values[1] = (end1 & 0xFF) / 255.0f;
    }
    if (values[0] > values[1]) {
        values[2] = (6.0f * values[0] + values[1]) / 7.0f;
        values[3] = (5.0f * values[0] + 2.0f * values[1]) / 7.0f;
        values[4] = (4.0f * values[0] + 3.0f * values[1]) / 7.0f;
        values[5] = (3.0f * values[0] + 4.0f * values[1]) / 7.0f;
        values[6] = (2.0f * values[0] + 5.0f * values[1]) / 7.0f;
        values[7] = (values[0] + 6.0f * values[1]) / 7.0f;
    } else {
        values[2] = (4.0f * values[0] + values[1]) / 5.0f;
        values[3] = (3.0f * values[0] + 2.0f * values[1]) / 5.0f;
        values[4] = (2.0f * values[0] + 3.0f * values[1]) / 5.0f;
        values[5] = (values[0] + 4.0f * values[1]) / 5.0f;
        values[6] = isSigned ? -1.0f : 0.0f;
        values[7] = 1.0f;
    }
}

/* independent reference: tangent-space normal of one pixel, Z rebuilt */
static void ref_tangent_normal(int x0, int x1, const unsigned char* xidx,
                               int y0, int y1, const unsigned char* yidx,
                               int isSigned, int pixel, float* out) {
    float vx[8], vy[8];
    float x, y, d2;
    ref_channel_values(x0, x1, isSigned, vx);
    ref_channel_values(y0, y1, isSigned, vy);
    x = vx[xidx[pixel] & 7u];
    y = vy[yidx[pixel] & 7u];
    if (!isSigned) {
        x = x * 2.0f - 1.0f;
        y = y * 2.0f - 1.0f;
    }
    d2 = x * x + y * y;
    if (d2 > 1.0f) {
        float s = 1.0f / sqrtf(d2);
        x *= s;
        y *= s;
        out[2] = 0.0f;
    } else {
        out[2] = sqrtf(1.0f - d2);
    }
    out[0] = x;
    out[1] = y;
}

/* independent reference: tangent frame -> preview space (valid frames only) */
static void ref_transform(const bcdec_np_frame* f, const float* tn, float* out) {
    float n[3], t[3], b[3];
    float nl, dt, tl, hs, dl;
    int k;
    nl = sqrtf(f->normal[0] * f->normal[0] + f->normal[1] * f->normal[1] + f->normal[2] * f->normal[2]);
    for (k = 0; k < 3; ++k) n[k] = f->normal[k] / nl;
    dt = n[0] * f->tangent[0] + n[1] * f->tangent[1] + n[2] * f->tangent[2];
    for (k = 0; k < 3; ++k) t[k] = f->tangent[k] - n[k] * dt;
    tl = sqrtf(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
    for (k = 0; k < 3; ++k) t[k] /= tl;
    hs = (f->handedness >= 0.0f) ? 1.0f : -1.0f;
    b[0] = hs * (n[1] * t[2] - n[2] * t[1]);
    b[1] = hs * (n[2] * t[0] - n[0] * t[2]);
    b[2] = hs * (n[0] * t[1] - n[1] * t[0]);
    for (k = 0; k < 3; ++k) out[k] = t[k] * tn[0] + b[k] * tn[1] + n[k] * tn[2];
    dl = sqrtf(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    for (k = 0; k < 3; ++k) out[k] /= dl;
}

/* ------------------------------------------------------------------ */
/* test block helper                                                   */
/* ------------------------------------------------------------------ */

typedef struct test_block {
    unsigned char data[16];
    int x0, x1, y0, y1;
    unsigned char xidx[16], yidx[16];
    int isSigned;
} test_block;

static void test_block_init(test_block* tb, int x0, int x1, int y0, int y1, int isSigned) {
    memset(tb, 0, sizeof(*tb));
    tb->x0 = x0;
    tb->x1 = x1;
    tb->y0 = y0;
    tb->y1 = y1;
    tb->isSigned = isSigned;
}

static void test_block_seal(test_block* tb) {
    encode_bc4(tb->data, tb->x0, tb->x1, tb->xidx);
    encode_bc4(tb->data + 8, tb->y0, tb->y1, tb->yidx);
}

/* expected preview direction of one pixel with a valid frame */
static void test_block_expect(const test_block* tb, const bcdec_np_frame* f, int pixel, float* out) {
    float tn[3];
    ref_tangent_normal(tb->x0, tb->x1, tb->xidx, tb->y0, tb->y1, tb->yidx, tb->isSigned, pixel, tn);
    ref_transform(f, tn, out);
}

static void fill_frames(bcdec_np_frame* frames, const float* n, const float* t, float h) {
    int i;
    for (i = 0; i < 16; ++i) {
        frames[i].normal[0] = n[0];
        frames[i].normal[1] = n[1];
        frames[i].normal[2] = n[2];
        frames[i].tangent[0] = t[0];
        frames[i].tangent[1] = t[1];
        frames[i].tangent[2] = t[2];
        frames[i].handedness = h;
    }
}

/* ------------------------------------------------------------------ */
/* tests                                                               */
/* ------------------------------------------------------------------ */

/* the preview shares bcdec_bc5_float: sanity-check the two decoded
   channels directly; every other test verifies 3-component directions */
static void test_shared_decode_channels(void) {
    test_block tb;
    float xy[4][8];
    float vx[8], vy[8];
    int i;

    test_block_init(&tb, 127, -127, 30, -45, 1);
    for (i = 0; i < 16; ++i) {
        tb.xidx[i] = (unsigned char)(i & 7);
        tb.yidx[i] = (unsigned char)((i * 3) & 7);
    }
    test_block_seal(&tb);

    bcdec_bc5_float(tb.data, xy, 8, 1);
    ref_channel_values(127, -127, 1, vx);
    ref_channel_values(30, -45, 1, vy);
    for (i = 0; i < 16; ++i) {
        check_float(xy[i / 4][(i % 4) * 2 + 0], vx[tb.xidx[i]], 1e-6f, "decode: X channel");
        check_float(xy[i / 4][(i % 4) * 2 + 1], vy[tb.yidx[i]], 1e-6f, "decode: Y channel");
    }
}

/* signed BC5, identity frames, sixteen different directions in one block */
static void test_signed_known_directions(void) {
    test_block tb;
    bcdec_np_frame frames[16];
    float dirs[16][3];
    unsigned char status[16];
    bcdec_np_block_info info;
    float expect[16][3];
    float sum[3] = { 0.0f, 0.0f, 0.0f };
    float mean[3], mean_len;
    int i, j;

    test_block_init(&tb, 127, -127, 127, -127, 1);
    for (i = 0; i < 16; ++i) {
        tb.xidx[i] = (unsigned char)(i & 7);            /* 8 different X values */
        tb.yidx[i] = (unsigned char)((i < 8) ? 2 : 5);  /* 2 different Y values */
    }
    test_block_seal(&tb);

    fill_frames(frames, N_Z, T_X, 1.0f);

    memset(dirs, 0, sizeof(dirs));
    memset(status, 0xAA, sizeof(status));
    bcdec_bc5_normal_preview(tb.data, dirs, 4 * 3 * (int)sizeof(float),
                             frames, 4 * (int)sizeof(bcdec_np_frame),
                             status, 4, &info, 1);

    for (i = 0; i < 16; ++i) {
        float tn[3];
        ref_tangent_normal(127, -127, tb.xidx, 127, -127, tb.yidx, 1, i, tn);
        expect[i][0] = tn[0];   /* identity frame: preview == tangent space */
        expect[i][1] = tn[1];
        expect[i][2] = tn[2];
        check_true(status[i] == BCDEC_NP_STATUS_OK, "signed block: pixel status OK");
        check_vec3(dirs[i], expect[i], 1e-5f, "signed block: preview direction");
        check_unit(dirs[i], "signed block: unit direction");
        sum[0] += expect[i][0];
        sum[1] += expect[i][1];
        sum[2] += expect[i][2];
    }

    /* the block really does contain sixteen different directions */
    for (i = 0; i < 16; ++i) {
        for (j = i + 1; j < 16; ++j) {
            float d = expect[i][0] * expect[j][0] + expect[i][1] * expect[j][1] + expect[i][2] * expect[j][2];
            check_true(d < 0.9999f, "signed block: sixteen different directions");
        }
    }

    /* block summary matches the average of the expected directions */
    for (i = 0; i < 3; ++i) mean[i] = sum[i] / 16.0f;
    mean_len = sqrtf(mean[0] * mean[0] + mean[1] * mean[1] + mean[2] * mean[2]);
    check_true(info.valid_count == 16, "signed block: valid count");
    check_true(!(info.flags & BCDEC_NP_BLOCK_CANCELLED), "signed block: not cancelled");
    check_float(info.average_length, mean_len, 1e-5f, "signed block: average length");
    mean[0] /= mean_len;
    mean[1] /= mean_len;
    mean[2] /= mean_len;
    check_vec3(info.direction, mean, 1e-5f, "signed block: average direction");

    /* optional outputs may be NULL */
    {
        float dirs2[16][3];
        bcdec_bc5_normal_preview(tb.data, dirs2, 4 * 3 * (int)sizeof(float),
                                 frames, 4 * (int)sizeof(bcdec_np_frame),
                                 (unsigned char*)0, 0, (bcdec_np_block_info*)0, 1);
        for (i = 0; i < 16; ++i) {
            check_vec3(dirs2[i], expect[i], 1e-5f, "signed block: NULL optional outputs");
        }
    }
}

/* unsigned BC5: decoded [0,1] is remapped to [-1,1] */
static void test_unsigned_known_directions(void) {
    test_block tb;
    bcdec_np_frame frames[16];
    float dirs[16][3];
    unsigned char status[16];
    bcdec_np_block_info info;
    int i;

    test_block_init(&tb, 255, 0, 200, 55, 0);
    for (i = 0; i < 16; ++i) {
        tb.xidx[i] = (unsigned char)((i * 3) & 7);
        tb.yidx[i] = (unsigned char)((i * 5 + 1) & 7);
    }
    test_block_seal(&tb);

    fill_frames(frames, N_Z, T_X, 1.0f);
    bcdec_bc5_normal_preview(tb.data, dirs, 4 * 3 * (int)sizeof(float),
                             frames, 4 * (int)sizeof(bcdec_np_frame),
                             status, 4, &info, 0);

    for (i = 0; i < 16; ++i) {
        float want[3];
        ref_tangent_normal(255, 0, tb.xidx, 200, 55, tb.yidx, 0, i, want);
        check_true(status[i] == BCDEC_NP_STATUS_OK, "unsigned: pixel status OK");
        check_vec3(dirs[i], want, 1e-5f, "unsigned: preview direction");
        check_unit(dirs[i], "unsigned: unit direction");
    }
    check_true(info.valid_count == 16, "unsigned: valid count");
}

/* mirrored TBN and reversed tangents, verified against hand-written
   sign rules applied to the tangent-space reference */
static void test_mirrored_and_reversed_frames(void) {
    test_block tb;
    bcdec_np_frame frames[16];
    float dirs[16][3];
    unsigned char status[16];
    bcdec_np_block_info info;
    int i, variant;

    test_block_init(&tb, 127, -127, 100, -100, 1);
    for (i = 0; i < 16; ++i) {
        tb.xidx[i] = (unsigned char)(i & 7);
        tb.yidx[i] = (unsigned char)((i * 3 + 2) & 7);
    }
    test_block_seal(&tb);

    for (variant = 0; variant < 3; ++variant) {
        /* variant 0: T=( 1,0,0), h=-1 (mirrored TBN)     -> ( x, -y, z)
           variant 1: T=(-1,0,0), h=+1 (reversed tangent) -> (-x, -y, z)
           variant 2: T=(-1,0,0), h=-1 (reversed+mirrored)-> (-x,  y, z) */
        const float* t = (variant == 0) ? T_X : T_NEG_X;
        float h = (variant == 0) ? -1.0f : ((variant == 1) ? 1.0f : -1.0f);
        float sx = (variant == 0) ? 1.0f : -1.0f;
        float sy = (variant == 2) ? 1.0f : -1.0f;

        fill_frames(frames, N_Z, t, h);
        bcdec_bc5_normal_preview(tb.data, dirs, 4 * 3 * (int)sizeof(float),
                                 frames, 4 * (int)sizeof(bcdec_np_frame),
                                 status, 4, &info, 1);
        for (i = 0; i < 16; ++i) {
            float tn[3], want[3];
            ref_tangent_normal(127, -127, tb.xidx, 100, -100, tb.yidx, 1, i, tn);
            want[0] = sx * tn[0];
            want[1] = sy * tn[1];
            want[2] = tn[2];
            check_true(status[i] == BCDEC_NP_STATUS_OK, "mirrored/reversed: status OK");
            check_vec3(dirs[i], want, 1e-5f, "mirrored/reversed: direction");
            check_unit(dirs[i], "mirrored/reversed: unit direction");
        }
        check_true(info.valid_count == 16, "mirrored/reversed: valid count");
    }
}

/* N is not normalized, T is not perpendicular to N, UVs are mirrored */
static void test_tilted_frame(void) {
    test_block tb;
    bcdec_np_frame frames[16];
    float dirs[16][3];
    unsigned char status[16];
    bcdec_np_block_info info;
    int i;
    const float n[3] = { 0.0f, 1.0f, 2.0f };
    const float t[3] = { 1.0f, 1.0f, 0.0f };

    test_block_init(&tb, 127, -127, 127, -127, 1);
    for (i = 0; i < 16; ++i) {
        tb.xidx[i] = (unsigned char)(i & 7);
        tb.yidx[i] = (unsigned char)((i * 3 + 1) & 7);
    }
    test_block_seal(&tb);

    fill_frames(frames, n, t, -1.0f);
    bcdec_bc5_normal_preview(tb.data, dirs, 4 * 3 * (int)sizeof(float),
                             frames, 4 * (int)sizeof(bcdec_np_frame),
                             status, 4, &info, 1);

    for (i = 0; i < 16; ++i) {
        float want[3];
        test_block_expect(&tb, &frames[0], i, want);
        check_true(status[i] == BCDEC_NP_STATUS_OK, "tilted: status OK");
        check_vec3(dirs[i], want, 1e-5f, "tilted: direction");
        check_unit(dirs[i], "tilted: unit direction");
    }
    check_true(info.valid_count == 16, "tilted: valid count");
}

/* XY outside the unit circle is scaled back onto the boundary, Z = 0 */
static void test_xy_outside_unit_circle(void) {
    test_block tb;
    bcdec_np_frame frames[16];
    float dirs[16][3];
    unsigned char status[16];
    bcdec_np_block_info info;
    int i;
    const float s = 0.70710678f;    /* 1/sqrt(2) */

    test_block_init(&tb, 127, -127, 127, -127, 1);
    for (i = 0; i < 16; ++i) {
        tb.xidx[i] = 0;             /* x = 1 */
        tb.yidx[i] = 0;             /* y = 1 -> x*x + y*y = 2 > 1 */
    }
    test_block_seal(&tb);

    fill_frames(frames, N_Z, T_X, 1.0f);
    bcdec_bc5_normal_preview(tb.data, dirs, 4 * 3 * (int)sizeof(float),
                             frames, 4 * (int)sizeof(bcdec_np_frame),
                             status, 4, &info, 1);

    for (i = 0; i < 16; ++i) {
        float want[3] = { s, s, 0.0f };
        check_true(status[i] == BCDEC_NP_STATUS_OK, "unit circle: status OK");
        check_vec3(dirs[i], want, 1e-5f, "unit circle: clamped direction");
        check_true(dirs[i][2] == 0.0f, "unit circle: Z is exactly zero");
        check_unit(dirs[i], "unit circle: unit direction");
    }
}

/* near-zero N, near-zero T and invalid handedness are flagged and still
   produce finite, unit-length fallback directions */
static void test_degenerate_frames(void) {
    test_block tb;
    bcdec_np_frame frames[16];
    float dirs[16][3];
    unsigned char status[16];
    unsigned char want[16];
    bcdec_np_block_info info;
    int i;

    test_block_init(&tb, 127, -127, 127, -127, 1);
    for (i = 0; i < 16; ++i) {
        tb.xidx[i] = (unsigned char)(i & 7);
        tb.yidx[i] = (unsigned char)((i + 3) & 7);
    }
    test_block_seal(&tb);

    fill_frames(frames, N_Z, T_X, 1.0f);
    for (i = 0; i < 16; ++i) want[i] = BCDEC_NP_STATUS_OK;

#define SET_FRAME(p, nx, ny, nz, tx, ty, tz, h, st) \
    do { \
        frames[p].normal[0] = (nx); frames[p].normal[1] = (ny); frames[p].normal[2] = (nz); \
        frames[p].tangent[0] = (tx); frames[p].tangent[1] = (ty); frames[p].tangent[2] = (tz); \
        frames[p].handedness = (h); want[p] = (st); \
    } while (0)

    SET_FRAME(1,  0, 0, 0,     1, 0, 0,  1.0f,  BCDEC_NP_STATUS_ZERO_NORMAL);
    SET_FRAME(2,  0, 0, 1,     0, 0, 0,  1.0f,  BCDEC_NP_STATUS_ZERO_TANGENT);
    SET_FRAME(3,  0, 0, 1,     0, 0, 5,  1.0f,  BCDEC_NP_STATUS_ZERO_TANGENT); /* T parallel to N */
    SET_FRAME(4,  0, 0, 1,     1, 0, 0,  0.0f,  BCDEC_NP_STATUS_BAD_HANDEDNESS);
    SET_FRAME(5,  0, 0, 1,     1, 0, 0,  NAN,   BCDEC_NP_STATUS_BAD_HANDEDNESS);
    SET_FRAME(6,  NAN, 0, 0,   1, 0, 0,  1.0f,  BCDEC_NP_STATUS_ZERO_NORMAL);
    SET_FRAME(7,  0, 0, 1,     NAN, 0, 0, 1.0f, BCDEC_NP_STATUS_ZERO_TANGENT);
    SET_FRAME(8,  0, 0, 0,     0, 0, 0,  0.0f,  BCDEC_NP_STATUS_ZERO_NORMAL |
                                               BCDEC_NP_STATUS_ZERO_TANGENT |
                                               BCDEC_NP_STATUS_BAD_HANDEDNESS);
    SET_FRAME(9,  0, 0, 1,     1e-9f, 0, 0, 1.0f, BCDEC_NP_STATUS_ZERO_TANGENT);
    SET_FRAME(10, 0, 0, 1e-9f, 1, 0, 0,  1.0f,  BCDEC_NP_STATUS_ZERO_NORMAL);
    SET_FRAME(11, 0, 0, -2,    2, 0, 0,  -1.0f, BCDEC_NP_STATUS_OK);
    SET_FRAME(12, 0, 0, 1,     1, 0, 0,  -2.0f, BCDEC_NP_STATUS_OK);  /* only the sign matters */
    SET_FRAME(13, 0, 0, 1,     1, 0, 0,  0.5f,  BCDEC_NP_STATUS_OK);  /* boundary is valid */
    SET_FRAME(14, 0, 3, 4,     0, 0, 0,  1.0f,  BCDEC_NP_STATUS_ZERO_TANGENT);
#undef SET_FRAME

    bcdec_bc5_normal_preview(tb.data, dirs, 4 * 3 * (int)sizeof(float),
                             frames, 4 * (int)sizeof(bcdec_np_frame),
                             status, 4, &info, 1);

    for (i = 0; i < 16; ++i) {
        check_true(status[i] == want[i], "degenerate: status flags");
        check_finite3(dirs[i], "degenerate: finite output");
        check_unit(dirs[i], "degenerate: unit output");
        if (want[i] == BCDEC_NP_STATUS_OK) {
            float exp[3];
            test_block_expect(&tb, &frames[i], i, exp);
            check_vec3(dirs[i], exp, 1e-5f, "degenerate: valid direction");
        } else {
            float fb[3];
            if (want[i] & BCDEC_NP_STATUS_ZERO_NORMAL) {
                fb[0] = 0.0f; fb[1] = 0.0f; fb[2] = 1.0f;    /* canonical up */
            } else {
                /* valid surface normal: fallback is the normalized N */
                float nl = sqrtf(frames[i].normal[0] * frames[i].normal[0] +
                                 frames[i].normal[1] * frames[i].normal[1] +
                                 frames[i].normal[2] * frames[i].normal[2]);
                fb[0] = frames[i].normal[0] / nl;
                fb[1] = frames[i].normal[1] / nl;
                fb[2] = frames[i].normal[2] / nl;
            }
            check_vec3(dirs[i], fb, 1e-5f, "degenerate: fallback direction");
        }
    }
    /* pixels 0, 11, 12, 13, 15 are valid */
    check_true(info.valid_count == 5, "degenerate: valid count");
}

/* padded input and output rows: padding is never read as input data and
   is preserved as-is in the output */
static void test_padded_rows(void) {
    enum {
        FRAME_PITCH = 4 * (int)sizeof(bcdec_np_frame) + 24,
        DIR_PITCH   = 4 * 3 * (int)sizeof(float) + 20,
        STAT_PITCH  = 4 + 7
    };
    _Alignas(16) unsigned char fbuf[4 * FRAME_PITCH];
    _Alignas(16) unsigned char dbuf[4 * DIR_PITCH];
    _Alignas(16) unsigned char sbuf[4 * STAT_PITCH];
    test_block tb;
    bcdec_np_block_info info;
    int i, j, k;

    test_block_init(&tb, 127, -127, 90, -90, 1);
    for (i = 0; i < 16; ++i) {
        tb.xidx[i] = (unsigned char)(i & 7);
        tb.yidx[i] = (unsigned char)((i * 5 + 1) & 7);
    }
    test_block_seal(&tb);

    /* poison every byte, then write valid frames at the padded stride */
    memset(fbuf, 0xFF, sizeof(fbuf));
    for (j = 0; j < 4; ++j) {
        for (i = 0; i < 4; ++i) {
            bcdec_np_frame* f = (bcdec_np_frame*)(fbuf + j * FRAME_PITCH) + i;
            f->normal[0] = 0.0f; f->normal[1] = 0.0f; f->normal[2] = 1.0f;
            f->tangent[0] = 1.0f; f->tangent[1] = 0.0f; f->tangent[2] = 0.0f;
            f->handedness = (i & 1) ? -1.0f : 1.0f;
        }
    }
    memset(dbuf, 0xEE, sizeof(dbuf));
    memset(sbuf, 0xEE, sizeof(sbuf));

    bcdec_bc5_normal_preview(tb.data, dbuf, DIR_PITCH,
                             (const bcdec_np_frame*)fbuf, FRAME_PITCH,
                             sbuf, STAT_PITCH, &info, 1);

    for (j = 0; j < 4; ++j) {
        const float* row = (const float*)(dbuf + j * DIR_PITCH);
        const unsigned char* srow = sbuf + j * STAT_PITCH;
        for (i = 0; i < 4; ++i) {
            float tn[3], want[3];
            /* poisoned padding must never be read as a frame */
            check_true(srow[i] == BCDEC_NP_STATUS_OK, "padded rows: status OK");
            ref_tangent_normal(127, -127, tb.xidx, 90, -90, tb.yidx, 1, j * 4 + i, tn);
            want[0] = tn[0];
            want[1] = (i & 1) ? -tn[1] : tn[1];
            want[2] = tn[2];
            check_vec3(row + i * 3, want, 1e-5f, "padded rows: direction");
        }
        /* padding preserved as-is */
        for (k = 4 * 3 * (int)sizeof(float); k < DIR_PITCH; ++k) {
            check_true(dbuf[j * DIR_PITCH + k] == 0xEE, "padded rows: direction padding preserved");
        }
        for (k = 4; k < STAT_PITCH; ++k) {
            check_true(sbuf[j * STAT_PITCH + k] == 0xEE, "padded rows: status padding preserved");
        }
        for (k = 4 * (int)sizeof(bcdec_np_frame); k < FRAME_PITCH; ++k) {
            check_true(fbuf[j * FRAME_PITCH + k] == 0xFF, "padded rows: frame padding preserved");
        }
    }
    check_true(info.valid_count == 16, "padded rows: valid count");
}

/* block summary: cancellation vs. no valid directions, uniform block,
   cancellation that only appears AFTER the frame transform, and a
   non-trivial average direction */
static void test_block_summary(void) {
    test_block tb;
    bcdec_np_frame frames[16];
    float dirs[16][3];
    unsigned char status[16];
    bcdec_np_block_info info;
    int i;

    /* cancelling block: half +X, half -X */
    test_block_init(&tb, 127, -127, 0, 0, 1);
    for (i = 0; i < 16; ++i) {
        tb.xidx[i] = (unsigned char)((i < 8) ? 0 : 1);
        tb.yidx[i] = 0;
    }
    test_block_seal(&tb);
    fill_frames(frames, N_Z, T_X, 1.0f);
    bcdec_bc5_normal_preview(tb.data, dirs, 4 * 3 * (int)sizeof(float),
                             frames, 4 * (int)sizeof(bcdec_np_frame),
                             status, 4, &info, 1);
    for (i = 0; i < 16; ++i) {
        float want[3] = { (i < 8) ? 1.0f : -1.0f, 0.0f, 0.0f };
        check_vec3(dirs[i], want, 1e-5f, "cancel: pixel direction");
    }
    check_true(info.valid_count == 16, "cancel: valid count");
    check_true((info.flags & BCDEC_NP_BLOCK_CANCELLED) != 0, "cancel: cancelled flag");
    check_float(info.average_length, 0.0f, 1e-6f, "cancel: average length");
    {
        float up[3] = { 0.0f, 0.0f, 1.0f };
        check_vec3(info.direction, up, 1e-6f, "cancel: fallback direction");
    }

    /* same data, every frame broken: zero valid directions must be
       distinguishable from directions that cancel out */
    fill_frames(frames, ZERO3, T_X, 1.0f);
    bcdec_bc5_normal_preview(tb.data, dirs, 4 * 3 * (int)sizeof(float),
                             frames, 4 * (int)sizeof(bcdec_np_frame),
                             status, 4, &info, 1);
    check_true(info.valid_count == 0, "invalid: valid count");
    check_true(!(info.flags & BCDEC_NP_BLOCK_CANCELLED), "invalid: no cancelled flag");
    check_float(info.average_length, 0.0f, 1e-6f, "invalid: average length");

    /* uniform block: average length 1, direction is the direction itself */
    test_block_init(&tb, 127, -127, 0, 0, 1);
    for (i = 0; i < 16; ++i) {
        tb.xidx[i] = 0;
        tb.yidx[i] = 0;
    }
    test_block_seal(&tb);
    fill_frames(frames, N_Z, T_X, 1.0f);
    bcdec_bc5_normal_preview(tb.data, dirs, 4 * 3 * (int)sizeof(float),
                             frames, 4 * (int)sizeof(bcdec_np_frame),
                             status, 4, &info, 1);
    check_float(info.average_length, 1.0f, 1e-5f, "uniform: average length");
    {
        float want[3] = { 1.0f, 0.0f, 0.0f };
        check_vec3(info.direction, want, 1e-5f, "uniform: direction");
    }
    check_true(!(info.flags & BCDEC_NP_BLOCK_CANCELLED), "uniform: not cancelled");

    /* same tangent-space data, but mirrored frames make the preview
       directions cancel out: the average is taken AFTER the transform */
    for (i = 0; i < 16; ++i) {
        const float* t = (i < 8) ? T_X : T_NEG_X;
        float h = (i < 8) ? 1.0f : -1.0f;
        frames[i].normal[0] = 0.0f; frames[i].normal[1] = 0.0f; frames[i].normal[2] = 1.0f;
        frames[i].tangent[0] = t[0]; frames[i].tangent[1] = t[1]; frames[i].tangent[2] = t[2];
        frames[i].handedness = h;
    }
    bcdec_bc5_normal_preview(tb.data, dirs, 4 * 3 * (int)sizeof(float),
                             frames, 4 * (int)sizeof(bcdec_np_frame),
                             status, 4, &info, 1);
    for (i = 0; i < 16; ++i) {
        float want[3] = { (i < 8) ? 1.0f : -1.0f, 0.0f, 0.0f };
        check_vec3(dirs[i], want, 1e-5f, "mirrored cancel: pixel direction");
    }
    check_true(info.valid_count == 16, "mirrored cancel: valid count");
    check_true((info.flags & BCDEC_NP_BLOCK_CANCELLED) != 0, "mirrored cancel: cancelled flag");
    check_float(info.average_length, 0.0f, 1e-6f, "mirrored cancel: average length");

    /* mixed block: 12x (1,0,0) + 4x (0,1,0) */
    test_block_init(&tb, 127, 0, 127, 0, 1);
    for (i = 0; i < 16; ++i) {
        tb.xidx[i] = (unsigned char)((i < 12) ? 0 : 1);   /* 1 or 0 */
        tb.yidx[i] = (unsigned char)((i < 12) ? 1 : 0);   /* 0 or 1 */
    }
    test_block_seal(&tb);
    fill_frames(frames, N_Z, T_X, 1.0f);
    bcdec_bc5_normal_preview(tb.data, dirs, 4 * 3 * (int)sizeof(float),
                             frames, 4 * (int)sizeof(bcdec_np_frame),
                             status, 4, &info, 1);
    check_true(info.valid_count == 16, "mixed: valid count");
    check_true(!(info.flags & BCDEC_NP_BLOCK_CANCELLED), "mixed: not cancelled");
    check_float(info.average_length, 0.7905694f, 1e-5f, "mixed: average length");
    {
        float want[3] = { 0.9486833f, 0.3162278f, 0.0f };
        check_vec3(info.direction, want, 1e-5f, "mixed: direction");
    }
}

int main(void) {
    test_shared_decode_channels();
    test_signed_known_directions();
    test_unsigned_known_directions();
    test_mirrored_and_reversed_frames();
    test_tilted_frame();
    test_xy_outside_unit_circle();
    test_degenerate_frames();
    test_padded_rows();
    test_block_summary();
    printf("test_normal_preview: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
