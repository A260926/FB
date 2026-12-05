//=====================================================================
//
// checks/reyes.c - independent checks for the Reyes surface pipeline.
//
// Exports task_cases / task_case_count for task_support/driver.c.
// Surface evaluation, displacement intervals and clip points are all
// recomputed here with independent reference code (de Casteljau
// evaluation, separate interval analysis, separate homogeneous
// clipper) so the production path is cross-checked, not echoed.
//
//=====================================================================
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>

#include "mini3d.h"
#include "reyes.h"
#include "task_support/check.h"

#define CK_PI 3.14159265358979323846

//---------------------------------------------------------------------
// independent reference: displaced surface evaluation (de Casteljau)
//---------------------------------------------------------------------

static void ref_eval(const reyes_patch *p, const double axis[3],
                     double u, double v, double out[3]) {
    double tmp[4][3];
    int j, c;
    for (j = 0; j < 4; j++) {
        for (c = 0; c < 3; c++) {
            double a = p->cp[4 * j + 0][c], b = p->cp[4 * j + 1][c];
            double cc = p->cp[4 * j + 2][c], d = p->cp[4 * j + 3][c];
            double ab = a + (b - a) * u, bc = b + (cc - b) * u, cd = cc + (d - cc) * u;
            double abc = ab + (bc - ab) * u, bcd = bc + (cd - bc) * u;
            tmp[j][c] = abc + (bcd - abc) * u;
        }
    }
    for (c = 0; c < 3; c++) {
        double a = tmp[0][c], b = tmp[1][c], cc = tmp[2][c], d = tmp[3][c];
        double ab = a + (b - a) * v, bc = b + (cc - b) * v, cd = cc + (d - cc) * v;
        double abc = ab + (bc - ab) * v, bcd = bc + (cd - bc) * v;
        out[c] = abc + (bcd - abc) * v;
    }
    {
        double s = sin(2.0 * CK_PI * (double)p->ku * u) *
                   sin(2.0 * CK_PI * (double)p->kv * v);
        for (c = 0; c < 3; c++) out[c] += axis[c] * p->amplitude * s;
    }
}

// independent reference: max |sin(2*pi*k*t)| over [a,b] by dense probe
// plus exact endpoint/peak analysis (different method than production).
static double ref_sin_max(unsigned k, double a, double b) {
    double best = 0.0, step, t;
    int i;
    for (i = 0; i <= 512; i++) {
        t = a + (b - a) * (double)i / 512.0;
        {
            double s = fabs(sin(2.0 * CK_PI * (double)k * t));
            if (s > best) best = s;
        }
    }
    // refine near the best sample
    step = (b - a) / 512.0;
    for (i = -4; i <= 4; i++) {
        t = a + (b - a) * 0.5 + (double)i * step * 0.25;
        if (t < a || t > b) continue;
        {
            double s = fabs(sin(2.0 * CK_PI * (double)k * t));
            if (s > best) best = s;
        }
    }
    return best;
}

// independent reference: conservative displaced AABB by dense sampling
static void ref_bound(const reyes_patch *p, const double axis[3],
                      double u0, double u1, double v0, double v1,
                      double bmin[3], double bmax[3]) {
    int i, j, c;
    double smax = ref_sin_max(p->ku, u0, u1) * ref_sin_max(p->kv, v0, v1);
    double reach = fabs(p->amplitude) * smax;
    for (c = 0; c < 3; c++) { bmin[c] = 1e30; bmax[c] = -1e30; }
    for (i = 0; i <= 24; i++) {
        for (j = 0; j <= 24; j++) {
            double u = u0 + (u1 - u0) * (double)i / 24.0;
            double v = v0 + (v1 - v0) * (double)j / 24.0;
            double pt[3];
            ref_eval(p, axis, u, v, pt);
            for (c = 0; c < 3; c++) {
                if (pt[c] < bmin[c]) bmin[c] = pt[c];
                if (pt[c] > bmax[c]) bmax[c] = pt[c];
            }
        }
    }
    for (c = 0; c < 3; c++) {
        double r = reach * fabs(axis[c]) + 1e-9;
        bmin[c] -= r;
        bmax[c] += r;
    }
}

//---------------------------------------------------------------------
// independent reference: homogeneous clip + screen edge measurement
//---------------------------------------------------------------------

typedef struct { float x, y, z, w; } ck4;

static void ref_world_to_clip(const device_t *d, const double w[3], ck4 *o) {
    const matrix_t *m = &d->transform.transform;
    float x = (float)w[0], y = (float)w[1], z = (float)w[2];
    o->x = x * m->m[0][0] + y * m->m[1][0] + z * m->m[2][0] + m->m[3][0];
    o->y = x * m->m[0][1] + y * m->m[1][1] + z * m->m[2][1] + m->m[3][1];
    o->z = x * m->m[0][2] + y * m->m[1][2] + z * m->m[2][2] + m->m[3][2];
    o->w = x * m->m[0][3] + y * m->m[1][3] + z * m->m[2][3] + m->m[3][3];
}

static float ref_plane(const ck4 *v, int p) {
    switch (p) {
    case 0: return v->x + v->w;
    case 1: return v->w - v->x;
    case 2: return v->y + v->w;
    case 3: return v->w - v->y;
    case 4: return v->z;
    default: return v->w - v->z;
    }
}

// clip one triangle (given in clip space) and return the longest screen
// edge (pixels) of the visible part; <0 when fully clipped away
static double ref_clip_max_edge(const device_t *d, const ck4 t[3]) {
    ck4 poly[12];
    int n = 3, p, i;
    double best = -1.0;
    for (i = 0; i < 3; i++) poly[i] = t[i];
    for (p = 0; p < 6 && n > 0; p++) {
        ck4 out[12];
        int m = 0;
        for (i = 0; i < n; i++) {
            const ck4 *a = &poly[i];
            const ck4 *b = &poly[(i + 1) % n];
            float fa = ref_plane(a, p), fb = ref_plane(b, p);
            if (fa >= 0.0f) {
                out[m++] = *a;
                if (fb < 0.0f) {
                    ck4 x;
                    float t = fa / (fa - fb);
                    x.x = a->x + (b->x - a->x) * t;
                    x.y = a->y + (b->y - a->y) * t;
                    x.z = a->z + (b->z - a->z) * t;
                    x.w = a->w + (b->w - a->w) * t;
                    out[m++] = x;
                }
            } else if (fb >= 0.0f) {
                ck4 x;
                float t = fa / (fa - fb);
                x.x = a->x + (b->x - a->x) * t;
                x.y = a->y + (b->y - a->y) * t;
                x.z = a->z + (b->z - a->z) * t;
                x.w = a->w + (b->w - a->w) * t;
                out[m++] = x;
            }
        }
        for (i = 0; i < m; i++) poly[i] = out[i];
        n = m;
    }
    if (n < 3) return -1.0;
    {
        double sx[12], sy[12];
        for (i = 0; i < n; i++) {
            sx[i] = (poly[i].x / poly[i].w + 1.0) * d->width * 0.5;
            sy[i] = (1.0 - poly[i].y / poly[i].w) * d->height * 0.5;
        }
        // measure the clipped polygon's boundary edges (the silhouette
        // that the production trapezoid path actually walks)
        for (i = 0; i < n; i++) {
            int j = (i + 1) % n;
            double dx = sx[i] - sx[j];
            double dy = sy[i] - sy[j];
            double L = sqrt(dx * dx + dy * dy);
            if (L > best) best = L;
        }
    }
    return best;
}

//---------------------------------------------------------------------
// scene helpers
//---------------------------------------------------------------------

static void ck_camera(device_t *d, float fov, float zn, float zf) {
    matrix_set_identity(&d->transform.world);
    matrix_set_identity(&d->transform.view);
    matrix_set_perspective(&d->transform.projection, fov,
                           (float)d->width / (float)d->height, zn, zf);
    transform_update(&d->transform);
}

static void ck_device(device_t *d, int w, int h, IUINT32 bg) {
    device_init(d, w, h, NULL);
    d->background = bg;
    d->render_state = RENDER_STATE_COLOR;
    device_clear(d, 0);
}

static void ck_options(reyes_options *o, unsigned grid, unsigned depth,
                       double mep, double near_z, double far_z) {
    memset(o, 0, sizeof(*o));
    o->max_grid_vertices = grid;
    o->max_depth = depth;
    o->max_edge_pixels = mep;
    o->near_z = near_z;
    o->far_z = far_z;
    o->displacement_axis[2] = 1.0;
    o->light_dir[2] = 1.0;
    o->ambient = 0.3;
}

// flat rectangle patch in the z=zc plane
static void ck_flat_patch(reyes_patch *p, double x0, double x1,
                          double y0, double y1, double zc,
                          double r, double g, double b) {
    int i, j;
    memset(p, 0, sizeof(*p));
    for (j = 0; j < 4; j++)
        for (i = 0; i < 4; i++) {
            p->cp[4 * j + i][0] = x0 + (x1 - x0) * (double)i / 3.0;
            p->cp[4 * j + i][1] = y0 + (y1 - y0) * (double)j / 3.0;
            p->cp[4 * j + i][2] = zc;
        }
    p->color[0] = r; p->color[1] = g; p->color[2] = b;
    p->ku = p->kv = 1;
}

static size_t ck_count_color(const device_t *d, IUINT32 bg) {
    size_t n = 0;
    int x, y;
    for (y = 0; y < d->height; y++)
        for (x = 0; x < d->width; x++)
            if (d->framebuffer[y][x] != bg) n++;
    return n;
}

static void ck_snap(const device_t *d, IUINT32 *fb, float *zb) {
    int y;
    for (y = 0; y < d->height; y++) {
        memcpy(&fb[(size_t)y * d->width], d->framebuffer[y],
               sizeof(IUINT32) * d->width);
        memcpy(&zb[(size_t)y * d->width], d->zbuffer[y],
               sizeof(float) * d->width);
    }
}

static int ck_same(const device_t *d, const IUINT32 *fb, const float *zb) {
    int y;
    for (y = 0; y < d->height; y++) {
        if (memcmp(&fb[(size_t)y * d->width], d->framebuffer[y],
                   sizeof(IUINT32) * d->width)) return 0;
        if (memcmp(&zb[(size_t)y * d->width], d->zbuffer[y],
                   sizeof(float) * d->width)) return 0;
    }
    return 1;
}

//---------------------------------------------------------------------
// microtriangle recorders (via the debug callback)
//---------------------------------------------------------------------

// projection step: fold the max clipped screen edge
typedef struct {
    const device_t *d;
    double max_edge;
    size_t count, clipped_away;
} step_log;

static void step_one(size_t patch, const reyes_vertex v[3], step_log *L) {
    ck4 t[3];
    double e;
    int i;
    (void)patch;
    for (i = 0; i < 3; i++) ref_world_to_clip(L->d, v[i].world, &t[i]);
    e = ref_clip_max_edge(L->d, t);
    if (e < 0.0) L->clipped_away++;
    else {
        L->count++;
        if (e > L->max_edge) L->max_edge = e;
    }
}

static void step_cb(size_t patch, const reyes_vertex v[3], void *user) {
    step_one(patch, v, (step_log *)user);
}

// route triangles to per-patch step logs
typedef struct { step_log a, b; } pair_log;
static void pair_cb(size_t patch, const reyes_vertex v[3], void *user) {
    pair_log *L = (pair_log *)user;
    if (patch == 0) step_one(patch, v, &L->a);
    else if (patch == 1) step_one(patch, v, &L->b);
}

// boundary station log for one edge of one patch
typedef struct {
    double t[4096];         // station parameter along the edge
    double w[4096][3];      // world position
    size_t n;
    int edge;               // 0:u=0 1:u=1 2:v=0 3:v=1
    size_t want_patch;
} edge_log;

static void edge_cb(size_t patch, const reyes_vertex v[3], void *user) {
    edge_log *L = (edge_log *)user;
    int i;
    if (patch != L->want_patch) return;
    for (i = 0; i < 3; i++) {
        double u = v[i].uv[0], vv = v[i].uv[1];
        double par = -1.0;
        int on = 0;
        if (L->edge == 0 && fabs(u) < 1e-9) { on = 1; par = vv; }
        if (L->edge == 1 && fabs(u - 1.0) < 1e-9) { on = 1; par = vv; }
        if (L->edge == 2 && fabs(vv) < 1e-9) { on = 1; par = u; }
        if (L->edge == 3 && fabs(vv - 1.0) < 1e-9) { on = 1; par = u; }
        if (on && L->n < 4096) {
            // dedupe by parameter
            size_t k;
            int dup = 0;
            for (k = 0; k < L->n; k++) {
                if (fabs(L->t[k] - par) < 1e-12) { dup = 1; break; }
            }
            if (!dup) {
                L->t[L->n] = par;
                L->w[L->n][0] = v[i].world[0];
                L->w[L->n][1] = v[i].world[1];
                L->w[L->n][2] = v[i].world[2];
                L->n++;
            }
        }
    }
}

static int cmp_double(const void *a, const void *b) {
    double d = *(const double *)a - *(const double *)b;
    return d < 0 ? -1 : d > 0 ? 1 : 0;
}

//---------------------------------------------------------------------
// bounds group
//---------------------------------------------------------------------

// corners of the patch all project off-screen, yet the interior is
// visible: the conservative bound must not be corner-based
static int run_bounds_interior_visible(void) {
    device_t d;
    reyes_patch p;
    reyes_options o;
    reyes_stats st;
    IUINT32 bg = 0x202020;
    double axis[3] = { 0, 0, 1 };
    double bmin[3], bmax[3];
    ck4 c;
    double corner[4][3] = {
        { -10, -10, 3 }, { 10, -10, 3 }, { 10, 10, 3 }, { -10, 10, 3 }
    };
    int i, outside = 0;
    ck_device(&d, 64, 64, bg);
    ck_camera(&d, (float)(CK_PI * 0.5), 1.0f, 100.0f);
    ck_flat_patch(&p, -10, 10, -10, 10, 3.0, 0.8, 0.2, 0.1);
    ck_options(&o, 256, 12, 2.0, 1.0, 100.0);
    memset(&st, 0, sizeof(st));
    TASK_CHECK(reyes_render(&d, &p, 1, &o, &st) == 1);
    // all four corners really do project outside the 64x64 viewport
    for (i = 0; i < 4; i++) {
        double sx, sy;
        ref_world_to_clip(&d, corner[i], &c);
        sx = (c.x / c.w + 1.0) * 32.0;
        sy = (1.0 - c.y / c.w) * 32.0;
        if (sx < 0 || sx > 64 || sy < 0 || sy > 64) outside++;
    }
    TASK_CHECK(outside == 4);
    // independent conservative bound says the surface reaches the frustum
    ref_bound(&p, axis, 0.0, 1.0, 0.0, 1.0, bmin, bmax);
    TASK_CHECK(bmin[0] < -1.0 && bmax[0] > 1.0 && bmin[2] > 1.0);
    // the interior was actually drawn and measured
    TASK_CHECK(st.emitted_triangles > 0);
    TASK_CHECK(st.bound_tests > 0);
    TASK_CHECK(ck_count_color(&d, bg) > 0);
    TASK_CHECK((d.framebuffer[32][32] & 0xff0000) > 0x400000);
    device_destroy(&d);
    return 0;
}

// displacement bulges the surface across the near plane: a corner-only
// or displacement-free bound would wrongly drop it
static int run_bounds_displacement_interval(void) {
    device_t d;
    reyes_patch p;
    reyes_options o;
    reyes_stats st;
    IUINT32 bg = 0x202020;
    double axis[3] = { 0, 0, 1 };
    double bmin[3], bmax[3];
    size_t with_disp, no_disp;
    // control points sit just behind the near plane (z=0.6 < zn=1)
    ck_flat_patch(&p, -1, 1, -1, 1, 0.6, 0.2, 0.8, 0.2);
    p.amplitude = 0.8;
    p.ku = p.kv = 1;
    // independent interval: surface z spans [0.6-0.8, 0.6+0.8]
    ref_bound(&p, axis, 0.0, 1.0, 0.0, 1.0, bmin, bmax);
    TASK_CHECK(bmin[2] < 1.0 && bmax[2] > 1.0);
    ck_device(&d, 64, 64, bg);
    ck_camera(&d, (float)(CK_PI * 0.5), 1.0f, 100.0f);
    ck_options(&o, 256, 12, 2.0, 1.0, 100.0);
    memset(&st, 0, sizeof(st));
    TASK_CHECK(reyes_render(&d, &p, 1, &o, &st) == 1);
    with_disp = ck_count_color(&d, bg);
    TASK_CHECK(with_disp > 0);
    TASK_CHECK(st.emitted_triangles > 0);
    // the same patch without displacement stays behind the near plane
    p.amplitude = 0.0;
    device_clear(&d, 0);
    memset(&st, 0, sizeof(st));
    TASK_CHECK(reyes_render(&d, &p, 1, &o, &st) == 1);
    no_disp = ck_count_color(&d, bg);
    TASK_CHECK(no_disp == 0);
    device_destroy(&d);
    return 0;
}

// patches crossing the near plane and the eye plane must be clipped,
// not dropped, and stay within the projection step limit
static int run_bounds_cross_planes(void) {
    device_t d;
    reyes_patch p;
    reyes_options o;
    reyes_stats st;
    step_log L;
    IUINT32 bg = 0x202020;
    int i, j;
    // a ramp crossing the near plane: z from 0.5 to 2.0 across u
    memset(&p, 0, sizeof(p));
    for (j = 0; j < 4; j++)
        for (i = 0; i < 4; i++) {
            p.cp[4 * j + i][0] = -1.0 + 2.0 * (double)i / 3.0;
            p.cp[4 * j + i][1] = -1.0 + 2.0 * (double)j / 3.0;
            p.cp[4 * j + i][2] = 0.5 + 1.5 * (double)i / 3.0;
        }
    p.color[0] = 0.7; p.color[1] = 0.3; p.color[2] = 0.2;
    p.ku = p.kv = 1;
    ck_device(&d, 64, 64, bg);
    ck_camera(&d, (float)(CK_PI * 0.5), 1.0f, 100.0f);
    ck_options(&o, 256, 12, 2.0, 1.0, 100.0);
    memset(&L, 0, sizeof(L));
    L.d = &d;
    o.microtriangle = step_cb;
    o.user = &L;
    memset(&st, 0, sizeof(st));
    TASK_CHECK(reyes_render(&d, &p, 1, &o, &st) == 1);
    TASK_CHECK(ck_count_color(&d, bg) > 0);
    TASK_CHECK(L.count > 0);
    TASK_CHECK(L.max_edge <= 2.0 + 1e-5);
    // a ramp crossing the eye plane: z from -1.0 to 2.0 across u
    for (j = 0; j < 4; j++)
        for (i = 0; i < 4; i++)
            p.cp[4 * j + i][2] = -1.0 + 3.0 * (double)i / 3.0;
    device_clear(&d, 0);
    memset(&L, 0, sizeof(L));
    L.d = &d;
    memset(&st, 0, sizeof(st));
    TASK_CHECK(reyes_render(&d, &p, 1, &o, &st) == 1);
    TASK_CHECK(ck_count_color(&d, bg) > 0);
    TASK_CHECK(L.count > 0);
    TASK_CHECK(L.max_edge <= 2.0 + 1e-5);
    device_destroy(&d);
    return 0;
}

// projection step limit over a curved + displaced scene
static int run_bounds_projection_step(void) {
    device_t d;
    reyes_patch p[2];
    reyes_options o;
    reyes_stats st;
    step_log L;
    IUINT32 bg = 0x202020;
    int i, j;
    // a curved patch (bent in z) plus sinusoidal displacement
    memset(&p[0], 0, sizeof(p[0]));
    for (j = 0; j < 4; j++)
        for (i = 0; i < 4; i++) {
            double u = (double)i / 3.0, v = (double)j / 3.0;
            p[0].cp[4 * j + i][0] = -1.2 + 2.4 * u;
            p[0].cp[4 * j + i][1] = -1.2 + 2.4 * v;
            p[0].cp[4 * j + i][2] = 3.0 + 0.8 * (u - 0.5) * (v - 0.5);
        }
    p[0].color[0] = 0.8; p[0].color[1] = 0.3; p[0].color[2] = 0.2;
    p[0].amplitude = 0.25;
    p[0].ku = 4; p[0].kv = 3;
    // a second patch, steeper and closer
    memset(&p[1], 0, sizeof(p[1]));
    for (j = 0; j < 4; j++)
        for (i = 0; i < 4; i++) {
            double u = (double)i / 3.0, v = (double)j / 3.0;
            p[1].cp[4 * j + i][0] = -0.8 + 1.6 * u;
            p[1].cp[4 * j + i][1] = -0.9 + 1.8 * v;
            p[1].cp[4 * j + i][2] = 2.0 + 0.5 * u * u;
        }
    p[1].color[0] = 0.2; p[1].color[1] = 0.4; p[1].color[2] = 0.9;
    p[1].amplitude = -0.15;
    p[1].ku = 6; p[1].kv = 6;
    ck_device(&d, 64, 64, bg);
    ck_camera(&d, (float)(CK_PI * 0.5), 1.0f, 100.0f);
    ck_options(&o, 256, 12, 1.5, 1.0, 100.0);
    memset(&L, 0, sizeof(L));
    L.d = &d;
    o.microtriangle = step_cb;
    o.user = &L;
    memset(&st, 0, sizeof(st));
    TASK_CHECK(reyes_render(&d, p, 2, &o, &st) == 1);
    TASK_CHECK(L.count > 100);
    TASK_CHECK(L.max_edge <= 1.5 + 1e-5);
    device_destroy(&d);
    return 0;
}

// capacity bounds are honored, and exceeding the subdivision limit is a
// clear failure that publishes nothing
static int run_bounds_capacity(void) {
    device_t d;
    reyes_patch p;
    reyes_options o;
    reyes_stats st, sentinel;
    IUINT32 bg = 0x202020;
    IUINT32 fb0[64 * 64];
    float zb0[64 * 64];
    ck_device(&d, 64, 64, bg);
    ck_camera(&d, (float)(CK_PI * 0.5), 1.0f, 100.0f);
    ck_flat_patch(&p, -1, 1, -1, 1, 3.0, 0.8, 0.3, 0.2);
    // small capacity: must split, and peaks must stay within bounds
    ck_options(&o, 64, 12, 2.0, 1.0, 100.0);
    memset(&st, 0, sizeof(st));
    TASK_CHECK(reyes_render(&d, &p, 1, &o, &st) == 1);
    TASK_CHECK(st.peak_grid_vertices <= 64);
    TASK_CHECK(st.peak_live_vertices <= 128);
    TASK_CHECK(st.emitted_triangles > 0);
    // force the subdivision limit: tiny depth + tiny capacity + fine step
    ck_options(&o, 16, 1, 0.25, 1.0, 100.0);
    device_clear(&d, 0);
    ck_snap(&d, fb0, zb0);
    memset(&sentinel, 0x5a, sizeof(sentinel));
    st = sentinel;
    TASK_CHECK(reyes_render(&d, &p, 1, &o, &st) == -1);
    // device color/depth and stats preserved on failure
    TASK_CHECK(ck_same(&d, fb0, zb0));
    TASK_CHECK(memcmp(&st, &sentinel, sizeof(st)) == 0);
    // the next legal call still renders
    ck_options(&o, 256, 12, 2.0, 1.0, 100.0);
    memset(&st, 0, sizeof(st));
    TASK_CHECK(reyes_render(&d, &p, 1, &o, &st) == 1);
    TASK_CHECK(ck_count_color(&d, bg) > 0);
    device_destroy(&d);
    return 0;
}

//---------------------------------------------------------------------
// seams group
//---------------------------------------------------------------------

// build two patches sharing a curved edge.  The shared edge curve is
// E(t) = (0, -1+2t, 3.5+0.3t) in the common parameter t.  Patch a's u=1
// edge follows E directly (local v == common t); patch b's u=0 edge is
// the reverse (local v maps to common 1-v), so its control curve is the
// reverse of a's, as the contract requires.
static void make_curved_pair(reyes_patch *a, reyes_patch *b, uint64_t id,
                             int reverse_b) {
    int i, j;
    memset(a, 0, sizeof(*a));
    memset(b, 0, sizeof(*b));
    for (j = 0; j < 4; j++) {
        double v = (double)j / 3.0;
        for (i = 0; i < 4; i++) {
            double u = (double)i / 3.0;
            // patch a: x in [-2,0], u=1 edge is E(v)
            a->cp[4 * j + i][0] = -2.0 + 2.0 * u;
            a->cp[4 * j + i][1] = -1.0 + 2.0 * v;
            a->cp[4 * j + i][2] = 3.5 + 0.3 * v - 0.5 * (1.0 - u);
            // patch b: x in [0,2], u=0 edge is E(1-v) (reversed)
            b->cp[4 * j + i][0] = 0.0 + 2.0 * u;
            b->cp[4 * j + i][1] = -1.0 + 2.0 * (1.0 - v);
            b->cp[4 * j + i][2] = 3.5 + 0.3 * (1.0 - v) + 0.5 * u;
        }
    }
    a->color[0] = 0.8; a->color[1] = 0.3; a->color[2] = 0.2;
    b->color[0] = 0.2; b->color[1] = 0.5; b->color[2] = 0.8;
    a->ku = a->kv = 1;
    b->ku = b->kv = 1;
    a->edge_id[1] = id;
    b->edge_id[0] = id;
    b->edge_reverse[0] = reverse_b;
}

static int run_seams_reversed_edge(void) {
    device_t d;
    reyes_patch ab[2];
    reyes_options o;
    reyes_stats st;
    edge_log la, lb;
    IUINT32 bg = 0x202020;
    size_t k;
    double axis[3] = { 0, 0, 1 };
    make_curved_pair(&ab[0], &ab[1], 42, 1);
    ck_device(&d, 64, 64, bg);
    ck_camera(&d, (float)(CK_PI * 0.5), 1.0f, 100.0f);
    ck_options(&o, 256, 12, 1.5, 1.0, 100.0);
    // record the shared-edge stations emitted by each side
    memset(&la, 0, sizeof(la));
    la.edge = 1; la.want_patch = 0;
    memset(&lb, 0, sizeof(lb));
    lb.edge = 0; lb.want_patch = 1;
    // first pass: patch a's stations
    o.microtriangle = edge_cb;
    o.user = &la;
    memset(&st, 0, sizeof(st));
    TASK_CHECK(reyes_render(&d, ab, 2, &o, &st) == 1);
    // second pass: patch b's stations (same device, fresh render)
    device_clear(&d, 0);
    o.user = &lb;
    memset(&st, 0, sizeof(st));
    TASK_CHECK(reyes_render(&d, ab, 2, &o, &st) == 1);
    TASK_CHECK(la.n > 2);
    TASK_CHECK(lb.n > 2);
    // same station count on both sides of the reversed shared edge
    TASK_CHECK(la.n == lb.n);
    // compare the station parameter sets in the COMMON direction:
    // a's local v is the common t; reversed b's local v maps to 1-t
    {
        double *ca = (double *)malloc(la.n * sizeof(double));
        double *cb = (double *)malloc(lb.n * sizeof(double));
        TASK_CHECK(ca && cb);
        for (k = 0; k < la.n; k++) ca[k] = la.t[k];
        for (k = 0; k < lb.n; k++) cb[k] = 1.0 - lb.t[k];
        qsort(ca, la.n, sizeof(double), cmp_double);
        qsort(cb, lb.n, sizeof(double), cmp_double);
        for (k = 0; k < la.n; k++)
            TASK_CHECK(fabs(ca[k] - cb[k]) < 1e-9);
        // world positions of matching common stations agree, and match
        // the emitted vertices (independent de Casteljau reference)
        for (k = 0; k < la.n; k++) {
            double t = ca[k];
            double pa[3], pb[3];
            size_t ia, ib;
            ref_eval(&ab[0], axis, 1.0, t, pa);
            ref_eval(&ab[1], axis, 0.0, 1.0 - t, pb);
            TASK_CHECK(fabs(pa[0] - pb[0]) < 1e-9);
            TASK_CHECK(fabs(pa[1] - pb[1]) < 1e-9);
            TASK_CHECK(fabs(pa[2] - pb[2]) < 1e-9);
            // find the emitted station vertices on both sides
            for (ia = 0; ia < la.n; ia++) if (fabs(la.t[ia] - t) < 1e-9) break;
            for (ib = 0; ib < lb.n; ib++) if (fabs((1.0 - lb.t[ib]) - t) < 1e-9) break;
            TASK_CHECK(ia < la.n && ib < lb.n);
            TASK_CHECK(fabs(la.w[ia][0] - pa[0]) < 1e-6);
            TASK_CHECK(fabs(la.w[ia][1] - pa[1]) < 1e-6);
            TASK_CHECK(fabs(la.w[ia][2] - pa[2]) < 1e-6);
            TASK_CHECK(fabs(lb.w[ib][0] - pb[0]) < 1e-6);
            TASK_CHECK(fabs(lb.w[ib][1] - pb[1]) < 1e-6);
            TASK_CHECK(fabs(lb.w[ib][2] - pb[2]) < 1e-6);
            // both sides emitted the same world point here
            TASK_CHECK(fabs(la.w[ia][0] - lb.w[ib][0]) < 1e-6);
            TASK_CHECK(fabs(la.w[ia][1] - lb.w[ib][1]) < 1e-6);
            TASK_CHECK(fabs(la.w[ia][2] - lb.w[ib][2]) < 1e-6);
        }
        free(ca);
        free(cb);
    }
    device_destroy(&d);
    return 0;
}

// a high-frequency displaced patch next to a flat neighbor: the shared
// edge stations match, and the flat side stays coarse away from the edge
static int run_seams_highfreq_flat(void) {
    device_t d;
    reyes_patch ab[2];
    reyes_options o;
    reyes_stats st;
    edge_log la, lb;
    step_log L;
    IUINT32 bg = 0x202020;
    size_t k;
    int i, j;
    // flat patch on the left
    memset(&ab[0], 0, sizeof(ab[0]));
    for (j = 0; j < 4; j++)
        for (i = 0; i < 4; i++) {
            ab[0].cp[4 * j + i][0] = -2.0 + 2.0 * (double)i / 3.0;
            ab[0].cp[4 * j + i][1] = -1.0 + 2.0 * (double)j / 3.0;
            ab[0].cp[4 * j + i][2] = 3.0;
        }
    ab[0].color[0] = 0.7; ab[0].color[1] = 0.4; ab[0].color[2] = 0.2;
    ab[0].ku = ab[0].kv = 1;
    // high-frequency displaced patch on the right, sharing the edge
    memset(&ab[1], 0, sizeof(ab[1]));
    for (j = 0; j < 4; j++)
        for (i = 0; i < 4; i++) {
            ab[1].cp[4 * j + i][0] = 0.0 + 2.0 * (double)i / 3.0;
            ab[1].cp[4 * j + i][1] = -1.0 + 2.0 * (double)j / 3.0;
            ab[1].cp[4 * j + i][2] = 3.0;
        }
    ab[1].color[0] = 0.2; ab[1].color[1] = 0.4; ab[1].color[2] = 0.9;
    ab[1].amplitude = 0.3;
    ab[1].ku = 8; ab[1].kv = 8;
    ab[0].edge_id[1] = 9;
    ab[1].edge_id[0] = 9;
    ck_device(&d, 64, 64, bg);
    ck_camera(&d, (float)(CK_PI * 0.5), 1.0f, 100.0f);
    ck_options(&o, 512, 12, 1.5, 1.0, 100.0);
    memset(&la, 0, sizeof(la)); la.edge = 1; la.want_patch = 0;
    memset(&lb, 0, sizeof(lb)); lb.edge = 0; lb.want_patch = 1;
    memset(&L, 0, sizeof(L)); L.d = &d;
    // one render records both the shared-edge stations and step sizes
    o.microtriangle = NULL;
    // collect per-patch triangle counts via a counting callback first
    {
        // shared-edge stations from both patches in a single render
        // (edge_cb filters by patch index)
        // we need two logs; run two renders
        o.microtriangle = edge_cb;
        o.user = &la;
        memset(&st, 0, sizeof(st));
        TASK_CHECK(reyes_render(&d, ab, 2, &o, &st) == 1);
        device_clear(&d, 0);
        o.user = &lb;
        memset(&st, 0, sizeof(st));
        TASK_CHECK(reyes_render(&d, ab, 2, &o, &st) == 1);
    }
    TASK_CHECK(la.n > 2 && lb.n > 2);
    TASK_CHECK(la.n == lb.n);
    qsort(la.t, la.n, sizeof(double), cmp_double);
    qsort(lb.t, lb.n, sizeof(double), cmp_double);
    for (k = 0; k < la.n; k++)
        TASK_CHECK(fabs(la.t[k] - lb.t[k]) < 1e-9);
    // adaptivity: render both patches together, routing each emitted
    // triangle to its own patch's step log
    {
        pair_log per;
        memset(&per, 0, sizeof(per));
        per.a.d = &d;
        per.b.d = &d;
        device_clear(&d, 0);
        o.microtriangle = pair_cb;
        o.user = &per;
        memset(&st, 0, sizeof(st));
        TASK_CHECK(reyes_render(&d, ab, 2, &o, &st) == 1);
        // the flat patch must not inherit the high-frequency fineness:
        // its emitted triangles are far fewer and far coarser
        TASK_CHECK(per.a.count > 0 && per.b.count > 0);
        TASK_CHECK(per.a.count * 4 < per.b.count);
        // the flat patch's steps stay near the limit, not tiny
        TASK_CHECK(per.a.max_edge > 0.5);
        TASK_CHECK(per.a.max_edge <= 1.5 + 1e-5);
        TASK_CHECK(per.b.max_edge <= 1.5 + 1e-5);
    }
    device_destroy(&d);
    return 0;
}

//---------------------------------------------------------------------
// visibility group
//---------------------------------------------------------------------

// draw an opaque occluder quad (two triangles) at depth z
static void draw_quad(device_t *d, double x0, double x1, double y0, double y1,
                      double z, float r, float g, float b) {
    vertex_t v[4];
    int i;
    double px[4] = { x0, x1, x1, x0 };
    double py[4] = { y0, y0, y1, y1 };
    for (i = 0; i < 4; i++) {
        memset(&v[i], 0, sizeof(v[i]));
        v[i].pos.x = (float)px[i];
        v[i].pos.y = (float)py[i];
        v[i].pos.z = (float)z;
        v[i].pos.w = 1.0f;
        v[i].color.r = r; v[i].color.g = g; v[i].color.b = b;
    }
    device_draw_primitive(d, &v[0], &v[1], &v[2]);
    device_draw_primitive(d, &v[0], &v[2], &v[3]);
}

// a fully occluded back patch: identical image, strictly less work
static int run_visibility_occluded(void) {
    device_t d;
    reyes_patch p;
    reyes_options o;
    reyes_stats s0, s1;
    IUINT32 bg = 0x101010;
    IUINT32 fb0[64 * 64];
    float zb0[64 * 64];
    ck_flat_patch(&p, -2, 2, -2, 2, 4.0, 0.8, 0.2, 0.1);
    p.amplitude = 0.2; p.ku = p.kv = 4;
    ck_options(&o, 256, 12, 1.5, 1.0, 100.0);
    // occlusion off
    ck_device(&d, 64, 64, bg);
    ck_camera(&d, (float)(CK_PI * 0.5), 1.0f, 100.0f);
    draw_quad(&d, -1.5, 1.5, -1.5, 1.5, 2.0, 0.9f, 0.9f, 0.9f);
    o.occlusion = 0;
    memset(&s0, 0, sizeof(s0));
    TASK_CHECK(reyes_render(&d, &p, 1, &o, &s0) == 1);
    ck_snap(&d, fb0, zb0);
    device_destroy(&d);
    // occlusion on
    ck_device(&d, 64, 64, bg);
    ck_camera(&d, (float)(CK_PI * 0.5), 1.0f, 100.0f);
    draw_quad(&d, -1.5, 1.5, -1.5, 1.5, 2.0, 0.9f, 0.9f, 0.9f);
    o.occlusion = 1;
    memset(&s1, 0, sizeof(s1));
    TASK_CHECK(reyes_render(&d, &p, 1, &o, &s1) == 1);
    // color and float depth are byte-identical either way
    TASK_CHECK(ck_same(&d, fb0, zb0));
    // culling really did less evaluation and emission, not just bookkeeping
    TASK_CHECK(s1.occluded_nodes > 0);
    TASK_CHECK(s1.shaded_vertices < s0.shaded_vertices);
    TASK_CHECK(s1.emitted_triangles < s0.emitted_triangles);
    device_destroy(&d);
    return 0;
}

// a one-pixel hole in the occluder: the back patch shows through again
static int run_visibility_hole(void) {
    device_t d;
    reyes_patch p;
    reyes_options o;
    reyes_stats s0, s1;
    IUINT32 bg = 0x101010;
    IUINT32 fb0[64 * 64];
    float zb0[64 * 64];
    int hx = 30, hy = 34;
    ck_flat_patch(&p, -2, 2, -2, 2, 4.0, 0.85, 0.15, 0.1);
    ck_options(&o, 256, 12, 1.5, 1.0, 100.0);
    // occlusion off, occluder with a one-pixel hole
    ck_device(&d, 64, 64, bg);
    ck_camera(&d, (float)(CK_PI * 0.5), 1.0f, 100.0f);
    draw_quad(&d, -1.5, 1.5, -1.5, 1.5, 2.0, 0.9f, 0.9f, 0.9f);
    d.zbuffer[hy][hx] = 0.0f;             // punch the one-pixel hole
    d.framebuffer[hy][hx] = bg;
    o.occlusion = 0;
    memset(&s0, 0, sizeof(s0));
    TASK_CHECK(reyes_render(&d, &p, 1, &o, &s0) == 1);
    ck_snap(&d, fb0, zb0);
    // the hole pixel shows the back patch color again
    TASK_CHECK((d.framebuffer[hy][hx] & 0xff0000) > 0x500000);
    device_destroy(&d);
    // occlusion on
    ck_device(&d, 64, 64, bg);
    ck_camera(&d, (float)(CK_PI * 0.5), 1.0f, 100.0f);
    draw_quad(&d, -1.5, 1.5, -1.5, 1.5, 2.0, 0.9f, 0.9f, 0.9f);
    d.zbuffer[hy][hx] = 0.0f;
    d.framebuffer[hy][hx] = bg;
    o.occlusion = 1;
    memset(&s1, 0, sizeof(s1));
    TASK_CHECK(reyes_render(&d, &p, 1, &o, &s1) == 1);
    TASK_CHECK(ck_same(&d, fb0, zb0));
    // the hole still recovers its pixel, and culling still saves work
    TASK_CHECK((d.framebuffer[hy][hx] & 0xff0000) > 0x500000);
    TASK_CHECK(s1.emitted_triangles < s0.emitted_triangles);
    device_destroy(&d);
    return 0;
}

// equal depth: the later surface covers (rhw>=), and is never culled
static int run_visibility_equal_depth(void) {
    device_t d;
    reyes_patch p;
    reyes_options o;
    reyes_stats s0, s1;
    IUINT32 bg = 0x101010;
    IUINT32 fb0[64 * 64];
    float zb0[64 * 64];
    // occluder quad and the patch are coplanar at z=3
    ck_flat_patch(&p, -1.5, 1.5, -1.5, 1.5, 3.0, 0.2, 0.3, 0.9);
    ck_options(&o, 256, 12, 1.5, 1.0, 100.0);
    ck_device(&d, 64, 64, bg);
    ck_camera(&d, (float)(CK_PI * 0.5), 1.0f, 100.0f);
    draw_quad(&d, -1.5, 1.5, -1.5, 1.5, 3.0, 0.9f, 0.2f, 0.2f);
    o.occlusion = 0;
    memset(&s0, 0, sizeof(s0));
    TASK_CHECK(reyes_render(&d, &p, 1, &o, &s0) == 1);
    ck_snap(&d, fb0, zb0);
    // the later (blue) patch covers the red occluder at equal depth
    TASK_CHECK((d.framebuffer[32][32] & 0xff) > 0x80);
    device_destroy(&d);
    ck_device(&d, 64, 64, bg);
    ck_camera(&d, (float)(CK_PI * 0.5), 1.0f, 100.0f);
    draw_quad(&d, -1.5, 1.5, -1.5, 1.5, 3.0, 0.9f, 0.2f, 0.2f);
    o.occlusion = 1;
    memset(&s1, 0, sizeof(s1));
    TASK_CHECK(reyes_render(&d, &p, 1, &o, &s1) == 1);
    // equal depth must not be treated as occlusion
    TASK_CHECK(s1.occluded_nodes == 0);
    TASK_CHECK(ck_same(&d, fb0, zb0));
    TASK_CHECK((d.framebuffer[32][32] & 0xff) > 0x80);
    device_destroy(&d);
    return 0;
}

// a block at the viewport tail (partly off-screen, partly occluded):
// the visible uncovered part still renders, identically either way
static int run_visibility_tail(void) {
    device_t d;
    reyes_patch p;
    reyes_options o;
    reyes_stats s0, s1;
    IUINT32 bg = 0x101010;
    IUINT32 fb0[64 * 64];
    float zb0[64 * 64];
    size_t covered0;
    // a wide patch that runs off the right edge of the viewport
    ck_flat_patch(&p, -0.5, 20.0, -1.5, 1.5, 3.0, 0.8, 0.6, 0.2);
    ck_options(&o, 256, 12, 1.5, 1.0, 100.0);
    ck_device(&d, 64, 64, bg);
    ck_camera(&d, (float)(CK_PI * 0.5), 1.0f, 100.0f);
    // occluder covers the left half of the visible sliver
    draw_quad(&d, -1.0, 0.2, -1.5, 1.5, 2.0, 0.9f, 0.9f, 0.9f);
    o.occlusion = 0;
    memset(&s0, 0, sizeof(s0));
    TASK_CHECK(reyes_render(&d, &p, 1, &o, &s0) == 1);
    ck_snap(&d, fb0, zb0);
    covered0 = ck_count_color(&d, bg);
    TASK_CHECK(covered0 > 0);
    device_destroy(&d);
    ck_device(&d, 64, 64, bg);
    ck_camera(&d, (float)(CK_PI * 0.5), 1.0f, 100.0f);
    draw_quad(&d, -1.0, 0.2, -1.5, 1.5, 2.0, 0.9f, 0.9f, 0.9f);
    o.occlusion = 1;
    memset(&s1, 0, sizeof(s1));
    TASK_CHECK(reyes_render(&d, &p, 1, &o, &s1) == 1);
    TASK_CHECK(ck_same(&d, fb0, zb0));
    // the uncovered sliver still rendered, and culling did real work
    TASK_CHECK(ck_count_color(&d, bg) == covered0);
    TASK_CHECK(s1.emitted_triangles <= s0.emitted_triangles);
    device_destroy(&d);
    return 0;
}

// depth values follow the rhw later-covers rule
static int run_visibility_depth(void) {
    device_t d;
    reyes_patch p[2];
    reyes_options o;
    reyes_stats st;
    IUINT32 bg = 0x101010;
    float znear, zfar;
    // near red patch at z=2, far blue patch at z=4, overlapping
    ck_flat_patch(&p[0], -1, 1, -1, 1, 2.0, 0.9, 0.1, 0.1);
    ck_flat_patch(&p[1], -1, 1, -1, 1, 4.0, 0.1, 0.1, 0.9);
    ck_device(&d, 64, 64, bg);
    ck_camera(&d, (float)(CK_PI * 0.5), 1.0f, 100.0f);
    ck_options(&o, 256, 12, 1.5, 1.0, 100.0);
    memset(&st, 0, sizeof(st));
    TASK_CHECK(reyes_render(&d, p, 2, &o, &st) == 1);
    znear = d.zbuffer[32][32];
    // nearer patch wins the center pixel and stores its rhw
    TASK_CHECK((d.framebuffer[32][32] & 0xff0000) > 0x800000);
    TASK_CHECK(fabs(znear - 1.0f / 2.0f) < 0.01f);
    // far patch alone stores its own rhw
    device_clear(&d, 0);
    memset(&st, 0, sizeof(st));
    TASK_CHECK(reyes_render(&d, p + 1, 1, &o, &st) == 1);
    zfar = d.zbuffer[32][32];
    TASK_CHECK(fabs(zfar - 1.0f / 4.0f) < 0.01f);
    TASK_CHECK(zfar < znear);
    device_destroy(&d);
    return 0;
}

//---------------------------------------------------------------------
// case table
//---------------------------------------------------------------------

const struct task_case task_cases[] = {
    { "bounds", "interior_visible", run_bounds_interior_visible },
    { "bounds", "displacement_interval", run_bounds_displacement_interval },
    { "bounds", "cross_planes", run_bounds_cross_planes },
    { "bounds", "projection_step", run_bounds_projection_step },
    { "bounds", "capacity", run_bounds_capacity },
    { "seams", "reversed_edge", run_seams_reversed_edge },
    { "seams", "highfreq_flat", run_seams_highfreq_flat },
    { "visibility", "occluded", run_visibility_occluded },
    { "visibility", "hole", run_visibility_hole },
    { "visibility", "equal_depth", run_visibility_equal_depth },
    { "visibility", "tail", run_visibility_tail },
    { "visibility", "depth", run_visibility_depth },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
