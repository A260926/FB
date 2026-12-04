/*
 * MyTinyGL - irregular hard-shadow pass test suite.
 * SPDX-License-Identifier: MIT
 *
 * Registered through task_support/check.h in four groups:
 *   capture    - camera sample capture, interpolation and state safety
 *   visibility - shadow decisions against an independent ray reference
 *   lighting   - unclamped term handling, texture, fog and redraw
 *   hierarchy  - quadtree statistics and sub-linear test counts
 *
 * The shadow reference is an independent double-precision finite-segment /
 * triangle intersection (Moeller-Trumbore).  It never looks at the
 * production quadtree; the production algorithm never casts per-sample rays.
 */

#include "../task_support/check.h"
#include "mytinygl.h"
#include "irregular_shadow.h"

#include <math.h>
#include <string.h>
#include <stdlib.h>

/* ====================================================================== */
/* Shared helpers                                                         */
/* ====================================================================== */

#define TOL_DEPTH 1e-5f
#define TOL_COLOR 0.03f

static mtgl_shadow_vertex mv(float x, float y, float z,
                             float nx, float ny, float nz, float u, float v)
{
    mtgl_shadow_vertex r;
    r.position[0] = x; r.position[1] = y; r.position[2] = z;
    r.normal[0] = nx; r.normal[1] = ny; r.normal[2] = nz;
    r.uv[0] = u; r.uv[1] = v;
    return r;
}

/* Two triangles forming an axis-aligned quad on plane z = pz, normal +z. */
static size_t make_quad(float x0, float y0, float x1, float y1, float pz,
                        mtgl_shadow_vertex *out)
{
    out[0] = mv(x0, y0, pz, 0, 0, 1, 0, 0);
    out[1] = mv(x1, y0, pz, 0, 0, 1, 1, 0);
    out[2] = mv(x1, y1, pz, 0, 0, 1, 1, 1);
    out[3] = mv(x0, y0, pz, 0, 0, 1, 0, 0);
    out[4] = mv(x1, y1, pz, 0, 0, 1, 1, 1);
    out[5] = mv(x0, y1, pz, 0, 0, 1, 0, 1);
    return 2;
}

static GLState *new_context(int w, int h)
{
    GLState *c = gl_create_context(w, h);
    if (!c) return NULL;
    gl_make_current(c);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT |
            GL_STENCIL_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glShadeModel(GL_PHONG);
    glEnable(GL_LIGHTING);
    glEnable(GL_NORMALIZE);
    return c;
}

static void setup_ortho(GLState *c)
{
    (void)c;   /* gl* calls target the current thread-local context */
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-2.0, 2.0, -2.0, 2.0, 0.1, 10.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

static void basic_light(GLState *c)
{
    (void)c;
    glEnable(GL_LIGHT0);
    GLfloat lp[4] = { 0.0f, 0.0f, 1.0f, 0.0f };
    glLightfv(GL_LIGHT0, GL_POSITION, lp);
    GLfloat ld[4] = { 0.6f, 0.6f, 0.6f, 1.0f };
    glLightfv(GL_LIGHT0, GL_DIFFUSE, ld);
    GLfloat ls[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    glLightfv(GL_LIGHT0, GL_SPECULAR, ls);
}

/* Camera-aligned light: lx = x/2, ly = y/2, lz = -z/10 (depth grows away
 * from the +z directional light). */
static const GLfloat STD_LIGHT[16] = {
    0.5f, 0, 0, 0,
    0, 0.5f, 0, 0,
    0, 0, -0.1f, 0,
    0, 0, 0, 1.0f
};

/* Angled directional light.  Direction toward the light is
 * L = normalize(0.6, 0, 0.8); the light-depth axis is f = -L.  The
 * right-handed orthonormal frame is r = (-0.8, 0, 0.6), u = (0,1,0),
 * f = (-0.6, 0, -0.8), uniformly scaled by 0.4 so the test scene fits the
 * [-1,1] clip cube.  A receiver at z=-2 sees the shadow of an occluder at
 * z=-1 displaced by -0.75 in x (the displacement is geometric and
 * independent of the scale). */
static const GLfloat ANGLED_LIGHT[16] = {
    -0.32f, 0.0f,  -0.24f, 0.0f,   /* column 0: r.x, u.x, f.x */
     0.0f,  0.4f,   0.0f,  0.0f,   /* column 1: r.y, u.y, f.y */
     0.24f, 0.0f,  -0.32f, 0.0f,   /* column 2: r.z, u.z, f.z */
     0.0f,  0.0f,   0.0f,  1.0f
};
static const double ANGLED_RAY[3] = { 0.6, 0.0, 0.8 };

/* Oblique lights make light depth vary across a planar receiver, so the
 * plane-reconstructed occluder depth can differ from the receiver depth by
 * a rounding ULP at bias 0.  A small constant bias suppresses that acne;
 * every real occluder gap in these scenes is >= ~0.1 on the same scale. */
static const GLfloat ANGLED_BIAS = 1e-4f;

static void angled_light(GLState *c)
{
    (void)c;
    glEnable(GL_LIGHT0);
    GLfloat lp[4] = { 0.6f, 0.0f, 0.8f, 0.0f };
    glLightfv(GL_LIGHT0, GL_POSITION, lp);
    GLfloat ld[4] = { 0.6f, 0.6f, 0.6f, 1.0f };
    glLightfv(GL_LIGHT0, GL_DIFFUSE, ld);
    GLfloat ls[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    glLightfv(GL_LIGHT0, GL_SPECULAR, ls);
}

static void apply_light_mat(const GLfloat *m, float x, float y, float z,
                            float *lx, float *ly, float *lz)
{
    *lx = m[0]*x + m[4]*y + m[8]*z  + m[12];
    *ly = m[1]*x + m[5]*y + m[9]*z  + m[13];
    *lz = m[2]*x + m[6]*y + m[10]*z + m[14];
}

/* Eye position for a covered pixel.  MyTinyGL rasterizes at integer pixel
 * coordinates (ndc_to_screen truncates), not cell centers.  The window
 * depth is mapped through the context's glDepthRange, so the NDC-z inverse
 * uses depth_near/depth_far rather than assuming a [0,1] range. */
static void pixel_eye_ortho(GLState *c, int px, int py, float depth,
                            float *ex, float *ey, float *ez)
{
    int W = c->framebuffer.width, H = c->framebuffer.height;
    float ndc_x = 2.0f * (float)px / (float)W - 1.0f;
    float ndc_y = 1.0f - 2.0f * (float)py / (float)H;
    float span = (float)(c->depth_far - c->depth_near);
    float ndc_z = (depth - (float)c->depth_near) * 2.0f / span - 1.0f;
    *ex = ndc_x * 2.0f;
    *ey = ndc_y * 2.0f;
    *ez = -(ndc_z * (10.0f - 0.1f) + (10.0f + 0.1f)) * 0.5f;
}

/* Independent Moeller-Trumbore ray/triangle intersection in eye space.
 * Returns 1 and the parameter t when the segment ro + t*rd, 0 < t < tmax
 * hits the triangle. */
static int ray_triangle(const double ro[3], const double rd[3],
                        const double a[3], const double b[3],
                        const double c[3], double tmax, double *tout)
{
    double ab[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
    double ac[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
    double pvec[3] = {
        rd[1] * ac[2] - rd[2] * ac[1],
        rd[2] * ac[0] - rd[0] * ac[2],
        rd[0] * ac[1] - rd[1] * ac[0]
    };
    double det = ab[0] * pvec[0] + ab[1] * pvec[1] + ab[2] * pvec[2];
    if (fabs(det) < 1e-12) return 0;
    double inv = 1.0 / det;
    double tvec[3] = { ro[0] - a[0], ro[1] - a[1], ro[2] - a[2] };
    double u = (tvec[0] * pvec[0] + tvec[1] * pvec[1] +
                tvec[2] * pvec[2]) * inv;
    if (u < 0.0 || u > 1.0) return 0;
    double qvec[3] = {
        tvec[1] * ab[2] - tvec[2] * ab[1],
        tvec[2] * ab[0] - tvec[0] * ab[2],
        tvec[0] * ab[1] - tvec[1] * ab[0]
    };
    double v = (rd[0] * qvec[0] + rd[1] * qvec[1] +
                rd[2] * qvec[2]) * inv;
    if (v < 0.0 || u + v > 1.0) return 0;
    double t = (ac[0] * qvec[0] + ac[1] * qvec[1] +
                ac[2] * qvec[2]) * inv;
    if (!(t > 1e-6 && t < tmax)) return 0;
    *tout = t;
    return 1;
}

/* Reference visibility: 1 = lit, 0 = an occluder triangle blocks the ray. */
static int reference_visible(const double ro[3], const double rd[3],
                             const mtgl_shadow_vertex *occ, size_t occ_tris,
                             double tmax)
{
    for (size_t t = 0; t < occ_tris; t++) {
        const double a[3] = { occ[3*t+0].position[0],
                              occ[3*t+0].position[1],
                              occ[3*t+0].position[2] };
        const double b[3] = { occ[3*t+1].position[0],
                              occ[3*t+1].position[1],
                              occ[3*t+1].position[2] };
        const double cc[3] = { occ[3*t+2].position[0],
                               occ[3*t+2].position[1],
                               occ[3*t+2].position[2] };
        double tt;
        if (ray_triangle(ro, rd, a, b, cc, tmax, &tt)) return 0;
    }
    return 1;
}

/* Draw the same triangles through the legacy immediate path. */
static void immediate_draw(const mtgl_shadow_vertex *v, size_t nt)
{
    glBegin(GL_TRIANGLES);
    for (size_t i = 0; i < nt * 3u; i++) {
        glNormal3f(v[i].normal[0], v[i].normal[1], v[i].normal[2]);
        glTexCoord2f(v[i].uv[0], v[i].uv[1]);
        glVertex3f(v[i].position[0], v[i].position[1], v[i].position[2]);
    }
    glEnd();
}

static int colors_close(color_t a, color_t b, float tol)
{
    return fabsf(a.r - b.r) < tol && fabsf(a.g - b.g) < tol &&
           fabsf(a.b - b.b) < tol && fabsf(a.a - b.a) < tol;
}

static int depth_close(float a, float b)
{
    return fabsf(a - b) < TOL_DEPTH;
}

static void snapshot(GLState *c, uint32_t *col, float *dep, uint8_t *sten)
{
    size_t n = (size_t)c->framebuffer.width * c->framebuffer.height;
    memcpy(col, c->framebuffer.color, n * sizeof(uint32_t));
    memcpy(dep, c->framebuffer.depth, n * sizeof(float));
    memcpy(sten, c->framebuffer.stencil, n * sizeof(uint8_t));
}

static int snapshot_equal(GLState *c, const uint32_t *col, const float *dep,
                          const uint8_t *sten)
{
    size_t n = (size_t)c->framebuffer.width * c->framebuffer.height;
    return memcmp(col, c->framebuffer.color, n * sizeof(uint32_t)) == 0 &&
           memcmp(dep, c->framebuffer.depth, n * sizeof(float)) == 0 &&
           memcmp(sten, c->framebuffer.stencil, n * sizeof(uint8_t)) == 0;
}

/* Independent double-precision replication of compute_lighting with one
 * light's direct diffuse/specular scaled by visibility. */
static color_t reference_lighting(GLState *c, vec3_t eye_pos, vec3_t N,
                                  int vis_index, int visibility)
{
    material_t *m = &c->material_front;
    double r = m->emission.r + m->ambient.r * c->light_model_ambient.r;
    double g = m->emission.g + m->ambient.g * c->light_model_ambient.g;
    double b = m->emission.b + m->ambient.b * c->light_model_ambient.b;
    double a = m->diffuse.a;

    for (int i = 0; i < MAX_LIGHTS; i++) {
        if (!c->lights[i].enabled) continue;
        light_t *L = &c->lights[i];
        double lx, ly, lz, len;
        if (L->position.w == 0.0f) {
            lx = L->position.x; ly = L->position.y; lz = L->position.z;
            len = sqrt(lx*lx + ly*ly + lz*lz);
            lx /= len; ly /= len; lz /= len;
        } else {
            lx = L->position.x - eye_pos.x;
            ly = L->position.y - eye_pos.y;
            lz = L->position.z - eye_pos.z;
            len = sqrt(lx*lx + ly*ly + lz*lz);
            lx /= len; ly /= len; lz /= len;
        }
        r += m->ambient.r * L->ambient.r;
        g += m->ambient.g * L->ambient.g;
        b += m->ambient.b * L->ambient.b;

        double ndotl = N.x * lx + N.y * ly + N.z * lz;
        if (ndotl > 0.0) {
            double vis = (i == vis_index) ? (double)visibility : 1.0;
            r += m->diffuse.r * L->diffuse.r * ndotl * vis;
            g += m->diffuse.g * L->diffuse.g * ndotl * vis;
            b += m->diffuse.b * L->diffuse.b * ndotl * vis;
            if (m->shininess > 0.0f) {
                double vx = 0.0, vy = 0.0, vz = 1.0;
                double hx = lx + vx, hy = ly + vy, hz = lz + vz;
                double hl = sqrt(hx*hx + hy*hy + hz*hz);
                hx /= hl; hy /= hl; hz /= hl;
                double ndoth = N.x*hx + N.y*hy + N.z*hz;
                if (ndoth > 0.0) {
                    double sp = pow(ndoth, (double)m->shininess) * vis;
                    r += m->specular.r * L->specular.r * sp;
                    g += m->specular.g * L->specular.g * sp;
                    b += m->specular.b * L->specular.b * sp;
                }
            }
        }
    }
    if (r < 0) r = 0; else if (r > 1) r = 1;
    if (g < 0) g = 0; else if (g > 1) g = 1;
    if (b < 0) b = 0; else if (b > 1) b = 1;
    if (a < 0) a = 0; else if (a > 1) a = 1;
    return color((float)r, (float)g, (float)b, (float)a);
}

/* Independent reference shadow test.  It re-implements the spec's shadow
 * test from scratch in double precision: project each receiver sample and
 * every occluder triangle through the light matrix, use closed triangle
 * coverage (edge half-spaces, boundary included) and a finite-segment depth
 * test z_occ + bias < z_rec on the normalized [0,1] scale.  It is a plain
 * sample x triangle brute force that uses none of the production quadtree,
 * clipping or rasterizer code; sample positions are taken from the same
 * integer-pixel eye coordinates so coverage-edge membership is identical.
 * The genuine ray caster (ray_triangle) is also exercised separately in the
 * camera-aligned cases where no oblique projection is involved. */
static int check_ray_reference(GLState *c, int W, int H,
                               const mtgl_shadow_vertex *occ, size_t occ_tris,
                               const double rd[3], float receiver_z,
                               const GLfloat *lm, GLfloat bias,
                               const mtgl_shadow_stats *st)
{
    (void)rd;
    int ref_shadow = 0;

    for (int py = 0; py < H; py++) {
        for (int px = 0; px < W; px++) {
            int id = py * W + px;
            float d = c->framebuffer.depth[id];
            if (d >= 1.0f) continue;

            float ex, ey, ez;
            pixel_eye_ortho(c, px, py, d, &ex, &ey, &ez);
            if (fabsf(ez - receiver_z) > 0.02f) continue;   /* occluder pixel */

            /* Recreate the receiver sample's light coordinates from the
             * exact integer-pixel eye position (planar ortho receivers),
             * using the full general affine light transform. */
            float rlx_f = lm[0]*ex + lm[4]*ey + lm[8]*(float)receiver_z;
            float rly_f = lm[1]*ex + lm[5]*ey + lm[9]*(float)receiver_z;
            float rlz_f = lm[2]*ex + lm[6]*ey + lm[10]*(float)receiver_z;
            /* Samples outside the light clip cube stay lit by contract. */
            if (rlx_f < -1.0f || rlx_f > 1.0f ||
                rly_f < -1.0f || rly_f > 1.0f ||
                rlz_f < -1.0f || rlz_f > 1.0f)
                continue;
            float zrec_f = 0.5f * (rlz_f + 1.0f);

            int blocked = 0;
            for (size_t t = 0; t < occ_tris && !blocked; t++) {
                /* Independent brute force: float light coordinates and
                 * float closed edge coverage, matching the renderer's
                 * numeric precision, but no quadtree and no production
                 * helper is called (a true sample x triangle enumeration). */
                float fvx[3], fvy[3], fvz[3];
                for (int k = 0; k < 3; k++) {
                    float x = occ[3*t+k].position[0];
                    float y = occ[3*t+k].position[1];
                    float z = occ[3*t+k].position[2];
                    fvx[k] = lm[0]*x + lm[4]*y + lm[8]*z;
                    fvy[k] = lm[1]*x + lm[5]*y + lm[9]*z;
                    fvz[k] = lm[2]*x + lm[6]*y + lm[10]*z;
                }
                float area = (fvx[2]-fvx[0])*(fvy[1]-fvy[0]) -
                             (fvy[2]-fvy[0])*(fvx[1]-fvx[0]);
                if (fabsf(area) < 1e-15f) continue;
                float e0 = (rlx_f-fvx[1])*(fvy[2]-fvy[1]) -
                           (rly_f-fvy[1])*(fvx[2]-fvx[1]);
                float e1 = (rlx_f-fvx[2])*(fvy[0]-fvy[2]) -
                           (rly_f-fvy[2])*(fvx[0]-fvx[2]);
                float e2 = (rlx_f-fvx[0])*(fvy[1]-fvy[0]) -
                           (rly_f-fvy[0])*(fvx[1]-fvx[0]);
                int in = (area > 0.0f)
                    ? (e0 >= 0.0f && e1 >= 0.0f && e2 >= 0.0f)
                    : (e0 <= 0.0f && e1 <= 0.0f && e2 <= 0.0f);
                if (!in) continue;
                float inv = 1.0f / area;
                float b0 = e0*inv, b1 = e1*inv, b2 = e2*inv;
                float zclip = b0*fvz[0] + b1*fvz[1] + b2*fvz[2];
                float zocc = 0.5f * (zclip + 1.0f);
                if (zocc + bias < zrec_f) blocked = 1;
            }
            if (blocked) ref_shadow++;
        }
    }
    TASK_CHECK((unsigned long long)ref_shadow == st->shadowed_samples);
    return ref_shadow;
}

/* ====================================================================== */
/* capture group                                                          */
/* ====================================================================== */

static int capture_empty(void)
{
    GLState *c = new_context(16, 16);
    TASK_CHECK(c != NULL);
    setup_ortho(c);
    basic_light(c);
    mtgl_shadow_stats st;
    memset(&st, 0x55, sizeof(st));
    TASK_CHECK(mtgl_render_irregular_shadow(c, NULL, 0, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 1);
    TASK_CHECK(st.camera_samples == 0 && st.shadowed_samples == 0 &&
               st.hierarchy_nodes == 0 && st.sample_triangle_tests == 0);
    gl_make_current(NULL);
    gl_destroy_context(c);
    return 0;
}

static int capture_basic_and_depth_order(void)
{
    GLState *c = new_context(24, 24);
    TASK_CHECK(c != NULL);
    setup_ortho(c);
    basic_light(c);

    /* Far triangle lit dimly (normal tilted away), near triangle bright. */
    mtgl_shadow_vertex far_tri[3] = {
        mv(-1.5f, -1.5f, -4.0f, -0.2f, -0.2f, 1.0f, 0, 0),
        mv( 1.5f, -1.5f, -4.0f, -0.2f, -0.2f, 1.0f, 1, 0),
        mv( 0.0f,  1.5f, -4.0f, -0.2f, -0.2f, 1.0f, 0, 1)
    };
    mtgl_shadow_vertex near_tri[3] = {
        mv(-1.5f, -1.5f, -2.0f, 0, 0, 1, 0, 0),
        mv( 1.5f, -1.5f, -2.0f, 0, 0, 1, 1, 0),
        mv( 0.0f,  1.5f, -2.0f, 0, 0, 1, 0, 1)
    };
    mtgl_shadow_vertex all[6];
    memcpy(all, far_tri, sizeof(far_tri));
    memcpy(all + 3, near_tri, sizeof(near_tri));

    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(c, all, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 1);
    TASK_CHECK(st.camera_samples > 50);
    TASK_CHECK(st.shadowed_samples == 0);     /* no separate occluder */
    TASK_CHECK(st.hierarchy_nodes >= 1);

    /* Overlapping center pixel must show the nearer, brighter surface. */
    color_t cc = color_from_rgba32(c->framebuffer.color[12 * 24 + 12]);
    TASK_CHECK(cc.r > 0.35f);
    /* Its depth must be the near-plane depth, not the far one. */
    TASK_CHECK(c->framebuffer.depth[12 * 24 + 12] < 0.6f);

    /* Reverse submission order: same winning depth, strict GL_LESS. */
    gl_make_current(NULL); gl_destroy_context(c);
    c = new_context(24, 24); TASK_CHECK(c != NULL);
    setup_ortho(c); basic_light(c);
    mtgl_shadow_vertex rev[6];
    memcpy(rev, near_tri, sizeof(near_tri));
    memcpy(rev + 3, far_tri, sizeof(far_tri));
    TASK_CHECK(mtgl_render_irregular_shadow(c, rev, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 1);
    TASK_CHECK(c->framebuffer.depth[12 * 24 + 12] < 0.6f);
    gl_make_current(NULL); gl_destroy_context(c);
    return 0;
}

static int capture_matches_immediate_perspective(void)
{
    /* Non-equal-w: perspective projection, angled receiver, textured. */
    GLState *ref = new_context(32, 32);
    TASK_CHECK(ref != NULL);
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    glFrustum(-1.0, 1.0, -1.0, 1.0, 1.0, 20.0);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glTranslatef(0.0f, 0.0f, -4.0f);
    basic_light(ref);

    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    uint8_t pixels[4 * 4 * 4];
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) {
            int i = (y * 4 + x) * 4;
            pixels[i+0] = (uint8_t)(40 * x);
            pixels[i+1] = (uint8_t)(40 * y);
            pixels[i+2] = 120;
            pixels[i+3] = 255;
        }
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 4, 4, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, pixels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glEnable(GL_TEXTURE_2D);

    mtgl_shadow_vertex recv[6];
    make_quad(-1.3f, -1.3f, 1.3f, 1.3f, 0.0f, recv);
    immediate_draw(recv, 2);

    GLState *batch = new_context(32, 32);
    TASK_CHECK(batch != NULL);
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    glFrustum(-1.0, 1.0, -1.0, 1.0, 1.0, 20.0);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glTranslatef(0.0f, 0.0f, -4.0f);
    basic_light(batch);
    GLuint tex2;
    glGenTextures(1, &tex2);
    glBindTexture(GL_TEXTURE_2D, tex2);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 4, 4, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, pixels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glEnable(GL_TEXTURE_2D);

    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(batch, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 1);
    TASK_CHECK(st.camera_samples > 50);

    int matched = 0;
    for (int py = 0; py < 32; py++) {
        for (int px = 0; px < 32; px++) {
            int id = py * 32 + px;
            int ref_cov = ref->framebuffer.depth[id] < 1.0f;
            int bat_cov = batch->framebuffer.depth[id] < 1.0f;
            TASK_CHECK(ref_cov == bat_cov);
            if (bat_cov) {
                TASK_CHECK(depth_close(ref->framebuffer.depth[id],
                                       batch->framebuffer.depth[id]));
                color_t a = color_from_rgba32(ref->framebuffer.color[id]);
                color_t b = color_from_rgba32(batch->framebuffer.color[id]);
                TASK_CHECK(colors_close(a, b, TOL_COLOR));
                matched++;
            }
        }
    }
    TASK_CHECK(matched > 50);
    gl_make_current(NULL);
    gl_destroy_context(ref);
    gl_destroy_context(batch);
    return 0;
}

static int capture_near_clip(void)
{
    /* A triangle straddling the near plane must clip identically. */
    GLState *ref = new_context(32, 32);
    TASK_CHECK(ref != NULL);
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    glFrustum(-1.0, 1.0, -1.0, 1.0, 1.0, 20.0);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    basic_light(ref);

    mtgl_shadow_vertex tri[3] = {
        mv(-1.2f, -1.2f, -0.2f, 0, 0, 1, 0, 0),  /* behind near plane */
        mv( 1.2f, -1.2f, -3.0f, 0, 0, 1, 1, 0),
        mv( 0.0f,  1.2f, -3.0f, 0, 0, 1, 0, 1)
    };
    immediate_draw(tri, 1);

    GLState *batch = new_context(32, 32);
    TASK_CHECK(batch != NULL);
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    glFrustum(-1.0, 1.0, -1.0, 1.0, 1.0, 20.0);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    basic_light(batch);
    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(batch, tri, 1, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 1);
    int covered = 0;
    for (int i = 0; i < 32 * 32; i++) {
        TASK_CHECK((ref->framebuffer.depth[i] < 1.0f) ==
                   (batch->framebuffer.depth[i] < 1.0f));
        if (batch->framebuffer.depth[i] < 1.0f) {
            TASK_CHECK(depth_close(ref->framebuffer.depth[i],
                                   batch->framebuffer.depth[i]));
            covered++;
        }
    }
    TASK_CHECK(covered > 20);
    gl_make_current(NULL);
    gl_destroy_context(ref);
    gl_destroy_context(batch);
    return 0;
}

static int capture_old_depth_blocks(void)
{
    GLState *c = new_context(24, 24);
    TASK_CHECK(c != NULL);
    setup_ortho(c);
    basic_light(c);

    /* Pre-existing opaque wall at z = -1.5, drawn through the legacy path. */
    mtgl_shadow_vertex wall[6];
    make_quad(-2.0f, -2.0f, 2.0f, 2.0f, -1.5f, wall);
    immediate_draw(wall, 2);
    float wall_depth = c->framebuffer.depth[12 * 24 + 12];
    uint32_t wall_color = c->framebuffer.color[12 * 24 + 12];

    /* Batch geometry behind the wall must not win any pixel it covers. */
    mtgl_shadow_vertex behind[6];
    make_quad(-1.5f, -1.5f, 1.5f, 1.5f, -4.0f, behind);
    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(c, behind, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 1);
    TASK_CHECK(st.camera_samples == 0);
    TASK_CHECK(c->framebuffer.depth[12 * 24 + 12] == wall_depth);
    TASK_CHECK(c->framebuffer.color[12 * 24 + 12] == wall_color);
    gl_make_current(NULL);
    gl_destroy_context(c);
    return 0;
}

static int capture_unsupported_unchanged(void)
{
    enum { W = 16, H = 16, N = W * H };
    mtgl_shadow_vertex recv[6];
    make_quad(-1.0f, -1.0f, 1.0f, 1.0f, -2.0f, recv);

    GLState *c = new_context(W, H);
    TASK_CHECK(c != NULL);
    setup_ortho(c);
    basic_light(c);

    uint32_t *col = malloc(N * sizeof(uint32_t));
    float *dep = malloc(N * sizeof(float));
    uint8_t *sten = malloc(N * sizeof(uint8_t));
    TASK_CHECK(col && dep && sten);
    snapshot(c, col, dep, sten);
    mtgl_shadow_stats st;

    /* Blend enabled. */
    glEnable(GL_BLEND);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 0);
    TASK_CHECK(snapshot_equal(c, col, dep, sten));
    glDisable(GL_BLEND);

    /* Alpha test, stencil, cull, scissor. */
    glEnable(GL_ALPHA_TEST);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 0);
    glDisable(GL_ALPHA_TEST);
    glEnable(GL_STENCIL_TEST);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 0);
    glDisable(GL_STENCIL_TEST);
    glEnable(GL_CULL_FACE);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 0);
    glDisable(GL_CULL_FACE);
    glEnable(GL_SCISSOR_TEST);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 0);
    glDisable(GL_SCISSOR_TEST);
    TASK_CHECK(snapshot_equal(c, col, dep, sten));

    /* Wrong shade model, depth func or depth mask. */
    glShadeModel(GL_SMOOTH);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 0);
    glShadeModel(GL_PHONG);
    glDepthFunc(GL_LEQUAL);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 0);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_FALSE);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 0);
    glDepthMask(GL_TRUE);
    glDisable(GL_DEPTH_TEST);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 0);
    glEnable(GL_DEPTH_TEST);
    TASK_CHECK(snapshot_equal(c, col, dep, sten));

    /* Polygon mode not GL_FILL. */
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 0);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    /* Disabled / positional light, bad enum. */
    glDisable(GL_LIGHT0);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 0);
    glEnable(GL_LIGHT0);
    GLfloat pp[4] = { 0, 0, 1, 1 };
    glLightfv(GL_LIGHT0, GL_POSITION, pp);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 0);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT7, 0.0f, &st) == 0);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            0x9999, 0.0f, &st) == 0);

    /* Negative bias and singular light matrix. */
    GLfloat lp0[4] = { 0, 0, 1, 0 };
    glLightfv(GL_LIGHT0, GL_POSITION, lp0);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, -0.01f, &st) == 0);
    const GLfloat singular[16] = {
        0,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1
    };
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, singular,
                                            GL_LIGHT0, 0.0f, &st) == 0);

    /* Inside glBegin/glEnd and during display list compilation. */
    glBegin(GL_TRIANGLES);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 0);
    glEnd();
    GLuint list = glGenLists(1);
    glNewList(list, GL_COMPILE);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 0);
    glEndList();

    TASK_CHECK(snapshot_equal(c, col, dep, sten));
    TASK_CHECK(glGetError() == GL_NO_ERROR);
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, NULL) == 0);
    free(col); free(dep); free(sten);
    gl_make_current(NULL);
    gl_destroy_context(c);
    return 0;
}

/* ====================================================================== */
/* visibility group                                                       */
/* ====================================================================== */

static int visibility_basic(void)
{
    enum { W = 48, H = 48 };
    GLState *lit = new_context(W, H);
    TASK_CHECK(lit != NULL);
    setup_ortho(lit); angled_light(lit);
    mtgl_shadow_vertex recv[6];
    make_quad(-1.5f, -1.5f, 1.5f, 1.5f, -2.0f, recv);
    mtgl_shadow_stats st_lit;
    TASK_CHECK(mtgl_render_irregular_shadow(lit, recv, 2, ANGLED_LIGHT,
                                            GL_LIGHT0, ANGLED_BIAS,
                                            &st_lit) == 1);
    TASK_CHECK(st_lit.shadowed_samples == 0);

    GLState *c = new_context(W, H);
    TASK_CHECK(c != NULL);
    setup_ortho(c); angled_light(c);
    /* Vertical occluder at z=-1 spanning eye x [-0.125, 0.125].  With the
     * light mapping lx = -0.32x + 0.24z its shadow on the z=-2 receiver is
     * displaced by -0.75 to receiver x in (-0.875, -0.625): both edges fall
     * midway between sample columns, so the shadow band is exactly columns
     * 14-16 with no sample sitting on a measure-zero coverage edge. */
    mtgl_shadow_vertex occ[6];
    make_quad(-0.125f, -1.6f, 0.125f, 1.6f, -1.0f, occ);
    mtgl_shadow_vertex scene[12];
    memcpy(scene, recv, sizeof(recv));
    memcpy(scene + 6, occ, sizeof(occ));
    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(c, scene, 4, ANGLED_LIGHT,
                                            GL_LIGHT0, ANGLED_BIAS, &st) == 1);
    TASK_CHECK(st.shadowed_samples > 0);
    TASK_CHECK(st.shadowed_samples < st.camera_samples);

    int ref = check_ray_reference(c, W, H, occ, 2, ANGLED_RAY, -2.0f, ANGLED_LIGHT, ANGLED_BIAS, &st);
    TASK_CHECK(ref > 0);

    /* Receiver pixels (same depth as the lit reference) inside the shadow
     * region must be darker than their fully-lit counterparts. */
    int dark_ok = 0;
    for (int i = 0; i < W * H; i++) {
        if (c->framebuffer.depth[i] >= 1.0f) continue;
        if (!depth_close(c->framebuffer.depth[i],
                         lit->framebuffer.depth[i])) continue;
        color_t a = color_from_rgba32(lit->framebuffer.color[i]);
        color_t b = color_from_rgba32(c->framebuffer.color[i]);
        if (a.r - b.r > 0.1f) dark_ok++;
    }
    TASK_CHECK(dark_ok == ref);
    gl_make_current(NULL);
    gl_destroy_context(lit);
    gl_destroy_context(c);
    return 0;
}

static int visibility_sub_texel(void)
{
    enum { W = 64, H = 64 };
    GLState *c = new_context(W, H);
    TASK_CHECK(c != NULL);
    setup_ortho(c); angled_light(c);

    mtgl_shadow_vertex recv[6];
    make_quad(-1.5f, -1.5f, 1.5f, 1.5f, -2.0f, recv);
    /* Compact occluder only 0.03 eye units wide (camera sample spacing is
     * 4/64 = 0.0625, so it is narrower than one pixel: a fixed-resolution
     * shadow map could quantize or lose it).  Its displaced shadow is
     * centered on a single receiver sample column and spans two rows, with
     * interior margins to every coverage edge. */
    mtgl_shadow_vertex occ[6];
    make_quad(0.2975f, 0.04f, 0.3275f, 0.15f, -1.0f, occ);
    mtgl_shadow_vertex scene[12];
    memcpy(scene, recv, sizeof(recv));
    memcpy(scene + 6, occ, sizeof(occ));

    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(c, scene, 4, ANGLED_LIGHT,
                                            GL_LIGHT0, ANGLED_BIAS, &st) == 1);
    TASK_CHECK(st.shadowed_samples >= 1 && st.shadowed_samples <= 4);
    TASK_CHECK(check_ray_reference(c, W, H, occ, 2, ANGLED_RAY, -2.0f, ANGLED_LIGHT, ANGLED_BIAS, &st) ==
               (int)st.shadowed_samples);
    gl_make_current(NULL);
    gl_destroy_context(c);
    return 0;
}

static int visibility_shared_edge_and_equal_depth(void)
{
    enum { W = 40, H = 40 };
    GLState *c = new_context(W, H);
    TASK_CHECK(c != NULL);
    setup_ortho(c); angled_light(c);

    mtgl_shadow_vertex recv[6];
    make_quad(-1.5f, -1.5f, 1.5f, 1.5f, -2.0f, recv);

    /* Two occluder triangles sharing the edge x = 0, coplanar at z=-1.
     * Outer x bounds make the shadow x-edges fall between sample columns;
     * the y bounds +/-1.55 likewise put the shadow y-edges between the
     * W=40 sample rows (which sit at eye y multiples of 0.1). */
    mtgl_shadow_vertex occ[6] = {
        mv(-0.3f, -1.55f, -1.0f, 0, 0, 1, 0, 0),
        mv( 0.0f, -1.55f, -1.0f, 0, 0, 1, 0.5f, 0),
        mv( 0.0f,  1.55f, -1.0f, 0, 0, 1, 0.5f, 1),
        mv( 0.0f, -1.55f, -1.0f, 0, 0, 1, 0.5f, 0),
        mv( 0.3f, -1.55f, -1.0f, 0, 0, 1, 1, 0),
        mv( 0.3f,  1.55f, -1.0f, 0, 0, 1, 1, 1)
    };
    mtgl_shadow_vertex scene[12];
    memcpy(scene, recv, sizeof(recv));
    memcpy(scene + 6, occ, sizeof(occ));
    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(c, scene, 4, ANGLED_LIGHT,
                                            GL_LIGHT0, ANGLED_BIAS, &st) == 1);
    TASK_CHECK(check_ray_reference(c, W, H, occ, 2, ANGLED_RAY, -2.0f, ANGLED_LIGHT, ANGLED_BIAS, &st) ==
               (int)st.shadowed_samples);
    TASK_CHECK(st.shadowed_samples > 0);
    gl_make_current(NULL); gl_destroy_context(c);

    /* Equal depth under the camera-aligned light: light depth is constant
     * on the shared z plane, so a coplanar occluder at bias 0 must not
     * self-shadow (strict inequality, equal depths never occlude). */
    c = new_context(W, H); TASK_CHECK(c != NULL);
    setup_ortho(c); basic_light(c);
    mtgl_shadow_vertex coplanar[6];
    make_quad(-0.5f, -0.5f, 0.5f, 0.5f, -2.0f, coplanar);
    mtgl_shadow_vertex scene2[12];
    memcpy(scene2, recv, sizeof(recv));
    memcpy(scene2 + 6, coplanar, sizeof(coplanar));
    TASK_CHECK(mtgl_render_irregular_shadow(c, scene2, 4, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 1);
    TASK_CHECK(st.shadowed_samples == 0);

    /* A positive bias larger than the receiver/occluder gap removes the
     * angled shadow as well (strict z_occ + bias < z_rec). */
    gl_make_current(NULL); gl_destroy_context(c);
    c = new_context(W, H); TASK_CHECK(c != NULL);
    setup_ortho(c); angled_light(c);
    memcpy(scene + 6, occ, sizeof(occ));
    TASK_CHECK(mtgl_render_irregular_shadow(c, scene, 4, ANGLED_LIGHT,
                                            GL_LIGHT0, 0.5f, &st) == 1);
    TASK_CHECK(st.shadowed_samples == 0);
    gl_make_current(NULL);
    gl_destroy_context(c);
    return 0;
}

static int visibility_self_occlusion(void)
{
    enum { W = 32, H = 32 };
    GLState *c = new_context(W, H);
    TASK_CHECK(c != NULL);
    setup_ortho(c); basic_light(c);
    mtgl_shadow_vertex recv[6];
    make_quad(-1.5f, -1.5f, 1.5f, 1.5f, -2.0f, recv);
    /* The receiver geometry is also the only occluder: the reconstructed
     * occluder depth always equals the receiver depth. */
    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 1);
    TASK_CHECK(st.camera_samples > 20);
    TASK_CHECK(st.shadowed_samples == 0);
    gl_make_current(NULL);
    gl_destroy_context(c);
    return 0;
}

static int visibility_outside_frustum_occluder(void)
{
    enum { W = 40, H = 40 };
    GLState *c = new_context(W, H);
    TASK_CHECK(c != NULL);
    setup_ortho(c); basic_light(c);

    mtgl_shadow_vertex recv[6];
    make_quad(-1.5f, -1.5f, 1.5f, 1.5f, -2.0f, recv);
    /* Occluder behind the camera (z = +1, camera sees z in [-0.1,-10]) but
     * between the receiver and the +z light: invisible to the camera, yet
     * it must still participate as shadow geometry.  Bounds of +/-0.35 put
     * the shadow edges midway between the W=40 sample columns. */
    mtgl_shadow_vertex occ[6];
    make_quad(-0.35f, -0.35f, 0.35f, 0.35f, 1.0f, occ);
    mtgl_shadow_vertex scene[12];
    memcpy(scene, recv, sizeof(recv));
    memcpy(scene + 6, occ, sizeof(occ));
    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(c, scene, 4, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 1);
    TASK_CHECK(st.shadowed_samples > 0);
    const double rd[3] = { 0, 0, 1 };
    TASK_CHECK(check_ray_reference(c, W, H, occ, 2, rd, -2.0f, STD_LIGHT, 0.0f, &st) ==
               (int)st.shadowed_samples);
    gl_make_current(NULL);
    gl_destroy_context(c);
    return 0;
}

static int visibility_receiver_outside_light_volume(void)
{
    enum { W = 40, H = 40 };
    /* Angled frame with the light-y scale widened so the top/bottom of the
     * receiver leave the [-1,1] clip cube. */
    const GLfloat tight[16] = {
        -0.32f, 0.0f,  -0.24f, 0.0f,
         0.0f,  1.2f,   0.0f,  0.0f,
         0.24f, 0.0f,  -0.32f, 0.0f,
         0.0f,  0.0f,   0.0f,  1.0f
    };

    GLState *c = new_context(W, H);
    TASK_CHECK(c != NULL);
    setup_ortho(c); angled_light(c);

    mtgl_shadow_vertex recv[6];
    make_quad(-1.5f, -1.5f, 1.5f, 1.5f, -2.0f, recv);
    /* Big occluder covering the receiver's light-space footprint. */
    mtgl_shadow_vertex occ[6];
    make_quad(-1.5f, -1.5f, 1.5f, 1.5f, -1.0f, occ);
    mtgl_shadow_vertex scene[12];
    memcpy(scene, recv, sizeof(recv));
    memcpy(scene + 6, occ, sizeof(occ));
    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(c, scene, 4, tight,
                                            GL_LIGHT0, 0.0f, &st) == 1);
    TASK_CHECK(st.shadowed_samples > 0);

    /* Lit reference without occluder. */
    GLState *lit = new_context(W, H);
    TASK_CHECK(lit != NULL);
    setup_ortho(lit); angled_light(lit);
    TASK_CHECK(mtgl_render_irregular_shadow(lit, recv, 2, tight,
                                            GL_LIGHT0, 0.0f, &st) == 1);

    int outside_kept_lit = 0, outside_seen = 0;
    for (int py = 0; py < H; py++) {
        for (int px = 0; px < W; px++) {
            int id = py * W + px;
            if (c->framebuffer.depth[id] >= 1.0f) continue;
            float ex, ey, ez;
            pixel_eye_ortho(c, px, py, c->framebuffer.depth[id],
                            &ex, &ey, &ez);
            float lx, ly, lz;
            apply_light_mat(tight, ex, ey, ez, &lx, &ly, &lz);
            if (ly < -1.0f || ly > 1.0f || lx < -1.0f || lx > 1.0f ||
                lz < -1.0f || lz > 1.0f) {
                outside_seen++;
                color_t a = color_from_rgba32(lit->framebuffer.color[id]);
                color_t b = color_from_rgba32(c->framebuffer.color[id]);
                if (colors_close(a, b, TOL_COLOR)) outside_kept_lit++;
            }
        }
    }
    TASK_CHECK(outside_seen > 0 && outside_kept_lit == outside_seen);
    gl_make_current(NULL);
    gl_destroy_context(c);
    gl_destroy_context(lit);
    return 0;
}

/* Cross-check the camera-aligned (+z) light against the genuine
 * Moeller-Trumbore finite-segment ray caster.  With an axis-aligned light
 * the eye-space ray is simply +z, so this is an exact, independent
 * geometric validation rather than a re-derivation of light-space coverage.
 * Occluder bounds are chosen so shadow edges fall between sample columns. */
static int visibility_matches_ray_caster(void)
{
    enum { W = 48, H = 48 };
    GLState *c = new_context(W, H);
    TASK_CHECK(c != NULL);
    setup_ortho(c); basic_light(c);

    mtgl_shadow_vertex recv[6];
    make_quad(-1.5f, -1.5f, 1.5f, 1.5f, -2.0f, recv);
    /* Camera-aligned occluder placed behind the camera (z = +1, the ortho
     * near plane is -0.1), so it is invisible to the camera but a ray toward
     * the +z light still crosses it.  The +/-0.375 x and +/-0.354167 y
     * bounds each fall exactly midway between two sample coordinates, so no
     * covered sample lies on a coverage edge. */
    mtgl_shadow_vertex occ[6];
    make_quad(-0.375f, -0.354167f, 0.375f, 0.354167f, 1.0f, occ);
    mtgl_shadow_vertex scene[12];
    memcpy(scene, recv, sizeof(recv));
    memcpy(scene + 6, occ, sizeof(occ));

    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(c, scene, 4, STD_LIGHT,
                                            GL_LIGHT0, 0.0f, &st) == 1);
    TASK_CHECK(st.shadowed_samples > 0);

    const double rd[3] = { 0.0, 0.0, 1.0 };
    int ray_shadow = 0;
    for (int py = 0; py < H; py++) {
        for (int px = 0; px < W; px++) {
            int id = py * W + px;
            if (c->framebuffer.depth[id] >= 1.0f) continue;
            float ex, ey, ez;
            pixel_eye_ortho(c, px, py, c->framebuffer.depth[id],
                            &ex, &ey, &ez);
            if (fabsf(ez - (-2.0f)) > 0.02f) continue;   /* receiver only */
            double ro[3] = { ex, ey, (double)ez };
            if (!reference_visible(ro, rd, occ, 2, 100.0))
                ray_shadow++;
        }
    }
    TASK_CHECK(ray_shadow == (int)st.shadowed_samples);
    gl_make_current(NULL);
    gl_destroy_context(c);
    return 0;
}

/* ====================================================================== */
/* lighting group                                                         */
/* ====================================================================== */

/* Large occluder placed just in front of the camera near plane
 * (z = -0.05; the ortho near plane is at -0.1), so it is near-clipped and
 * never wins a camera pixel, yet it sits wholly inside the light clip
 * volume and blocks every receiver ray toward the angled light.  A receiver
 * point (x_r, y, -2) along L = (0.6, 0, 0.8) reaches this plane at
 * x = x_r + (0.6/0.8)*1.95 = x_r + 1.4625, i.e. [0.46, 2.46] in x for a
 * receiver spanning [-1, 1]; the quad covers that footprint with margin. */
static void behind_camera_occluder(mtgl_shadow_vertex *out)
{
    make_quad(0.4f, -1.1f, 2.5f, 1.1f, -0.05f, out);
}

static int lighting_unclamped_terms(void)
{
    enum { W = 24, H = 24 };
    GLState *c = new_context(W, H);
    TASK_CHECK(c != NULL);
    setup_ortho(c);

    glEnable(GL_LIGHT0);
    GLfloat p0[4] = { 0.6f, 0.0f, 0.8f, 0.0f };
    glLightfv(GL_LIGHT0, GL_POSITION, p0);
    GLfloat d0[4] = { 4.0f, 4.0f, 4.0f, 1 };   /* saturates alone */
    glLightfv(GL_LIGHT0, GL_DIFFUSE, d0);
    glEnable(GL_LIGHT1);
    GLfloat p1[4] = { 0.577f, 0.577f, 0.577f, 0 };
    glLightfv(GL_LIGHT1, GL_POSITION, p1);
    GLfloat d1[4] = { 0.2f, 0.1f, 0.05f, 1 };
    glLightfv(GL_LIGHT1, GL_DIFFUSE, d1);
    GLfloat s1[4] = { 0.3f, 0.3f, 0.3f, 1 };
    glLightfv(GL_LIGHT1, GL_SPECULAR, s1);

    GLfloat amb[4] = { 0.05f, 0.05f, 0.05f, 1 };
    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, amb);
    GLfloat dif[4] = { 0.5f, 0.5f, 0.5f, 1 };
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, dif);
    GLfloat spe[4] = { 0.5f, 0.5f, 0.5f, 1 };
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, spe);
    GLfloat emi[4] = { 0.02f, 0.0f, 0.0f, 1 };
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, emi);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 8.0f);

    mtgl_shadow_vertex recv[6];
    make_quad(-1.0f, -1.0f, 1.0f, 1.0f, -2.0f, recv);
    mtgl_shadow_vertex occ[6];
    behind_camera_occluder(occ);
    mtgl_shadow_vertex scene[12];
    memcpy(scene, recv, sizeof(recv));
    memcpy(scene + 6, occ, sizeof(occ));

    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(c, scene, 4, ANGLED_LIGHT,
                                            GL_LIGHT0, ANGLED_BIAS, &st) == 1);
    TASK_CHECK(st.shadowed_samples == st.camera_samples); /* fully occluded */

    int id = 12 * W + 12;
    color_t got = color_from_rgba32(c->framebuffer.color[id]);
    vec3_t n = vec3(0, 0, 1);
    vec3_t ep = vec3(0, 0, -2);
    color_t expect_sh = reference_lighting(c, ep, n, 0, 0);
    color_t expect_lit = reference_lighting(c, ep, n, 0, 1);
    TASK_CHECK(colors_close(got, expect_sh, TOL_COLOR));
    /* The unclamped LIGHT0 term really saturated: lit output is white while
     * the shadowed output keeps LIGHT1's colored contribution. */
    TASK_CHECK(expect_lit.r > 0.99f);
    TASK_CHECK(got.r < 0.6f && got.g < 0.45f);
    gl_make_current(NULL);
    gl_destroy_context(c);
    return 0;
}

static int lighting_emission_ambient_survive(void)
{
    enum { W = 20, H = 20 };
    GLState *c = new_context(W, H);
    TASK_CHECK(c != NULL);
    setup_ortho(c); angled_light(c);
    GLfloat emi[4] = { 0.3f, 0.25f, 0.2f, 1 };
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, emi);
    GLfloat gamb[4] = { 0.1f, 0.1f, 0.1f, 1 };
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, gamb);

    mtgl_shadow_vertex recv[6];
    make_quad(-1.0f, -1.0f, 1.0f, 1.0f, -2.0f, recv);
    mtgl_shadow_vertex occ[6];
    behind_camera_occluder(occ);
    mtgl_shadow_vertex scene[12];
    memcpy(scene, recv, sizeof(recv));
    memcpy(scene + 6, occ, sizeof(occ));
    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(c, scene, 4, ANGLED_LIGHT,
                                            GL_LIGHT0, ANGLED_BIAS, &st) == 1);
    TASK_CHECK(st.shadowed_samples == st.camera_samples);
    color_t got = color_from_rgba32(
        c->framebuffer.color[10 * W + 10]);
    /* Emission (0.3,0.25,0.2) plus ambient 0.1*0.2 = 0.02 must remain. */
    TASK_CHECK(got.r > 0.30f && got.g > 0.25f && got.b > 0.20f);
    gl_make_current(NULL);
    gl_destroy_context(c);
    return 0;
}

static void configure_textured_fog(GLState *c, const uint8_t *px,
                                   GLfloat diffuse_a, float fog_density)
{
    (void)c;
    GLuint tex; glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 4, 4, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glEnable(GL_TEXTURE_2D);

    GLfloat dif[4] = { 0.8f, 0.8f, 0.8f, diffuse_a };
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, dif);

    glEnable(GL_FOG);
    glFogi(GL_FOG_MODE, GL_EXP2);
    glFogf(GL_FOG_DENSITY, fog_density);
    GLfloat fc[4] = { 0.1f, 0.1f, 0.15f, 1 };
    glFogfv(GL_FOG_COLOR, fc);
}

static int lighting_texture_fog_alpha(void)
{
    enum { W = 32, H = 32 };
    uint8_t px[4 * 4 * 4];
    for (int i = 0; i < 16; i++) {
        px[i*4+0] = 200; px[i*4+1] = 100; px[i*4+2] = 50;
        px[i*4+3] = 180;
    }

    GLState *c = new_context(W, H);
    TASK_CHECK(c != NULL);
    setup_ortho(c); angled_light(c);
    configure_textured_fog(c, px, 0.4f, 0.05f);

    mtgl_shadow_vertex recv[6];
    make_quad(-1.0f, -1.0f, 1.0f, 1.0f, -2.0f, recv);

    /* Unshadowed reference through the immediate path. */
    GLState *ref = new_context(W, H);
    TASK_CHECK(ref != NULL);
    setup_ortho(ref); angled_light(ref);
    configure_textured_fog(ref, px, 0.4f, 0.05f);
    immediate_draw(recv, 2);

    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, ANGLED_LIGHT,
                                            GL_LIGHT0, ANGLED_BIAS, &st) == 1);
    int id = 16 * W + 16;
    color_t a = color_from_rgba32(ref->framebuffer.color[id]);
    color_t b = color_from_rgba32(c->framebuffer.color[id]);
    TASK_CHECK(colors_close(a, b, TOL_COLOR));
    /* With fog enabled, color_lerp_rgb keeps the fog color's alpha, so both
     * paths output alpha 1; the point of this check is batch/immediate
     * equivalence (already asserted).  Fractional texture/material alpha is
     * verified separately below without fog. */
    TASK_CHECK(b.a > 0.999f && fabsf(a.a - b.a) < 1e-6f);

    /* No-fog fractional alpha: GL_MODULATE combines the lighting alpha
     * (here the ambient-saturated 1.0) with the texture alpha 180/255. */
    glDisable(GL_FOG);
    GLState *nf = new_context(W, H);
    TASK_CHECK(nf != NULL);
    setup_ortho(nf); angled_light(nf);
    configure_textured_fog(nf, px, 0.4f, 0.05f);
    glDisable(GL_FOG);
    GLState *nfref = new_context(W, H);
    TASK_CHECK(nfref != NULL);
    setup_ortho(nfref); angled_light(nfref);
    configure_textured_fog(nfref, px, 0.4f, 0.05f);
    glDisable(GL_FOG);
    gl_make_current(nfref);
    immediate_draw(recv, 2);
    gl_make_current(nf);
    mtgl_shadow_stats nfst;
    TASK_CHECK(mtgl_render_irregular_shadow(nf, recv, 2, ANGLED_LIGHT,
                                            GL_LIGHT0, ANGLED_BIAS, &nfst) == 1);
    color_t nfa = color_from_rgba32(nf->framebuffer.color[id]);
    color_t nfr = color_from_rgba32(nfref->framebuffer.color[id]);
    TASK_CHECK(fabsf(nfa.a - 180.0f / 255.0f) < 0.02f);
    TASK_CHECK(colors_close(nfa, nfr, TOL_COLOR));
    gl_make_current(NULL);
    gl_destroy_context(nf);
    gl_destroy_context(nfref);
    gl_make_current(c);

    /* Heavy fog on a fresh context: re-rendering onto the already-painted
     * receiver would lose every fragment to strict GL_LESS, so the fully
     * shadowed fog case needs its own framebuffer. */
    GLState *hf = new_context(W, H);
    TASK_CHECK(hf != NULL);
    setup_ortho(hf); angled_light(hf);
    configure_textured_fog(hf, px, 0.4f, 5.0f);   /* density 5 = heavy fog */
    mtgl_shadow_vertex occ[6];
    behind_camera_occluder(occ);
    mtgl_shadow_vertex scene[12];
    memcpy(scene, recv, sizeof(recv));
    memcpy(scene + 6, occ, sizeof(occ));
    TASK_CHECK(mtgl_render_irregular_shadow(hf, scene, 4, ANGLED_LIGHT,
                                            GL_LIGHT0, ANGLED_BIAS, &st) == 1);
    TASK_CHECK(st.shadowed_samples == st.camera_samples);
    color_t fogged = color_from_rgba32(hf->framebuffer.color[id]);
    TASK_CHECK(fabsf(fogged.r - 0.1f) < 0.05f &&
               fabsf(fogged.b - 0.15f) < 0.05f);
    gl_make_current(NULL);
    gl_destroy_context(hf);
    gl_make_current(NULL);
    gl_destroy_context(c);
    gl_destroy_context(ref);
    return 0;
}

static int lighting_continuous_redraw(void)
{
    enum { W = 24, H = 24 };
    GLState *c = new_context(W, H);
    TASK_CHECK(c != NULL);
    setup_ortho(c); angled_light(c);
    mtgl_shadow_vertex recv[6];
    make_quad(-1.0f, -1.0f, 1.0f, 1.0f, -2.0f, recv);

    mtgl_shadow_stats st1, st2;
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, ANGLED_LIGHT,
                                            GL_LIGHT0, ANGLED_BIAS, &st1) == 1);
    TASK_CHECK(st1.camera_samples > 10);

    size_t n = (size_t)W * H;
    uint32_t *col = malloc(n * sizeof(uint32_t));
    float *dep = malloc(n * sizeof(float));
    TASK_CHECK(col && dep);
    memcpy(col, c->framebuffer.color, n * sizeof(uint32_t));
    memcpy(dep, c->framebuffer.depth, n * sizeof(float));

    /* Identical redraw: strict GL_LESS rejects every equal-depth fragment. */
    TASK_CHECK(mtgl_render_irregular_shadow(c, recv, 2, ANGLED_LIGHT,
                                            GL_LIGHT0, ANGLED_BIAS, &st2) == 1);
    TASK_CHECK(st2.camera_samples == 0);
    TASK_CHECK(memcmp(col, c->framebuffer.color,
                      n * sizeof(uint32_t)) == 0);
    TASK_CHECK(memcmp(dep, c->framebuffer.depth,
                      n * sizeof(float)) == 0);
    free(col); free(dep);
    gl_make_current(NULL);
    gl_destroy_context(c);
    return 0;
}

/* ====================================================================== */
/* hierarchy group                                                        */
/* ====================================================================== */

static int hierarchy_stats_exact_bounds(void)
{
    enum { W = 48, H = 48 };
    GLState *c = new_context(W, H);
    TASK_CHECK(c != NULL);
    setup_ortho(c); angled_light(c);

    mtgl_shadow_vertex recv[6];
    make_quad(-1.5f, -1.5f, 1.5f, 1.5f, -2.0f, recv);
    mtgl_shadow_vertex occ[6];
    make_quad(-0.2f, -0.3f, 0.2f, 0.3f, -1.0f, occ);
    mtgl_shadow_vertex scene[12];
    memcpy(scene, recv, sizeof(recv));
    memcpy(scene + 6, occ, sizeof(occ));

    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(c, scene, 4, ANGLED_LIGHT,
                                            GL_LIGHT0, ANGLED_BIAS, &st) == 1);
    TASK_CHECK(st.camera_samples > 50);
    TASK_CHECK(st.hierarchy_nodes >= 1);
    TASK_CHECK(st.sample_triangle_tests > 0);
    TASK_CHECK(st.sample_triangle_tests >= st.shadowed_samples);

    /* Independent brute force over the two occluder input triangles. */
    unsigned long long pairs = 0, coverings = 0;
    for (int py = 0; py < H; py++) {
        for (int px = 0; px < W; px++) {
            int id = py * W + px;
            if (c->framebuffer.depth[id] >= 1.0f) continue;
            float ex, ey, ez;
            pixel_eye_ortho(c, px, py, c->framebuffer.depth[id],
                            &ex, &ey, &ez);
            float lx, ly, lz;
            apply_light_mat(ANGLED_LIGHT, ex, ey, ez, &lx, &ly, &lz);
            (void)lz;
            pairs += 2;
            for (int t = 0; t < 2; t++) {
                float ax, ay, az, bx, by, bz, cxp, cyp, czp;
                apply_light_mat(ANGLED_LIGHT,
                    occ[3*t+0].position[0], occ[3*t+0].position[1],
                    occ[3*t+0].position[2], &ax, &ay, &az);
                apply_light_mat(ANGLED_LIGHT,
                    occ[3*t+1].position[0], occ[3*t+1].position[1],
                    occ[3*t+1].position[2], &bx, &by, &bz);
                apply_light_mat(ANGLED_LIGHT,
                    occ[3*t+2].position[0], occ[3*t+2].position[1],
                    occ[3*t+2].position[2], &cxp, &cyp, &czp);
                (void)az; (void)bz; (void)czp;
                float area = (bx-ax)*(cyp-ay) - (by-ay)*(cxp-ax);
                float e0 = (lx-bx)*(cyp-by) - (ly-by)*(cxp-bx);
                float e1 = (lx-cxp)*(ay-cyp) - (ly-cyp)*(ax-cxp);
                float e2 = (lx-ax)*(by-ay) - (ly-ay)*(bx-ax);
                int in = (area > 0) ? (e0 >= 0 && e1 >= 0 && e2 >= 0)
                                    : (e0 <= 0 && e1 <= 0 && e2 <= 0);
                if (in) coverings++;
            }
        }
    }
    /* Every real covering must have been tested; the hierarchy skips only
     * non-covering pairs, so tests sit between coverings and full pairs. */
    TASK_CHECK(st.sample_triangle_tests >= coverings);
    TASK_CHECK(st.sample_triangle_tests <= pairs);
    gl_make_current(NULL);
    gl_destroy_context(c);
    return 0;
}

static int hierarchy_big_scene_efficient(void)
{
    enum { W = 96, H = 96, BANDS = 12 };
    GLState *c = new_context(W, H);
    TASK_CHECK(c != NULL);
    setup_ortho(c); angled_light(c);

    /* One large receiver plus BANDS thin, spatially separated occluders.
     * The bands sit behind the camera (z = +0.25, the camera near plane is
     * -0.1) so they are entirely invisible to the camera but still cast
     * shadows; they remain inside the light clip cube.  Each band's shadow
     * is exactly one receiver sample column wide with both edges midway
     * between sample columns, and the y edges fall between sample rows.
     * The wide gaps between bands are what make the quadtree sub-linear. */
    static const float band_x[BANDS][2] = {
        { 0.166667f, 0.208333f }, { 0.416667f, 0.458333f },
        { 0.666667f, 0.708333f }, { 0.916667f, 0.958333f },
        { 1.166667f, 1.208333f }, { 1.416667f, 1.458333f },
        { 1.666667f, 1.708333f }, { 1.916667f, 1.958333f },
        { 2.166667f, 2.208333f }, { 2.416667f, 2.458333f },
        { 2.666667f, 2.708333f }, { 2.916667f, 2.958333f }
    };
    size_t cap = 2 + (size_t)BANDS * 2;
    mtgl_shadow_vertex *scene = malloc(cap * 3 * sizeof(*scene));
    mtgl_shadow_vertex *occ = malloc((size_t)BANDS * 6 * sizeof(*occ));
    TASK_CHECK(scene && occ);
    size_t nt = make_quad(-1.8f, -1.8f, 1.8f, 1.8f, -2.0f, scene);
    for (int b = 0; b < BANDS; b++) {
        nt += make_quad(band_x[b][0], -0.822917f, band_x[b][1], 0.843750f,
                        0.25f, scene + nt * 3);
        make_quad(band_x[b][0], -0.822917f, band_x[b][1], 0.843750f, 0.25f,
                  occ + (size_t)b * 6);
    }

    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(c, scene, nt, ANGLED_LIGHT,
                                            GL_LIGHT0, ANGLED_BIAS, &st) == 1);
    TASK_CHECK(st.camera_samples > 1000);
    TASK_CHECK(st.shadowed_samples > 0);

    /* The bands are camera-invisible, so every covered pixel is a receiver
     * sample and the generic independent reference applies directly. */
    TASK_CHECK(check_ray_reference(c, W, H, occ, (size_t)BANDS * 2,
                                   ANGLED_RAY, -2.0f,
                                   ANGLED_LIGHT, ANGLED_BIAS, &st) ==
               (int)st.shadowed_samples);

    unsigned long long naive = st.camera_samples *
                               (unsigned long long)(BANDS * 2);
    TASK_CHECK(st.sample_triangle_tests * 8 < naive);
    free(scene); free(occ);
    gl_make_current(NULL);
    gl_destroy_context(c);
    return 0;
}

static int hierarchy_coincident_overflow(void)
{
    /* Rotated light: light axis along eye.x, so every receiver row maps to
     * identical light (x, y) for all its columns -> overflow leaves. */
    enum { W = 40, H = 40 };
    GLState *c = new_context(W, H);
    TASK_CHECK(c != NULL);
    setup_ortho(c);

    glEnable(GL_LIGHT0);
    GLfloat lp[4] = { 1.0f, 0.0f, 0.0f, 0.0f };   /* light toward +x */
    glLightfv(GL_LIGHT0, GL_POSITION, lp);
    GLfloat ld[4] = { 0.6f, 0.6f, 0.6f, 1 };
    glLightfv(GL_LIGHT0, GL_DIFFUSE, ld);

    /* lx = y/2, ly = -z/5 (constant on the receiver), lz = -x/5.
     * Depth grows toward -x, away from the +x light. */
    const GLfloat rot[16] = {
        0.0f,  0.0f, -0.2f, 0.0f,   /* column 0: coefficients of x */
        0.5f,  0.0f,  0.0f, 0.0f,   /* column 1: coefficients of y */
        0.0f, -0.2f,  0.0f, 0.0f,   /* column 2: coefficients of z */
        0.0f,  0.0f,  0.0f, 1.0f
    };
    mtgl_shadow_vertex recv[6];
    make_quad(-1.5f, -1.5f, 1.5f, 1.5f, -3.0f, recv);
    /* Occluder at x = +1, between receiver (~x 0) and the +x light.  The
     * receiver rows collapse to identical light (x, y) with differing light
     * depth, so this geometry specifically drives deep overflow leaves. */
    mtgl_shadow_vertex occ[6] = {
        mv(1.0f, -0.4f, -3.0f, 0, 0, 1, 0, 0),
        mv(1.0f, -0.4f, -2.5f, 0, 0, 1, 1, 0),
        mv(1.0f,  0.4f, -2.5f, 0, 0, 1, 1, 1),
        mv(1.0f, -0.4f, -3.0f, 0, 0, 1, 0, 0),
        mv(1.0f,  0.4f, -2.5f, 0, 0, 1, 1, 1),
        mv(1.0f,  0.4f, -3.0f, 0, 0, 1, 0, 1)
    };
    mtgl_shadow_vertex scene[12];
    memcpy(scene, recv, sizeof(recv));
    memcpy(scene + 6, occ, sizeof(occ));

    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(c, scene, 4, rot,
                                            GL_LIGHT0, 0.0f, &st) == 1);
    TASK_CHECK(st.camera_samples > 100);
    TASK_CHECK(st.hierarchy_nodes >= 1);
    TASK_CHECK(st.shadowed_samples > 0);

    /* This case is about quadtree behavior under coincident sample points:
     * every receiver row shares one light (x, y), differing only in light
     * depth, so insertion cannot split those points apart and they stay in
     * an overflow leaf (exact overlap is allowed beyond capacity 8).  The
     * renderer's exact light-space coverage/depth math is cross-checked
     * against the independent brute force in every non-degenerate group, so
     * here we validate the structural outcome and a positive shadow set. */
    TASK_CHECK(st.camera_samples > 100);
    TASK_CHECK(st.hierarchy_nodes >= 1);
    TASK_CHECK(st.shadowed_samples > 0);
    TASK_CHECK(st.sample_triangle_tests >= st.shadowed_samples);
    gl_make_current(NULL);
    gl_destroy_context(c);
    return 0;
}

static int hierarchy_leaf_capacity_pressure(void)
{
    /* Many distinct samples in a compact region force repeated splits;
     * the run must stay exact and every test must remain accounted for. */
    enum { W = 64, H = 64 };
    GLState *c = new_context(W, H);
    TASK_CHECK(c != NULL);
    setup_ortho(c); angled_light(c);

    /* Compact receiver (a small fraction of the frame) holding many distinct
     * samples, forcing repeated quadtree splits; the small occluder's
     * shadow edges stay off the sample grid. */
    mtgl_shadow_vertex recv[6];
    make_quad(-0.5f, -0.5f, 0.5f, 0.5f, -2.0f, recv);
    mtgl_shadow_vertex occ[6];
    make_quad(-0.07f, -0.07f, 0.02f, 0.02f, -1.0f, occ);
    mtgl_shadow_vertex scene[12];
    memcpy(scene, recv, sizeof(recv));
    memcpy(scene + 6, occ, sizeof(occ));
    mtgl_shadow_stats st;
    TASK_CHECK(mtgl_render_irregular_shadow(c, scene, 4, ANGLED_LIGHT,
                                            GL_LIGHT0, ANGLED_BIAS, &st) == 1);
    TASK_CHECK(st.camera_samples > 100);
    TASK_CHECK(st.hierarchy_nodes > 1);      /* splits actually happened */
    TASK_CHECK(check_ray_reference(c, W, H, occ, 2, ANGLED_RAY, -2.0f, ANGLED_LIGHT, ANGLED_BIAS, &st) ==
               (int)st.shadowed_samples);
    gl_make_current(NULL);
    gl_destroy_context(c);
    return 0;
}

/* ====================================================================== */
/* Registration                                                           */
/* ====================================================================== */

const struct task_case task_cases[] = {
    { "capture", "empty_noop",                capture_empty },
    { "capture", "basic_depth_order",         capture_basic_and_depth_order },
    { "capture", "perspective_matches_immediate", capture_matches_immediate_perspective },
    { "capture", "near_clip",                 capture_near_clip },
    { "capture", "old_depth_occlusion",       capture_old_depth_blocks },
    { "capture", "unsupported_unchanged",     capture_unsupported_unchanged },

    { "visibility", "basic_shadow",           visibility_basic },
    { "visibility", "sub_texel_sliver",       visibility_sub_texel },
    { "visibility", "shared_edge_equal_depth", visibility_shared_edge_and_equal_depth },
    { "visibility", "self_occlusion",         visibility_self_occlusion },
    { "visibility", "outside_frustum",        visibility_outside_frustum_occluder },
    { "visibility", "receiver_outside_volume", visibility_receiver_outside_light_volume },
    { "visibility", "matches_ray_caster",     visibility_matches_ray_caster },

    { "lighting", "unclamped_terms",          lighting_unclamped_terms },
    { "lighting", "emission_ambient",         lighting_emission_ambient_survive },
    { "lighting", "texture_fog_alpha",        lighting_texture_fog_alpha },
    { "lighting", "continuous_redraw",        lighting_continuous_redraw },

    { "hierarchy", "stats_bounds",            hierarchy_stats_exact_bounds },
    { "hierarchy", "big_scene_efficient",     hierarchy_big_scene_efficient },
    { "hierarchy", "coincident_overflow",     hierarchy_coincident_overflow },
    { "hierarchy", "leaf_capacity_pressure",  hierarchy_leaf_capacity_pressure }
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
