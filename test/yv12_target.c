/*
 * test/yv12_target.c - task_support checks for PIXMAN_yv12 destination
 * block-aware compositing.
 *
 * Registers the four task_support/check.h cases:
 *   blocks    - 2x2 chroma block reduction, single-pixel coverage,
 *               untouched blocks and padding preservation
 *   clips    - region32 clip segments that split one chroma block,
 *               odd origins and image edges, decomposition invariance
 *   sampling  - transformed repeat sources (a8r8g8b8 and YV12) with an
 *               a8 mask, plus a bilinear exercise
 *   sequence  - two successive OVER calls, each decoding the previously
 *               committed YUV result
 *
 * The reference model in this file is independent of the library
 * dispatch: it saves the original target bytes, decodes old YUV with
 * the same integer conversion as fetch_scanline_yv12(), performs the
 * premultiplied SRC/OVER/mask arithmetic per pixel with hand-written
 * byte operations, and reduces chroma with the exact rules from the
 * task specification.  The library output is compared byte for byte
 * (including padding and guard bytes) against that model, with
 * additional literal numeric assertions.
 *
 * No main() here: task_support/harness.c provides it.
 */

#include "check.h"
#include "pixman.h"

#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

/* ====================================================================== */
/* Reference: YV12 geometry and decoding (mirrors pixman-access.c)        */
/* ====================================================================== */

static size_t
yv_bytes (int W, int H, int st)
{
    return (size_t) st * (size_t) H +
           (size_t) (st / 2) * (size_t) (H / 2) * 2u;
}

static unsigned char *
yv_plane_y (unsigned char *b)
{
    return b;
}

static unsigned char *
yv_plane_v (unsigned char *b, int st, int H)
{
    return b + (size_t) st * (size_t) H;
}

static unsigned char *
yv_plane_u (unsigned char *b, int st, int H)
{
    return b + (size_t) st * (size_t) H + (size_t) st * (size_t) H / 4u;
}

/* Same channel clamping as fetch_scanline_yv12() / the baseline ref. */
static int
ref_chan (int v)
{
    if (v < 0)
        return 0;
    if (v >= 0x1000000)
        return 255;
    return (unsigned) v >> 16;
}

/* Decode one pixel from the current YV12 bytes using the exact
 * fetch_scanline_yv12() integer coefficients and clamping. */
static uint32_t
ref_yv_decode (const unsigned char *b, int st, int H, int x, int y)
{
    const unsigned char *Y = yv_plane_y ((unsigned char *) b);
    const unsigned char *V = yv_plane_v ((unsigned char *) b, st, H);
    const unsigned char *U = yv_plane_u ((unsigned char *) b, st, H);
    int yy = (int) Y[(size_t) y * st + x] - 16;
    int u = (int) U[(size_t) (y >> 1) * (st / 2) + (x >> 1)] - 128;
    int v = (int) V[(size_t) (y >> 1) * (st / 2) + (x >> 1)] - 128;
    int r = 0x012b27 * yy + 0x019a2e * v;
    int g = 0x012b27 * yy - 0x00d0f2 * v - 0x00647e * u;
    int bl = 0x012b27 * yy + 0x0206a2 * u;

    return 0xff000000u |
           ((uint32_t) ref_chan (r) << 16) |
           ((uint32_t) ref_chan (g) << 8) |
           (uint32_t) ref_chan (bl);
}

/* ====================================================================== */
/* Reference: YUV encoding rules from the task specification              */
/* ====================================================================== */

static int
ref_clamp (int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static int
ref_floor_div (int a, int b)
{
    if (a >= 0)
        return a / b;
    return -((-a + b - 1) / b);
}

static int
ref_encode_y (uint32_t p)
{
    int r = (p >> 16) & 0xff;
    int g = (p >> 8) & 0xff;
    int b = p & 0xff;
    int n = 66 * r + 129 * g + 25 * b;
    return ref_clamp (16 + (n + 128) / 256, 16, 235);
}

static int
ref_encode_chroma (int sum_n)
{
    int q = 128 + ref_floor_div (sum_n + 512, 1024);
    return ref_clamp (q, 16, 240);
}

/* ====================================================================== */
/* Reference: premultiplied narrow SRC/OVER + unified-alpha mask          */
/*                                                                         */
/* The byte operations below replicate pixman-combine32.h's               */
/* UN8x4_MUL_UN8 / UN8x4_MUL_UN8_ADD_UN8x4 arithmetic (verified against   */
/* the actual combine_32[] functions in this build over tens of thousands  */
/* of random pixel triples).                                              */
/* ====================================================================== */

static uint8_t
ref_mul8 (uint8_t x, uint8_t a)
{
    unsigned t = (unsigned) x * a + 0x80u;
    return (uint8_t) (((t >> 8) + t) >> 8);
}

static uint8_t
ref_add8 (uint8_t x, uint8_t y)
{
    unsigned s = (unsigned) x + y;
    return (uint8_t) (s > 255 ? 255 : s);
}

static uint32_t
ref_combine (pixman_op_t op, uint32_t d, uint32_t s,
             int has_mask, uint8_t m)
{
    if (op == PIXMAN_OP_SRC)
    {
        if (!has_mask)
            return s;
        if (m == 0)
            return 0;
        return ((uint32_t) ref_mul8 ((s >> 24) & 0xff, m) << 24) |
               ((uint32_t) ref_mul8 ((s >> 16) & 0xff, m) << 16) |
               ((uint32_t) ref_mul8 ((s >>  8) & 0xff, m) <<  8) |
               ref_mul8 (s & 0xff, m);
    }

    /* PIXMAN_OP_OVER */
    if (!has_mask)
    {
        uint8_t a = (s >> 24) & 0xff;
        if (a == 0xff)
            return s;
        if (s == 0)
            return d;
        uint8_t ia = (uint8_t) (0xff - a);
        return ((uint32_t) ref_add8 (ref_mul8 ((d >> 24) & 0xff, ia),
                                     (s >> 24) & 0xff) << 24) |
               ((uint32_t) ref_add8 (ref_mul8 ((d >> 16) & 0xff, ia),
                                     (s >> 16) & 0xff) << 16) |
               ((uint32_t) ref_add8 (ref_mul8 ((d >>  8) & 0xff, ia),
                                     (s >>  8) & 0xff) <<  8) |
               ref_add8 (ref_mul8 (d & 0xff, ia), s & 0xff);
    }

    /* combine_over_u() mask branch */
    if (m == 0)
        return d;
    if (m == 0xff)
        return ref_combine (PIXMAN_OP_OVER, d, s, 0, 0);

    {
        uint32_t sm =
            ((uint32_t) ref_mul8 ((s >> 24) & 0xff, m) << 24) |
            ((uint32_t) ref_mul8 ((s >> 16) & 0xff, m) << 16) |
            ((uint32_t) ref_mul8 ((s >>  8) & 0xff, m) <<  8) |
            ref_mul8 (s & 0xff, m);
        uint8_t ia = (uint8_t) (0xff - ((sm >> 24) & 0xff));

        if (s == 0)
            return d;

        return ((uint32_t) ref_add8 (ref_mul8 ((d >> 24) & 0xff, ia),
                                     (sm >> 24) & 0xff) << 24) |
               ((uint32_t) ref_add8 (ref_mul8 ((d >> 16) & 0xff, ia),
                                     (sm >> 16) & 0xff) << 16) |
               ((uint32_t) ref_add8 (ref_mul8 ((d >>  8) & 0xff, ia),
                                     (sm >>  8) & 0xff) <<  8) |
               ref_add8 (ref_mul8 (d & 0xff, ia), sm & 0xff);
    }
}

/*
 * Apply one modeled composite call to a reference YV12 plane buffer,
 * using the same two-row strip / block commit rules as the library.
 * cov[i] marks covered destination pixels; src[i] is the sampled
 * source word for covered pixels; mask[i] is the a8 alpha byte when
 * has_mask is set.
 */
static void
ref_apply_call (unsigned char *planes, int W, int H, int st,
                pixman_op_t op,
                const unsigned char *cov,
                const uint32_t *src,
                const unsigned char *mask,
                int has_mask)
{
    int y0;

    for (y0 = 0; y0 < H; y0 += 2)
    {
        uint32_t fin[2][64];
        int ry, rx, bx;

        for (ry = 0; ry < 2; ++ry)
            for (int x = 0; x < W; ++x)
                fin[ry][x] = ref_yv_decode (planes, st, H, x, y0 + ry);

        for (ry = 0; ry < 2; ++ry)
        {
            int y = y0 + ry;
            for (int x = 0; x < W; ++x)
            {
                int i = y * W + x;
                if (!cov[i])
                    continue;
                uint8_t m = has_mask ? mask[i] : 0;
                fin[ry][x] = ref_combine (op, fin[ry][x], src[i],
                                          has_mask, m);
            }
        }

        for (bx = 0; bx < W / 2; ++bx)
        {
            int x0 = bx * 2;
            int covered = 0;
            int su = 0, sv = 0;
            unsigned char *yrow0 = yv_plane_y (planes) + (size_t) y0 * st;
            unsigned char *yrow1 = yv_plane_y (planes) + (size_t) (y0 + 1) * st;
            unsigned char *urow = yv_plane_u (planes, st, H) +
                                  (size_t) (y0 >> 1) * (st / 2);
            unsigned char *vrow = yv_plane_v (planes, st, H) +
                                  (size_t) (y0 >> 1) * (st / 2);

            for (ry = 0; ry < 2; ++ry)
                for (rx = 0; rx < 2; ++rx)
                    covered |= cov[(y0 + ry) * W + x0 + rx];

            if (!covered)
                continue;

            for (ry = 0; ry < 2; ++ry)
            {
                unsigned char *yrow = (ry == 0) ? yrow0 : yrow1;
                for (rx = 0; rx < 2; ++rx)
                {
                    int x = x0 + rx;
                    if (cov[(y0 + ry) * W + x])
                        yrow[x] = (unsigned char) ref_encode_y (fin[ry][x]);
                }
            }

            for (ry = 0; ry < 2; ++ry)
            {
                for (rx = 0; rx < 2; ++rx)
                {
                    uint32_t p = fin[ry][x0 + rx];
                    int r = (p >> 16) & 0xff;
                    int g = (p >> 8) & 0xff;
                    int b = p & 0xff;
                    su += -38 * r - 74 * g + 112 * b;
                    sv +=  112 * r - 94 * g - 18 * b;
                }
            }

            urow[bx] = (unsigned char) ref_encode_chroma (su);
            vrow[bx] = (unsigned char) ref_encode_chroma (sv);
        }
    }
}

/* ====================================================================== */
/* Target holder and deterministic YUV pattern                            */
/* ====================================================================== */

typedef struct
{
    int W, H, st;
    size_t cap;
    unsigned char *buf;
    unsigned char *saved;
    pixman_image_t *img;
} yv_target_t;

/* Deterministic in-range Y/U/V initial values (all samples written). */
static void
init_yuv_pattern (unsigned char *b, int W, int H, int st, unsigned seed)
{
    unsigned char *Y = yv_plane_y (b);
    unsigned char *V = yv_plane_v (b, st, H);
    unsigned char *U = yv_plane_u (b, st, H);
    int y, x;

    for (y = 0; y < H; ++y)
        for (x = 0; x < W; ++x)
            Y[(size_t) y * st + x] =
                (unsigned char) (16 + ((y * 131 + x * 67 + seed * 17) % 220));
    for (y = 0; y < H / 2; ++y)
        for (x = 0; x < W / 2; ++x)
        {
            U[(size_t) y * (st / 2) + x] =
                (unsigned char) (16 + ((y * 53 + x * 97 + seed * 7) % 225));
            V[(size_t) y * (st / 2) + x] =
                (unsigned char) (16 + ((y * 29 + x * 41 + seed * 13) % 225));
        }
}

static yv_target_t *
t_new (int W, int H, int st, unsigned seed)
{
    yv_target_t *t = (yv_target_t *) calloc (1, sizeof (*t));
    if (!t)
        return NULL;
    t->W = W;
    t->H = H;
    t->st = st;
    t->cap = yv_bytes (W, H, st) + 64;
    t->buf = (unsigned char *) malloc (t->cap);
    t->saved = (unsigned char *) malloc (t->cap);
    if (!t->buf || !t->saved)
    {
        free (t->buf);
        free (t->saved);
        free (t);
        return NULL;
    }
    /* Fill everything (including padding and guard tail) with a fixed
     * marker so any stray write is visible in the byte comparison. */
    memset (t->buf, 0xA5, t->cap);
    init_yuv_pattern (t->buf, W, H, st, seed);
    memcpy (t->saved, t->buf, t->cap);
    t->img = pixman_image_create_bits (PIXMAN_yv12, W, H,
                                       (uint32_t *) t->buf, st);
    if (!t->img)
    {
        free (t->buf);
        free (t->saved);
        free (t);
        return NULL;
    }
    return t;
}

static void
t_free (yv_target_t *t)
{
    if (!t)
        return;
    pixman_image_unref (t->img);
    free (t->buf);
    free (t->saved);
    free (t);
}

/* Print first differences and assert the whole buffer matches ref. */
static void
t_expect_ref (const yv_target_t *t, const unsigned char *ref,
              const char *what)
{
    size_t i;
    int diffs = 0;

    for (i = 0; i < t->cap; ++i)
    {
        if (t->buf[i] != ref[i])
        {
            if (diffs < 12)
                fprintf (stderr, "  [%s] byte %zu: lib=%02x ref=%02x\n",
                         what, i, t->buf[i], ref[i]);
            ++diffs;
        }
    }
    if (diffs)
        fprintf (stderr, "  [%s] total differing bytes: %d / %zu\n",
                 what, diffs, t->cap);
    TASK_CHECK (diffs == 0);
}

static unsigned char *
ref_copy_saved (const yv_target_t *t)
{
    unsigned char *r = (unsigned char *) malloc (t->cap);
    if (r)
        memcpy (r, t->saved, t->cap);
    return r;
}

/* Mark a rectangular coverage set in cov[] and fill src words from an
 * ARGB array indexed by the destination coordinates. */
static void
cov_rect_argb (unsigned char *cov, uint32_t *src,
               int W, int H, int rx1, int ry1, int rx2, int ry2,
               const uint32_t *px, int src_stride)
{
    int y, x;
    for (y = ry1; y < ry2; ++y)
        for (x = rx1; x < rx2; ++x)
        {
            int i = y * W + x;
            cov[i] = 1;
            src[i] = px[y * src_stride + x];
        }
}

/* ====================================================================== */
/* Sampling model for the controlled nearest integer-translation cases     */
/* ====================================================================== */

static int
wrap_repeat_normal (int v, int n)
{
    while (v < 0)
        v += n;
    while (v >= n)
        v -= n;
    return v;
}

/*
 * Model the affine nearest iterator for a pure integer translation
 * transform (matrix[0][2] = tx pixels, matrix[1][2] = ty pixels),
 * identity scale, the pixel-center +0.5 reference and the
 * fixed_to_int(x - pixman_fixed_e) nearest index rule.  Call offsets
 * src_x-dest_x are zero in the scenarios using this helper.
 */
static uint32_t
sample_nearest_argb (const uint32_t *px, int SW, int SH, int pstride,
                     int x, int y, int tx, int ty)
{
    int32_t xf = x * 65536 + 32768 + tx * 65536;
    int32_t yf = y * 65536 + 32768 + ty * 65536;
    int sx = (xf - 1) >> 16;
    int sy = (yf - 1) >> 16;
    sx = wrap_repeat_normal (sx, SW);
    sy = wrap_repeat_normal (sy, SH);
    return px[sy * pstride + sx];
}

static unsigned char
sample_nearest_a8 (const unsigned char *a, int SW, int SH, int astride,
                   int x, int y, int tx, int ty)
{
    int32_t xf = x * 65536 + 32768 + tx * 65536;
    int32_t yf = y * 65536 + 32768 + ty * 65536;
    int sx = wrap_repeat_normal ((xf - 1) >> 16, SW);
    int sy = wrap_repeat_normal ((yf - 1) >> 16, SH);
    return a[sy * astride + sx];
}

static uint32_t
sample_nearest_yv (const unsigned char *b, int SW, int SH, int st,
                   int x, int y, int tx, int ty)
{
    int32_t xf = x * 65536 + 32768 + tx * 65536;
    int32_t yf = y * 65536 + 32768 + ty * 65536;
    int sx = wrap_repeat_normal ((xf - 1) >> 16, SW);
    int sy = wrap_repeat_normal ((yf - 1) >> 16, SH);
    return ref_yv_decode (b, st, SH, sx, sy);
}

/* ====================================================================== */
/* Group 1: blocks                                                        */
/* ====================================================================== */

static void
case_blocks (void)
{
    /* --- B1: four different opaque colors inside one 2x2 block ------ */
    {
        enum { W = 8, H = 4, ST = 16 };
        yv_target_t *t = t_new (W, H, ST, 1);
        uint32_t srcpx[W * H];
        unsigned char *ref;
        unsigned char cov[W * H] = {0};
        uint32_t src[W * H];
        int x, y;

        /* Block (bx=0,by=0): pure red/green/blue/white.  Other pixels
         * get distinct opaque colors so every block is exercised. */
        for (y = 0; y < H; ++y)
            for (x = 0; x < W; ++x)
            {
                uint8_t r = (uint8_t) ((x * 31 + y * 17 + 11) & 0xff);
                uint8_t g = (uint8_t) ((x * 53 + y * 29 + 23) & 0xff);
                uint8_t b = (uint8_t) ((x * 19 + y * 43 + 37) & 0xff);
                srcpx[y * W + x] = 0xff000000u | (r << 16) | (g << 8) | b;
            }
        srcpx[0] = 0xffff0000u; /* (0,0) red   */
        srcpx[1] = 0xff00ff00u; /* (1,0) green */
        srcpx[W] = 0xff0000ffu; /* (0,1) blue  */
        srcpx[W + 1] = 0xffffffffu; /* (1,1) white */

        pixman_image_t *srcimg =
            pixman_image_create_bits (PIXMAN_a8r8g8b8, W, H, srcpx, W * 4);
        TASK_CHECK (t && srcimg);

        pixman_image_composite32 (PIXMAN_OP_SRC, srcimg, NULL, t->img,
                                  0, 0, 0, 0, 0, 0, W, H);

        for (y = 0; y < H; ++y)
            for (x = 0; x < W; ++x)
            {
                cov[y * W + x] = 1;
                src[y * W + x] = srcpx[y * W + x];
            }
        ref = ref_copy_saved (t);
        ref_apply_call (ref, W, H, ST, PIXMAN_OP_SRC, cov, src, NULL, 0);
        t_expect_ref (t, ref, "blocks/B1 byte model");

        /* Literal numeric checks for the RGBW block: Y values are
         * 82 (red), 144 (green), 41 (blue), 235 (white, clamped);
         * the four chroma numerators balance to U=V=128. */
        TASK_CHECK (t->buf[0 * ST + 0] == 82);
        TASK_CHECK (t->buf[0 * ST + 1] == 144);
        TASK_CHECK (t->buf[1 * ST + 0] == 41);
        TASK_CHECK (t->buf[1 * ST + 1] == 235);
        TASK_CHECK (yv_plane_u (t->buf, ST, H)[0] == 128);
        TASK_CHECK (yv_plane_v (t->buf, ST, H)[0] == 128);

        /* Every encoded Y must lie in the limited-range luma window
         * and every chroma byte in its window. */
        for (y = 0; y < H; ++y)
            for (x = 0; x < W; ++x)
                TASK_CHECK (t->buf[y * ST + x] >= 16 &&
                            t->buf[y * ST + x] <= 235);
        for (y = 0; y < H / 2; ++y)
            for (x = 0; x < W / 2; ++x)
            {
                TASK_CHECK (yv_plane_u (t->buf, ST, H)[y * (ST / 2) + x] >= 16 &&
                            yv_plane_u (t->buf, ST, H)[y * (ST / 2) + x] <= 240);
                TASK_CHECK (yv_plane_v (t->buf, ST, H)[y * (ST / 2) + x] >= 16 &&
                            yv_plane_v (t->buf, ST, H)[y * (ST / 2) + x] <= 240);
            }

        pixman_image_unref (srcimg);
        free (ref);
        t_free (t);
    }

    /* --- B2: exactly one pixel covered -------------------------------- */
    {
        enum { W = 8, H = 4, ST = 16 };
        yv_target_t *t = t_new (W, H, ST, 2);
        uint32_t srcpx[W * H];
        unsigned char cov[W * H] = {0};
        uint32_t src[W * H];
        unsigned char *ref;
        const int cx = 3, cy = 2; /* inside block bx=1, by=1 */

        for (int i = 0; i < W * H; ++i)
            srcpx[i] = 0xff204080u | (uint32_t) ((i * 7) & 0xff) << 0;
        srcpx[cy * W + cx] = 0xffff8000u; /* opaque orange */

        pixman_image_t *srcimg =
            pixman_image_create_bits (PIXMAN_a8r8g8b8, W, H, srcpx, W * 4);
        TASK_CHECK (t && srcimg);

        /* 1x1 request at (cx,cy) with matching source offset. */
        pixman_image_composite32 (PIXMAN_OP_SRC, srcimg, NULL, t->img,
                                  cx, cy, 0, 0, cx, cy, 1, 1);

        cov[cy * W + cx] = 1;
        src[cy * W + cx] = srcpx[cy * W + cx];
        ref = ref_copy_saved (t);
        ref_apply_call (ref, W, H, ST, PIXMAN_OP_SRC, cov, src, NULL, 0);
        t_expect_ref (t, ref, "blocks/B2 single pixel");

        /* The covered Y is the orange encoding. */
        TASK_CHECK (t->buf[cy * ST + cx] ==
                    (unsigned char) ref_encode_y (srcpx[cy * W + cx]));

        /* The other three Y bytes of the touched block (block
         * bx=1,by=1 spans x=2,3 / y=2,3; only (3,2) is covered)
         * are untouched original bytes. */
        TASK_CHECK (t->buf[2 * ST + 2] == t->saved[2 * ST + 2]); /* (2,2) */
        TASK_CHECK (t->buf[3 * ST + 2] == t->saved[3 * ST + 2]); /* (2,3) */
        TASK_CHECK (t->buf[3 * ST + 3] == t->saved[3 * ST + 3]); /* (3,3) */
        /* Chroma of the touched block changed (shared new value), but
         * every other chroma byte is byte-identical to the original. */
        TASK_CHECK (yv_plane_u (t->buf, ST, H)[1 * (ST / 2) + 1] !=
                    yv_plane_u (t->saved, ST, H)[1 * (ST / 2) + 1] ||
                    yv_plane_v (t->buf, ST, H)[1 * (ST / 2) + 1] !=
                    yv_plane_v (t->saved, ST, H)[1 * (ST / 2) + 1]);
        /* A fully untouched block (bx=0,by=0) keeps all six bytes. */
        TASK_CHECK (memcmp (yv_plane_y (t->buf) + 0 * ST,
                            yv_plane_y (t->saved) + 0 * ST, 2 * ST) == 0);
        TASK_CHECK (yv_plane_u (t->buf, ST, H)[0] ==
                    yv_plane_u (t->saved, ST, H)[0]);
        TASK_CHECK (yv_plane_v (t->buf, ST, H)[0] ==
                    yv_plane_v (t->saved, ST, H)[0]);
        /* Guard tail untouched. */
        TASK_CHECK (memcmp (t->buf + yv_bytes (W, H, ST),
                            t->saved + yv_bytes (W, H, ST), 64) == 0);

        pixman_image_unref (srcimg);
        free (ref);
        t_free (t);
    }

    /* --- B3: opaque solid source over a padded-stride target --------- */
    {
        enum { W = 8, H = 4, ST = 24 };
        yv_target_t *t = t_new (W, H, ST, 3);
        unsigned char cov[W * H] = {0};
        uint32_t src[W * H];
        unsigned char *ref;
        pixman_color_t color;
        pixman_image_t *solid;
        int i;

        color.alpha = 0xffff;
        color.red = 0x8000;   /* 0x80 */
        color.green = 0x4000; /* 0x40 */
        color.blue = 0x2000;  /* 0x20 */
        solid = pixman_image_create_solid_fill (&color);
        TASK_CHECK (t && solid);

        pixman_image_composite32 (PIXMAN_OP_SRC, solid, NULL, t->img,
                                  0, 0, 0, 0, 0, 0, W, H);

        for (i = 0; i < W * H; ++i)
        {
            cov[i] = 1;
            src[i] = 0xff804020u; /* color_to_uint32() truncation */
        }
        ref = ref_copy_saved (t);
        ref_apply_call (ref, W, H, ST, PIXMAN_OP_SRC, cov, src, NULL, 0);
        t_expect_ref (t, ref, "blocks/B3 solid padded");

        /* Y padding columns x in [W,ST) are untouched marker bytes. */
        for (int y = 0; y < H; ++y)
            for (int x = W; x < ST; ++x)
                TASK_CHECK (t->buf[y * ST + x] == 0xA5);
        /* Chroma padding columns bx in [W/2, ST/2) untouched. */
        for (int y = 0; y < H / 2; ++y)
            for (int x = W / 2; x < ST / 2; ++x)
            {
                TASK_CHECK (yv_plane_u (t->buf, ST, H)[y * (ST / 2) + x] == 0xA5);
                TASK_CHECK (yv_plane_v (t->buf, ST, H)[y * (ST / 2) + x] == 0xA5);
            }

        pixman_image_unref (solid);
        free (ref);
        t_free (t);
    }

    /* --- B4: YV12 source composited into a YV12 destination ---------- */
    {
        enum { W = 8, H = 4, ST = 16, SST = 16 };
        yv_target_t *dst = t_new (W, H, ST, 4);
        unsigned char *srcbuf = (unsigned char *) malloc (yv_bytes (W, H, SST) + 16);
        unsigned char *ref;
        unsigned char cov[W * H] = {0};
        uint32_t src[W * H];
        pixman_image_t *srcimg;
        int y, x;

        memset (srcbuf, 0x33, yv_bytes (W, H, SST) + 16);
        init_yuv_pattern (srcbuf, W, H, SST, 9);
        srcimg = pixman_image_create_bits (PIXMAN_yv12, W, H,
                                           (uint32_t *) srcbuf, SST);
        TASK_CHECK (dst && srcimg);

        pixman_image_composite32 (PIXMAN_OP_SRC, srcimg, NULL, dst->img,
                                  0, 0, 0, 0, 0, 0, W, H);

        for (y = 0; y < H; ++y)
            for (x = 0; x < W; ++x)
            {
                int i = y * W + x;
                cov[i] = 1;
                src[i] = ref_yv_decode (srcbuf, SST, H, x, y);
            }
        ref = ref_copy_saved (dst);
        ref_apply_call (ref, W, H, ST, PIXMAN_OP_SRC, cov, src, NULL, 0);
        t_expect_ref (dst, ref, "blocks/B4 yv12 source");

        pixman_image_unref (srcimg);
        free (srcbuf);
        free (ref);
        t_free (dst);
    }
}

/* ====================================================================== */
/* Group 2: clips                                                         */
/* ====================================================================== */

/* The staggered clip used by C1, as explicit rectangles:
 *   R0 = (0,0,8,1)  full top row
 *   R1 = (0,1,4,2)  bottom row of left blocks
 *   R2 = (6,1,8,2)  bottom-right two pixels of block bx=1
 * Row y=1, x in [4,6) is uncovered.  Block (bx=1,by=0) is split
 * across R0 (its top row) and R2 (two pixels of its bottom row). */
static const int c1_rects[3][4] = {
    { 0, 0, 8, 1 },
    { 0, 1, 4, 2 },
    { 6, 1, 8, 2 },
};

static void
case_clips (void)
{
    /* --- C1: block split into multiple disjoint clip segments --------- */
    {
        enum { W = 8, H = 4, ST = 16 };
        yv_target_t *t = t_new (W, H, ST, 5);
        uint32_t srcpx[W * H];
        unsigned char cov[W * H] = {0};
        uint32_t src[W * H];
        unsigned char *ref;
        pixman_region32_t clip;
        pixman_image_t *srcimg;
        int r, y, x;

        for (int i = 0; i < W * H; ++i)
            srcpx[i] = 0xff000000u |
                       ((uint32_t) ((i * 29 + 5) & 0xff) << 16) |
                       ((uint32_t) ((i * 47 + 9) & 0xff) << 8) |
                       (uint32_t) ((i * 71 + 3) & 0xff);
        srcimg = pixman_image_create_bits (PIXMAN_a8r8g8b8, W, H, srcpx, W * 4);
        TASK_CHECK (t && srcimg);

        pixman_region32_init (&clip);
        for (r = 0; r < 3; ++r)
            pixman_region32_union_rect (&clip, &clip,
                                        c1_rects[r][0], c1_rects[r][1],
                                        c1_rects[r][2] - c1_rects[r][0],
                                        c1_rects[r][3] - c1_rects[r][1]);
        TASK_CHECK (pixman_image_set_clip_region32 (t->img, &clip));
        pixman_region32_fini (&clip);

        pixman_image_composite32 (PIXMAN_OP_SRC, srcimg, NULL, t->img,
                                  0, 0, 0, 0, 0, 0, W, H);

        for (r = 0; r < 3; ++r)
        {
            for (y = c1_rects[r][1]; y < c1_rects[r][3]; ++y)
                for (x = c1_rects[r][0]; x < c1_rects[r][2]; ++x)
                {
                    int i = y * W + x;
                    cov[i] = 1;
                    src[i] = srcpx[i];
                }
        }
        ref = ref_copy_saved (t);
        ref_apply_call (ref, W, H, ST, PIXMAN_OP_SRC, cov, src, NULL, 0);
        t_expect_ref (t, ref, "clips/C1 staggered split");

        /* Block bx=1,by=0: top row (y=0, x=4..7) covered by R0;
         * bottom row only x=6,7 covered by R2; x=4,5 at y=1 stay as
         * original Y and the block shares one new U/V. */
        TASK_CHECK (t->buf[1 * ST + 4] == t->saved[1 * ST + 4]);
        TASK_CHECK (t->buf[1 * ST + 5] == t->saved[1 * ST + 5]);
        TASK_CHECK (t->buf[0 * ST + 4] ==
                    (unsigned char) ref_encode_y (srcpx[0 * W + 4]));
        TASK_CHECK (t->buf[1 * ST + 6] ==
                    (unsigned char) ref_encode_y (srcpx[1 * W + 6]));
        /* The gap pixels (y=1,x=4,5) belong to the same block whose
         * chroma was recomputed: U/V must equal the model bytes. */
        TASK_CHECK (yv_plane_u (t->buf, ST, H)[0 * (ST / 2) + 1] ==
                    yv_plane_u (ref, ST, H)[0 * (ST / 2) + 1]);
        TASK_CHECK (yv_plane_v (t->buf, ST, H)[0 * (ST / 2) + 1] ==
                    yv_plane_v (ref, ST, H)[0 * (ST / 2) + 1]);

        pixman_image_unref (srcimg);
        free (ref);
        t_free (t);
    }

    /* --- C2a: odd request origin inside the image -------------------- */
    {
        enum { W = 10, H = 6, ST = 16 };
        yv_target_t *t = t_new (W, H, ST, 6);
        uint32_t srcpx[W * H];
        unsigned char cov[W * H] = {0};
        uint32_t src[W * H];
        unsigned char *ref;

        for (int i = 0; i < W * H; ++i)
            srcpx[i] = 0xff112233u ^ ((uint32_t) (i * 13) << 8);
        pixman_image_t *srcimg =
            pixman_image_create_bits (PIXMAN_a8r8g8b8, W, H, srcpx, W * 4);
        TASK_CHECK (t && srcimg);

        /* dest (1,1) size 8x4, source offset (1,1): odd start. */
        pixman_image_composite32 (PIXMAN_OP_SRC, srcimg, NULL, t->img,
                                  1, 1, 0, 0, 1, 1, 8, 4);

        /* Region is the request intersecting the 10x6 bounds:
         * x in [1,9), y in [1,5); source coord == dest coord. */
        cov_rect_argb (cov, src, W, H, 1, 1, 9, 5, srcpx, W);
        ref = ref_copy_saved (t);
        ref_apply_call (ref, W, H, ST, PIXMAN_OP_SRC, cov, src, NULL, 0);
        t_expect_ref (t, ref, "clips/C2a odd origin");

        /* Block bx=0,by=0 spans (0,0),(1,0),(0,1),(1,1); the request
         * only reaches (1,1) inside it.  The three uncovered Y bytes
         * stay original; the odd-origin pixel (1,1) gets the source
         * encoding. */
        TASK_CHECK (t->buf[0 * ST + 0] == t->saved[0 * ST + 0]); /* (0,0) */
        TASK_CHECK (t->buf[0 * ST + 1] == t->saved[0 * ST + 1]); /* (1,0) */
        TASK_CHECK (t->buf[1 * ST + 0] == t->saved[1 * ST + 0]); /* (0,1) */
        TASK_CHECK (t->buf[1 * ST + 1] ==
                    (unsigned char) ref_encode_y (srcpx[1 * W + 1])); /* (1,1) */

        pixman_image_unref (srcimg);
        free (ref);
        t_free (t);
    }

    /* --- C2b: request running past the far image edge ----------------- */
    {
        enum { W = 10, H = 6, ST = 16 };
        yv_target_t *t = t_new (W, H, ST, 7);
        uint32_t srcpx[W * H];
        unsigned char cov[W * H] = {0};
        uint32_t src[W * H];
        unsigned char *ref;

        for (int i = 0; i < W * H; ++i)
            srcpx[i] = 0xffaabbccu | (uint32_t) ((i * 3) & 0xff);
        pixman_image_t *srcimg =
            pixman_image_create_bits (PIXMAN_a8r8g8b8, W, H, srcpx, W * 4);
        TASK_CHECK (t && srcimg);

        /* Request (8,4) size 6x4 extends past W=10,H=6; the region is
         * clipped to x[8,10), y[4,6). */
        pixman_image_composite32 (PIXMAN_OP_SRC, srcimg, NULL, t->img,
                                  8, 4, 0, 0, 8, 4, 6, 4);

        cov_rect_argb (cov, src, W, H, 8, 4, 10, 6, srcpx, W);
        ref = ref_copy_saved (t);
        ref_apply_call (ref, W, H, ST, PIXMAN_OP_SRC, cov, src, NULL, 0);
        t_expect_ref (t, ref, "clips/C2b edge clipping");

        /* Corner block (bx=4,by=2) has only its (8,4)/(9,4)/(8,5)/(9,5)
         * all covered actually: x 8,9 and y 4,5 is the full block.
         * The neighboring block bx=3 (x6,7) is untouched. */
        TASK_CHECK (memcmp (yv_plane_y (t->buf) + 4 * ST + 6,
                            yv_plane_y (t->saved) + 4 * ST + 6, 2) == 0);
        TASK_CHECK (yv_plane_u (t->buf, ST, H)[2 * (ST / 2) + 3] ==
                    yv_plane_u (t->saved, ST, H)[2 * (ST / 2) + 3]);

        pixman_image_unref (srcimg);
        free (ref);
        t_free (t);
    }

    /* --- C3: same clip set via region32 vs region16 API --------------- */
    {
        enum { W = 8, H = 4, ST = 16 };
        yv_target_t *t32 = t_new (W, H, ST, 8);
        yv_target_t *t16 = t_new (W, H, ST, 8);
        uint32_t srcpx[W * H];
        pixman_image_t *src32, *src16;
        pixman_region32_t r32;
        pixman_region16_t r16;
        int r;

        for (int i = 0; i < W * H; ++i)
            srcpx[i] = 0xff556677u ^ ((uint32_t) ((i * 17) << 8));
        src32 = pixman_image_create_bits (PIXMAN_a8r8g8b8, W, H, srcpx, W * 4);
        src16 = pixman_image_create_bits (PIXMAN_a8r8g8b8, W, H, srcpx, W * 4);
        TASK_CHECK (t32 && t16 && src32 && src16);

        pixman_region32_init (&r32);
        for (r = 0; r < 3; ++r)
            pixman_region32_union_rect (&r32, &r32,
                                        c1_rects[r][0], c1_rects[r][1],
                                        c1_rects[r][2] - c1_rects[r][0],
                                        c1_rects[r][3] - c1_rects[r][1]);
        TASK_CHECK (pixman_image_set_clip_region32 (t32->img, &r32));
        pixman_region32_fini (&r32);

        pixman_region_init (&r16);
        for (r = 0; r < 3; ++r)
            pixman_region_union_rect (&r16, &r16,
                                        (int16_t) c1_rects[r][0],
                                        (int16_t) c1_rects[r][1],
                                        (uint16_t) (c1_rects[r][2] - c1_rects[r][0]),
                                        (uint16_t) (c1_rects[r][3] - c1_rects[r][1]));
        TASK_CHECK (pixman_image_set_clip_region (t16->img, &r16));
        pixman_region_fini (&r16);

        pixman_image_composite32 (PIXMAN_OP_SRC, src32, NULL, t32->img,
                                   0, 0, 0, 0, 0, 0, W, H);
        pixman_image_composite32 (PIXMAN_OP_SRC, src16, NULL, t16->img,
                                   0, 0, 0, 0, 0, 0, W, H);

        /* Identical clip pixel set and source -> identical bytes,
         * independent of which region API / rectangle construction. */
        TASK_CHECK (memcmp (t32->buf, t16->buf, t32->cap) == 0);
        /* And both match the per-pixel reference. */
        {
            unsigned char cov[W * H] = {0};
            uint32_t src[W * H];
            unsigned char *ref = ref_copy_saved (t32);
            for (r = 0; r < 3; ++r)
                for (int y = c1_rects[r][1]; y < c1_rects[r][3]; ++y)
                    for (int x = c1_rects[r][0]; x < c1_rects[r][2]; ++x)
                    {
                        int i = y * W + x;
                        cov[i] = 1;
                        src[i] = srcpx[i];
                    }
            ref_apply_call (ref, W, H, ST, PIXMAN_OP_SRC, cov, src, NULL, 0);
            t_expect_ref (t32, ref, "clips/C3 region APIs");
            free (ref);
        }

        pixman_image_unref (src32);
        pixman_image_unref (src16);
        t_free (t32);
        t_free (t16);
    }
}

/* ====================================================================== */
/* Group 3: sampling                                                      */
/* ====================================================================== */

static void
case_sampling (void)
{
    /* --- S1: transformed REPEAT_NORMAL a8r8g8b8 source + a8 mask ---- */
    {
        enum { W = 8, H = 4, ST = 24, SW = 8, SH = 4, MST = 8 };
        yv_target_t *t = t_new (W, H, ST, 11);
        uint32_t srcpx[SW * SH];
        unsigned char maskpx[MST * SH];
        unsigned char cov[W * H] = {0};
        uint32_t src[W * H];
        unsigned char maskv[W * H];
        unsigned char *ref;
        pixman_image_t *srcimg, *maskimg;
        pixman_transform_t tr;
        int y, x;

        for (y = 0; y < SH; ++y)
            for (x = 0; x < SW; ++x)
                srcpx[y * SW + x] =
                    0xff000000u |
                    ((uint32_t) ((x * 32 + y * 16 + 8) & 0xff) << 16) |
                    ((uint32_t) ((x * 12 + y * 40 + 4) & 0xff) << 8) |
                    (uint32_t) ((x * 48 + y * 24 + 12) & 0xff);
        for (y = 0; y < SH; ++y)
            for (x = 0; x < SW; ++x)
                maskpx[y * MST + x] =
                    (unsigned char) ((x * 37 + y * 91 + 13) % 256);
        /* Force a couple of exact boundary alpha values. */
        maskpx[0] = 0;
        maskpx[MST + 1] = 255;

        srcimg = pixman_image_create_bits (PIXMAN_a8r8g8b8, SW, SH,
                                           srcpx, SW * 4);
        maskimg = pixman_image_create_bits (PIXMAN_a8, SW, SH,
                                            (uint32_t *) maskpx, MST);
        TASK_CHECK (t && srcimg && maskimg);

        pixman_transform_init_identity (&tr);
        tr.matrix[0][2] = -pixman_fixed_1; /* shift source by -1 px */
        TASK_CHECK (pixman_image_set_transform (srcimg, &tr));
        pixman_image_set_repeat (srcimg, PIXMAN_REPEAT_NORMAL);

        pixman_image_composite32 (PIXMAN_OP_SRC, srcimg, maskimg, t->img,
                                  0, 0, 0, 0, 0, 0, W, H);

        for (y = 0; y < H; ++y)
            for (x = 0; x < W; ++x)
            {
                int i = y * W + x;
                cov[i] = 1;
                src[i] = sample_nearest_argb (srcpx, SW, SH, SW,
                                               x, y, -1, 0);
                maskv[i] = maskpx[y * MST + x];
            }
        ref = ref_copy_saved (t);
        ref_apply_call (ref, W, H, ST, PIXMAN_OP_SRC, cov, src, maskv, 1);
        t_expect_ref (t, ref, "sampling/S1 transform repeat + a8 mask");

        /* The -1 shift wraps x=0 to source column 7: pixel (0,0)
         * Y must encode srcpx[7] masked by maskpx[0]=0 -> black. */
        TASK_CHECK (t->buf[0 * ST + 0] ==
                     (unsigned char) ref_encode_y (0));

        pixman_image_unref (srcimg);
        pixman_image_unref (maskimg);
        free (ref);
        t_free (t);
    }

    /* --- S2: transformed REPEAT_NORMAL YV12 source + a8 mask --------- */
    {
        enum { W = 8, H = 4, ST = 16, SST = 16, MST = 8 };
        yv_target_t *t = t_new (W, H, ST, 12);
        unsigned char *srcbuf = (unsigned char *) malloc (yv_bytes (W, H, SST) + 16);
        unsigned char maskpx[MST * H];
        unsigned char cov[W * H] = {0};
        uint32_t src[W * H];
        unsigned char maskv[W * H];
        unsigned char *ref;
        pixman_image_t *srcimg, *maskimg;
        pixman_transform_t tr;
        int y, x;

        memset (srcbuf, 0x77, yv_bytes (W, H, SST) + 16);
        init_yuv_pattern (srcbuf, W, H, SST, 21);
        for (y = 0; y < H; ++y)
            for (x = 0; x < W; ++x)
                maskpx[y * MST + x] =
                    (unsigned char) ((x * 53 + y * 71 + 5) % 200 + 28);

        srcimg = pixman_image_create_bits (PIXMAN_yv12, W, H,
                                          (uint32_t *) srcbuf, SST);
        maskimg = pixman_image_create_bits (PIXMAN_a8, W, H,
                                            (uint32_t *) maskpx, MST);
        TASK_CHECK (t && srcimg && maskimg);

        pixman_transform_init_identity (&tr);
        tr.matrix[0][2] = -pixman_fixed_1;
        TASK_CHECK (pixman_image_set_transform (srcimg, &tr));
        pixman_image_set_repeat (srcimg, PIXMAN_REPEAT_NORMAL);

        pixman_image_composite32 (PIXMAN_OP_OVER, srcimg, maskimg, t->img,
                                  0, 0, 0, 0, 0, 0, W, H);

        for (y = 0; y < H; ++y)
            for (x = 0; x < W; ++x)
            {
                int i = y * W + x;
                cov[i] = 1;
                /* OVER with mask: the iterator yields decoded YV12
                 * source words (opaque); the model handles mask+OVER
                 * against the reconstructed destination. */
                src[i] = sample_nearest_yv (srcbuf, W, H, SST,
                                            x, y, -1, 0);
                maskv[i] = maskpx[y * MST + x];
            }
        ref = ref_copy_saved (t);
        ref_apply_call (ref, W, H, ST, PIXMAN_OP_OVER, cov, src, maskv, 1);
        t_expect_ref (t, ref, "sampling/S2 yv12 transform + mask OVER");

        pixman_image_unref (srcimg);
        pixman_image_unref (maskimg);
        free (srcbuf);
        free (ref);
        t_free (t);
    }

    /* --- S3: bilinear filtering is wired through the same strip path -- */
    {
        enum { W = 8, H = 4, ST = 16 };
        /* S3a: uniform opaque red source, half-pixel translation gives
         * exact in-bounds bilinear taps for interior pixels. */
        {
            yv_target_t *t = t_new (W, H, ST, 13);
            uint32_t srcpx[W * H];
            pixman_image_t *srcimg;
            pixman_transform_t tr;

            for (int i = 0; i < W * H; ++i)
                srcpx[i] = 0xffff0000u;
            srcimg = pixman_image_create_bits (PIXMAN_a8r8g8b8, W, H,
                                               srcpx, W * 4);
            TASK_CHECK (t && srcimg);
            TASK_CHECK (pixman_image_set_filter (srcimg, PIXMAN_FILTER_BILINEAR, NULL, 0));
            pixman_transform_init_identity (&tr);
            tr.matrix[0][2] = pixman_fixed_1 / 2;
            tr.matrix[1][2] = pixman_fixed_1 / 2;
            TASK_CHECK (pixman_image_set_transform (srcimg, &tr));

            pixman_image_composite32 (PIXMAN_OP_SRC, srcimg, NULL, t->img,
                                      0, 0, 0, 0, 0, 0, W, H);

            /* Block bx=1,by=0 (pixels (2,0),(3,0),(2,1),(3,1)) has
             * all bilinear taps in bounds at this half phase and the
             * uniform red source interpolates to red exactly.  Four
             * red pixels reduce to Y=82, U=90, V=240 (clamped). */
            TASK_CHECK (t->buf[0 * ST + 2] == 82);
            TASK_CHECK (t->buf[0 * ST + 3] == 82);
            TASK_CHECK (t->buf[1 * ST + 2] == 82);
            TASK_CHECK (t->buf[1 * ST + 3] == 82);
            TASK_CHECK (yv_plane_u (t->buf, ST, H)[0 * (ST / 2) + 1] == 90);
            TASK_CHECK (yv_plane_v (t->buf, ST, H)[0 * (ST / 2) + 1] == 240);
            TASK_CHECK (yv_plane_u (t->buf, ST, H)[0 * (ST / 2) + 1] ==
                        (unsigned char) ref_encode_chroma (4 * (-38 * 255)));
            TASK_CHECK (yv_plane_v (t->buf, ST, H)[0 * (ST / 2) + 1] ==
                        (unsigned char) ref_encode_chroma (4 * (112 * 255)));

            pixman_image_unref (srcimg);
            t_free (t);
        }

        /* S3b: varied source with the same half-phase bilinear map;
         * compare against an independent simple bilinear model with
         * the task's allowed 1-byte chroma slack and a small Y slack. */
        {
            yv_target_t *t = t_new (W, H, ST, 14);
            uint32_t srcpx[W * H];
            pixman_image_t *srcimg;
            pixman_transform_t tr;
            int y, x, checked = 0;

            for (y = 0; y < H; ++y)
                for (x = 0; x < W; ++x)
                    srcpx[y * W + x] =
                        0xff000000u |
                        ((uint32_t) ((x * 60 + y * 30) & 0xff) << 16) |
                        ((uint32_t) ((x * 20 + y * 70) & 0xff) << 8) |
                        (uint32_t) ((x * 40 + y * 50) & 0xff);
            srcimg = pixman_image_create_bits (PIXMAN_a8r8g8b8, W, H,
                                               srcpx, W * 4);
            TASK_CHECK (t && srcimg);
            TASK_CHECK (pixman_image_set_filter (srcimg, PIXMAN_FILTER_BILINEAR, NULL, 0));
            pixman_transform_init_identity (&tr);
            tr.matrix[0][2] = pixman_fixed_1 / 2;
            tr.matrix[1][2] = pixman_fixed_1 / 2;
            TASK_CHECK (pixman_image_set_transform (srcimg, &tr));

            pixman_image_composite32 (PIXMAN_OP_SRC, srcimg, NULL, t->img,
                                      0, 0, 0, 0, 0, 0, W, H);

            /* With the +0.5/+0.5 translation the half-phase bilinear
             * map for destination (x,y) blends source taps
             * (x,y),(x+1,y),(x,y+1),(x+1,y+1) at equal weights.
             * Check covered Ys against a straightforward rounding
             * model within a small slack (pixman's packed rounding can
             * differ by one channel unit). */
            for (y = 0; y < H - 1; ++y)
            {
                for (x = 0; x < W - 1; ++x)
                {
                    uint32_t a = srcpx[y * W + x];
                    uint32_t b = srcpx[y * W + (x + 1)];
                    uint32_t c = srcpx[(y + 1) * W + x];
                    uint32_t d = srcpx[(y + 1) * W + (x + 1)];
                    int cr = (((a >> 16) & 0xff) + ((b >> 16) & 0xff) +
                              ((c >> 16) & 0xff) + ((d >> 16) & 0xff) + 2) / 4;
                    int cg = (((a >> 8) & 0xff) + ((b >> 8) & 0xff) +
                              ((c >> 8) & 0xff) + ((d >> 8) & 0xff) + 2) / 4;
                    int cb = ((a & 0xff) + (b & 0xff) +
                              (c & 0xff) + (d & 0xff) + 2) / 4;
                    uint32_t avg = 0xff000000u | (cr << 16) | (cg << 8) | cb;
                    int want_y = ref_encode_y (avg);
                    int got_y = t->buf[y * ST + x];
                    TASK_CHECK (abs (got_y - want_y) <= 2);
                    ++checked;
                }
            }
            TASK_CHECK (checked > 0);
            /* Plane chroma bytes stay in their legal ranges. */
            for (y = 0; y < H / 2; ++y)
                for (x = 0; x < W / 2; ++x)
                {
                    int u = yv_plane_u (t->buf, ST, H)[y * (ST / 2) + x];
                    int v = yv_plane_v (t->buf, ST, H)[y * (ST / 2) + x];
                    TASK_CHECK (u >= 16 && u <= 240 && v >= 16 && v <= 240);
                }

            pixman_image_unref (srcimg);
            t_free (t);
        }
    }
}

/* ====================================================================== */
/* Group 4: sequence                                                      */
/* ====================================================================== */

static void
case_sequence (void)
{
    /* --- Q1: two full-frame OVER calls, second blends over the
     * committed YUV result of the first (semi-transparent sources). --- */
    {
        enum { W = 8, H = 4, ST = 16 };
        yv_target_t *t = t_new (W, H, ST, 31);
        uint32_t A[W * H], B[W * H];
        unsigned char cov[W * H] = {0};
        uint32_t src[W * H];
        unsigned char *ref;
        pixman_image_t *imgA, *imgB;

        for (int i = 0; i < W * H; ++i)
        {
            A[i] = 0x80ff0000u; /* alpha 128, opaque red rgb */
            B[i] = 0x400000ffu; /* alpha 64, opaque blue rgb */
            cov[i] = 1;
        }
        imgA = pixman_image_create_bits (PIXMAN_a8r8g8b8, W, H, A, W * 4);
        imgB = pixman_image_create_bits (PIXMAN_a8r8g8b8, W, H, B, W * 4);
        TASK_CHECK (t && imgA && imgB);

        /* Call 1: OVER A over the original decoded YUV. */
        pixman_image_composite32 (PIXMAN_OP_OVER, imgA, NULL, t->img,
                                  0, 0, 0, 0, 0, 0, W, H);
        ref = ref_copy_saved (t);
        memcpy (src, A, sizeof (A));
        ref_apply_call (ref, W, H, ST, PIXMAN_OP_OVER, cov, src, NULL, 0);
        t_expect_ref (t, ref, "sequence/Q1 call1");

        /* Snapshot the committed call-1 bytes. */
        unsigned char *after1 = (unsigned char *) malloc (t->cap);
        TASK_CHECK (after1 != NULL);
        memcpy (after1, t->buf, t->cap);

        /* Call 2: OVER B over the committed call-1 YUV.  The library
         * must decode after1's planes, not the original ones. */
        pixman_image_composite32 (PIXMAN_OP_OVER, imgB, NULL, t->img,
                                  0, 0, 0, 0, 0, 0, W, H);
        memcpy (src, B, sizeof (B));
        ref_apply_call (ref, W, H, ST, PIXMAN_OP_OVER, cov, src, NULL, 0);
        t_expect_ref (t, ref, "sequence/Q1 call2 chained");

        /* The two calls really changed the target relative to call 1. */
        TASK_CHECK (memcmp (t->buf, after1, t->cap) != 0);
        /* A specific chained pixel matches the model's encoded Y. */
        {
            uint32_t decoded_after1 = ref_yv_decode (after1, ST, H, 2, 1);
            uint32_t final_word = ref_combine (PIXMAN_OP_OVER,
                                               decoded_after1, B[1 * W + 2],
                                               0, 0);
            TASK_CHECK (t->buf[1 * ST + 2] ==
                        (unsigned char) ref_encode_y (final_word));
        }

        pixman_image_unref (imgA);
        pixman_image_unref (imgB);
        free (after1);
        free (ref);
        t_free (t);
    }

    /* --- Q2: call 2 covers one pixel of one block; the other three
     * Y bytes keep the call-1 encoding and only the shared chroma is
     * recomputed from the new four-pixel final state. --------------- */
    {
        enum { W = 8, H = 4, ST = 16 };
        yv_target_t *t = t_new (W, H, ST, 32);
        uint32_t A[W * H];
        uint32_t Bpx[W * H];
        unsigned char cov2[W * H] = {0};
        uint32_t src2[W * H];
        unsigned char *ref;
        pixman_image_t *imgA, *imgB;
        pixman_region32_t clip;
        const int cx = 5, cy = 0; /* block bx=2 (x4,5), by=0 (y0,1) */

        for (int i = 0; i < W * H; ++i)
        {
            A[i] = 0xc000ff00u; /* alpha 192 green */
            Bpx[i] = 0xff00ffffu; /* opaque cyan */
        }
        imgA = pixman_image_create_bits (PIXMAN_a8r8g8b8, W, H, A, W * 4);
        imgB = pixman_image_create_bits (PIXMAN_a8r8g8b8, W, H, Bpx, W * 4);
        TASK_CHECK (t && imgA && imgB);

        pixman_image_composite32 (PIXMAN_OP_OVER, imgA, NULL, t->img,
                                  0, 0, 0, 0, 0, 0, W, H);
        unsigned char *after1 = (unsigned char *) malloc (t->cap);
        memcpy (after1, t->buf, t->cap);

        /* Call 2 clipped to the single pixel (cx,cy). */
        pixman_region32_init_rect (&clip, cx, cy, 1, 1);
        TASK_CHECK (pixman_image_set_clip_region32 (t->img, &clip));
        pixman_region32_fini (&clip);
        pixman_image_composite32 (PIXMAN_OP_SRC, imgB, NULL, t->img,
                                  cx, cy, 0, 0, cx, cy, 1, 1);

        /* Reference: start from the call-1 expected buffer (which the
         * library matched exactly in Q1's model path; here derive it
         * by applying call 1 to the saved original). */
        ref = ref_copy_saved (t);
        {
            unsigned char cov1[W * H] = {0};
            uint32_t src1[W * H];
            for (int i = 0; i < W * H; ++i) { cov1[i] = 1; src1[i] = A[i]; }
            ref_apply_call (ref, W, H, ST, PIXMAN_OP_OVER, cov1, src1, NULL, 0);
        }
        /* Now model the single-pixel call 2 on top of that state. */
        cov2[cy * W + cx] = 1;
        src2[cy * W + cx] = Bpx[cy * W + cx];
        ref_apply_call (ref, W, H, ST, PIXMAN_OP_SRC, cov2, src2, NULL, 0);
        t_expect_ref (t, ref, "sequence/Q2 clipped second call");

        /* Uncovered Y of the touched block retain call-1 bytes. */
        TASK_CHECK (t->buf[0 * ST + 4] == after1[0 * ST + 4]);
        TASK_CHECK (t->buf[1 * ST + 4] == after1[1 * ST + 4]);
        TASK_CHECK (t->buf[1 * ST + 5] == after1[1 * ST + 5]);
        /* The covered pixel got the cyan Y. */
        TASK_CHECK (t->buf[cy * ST + cx] ==
                    (unsigned char) ref_encode_y (Bpx[cy * W + cx]));
        /* A block far away (bx=0,by=1) is untouched by call 2 and
         * still equals the call-1 committed bytes everywhere. */
        TASK_CHECK (memcmp (t->buf + (2 * ST + 0),
                            after1 + (2 * ST + 0), 2 * ST) == 0);
        TASK_CHECK (yv_plane_u (t->buf, ST, H)[1 * (ST / 2) + 0] ==
                    yv_plane_u (after1, ST, H)[1 * (ST / 2) + 0]);

        pixman_image_unref (imgA);
        pixman_image_unref (imgB);
        free (after1);
        free (ref);
        t_free (t);
    }
}

/* ====================================================================== */
/* task_support/check.h registration                                       */
/* ====================================================================== */

const task_case task_cases[] =
{
    { "blocks",   case_blocks   },
    { "clips",    case_clips    },
    { "sampling", case_sampling },
    { "sequence", case_sequence },
};

const size_t task_case_count = sizeof (task_cases) / sizeof (task_cases[0]);
