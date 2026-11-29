// Tests for the par_shapes tangent stream: generation, stream record keeping
// through clone/merge/unweld, transforms, and invalidation rules.

#include "par_shapes.h"
#include "task_support/check.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------------
// Allocation interposition.  The production object calls malloc/calloc/
// realloc/free through the PAR_* macros; defining them here routes the
// library through a counting arena so the invalidation tests can inject
// allocation failures into par_shapes_compute_tangents.  Platform
// libraries keep their own copies (two-level namespace), so only this
// executable's object files are affected.

#define TEST_HEAP_CAPACITY (128u * 1024u * 1024u)
static unsigned char test_heap[TEST_HEAP_CAPACITY]
    __attribute__((aligned(16)));
static size_t test_heap_used;
static long test_alloc_budget = -1; // >= 0: grants remaining before failure

static void* test_arena_alloc(size_t n)
{
    size_t block;
    void* p;
    if (test_alloc_budget == 0) {
        return 0;
    }
    if (test_alloc_budget > 0) {
        test_alloc_budget--;
    }
    if (n == 0) {
        n = 1;
    }
    block = 16 + ((n + 15) & ~(size_t) 15);
    if (block > TEST_HEAP_CAPACITY - test_heap_used) {
        return 0;
    }
    p = test_heap + test_heap_used;
    test_heap_used += block;
    memcpy(p, &n, sizeof(n));
    return (unsigned char*) p + 16;
}

void* malloc(size_t n)
{
    return test_arena_alloc(n);
}

void* calloc(size_t count, size_t size)
{
    void* p;
    size_t total;
    if (count && size > (size_t) -1 / count) {
        return 0;
    }
    total = count * size;
    p = test_arena_alloc(total);
    if (p) {
        memset(p, 0, total);
    }
    return p;
}

void* realloc(void* q, size_t n)
{
    void* p;
    size_t old = 0;
    if (!q) {
        return test_arena_alloc(n);
    }
    memcpy(&old, (const unsigned char*) q - 16, sizeof(old));
    p = test_arena_alloc(n);
    if (p) {
        memcpy(p, q, old < n ? old : n);
    }
    return p;
}

void free(void* p)
{
    (void) p;
}

// ---------------------------------------------------------------------
// Small helpers for independent verification.

static float vdot3(float const* a, float const* b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static float vlen3(float const* a)
{
    return sqrtf(vdot3(a, a));
}

static int close3(float const* a, float const* b, float tol)
{
    return fabsf(a[0] - b[0]) < tol && fabsf(a[1] - b[1]) < tol &&
        fabsf(a[2] - b[2]) < tol;
}

// Every tangent must be finite, unit length, orthogonal to the normal,
// and carry w == +-1.
static int frames_valid(par_shapes_mesh const* m)
{
    int i;
    if (!m->tangents || !m->normals) {
        return 0;
    }
    for (i = 0; i < m->npoints; i++) {
        float const* t = m->tangents + 4 * i;
        float const* n = m->normals + 3 * i;
        double nl = sqrt((double) n[0] * n[0] + (double) n[1] * n[1] +
            (double) n[2] * n[2]);
        double tl, d;
        if (!(nl > 0.0)) {
            return 0;
        }
        if (!isfinite(t[0]) || !isfinite(t[1]) || !isfinite(t[2]) ||
                !isfinite(t[3])) {
            return 0;
        }
        tl = sqrt((double) t[0] * t[0] + (double) t[1] * t[1] +
            (double) t[2] * t[2]);
        if (fabs(tl - 1.0) > 1e-4) {
            return 0;
        }
        if (t[3] != 1.0f && t[3] != -1.0f) {
            return 0;
        }
        d = ((double) n[0] * t[0] + (double) n[1] * t[1] +
            (double) n[2] * t[2]) / nl;
        if (fabs(d) > 1e-4) {
            return 0;
        }
    }
    return 1;
}

static int tangent_is(par_shapes_mesh const* m, int i, float x, float y,
    float z, float w)
{
    float const* t = m->tangents + 4 * i;
    return fabsf(t[0] - x) < 1e-5f && fabsf(t[1] - y) < 1e-5f &&
        fabsf(t[2] - z) < 1e-5f && t[3] == w;
}

// Independent per-face tangent/bitangent from triangle derivatives.
static void ref_face_frame(float const* p0, float const* p1, float const* p2,
    float const* uv0, float const* uv1, float const* uv2, double* t, double* b,
    double* area, double* det)
{
    double e1[3] = {(double) p1[0] - p0[0], (double) p1[1] - p0[1],
        (double) p1[2] - p0[2]};
    double e2[3] = {(double) p2[0] - p0[0], (double) p2[1] - p0[1],
        (double) p2[2] - p0[2]};
    double cx = e1[1] * e2[2] - e1[2] * e2[1];
    double cy = e1[2] * e2[0] - e1[0] * e2[2];
    double cz = e1[0] * e2[1] - e1[1] * e2[0];
    double du1 = (double) uv1[0] - uv0[0];
    double dv1 = (double) uv1[1] - uv0[1];
    double du2 = (double) uv2[0] - uv0[0];
    double dv2 = (double) uv2[1] - uv0[1];
    *area = sqrt(cx * cx + cy * cy + cz * cz);
    *det = du1 * dv2 - du2 * dv1;
    t[0] = (e1[0] * dv2 - e2[0] * dv1) / *det;
    t[1] = (e1[1] * dv2 - e2[1] * dv1) / *det;
    t[2] = (e1[2] * dv2 - e2[2] * dv1) / *det;
    b[0] = (e2[0] * du1 - e1[0] * du2) / *det;
    b[1] = (e2[1] * du1 - e1[1] * du2) / *det;
    b[2] = (e2[2] * du1 - e1[2] * du2) / *det;
}

static par_shapes_mesh* make_mesh(int np, int nt, float const* p,
    float const* n, float const* uv, PAR_SHAPES_T const* tris)
{
    par_shapes_mesh* m = calloc(1, sizeof(par_shapes_mesh));
    m->npoints = np;
    m->ntriangles = nt;
    m->points = malloc(sizeof(float) * 3 * np);
    m->normals = malloc(sizeof(float) * 3 * np);
    m->tcoords = malloc(sizeof(float) * 2 * np);
    m->triangles = malloc(sizeof(PAR_SHAPES_T) * 3 * nt);
    memcpy(m->points, p, sizeof(float) * 3 * np);
    memcpy(m->normals, n, sizeof(float) * 3 * np);
    memcpy(m->tcoords, uv, sizeof(float) * 2 * np);
    memcpy(m->triangles, tris, sizeof(PAR_SHAPES_T) * 3 * nt);
    return m;
}

// Rodrigues rotation, matching the library's axis-angle convention.
static void rot3(float const* axis, float radians, float const* in,
    float* out)
{
    float c = cosf(radians);
    float s = sinf(radians);
    float k = 1.0f - c;
    float x = axis[0];
    float y = axis[1];
    float z = axis[2];
    out[0] = (x * x * k + c) * in[0] + (x * y * k - z * s) * in[1] +
        (x * z * k + y * s) * in[2];
    out[1] = (y * x * k + z * s) * in[0] + (y * y * k + c) * in[1] +
        (y * z * k - x * s) * in[2];
    out[2] = (z * x * k - y * s) * in[0] + (z * y * k + x * s) * in[1] +
        (z * z * k + c) * in[2];
}

// Number of faces that reference v and contribute to its frame.
static int count_contributing_faces(par_shapes_mesh const* m, int v)
{
    int f, n = 0;
    for (f = 0; f < m->ntriangles; f++) {
        int i0 = m->triangles[3 * f + 0];
        int i1 = m->triangles[3 * f + 1];
        int i2 = m->triangles[3 * f + 2];
        double t[3], b[3], area, det;
        if (i0 != v && i1 != v && i2 != v) {
            continue;
        }
        ref_face_frame(m->points + 3 * i0, m->points + 3 * i1,
            m->points + 3 * i2, m->tcoords + 2 * i0, m->tcoords + 2 * i1,
            m->tcoords + 2 * i2, t, b, &area, &det);
        if (area <= 1e-12 || fabs(det) <= 1e-12) {
            continue;
        }
        n++;
    }
    return n;
}

// Independent recomputation of the frame at vertex v from the mesh's
// triangle derivatives, valid for vertices with a single handedness
// class (no split).  Mirrors the contract: area-weighted accumulation,
// projection into the normal plane, w from the accumulated bitangent,
// and the axis fallback when nothing contributes.
static int vertex_frame_matches(par_shapes_mesh const* m, int v, float tol)
{
    double accT[3] = {0, 0, 0};
    double accB[3] = {0, 0, 0};
    double nx, ny, nz, nl, d, l, l2, tx, ty, tz, w;
    float const* tv;
    int f;
    for (f = 0; f < m->ntriangles; f++) {
        int i0 = m->triangles[3 * f + 0];
        int i1 = m->triangles[3 * f + 1];
        int i2 = m->triangles[3 * f + 2];
        double t[3], b[3], area, det;
        if (i0 != v && i1 != v && i2 != v) {
            continue;
        }
        ref_face_frame(m->points + 3 * i0, m->points + 3 * i1,
            m->points + 3 * i2, m->tcoords + 2 * i0, m->tcoords + 2 * i1,
            m->tcoords + 2 * i2, t, b, &area, &det);
        if (area <= 1e-12 || fabs(det) <= 1e-12) {
            continue;
        }
        accT[0] += area * t[0];
        accT[1] += area * t[1];
        accT[2] += area * t[2];
        accB[0] += area * b[0];
        accB[1] += area * b[1];
        accB[2] += area * b[2];
    }
    nx = m->normals[3 * v + 0];
    ny = m->normals[3 * v + 1];
    nz = m->normals[3 * v + 2];
    nl = sqrt(nx * nx + ny * ny + nz * nz);
    nx /= nl;
    ny /= nl;
    nz /= nl;
    d = nx * accT[0] + ny * accT[1] + nz * accT[2];
    tx = accT[0] - d * nx;
    ty = accT[1] - d * ny;
    tz = accT[2] - d * nz;
    l2 = tx * tx + ty * ty + tz * tz;
    if (l2 > 1e-28) {
        double cx, cy, cz, s;
        l = sqrt(l2);
        tx /= l;
        ty /= l;
        tz /= l;
        cx = ny * tz - nz * ty;
        cy = nz * tx - nx * tz;
        cz = nx * ty - ny * tx;
        s = cx * accB[0] + cy * accB[1] + cz * accB[2];
        w = s < 0 ? -1.0 : 1.0;
    } else {
        double ax = fabs(nx);
        double ay = fabs(ny);
        double az = fabs(nz);
        double bx, by, bz;
        if (ax <= ay && ax <= az) {
            bx = 1;
            by = 0;
            bz = 0;
        } else if (ay <= az) {
            bx = 0;
            by = 1;
            bz = 0;
        } else {
            bx = 0;
            by = 0;
            bz = 1;
        }
        d = nx * bx + ny * by + nz * bz;
        tx = bx - d * nx;
        ty = by - d * ny;
        tz = bz - d * nz;
        l = sqrt(tx * tx + ty * ty + tz * tz);
        tx /= l;
        ty /= l;
        tz /= l;
        w = 1.0;
    }
    tv = m->tangents + 4 * v;
    return fabs((double) tv[0] - tx) < tol &&
        fabs((double) tv[1] - ty) < tol &&
        fabs((double) tv[2] - tz) < tol && tv[3] == (float) w;
}

// ---------------------------------------------------------------------
// generation

static int case_primitives_have_tangents(void)
{
    par_shapes_mesh* m;
    int i;
    m = par_shapes_create_plane(3, 2);
    TASK_CHECK(m && m->tangents);
    for (i = 0; i < m->npoints; i++) {
        TASK_CHECK(tangent_is(m, i, 1.0f, 0.0f, 0.0f, 1.0f));
    }
    par_shapes_free_mesh(m);
    m = par_shapes_create_cylinder(8, 2);
    TASK_CHECK(m && m->tangents && frames_valid(m));
    par_shapes_free_mesh(m);
    m = par_shapes_create_cone(8, 2);
    TASK_CHECK(m && m->tangents && frames_valid(m));
    par_shapes_free_mesh(m);
    m = par_shapes_create_torus(12, 8, 0.35f);
    TASK_CHECK(m && m->tangents && frames_valid(m));
    par_shapes_free_mesh(m);
    m = par_shapes_create_parametric_sphere(12, 8);
    TASK_CHECK(m && m->tangents && frames_valid(m));
    par_shapes_free_mesh(m);
    m = par_shapes_create_hemisphere(12, 8);
    TASK_CHECK(m && m->tangents && frames_valid(m));
    par_shapes_free_mesh(m);

    // Generators without UVs, or that collapse geometry afterwards, keep
    // tangents at NULL.
    m = par_shapes_create_klein_bottle(8, 6);
    TASK_CHECK(m && !m->tangents);
    par_shapes_free_mesh(m);
    m = par_shapes_create_parametric_disk(8, 2);
    TASK_CHECK(m && !m->tangents);
    par_shapes_free_mesh(m);
    m = par_shapes_create_icosahedron();
    TASK_CHECK(m && !m->tangents);
    par_shapes_free_mesh(m);
    m = par_shapes_create_rock(1, 1);
    TASK_CHECK(m && !m->tangents);
    par_shapes_free_mesh(m);
    return 0;
}

static int case_mirrored_uv_split(void)
{
    // Vertex 0 is shared by two faces whose UV derivatives have opposite
    // handedness, so it must split into two tangent frames.
    float P[15] = {0,0,0, 1,0,0, 0,1,0, -1,0,0, 0,1,0};
    float N[15] = {0,0,1, 0,0,1, 0,0,1, 0,0,1, 0,0,1};
    float UV[10] = {0,0, 1,0, 0,1, 1,0, 0,1};
    PAR_SHAPES_T TR[6] = {0, 1, 2, 0, 3, 4};
    par_shapes_mesh* m = make_mesh(5, 2, P, N, UV, TR);
    double t[3], b[3], area, det;

    // Independent triangle-derivative check of the second face.
    ref_face_frame(P + 0, P + 9, P + 12, UV + 0, UV + 6, UV + 8,
        t, b, &area, &det);
    TASK_CHECK(fabs(det - 1.0) < 1e-6 && fabs(area - 1.0) < 1e-6);
    TASK_CHECK(fabs(t[0] + 1) < 1e-6 && fabs(t[1]) < 1e-6 && fabs(t[2]) < 1e-6);
    TASK_CHECK(fabs(b[0]) < 1e-6 && fabs(b[1] - 1) < 1e-6 && fabs(b[2]) < 1e-6);

    TASK_CHECK(par_shapes_compute_tangents(m));
    TASK_CHECK(m->npoints == 6);
    TASK_CHECK(m->ntriangles == 2);

    // Face/corner order is preserved; only the mirrored corner is remapped
    // to the appended copy.
    TASK_CHECK(m->triangles[0] == 0 && m->triangles[1] == 1 &&
        m->triangles[2] == 2);
    TASK_CHECK(m->triangles[3] == 5 && m->triangles[4] == 3 &&
        m->triangles[5] == 4);

    // The appended copy duplicates the original P/N/UV.
    TASK_CHECK(memcmp(m->points + 15, m->points, sizeof(float) * 3) == 0);
    TASK_CHECK(memcmp(m->normals + 15, m->normals, sizeof(float) * 3) == 0);
    TASK_CHECK(memcmp(m->tcoords + 10, m->tcoords, sizeof(float) * 2) == 0);

    // Analytic per-corner frames.
    TASK_CHECK(tangent_is(m, 0, 1, 0, 0, 1));
    TASK_CHECK(tangent_is(m, 1, 1, 0, 0, 1));
    TASK_CHECK(tangent_is(m, 2, 1, 0, 0, 1));
    TASK_CHECK(tangent_is(m, 3, -1, 0, 0, -1));
    TASK_CHECK(tangent_is(m, 4, -1, 0, 0, -1));
    TASK_CHECK(tangent_is(m, 5, -1, 0, 0, -1));

    // Recomputing does not split further and keeps the same frames.
    TASK_CHECK(par_shapes_compute_tangents(m));
    TASK_CHECK(m->npoints == 6);
    TASK_CHECK(tangent_is(m, 0, 1, 0, 0, 1));
    TASK_CHECK(tangent_is(m, 5, -1, 0, 0, -1));
    par_shapes_free_mesh(m);
    return 0;
}

static int case_shared_quad_no_split(void)
{
    // Consistent UVs across a shared edge: no split, shared frames.
    float P[12] = {0,0,0, 1,0,0, 1,1,0, 0,1,0};
    float N[12] = {0,0,1, 0,0,1, 0,0,1, 0,0,1};
    float UV[8] = {0,0, 1,0, 1,1, 0,1};
    PAR_SHAPES_T TR[6] = {0, 1, 2, 0, 2, 3};
    par_shapes_mesh* m = make_mesh(4, 2, P, N, UV, TR);
    double t[3], b[3], area, det;
    int i;
    ref_face_frame(P + 0, P + 3, P + 6, UV + 0, UV + 2, UV + 4,
        t, b, &area, &det);
    TASK_CHECK(fabs(t[0] - 1) < 1e-6 && fabs(t[1]) < 1e-6 && fabs(t[2]) < 1e-6);
    TASK_CHECK(fabs(b[0]) < 1e-6 && fabs(b[1] - 1) < 1e-6 && fabs(b[2]) < 1e-6);
    TASK_CHECK(par_shapes_compute_tangents(m));
    TASK_CHECK(m->npoints == 4);
    for (i = 0; i < 6; i++) {
        TASK_CHECK(m->triangles[i] == TR[i]);
    }
    for (i = 0; i < 4; i++) {
        TASK_CHECK(tangent_is(m, i, 1, 0, 0, 1));
    }
    par_shapes_free_mesh(m);
    return 0;
}

static int case_fallback_frames(void)
{
    // A vertex referenced by no contributing face gets the axis fallback.
    float P[12] = {0,0,0, 1,0,0, 0,1,0, 5,5,5};
    float N[12] = {0,0,1, 0,0,1, 0,0,1, 0,0,1};
    float UV[8] = {0,0, 1,0, 0,1, 0.25f,0.75f};
    PAR_SHAPES_T TR[3] = {0, 1, 2};
    par_shapes_mesh* m = make_mesh(4, 1, P, N, UV, TR);
    TASK_CHECK(par_shapes_compute_tangents(m));
    TASK_CHECK(m->npoints == 4);
    TASK_CHECK(tangent_is(m, 3, 1, 0, 0, 1));
    par_shapes_free_mesh(m);

    // Two faces whose same-class contributions cancel exactly also fall
    // back to the axis rule with w = +1.
    {
        float P2[15] = {0,0,0, 1,0,0, 0,1,0, 1,0,0, 0,1,0};
        float N2[15] = {0,0,1, 0,0,1, 0,0,1, 0,0,1, 0,0,1};
        float UV2[10] = {0,0, 1,0, 0,1, -1,0, 0,-1};
        PAR_SHAPES_T TR2[6] = {0, 1, 2, 0, 3, 4};
        m = make_mesh(5, 2, P2, N2, UV2, TR2);
        TASK_CHECK(par_shapes_compute_tangents(m));
        TASK_CHECK(m->npoints == 5);
        TASK_CHECK(tangent_is(m, 0, 1, 0, 0, 1));
        TASK_CHECK(tangent_is(m, 1, 1, 0, 0, 1));
        TASK_CHECK(tangent_is(m, 3, -1, 0, 0, 1));
        TASK_CHECK(tangent_is(m, 4, -1, 0, 0, 1));
        par_shapes_free_mesh(m);
    }
    return 0;
}

static int case_periodic_uv_copies(void)
{
    // Seam copies share a position but keep their own UVs; they must not
    // be merged, and each copy's frame must follow from the faces that
    // reference it (checked independently from triangle derivatives).
    par_shapes_mesh* m = par_shapes_create_torus(12, 8, 0.35f);
    int a, b, v, pairs = 0, good = 1;
    TASK_CHECK(m && m->tangents);
    TASK_CHECK(frames_valid(m));
    for (a = 0; a < m->npoints; a++) {
        for (b = a + 1; b < m->npoints; b++) {
            float const* pa = m->points + 3 * a;
            float const* pb = m->points + 3 * b;
            float const* ua = m->tcoords + 2 * a;
            float const* ub = m->tcoords + 2 * b;
            float d2 = (pa[0] - pb[0]) * (pa[0] - pb[0]) +
                (pa[1] - pb[1]) * (pa[1] - pb[1]) +
                (pa[2] - pb[2]) * (pa[2] - pb[2]);
            if (d2 < 1e-10f && (fabsf(ua[0] - ub[0]) > 0.9f ||
                    fabsf(ua[1] - ub[1]) > 0.9f)) {
                pairs++;
                TASK_CHECK(m->tangents[4 * a + 3] == m->tangents[4 * b + 3]);
            }
        }
    }
    TASK_CHECK(pairs >= 12);
    for (v = 0; v < m->npoints; v++) {
        good = good && vertex_frame_matches(m, v, 1e-4f);
    }
    TASK_CHECK(good);
    par_shapes_free_mesh(m);
    return 0;
}

static int case_sphere_poles(void)
{
    // Pole faces collapse to zero area and do not contribute; pole frames
    // are checked independently from the surviving triangle derivatives.
    par_shapes_mesh* m = par_shapes_create_parametric_sphere(16, 10);
    int v, poles = 0, fallbacks = 0, good = 1;
    TASK_CHECK(m && m->tangents);
    TASK_CHECK(frames_valid(m));
    for (v = 0; v < m->npoints; v++) {
        float const* pv = m->points + 3 * v;
        if (fabsf(pv[2]) < 0.999f) {
            continue;
        }
        poles++;
        if (count_contributing_faces(m, v) == 0) {
            fallbacks++;
            TASK_CHECK(m->tangents[4 * v + 3] == 1.0f);
        }
        good = good && vertex_frame_matches(m, v, 1e-4f);
    }
    TASK_CHECK(good);
    TASK_CHECK(poles == 2 * (16 + 1));
    TASK_CHECK(fallbacks == 2);
    par_shapes_free_mesh(m);
    return 0;
}

static int case_nonunit_normals(void)
{
    // Non-unit normals are allowed: their direction drives the frame and
    // the stored values are left untouched.
    float P[12] = {0,0,0, 1,0,0, 1,1,0, 0,1,0};
    float N[12] = {0,0,3, 0,0,3, 0,0,3, 0,0,3};
    float UV[8] = {0,0, 1,0, 1,1, 0,1};
    PAR_SHAPES_T TR[6] = {0, 1, 2, 0, 2, 3};
    par_shapes_mesh* m = make_mesh(4, 2, P, N, UV, TR);
    int i;
    TASK_CHECK(par_shapes_compute_tangents(m));
    TASK_CHECK(m->npoints == 4);
    for (i = 0; i < 4; i++) {
        TASK_CHECK(m->normals[3 * i + 2] == 3.0f);
        TASK_CHECK(tangent_is(m, i, 1, 0, 0, 1));
    }
    par_shapes_free_mesh(m);
    return 0;
}

static int case_recompute_twice(void)
{
    par_shapes_mesh* m = par_shapes_create_torus(10, 6, 0.3f);
    int np;
    float* snapshot;
    TASK_CHECK(m && m->tangents);
    np = m->npoints;
    snapshot = malloc(sizeof(float) * 4 * np);
    memcpy(snapshot, m->tangents, sizeof(float) * 4 * np);
    TASK_CHECK(par_shapes_compute_tangents(m));
    TASK_CHECK(m->npoints == np);
    TASK_CHECK(memcmp(snapshot, m->tangents, sizeof(float) * 4 * np) == 0);
    par_shapes_free_mesh(m);
    return 0;
}

// ---------------------------------------------------------------------
// records

static int case_clone_records(void)
{
    par_shapes_mesh* src = par_shapes_create_torus(8, 6, 0.3f);
    par_shapes_mesh* big = par_shapes_create_plane(20, 20);
    par_shapes_mesh* tgt;
    par_shapes_mesh* bare;
    float keep;
    TASK_CHECK(src && src->tangents);

    // Reuse a target that already has larger buffers and old attributes.
    tgt = par_shapes_clone(big, 0);
    TASK_CHECK(tgt && tgt->tangents);
    tgt = par_shapes_clone(src, tgt);
    TASK_CHECK(tgt->npoints == src->npoints &&
        tgt->ntriangles == src->ntriangles);
    TASK_CHECK(tgt->normals && tgt->tcoords && tgt->tangents);
    TASK_CHECK(memcmp(tgt->points, src->points,
        sizeof(float) * 3 * src->npoints) == 0);
    TASK_CHECK(memcmp(tgt->tangents, src->tangents,
        sizeof(float) * 4 * src->npoints) == 0);

    // Source and copy do not pollute each other.
    keep = src->tangents[0];
    tgt->tangents[0] += 100.0f;
    TASK_CHECK(src->tangents[0] == keep);
    keep = tgt->points[0];
    src->points[0] += 100.0f;
    TASK_CHECK(tgt->points[0] == keep);
    src->points[0] -= 100.0f;

    // Self-clone is a no-op.
    {
        float* tp = src->tangents;
        float* pp = src->points;
        TASK_CHECK(par_shapes_clone(src, src) == src);
        TASK_CHECK(src->tangents == tp && src->points == pp);
    }

    // Cloning a mesh that lacks optional streams clears them on the target.
    bare = par_shapes_create_cube();
    tgt = par_shapes_clone(bare, tgt);
    TASK_CHECK(tgt->npoints == bare->npoints);
    TASK_CHECK(!tgt->normals && !tgt->tcoords && !tgt->tangents);
    par_shapes_free_mesh(bare);
    par_shapes_free_mesh(big);
    par_shapes_free_mesh(src);
    par_shapes_free_mesh(tgt);
    return 0;
}

static int case_merge_records(void)
{
    par_shapes_mesh* a = par_shapes_create_plane(2, 2);
    par_shapes_mesh* b = par_shapes_create_plane(3, 2);
    int an = a->npoints, bn = b->npoints;
    int at = a->ntriangles, bt = b->ntriangles;
    float* atan = malloc(sizeof(float) * 4 * an);
    float* btan = malloc(sizeof(float) * 4 * bn);
    PAR_SHAPES_T bfirst;
    memcpy(atan, a->tangents, sizeof(float) * 4 * an);
    memcpy(btan, b->tangents, sizeof(float) * 4 * bn);
    bfirst = b->triangles[0];

    // Both sides fully attributed: streams concatenate, indices offset.
    par_shapes_merge(a, b);
    TASK_CHECK(a->npoints == an + bn && a->ntriangles == at + bt);
    TASK_CHECK(a->tangents && a->normals && a->tcoords);
    TASK_CHECK(memcmp(a->tangents, atan, sizeof(float) * 4 * an) == 0);
    TASK_CHECK(memcmp(a->tangents + 4 * an, btan, sizeof(float) * 4 * bn) == 0);
    TASK_CHECK(a->triangles[3 * at] == bfirst + an);
    // src is unchanged.
    TASK_CHECK(b->npoints == bn && b->ntriangles == bt);
    TASK_CHECK(memcmp(b->tangents, btan, sizeof(float) * 4 * bn) == 0);
    par_shapes_free_mesh(a);
    par_shapes_free_mesh(b);

    // Missing tangents on one side: tangents drop, N/UV survive.
    a = par_shapes_create_plane(2, 2);
    b = par_shapes_create_plane(2, 2);
    b->tangents = 0;
    par_shapes_merge(a, b);
    TASK_CHECK(a->tangents == 0);
    TASK_CHECK(a->normals && a->tcoords);
    par_shapes_free_mesh(a);
    par_shapes_free_mesh(b);

    // Missing normals on one side: normals and tangents both drop.
    a = par_shapes_create_plane(2, 2);
    b = par_shapes_create_plane(2, 2);
    b->normals = 0;
    par_shapes_merge(a, b);
    TASK_CHECK(!a->normals && !a->tangents && a->tcoords);
    par_shapes_free_mesh(a);
    par_shapes_free_mesh(b);

    // Empty mesh is the merge identity in both directions.
    a = par_shapes_create_empty();
    b = par_shapes_create_plane(2, 2);
    par_shapes_merge(a, b);
    TASK_CHECK(a->npoints == b->npoints && a->ntriangles == b->ntriangles);
    TASK_CHECK(a->tangents && a->normals && a->tcoords);
    TASK_CHECK(memcmp(a->tangents, b->tangents,
        sizeof(float) * 4 * b->npoints) == 0);
    par_shapes_free_mesh(a);
    a = par_shapes_create_empty();
    an = b->npoints;
    par_shapes_merge(b, a);
    TASK_CHECK(b->npoints == an && b->tangents);
    par_shapes_free_mesh(a);
    par_shapes_free_mesh(b);
    return 0;
}

static int case_unweld_records(void)
{
    float P[12] = {0,0,0, 1,0,0, 1,1,0, 0,1,0};
    float N[12] = {0,0,1, 0,0,1, 0,0,1, 0,0,1};
    float UV[8] = {0,0, 1,0, 1,1, 0,1};
    PAR_SHAPES_T TR[6] = {0, 1, 2, 0, 2, 3};
    par_shapes_mesh* m = make_mesh(4, 2, P, N, UV, TR);
    float* sp;
    float* sn;
    float* su;
    float* st;
    int i;
    TASK_CHECK(par_shapes_compute_tangents(m));
    sp = malloc(sizeof(P));
    sn = malloc(sizeof(N));
    su = malloc(sizeof(UV));
    st = malloc(sizeof(float) * 16);
    memcpy(sp, m->points, sizeof(P));
    memcpy(sn, m->normals, sizeof(N));
    memcpy(su, m->tcoords, sizeof(UV));
    memcpy(st, m->tangents, sizeof(float) * 16);

    // Vertex order after unwelding comes from the pre-call indices.
    par_shapes_unweld(m, true);
    TASK_CHECK(m->npoints == 6);
    for (i = 0; i < 6; i++) {
        int src = TR[i];
        TASK_CHECK(memcmp(m->points + 3 * i, sp + 3 * src,
            sizeof(float) * 3) == 0);
        TASK_CHECK(memcmp(m->normals + 3 * i, sn + 3 * src,
            sizeof(float) * 3) == 0);
        TASK_CHECK(memcmp(m->tcoords + 2 * i, su + 2 * src,
            sizeof(float) * 2) == 0);
        TASK_CHECK(memcmp(m->tangents + 4 * i, st + 4 * src,
            sizeof(float) * 4) == 0);
        TASK_CHECK(m->triangles[i] == i);
    }
    par_shapes_free_mesh(m);

    // create_indices=false keeps the old index array untouched while the
    // attribute streams still expand per corner.
    m = make_mesh(4, 2, P, N, UV, TR);
    TASK_CHECK(par_shapes_compute_tangents(m));
    par_shapes_unweld(m, false);
    TASK_CHECK(m->npoints == 6);
    TASK_CHECK(memcmp(m->triangles, TR, sizeof(TR)) == 0);
    TASK_CHECK(memcmp(m->tangents + 4 * 3, st + 4 * TR[3],
        sizeof(float) * 4) == 0);
    TASK_CHECK(memcmp(m->points + 3 * 5, sp + 3 * TR[5],
        sizeof(float) * 3) == 0);
    par_shapes_free_mesh(m);
    return 0;
}

// ---------------------------------------------------------------------
// transforms

static int case_rotate_translate(void)
{
    par_shapes_mesh* m = par_shapes_create_torus(12, 8, 0.35f);
    float axis[3] = {0.2672612f, 0.5345225f, 0.8017837f};
    int n, i, good;
    float *P, *N, *T, *N2, *T2;
    TASK_CHECK(m && m->tangents);
    n = m->npoints;
    P = malloc(sizeof(float) * 3 * n);
    N = malloc(sizeof(float) * 3 * n);
    T = malloc(sizeof(float) * 4 * n);
    memcpy(P, m->points, sizeof(float) * 3 * n);
    memcpy(N, m->normals, sizeof(float) * 3 * n);
    memcpy(T, m->tangents, sizeof(float) * 4 * n);
    par_shapes_rotate(m, 0.9f, axis);
    good = 1;
    for (i = 0; i < n; i++) {
        float e[3];
        rot3(axis, 0.9f, P + 3 * i, e);
        good = good && close3(m->points + 3 * i, e, 1e-4f);
        rot3(axis, 0.9f, N + 3 * i, e);
        good = good && close3(m->normals + 3 * i, e, 1e-4f);
        rot3(axis, 0.9f, T + 4 * i, e);
        good = good && close3(m->tangents + 4 * i, e, 1e-4f);
        good = good && m->tangents[4 * i + 3] == T[4 * i + 3];
    }
    TASK_CHECK(good);
    TASK_CHECK(frames_valid(m));

    // Translation moves positions only; N/T/w are kept verbatim.
    N2 = malloc(sizeof(float) * 3 * n);
    T2 = malloc(sizeof(float) * 4 * n);
    memcpy(N2, m->normals, sizeof(float) * 3 * n);
    memcpy(T2, m->tangents, sizeof(float) * 4 * n);
    par_shapes_translate(m, 3.0f, -2.0f, 5.0f);
    TASK_CHECK(memcmp(N2, m->normals, sizeof(float) * 3 * n) == 0);
    TASK_CHECK(memcmp(T2, m->tangents, sizeof(float) * 4 * n) == 0);
    good = 1;
    for (i = 0; i < n; i++) {
        float e[3];
        rot3(axis, 0.9f, P + 3 * i, e);
        e[0] += 3.0f;
        e[1] += -2.0f;
        e[2] += 5.0f;
        good = good && close3(m->points + 3 * i, e, 1e-4f);
    }
    TASK_CHECK(good);
    par_shapes_free_mesh(m);

    // Streams that are absent must be tolerated by the transforms.
    m = par_shapes_create_cube();
    par_shapes_rotate(m, 0.3f, axis);
    par_shapes_scale(m, 2.0f, 3.0f, -1.0f);
    par_shapes_translate(m, 1.0f, 1.0f, 1.0f);
    TASK_CHECK(m->tangents == 0);
    par_shapes_free_mesh(m);
    return 0;
}

static int case_nonuniform_reflect_scale(void)
{
    par_shapes_mesh* m = par_shapes_create_torus(12, 8, 0.35f);
    int n, i, good;
    float* N;
    float* T;
    TASK_CHECK(m && m->tangents);
    n = m->npoints;
    N = malloc(sizeof(float) * 3 * n);
    T = malloc(sizeof(float) * 4 * n);
    memcpy(N, m->normals, sizeof(float) * 3 * n);
    memcpy(T, m->tangents, sizeof(float) * 4 * n);

    // Non-uniform scale with a reflection: N uses the inverse-transpose,
    // T uses the raw scale followed by re-orthogonalization, w flips.
    par_shapes_scale(m, 2.0f, 0.5f, -1.0f);
    TASK_CHECK(m->tangents);
    good = 1;
    for (i = 0; i < n; i++) {
        float en[3] = {N[3 * i] / 2.0f, N[3 * i + 1] / 0.5f,
            N[3 * i + 2] / -1.0f};
        float et[3] = {T[4 * i] * 2.0f, T[4 * i + 1] * 0.5f,
            T[4 * i + 2] * -1.0f};
        float nl = vlen3(en);
        float d;
        en[0] /= nl;
        en[1] /= nl;
        en[2] /= nl;
        d = vdot3(et, en);
        et[0] -= d * en[0];
        et[1] -= d * en[1];
        et[2] -= d * en[2];
        nl = vlen3(et);
        et[0] /= nl;
        et[1] /= nl;
        et[2] /= nl;
        good = good && close3(m->normals + 3 * i, en, 1e-4f);
        good = good && close3(m->tangents + 4 * i, et, 1e-4f);
        good = good && m->tangents[4 * i + 3] == -T[4 * i + 3];
    }
    TASK_CHECK(good);
    TASK_CHECK(frames_valid(m));
    par_shapes_free_mesh(m);

    // Uniform negative scale: normals keep the historical behavior, the
    // tangent flips direction and w flips sign.
    m = par_shapes_create_plane(2, 2);
    n = m->npoints;
    N = malloc(sizeof(float) * 3 * n);
    T = malloc(sizeof(float) * 4 * n);
    memcpy(N, m->normals, sizeof(float) * 3 * n);
    memcpy(T, m->tangents, sizeof(float) * 4 * n);
    par_shapes_scale(m, -3.0f, -3.0f, -3.0f);
    TASK_CHECK(m->tangents);
    good = 1;
    for (i = 0; i < n; i++) {
        float et[3] = {-T[4 * i], -T[4 * i + 1], -T[4 * i + 2]};
        good = good && close3(m->normals + 3 * i, N + 3 * i, 1e-6f);
        good = good && close3(m->tangents + 4 * i, et, 1e-5f);
        good = good && m->tangents[4 * i + 3] == -T[4 * i + 3];
    }
    TASK_CHECK(good);
    par_shapes_free_mesh(m);
    return 0;
}

static int case_pipeline_chain(void)
{
    par_shapes_mesh* p1 = par_shapes_create_plane(2, 2);
    par_shapes_mesh* p2 = par_shapes_create_plane(3, 1);
    par_shapes_mesh* big = par_shapes_create_torus(12, 8, 0.35f);
    par_shapes_mesh* combo;
    float axis[3] = {0, 0, 1};
    float *P, *N, *U, *T;
    int n, i, good;
    TASK_CHECK(p1 && p2 && big && p1->tangents && p2->tangents);

    // generate -> clone (target reuse) -> merge -> unweld.
    combo = par_shapes_clone(big, 0);
    combo = par_shapes_clone(p1, combo);
    TASK_CHECK(combo->npoints == p1->npoints && combo->tangents);
    TASK_CHECK(memcmp(combo->tangents, p1->tangents,
        sizeof(float) * 4 * p1->npoints) == 0);
    par_shapes_merge(combo, p2);
    TASK_CHECK(combo->npoints == p1->npoints + p2->npoints);
    TASK_CHECK(combo->tangents && combo->normals && combo->tcoords);
    par_shapes_unweld(combo, true);
    TASK_CHECK(combo->npoints == combo->ntriangles * 3);
    TASK_CHECK(combo->tangents && combo->normals && combo->tcoords);

    // Snapshot the per-corner streams, then rotate and apply a
    // non-uniform reflecting scale.
    n = combo->npoints;
    P = malloc(sizeof(float) * 3 * n);
    N = malloc(sizeof(float) * 3 * n);
    U = malloc(sizeof(float) * 2 * n);
    T = malloc(sizeof(float) * 4 * n);
    memcpy(P, combo->points, sizeof(float) * 3 * n);
    memcpy(N, combo->normals, sizeof(float) * 3 * n);
    memcpy(U, combo->tcoords, sizeof(float) * 2 * n);
    memcpy(T, combo->tangents, sizeof(float) * 4 * n);
    par_shapes_rotate(combo, 0.5f, axis);
    par_shapes_scale(combo, -2.0f, 3.0f, 0.5f);
    TASK_CHECK(combo->tangents && combo->npoints == n);
    good = 1;
    for (i = 0; i < n; i++) {
        float rp[3], rn[3], rt[3], en[3], et[3], d, nl;
        rot3(axis, 0.5f, P + 3 * i, rp);
        rp[0] *= -2.0f;
        rp[1] *= 3.0f;
        rp[2] *= 0.5f;
        rot3(axis, 0.5f, N + 3 * i, rn);
        en[0] = rn[0] / -2.0f;
        en[1] = rn[1] / 3.0f;
        en[2] = rn[2] / 0.5f;
        nl = vlen3(en);
        en[0] /= nl;
        en[1] /= nl;
        en[2] /= nl;
        rot3(axis, 0.5f, T + 4 * i, rt);
        rt[0] *= -2.0f;
        rt[1] *= 3.0f;
        rt[2] *= 0.5f;
        d = vdot3(rt, en);
        et[0] = rt[0] - d * en[0];
        et[1] = rt[1] - d * en[1];
        et[2] = rt[2] - d * en[2];
        nl = vlen3(et);
        et[0] /= nl;
        et[1] /= nl;
        et[2] /= nl;
        good = good && close3(combo->points + 3 * i, rp, 1e-4f);
        good = good && close3(combo->normals + 3 * i, en, 1e-4f);
        good = good && close3(combo->tangents + 4 * i, et, 1e-4f);
        good = good && combo->tangents[4 * i + 3] == -T[4 * i + 3];
        good = good && memcmp(combo->tcoords + 2 * i, U + 2 * i,
            sizeof(float) * 2) == 0;
    }
    TASK_CHECK(good);
    TASK_CHECK(frames_valid(combo));

    // The sources were not polluted by clone or merge.
    TASK_CHECK(p1->npoints == 9 && p1->tangents);
    TASK_CHECK(p2->npoints == 8 && p2->tangents);
    TASK_CHECK(tangent_is(p1, 0, 1, 0, 0, 1));
    par_shapes_free_mesh(combo);
    par_shapes_free_mesh(big);
    par_shapes_free_mesh(p1);
    par_shapes_free_mesh(p2);
    return 0;
}

// ---------------------------------------------------------------------
// invalidation

static int case_normals_recompute_invalidation(void)
{
    par_shapes_mesh* m = par_shapes_create_plane(3, 2);
    int i;
    TASK_CHECK(m && m->tangents);
    par_shapes_compute_normals(m);
    TASK_CHECK(m->tangents == 0);
    // Regeneration after invalidation works on the final geometry.
    TASK_CHECK(par_shapes_compute_tangents(m));
    TASK_CHECK(m->tangents && frames_valid(m));
    for (i = 0; i < m->npoints; i++) {
        TASK_CHECK(tangent_is(m, i, 1, 0, 0, 1));
    }
    par_shapes_free_mesh(m);
    return 0;
}

static int case_weld_and_degenerate_invalidation(void)
{
    par_shapes_mesh* m = par_shapes_create_plane(3, 3);
    par_shapes_mesh* w = par_shapes_weld(m, 0.001f, 0);
    int nt;
    TASK_CHECK(w && !w->normals && !w->tcoords && !w->tangents);
    // The source mesh keeps its streams.
    TASK_CHECK(m->tangents && m->normals && m->tcoords);
    par_shapes_free_mesh(w);

    // remove_degenerate that removes nothing keeps tangents.
    nt = m->ntriangles;
    par_shapes_remove_degenerate(m, 0.0f);
    TASK_CHECK(m->ntriangles == nt && m->tangents);
    par_shapes_free_mesh(m);

    // Actual face removal invalidates the tangent stream.
    {
        float P[15] = {0,0,0, 1,0,0, 1,1,0, 0,1,0, 2,2,2};
        float N[15] = {0,0,1, 0,0,1, 0,0,1, 0,0,1, 0,0,1};
        float UV[10] = {0,0, 1,0, 1,1, 0,1, 0,0};
        PAR_SHAPES_T TR[9] = {0, 1, 2, 0, 2, 3, 1, 1, 2};
        m = make_mesh(5, 3, P, N, UV, TR);
        TASK_CHECK(par_shapes_compute_tangents(m));
        par_shapes_remove_degenerate(m, 0.01f);
        TASK_CHECK(m->ntriangles == 2);
        TASK_CHECK(m->tangents == 0);
        par_shapes_free_mesh(m);
    }
    return 0;
}

static int case_singular_scale_invalidation(void)
{
    par_shapes_mesh* m = par_shapes_create_cone(8, 3);
    int i, good = 1;
    TASK_CHECK(m && m->tangents);
    par_shapes_scale(m, 1.0f, 1.0f, 0.0f);
    TASK_CHECK(m->tangents == 0);
    // The historical normal-collapse behavior is preserved.
    TASK_CHECK(m->normals);
    for (i = 0; i < m->npoints; i++) {
        float const* n = m->normals + 3 * i;
        good = good && n[0] == 0.0f && n[1] == 0.0f && n[2] == 1.0f;
    }
    TASK_CHECK(good);
    par_shapes_free_mesh(m);
    return 0;
}

static int case_bad_inputs(void)
{
    float P[12] = {0,0,0, 1,0,0, 1,1,0, 0,1,0};
    float N[12] = {0,0,1, 0,0,1, 0,0,1, 0,0,1};
    float UV[8] = {0,0, 1,0, 1,1, 0,1};
    PAR_SHAPES_T TR[6] = {0, 1, 2, 0, 2, 3};
    par_shapes_mesh* m;
    par_shapes_mesh* e;
    float* saved;
    TASK_CHECK(!par_shapes_compute_tangents(0));
    e = par_shapes_create_empty();
    TASK_CHECK(!par_shapes_compute_tangents(e));
    par_shapes_free_mesh(e);

    m = make_mesh(4, 2, P, N, UV, TR);
    saved = m->normals;
    m->normals = 0;
    TASK_CHECK(!par_shapes_compute_tangents(m));
    m->normals = saved;
    saved = m->tcoords;
    m->tcoords = 0;
    TASK_CHECK(!par_shapes_compute_tangents(m));
    m->tcoords = saved;
    saved = m->points;
    m->points = 0;
    TASK_CHECK(!par_shapes_compute_tangents(m));
    m->points = saved;
    saved = (float*) m->triangles;
    m->triangles = 0;
    TASK_CHECK(!par_shapes_compute_tangents(m));
    m->triangles = (PAR_SHAPES_T*) saved;

    // Non-finite attribute.
    m->points[0] = NAN;
    TASK_CHECK(!par_shapes_compute_tangents(m));
    m->points[0] = 0.0f;

    // Zero-length normal.
    m->normals[0] = m->normals[1] = m->normals[2] = 0.0f;
    TASK_CHECK(!par_shapes_compute_tangents(m));
    m->normals[2] = 1.0f;

    // Out-of-range index.
    m->triangles[0] = 9;
    TASK_CHECK(!par_shapes_compute_tangents(m));
    m->triangles[0] = 0;

    // The mesh survived every rejection untouched and still computes.
    TASK_CHECK(m->tangents == 0);
    TASK_CHECK(par_shapes_compute_tangents(m));
    TASK_CHECK(m->tangents && tangent_is(m, 0, 1, 0, 0, 1));
    par_shapes_free_mesh(m);
    return 0;
}

static int case_alloc_failure_injection(void)
{
    par_shapes_mesh* m;
    float *sp, *sn, *su, *st;
    float *pp, *pn, *pu, *pt;
    PAR_SHAPES_T* si;
    PAR_SHAPES_T* pi;
    int np, nt, failures = 0;
    long k;

    // The interposed allocator must be in effect.
    test_alloc_budget = 0;
    TASK_CHECK(malloc(16) == 0);
    test_alloc_budget = -1;

    m = par_shapes_create_plane(3, 3);
    TASK_CHECK(m && m->tangents);
    np = m->npoints;
    nt = m->ntriangles;
    pp = m->points;
    pn = m->normals;
    pu = m->tcoords;
    pt = m->tangents;
    pi = m->triangles;
    sp = malloc(sizeof(float) * 3 * np);
    sn = malloc(sizeof(float) * 3 * np);
    su = malloc(sizeof(float) * 2 * np);
    st = malloc(sizeof(float) * 4 * np);
    si = malloc(sizeof(PAR_SHAPES_T) * 3 * nt);
    memcpy(sp, pp, sizeof(float) * 3 * np);
    memcpy(sn, pn, sizeof(float) * 3 * np);
    memcpy(su, pu, sizeof(float) * 2 * np);
    memcpy(st, pt, sizeof(float) * 4 * np);
    memcpy(si, pi, sizeof(PAR_SHAPES_T) * 3 * nt);

    // Fail the k-th allocation in turn; every failure must leave the mesh
    // with its original pointers and contents.
    for (k = 0; k < 64; k++) {
        bool ok;
        test_alloc_budget = k;
        ok = par_shapes_compute_tangents(m);
        test_alloc_budget = -1;
        if (ok) {
            break;
        }
        failures++;
        TASK_CHECK(m->points == pp && m->normals == pn &&
            m->tcoords == pu && m->tangents == pt && m->triangles == pi);
        TASK_CHECK(m->npoints == np && m->ntriangles == nt);
        TASK_CHECK(memcmp(m->points, sp, sizeof(float) * 3 * np) == 0);
        TASK_CHECK(memcmp(m->normals, sn, sizeof(float) * 3 * np) == 0);
        TASK_CHECK(memcmp(m->tcoords, su, sizeof(float) * 2 * np) == 0);
        TASK_CHECK(memcmp(m->tangents, st, sizeof(float) * 4 * np) == 0);
        TASK_CHECK(memcmp(m->triangles, si,
            sizeof(PAR_SHAPES_T) * 3 * nt) == 0);
    }
    TASK_CHECK(failures >= 3);
    TASK_CHECK(m->npoints == np);
    TASK_CHECK(frames_valid(m));
    par_shapes_free_mesh(m);
    return 0;
}

static int case_capacity_overflow(void)
{
    enum { NP = 65536 };
    par_shapes_mesh* m = calloc(1, sizeof(par_shapes_mesh));
    float* p = malloc(sizeof(float) * 3 * NP);
    float* n = malloc(sizeof(float) * 3 * NP);
    float* uv = malloc(sizeof(float) * 2 * NP);
    PAR_SHAPES_T* tr = malloc(sizeof(PAR_SHAPES_T) * 6);
    int i;
    TASK_CHECK(m && p && n && uv && tr);
    for (i = 0; i < NP; i++) {
        p[3 * i + 0] = 0.0f;
        p[3 * i + 1] = 0.0f;
        p[3 * i + 2] = 0.0f;
        n[3 * i + 0] = 0.0f;
        n[3 * i + 1] = 0.0f;
        n[3 * i + 2] = 1.0f;
        uv[2 * i + 0] = 0.0f;
        uv[2 * i + 1] = 0.0f;
    }
    // A mirrored two-face fan at vertex 0 forces one appended copy, which
    // pushes the point count past what 16-bit indices can address.
    p[3] = 1.0f;
    p[7] = 1.0f;
    p[9] = -1.0f;
    p[13] = 1.0f;
    uv[2] = 1.0f;
    uv[5] = 1.0f;
    uv[6] = 1.0f;
    uv[9] = 1.0f;
    tr[0] = 0;
    tr[1] = 1;
    tr[2] = 2;
    tr[3] = 0;
    tr[4] = 3;
    tr[5] = 4;
    m->points = p;
    m->normals = n;
    m->tcoords = uv;
    m->triangles = tr;
    m->npoints = NP;
    m->ntriangles = 2;
    if (sizeof(PAR_SHAPES_T) == 2) {
        TASK_CHECK(!par_shapes_compute_tangents(m));
        TASK_CHECK(m->npoints == NP && m->points == p &&
            m->tangents == 0);
    } else {
        TASK_CHECK(par_shapes_compute_tangents(m));
        TASK_CHECK(m->npoints == NP + 1);
        TASK_CHECK(tangent_is(m, 0, 1, 0, 0, 1));
        TASK_CHECK(tangent_is(m, NP, -1, 0, 0, -1));
    }
    par_shapes_free_mesh(m);
    return 0;
}

// ---------------------------------------------------------------------

const struct task_case task_cases[] = {
    {"generation", "primitives_have_tangents", case_primitives_have_tangents},
    {"generation", "mirrored_uv_split", case_mirrored_uv_split},
    {"generation", "shared_quad_no_split", case_shared_quad_no_split},
    {"generation", "fallback_frames", case_fallback_frames},
    {"generation", "periodic_uv_copies", case_periodic_uv_copies},
    {"generation", "sphere_poles", case_sphere_poles},
    {"generation", "nonunit_normals", case_nonunit_normals},
    {"generation", "recompute_twice", case_recompute_twice},
    {"records", "clone_records", case_clone_records},
    {"records", "merge_records", case_merge_records},
    {"records", "unweld_records", case_unweld_records},
    {"transforms", "rotate_translate", case_rotate_translate},
    {"transforms", "nonuniform_reflect_scale", case_nonuniform_reflect_scale},
    {"transforms", "pipeline_chain", case_pipeline_chain},
    {"invalidation", "normals_recompute", case_normals_recompute_invalidation},
    {"invalidation", "weld_and_degenerate",
        case_weld_and_degenerate_invalidation},
    {"invalidation", "singular_scale", case_singular_scale_invalidation},
    {"invalidation", "bad_inputs", case_bad_inputs},
    {"invalidation", "alloc_failure_injection",
        case_alloc_failure_injection},
    {"invalidation", "capacity_overflow", case_capacity_overflow},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
