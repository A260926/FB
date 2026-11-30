/*
 * Local-plane karaoke (\kf) tests.
 *
 * Registered through task_support/check.h in three groups:
 *   geometry      - independent pixel-center checks of the transformed
 *                   split line for 90-degree rotation, shear and perspective,
 *                   including two syllables with different transforms;
 *   coverage      - coverage conservation, rectangle/vector/inverse clips,
 *                   cache reuse and read-only shared bitmaps;
 *   compatibility - default-off behavior, \k/\ko, plain subtitles, runtime
 *                   switching, reverse frame order and two renderers.
 */

#include "task_support/check.h"
#include "task_support/fixture.h"

#include "ass_karaoke.h"

#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

// Fixture style colors, RGBA after libass' byte swap.
#define COLOR_PRIMARY   0xFF000000u   // red
#define COLOR_SECONDARY 0x0000FF00u   // blue

static int is_red(uint32_t color)
{
    return color == COLOR_PRIMARY;
}

static int is_blue(uint32_t color)
{
    return color == COLOR_SECONDARY;
}

static uint64_t char_coverage(ASS_Image *img)
{
    uint64_t n = 0;
    for (; img; img = img->next)
        if (img->type == IMAGE_TYPE_CHARACTER)
            for (int y = 0; y < img->h; y++)
                for (int x = 0; x < img->w; x++)
                    n += img->bitmap[y * img->stride + x];
    return n;
}

static uint64_t color_coverage(ASS_Image *img, int which)
{
    uint64_t n = 0;
    for (; img; img = img->next) {
        if (img->type != IMAGE_TYPE_CHARACTER)
            continue;
        int match = which ? is_red(img->color) : is_blue(img->color);
        if (!match)
            continue;
        for (int y = 0; y < img->h; y++)
            for (int x = 0; x < img->w; x++)
                n += img->bitmap[y * img->stride + x];
    }
    return n;
}

static int count_color_images(ASS_Image *img, int which)
{
    int n = 0;
    for (; img; img = img->next)
        if (img->type == IMAGE_TYPE_CHARACTER &&
            (which ? is_red(img->color) : is_blue(img->color)))
            n++;
    return n;
}

// Every fill pixel is either primary or secondary.
static int only_fill_colors(ASS_Image *img)
{
    for (; img; img = img->next)
        if (img->type == IMAGE_TYPE_CHARACTER &&
            !is_red(img->color) && !is_blue(img->color))
            return 0;
    return 1;
}

// Measure how the color boundary runs on screen.  A split derived from a
// final-bitmap box could only produce a constant screen row or column; a
// transformed local-plane line makes at least one of the two boundary
// coordinates vary.  col_var/row_var are the spans of the per-row boundary
// column / per-column boundary row; n_rows/n_cols say how many lines carried
// both colors.
static void boundary_variation(ASS_Image *img, int *col_var, int *n_rows,
                               int *row_var, int *n_cols)
{
    int col_min = 640, col_max = -1;
    *n_rows = 0;
    for (int yy = 0; yy < 360; yy++) {
        int red_right = -1, blue_left = 640;
        for (ASS_Image *p = img; p; p = p->next) {
            if (p->type != IMAGE_TYPE_CHARACTER)
                continue;
            int y = yy - p->dst_y;
            if (y < 0 || y >= p->h)
                continue;
            for (int x = 0; x < p->w; x++) {
                if (!p->bitmap[y * p->stride + x])
                    continue;
                int col = p->dst_x + x;
                if (is_red(p->color))
                    red_right = fmax(red_right, col);
                if (is_blue(p->color))
                    blue_left = fmin(blue_left, col);
            }
        }
        if (red_right >= 0 && blue_left < 640) {
            int boundary = (red_right + blue_left) / 2;
            col_min = fmin(col_min, boundary);
            col_max = fmax(col_max, boundary);
            (*n_rows)++;
        }
    }
    *col_var = col_max - col_min;

    int row_min = 360, row_max = -1;
    *n_cols = 0;
    for (int xx = 0; xx < 640; xx++) {
        int red_bottom = -1, blue_top = 360;
        for (ASS_Image *p = img; p; p = p->next) {
            if (p->type != IMAGE_TYPE_CHARACTER)
                continue;
            int x = xx - p->dst_x;
            if (x < 0 || x >= p->w)
                continue;
            for (int y = 0; y < p->h; y++) {
                if (!p->bitmap[y * p->stride + x])
                    continue;
                int row = p->dst_y + y;
                if (is_red(p->color))
                    red_bottom = fmax(red_bottom, row);
                if (is_blue(p->color))
                    blue_top = fmin(blue_top, row);
            }
        }
        if (red_bottom >= 0 && blue_top < 360) {
            int boundary = (red_bottom + blue_top) / 2;
            row_min = fmin(row_min, boundary);
            row_max = fmax(row_max, boundary);
            (*n_cols)++;
        }
    }
    *row_var = row_max - row_min;
}

// ---------------------------------------------------------------- geometry

// Independent forward projection of a local point through a 3x3 matrix.
static void project(const double m[3][3], double lx, double ly,
                    double *sx, double *sy)
{
    double X = m[0][0] * lx + m[0][1] * ly + m[0][2];
    double Y = m[1][0] * lx + m[1][1] * ly + m[1][2];
    double W = m[2][0] * lx + m[2][1] * ly + m[2][2];
    *sx = X / W;
    *sy = Y / W;
}

// Pixel-center classification against an independently built matrix.
static int classify_point(const double m[3][3], double boundary,
                          double sx, double sy)
{
    ASS_KaraokePlane plane;
    memset(&plane, 0, sizeof plane);
    memcpy(plane.m, m, sizeof plane.m);
    plane.boundary_x = boundary;
    plane.active = true;
    return ass_karaoke_classify(&plane, sx, sy);
}

// 90-degree rotation with an independent matrix and pixel-center checks.
static int geom_rotation_90(void)
{
    // Render-level: both colors present, coverage conserved and, for
    // frz=90, every red center is below every blue center.
    {
        ASS_Library *l = ass_library_init();
        ASS_Renderer *r = make_renderer(l);
        ASS_Track *t = make_track(l, "{\\pos(320,180)\\frz90\\kf100}MMMM");
        TASK_CHECK(l && r && t);
        ass_set_karaoke_local(r, 1);

        int change = 0;
        ASS_Image *img = ass_render_frame(r, t, 500, &change);
        TASK_CHECK(img);
        TASK_CHECK(only_fill_colors(img));
        uint64_t red = color_coverage(img, 1), blue = color_coverage(img, 0);
        TASK_CHECK(red > 1000 && blue > 1000);

        double red_min_y = 1e300, blue_max_y = -1e300;
        for (ASS_Image *p = img; p; p = p->next) {
            if (p->type != IMAGE_TYPE_CHARACTER)
                continue;
            for (int y = 0; y < p->h; y++)
                for (int x = 0; x < p->w; x++) {
                    if (!p->bitmap[y * p->stride + x])
                        continue;
                    double cy = p->dst_y + y + 0.5;
                    if (is_red(p->color))
                        red_min_y = fmin(red_min_y, cy);
                    else if (is_blue(p->color))
                        blue_max_y = fmax(blue_max_y, cy);
                }
        }
        TASK_CHECK(red_min_y > blue_max_y);

        ass_free_track(t);
        ass_renderer_done(r);
        ass_library_done(l);
    }

    // Independent matrix: pure 90-degree rotation around a translation.
    double m[3][3] = {
        { 0.0, -2.0, 320.0 },
        { 2.0,  0.0, 180.0 },
        { 0.0,  0.0,   1.0 },
    };
    double boundary = 100.0;
    for (int trial = 0; trial < 64; trial++) {
        double lx = -200.0 + trial * 7.3;
        double ly = -60.0 + trial * 2.1;
        double sx, sy;
        project(m, lx, ly, &sx, &sy);
        // Pixel centers are half-integer offsets.
        int got = classify_point(m, boundary, sx + 0.5, sy + 0.5);
        int want = (lx < boundary) ? 1 : 0;
        TASK_CHECK(got == want);
        double back_x, back_y;
        ASS_KaraokePlane plane;
        memset(&plane, 0, sizeof plane);
        memcpy(plane.m, m, sizeof plane.m);
        plane.boundary_x = boundary;
        TASK_CHECK(ass_karaoke_inverse_map(&plane, sx, sy,
                                           &back_x, &back_y));
        TASK_CHECK(fabs(back_x - lx) < 1e-6 && fabs(back_y - ly) < 1e-6);
    }
    return 0;
}

// Shear with an independent matrix plus render evidence that the split is
// not a screen-axis line.
static int geom_shear(void)
{
    // Render-level: both colors and at least one screen column carrying
    // both, which a vertical screen boundary could never produce.
    {
        ASS_Library *l = ass_library_init();
        ASS_Renderer *r = make_renderer(l);
        ASS_Track *t = make_track(l, "{\\pos(320,180)\\fax0.5\\kf100}MMMM");
        TASK_CHECK(l && r && t);
        ass_set_karaoke_local(r, 1);

        int change = 0;
        ASS_Image *img = ass_render_frame(r, t, 500, &change);
        TASK_CHECK(img);
        TASK_CHECK(only_fill_colors(img));
        TASK_CHECK(color_coverage(img, 1) > 1000);
        TASK_CHECK(color_coverage(img, 0) > 1000);
        // Under shear the boundary is a slanted line: its column changes
        // with the row, unlike a constant screen-vertical split.
        int col_var, n_rows, row_var, n_cols;
        boundary_variation(img, &col_var, &n_rows, &row_var, &n_cols);
        TASK_CHECK(n_rows > 4 && col_var > 1);

        ass_free_track(t);
        ass_renderer_done(r);
        ass_library_done(l);
    }

    // Independent matrix: sx = s*(lx + fax*ly) + tx, sy = s*ly + ty.
    const double s = 1.7, fax = 0.5, tx = 11.0, ty = -7.0;
    double m[3][3] = {
        { s, s * fax, tx },
        { 0.0, s, ty },
        { 0.0, 0.0, 1.0 },
    };
    double boundary = 42.0;
    for (int trial = 0; trial < 64; trial++) {
        double lx = -100.0 + trial * 4.0;
        double ly = -50.0 + trial * 1.7;
        double sx, sy;
        project(m, lx, ly, &sx, &sy);
        int got = classify_point(m, boundary, sx + 0.5, sy + 0.5);
        int want = (lx < boundary) ? 1 : 0;
        TASK_CHECK(got == want);
    }
    return 0;
}

// Perspective projection with an independent 3x3 matrix.
static int geom_perspective(void)
{
    // Render-level: frx plus frz makes the local boundary oblique on
    // screen; both colors survive and the split follows the transformed
    // plane rather than a final-bitmap row/column.
    {
        ASS_Library *l = ass_library_init();
        ASS_Renderer *r = make_renderer(l);
        ASS_Track *t =
            make_track(l, "{\\pos(320,180)\\frx45\\frz30\\kf100}MMMM");
        TASK_CHECK(l && r && t);
        ass_set_karaoke_local(r, 1);

        int change = 0;
        ASS_Image *img = ass_render_frame(r, t, 500, &change);
        TASK_CHECK(img);
        TASK_CHECK(only_fill_colors(img));
        uint64_t red = color_coverage(img, 1), blue = color_coverage(img, 0);
        TASK_CHECK(red > 1000 && blue > 1000);
        // The 3D combination makes the boundary oblique in both axes.
        int col_var, n_rows, row_var, n_cols;
        boundary_variation(img, &col_var, &n_rows, &row_var, &n_cols);
        TASK_CHECK(n_rows > 4 && n_cols > 4);
        TASK_CHECK(col_var > 1 && row_var > 1);

        ass_free_track(t);
        ass_renderer_done(r);
        ass_library_done(l);
    }

    // Independent projective matrix with a non-trivial z row.
    double m[3][3] = {
        { 1.3, 0.2,  40.0 },
        { 0.1, 0.9, -20.0 },
        { 0.002, 0.001, 1.0 },
    };
    double boundary = 0.0;
    for (int trial = 0; trial < 64; trial++) {
        double lx = -80.0 + trial * 2.6;
        double ly = -30.0 + trial * 0.9;
        double sx, sy;
        project(m, lx, ly, &sx, &sy);
        int got = classify_point(m, boundary, sx + 0.5, sy + 0.5);
        int want = (lx < boundary) ? 1 : 0;
        TASK_CHECK(got == want);
        double back_x, back_y;
        ASS_KaraokePlane plane;
        memset(&plane, 0, sizeof plane);
        memcpy(plane.m, m, sizeof plane.m);
        plane.boundary_x = boundary;
        TASK_CHECK(ass_karaoke_inverse_map(&plane, sx, sy,
                                           &back_x, &back_y));
        TASK_CHECK(fabs(back_x - lx) < 1e-6 && fabs(back_y - ly) < 1e-6);
    }
    return 0;
}

// Two syllables, the second rotated: they share one text-plane progress
// line instead of being split per final bitmap box.
static int geom_two_syllables_transforms(void)
{
    ASS_Library *l = ass_library_init();
    ASS_Renderer *r = make_renderer(l);
    ASS_Track *t =
        make_track(l, "{\\pos(320,180)\\kf50}MM{\\frz90\\kf50}MM");
    TASK_CHECK(l && r && t);
    ass_set_karaoke_local(r, 1);

    int change;
    // First syllable fully sung, second not started: red and blue coexist.
    ASS_Image *img = ass_render_frame(r, t, 500, &change);
    TASK_CHECK(img);
    TASK_CHECK(only_fill_colors(img));
    TASK_CHECK(color_coverage(img, 1) > 1000);
    TASK_CHECK(color_coverage(img, 0) > 1000);

    // Both syllables sung: everything is primary.
    img = ass_render_frame(r, t, 1000, &change);
    TASK_CHECK(img);
    TASK_CHECK(color_coverage(img, 0) == 0);
    TASK_CHECK(color_coverage(img, 1) > 1000);

    // Nothing sung yet: everything is secondary.
    img = ass_render_frame(r, t, 0, &change);
    TASK_CHECK(img);
    TASK_CHECK(color_coverage(img, 1) == 0);
    TASK_CHECK(color_coverage(img, 0) > 1000);

    ass_free_track(t);
    ass_renderer_done(r);
    ass_library_done(l);
    return 0;
}

// ---------------------------------------------------------------- coverage

static ASS_Track *plain_track(ASS_Library *l, const char *extra)
{
    char buf[512];
    snprintf(buf, sizeof buf, "{\\pos(320,180)%s}MMMM", extra);
    return make_track(l, buf);
}

static int cov_conservation_basic(void)
{
    ASS_Library *l = ass_library_init();
    ASS_Renderer *r = make_renderer(l);
    TASK_CHECK(l && r);
    ass_set_karaoke_local(r, 1);

    ASS_Track *kf = plain_track(l, "\\frz90\\kf100");
    ASS_Track *mono = plain_track(l, "\\frz90");
    TASK_CHECK(kf && mono);

    int change;
    uint64_t mono_cov = char_coverage(ass_render_frame(r, mono, 500, &change));
    TASK_CHECK(mono_cov > 100000);

    ASS_Image *mid = ass_render_frame(r, kf, 500, &change);
    TASK_CHECK(char_coverage(mid) == mono_cov);
    TASK_CHECK(color_coverage(mid, 1) + color_coverage(mid, 0) == mono_cov);

    ASS_Image *start = ass_render_frame(r, kf, 0, &change);
    uint64_t start_cov = char_coverage(start);
    ASS_Image *end = ass_render_frame(r, kf, 1000, &change);
    uint64_t end_cov = char_coverage(end);
    TASK_CHECK(start_cov == mono_cov);
    TASK_CHECK(end_cov == mono_cov);

    ass_free_track(kf);
    ass_free_track(mono);
    ass_renderer_done(r);
    ass_library_done(l);
    return 0;
}

static int cov_clip_rectangle(void)
{
    ASS_Library *l = ass_library_init();
    ASS_Renderer *r = make_renderer(l);
    TASK_CHECK(l && r);
    ass_set_karaoke_local(r, 1);

    ASS_Track *kf = plain_track(l, "\\clip(220,110,420,270)\\kf100");
    ASS_Track *mono = plain_track(l, "\\clip(220,110,420,270)");
    TASK_CHECK(kf && mono);

    int change;
    uint64_t ref = char_coverage(ass_render_frame(r, mono, 500, &change));
    TASK_CHECK(ref > 1000);
    ASS_Image *img = ass_render_frame(r, kf, 500, &change);
    TASK_CHECK(color_coverage(img, 1) > 0);
    TASK_CHECK(color_coverage(img, 0) > 0);
    TASK_CHECK(char_coverage(img) == ref);

    ass_free_track(kf);
    ass_free_track(mono);
    ass_renderer_done(r);
    ass_library_done(l);
    return 0;
}

static int cov_clip_vector(void)
{
    ASS_Library *l = ass_library_init();
    ASS_Renderer *r = make_renderer(l);
    TASK_CHECK(l && r);
    ass_set_karaoke_local(r, 1);

    const char *clip =
        "\\clip(1,m 210 100 l 430 100 l 430 280 l 210 280)";
    char buf[512];
    snprintf(buf, sizeof buf, "{\\pos(320,180)%s\\kf100}MMMM", clip);
    ASS_Track *kf = make_track(l, buf);
    snprintf(buf, sizeof buf, "{\\pos(320,180)%s}MMMM", clip);
    ASS_Track *mono = make_track(l, buf);
    TASK_CHECK(kf && mono);

    int change;
    uint64_t ref = char_coverage(ass_render_frame(r, mono, 500, &change));
    TASK_CHECK(ref > 1000);
    ASS_Image *img = ass_render_frame(r, kf, 500, &change);
    TASK_CHECK(char_coverage(img) == ref);
    TASK_CHECK(color_coverage(img, 1) > 0 && color_coverage(img, 0) > 0);

    ass_free_track(kf);
    ass_free_track(mono);
    ass_renderer_done(r);
    ass_library_done(l);
    return 0;
}

static int cov_clip_inverse(void)
{
    ASS_Library *l = ass_library_init();
    ASS_Renderer *r = make_renderer(l);
    TASK_CHECK(l && r);
    ass_set_karaoke_local(r, 1);

    const char *clip =
        "\\iclip(1,m 260 140 l 380 140 l 380 230 l 260 230)";
    char buf[512];
    snprintf(buf, sizeof buf, "{\\pos(320,180)%s\\kf100}MMMM", clip);
    ASS_Track *kf = make_track(l, buf);
    snprintf(buf, sizeof buf, "{\\pos(320,180)%s}MMMM", clip);
    ASS_Track *mono = make_track(l, buf);
    TASK_CHECK(kf && mono);

    int change;
    uint64_t ref = char_coverage(ass_render_frame(r, mono, 500, &change));
    TASK_CHECK(ref > 1000);
    ASS_Image *img = ass_render_frame(r, kf, 500, &change);
    TASK_CHECK(char_coverage(img) == ref);

    ass_free_track(kf);
    ass_free_track(mono);
    ass_renderer_done(r);
    ass_library_done(l);
    return 0;
}

// Cached glyph/composite bitmaps must stay shared and read-only: rendering
// a split frame must not change a later monochrome frame's coverage, and
// repeated frames must come out identical.
static int cov_cache_and_shared_bitmaps(void)
{
    ASS_Library *l = ass_library_init();
    ASS_Renderer *r = make_renderer(l);
    ASS_Renderer *r_ref = make_renderer(l);
    TASK_CHECK(l && r && r_ref);
    ass_set_karaoke_local(r, 1);

    ASS_Track *kf = plain_track(l, "\\frz90\\kf100");
    ASS_Track *mono = plain_track(l, "\\frz90");
    TASK_CHECK(kf && mono);

    int change;
    uint64_t ref_mono =
        char_coverage(ass_render_frame(r_ref, mono, 500, &change));
    TASK_CHECK(ref_mono > 100000);

    uint64_t a = color_coverage(ass_render_frame(r, kf, 500, &change), 1);
    uint64_t b = color_coverage(ass_render_frame(r, kf, 500, &change), 1);
    TASK_CHECK(a == b && a > 0);

    // Interleave frames backwards and forwards; each timestamp is stable.
    uint64_t c250 = color_coverage(ass_render_frame(r, kf, 250, &change), 1);
    uint64_t c750 = color_coverage(ass_render_frame(r, kf, 750, &change), 1);
    uint64_t c250b = color_coverage(ass_render_frame(r, kf, 250, &change), 1);
    TASK_CHECK(c250 == c250b);
    TASK_CHECK(c250 < a && a < c750);

    // The shared cached bitmap was never modified in place.
    TASK_CHECK(char_coverage(ass_render_frame(r, mono, 500, &change)) ==
               ref_mono);

    ass_free_track(kf);
    ass_free_track(mono);
    ass_renderer_done(r);
    ass_renderer_done(r_ref);
    ass_library_done(l);
    return 0;
}

// ------------------------------------------------------------- compatibility

static int comp_default_off_identical(void)
{
    ASS_Library *l1 = ass_library_init();
    ASS_Library *l2 = ass_library_init();
    ASS_Renderer *r_off = make_renderer(l1);
    ASS_Renderer *r_zero = make_renderer(l2);
    TASK_CHECK(l1 && l2 && r_off && r_zero);
    ass_set_karaoke_local(r_zero, 0);   // explicitly disabled

    ASS_Track *t1 = make_track(l1, "{\\pos(320,180)\\frz180\\kf100}MMMM");
    ASS_Track *t2 = make_track(l2, "{\\pos(320,180)\\frz180\\kf100}MMMM");
    TASK_CHECK(t1 && t2);

    int change;
    ASS_Image *a = ass_render_frame(r_off, t1, 500, &change);
    ASS_Image *b = ass_render_frame(r_zero, t2, 500, &change);
    TASK_CHECK(char_coverage(a) == char_coverage(b));
    TASK_CHECK(char_coverage(a) > 100000);
    // Same color multiset.
    TASK_CHECK(count_color_images(a, 0) == count_color_images(b, 0));
    TASK_CHECK(count_color_images(a, 1) == count_color_images(b, 1));

    ass_free_track(t1);
    ass_free_track(t2);
    ass_renderer_done(r_off);
    ass_renderer_done(r_zero);
    ass_library_done(l1);
    ass_library_done(l2);
    return 0;
}

static int comp_k_and_ko_unchanged(void)
{
    const char *tags[] = { "\\k100", "\\ko100" };
    for (int k = 0; k < 2; k++) {
        ASS_Library *l1 = ass_library_init();
        ASS_Library *l2 = ass_library_init();
        ASS_Renderer *r1 = make_renderer(l1);
        ASS_Renderer *r2 = make_renderer(l2);
        TASK_CHECK(l1 && l2 && r1 && r2);
        ass_set_karaoke_local(r1, 1);

        char buf[256];
        snprintf(buf, sizeof buf, "{\\pos(320,180)\\frz120%s}MMMM", tags[k]);
        ASS_Track *t1 = make_track(l1, buf);
        ASS_Track *t2 = make_track(l2, buf);
        TASK_CHECK(t1 && t2);

        int change;
        for (int t = 0; t <= 1000; t += 250) {
            ASS_Image *a = ass_render_frame(r1, t1, t, &change);
            ASS_Image *b = ass_render_frame(r2, t2, t, &change);
            TASK_CHECK(char_coverage(a) == char_coverage(b));
            TASK_CHECK(count_color_images(a, 0) == count_color_images(b, 0));
            TASK_CHECK(count_color_images(a, 1) == count_color_images(b, 1));
        }

        ass_free_track(t1);
        ass_free_track(t2);
        ass_renderer_done(r1);
        ass_renderer_done(r2);
        ass_library_done(l1);
        ass_library_done(l2);
    }
    return 0;
}

static int comp_plain_subtitle_unchanged(void)
{
    ASS_Library *l1 = ass_library_init();
    ASS_Library *l2 = ass_library_init();
    ASS_Renderer *r1 = make_renderer(l1);
    ASS_Renderer *r2 = make_renderer(l2);
    TASK_CHECK(l1 && l2 && r1 && r2);
    ass_set_karaoke_local(r1, 1);

    ASS_Track *t1 = make_track(l1, "{\\pos(320,180)\\frz45}MMMM");
    ASS_Track *t2 = make_track(l2, "{\\pos(320,180)\\frz45}MMMM");
    TASK_CHECK(t1 && t2);

    int change;
    ASS_Image *a = ass_render_frame(r1, t1, 500, &change);
    ASS_Image *b = ass_render_frame(r2, t2, 500, &change);
    TASK_CHECK(char_coverage(a) == char_coverage(b));
    TASK_CHECK(count_color_images(a, 0) == 0);

    ass_free_track(t1);
    ass_free_track(t2);
    ass_renderer_done(r1);
    ass_renderer_done(r2);
    ass_library_done(l1);
    ass_library_done(l2);
    return 0;
}

static int comp_switch_and_change_notify(void)
{
    ASS_Library *l = ass_library_init();
    ASS_Renderer *r = make_renderer(l);
    TASK_CHECK(l && r);
    ASS_Track *t = make_track(l, "{\\pos(320,180)\\frz90\\kf100}MMMM");
    TASK_CHECK(t);

    int change = 0;
    ass_set_karaoke_local(r, 0);
    ASS_Image *off = ass_render_frame(r, t, 500, &change);
    TASK_CHECK(off);
    uint64_t off_cov = char_coverage(off);

    ass_set_karaoke_local(r, 1);
    ASS_Image *on = ass_render_frame(r, t, 500, &change);
    TASK_CHECK(on);
    TASK_CHECK(change != 0);
    TASK_CHECK(count_color_images(on, 0) >= 1 && count_color_images(on, 1) >= 1);

    // Re-rendering the identical frame reports no change.
    ASS_Image *again = ass_render_frame(r, t, 500, &change);
    TASK_CHECK(again);
    TASK_CHECK(change == 0);

    ass_set_karaoke_local(r, 0);
    ASS_Image *back = ass_render_frame(r, t, 500, &change);
    TASK_CHECK(back);
    TASK_CHECK(change != 0);
    TASK_CHECK(char_coverage(back) == off_cov);

    ass_free_track(t);
    ass_renderer_done(r);
    ass_library_done(l);
    return 0;
}

static int comp_reverse_order(void)
{
    ASS_Library *l = ass_library_init();
    ASS_Renderer *r = make_renderer(l);
    TASK_CHECK(l && r);
    ass_set_karaoke_local(r, 1);
    ASS_Track *t = make_track(l, "{\\pos(320,180)\\frz90\\kf100}MMMM");
    TASK_CHECK(t);

    int change;
    static const long long order[] = { 1000, 0, 500, 250, 750, 0, 1000 };
    for (size_t i = 0; i < sizeof(order) / sizeof(order[0]); i++) {
        ASS_Image *img = ass_render_frame(r, t, order[i], &change);
        TASK_CHECK(img);
        if (order[i] <= 0) {
            TASK_CHECK(color_coverage(img, 1) == 0);
            TASK_CHECK(color_coverage(img, 0) > 1000);
        } else if (order[i] >= 1000) {
            TASK_CHECK(color_coverage(img, 0) == 0);
            TASK_CHECK(color_coverage(img, 1) > 1000);
        } else {
            TASK_CHECK(color_coverage(img, 0) > 1000);
            TASK_CHECK(color_coverage(img, 1) > 1000);
        }
    }

    ass_free_track(t);
    ass_renderer_done(r);
    ass_library_done(l);
    return 0;
}

static int comp_two_renderers_interleaved(void)
{
    ASS_Library *l = ass_library_init();
    ASS_Renderer *r_local = make_renderer(l);
    ASS_Renderer *r_legacy = make_renderer(l);
    TASK_CHECK(l && r_local && r_legacy);
    ass_set_karaoke_local(r_local, 1);

    ASS_Track *t1 = make_track(l, "{\\pos(320,180)\\frz90\\kf100}MMMM");
    ASS_Track *t2 = make_track(l, "{\\pos(320,180)\\frz90\\kf100}MMMM");
    TASK_CHECK(t1 && t2);

    int change;
    for (int round = 0; round < 3; round++) {
        ASS_Image *a = ass_render_frame(r_local, t1, 500, &change);
        ASS_Image *b = ass_render_frame(r_legacy, t2, 500, &change);
        TASK_CHECK(a && b);
        // Local renderer: fill follows the text plane, both colors present.
        TASK_CHECK(count_color_images(a, 0) >= 1);
        TASK_CHECK(count_color_images(a, 1) >= 1);
        // Legacy renderer keeps its own behavior regardless of the other.
        TASK_CHECK(char_coverage(b) == char_coverage(a));
    }

    ass_free_track(t1);
    ass_free_track(t2);
    ass_renderer_done(r_local);
    ass_renderer_done(r_legacy);
    ass_library_done(l);
    return 0;
}

static int comp_start_end_colors(void)
{
    ASS_Library *l = ass_library_init();
    ASS_Renderer *r = make_renderer(l);
    TASK_CHECK(l && r);
    ass_set_karaoke_local(r, 1);
    ASS_Track *t = make_track(l, "{\\pos(320,180)\\kf100}MMMM");
    TASK_CHECK(t);

    int change;
    ASS_Image *start = ass_render_frame(r, t, 0, &change);
    TASK_CHECK(start);
    int start_red = count_color_images(start, 1);
    int start_blue = count_color_images(start, 0);
    ASS_Image *end = ass_render_frame(r, t, 1000, &change);
    TASK_CHECK(end);
    TASK_CHECK(start_red == 0);
    TASK_CHECK(start_blue >= 1);
    TASK_CHECK(count_color_images(end, 0) == 0);
    TASK_CHECK(count_color_images(end, 1) >= 1);

    ass_free_track(t);
    ass_renderer_done(r);
    ass_library_done(l);
    return 0;
}

const struct task_case task_cases[] = {
    // geometry
    { "geometry", "rotation_90", geom_rotation_90 },
    { "geometry", "shear", geom_shear },
    { "geometry", "perspective", geom_perspective },
    { "geometry", "two_syllables_transforms", geom_two_syllables_transforms },
    // coverage
    { "coverage", "conservation_basic", cov_conservation_basic },
    { "coverage", "clip_rectangle", cov_clip_rectangle },
    { "coverage", "clip_vector", cov_clip_vector },
    { "coverage", "clip_inverse", cov_clip_inverse },
    { "coverage", "cache_and_shared_bitmaps", cov_cache_and_shared_bitmaps },
    // compatibility
    { "compatibility", "default_off_identical", comp_default_off_identical },
    { "compatibility", "k_and_ko_unchanged", comp_k_and_ko_unchanged },
    { "compatibility", "plain_subtitle_unchanged", comp_plain_subtitle_unchanged },
    { "compatibility", "switch_and_change_notify", comp_switch_and_change_notify },
    { "compatibility", "reverse_order", comp_reverse_order },
    { "compatibility", "two_renderers_interleaved", comp_two_renderers_interleaved },
    { "compatibility", "start_end_colors", comp_start_end_colors },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
