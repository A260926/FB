/*
 * tests/irregular_shadow.c - Tests for the irregular shadow channel.
 *
 * Registered groups: capture, visibility, lighting, hierarchy.
 *
 * Small-scene shadow references are computed with an independent
 * finite-segment triangle intersection routine (double precision),
 * never with the production hierarchical rasterizer.
 */

#include "task_support/check.h"
#include "mytinygl.h"
#include "irregular_shadow.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>

/* ================================================================= */
/* Common helpers                                                    */
/* ================================================================= */

static GLState *new_ctx(int w, int h)
{
    GLState *ctx = gl_create_context(w, h);
    gl_make_current(ctx);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glShadeModel(GL_PHONG);
    glEnable(GL_LIGHTING);
    glEnable(GL_NORMALIZE);
    return ctx;
}

static void free_ctx(GLState *ctx)
{
    gl_make_current(NULL);
    gl_destroy_context(ctx);
}

static void set_material(GLenum pname, float r, float g, float b, float a)
{
    GLfloat v[4] = {r, g, b, a};
    glMaterialfv(GL_FRONT_AND_BACK, pname, v);
}

static void set_light(GLenum light, GLenum pname, float r, float g, float b, float a)
{
    GLfloat v[4] = {r, g, b, a};
    glLightfv(light, pname, v);
}

/* Standard directional-light scene lighting: selected GL_LIGHT0 with
 * white diffuse, everything else black, small emission. */
static void std_lighting(float emission)
{
    GLfloat zero[4] = {0, 0, 0, 1};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, zero);
    set_light(GL_LIGHT0, GL_AMBIENT, 0, 0, 0, 1);
    set_light(GL_LIGHT0, GL_DIFFUSE, 1, 1, 1, 1);
    set_light(GL_LIGHT0, GL_SPECULAR, 0, 0, 0, 1);
    set_light(GL_LIGHT0, GL_POSITION, -0.6f, 0.0f, 0.8f, 0.0f);
    glEnable(GL_LIGHT0);
    set_material(GL_AMBIENT, 0, 0, 0, 1);
    set_material(GL_DIFFUSE, 1, 1, 1, 1);
    set_material(GL_SPECULAR, 0, 0, 0, 1);
    set_material(GL_EMISSION, emission, emission, emission, 1);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 0.0f);
}

/* Light matrix from orthonormal-ish rows: lx = ex.P + t0, etc. */
static void light_mat(float out[16],
                      double ex0, double ex1, double ex2,
                      double ey0, double ey1, double ey2,
                      double ez0, double ez1, double ez2,
                      double t0, double t1, double t2)
{
    double m[16] = {
        ex0, ey0, ez0, 0.0,
        ex1, ey1, ez1, 0.0,
        ex2, ey2, ez2, 0.0,
        t0,  t1,  t2,  1.0
    };
    int i;
    for (i = 0; i < 16; i++) out[i] = (float)m[i];
}

/* Standard tilted light matrix matching light direction (-0.6, 0, 0.8):
 * lx = 0.16x + 0.12z, ly = 0.2y, lz = 0.12x - 0.16z */
static void std_light_mat(float out[16])
{
    light_mat(out,
              0.16, 0.0, 0.12,
              0.0, 0.2, 0.0,
              0.12, 0.0, -0.16,
              0.0, 0.0, 0.0);
}

/* Geometry builder */
#define MAX_VERTS 512
typedef struct {
    mtgl_shadow_vertex v[MAX_VERTS];
    size_t n; /* vertex count (multiple of 3) */
} geobuf_t;

static void add_vert(geobuf_t *g, float x, float y, float z,
                     float nx, float ny, float nz, float u, float vv)
{
    mtgl_shadow_vertex *sv = &g->v[g->n++];
    sv->position[0] = x; sv->position[1] = y; sv->position[2] = z;
    sv->normal[0] = nx; sv->normal[1] = ny; sv->normal[2] = nz;
    sv->uv[0] = u; sv->uv[1] = vv;
}

/* Quad from 4 corners (a,b,c,d), normal (0,0,1), UV = ((x+2)/4, (y+2)/4) */
static void add_quad(geobuf_t *g,
                     float ax, float ay, float az,
                     float bx, float by, float bz,
                     float cx, float cy, float cz,
                     float dx, float dy, float dz)
{
    float ua = (ax + 2.0f) / 4.0f, va = (ay + 2.0f) / 4.0f;
    float ub = (bx + 2.0f) / 4.0f, vb = (by + 2.0f) / 4.0f;
    float uc = (cx + 2.0f) / 4.0f, vc = (cy + 2.0f) / 4.0f;
    float ud = (dx + 2.0f) / 4.0f, vd = (dy + 2.0f) / 4.0f;
    add_vert(g, ax, ay, az, 0, 0, 1, ua, va);
    add_vert(g, bx, by, bz, 0, 0, 1, ub, vb);
    add_vert(g, cx, cy, cz, 0, 0, 1, uc, vc);
    add_vert(g, ax, ay, az, 0, 0, 1, ua, va);
    add_vert(g, cx, cy, cz, 0, 0, 1, uc, vc);
    add_vert(g, dx, dy, dz, 0, 0, 1, ud, vd);
}

static void add_quad_uv(geobuf_t *g,
                        float ax, float ay, float az, float ua, float va,
                        float bx, float by, float bz, float ub, float vb,
                        float cx, float cy, float cz, float uc, float vc,
                        float dx, float dy, float dz, float ud, float vd)
{
    add_vert(g, ax, ay, az, 0, 0, 1, ua, va);
    add_vert(g, bx, by, bz, 0, 0, 1, ub, vb);
    add_vert(g, cx, cy, cz, 0, 0, 1, uc, vc);
    add_vert(g, ax, ay, az, 0, 0, 1, ua, va);
    add_vert(g, cx, cy, cz, 0, 0, 1, uc, vc);
    add_vert(g, dx, dy, dz, 0, 0, 1, ud, vd);
}

static color_t fb_pixel(GLState *ctx, int x, int y)
{
    return color_from_rgba32(ctx->framebuffer.color[y * ctx->framebuffer.width + x]);
}

static int fb_all_clear(GLState *ctx)
{
    int i, n = ctx->framebuffer.width * ctx->framebuffer.height;
    uint32_t clear_pixel = color_to_rgba32(color(0, 0, 0, 1));
    for (i = 0; i < n; i++) {
        if (ctx->framebuffer.color[i] != clear_pixel) return 0;
        if (ctx->framebuffer.depth[i] != 1.0f) return 0;
    }
    return 1;
}

static int nearf(float a, float b, float tol)
{
    return fabsf(a - b) <= tol;
}

/* ================================================================= */
/* Independent reference (double precision)                          */
/* ================================================================= */

typedef struct {
    double mv[16], proj[16], light[16];
    double ldir[3]; /* eye-space unit vector toward the light */
    double bias;
    const mtgl_shadow_vertex *verts;
    size_t ntris;
    int vp_x, vp_y, vp_w, vp_h;
} ref_t;

static void dmat_mul(const double a[16], const double b[16], double o[16])
{
    double r[16];
    int c, rr;
    for (c = 0; c < 4; c++)
        for (rr = 0; rr < 4; rr++)
            r[c * 4 + rr] = a[rr] * b[c * 4] + a[4 + rr] * b[c * 4 + 1] +
                            a[8 + rr] * b[c * 4 + 2] + a[12 + rr] * b[c * 4 + 3];
    memcpy(o, r, sizeof(r));
}

static void dmat_vec(const double m[16], const double v[4], double o[4])
{
    double r[4];
    int i;
    for (i = 0; i < 4; i++)
        r[i] = m[i] * v[0] + m[4 + i] * v[1] + m[8 + i] * v[2] + m[12 + i] * v[3];
    memcpy(o, r, sizeof(r));
}

static int dmat_inv(const double m[16], double o[16])
{
    double a[4][8];
    int r, c, k, piv;
    for (r = 0; r < 4; r++) {
        for (c = 0; c < 4; c++) {
            a[r][c] = m[c * 4 + r];
            a[r][4 + c] = (r == c) ? 1.0 : 0.0;
        }
    }
    for (c = 0; c < 4; c++) {
        double d, f;
        piv = c;
        for (r = c + 1; r < 4; r++)
            if (fabs(a[r][c]) > fabs(a[piv][c])) piv = r;
        if (fabs(a[piv][c]) < 1e-14) return 0;
        if (piv != c)
            for (k = 0; k < 8; k++) {
                double t = a[c][k];
                a[c][k] = a[piv][k];
                a[piv][k] = t;
            }
        d = a[c][c];
        for (k = 0; k < 8; k++) a[c][k] /= d;
        for (r = 0; r < 4; r++) {
            if (r == c) continue;
            f = a[r][c];
            for (k = 0; k < 8; k++) a[r][k] -= f * a[c][k];
        }
    }
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++)
            o[c * 4 + r] = a[r][4 + c];
    return 1;
}

static void d_ortho(double m[16], double l, double r, double b, double t,
                    double n, double f)
{
    double tmp[16] = {
        2.0 / (r - l), 0, 0, 0,
        0, 2.0 / (t - b), 0, 0,
        0, 0, -2.0 / (f - n), 0,
        -(r + l) / (r - l), -(t + b) / (t - b), -(f + n) / (f - n), 1
    };
    memcpy(m, tmp, sizeof(tmp));
}

static void d_frustum(double m[16], double l, double r, double b, double t,
                      double n, double f)
{
    double tmp[16] = {
        2.0 * n / (r - l), 0, 0, 0,
        0, 2.0 * n / (t - b), 0, 0,
        (r + l) / (r - l), (t + b) / (t - b), -(f + n) / (f - n), -1,
        0, 0, -2.0 * f * n / (f - n), 0
    };
    memcpy(m, tmp, sizeof(tmp));
}

static void d_identity(double m[16])
{
    int i;
    for (i = 0; i < 16; i++) m[i] = (i % 5 == 0) ? 1.0 : 0.0;
}

typedef struct {
    double t, u, v, margin;
    int hit;
} trhit_t;

static trhit_t tri_ray(const double ro[3], const double rd[3],
                       const double v0[3], const double v1[3], const double v2[3])
{
    trhit_t h;
    double e1[3], e2[3], p[3], tv[3], q[3], det, inv, u, v, t;
    h.hit = 0;
    h.t = h.u = h.v = 0.0;
    h.margin = 1e9;
    e1[0] = v1[0] - v0[0]; e1[1] = v1[1] - v0[1]; e1[2] = v1[2] - v0[2];
    e2[0] = v2[0] - v0[0]; e2[1] = v2[1] - v0[1]; e2[2] = v2[2] - v0[2];
    p[0] = rd[1] * e2[2] - rd[2] * e2[1];
    p[1] = rd[2] * e2[0] - rd[0] * e2[2];
    p[2] = rd[0] * e2[1] - rd[1] * e2[0];
    det = e1[0] * p[0] + e1[1] * p[1] + e1[2] * p[2];
    if (fabs(det) < 1e-12) return h;
    inv = 1.0 / det;
    tv[0] = ro[0] - v0[0]; tv[1] = ro[1] - v0[1]; tv[2] = ro[2] - v0[2];
    u = (tv[0] * p[0] + tv[1] * p[1] + tv[2] * p[2]) * inv;
    q[0] = tv[1] * e1[2] - tv[2] * e1[1];
    q[1] = tv[2] * e1[0] - tv[0] * e1[2];
    q[2] = tv[0] * e1[1] - tv[1] * e1[0];
    v = (rd[0] * q[0] + rd[1] * q[1] + rd[2] * q[2]) * inv;
    t = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) * inv;
    h.t = t;
    h.u = u;
    h.v = v;
    {
        double m0 = u < v ? u : v;
        double m1 = 1.0 - u - v;
        h.margin = m0 < m1 ? m0 : m1;
    }
    h.hit = (u >= 0.0 && v >= 0.0 && u + v <= 1.0);
    return h;
}

static void ref_eye_verts(const ref_t *R, size_t tri, double v[3][3])
{
    int k;
    for (k = 0; k < 3; k++) {
        const mtgl_shadow_vertex *sv = &R->verts[tri * 3 + k];
        double o[4] = {sv->position[0], sv->position[1], sv->position[2], 1.0};
        double e[4];
        dmat_vec(R->mv, o, e);
        v[k][0] = e[0];
        v[k][1] = e[1];
        v[k][2] = e[2];
    }
}

/* Camera ray through integer pixel (px, py), inverting the exact
 * ndc_to_screen mapping at that integer point. */
static void ref_ray(const ref_t *R, int px, int py, double ro[3], double rd[3])
{
    double nx = (px - R->vp_x) / (0.5 * R->vp_w) - 1.0;
    double ny = 1.0 - (py - R->vp_y) / (0.5 * R->vp_h);
    double pm[16], inv[16], a[4], b[4];
    double pa[3], pb[3], len;
    int k;
    dmat_mul(R->proj, R->mv, pm);
    dmat_inv(pm, inv);
    {
        double ta[4] = {nx, ny, -1.0, 1.0};
        double tb[4] = {nx, ny, 1.0, 1.0};
        dmat_vec(inv, ta, a);
        dmat_vec(inv, tb, b);
    }
    for (k = 0; k < 3; k++) {
        pa[k] = a[k] / a[3];
        pb[k] = b[k] / b[3];
        rd[k] = pb[k] - pa[k];
        ro[k] = pa[k];
    }
    len = sqrt(rd[0] * rd[0] + rd[1] * rd[1] + rd[2] * rd[2]);
    for (k = 0; k < 3; k++) rd[k] /= len;
}

/* Distance from point to 2D segment */
static double seg_dist2d(double px, double py,
                         double ax, double ay, double bx, double by)
{
    double dx = bx - ax, dy = by - ay;
    double len2 = dx * dx + dy * dy;
    double t = 0.0;
    if (len2 > 0.0) {
        t = ((px - ax) * dx + (py - ay) * dy) / len2;
        if (t < 0.0) t = 0.0;
        if (t > 1.0) t = 1.0;
    }
    {
        double cx = ax + t * dx - px;
        double cy = ay + t * dy - py;
        return sqrt(cx * cx + cy * cy);
    }
}

/* Sutherland-Hodgman clip of a polygon (clip space, double) against the
 * six frustum planes; mirrors the production clip_triangle planes. */
static int clip_poly_plane(const double in[][4], int n, double out[][4], int plane)
{
    int m = 0, i;
    if (n == 0) return 0;
    for (i = 0; i < n; i++) {
        const double *prev = in[(i + n - 1) % n];
        const double *curr = in[i];
        double dp, dc, t;
        switch (plane) {
            case 0: dp = prev[2] + prev[3]; dc = curr[2] + curr[3]; break;
            case 1: dp = prev[3] - prev[2]; dc = curr[3] - curr[2]; break;
            case 2: dp = prev[0] + prev[3]; dc = curr[0] + curr[3]; break;
            case 3: dp = prev[3] - prev[0]; dc = curr[3] - curr[0]; break;
            case 4: dp = prev[1] + prev[3]; dc = curr[1] + curr[3]; break;
            default: dp = prev[3] - prev[1]; dc = curr[3] - curr[1]; break;
        }
        if (dp >= 0.0) {
            if (dc >= 0.0) {
                memcpy(out[m++], curr, 4 * sizeof(double));
            } else {
                t = dp / (dp - dc);
                out[m][0] = prev[0] + t * (curr[0] - prev[0]);
                out[m][1] = prev[1] + t * (curr[1] - prev[1]);
                out[m][2] = prev[2] + t * (curr[2] - prev[2]);
                out[m][3] = prev[3] + t * (curr[3] - prev[3]);
                m++;
            }
        } else if (dc >= 0.0) {
            t = dp / (dp - dc);
            out[m][0] = prev[0] + t * (curr[0] - prev[0]);
            out[m][1] = prev[1] + t * (curr[1] - prev[1]);
            out[m][2] = prev[2] + t * (curr[2] - prev[2]);
            out[m][3] = prev[3] + t * (curr[3] - prev[3]);
            m++;
            memcpy(out[m++], curr, 4 * sizeof(double));
        }
    }
    return m;
}

static int clip_poly_frustum(const double tri[3][4], double out[][4])
{
    double buf1[16][4], buf2[16][4];
    int n;
    n = clip_poly_plane(tri, 3, buf1, 0);
    if (!n) return 0;
    n = clip_poly_plane((const double (*)[4])buf1, n, buf2, 1);
    if (!n) return 0;
    n = clip_poly_plane((const double (*)[4])buf2, n, buf1, 2);
    if (!n) return 0;
    n = clip_poly_plane((const double (*)[4])buf1, n, buf2, 3);
    if (!n) return 0;
    n = clip_poly_plane((const double (*)[4])buf2, n, buf1, 4);
    if (!n) return 0;
    n = clip_poly_plane((const double (*)[4])buf1, n, buf2, 5);
    if (!n) return 0;
    memcpy(out, buf2, (size_t)n * 4 * sizeof(double));
    return n;
}

typedef struct {
    int has;       /* a batch triangle wins the camera at this pixel */
    int shadowed;  /* receiver occluded toward the light */
    int safe;      /* classification is robust against rounding */
    double eye[3]; /* receiver eye-space position */
} refpix_t;

static void ref_light_project(const ref_t *R, const double eye[3], double lp[3])
{
    double c[4];
    double e[4] = {eye[0], eye[1], eye[2], 1.0};
    dmat_vec(R->light, e, c);
    lp[0] = c[0];
    lp[1] = c[1];
    lp[2] = c[2];
}

static void ref_pixel(const ref_t *R, int px, int py, refpix_t *out)
{
    double ro[3], rd[3];
    double best_z = 2.0;
    int best_tri = -1;
    size_t t;
    int k;

    memset(out, 0, sizeof(*out));
    out->safe = 1;
    ref_ray(R, px, py, ro, rd);

    /* Screen-space edge proximity of the CLIPPED polygon (production
     * truncates screen vertices to integers; stay away from edges where
     * that could flip coverage) */
    {
        double pm[16];
        dmat_mul(R->proj, R->mv, pm);
        for (t = 0; t < R->ntris; t++) {
            double tri[3][4], poly[16][4];
            int nv, e;
            for (k = 0; k < 3; k++) {
                const mtgl_shadow_vertex *sv = &R->verts[t * 3 + k];
                double o[4] = {sv->position[0], sv->position[1],
                               sv->position[2], 1.0};
                dmat_vec(pm, o, tri[k]);
            }
            nv = clip_poly_frustum(tri, poly);
            for (e = 0; e < nv; e++) {
                int e2 = (e + 1) % nv;
                double ax, ay, bx, by, d;
                if (fabs(poly[e][3]) < 1e-12 || fabs(poly[e2][3]) < 1e-12)
                    continue;
                ax = (poly[e][0] / poly[e][3] + 1.0) * 0.5 * R->vp_w + R->vp_x;
                ay = (1.0 - poly[e][1] / poly[e][3]) * 0.5 * R->vp_h + R->vp_y;
                bx = (poly[e2][0] / poly[e2][3] + 1.0) * 0.5 * R->vp_w + R->vp_x;
                by = (1.0 - poly[e2][1] / poly[e2][3]) * 0.5 * R->vp_h + R->vp_y;
                d = seg_dist2d(px, py, ax, ay, bx, by);
                if (d < 1.5) out->safe = 0;
            }
        }
    }

    /* Camera competition: nearest valid hit wins */
    for (t = 0; t < R->ntris; t++) {
        double v[3][3];
        trhit_t h;
        double hp[3], c[4], zndc;
        ref_eye_verts(R, t, v);
        h = tri_ray(ro, rd, v[0], v[1], v[2]);
        if (!h.hit || h.t < 1e-9) continue;
        for (k = 0; k < 3; k++) hp[k] = ro[k] + rd[k] * h.t;
        {
            double e[4] = {hp[0], hp[1], hp[2], 1.0};
            dmat_vec(R->proj, e, c);
        }
        zndc = c[2] / c[3];
        if (zndc < -1.0 || zndc > 1.0) continue;
        if (zndc < best_z - 1e-6) {
            best_z = zndc;
            best_tri = (int)t;
            for (k = 0; k < 3; k++) out->eye[k] = hp[k];
        } else if (zndc - best_z < 1e-6) {
            out->safe = 0; /* depth tie: winner ambiguous */
        }
    }

    if (best_tri < 0) {
        out->has = 0;
        return;
    }
    out->has = 1;

    /* Shadow: finite segment toward the light through the clip volume */
    {
        double lp[3];
        double dz, t1, d_recv;
        ref_light_project(R, out->eye, lp);
        if (lp[0] < -1.0 || lp[0] > 1.0 ||
            lp[1] < -1.0 || lp[1] > 1.0 ||
            lp[2] < -1.0 || lp[2] > 1.0) {
            out->shadowed = 0; /* outside the light clip volume: visible */
            return;
        }
        dz = R->light[2] * R->ldir[0] + R->light[6] * R->ldir[1] +
             R->light[10] * R->ldir[2];
        if (dz >= 0.0) {
            out->safe = 0;
            return;
        }
        t1 = (-1.0 - lp[2]) / dz; /* segment end where light z reaches -1 */
        d_recv = (lp[2] + 1.0) * 0.5;

        for (t = 0; t < R->ntris; t++) {
            double v[3][3];
            trhit_t h;
            ref_eye_verts(R, t, v);
            h = tri_ray(out->eye, R->ldir, v[0], v[1], v[2]);
            if (h.t >= 0.0 && h.t < 1e-6) continue; /* own surface at origin */
            if (fabs(h.margin) < 0.02 && h.t > -0.5 && h.t < t1 + 0.5)
                out->safe = 0;
            if (!h.hit || h.t < 0.0 || h.t > t1) continue;
            {
                double hp[3], lh[3], d_occ;
                for (k = 0; k < 3; k++) hp[k] = out->eye[k] + R->ldir[k] * h.t;
                ref_light_project(R, hp, lh);
                d_occ = (lh[2] + 1.0) * 0.5;
                if (fabs(d_occ + R->bias - d_recv) < 2e-3)
                    out->safe = 0;
                if (d_occ + R->bias < d_recv)
                    out->shadowed = 1;
            }
        }
    }
}

/* Run the per-pixel reference over the viewport, comparing production
 * colors against the expected lit/shadowed/background classification.
 * Returns 1 when all safe pixels match; also outputs bounded counters. */
typedef struct {
    int safe_count;
    int unsafe_count;
    int ref_receivers;
    int ref_shadowed;
    int mismatches;
} refcheck_t;

static void ref_check_scene(GLState *ctx, const ref_t *R,
                            float lit, float shadowed, float background,
                            float tol, refcheck_t *out)
{
    int px, py;
    memset(out, 0, sizeof(*out));
    for (py = 0; py < R->vp_h; py++) {
        for (px = 0; px < R->vp_w; px++) {
            refpix_t rp;
            color_t c;
            float expect;
            ref_pixel(R, px, py, &rp);
            if (rp.has) {
                out->ref_receivers++;
                if (rp.shadowed) out->ref_shadowed++;
            }
            if (!rp.safe) {
                out->unsafe_count++;
                continue;
            }
            out->safe_count++;
            expect = !rp.has ? background : (rp.shadowed ? shadowed : lit);
            c = fb_pixel(ctx, px, py);
            if (!nearf(c.r, expect, tol) || !nearf(c.g, expect, tol) ||
                !nearf(c.b, expect, tol)) {
                out->mismatches++;
            }
        }
    }
}

static void fill_ref_std(ref_t *R, const geobuf_t *g, float bias)
{
    memset(R, 0, sizeof(*R));
    d_identity(R->mv);
    d_ortho(R->proj, -2, 2, -2, 2, 1, 10);
    {
        float lm[16];
        double lmd[16];
        int i;
        std_light_mat(lm);
        for (i = 0; i < 16; i++) lmd[i] = lm[i];
        memcpy(R->light, lmd, sizeof(lmd));
    }
    {
        double len = sqrt(0.6 * 0.6 + 0.8 * 0.8);
        R->ldir[0] = -0.6 / len;
        R->ldir[1] = 0.0;
        R->ldir[2] = 0.8 / len;
    }
    R->bias = bias;
    R->verts = g->v;
    R->ntris = g->n / 3;
    R->vp_x = 0;
    R->vp_y = 0;
    R->vp_w = 32;
    R->vp_h = 32;
}

static void setup_std_camera(void)
{
    GLfloat proj[16];
    double pd[16];
    int i;
    d_ortho(pd, -2, 2, -2, 2, 1, 10);
    for (i = 0; i < 16; i++) proj[i] = (GLfloat)pd[i];
    glMatrixMode(GL_PROJECTION);
    glLoadMatrixf(proj);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

/* ================================================================= */
/* capture group                                                     */
/* ================================================================= */

static const mtgl_shadow_vertex one_tri[3] = {
    {{-0.8f, -0.8f, -0.5f}, {0, 0, 1}, {0, 0}},
    {{ 0.8f, -0.8f, -0.5f}, {0, 0, 1}, {1, 0}},
    {{ 0.0f,  0.8f, -0.5f}, {0, 0, 1}, {0.5f, 1}}
};

static int valid_call(GLState *ctx, mtgl_shadow_stats *st)
{
    float lm[16];
    std_light_mat(lm);
    return mtgl_render_irregular_shadow(ctx, one_tri, 1, lm, GL_LIGHT0,
                                        0.001f, st);
}

static int cap_preconditions(void)
{
    int scenario;
    for (scenario = 0; scenario < 22; scenario++) {
        GLState *ctx = new_ctx(16, 16);
        mtgl_shadow_stats st;
        float lm[16];
        int expect_ok = 0;
        std_lighting(0.25f);
        std_light_mat(lm);
        switch (scenario) {
            case 0:  expect_ok = 1; break;               /* positive control */
            case 1:  glEnable(GL_BLEND); break;
            case 2:  glEnable(GL_ALPHA_TEST); break;
            case 3:  glEnable(GL_STENCIL_TEST); break;
            case 4:  glEnable(GL_CULL_FACE); break;
            case 5:  glEnable(GL_SCISSOR_TEST); break;
            case 6:  glDisable(GL_DEPTH_TEST); break;
            case 7:  glDepthFunc(GL_LEQUAL); break;
            case 8:  glDepthMask(GL_FALSE); break;
            case 9:  glShadeModel(GL_SMOOTH); break;
            case 10: glPolygonMode(GL_FRONT_AND_BACK, GL_LINE); break;
            case 11: glDisable(GL_LIGHTING); break;
            case 12: glDisable(GL_LIGHT0); break;
            case 13: set_light(GL_LIGHT0, GL_POSITION, 0, 0, 1, 1); break;
            case 14: { /* invalid light enum */
                int r = mtgl_render_irregular_shadow(ctx, one_tri, 1, lm,
                                                     GL_LIGHT7 + 1, 0.001f, &st);
                TASK_CHECK(r == 0);
                TASK_CHECK(fb_all_clear(ctx));
                free_ctx(ctx);
                continue;
            }
            case 15: { /* negative bias */
                int r = mtgl_render_irregular_shadow(ctx, one_tri, 1, lm,
                                                     GL_LIGHT0, -0.1f, &st);
                TASK_CHECK(r == 0);
                TASK_CHECK(fb_all_clear(ctx));
                free_ctx(ctx);
                continue;
            }
            case 16: { /* NaN bias */
                volatile float z = 0.0f;
                float nanv = z / z;
                int r = mtgl_render_irregular_shadow(ctx, one_tri, 1, lm,
                                                     GL_LIGHT0, nanv, &st);
                TASK_CHECK(r == 0);
                TASK_CHECK(fb_all_clear(ctx));
                free_ctx(ctx);
                continue;
            }
            case 17: { /* bad light matrix last row */
                lm[15] = 0.5f;
                break;
            }
            case 18: { /* NULL vertices with count > 0 */
                int r = mtgl_render_irregular_shadow(ctx, NULL, 1, lm,
                                                     GL_LIGHT0, 0.001f, &st);
                TASK_CHECK(r == 0);
                TASK_CHECK(fb_all_clear(ctx));
                free_ctx(ctx);
                continue;
            }
            case 19: { /* NULL stats */
                int r = mtgl_render_irregular_shadow(ctx, one_tri, 1, lm,
                                                     GL_LIGHT0, 0.001f, NULL);
                TASK_CHECK(r == 0);
                TASK_CHECK(fb_all_clear(ctx));
                free_ctx(ctx);
                continue;
            }
            case 20: { /* inside glBegin/glEnd */
                int r;
                glBegin(GL_TRIANGLES);
                r = mtgl_render_irregular_shadow(ctx, one_tri, 1, lm,
                                                 GL_LIGHT0, 0.001f, &st);
                glEnd();
                TASK_CHECK(r == 0);
                TASK_CHECK(fb_all_clear(ctx));
                free_ctx(ctx);
                continue;
            }
            case 21: { /* inside display list compile */
                int r;
                GLuint list = glGenLists(1);
                glNewList(list, GL_COMPILE);
                r = mtgl_render_irregular_shadow(ctx, one_tri, 1, lm,
                                                 GL_LIGHT0, 0.001f, &st);
                glEndList();
                glDeleteLists(list, 1);
                TASK_CHECK(r == 0);
                TASK_CHECK(fb_all_clear(ctx));
                free_ctx(ctx);
                continue;
            }
        }
        {
            int r = mtgl_render_irregular_shadow(ctx, one_tri, 1, lm,
                                                 GL_LIGHT0, 0.001f, &st);
            if (expect_ok) {
                TASK_CHECK(r == 1);
                TASK_CHECK(st.camera_samples > 0);
            } else {
                TASK_CHECK(r == 0);
                TASK_CHECK(fb_all_clear(ctx));
            }
            TASK_CHECK(glGetError() == GL_NO_ERROR);
            TASK_CHECK(gl_get_current_context() == ctx);
        }
        free_ctx(ctx);
    }
    return 0;
}

static int cap_empty(void)
{
    GLState *ctx = new_ctx(16, 16);
    mtgl_shadow_stats st;
    float lm[16];
    int r;
    std_lighting(0.25f);
    std_light_mat(lm);
    memset(&st, 0xAA, sizeof(st));
    r = mtgl_render_irregular_shadow(ctx, NULL, 0, lm, GL_LIGHT0, 0.001f, &st);
    TASK_CHECK(r == 1);
    TASK_CHECK(st.camera_samples == 0);
    TASK_CHECK(st.shadowed_samples == 0);
    TASK_CHECK(st.hierarchy_nodes == 0);
    TASK_CHECK(st.sample_triangle_tests == 0);
    TASK_CHECK(fb_all_clear(ctx));
    TASK_CHECK(glGetError() == GL_NO_ERROR);
    free_ctx(ctx);
    return 0;
}

static int cap_state_preserved(void)
{
    GLState *ctx = new_ctx(16, 16);
    mtgl_shadow_stats st;
    float lm[16];
    GLfloat before[16], after[16];
    GLint ibefore[4], iafter[4];
    int i, r;

    std_lighting(0.25f);
    std_light_mat(lm);

    /* Custom matrices and assorted state */
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-2, 2, -2, 2, 1, 10);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0.1f, -0.2f, 0.0f);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glScalef(2.0f, 2.0f, 1.0f);
    glMatrixMode(GL_MODELVIEW);
    glColor4f(0.3f, 0.4f, 0.5f, 0.6f);
    glNormal3f(0, 0, 1);
    glTexCoord2f(0.25f, 0.75f);
    set_light(GL_LIGHT1, GL_POSITION, 1, 2, 3, 1);
    glEnable(GL_LIGHT1);
    {
        GLuint tex;
        uint32_t pixels[4] = {0xFF0000FFu, 0xFF00FF00u, 0xFFFF0000u, 0xFFFFFFFFu};
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, pixels);
        glEnable(GL_TEXTURE_2D);
    }
    glEnable(GL_FOG);
    glFogf(GL_FOG_START, 1.0f);
    glFogf(GL_FOG_END, 5.0f);
    {
        GLfloat fc[4] = {0.1f, 0.2f, 0.3f, 1.0f};
        glFogfv(GL_FOG_COLOR, fc);
    }

    /* Snapshot */
    glGetFloatv(GL_MODELVIEW_MATRIX, before);
    r = valid_call(ctx, &st);
    TASK_CHECK(r == 1);
    glGetFloatv(GL_MODELVIEW_MATRIX, after);
    TASK_CHECK(memcmp(before, after, sizeof(before)) == 0);
    glGetFloatv(GL_PROJECTION_MATRIX, before);
    glGetFloatv(GL_PROJECTION_MATRIX, after);
    TASK_CHECK(memcmp(before, after, sizeof(before)) == 0);
    glGetFloatv(GL_TEXTURE_MATRIX, before);
    glGetFloatv(GL_TEXTURE_MATRIX, after);
    TASK_CHECK(memcmp(before, after, sizeof(before)) == 0);
    glGetFloatv(GL_CURRENT_COLOR, before);
    glGetFloatv(GL_CURRENT_COLOR, after);
    TASK_CHECK(memcmp(before, after, 4 * sizeof(GLfloat)) == 0);
    glGetFloatv(GL_CURRENT_NORMAL, before);
    glGetFloatv(GL_CURRENT_NORMAL, after);
    TASK_CHECK(memcmp(before, after, 3 * sizeof(GLfloat)) == 0);
    glGetFloatv(GL_CURRENT_TEXTURE_COORDS, before);
    glGetFloatv(GL_CURRENT_TEXTURE_COORDS, after);
    TASK_CHECK(memcmp(before, after, 2 * sizeof(GLfloat)) == 0);
    glGetMaterialfv(GL_FRONT, GL_DIFFUSE, before);
    glGetMaterialfv(GL_FRONT, GL_DIFFUSE, after);
    TASK_CHECK(memcmp(before, after, 4 * sizeof(GLfloat)) == 0);
    glGetMaterialfv(GL_FRONT, GL_EMISSION, before);
    glGetMaterialfv(GL_FRONT, GL_EMISSION, after);
    TASK_CHECK(memcmp(before, after, 4 * sizeof(GLfloat)) == 0);
    glGetLightfv(GL_LIGHT0, GL_POSITION, before);
    glGetLightfv(GL_LIGHT0, GL_POSITION, after);
    TASK_CHECK(memcmp(before, after, 4 * sizeof(GLfloat)) == 0);
    glGetLightfv(GL_LIGHT0, GL_DIFFUSE, before);
    glGetLightfv(GL_LIGHT0, GL_DIFFUSE, after);
    TASK_CHECK(memcmp(before, after, 4 * sizeof(GLfloat)) == 0);
    glGetLightfv(GL_LIGHT1, GL_POSITION, before);
    glGetLightfv(GL_LIGHT1, GL_POSITION, after);
    TASK_CHECK(memcmp(before, after, 4 * sizeof(GLfloat)) == 0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, ibefore);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, iafter);
    TASK_CHECK(ibefore[0] == iafter[0]);
    glGetIntegerv(GL_MATRIX_MODE, ibefore);
    glGetIntegerv(GL_MATRIX_MODE, iafter);
    TASK_CHECK(ibefore[0] == iafter[0]);
    glGetIntegerv(GL_SHADE_MODEL, ibefore);
    glGetIntegerv(GL_SHADE_MODEL, iafter);
    TASK_CHECK(ibefore[0] == iafter[0]);
    glGetFloatv(GL_FOG_COLOR, before);
    glGetFloatv(GL_FOG_COLOR, after);
    TASK_CHECK(memcmp(before, after, 4 * sizeof(GLfloat)) == 0);
    TASK_CHECK(glGetError() == GL_NO_ERROR);
    TASK_CHECK(gl_get_current_context() == ctx);
    for (i = 0; i < 4; i++) ibefore[i] = 0;
    free_ctx(ctx);
    return 0;
}

static int cap_camera_samples(void)
{
    GLState *ctx = new_ctx(32, 32);
    mtgl_shadow_stats st;
    geobuf_t g;
    float lm[16];
    int x, y, covered;
    color_t c;

    std_lighting(0.25f);
    setup_std_camera();
    std_light_mat(lm);

    g.n = 0;
    add_quad(&g, -1.5f, -1.5f, -4.0f,
              1.5f, -1.5f, -4.0f,
              1.5f,  1.5f, -4.0f,
             -1.5f,  1.5f, -4.0f);

    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st) == 1);

    /* Receiver covers ndc [-0.75, 0.75]: pixels 4..28 in both axes */
    TASK_CHECK(st.camera_samples == 625);
    covered = 0;
    for (y = 0; y < 32; y++)
        for (x = 0; x < 32; x++)
            if (ctx->framebuffer.depth[y * 32 + x] < 1.0f) covered++;
    TASK_CHECK(covered == 625);
    TASK_CHECK(st.shadowed_samples == 0);
    TASK_CHECK(st.hierarchy_nodes >= 1);
    TASK_CHECK(st.sample_triangle_tests > 0);

    /* Depth at center: ndc z = -2/9 * (-4) - 11/9 = -1/3, depth = 1/3 */
    TASK_CHECK(nearf(ctx->framebuffer.depth[16 * 32 + 16], 1.0f / 3.0f, 1e-4f));

    /* Lit color everywhere inside, clear color outside */
    c = fb_pixel(ctx, 16, 16);
    TASK_CHECK(nearf(c.r, 1.0f, 0.03f));
    c = fb_pixel(ctx, 4, 4);
    TASK_CHECK(nearf(c.r, 1.0f, 0.03f));
    c = fb_pixel(ctx, 28, 28);
    TASK_CHECK(nearf(c.r, 1.0f, 0.03f));
    c = fb_pixel(ctx, 3, 16);
    TASK_CHECK(nearf(c.r, 0.0f, 0.03f));
    c = fb_pixel(ctx, 29, 16);
    TASK_CHECK(nearf(c.r, 0.0f, 0.03f));
    TASK_CHECK(ctx->framebuffer.depth[3 * 32 + 16] == 1.0f);

    free_ctx(ctx);
    return 0;
}

/* Non-uniform-w: tilted receiver under a frustum, perspective-correct UV
 * verified through a gradient texture (GL_REPLACE). */
static int cap_perspective_uv(void)
{
    GLState *ctx = new_ctx(32, 32);
    mtgl_shadow_stats st;
    geobuf_t g;
    float lm[16];
    double pd[16];
    GLfloat proj[16];
    int i;
    uint32_t texpx[64];
    GLuint tex;
    color_t c;

    std_lighting(0.25f);
    d_frustum(pd, -1, 1, -1, 1, 1, 100);
    for (i = 0; i < 16; i++) proj[i] = (GLfloat)pd[i];
    glMatrixMode(GL_PROJECTION);
    glLoadMatrixf(proj);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    /* 8x8 gradient texture: texel(i,j) = (i/7, j/7, 0) */
    for (i = 0; i < 64; i++) {
        int tx = i & 7, ty = i >> 3;
        uint32_t r = (uint32_t)(tx * 255 / 7);
        uint32_t gg = (uint32_t)(ty * 255 / 7);
        texpx[i] = 0xFF000000u | (gg << 8) | r;
    }
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 8, 8, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, texpx);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);

    /* Tilted quad: vertices project to exact integer screen coords */
    g.n = 0;
    add_quad_uv(&g,
                -2, -2, -2, 0.0f, 0.0f,
                 4, -2, -4, 1.0f, 0.0f,
                 4,  2, -4, 1.0f, 1.0f,
                -2,  2, -2, 0.0f, 1.0f);

    light_mat(lm, 0.125, 0, 0, 0, 0.125, 0, 0, 0, -0.125, 0, 0, 0);
    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st) == 1);
    TASK_CHECK(st.camera_samples > 0);

    /* Pixel (16,16): ray hits quad plane x + 3z + 8 = 0 at (0,0,-8/3).
     * Perspective-correct u = 2/6 = 1/3 -> texel 2 (r = 2/7).
     * Affine interpolation would give u = 0.5 -> texel 4. */
    c = fb_pixel(ctx, 16, 16);
    TASK_CHECK(nearf(c.r, 2.0f / 7.0f, 0.04f));
    TASK_CHECK(!nearf(c.r, 4.0f / 7.0f, 0.04f));
    TASK_CHECK(nearf(c.g, 4.0f / 7.0f, 0.04f));

    /* Pixel (24,16): ray hits at (1.6,0,-3.2), u = 0.6 -> texel 4.
     * Affine would give u = 0.375 -> texel 3. */
    c = fb_pixel(ctx, 24, 16);
    TASK_CHECK(nearf(c.r, 4.0f / 7.0f, 0.04f));
    TASK_CHECK(!nearf(c.r, 3.0f / 7.0f, 0.04f));

    free_ctx(ctx);
    return 0;
}

/* Near-plane clipping: quad crosses the near plane; per-pixel reference
 * decides receiver coverage with the clip applied. */
static int cap_near_clip(void)
{
    GLState *ctx = new_ctx(32, 32);
    mtgl_shadow_stats st;
    geobuf_t g;
    float lm[16];
    ref_t R;
    refcheck_t rc;
    double pd[16];
    GLfloat proj[16];
    int i;

    std_lighting(0.25f);
    d_frustum(pd, -1, 1, -1, 1, 1, 100);
    for (i = 0; i < 16; i++) proj[i] = (GLfloat)pd[i];
    glMatrixMode(GL_PROJECTION);
    glLoadMatrixf(proj);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    /* Quad crossing the near plane z = -1: the left part (z > -1) is
     * clipped away, the rest renders */
    g.n = 0;
    add_quad(&g, -1.5f, -1.5f, -0.5f,
              1.5f, -1.5f, -3.0f,
              1.5f,  1.5f, -3.0f,
             -1.5f,  1.5f, -0.5f);

    light_mat(lm, 0.125, 0, 0, 0, 0.125, 0, 0, 0, -0.125, 0, 0, 0);
    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st) == 1);
    TASK_CHECK(st.camera_samples > 0);
    TASK_CHECK(st.camera_samples < 1024);

    memset(&R, 0, sizeof(R));
    d_identity(R.mv);
    memcpy(R.proj, pd, sizeof(pd));
    {
        double lmd[16];
        float lmf[16];
        light_mat(lmf, 0.125, 0, 0, 0, 0.125, 0, 0, 0, -0.125, 0, 0, 0);
        for (i = 0; i < 16; i++) lmd[i] = lmf[i];
        memcpy(R.light, lmd, sizeof(lmd));
    }
    R.ldir[0] = 0.0; R.ldir[1] = 0.0; R.ldir[2] = 1.0;
    R.bias = 0.001;
    R.verts = g.v;
    R.ntris = g.n / 3;
    R.vp_w = 32;
    R.vp_h = 32;

    /* lit = 0.25 + NdotL(=1) clamped to 1.0; shadowed = 0.25; bg = 0 */
    ref_check_scene(ctx, &R, 1.0f, 0.25f, 0.0f, 0.03f, &rc);
    TASK_CHECK(rc.mismatches == 0);
    TASK_CHECK(rc.safe_count > 200);
    TASK_CHECK((long long)(rc.ref_receivers - rc.unsafe_count) <= (long long)st.camera_samples &&
               (long long)st.camera_samples <= (long long)(rc.ref_receivers + rc.unsafe_count));

    free_ctx(ctx);
    return 0;
}

/* Old framebuffer depth participates in the camera competition but does
 * not become occluder geometry for this batch. */
static int cap_old_depth(void)
{
    GLState *ctx = new_ctx(32, 32);
    mtgl_shadow_stats st;
    geobuf_t g;
    float lm[16];
    color_t c;

    std_lighting(0.25f);
    setup_std_camera();
    std_light_mat(lm);
    set_light(GL_LIGHT0, GL_POSITION, -0.6f, 0.0f, 0.8f, 0.0f);

    /* Pre-draw an immediate-mode quad on the left half (z = -2) */
    set_material(GL_EMISSION, 0.8f, 0.1f, 0.1f, 1);
    set_material(GL_DIFFUSE, 0, 0, 0, 1);
    glBegin(GL_TRIANGLES);
    glNormal3f(0, 0, 1);
    glVertex3f(-2, -2, -2);
    glVertex3f(0, -2, -2);
    glVertex3f(0, 2, -2);
    glVertex3f(-2, -2, -2);
    glVertex3f(0, 2, -2);
    glVertex3f(-2, 2, -2);
    glEnd();

    /* Batch receiver covers the whole view at z = -4 */
    set_material(GL_EMISSION, 0.1f, 0.8f, 0.1f, 1);
    g.n = 0;
    add_quad(&g, -2, -2, -4, 2, -2, -4, 2, 2, -4, -2, 2, -4);
    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st) == 1);

    /* Left half (columns 0..16) keeps the immediate quad: batch lost */
    TASK_CHECK(st.camera_samples == 15 * 32);
    c = fb_pixel(ctx, 8, 16);
    TASK_CHECK(c.r > c.g);
    TASK_CHECK(nearf(c.r, 0.8f, 0.05f)); /* immediate emission 0.8 */
    c = fb_pixel(ctx, 24, 16);
    TASK_CHECK(c.g > c.r);

    /* The old quad must not cast shadows: pixel (20,16) at eye x = 0.5
     * has its shadow ray pass through the old quad's region at z = -2,
     * x = -1 (inside [-2,0]) but stays lit. */
    c = fb_pixel(ctx, 20, 16);
    TASK_CHECK(nearf(c.g, 0.8f, 0.05f)); /* lit: batch emission 0.8 */
    TASK_CHECK(st.shadowed_samples == 0);

    free_ctx(ctx);
    return 0;
}

/* ================================================================= */
/* visibility group                                                  */
/* ================================================================= */

static int vis_basic(void)
{
    GLState *ctx = new_ctx(32, 32);
    mtgl_shadow_stats st;
    geobuf_t g;
    float lm[16];
    ref_t R;
    refcheck_t rc;

    std_lighting(0.25f);
    setup_std_camera();
    std_light_mat(lm);

    g.n = 0;
    /* receiver: full view, z = -4 */
    add_quad(&g, -2, -2, -4, 2, -2, -4, 2, 2, -4, -2, 2, -4);
    /* occluder: x in [-1.5,-0.5], y in [-1,1], z = -2 */
    add_quad(&g, -1.5f, -1, -2, -0.5f, -1, -2, -0.5f, 1, -2, -1.5f, 1, -2);

    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st) == 1);

    fill_ref_std(&R, &g, 0.001);
    ref_check_scene(ctx, &R, 1.0f, 0.25f, 0.0f, 0.03f, &rc);
    TASK_CHECK(rc.mismatches == 0);
    TASK_CHECK(rc.safe_count > 400);
    TASK_CHECK(rc.ref_shadowed > 50);
    TASK_CHECK((long long)(rc.ref_receivers - rc.unsafe_count) <= (long long)st.camera_samples &&
               (long long)st.camera_samples <= (long long)(rc.ref_receivers + rc.unsafe_count));
    TASK_CHECK((long long)(rc.ref_shadowed - rc.unsafe_count) <= (long long)st.shadowed_samples &&
               (long long)st.shadowed_samples <= (long long)(rc.ref_shadowed + rc.unsafe_count));

    free_ctx(ctx);
    return 0;
}

/* Sub-texel thin occluder: 0.16 pixel wide sliver, invisible to any
 * fixed-resolution shadow map at this resolution. */
static int vis_subtexel(void)
{
    GLState *ctx = new_ctx(32, 32);
    mtgl_shadow_stats st;
    geobuf_t g;
    float lm[16];
    ref_t R;
    refcheck_t rc;
    color_t c;

    std_lighting(0.25f);
    setup_std_camera();
    std_light_mat(lm);

    g.n = 0;
    add_quad(&g, -2, -2, -4, 2, -2, -4, 2, 2, -4, -2, 2, -4);
    /* thin sliver: x in [0.115, 0.135] (0.16 px wide), z = -2 */
    add_quad(&g, 0.115f, -1, -2, 0.135f, -1, -2, 0.135f, 1, -2, 0.115f, 1, -2);

    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st) == 1);

    fill_ref_std(&R, &g, 0.001);
    ref_check_scene(ctx, &R, 1.0f, 0.25f, 0.0f, 0.03f, &rc);
    TASK_CHECK(rc.mismatches == 0);
    TASK_CHECK(rc.safe_count > 400);

    /* The sliver shadow lands at receiver x in [1.615, 1.635]: only
     * pixel column 29 (eye x = 1.625) is covered. */
    c = fb_pixel(ctx, 29, 16);
    TASK_CHECK(nearf(c.r, 0.25f, 0.03f));
    c = fb_pixel(ctx, 28, 16);
    TASK_CHECK(nearf(c.r, 1.0f, 0.03f));
    c = fb_pixel(ctx, 30, 16);
    TASK_CHECK(nearf(c.r, 1.0f, 0.03f));
    TASK_CHECK(st.shadowed_samples >= 10 && st.shadowed_samples <= 32);

    free_ctx(ctx);
    return 0;
}

/* Occluder entirely outside the camera frustum still casts shadows */
static int vis_offcamera_occluder(void)
{
    GLState *ctx = new_ctx(32, 32);
    mtgl_shadow_stats st;
    geobuf_t g;
    float lm[16];
    ref_t R;
    refcheck_t rc;
    color_t c;

    std_lighting(0.25f);
    setup_std_camera();
    std_light_mat(lm);

    g.n = 0;
    add_quad(&g, -2, -2, -4, 2, -2, -4, 2, 2, -4, -2, 2, -4);
    /* off-camera occluder: x in [-3.5,-2.5] (camera sees x in [-2,2]) */
    add_quad(&g, -3.5f, -1, -2, -2.5f, -1, -2, -2.5f, 1, -2, -3.5f, 1, -2);

    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st) == 1);

    fill_ref_std(&R, &g, 0.001);
    ref_check_scene(ctx, &R, 1.0f, 0.25f, 0.0f, 0.03f, &rc);
    TASK_CHECK(rc.mismatches == 0);
    TASK_CHECK(rc.safe_count > 400);
    TASK_CHECK(rc.ref_shadowed > 50);

    /* Shadow band at receiver x in [-2,-1]: columns 1..7 safely inside */
    c = fb_pixel(ctx, 4, 16);
    TASK_CHECK(nearf(c.r, 0.25f, 0.03f));
    c = fb_pixel(ctx, 12, 16);
    TASK_CHECK(nearf(c.r, 1.0f, 0.03f));

    free_ctx(ctx);
    return 0;
}

/* Equal depth never occludes (exact dyadic setup, bias = 0) */
static int vis_equal_depth(void)
{
    GLState *ctx = new_ctx(32, 32);
    mtgl_shadow_stats st;
    geobuf_t g;
    float lm[16];
    color_t c;

    std_lighting(0.25f);
    setup_std_camera();
    set_light(GL_LIGHT0, GL_POSITION, 0, 0, 1, 0);
    light_mat(lm, 0.5, 0, 0, 0, 0.5, 0, 0, 0, -0.25, 0, 0, 0);

    g.n = 0;
    /* receiver quad at z = -2, drawn first */
    add_quad(&g, -2, -2, -2, 2, -2, -2, 2, 2, -2, -2, 2, -2);
    /* coplanar duplicate occluder at exactly the same depth */
    add_quad(&g, -2, -2, -2, 2, -2, -2, 2, 2, -2, -2, 2, -2);

    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.0f, &st) == 1);
    TASK_CHECK(st.camera_samples == 1024);
    TASK_CHECK(st.shadowed_samples == 0);
    c = fb_pixel(ctx, 16, 16);
    TASK_CHECK(nearf(c.r, 1.0f, 0.03f));
    c = fb_pixel(ctx, 3, 29);
    TASK_CHECK(nearf(c.r, 1.0f, 0.03f));

    free_ctx(ctx);
    return 0;
}

/* Two occluder triangles sharing an edge: the union must shadow with no
 * seam gaps along the shared edge */
static int vis_shared_edge(void)
{
    GLState *ctx = new_ctx(32, 32);
    mtgl_shadow_stats st;
    geobuf_t g;
    float lm[16];
    ref_t R;
    refcheck_t rc;
    color_t c;

    std_lighting(0.25f);
    setup_std_camera();
    std_light_mat(lm);

    g.n = 0;
    add_quad(&g, -2, -2, -4, 2, -2, -4, 2, 2, -4, -2, 2, -4);
    /* occluder quad split along the diagonal (-1.5,-1)-(-0.5,1) */
    add_vert(&g, -1.5f, -1, -2, 0, 0, 1, 0, 0);
    add_vert(&g, -0.5f, -1, -2, 0, 0, 1, 0, 0);
    add_vert(&g, -0.5f,  1, -2, 0, 0, 1, 0, 0);
    add_vert(&g, -1.5f, -1, -2, 0, 0, 1, 0, 0);
    add_vert(&g, -0.5f,  1, -2, 0, 0, 1, 0, 0);
    add_vert(&g, -1.5f,  1, -2, 0, 0, 1, 0, 0);

    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st) == 1);

    fill_ref_std(&R, &g, 0.001);
    ref_check_scene(ctx, &R, 1.0f, 0.25f, 0.0f, 0.03f, &rc);
    TASK_CHECK(rc.mismatches == 0);
    TASK_CHECK(rc.safe_count > 400);
    TASK_CHECK(rc.ref_shadowed > 50);

    /* Deep inside the band (columns 17..23) every row off the diagonal
     * seam must be shadowed; spot-check a vertical run */
    {
        int y, allshadow = 1;
        for (y = 10; y <= 22; y++) {
            c = fb_pixel(ctx, 20, y);
            if (!nearf(c.r, 0.25f, 0.03f)) allshadow = 0;
        }
        TASK_CHECK(allshadow);
    }

    free_ctx(ctx);
    return 0;
}

/* Self-occlusion: a step of two quads in one batch; the nearer one
 * shadows the farther one where the light rays align */
static int vis_self_occlusion(void)
{
    GLState *ctx = new_ctx(32, 32);
    mtgl_shadow_stats st;
    geobuf_t g;
    float lm[16];
    ref_t R;
    refcheck_t rc;
    color_t c;

    std_lighting(0.25f);
    setup_std_camera();
    std_light_mat(lm);

    g.n = 0;
    /* step quad A: x in [-2,0], z = -2 (nearer the light) */
    add_quad(&g, -2, -2, -2, 0, -2, -2, 0, 2, -2, -2, 2, -2);
    /* step quad B: x in [0,2], z = -4 */
    add_quad(&g, 0, -2, -4, 2, -2, -4, 2, 2, -4, 0, 2, -4);

    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st) == 1);

    fill_ref_std(&R, &g, 0.001);
    ref_check_scene(ctx, &R, 1.0f, 0.25f, 0.0f, 0.03f, &rc);
    TASK_CHECK(rc.mismatches == 0);
    TASK_CHECK(rc.safe_count > 400);
    TASK_CHECK(rc.ref_shadowed > 50);

    /* B is shadowed for x in [0, 1.5] (columns 17..27 safe), lit beyond */
    c = fb_pixel(ctx, 20, 16);
    TASK_CHECK(nearf(c.r, 0.25f, 0.03f));
    c = fb_pixel(ctx, 30, 16);
    TASK_CHECK(nearf(c.r, 1.0f, 0.03f));
    /* A is fully lit */
    c = fb_pixel(ctx, 8, 16);
    TASK_CHECK(nearf(c.r, 1.0f, 0.03f));

    free_ctx(ctx);
    return 0;
}

/* Perspective receiver (non-uniform w): shadow placement must follow
 * the perspective-correct eye positions */
static int vis_perspective(void)
{
    GLState *ctx = new_ctx(32, 32);
    mtgl_shadow_stats st;
    geobuf_t g;
    float lm[16];
    ref_t R;
    refcheck_t rc;
    double pd[16];
    GLfloat proj[16];
    int i;

    std_lighting(0.25f);
    d_frustum(pd, -1, 1, -1, 1, 1, 100);
    for (i = 0; i < 16; i++) proj[i] = (GLfloat)pd[i];
    glMatrixMode(GL_PROJECTION);
    glLoadMatrixf(proj);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    g.n = 0;
    /* tilted receiver quad (plane x + 3z + 8 = 0) */
    add_quad(&g, -2, -2, -2, 4, -2, -4, 4, 2, -4, -2, 2, -2);
    /* occluder */
    add_quad(&g, -1.2f, -0.5f, -1.5f, -0.8f, -0.5f, -1.5f,
             -0.8f, 0.5f, -1.5f, -1.2f, 0.5f, -1.5f);

    light_mat(lm,
              0.12, 0.0, 0.09,
              0.0, 0.2, 0.0,
              0.09, 0.0, -0.12,
              0.0, 0.0, 0.0);
    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st) == 1);

    memset(&R, 0, sizeof(R));
    d_identity(R.mv);
    memcpy(R.proj, pd, sizeof(pd));
    {
        double lmd[16];
        float lmf[16];
        light_mat(lmf, 0.12, 0.0, 0.09, 0.0, 0.2, 0.0, 0.09, 0.0, -0.12,
                  0.0, 0.0, 0.0);
        for (i = 0; i < 16; i++) lmd[i] = lmf[i];
        memcpy(R.light, lmd, sizeof(lmd));
    }
    {
        double len = sqrt(0.6 * 0.6 + 0.8 * 0.8);
        R.ldir[0] = -0.6 / len;
        R.ldir[1] = 0.0;
        R.ldir[2] = 0.8 / len;
    }
    R.bias = 0.001;
    R.verts = g.v;
    R.ntris = g.n / 3;
    R.vp_w = 32;
    R.vp_h = 32;

    ref_check_scene(ctx, &R, 1.0f, 0.25f, 0.0f, 0.03f, &rc);
    TASK_CHECK(rc.mismatches == 0);
    TASK_CHECK(rc.safe_count > 300);
    TASK_CHECK(rc.ref_shadowed > 10);

    free_ctx(ctx);
    return 0;
}

/* ================================================================= */
/* lighting group                                                    */
/* ================================================================= */

/* Strong saturating selected light plus an extra light: shadowed pixels
 * must equal the unclamped sum of the remaining terms (emission, global
 * ambient, selected light's ambient, other light's diffuse), not a
 * clamp-then-subtract result. */
static int lit_unclamped_terms(void)
{
    GLState *ctx = new_ctx(32, 32);
    mtgl_shadow_stats st;
    geobuf_t g;
    float lm[16];
    color_t c;
    double ndotl0, ndoth, spec, expect_shadow, expect_lit;

    GLfloat zero[4] = {0, 0, 0, 1};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, zero);
    {
        GLfloat ga[4] = {0.1f, 0.1f, 0.1f, 1.0f};
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ga);
    }
    set_light(GL_LIGHT0, GL_AMBIENT, 0.1f, 0.1f, 0.1f, 0);
    set_light(GL_LIGHT0, GL_DIFFUSE, 2, 2, 2, 0);
    set_light(GL_LIGHT0, GL_SPECULAR, 1, 1, 1, 0);
    set_light(GL_LIGHT0, GL_POSITION, -0.6f, 0.0f, 0.8f, 0.0f);
    glEnable(GL_LIGHT0);
    set_light(GL_LIGHT1, GL_AMBIENT, 0, 0, 0, 0);
    set_light(GL_LIGHT1, GL_DIFFUSE, 0.3f, 0.3f, 0.3f, 0);
    set_light(GL_LIGHT1, GL_SPECULAR, 0, 0, 0, 0);
    set_light(GL_LIGHT1, GL_POSITION, 0.6f, 0.0f, 0.8f, 0.0f);
    glEnable(GL_LIGHT1);
    set_material(GL_AMBIENT, 0.2f, 0.2f, 0.2f, 1);
    set_material(GL_DIFFUSE, 1, 1, 1, 0.6f);
    set_material(GL_SPECULAR, 1, 1, 1, 1);
    set_material(GL_EMISSION, 0.1f, 0.1f, 0.1f, 1);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 4.0f);

    glShadeModel(GL_PHONG);
    glEnable(GL_NORMALIZE);
    setup_std_camera();
    std_light_mat(lm);

    g.n = 0;
    add_quad(&g, -1.5f, -1.5f, -4, 1.5f, -1.5f, -4, 1.5f, 1.5f, -4,
             -1.5f, 1.5f, -4);
    add_quad(&g, -1.5f, -1, -2, -0.5f, -1, -2, -0.5f, 1, -2, -1.5f, 1, -2);

    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st) == 1);
    TASK_CHECK(st.shadowed_samples > 0);

    /* Expected terms (double): NdotL0 = 0.8, NdotL1 = 0.8,
     * H0 = normalize((-0.6,0,1.8)), NdotH = 1.8/sqrt(3.6), spec = NdotH^4 */
    ndotl0 = 0.8;
    ndoth = 1.8 / sqrt(3.6);
    spec = ndoth * ndoth * ndoth * ndoth;
    expect_lit = 0.1 + 0.2 * 0.1 + 0.2 * 0.1 + 2.0 * ndotl0 + spec + 0.3 * 0.8;
    expect_shadow = 0.1 + 0.2 * 0.1 + 0.2 * 0.1 + 0.3 * 0.8;
    /* expect_lit = 2.79 -> clamps to 1.0; expect_shadow = 0.38 */
    TASK_CHECK(expect_lit > 1.0);

    /* shadowed pixel inside the band (column 20, row 16) */
    c = fb_pixel(ctx, 20, 16);
    TASK_CHECK(nearf(c.r, (float)expect_shadow, 0.02f));
    TASK_CHECK(nearf(c.g, (float)expect_shadow, 0.02f));
    TASK_CHECK(nearf(c.b, (float)expect_shadow, 0.02f));
    TASK_CHECK(nearf(c.a, 0.6f, 0.02f)); /* alpha follows the material */

    /* lit pixel off the band */
    c = fb_pixel(ctx, 8, 16);
    TASK_CHECK(nearf(c.r, 1.0f, 0.02f));
    TASK_CHECK(nearf(c.a, 0.6f, 0.02f));

    free_ctx(ctx);
    return 0;
}

/* Texture environment and fog run after the shadowed lighting */
static int lit_texture_fog(void)
{
    GLState *ctx = new_ctx(32, 32);
    mtgl_shadow_stats st;
    geobuf_t g;
    float lm[16];
    color_t c;
    int i, j;
    uint32_t texpx[16];
    GLuint tex;
    double texr, texg, texb, modr, modg, modb;

    std_lighting(0.25f);
    setup_std_camera();
    std_light_mat(lm);

    /* 4x4 texture, distinct texels */
    for (j = 0; j < 4; j++)
        for (i = 0; i < 4; i++) {
            uint32_t r = (uint32_t)(40 + i * 50);
            uint32_t gg = (uint32_t)(30 + j * 60);
            uint32_t b = 128;
            texpx[j * 4 + i] = 0xFF000000u | (b << 16) | (gg << 8) | r;
        }
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 4, 4, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, texpx);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

    /* Linear fog: fog_coord = 4 at z = -4 -> f = 0.5 */
    glEnable(GL_FOG);
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogf(GL_FOG_START, 2.0f);
    glFogf(GL_FOG_END, 6.0f);
    {
        GLfloat fc[4] = {0.1f, 0.2f, 0.3f, 1.0f};
        glFogfv(GL_FOG_COLOR, fc);
    }

    g.n = 0;
    add_quad(&g, -2, -2, -4, 2, -2, -4, 2, 2, -4, -2, 2, -4);
    add_quad(&g, -1.5f, -1, -2, -0.5f, -1, -2, -0.5f, 1, -2, -1.5f, 1, -2);

    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st) == 1);
    TASK_CHECK(st.shadowed_samples > 0);

    /* Pixel (28,16): lit receiver at z = -4 (fog f = 0.5).
     * u = 0.875 -> texel i = 3; v = 0.5 -> j = 2. tex = (190,150,128)/255.
     * lit_shaded = 1.0, fog 0.5 mix. */
    texr = 190.0 / 255.0; texg = 150.0 / 255.0; texb = 128.0 / 255.0;
    modr = 1.0 * texr; modg = 1.0 * texg; modb = 1.0 * texb;
    c = fb_pixel(ctx, 28, 16);
    TASK_CHECK(nearf(c.r, (float)(0.1 * 0.5 + modr * 0.5), 0.02f));
    TASK_CHECK(nearf(c.g, (float)(0.2 * 0.5 + modg * 0.5), 0.02f));
    TASK_CHECK(nearf(c.b, (float)(0.3 * 0.5 + modb * 0.5), 0.02f));

    /* Pixel (8,16): occluder top at z = -2 (fog f = 1.0, no fog mix).
     * texel (1,2) = (90,150,128)/255, lit_shaded = 1.0. */
    c = fb_pixel(ctx, 8, 16);
    TASK_CHECK(nearf(c.r, (float)(1.0 * 90.0 / 255.0), 0.02f));
    TASK_CHECK(nearf(c.g, (float)(1.0 * 150.0 / 255.0), 0.02f));
    TASK_CHECK(nearf(c.b, (float)(1.0 * 128.0 / 255.0), 0.02f));

    /* Pixel (20,16): shadowed. u = 20/32 = 0.625 -> texel i = 2; j = 2.
     * tex = (140, 150, 128)/255. shaded = 0.25. */
    texr = 140.0 / 255.0; texg = 150.0 / 255.0; texb = 128.0 / 255.0;
    modr = 0.25 * texr; modg = 0.25 * texg; modb = 0.25 * texb;
    c = fb_pixel(ctx, 20, 16);
    TASK_CHECK(nearf(c.r, (float)(0.1 * 0.5 + modr * 0.5), 0.02f));
    TASK_CHECK(nearf(c.g, (float)(0.2 * 0.5 + modg * 0.5), 0.02f));
    TASK_CHECK(nearf(c.b, (float)(0.3 * 0.5 + modb * 0.5), 0.02f));

    free_ctx(ctx);
    return 0;
}

/* Continuous redraw: the second identical call finds no new winners and
 * leaves the framebuffer untouched */
static int lit_redraw(void)
{
    GLState *ctx = new_ctx(32, 32);
    mtgl_shadow_stats st1, st2;
    geobuf_t g;
    float lm[16];
    uint32_t *snap_color;
    float *snap_depth;
    int n = 32 * 32, i, same = 1;

    std_lighting(0.25f);
    setup_std_camera();
    std_light_mat(lm);

    g.n = 0;
    add_quad(&g, -2, -2, -4, 2, -2, -4, 2, 2, -4, -2, 2, -4);
    add_quad(&g, -1.5f, -1, -2, -0.5f, -1, -2, -0.5f, 1, -2, -1.5f, 1, -2);

    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st1) == 1);
    TASK_CHECK(st1.camera_samples > 0);
    TASK_CHECK(st1.shadowed_samples > 0);

    snap_color = malloc((size_t)n * sizeof(uint32_t));
    snap_depth = malloc((size_t)n * sizeof(float));
    memcpy(snap_color, ctx->framebuffer.color, (size_t)n * sizeof(uint32_t));
    memcpy(snap_depth, ctx->framebuffer.depth, (size_t)n * sizeof(float));

    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st2) == 1);
    TASK_CHECK(st2.camera_samples == 0);
    TASK_CHECK(st2.shadowed_samples == 0);
    TASK_CHECK(st2.hierarchy_nodes == 0);
    TASK_CHECK(st2.sample_triangle_tests == 0);
    for (i = 0; i < n; i++) {
        if (ctx->framebuffer.color[i] != snap_color[i]) same = 0;
        if (ctx->framebuffer.depth[i] != snap_depth[i]) same = 0;
    }
    TASK_CHECK(same);

    free(snap_color);
    free(snap_depth);
    free_ctx(ctx);
    return 0;
}

/* ================================================================= */
/* hierarchy group                                                   */
/* ================================================================= */

/* Big scene with spatially separated clusters: shadows must be correct
 * and the hierarchy must reject most of the all-pairs work */
static int hier_big_scene(void)
{
    GLState *ctx = new_ctx(64, 64);
    mtgl_shadow_stats st;
    geobuf_t g;
    float lm[16];
    ref_t R;
    refcheck_t rc;
    int cx, cy, i;
    double pd[16];
    GLfloat proj[16];
    unsigned long long all_pairs;

    std_lighting(0.25f);
    d_ortho(pd, -8, 8, -8, 8, 1, 10);
    for (i = 0; i < 16; i++) proj[i] = (GLfloat)pd[i];
    glMatrixMode(GL_PROJECTION);
    glLoadMatrixf(proj);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    light_mat(lm,
              0.048, 0.0, 0.036,
              0.0, 0.06, 0.0,
              0.03, 0.0, -0.04,
              0.0, 0.0, 0.0);

    g.n = 0;
    for (cy = 0; cy < 4; cy++) {
        for (cx = 0; cx < 4; cx++) {
            float x = -6.0f + 4.0f * cx;
            float y = -6.0f + 4.0f * cy;
            /* receiver quad (half 0.75) at z = -4 */
            add_quad(&g, x - 0.75f, y - 0.75f, -4,
                     x + 0.75f, y - 0.75f, -4,
                     x + 0.75f, y + 0.75f, -4,
                     x - 0.75f, y + 0.75f, -4);
            /* occluder quad (half 0.5) offset -1.5 in x, z = -2 */
            add_quad(&g, x - 2.0f, y - 0.5f, -2,
                     x - 1.0f, y - 0.5f, -2,
                     x - 1.0f, y + 0.5f, -2,
                     x - 2.0f, y + 0.5f, -2);
        }
    }

    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st) == 1);
    TASK_CHECK(st.camera_samples > 500);
    TASK_CHECK(st.shadowed_samples > 100);
    TASK_CHECK(st.hierarchy_nodes > 4);

    /* Reference check (64x64 viewport) */
    memset(&R, 0, sizeof(R));
    d_identity(R.mv);
    memcpy(R.proj, pd, sizeof(pd));
    {
        double lmd[16];
        float lmf[16];
        light_mat(lmf, 0.048, 0.0, 0.036, 0.0, 0.06, 0.0, 0.03, 0.0, -0.04,
                  0.0, 0.0, 0.0);
        for (i = 0; i < 16; i++) lmd[i] = lmf[i];
        memcpy(R.light, lmd, sizeof(lmd));
    }
    {
        double len = sqrt(0.6 * 0.6 + 0.8 * 0.8);
        R.ldir[0] = -0.6 / len;
        R.ldir[1] = 0.0;
        R.ldir[2] = 0.8 / len;
    }
    R.bias = 0.001;
    R.verts = g.v;
    R.ntris = g.n / 3;
    R.vp_w = 64;
    R.vp_h = 64;

    ref_check_scene(ctx, &R, 1.0f, 0.25f, 0.0f, 0.03f, &rc);
    TASK_CHECK(rc.mismatches == 0);
    TASK_CHECK(rc.safe_count > 2000);
    TASK_CHECK((long long)(rc.ref_shadowed - rc.unsafe_count) <= (long long)st.shadowed_samples &&
               (long long)st.shadowed_samples <= (long long)(rc.ref_shadowed + rc.unsafe_count));

    /* Hierarchy effectiveness: actual leaf point-triangle tests must be
     * less than 1/8 of the full all-pairs enumeration */
    all_pairs = st.camera_samples * (unsigned long long)(g.n / 3);
    TASK_CHECK(st.sample_triangle_tests > 0);
    TASK_CHECK(st.sample_triangle_tests < all_pairs / 8);

    free_ctx(ctx);
    return 0;
}

/* Nine receivers aligned on one light ray: nearly coincident light
 * coordinates force a deep hierarchy; occlusion must still be exact */
static int hier_deep_coincident(void)
{
    GLState *ctx = new_ctx(32, 32);
    mtgl_shadow_stats st;
    geobuf_t g;
    float lm[16];
    int k;
    color_t c;

    std_lighting(0.25f);
    {
        double pd[16];
        GLfloat proj[16];
        int i;
        d_ortho(pd, -4, 4, -4, 4, 1, 10);
        for (i = 0; i < 16; i++) proj[i] = (GLfloat)pd[i];
        glMatrixMode(GL_PROJECTION);
        glLoadMatrixf(proj);
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
    }
    set_light(GL_LIGHT0, GL_POSITION, -0.8f, 0.0f, 0.6f, 0.0f);
    /* light matrix: lx = 0.12x + 0.16z, ly = 0.2y, lz = 0.16x - 0.12z */
    light_mat(lm,
              0.12, 0.0, 0.16,
              0.0, 0.2, 0.0,
              0.16, 0.0, -0.12,
              0.0, 0.0, 0.0);

    g.n = 0;
    /* 9 small quads along the light ray: centers (1.75-0.5k, 0, -4+0.375k),
     * k = 0..8; all project to light (lx, ly) = (-0.43, 0) */
    for (k = 0; k < 9; k++) {
        float x = 1.75f - 0.5f * k;
        float z = -4.0f + 0.375f * k;
        add_quad(&g, x - 0.2f, -0.2f, z, x + 0.2f, -0.2f, z,
                 x + 0.2f, 0.2f, z, x - 0.2f, 0.2f, z);
    }

    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st) == 1);
    TASK_CHECK(st.camera_samples >= 9);
    TASK_CHECK(st.hierarchy_nodes >= 2);
    TASK_CHECK(st.shadowed_samples >= 8);
    TASK_CHECK(st.shadowed_samples < st.camera_samples);

    /* Quad k's center pixel is (23-2k, 16): k < 8 shadowed (0.25),
     * k == 8 lit (0.25 + NdotL = 0.25 + 0.6 = 0.85) */
    for (k = 0; k < 9; k++) {
        c = fb_pixel(ctx, 23 - 2 * k, 16);
        if (k < 8) {
            TASK_CHECK(nearf(c.r, 0.25f, 0.03f));
        } else {
            TASK_CHECK(nearf(c.r, 0.85f, 0.03f));
        }
    }

    free_ctx(ctx);
    return 0;
}

/* Statistics are consistent and deterministic across identical runs */
static int hier_stats_consistency(void)
{
    mtgl_shadow_stats st1, st2;
    geobuf_t g;
    float lm[16];
    GLState *ctx;

    std_light_mat(lm);
    g.n = 0;
    add_quad(&g, -2, -2, -4, 2, -2, -4, 2, 2, -4, -2, 2, -4);
    add_quad(&g, -1.5f, -1, -2, -0.5f, -1, -2, -0.5f, 1, -2, -1.5f, 1, -2);

    ctx = new_ctx(32, 32);
    std_lighting(0.25f);
    setup_std_camera();
    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st1) == 1);
    free_ctx(ctx);

    ctx = new_ctx(32, 32);
    std_lighting(0.25f);
    setup_std_camera();
    TASK_CHECK(mtgl_render_irregular_shadow(ctx, g.v, g.n / 3, lm, GL_LIGHT0,
                                            0.001f, &st2) == 1);
    free_ctx(ctx);

    TASK_CHECK(st1.camera_samples == st2.camera_samples);
    TASK_CHECK(st1.shadowed_samples == st2.shadowed_samples);
    TASK_CHECK(st1.hierarchy_nodes == st2.hierarchy_nodes);
    TASK_CHECK(st1.sample_triangle_tests == st2.sample_triangle_tests);

    TASK_CHECK(st1.shadowed_samples <= st1.camera_samples);
    TASK_CHECK(st1.hierarchy_nodes >= 1);
    TASK_CHECK(st1.sample_triangle_tests > 0);
    TASK_CHECK(st1.sample_triangle_tests <=
               st1.camera_samples * (unsigned long long)(g.n / 3) * 2);

    return 0;
}

/* ================================================================= */
/* Registration                                                      */
/* ================================================================= */

const struct task_case task_cases[] = {
    {"capture", "preconditions", cap_preconditions},
    {"capture", "empty_input", cap_empty},
    {"capture", "state_preserved", cap_state_preserved},
    {"capture", "camera_samples", cap_camera_samples},
    {"capture", "perspective_uv", cap_perspective_uv},
    {"capture", "near_clip", cap_near_clip},
    {"capture", "old_depth", cap_old_depth},
    {"visibility", "basic", vis_basic},
    {"visibility", "subtexel", vis_subtexel},
    {"visibility", "offcamera_occluder", vis_offcamera_occluder},
    {"visibility", "equal_depth", vis_equal_depth},
    {"visibility", "shared_edge", vis_shared_edge},
    {"visibility", "self_occlusion", vis_self_occlusion},
    {"visibility", "perspective", vis_perspective},
    {"lighting", "unclamped_terms", lit_unclamped_terms},
    {"lighting", "texture_fog", lit_texture_fog},
    {"lighting", "redraw", lit_redraw},
    {"hierarchy", "big_scene", hier_big_scene},
    {"hierarchy", "deep_coincident", hier_deep_coincident},
    {"hierarchy", "stats_consistency", hier_stats_consistency},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
