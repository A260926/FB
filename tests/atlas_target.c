/*
 * Tests for plutovg_paint_create_atlas_texture.
 *
 * Every drawing case is compared against an independently generated full
 * logical-frame image: the reference renderer below performs the same
 * documented bilinear sampling in floating point, using a plain full-frame
 * surface instead of a trimmed/rotated atlas. This decouples the expected
 * values from the implementation's atlas indexing.
 */
#include "plutovg.h"
#include "task_support/check.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TOLERANCE 2

typedef struct {
    int width;
    int height;
    int stride;
    uint32_t* data;
} image_t;

static image_t image_create(int width, int height)
{
    image_t image;
    image.width = width;
    image.height = height;
    image.stride = width * 4;
    image.data = calloc((size_t)width * height, sizeof(uint32_t));
    return image;
}

static void image_destroy(image_t* image)
{
    free(image->data);
}

static plutovg_surface_t* image_as_surface(const image_t* image)
{
    return plutovg_surface_create_for_data((unsigned char*)image->data, image->width, image->height, image->stride);
}

/* ------------------------------------------------------------------------- */
/* Reference renderer: plain full-frame surface, bilinear sampling.           */
/* ------------------------------------------------------------------------- */

static inline uint32_t interp256(uint32_t x, uint32_t a, uint32_t y, uint32_t b)
{
    uint32_t t = (x & 0xff00ff) * a + (y & 0xff00ff) * b;
    t >>= 8;
    t &= 0xff00ff;
    x = ((x >> 8) & 0xff00ff) * a + ((y >> 8) & 0xff00ff) * b;
    x &= 0xff00ff00;
    x |= t;
    return x;
}

static uint32_t bilinear_pixel(const image_t* frame, float fx, float fy, bool tiled)
{
    float tx = fx - 0.5f;
    float ty = fy - 0.5f;
    int u0 = (int)floorf(tx);
    int v0 = (int)floorf(ty);
    float sx = tx - (float)u0;
    float sy = ty - (float)v0;
    uint32_t wx = (uint32_t)(sx * 256.f);
    uint32_t wy = (uint32_t)(sy * 256.f);
    if(wx > 255) wx = 255;
    if(wy > 255) wy = 255;

    int xs[2] = {u0, u0 + 1};
    int ys[2] = {v0, v0 + 1};
    if(tiled) {
        for(int k = 0; k < 2; ++k) {
            xs[k] = ((xs[k] % frame->width) + frame->width) % frame->width;
            ys[k] = ((ys[k] % frame->height) + frame->height) % frame->height;
        }
    }

    uint32_t samples[4];
    for(int row = 0; row < 2; ++row) {
        for(int col = 0; col < 2; ++col) {
            int index = row * 2 + col;
            int px = xs[col];
            int py = ys[row];
            if(px < 0 || px >= frame->width || py < 0 || py >= frame->height) {
                samples[index] = 0;
            } else {
                samples[index] = frame->data[py * (frame->stride / 4) + px];
            }
        }
    }

    /* Same two-pass 16.8 fixed point interpolation as the implementation. */
    uint32_t tl = samples[0], tr = samples[1], bl = samples[2], br = samples[3];
    uint32_t idistx = 256 - wx;
    uint32_t idisty = 256 - wy;
    uint32_t top = interp256(tl, idistx, tr, wx);
    uint32_t bottom = interp256(bl, idistx, br, wx);
    return interp256(top, idisty, bottom, wy);
}

static inline int reduce_channel(int v, int a)
{
    /* BYTE_MUL: round((v * a) / 255). */
    return (v * a + 128) / 255;
}

static uint32_t apply_const_alpha(uint32_t pixel, int const_alpha)
{
    if(const_alpha >= 255)
        return pixel;
    int a = (pixel >> 24) & 0xff;
    int r = (pixel >> 16) & 0xff;
    int g = (pixel >> 8) & 0xff;
    int b = pixel & 0xff;
    return ((uint32_t)reduce_channel(a, const_alpha) << 24) |
        ((uint32_t)reduce_channel(r, const_alpha) << 16) |
        ((uint32_t)reduce_channel(g, const_alpha) << 8) |
        (uint32_t)reduce_channel(b, const_alpha);
}

static void reference_render(image_t* dest, const image_t* frame, const plutovg_matrix_t* paint_matrix,
    const plutovg_matrix_t* canvas_matrix, bool tiled, const plutovg_rect_t* clip, float opacity,
    unsigned char* skip)
{
    /* device pixel -> frame coordinates, like the implementation */
    plutovg_matrix_t m = *paint_matrix;
    plutovg_matrix_multiply(&m, &m, canvas_matrix);
    plutovg_matrix_invert(&m, &m);

    int const_alpha = (int)lroundf(opacity * 256.f);
    int effective = (255 * const_alpha) >> 8;
    bool own_skip = false;
    if(skip == NULL) {
        skip = calloc((size_t)dest->width * dest->height, 1);
        own_skip = true;
    }

    for(int y = 0; y < dest->height; ++y) {
        for(int x = 0; x < dest->width; ++x) {
            if(clip) {
                /* Clip coverage is handled by the rasterizer. Fully covered
                 * interior pixels are sampled; fully clipped exterior pixels
                 * and the anti-aliased one-pixel boundary band are skipped and
                 * left transparent in the reference. */
                bool inside = x >= clip->x && (x + 1) <= clip->x + clip->w &&
                    y >= clip->y && (y + 1) <= clip->y + clip->h;
                if(!inside) {
                    skip[y * dest->width + x] = 1;
                    continue;
                }
            }
            float dx = x + 0.5f;
            float dy = y + 0.5f;
            float fx = m.a * dx + m.c * dy + m.e;
            float fy = m.b * dx + m.d * dy + m.f;
            dest->data[y * (dest->stride / 4) + x] = apply_const_alpha(bilinear_pixel(frame, fx, fy, tiled), effective);
        }
    }

    /* Encode skipped pixels as fully transparent so comparisons inside a clip
     * ignore the anti-aliased edge band. Destination is cleared beforehand, so
     * no extra work is needed. */
    if(own_skip)
        free(skip);
}

static void compare_images(const image_t* actual, const image_t* expected, const char* label, int line, const unsigned char* skip)
{
    int compared = 0;
    for(int y = 0; y < actual->height; ++y) {
        for(int x = 0; x < actual->width; ++x) {
            if(skip && skip[y * actual->width + x])
                continue;
            ++compared;
            uint32_t a = actual->data[y * (actual->stride / 4) + x];
            uint32_t e = expected->data[y * (expected->stride / 4) + x];
            for(int c = 0; c < 4; ++c) {
                int shift = 24 - c * 8;
                int av = (a >> shift) & 0xff;
                int ev = (e >> shift) & 0xff;
                if(abs(av - ev) > TOLERANCE) {
                    fprintf(stderr, "MISMATCH %s line %d pixel (%d,%d) channel %d: got %d expected %d (actual %08x expected %08x)\n",
                        label, line, x, y, c, av, ev, a, e);
                    task_check(0, label, __FILE__, __LINE__);
                    return;
                }
            }
        }
    }

    /* Guard against a vacuous pass when every pixel was skipped. */
    if(compared == 0) {
        fprintf(stderr, "VACUOUS %s line %d: no pixels compared\n", label, line);
        task_check(0, label, __FILE__, __LINE__);
        return;
    }

    task_check(1, label, __FILE__, __LINE__);
}

/* ------------------------------------------------------------------------- */
/* Full logical frame generator.                                              */
/* ------------------------------------------------------------------------- */

static uint32_t make_texel(int x, int y, uint32_t seed)
{
    /* Content-dependent alpha so trimming and filtering are visible. */
    uint32_t a;
    if((x + y) % 5 == 0) {
        a = 0;
    } else if((x * y) % 4 == 0) {
        a = 0x80;
    } else {
        a = 0xff;
    }
    /* Premultiplied opaque-ish colors; ignored where alpha is 0. */
    uint32_t r = ((uint32_t)((x * 37 + y * 11 + (int)seed * 5 + 17)) & 0xff) | (a ? 0x01 : 0);
    uint32_t g = ((uint32_t)((x * 13 + y * 91 + (int)seed * 7 + 53)) & 0xff) | (a ? 0x01 : 0);
    uint32_t b = ((uint32_t)((x * 71 + y * 3 + (int)seed * 3 + 101)) & 0xff) | (a ? 0x01 : 0);
    uint32_t pr = (r * a) / 255;
    uint32_t pg = (g * a) / 255;
    uint32_t pb = (b * a) / 255;
    return (a << 24) | (pr << 16) | (pg << 8) | pb;
}

/* Generate a logical frame where the trim rectangle is filled with texels and
 * everything outside it is transparent (the trimmed border). */
static image_t generate_frame(int frame_width, int frame_height, int trim_x, int trim_y,
    int trim_width, int trim_height, uint32_t seed)
{
    image_t frame = image_create(frame_width, frame_height);
    for(int y = 0; y < frame_height; ++y) {
        for(int x = 0; x < frame_width; ++x) {
            if(x >= trim_x && x < trim_x + trim_width && y >= trim_y && y < trim_y + trim_height) {
                frame.data[y * (frame.stride / 4) + x] = make_texel(x - trim_x, y - trim_y, seed);
            } else {
                frame.data[y * (frame.stride / 4) + x] = 0;
            }
        }
    }
    return frame;
}

/* Pack the logical content into an atlas at the given location, optionally
 * rotated 90 degrees clockwise. Neighbouring atlas pixels are filled with a
 * sentinel (opaque magenta) to detect leakage from adjacent frames/padding. */
static image_t pack_atlas(int atlas_width, int atlas_height, const image_t* frame,
    int atlas_x, int atlas_y, int trim_x, int trim_y, int trim_width, int trim_height, bool rotated)
{
    image_t atlas = image_create(atlas_width, atlas_height);
    for(int i = 0; i < atlas_width * atlas_height; ++i) {
        atlas.data[i] = 0xffff00ff;
    }

    for(int j = 0; j < trim_height; ++j) {
        for(int i = 0; i < trim_width; ++i) {
            uint32_t texel = frame->data[(trim_y + j) * (frame->stride / 4) + (trim_x + i)];
            int px, py;
            if(rotated) {
                px = atlas_x + trim_height - 1 - j;
                py = atlas_y + i;
            } else {
                px = atlas_x + i;
                py = atlas_y + j;
            }
            atlas.data[py * (atlas.stride / 4) + px] = texel;
        }
    }
    return atlas;
}

/* ------------------------------------------------------------------------- */
/* Drawing helpers.                                                           */
/* ------------------------------------------------------------------------- */

static void set_identity(plutovg_matrix_t* m)
{
    plutovg_matrix_init_identity(m);
}

typedef enum {
    DRAW_PAINT,
    DRAW_FILL,
    DRAW_STROKE
} draw_mode_t;

/* Draw a paint over the whole destination, optionally through a fill path and
 * a clip with fractional coordinates. */
static void draw_with_paint(image_t* dest, plutovg_paint_t* paint, const plutovg_matrix_t* canvas_matrix,
    const plutovg_rect_t* clip, draw_mode_t mode)
{
    plutovg_surface_t* surface = image_as_surface(dest);
    plutovg_canvas_t* canvas = plutovg_canvas_create(surface);
    plutovg_canvas_set_paint(canvas, paint);
    /* Establish the clip in device space first (identity matrix), then apply
     * the canvas matrix used for sampling. This keeps the reference clip
     * axis-aligned while still exercising non-trivial sampling transforms. */
    if(clip) {
        plutovg_canvas_rect(canvas, clip->x, clip->y, clip->w, clip->h);
        plutovg_canvas_clip(canvas);
    }
    if(canvas_matrix)
        plutovg_canvas_set_matrix(canvas, canvas_matrix);
    if(mode == DRAW_STROKE) {
        plutovg_canvas_set_line_width(canvas, 6.f);
        plutovg_canvas_stroke_rect(canvas, 2.5f, 2.5f, dest->width - 5.f, dest->height - 5.f);
    } else if(mode == DRAW_FILL) {
        plutovg_canvas_rect(canvas, 0, 0, dest->width, dest->height);
        plutovg_canvas_fill(canvas);
    } else {
        plutovg_canvas_paint(canvas);
    }
    plutovg_canvas_destroy(canvas);
    plutovg_surface_destroy(surface);
}

static plutovg_paint_t* create_atlas_paint(const image_t* atlas, const plutovg_atlas_frame_t* frame,
    plutovg_texture_type_t type, float opacity, const plutovg_matrix_t* matrix)
{
    plutovg_surface_t* surface = image_as_surface(atlas);
    plutovg_paint_t* paint = plutovg_paint_create_atlas_texture(surface, frame, type, opacity, matrix);
    plutovg_surface_destroy(surface);
    return paint;
}

/* Write one premultiplied ARGB texel through a separate canvas, so the change
 * comes from outside the paint's own drawing path. */
static void paint_texel_via_canvas(const image_t* atlas, int x, int y, uint32_t argb)
{
    plutovg_surface_t* surface = image_as_surface(atlas);
    plutovg_canvas_t* canvas = plutovg_canvas_create(surface);
    plutovg_color_t color;
    plutovg_color_init_argb32(&color, argb);
    plutovg_canvas_set_color(canvas, &color);
    plutovg_canvas_set_operator(canvas, PLUTOVG_OPERATOR_SRC);
    plutovg_canvas_rect(canvas, x, y, 1, 1);
    plutovg_canvas_fill(canvas);
    plutovg_canvas_destroy(canvas);
    plutovg_surface_destroy(surface);
}

/* Convenience: run one atlas case and compare with the reference. */
static void run_case(const char* label, int atlas_width, int atlas_height, int frame_width, int frame_height,
    int trim_x, int trim_y, int trim_width, int trim_height, bool rotated,
    int atlas_x, int atlas_y, plutovg_texture_type_t type, float opacity,
    const plutovg_matrix_t* paint_matrix, const plutovg_matrix_t* canvas_matrix,
    const plutovg_rect_t* clip, draw_mode_t mode)
{
    image_t frame = generate_frame(frame_width, frame_height, trim_x, trim_y, trim_width, trim_height,
        (uint32_t)(trim_width * 3 + trim_height));
    image_t atlas = pack_atlas(atlas_width, atlas_height, &frame, atlas_x, atlas_y,
        trim_x, trim_y, trim_width, trim_height, rotated);

    plutovg_atlas_frame_t atlas_frame;
    atlas_frame.atlas_x = atlas_x;
    atlas_frame.atlas_y = atlas_y;
    atlas_frame.trim_width = trim_width;
    atlas_frame.trim_height = trim_height;
    atlas_frame.frame_width = frame_width;
    atlas_frame.frame_height = frame_height;
    atlas_frame.trim_x = trim_x;
    atlas_frame.trim_y = trim_y;
    atlas_frame.rotated = rotated;

    image_t actual = image_create(frame_width, frame_height);
    plutovg_matrix_t identity;
    set_identity(&identity);
    plutovg_matrix_t identity2;
    set_identity(&identity2);

    plutovg_paint_t* paint = create_atlas_paint(&atlas, &atlas_frame, type, opacity,
        paint_matrix ? paint_matrix : &identity);
    TASK_CHECK(paint != NULL);
    draw_with_paint(&actual, paint, canvas_matrix ? canvas_matrix : &identity2, clip, mode);
    plutovg_paint_destroy(paint);

    image_t expected = image_create(frame_width, frame_height);
    unsigned char* skip = calloc((size_t)frame_width * frame_height, 1);
    reference_render(&expected, &frame, paint_matrix ? paint_matrix : &identity,
        canvas_matrix ? canvas_matrix : &identity2, type == PLUTOVG_TEXTURE_TYPE_TILED, clip, opacity, skip);

    if(mode == DRAW_STROKE) {
        /* The stroke is the ring between the path outline expanded and shrunk by
         * half the line width. Compare pixels whose coverage is definitely full
         * (well inside the ring band) with the sampled texture, and pixels
         * definitely untouched (well inside the hole or outside the outer
         * rectangle) with transparency. The anti-aliased edge and corner bands,
         * which the reference does not model, are skipped. */
        const float half = 3.f, margin = 2.f;
        const float l = 2.5f - half, t = 2.5f - half;
        const float r = frame_width - 2.5f + half, b = frame_height - 2.5f + half;
        const float il = 2.5f + half, it = 2.5f + half;
        const float ir = frame_width - 2.5f - half, ib = frame_height - 2.5f - half;
        for(int y = 0; y < frame_height; ++y) {
            for(int x = 0; x < frame_width; ++x) {
                float px = x + 0.5f, py = y + 0.5f;
                bool solid_ring = px >= l + margin && px <= r - margin &&
                    py >= t + margin && py <= b - margin &&
                    !(px > il - margin && px < ir + margin && py > it - margin && py < ib + margin);
                bool untouched = (px < l - margin || px > r + margin || py < t - margin || py > b + margin) ||
                    (px > il + margin && px < ir - margin && py > it + margin && py < ib - margin);
                if(untouched) {
                    expected.data[y * (expected.stride / 4) + x] = 0;
                } else if(!solid_ring) {
                    skip[y * frame_width + x] = 1;
                }
                /* solid_ring: keep the sampled expectation */
            }
        }
    }

    compare_images(&actual, &expected, label, __LINE__, skip);
    free(skip);

    image_destroy(&expected);
    image_destroy(&actual);
    image_destroy(&atlas);
    image_destroy(&frame);
}

/* ------------------------------------------------------------------------- */
/* Test cases.                                                               */
/* ------------------------------------------------------------------------- */

static void test_mapping(void)
{
    plutovg_matrix_t identity;
    set_identity(&identity);

    /* Unrotated content with an asymmetric transparent border. */
    run_case("mapping-unrotated", 40, 32, 20, 20, 2, 3, 15, 11, false,
        1, 5, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, &identity, &identity, NULL, DRAW_PAINT);

    /* Rotated content where trim_width != trim_height. */
    run_case("mapping-rotated", 40, 32, 18, 22, 1, 4, 17, 9, true,
        3, 6, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, &identity, &identity, NULL, DRAW_PAINT);

    /* Translation-only placement of the frame in device space. */
    plutovg_matrix_t translate;
    plutovg_matrix_init_translate(&translate, 2, 1);
    run_case("mapping-translated", 40, 32, 20, 20, 2, 3, 15, 11, false,
        1, 5, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, &translate, &identity, NULL, DRAW_PAINT);

    /* Rotated with a negative logical placement and a non-swapping matrix. */
    plutovg_matrix_t skew;
    plutovg_matrix_init_shear(&skew, 0.2f, 0.1f);
    run_case("mapping-skew-rotated", 40, 32, 20, 20, 3, 2, 12, 14, true,
        22, 4, PLUTOVG_TEXTURE_TYPE_TILED, 1.f, &skew, &identity, NULL, DRAW_PAINT);

    /* Tiled sampling with a negative frame placement so every tap crosses
     * multiple periods in both axes. */
    plutovg_matrix_t negative;
    plutovg_matrix_init_translate(&negative, -37, -29);
    run_case("mapping-negative-periods", 40, 32, 16, 14, 2, 2, 11, 9, true,
        3, 2, PLUTOVG_TEXTURE_TYPE_TILED, 1.f, &negative, &identity, NULL, DRAW_PAINT);

    /* Unrotated content placed at negative device coordinates under a scale. */
    plutovg_matrix_t negative_scale;
    plutovg_matrix_init_scale(&negative_scale, 0.8f, 0.6f);
    plutovg_matrix_translate(&negative_scale, -21.5f, -17.25f);
    run_case("mapping-negative-plain", 40, 32, 20, 20, 3, 1, 14, 16, false,
        2, 8, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, &negative_scale, &identity, NULL, DRAW_PAINT);

    /* Fill path rather than canvass-wide paint. */
    run_case("mapping-fill", 40, 32, 20, 20, 2, 2, 16, 13, false,
        2, 3, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, &identity, &identity, NULL, DRAW_FILL);

    /* Stroke path drives the same atlas sampling chain as fill/paint. */
    run_case("mapping-stroke", 40, 32, 20, 20, 2, 3, 15, 11, false,
        1, 5, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, &identity, &identity, NULL, DRAW_STROKE);
}

static void test_filtering(void)
{
    plutovg_matrix_t identity;
    set_identity(&identity);

    /* Fractional scale so every tap has non-integer weights. */
    plutovg_matrix_t scale;
    plutovg_matrix_init_scale(&scale, 1.5f, 1.25f);
    run_case("filtering-scale", 48, 40, 24, 20, 2, 3, 19, 13, false,
        1, 4, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, &scale, &identity, NULL, DRAW_PAINT);

    /* Rotation introduces non-separable taps. */
    plutovg_matrix_t rotate;
    plutovg_matrix_init_rotate(&rotate, 0.3f);
    run_case("filtering-rotate", 48, 40, 24, 24, 1, 2, 20, 17, true,
        4, 5, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, &rotate, &identity, NULL, DRAW_PAINT);

    /* Tiled sampling crosses the logical frame seam and the transparent border. */
    plutovg_matrix_t tile_scale;
    plutovg_matrix_init_scale(&tile_scale, 0.75f, 0.9f);
    run_case("filtering-tiled", 40, 36, 16, 14, 2, 2, 11, 9, true,
        3, 2, PLUTOVG_TEXTURE_TYPE_TILED, 1.f, &tile_scale, &identity, NULL, DRAW_PAINT);

    /* Semi-transparent taps combined with paint opacity and canvas opacity. */
    plutovg_matrix_t half_scale;
    plutovg_matrix_init_scale(&half_scale, 0.5f, 0.5f);
    run_case("filtering-opacity", 44, 36, 22, 18, 3, 2, 15, 11, false,
        2, 3, PLUTOVG_TEXTURE_TYPE_PLAIN, 0.5f, &half_scale, &identity, NULL, DRAW_PAINT);

    /* Non-commuting paint and canvas matrices, plus a fractional clip. */
    plutovg_matrix_t paint_matrix;
    plutovg_matrix_init_rotate(&paint_matrix, 0.2f);
    plutovg_matrix_scale(&paint_matrix, 1.2f, 0.8f);
    plutovg_matrix_t canvas_matrix;
    plutovg_matrix_init_shear(&canvas_matrix, 0.15f, -0.1f);
    plutovg_rect_t clip = {1.5f, 2.25f, 15.5f, 11.75f};
    run_case("filtering-compose", 48, 40, 24, 20, 2, 3, 16, 13, true,
        5, 4, PLUTOVG_TEXTURE_TYPE_PLAIN, 0.75f, &paint_matrix, &canvas_matrix, &clip, false);
}

static void test_feedback(void)
{
    plutovg_matrix_t identity;
    set_identity(&identity);

    /* Two draws between an external mutation: the second must see new pixels. */
    {
        image_t frame = generate_frame(12, 10, 1, 1, 10, 8, 1);
        image_t atlas = pack_atlas(24, 16, &frame, 2, 2, 1, 1, 10, 8, false);
        plutovg_atlas_frame_t af = {2, 2, 10, 8, 12, 10, 1, 1, false};

        image_t actual = image_create(12, 10);
        plutovg_paint_t* paint = create_atlas_paint(&atlas, &af, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, &identity);

        draw_with_paint(&actual, paint, &identity, NULL, DRAW_PAINT);
        image_t expected = image_create(12, 10);
        reference_render(&expected, &frame, &identity, &identity, false, NULL, 1.f, NULL);
        compare_images(&actual, &expected, "feedback-first-draw", __LINE__, NULL);

        /* Mutate the atlas through another canvas (not the paint's own drawing
         * path): set the texel at logical frame (5, 4) to opaque red. Its
         * content index is (5 - trim_x, 4 - trim_y) = (4, 3), stored unrotated
         * at atlas (atlas_x + 4, atlas_y + 3) = (6, 5). */
        paint_texel_via_canvas(&atlas, 6, 5, 0xffff0000);
        frame.data[4 * (frame.stride / 4) + 5] = 0xffff0000;

        image_t actual2 = image_create(12, 10);
        draw_with_paint(&actual2, paint, &identity, NULL, DRAW_PAINT);
        image_t expected2 = image_create(12, 10);
        reference_render(&expected2, &frame, &identity, &identity, false, NULL, 1.f, NULL);
        compare_images(&actual2, &expected2, "feedback-second-draw", __LINE__, NULL);

        image_destroy(&expected2);
        image_destroy(&actual2);
        image_destroy(&expected);
        image_destroy(&actual);
        plutovg_paint_destroy(paint);
        image_destroy(&atlas);
        image_destroy(&frame);
    }

    /* Aliasing buffers: pack the atlas inside a padded destination surface. The
     * source and destination share the same underlying allocation but use
     * different bases/strides. The draw must be stable and match a snapshot
     * taken before any writes. */
    {
        enum { RAW_WIDTH = 64, RAW_HEIGHT = 24, RAW_STRIDE = RAW_WIDTH * 4 + 16 };
        unsigned char* raw = calloc((size_t)RAW_STRIDE * RAW_HEIGHT, 1);
        TASK_CHECK(raw != NULL);

        /* Atlas lives at the top of the allocation with the large raw stride;
         * the destination starts 4 bytes later, so it is misaligned relative
         * to the atlas rows and uses a smaller, differently padded stride.
         * Both wrappers therefore view different, but overlapping, byte ranges
         * of the same allocation. */
        const int atlas_stride = RAW_STRIDE;
        const int dest_stride = 20 * 4 + 8;
        unsigned char* atlas_base = raw;
        int atlas_width = 20, atlas_height = 16;
        plutovg_surface_t* atlas_surface = plutovg_surface_create_for_data(atlas_base, atlas_width, atlas_height, atlas_stride);

        unsigned char* dest_base = raw + 4; /* overlaps the atlas rows */
        plutovg_surface_t* dest_surface = plutovg_surface_create_for_data(dest_base, 20, 20, dest_stride);

        image_t reference_atlas = image_create(atlas_width, atlas_height);
        for(int y = 0; y < atlas_height; ++y) {
            for(int x = 0; x < atlas_width; ++x) {
                uint32_t texel = make_texel(x, y, 9);
                reference_atlas.data[y * (reference_atlas.stride / 4) + x] = texel;
                ((uint32_t*)(atlas_base + y * atlas_stride))[x] = texel;
            }
        }

        plutovg_atlas_frame_t af = {0, 0, atlas_width, atlas_height, atlas_width, atlas_height, 0, 0, false};
        plutovg_paint_t* paint = plutovg_paint_create_atlas_texture(atlas_surface, &af, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, &identity);

        /* The destination's initial bytes are themselves part of the atlas
         * allocation (they overlap). Capture that pre-draw destination state,
         * then compute the reference as snapshot-sourced pixels composited
         * over it. */
        image_t initial_dest = image_create(20, 20);
        for(int y = 0; y < 20; ++y) {
            memcpy(initial_dest.data + y * (initial_dest.stride / 4), dest_base + y * dest_stride, 20 * 4);
        }

        image_t expected = image_create(20, 20);
        image_t snapshot = image_create(20, 20);
        reference_render(&snapshot, &reference_atlas, &identity, &identity, false, NULL, 1.f, NULL);

        /* Source-over premultiplied compositing of the snapshot over initial. */
        for(int i = 0; i < 20 * 20; ++i) {
            uint32_t s = snapshot.data[i];
            uint32_t d = initial_dest.data[i];
            uint32_t ia = 255 - ((s >> 24) & 0xff);
            uint32_t out = 0;
            for(int c = 0; c < 4; ++c) {
                int shift = 24 - c * 8;
                uint32_t sc = (s >> shift) & 0xff;
                uint32_t dc = (d >> shift) & 0xff;
                uint32_t value = sc + (dc * ia + 127) / 255;
                if(value > 255) value = 255;
                out |= value << shift;
            }
            expected.data[i] = out;
        }

        image_t actual = image_create(20, 20);
        plutovg_canvas_t* canvas = plutovg_canvas_create(dest_surface);
        plutovg_canvas_set_paint(canvas, paint);
        plutovg_canvas_paint(canvas);
        plutovg_canvas_destroy(canvas);

        /* Copy the destination bytes back out for comparison. */
        for(int y = 0; y < 20; ++y) {
            memcpy(actual.data + y * (actual.stride / 4), dest_base + y * dest_stride, 20 * 4);
        }
        compare_images(&actual, &expected, "feedback-alias", __LINE__, NULL);

        image_destroy(&snapshot);
        image_destroy(&initial_dest);

        image_destroy(&actual);
        image_destroy(&expected);
        plutovg_paint_destroy(paint);
        plutovg_surface_destroy(dest_surface);
        plutovg_surface_destroy(atlas_surface);
        image_destroy(&reference_atlas);
        free(raw);
    }
}

static void test_lifetime(void)
{
    plutovg_matrix_t identity;
    set_identity(&identity);

    /* Frame descriptor is copied at creation time. */
    {
        image_t frame = generate_frame(14, 12, 1, 2, 12, 9, 4);
        image_t atlas = pack_atlas(30, 20, &frame, 3, 4, 1, 2, 12, 9, false);
        plutovg_atlas_frame_t af = {3, 4, 12, 9, 14, 12, 1, 2, false};

        image_t actual = image_create(14, 12);
        plutovg_paint_t* paint = create_atlas_paint(&atlas, &af, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, &identity);
        TASK_CHECK(paint != NULL);

        /* Mutate the descriptor: mapping must not change. */
        af.atlas_x = 0;
        af.atlas_y = 0;
        af.trim_width = 1;
        af.trim_height = 1;
        af.frame_width = 2;
        af.frame_height = 2;
        af.trim_x = 0;
        af.trim_y = 0;
        af.rotated = true;

        draw_with_paint(&actual, paint, &identity, NULL, DRAW_PAINT);

        image_t expected = image_create(14, 12);
        reference_render(&expected, &frame, &identity, &identity, false, NULL, 1.f, NULL);
        compare_images(&actual, &expected, "lifetime-descriptor-copy", __LINE__, NULL);

        image_destroy(&expected);
        image_destroy(&actual);
        plutovg_paint_destroy(paint);
        image_destroy(&atlas);
        image_destroy(&frame);
    }

    /* The paint references the atlas; releasing the caller's reference must not
     * leave a dangling pointer. */
    {
        image_t frame = generate_frame(12, 10, 1, 1, 10, 8, 2);
        image_t atlas = pack_atlas(24, 16, &frame, 2, 2, 1, 1, 10, 8, true);
        plutovg_atlas_frame_t af = {2, 2, 10, 8, 12, 10, 1, 1, true};

        plutovg_surface_t* atlas_surface = image_as_surface(&atlas);
        plutovg_paint_t* paint = plutovg_paint_create_atlas_texture(atlas_surface, &af, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, &identity);
        TASK_CHECK(paint != NULL);
        plutovg_surface_destroy(atlas_surface); /* caller's reference released */

        image_t actual = image_create(12, 10);
        draw_with_paint(&actual, paint, &identity, NULL, DRAW_PAINT);
        image_t expected = image_create(12, 10);
        reference_render(&expected, &frame, &identity, &identity, false, NULL, 1.f, NULL);
        compare_images(&actual, &expected, "lifetime-atlas-reference", __LINE__, NULL);

        image_destroy(&expected);
        image_destroy(&actual);
        plutovg_paint_destroy(paint);
        image_destroy(&atlas);
        image_destroy(&frame);
    }

    /* Nested save/restore reusing the same paint keeps the frame mapping. */
    {
        image_t frame = generate_frame(16, 14, 2, 2, 12, 10, 3);
        image_t atlas = pack_atlas(30, 22, &frame, 4, 5, 2, 2, 12, 10, false);
        plutovg_atlas_frame_t af = {4, 5, 12, 10, 16, 14, 2, 2, false};

        image_t actual = image_create(16, 14);
        image_t expected = image_create(16, 14);
        reference_render(&expected, &frame, &identity, &identity, false, NULL, 1.f, NULL);

        plutovg_surface_t* surface = image_as_surface(&actual);
        plutovg_canvas_t* canvas = plutovg_canvas_create(surface);
        plutovg_paint_t* paint = create_atlas_paint(&atlas, &af, PLUTOVG_TEXTURE_TYPE_TILED, 1.f, &identity);
        plutovg_canvas_set_paint(canvas, paint);

        plutovg_canvas_save(canvas);
        plutovg_canvas_rect(canvas, 0, 0, 8, 16);
        plutovg_canvas_clip(canvas);
        plutovg_canvas_paint(canvas);
        plutovg_canvas_restore(canvas);

        /* Verify the paint still maps the frame correctly after the nested
         * save/restore by reusing it on a fresh, untouched destination. */
        plutovg_canvas_destroy(canvas);
        plutovg_surface_destroy(surface);
        image_destroy(&actual);

        image_t actual2 = image_create(16, 14);
        draw_with_paint(&actual2, paint, &identity, NULL, DRAW_PAINT);
        image_t expected_tiled = image_create(16, 14);
        reference_render(&expected_tiled, &frame, &identity, &identity, true, NULL, 1.f, NULL);
        compare_images(&actual2, &expected_tiled, "lifetime-save-restore", __LINE__, NULL);

        image_destroy(&actual2);
        image_destroy(&expected_tiled);
        image_destroy(&expected);
        plutovg_paint_destroy(paint);
        image_destroy(&atlas);
        image_destroy(&frame);
    }

    /* Invalid descriptors and arguments are rejected. */
    {
        plutovg_surface_t* atlas = plutovg_surface_create(8, 8);
        plutovg_matrix_t singular;
        plutovg_matrix_init_scale(&singular, 0, 1);
        plutovg_matrix_t infinite;
        plutovg_matrix_init_translate(&infinite, INFINITY, 0);

        plutovg_atlas_frame_t good = {0, 0, 8, 8, 8, 8, 0, 0, false};
        plutovg_atlas_frame_t bad;
        bad = good; bad.trim_width = 0;
        TASK_CHECK(plutovg_paint_create_atlas_texture(atlas, &bad, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, NULL) == NULL);
        bad = good; bad.trim_x = -1;
        TASK_CHECK(plutovg_paint_create_atlas_texture(atlas, &bad, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, NULL) == NULL);
        bad = good; bad.trim_y = 9;
        TASK_CHECK(plutovg_paint_create_atlas_texture(atlas, &bad, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, NULL) == NULL);
        bad = good; bad.atlas_x = 1; /* 1+8 > 8 */
        TASK_CHECK(plutovg_paint_create_atlas_texture(atlas, &bad, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, NULL) == NULL);
        bad = good; bad.rotated = true; bad.trim_height = 8; bad.trim_width = 9; /* physical 8x9 overflows */
        TASK_CHECK(plutovg_paint_create_atlas_texture(atlas, &bad, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, NULL) == NULL);
        TASK_CHECK(plutovg_paint_create_atlas_texture(NULL, &good, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, NULL) == NULL);
        TASK_CHECK(plutovg_paint_create_atlas_texture(atlas, NULL, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, NULL) == NULL);
        TASK_CHECK(plutovg_paint_create_atlas_texture(atlas, &good, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, &singular) == NULL);
        TASK_CHECK(plutovg_paint_create_atlas_texture(atlas, &good, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, &infinite) == NULL);

        plutovg_paint_t* valid = plutovg_paint_create_atlas_texture(atlas, &good, PLUTOVG_TEXTURE_TYPE_PLAIN, 1.f, NULL);
        TASK_CHECK(valid != NULL);
        plutovg_paint_destroy(valid);
        plutovg_surface_destroy(atlas);
    }
}

const task_case task_cases[] = {
    {"mapping", test_mapping},
    {"filtering", test_filtering},
    {"feedback", test_feedback},
    {"lifetime", test_lifetime}
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
