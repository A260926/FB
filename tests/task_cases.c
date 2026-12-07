/*
 * tests/task_cases.c - normal / interaction / failure assertions for the
 * KHR_animation_pointer property plan (tinygltf_animation_properties.h).
 *
 * Every case loads a REAL glTF document through
 * tg3_property_plan_create() (the shipped fixtures/property.gltf or the
 * generated self-contained data-URI documents in task_fixtures_data.h) and
 * checks sampled uniforms / projection matrices / projected points against
 * independently computed scalar references.
 *
 * Linked with task_support/driver.c which provides main() and task_check().
 */

#include "task_fixtures_data.h"
#include "../task_support/check.h"
#include "../tinygltf_animation_properties.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DBL_TOL 1e-6
#define DBL_TOL_F32 2e-6

static int nearly(double a, double b, double tol) {
    return fabs(a - b) <= tol;
}

static unsigned char *read_file_candidates(const char *rel, size_t *out_n) {
    const char *paths[3];
    char alt[512];
    FILE *f;
    long n;
    unsigned char *buf;
    paths[0] = rel;
    snprintf(alt, sizeof(alt), "../%s", rel);
    paths[1] = alt;
    paths[2] = NULL;
    for (int i = 0; paths[i]; ++i) {
        f = fopen(paths[i], "rb");
        if (!f) continue;
        if (fseek(f, 0, SEEK_END) != 0) { fclose(f); continue; }
        n = ftell(f);
        if (n < 0) { fclose(f); continue; }
        rewind(f);
        buf = (unsigned char *)malloc((size_t)n + 1);
        if (!buf) { fclose(f); return NULL; }
        if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
            free(buf); fclose(f); return NULL;
        }
        fclose(f);
        buf[n] = 0;
        *out_n = (size_t)n;
        return buf;
    }
    return NULL;
}

static tg3_property_plan *plan_from_json(const char *json, tg3_error_stack *e) {
    tg3_property_plan *p = NULL;
    tg3_error_code r = tg3_property_plan_create(
        (const uint8_t *)json, strlen(json), NULL, &p, e);
    if (r != TG3_OK || !p) {
        fprintf(stderr, "plan create failed r=%d errs=%u\n", (int)r,
                e ? tg3_errors_count(e) : 0u);
        return NULL;
    }
    return p;
}

static tg3_property_frame make_frame(tg3_property_plan *p) {
    tg3_property_frame f;
    memset(&f, 0, sizeof(f));
    if (tg3_property_frame_init(p, &f) != TG3_OK) {
        fprintf(stderr, "frame init failed\n");
        memset(&f, 0, sizeof(f));
    }
    return f;
}

/* ---- test-side independent reference for the CURVES color clip ---------- */

/* Key normalized RGBA values encoded by the generator for TASK_FIX_CURVES
 * clip 0 (UBYTE normalized VEC4, times [0,1,2], LINEAR). */
static const double REF_COLOR_KEYS[3][4] = {
    {1.0,        0.0,        0.0,        1.0}, /* (255,0,0,255)   */
    {128.0/255,  64.0/255,   32.0/255,   1.0}, /* (128,64,32,255) */
    {1.0,        1.0,        1.0,        1.0}, /* (255,255,255)   */
};

static void ref_color(double t, double out[4]) {
    uint32_t k, c;
    if (t <= 0.0) {
        for (c = 0; c < 4; ++c) out[c] = REF_COLOR_KEYS[0][c];
        return;
    }
    if (t >= 2.0) {
        for (c = 0; c < 4; ++c) out[c] = REF_COLOR_KEYS[2][c];
        return;
    }
    if (t < 1.0) {
        double u = t; /* segment [0,1], dt=1 */
        for (c = 0; c < 4; ++c)
            out[c] = REF_COLOR_KEYS[0][c] +
                     (REF_COLOR_KEYS[1][c] - REF_COLOR_KEYS[0][c]) * u;
        return;
    }
    {
        double u = t - 1.0; /* segment [1,2], dt=1 */
        for (c = 0; c < 4; ++c)
            out[c] = REF_COLOR_KEYS[1][c] +
                     (REF_COLOR_KEYS[2][c] - REF_COLOR_KEYS[1][c]) * u;
    }
    (void)k;
}

/* Column-major P * (x,y,z,1), returns the clipped/ndc-ish components. */
static void project_point(const double m[16], double x, double y, double z,
                          double ndc[3]) {
    double cx = m[0]*x + m[4]*y + m[8]*z  + m[12];
    double cy = m[1]*x + m[5]*y + m[9]*z  + m[13];
    double cz = m[2]*x + m[6]*y + m[10]*z + m[14];
    double cw = m[3]*x + m[7]*y + m[11]*z + m[15];
    ndc[0] = cx / cw;
    ndc[1] = cy / cw;
    ndc[2] = cz / cw;
}

/* ======================================================================
 * NORMAL group
 * ====================================================================== */

static int case_normal_shipped_fixture(void) {
    size_t n = 0;
    unsigned char *json = read_file_candidates("fixtures/property.gltf", &n);
    tg3_error_stack e;
    tg3_property_plan *p;
    tg3_property_frame f;
    int rc;
    TASK_CHECK(json != NULL);
    tg3_error_stack_init(&e);
    p = NULL;
    rc = tg3_property_plan_create(json, (uint64_t)n, NULL, &p, &e);
    /* The API promises the caller may release JSON right after create. */
    free(json);
    TASK_CHECK(rc == TG3_OK);
    TASK_CHECK(p != NULL);
    if (!p) { tg3_error_stack_free(&e); return 1; }

    f = make_frame(p);
    TASK_CHECK(f.materials != NULL && f.cameras != NULL);
    TASK_CHECK(f.material_count == 1 && f.camera_count == 1);

    /* t=1, viewport aspect 2 (camera also declares aspectRatio=2). */
    TASK_CHECK(tg3_property_plan_sample(p, 0, 1.0, 2.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].base_color_factor[0], 0.5, DBL_TOL));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[1], 0.5, DBL_TOL));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[2], 0.0, DBL_TOL));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[3], 1.0, DBL_TOL));
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.5, DBL_TOL));
    /* The fixed consumer's shading identity: bc0 * (1 - 0.5*rough). */
    {
        double shaded = f.materials[0].base_color_factor[0] *
                        (1.0 - 0.5 * f.materials[0].roughness_factor);
        TASK_CHECK(nearly(shaded, 0.375, DBL_TOL));
    }

    /* t=2 -> yfov key pi/3 (float32), f = projection[5] ~ sqrt(3). */
    TASK_CHECK(tg3_property_plan_sample(p, 0, 2.0, 2.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.cameras[0].projection[5], sqrt(3.0), 1e-5));
    TASK_CHECK(nearly(f.cameras[0].projection[0], sqrt(3.0) / 2.0, 1e-5));
    TASK_CHECK(nearly(f.cameras[0].projection[11], -1.0, DBL_TOL));
    TASK_CHECK(nearly(f.cameras[0].projection[10],
                      (100.0 + 0.1) / (0.1 - 100.0), DBL_TOL));
    TASK_CHECK(nearly(f.cameras[0].projection[14],
                      2.0 * 100.0 * 0.1 / (0.1 - 100.0), DBL_TOL));
    /* Projected points actually move with the animated f. */
    {
        double ndc[3];
        project_point(f.cameras[0].projection, 0.0, 0.5, -1.0, ndc);
        TASK_CHECK(nearly(ndc[1], 0.5 * sqrt(3.0), 1e-5));
        project_point(f.cameras[0].projection, 0.0, 0.0, -1.0, ndc);
        TASK_CHECK(ndc[2] > 0.7 && ndc[2] < 0.9);
    }

    /* t=0 clamps to first keys: red color and f ~ 1. */
    TASK_CHECK(tg3_property_plan_sample(p, 0, 0.0, 2.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].base_color_factor[0], 1.0, DBL_TOL));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[1], 0.0, DBL_TOL));
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.25, DBL_TOL));
    TASK_CHECK(nearly(f.cameras[0].projection[5], 1.0, 1e-5));

    tg3_property_frame_uninit(&f);
    tg3_property_plan_free(p);
    tg3_error_stack_free(&e);
    return 0;
}

static int case_normal_normalized_linear(void) {
    tg3_error_stack e;
    tg3_property_plan *p;
    tg3_property_frame f;
    static const double times[] = {-1.0, 0.0, 0.5, 1.0, 1.5, 2.0, 9.0};
    uint32_t ti;
    tg3_error_stack_init(&e);
    p = plan_from_json(TASK_FIX_CURVES, &e);
    TASK_CHECK(p != NULL);
    if (!p) { tg3_error_stack_free(&e); return 1; }
    f = make_frame(p);

    /* Clip 0 is the normalized UBYTE VEC4 LINEAR color curve. */
    for (ti = 0; ti < sizeof(times) / sizeof(times[0]); ++ti) {
        double ref[4];
        double got[4];
        uint32_t c;
        TASK_CHECK(tg3_property_plan_sample(p, 0, times[ti], 1.0, &f, &e)
                   == TG3_OK);
        ref_color(times[ti], ref);
        for (c = 0; c < 4; ++c) {
            got[c] = f.materials[0].base_color_factor[c];
            TASK_CHECK(nearly(got[c], ref[c], DBL_TOL_F32));
        }
    }
    /* Explicit normalized-integer spot checks. */
    TASK_CHECK(tg3_property_plan_sample(p, 0, 1.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].base_color_factor[0], 128.0 / 255.0, DBL_TOL_F32));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[1], 64.0 / 255.0, DBL_TOL_F32));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[2], 32.0 / 255.0, DBL_TOL_F32));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[3], 1.0, DBL_TOL));

    tg3_property_frame_uninit(&f);
    tg3_property_plan_free(p);
    tg3_error_stack_free(&e);
    return 0;
}

static int case_normal_cubic_spline(void) {
    tg3_error_stack e;
    tg3_property_plan *p;
    tg3_property_frame f;
    tg3_error_stack_init(&e);
    p = plan_from_json(TASK_FIX_CURVES, &e);
    TASK_CHECK(p != NULL);
    if (!p) { tg3_error_stack_free(&e); return 1; }
    f = make_frame(p);

    /* Clip 1: CUBICSPLINE roughness, times [0,2] (dt=2), triplets
     * key0 (in=0, v=0.2, out=0.4), key1 (in=0.2, v=0.8, out=0).
     * Independent Hermite reference including the dt tangent scaling:
     *   t=1 (u=.5): 0.5*0.2 + 0.125*(2*0.4) + 0.5*0.8 + (-0.125)*(2*0.2)
     *             = 0.55
     *   t=0.5 (u=.25) = 0.3875.
     */
    TASK_CHECK(tg3_property_plan_sample(p, 1, 0.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.2, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 1, 0.5, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.3875, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 1, 1.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.55, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 1, 2.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.8, DBL_TOL_F32));
    /* Outside range clamps to endpoints. */
    TASK_CHECK(tg3_property_plan_sample(p, 1, -7.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.2, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 1, 7.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.8, DBL_TOL_F32));

    tg3_property_frame_uninit(&f);
    tg3_property_plan_free(p);
    tg3_error_stack_free(&e);
    return 0;
}

static int case_normal_step(void) {
    tg3_error_stack e;
    tg3_property_plan *p;
    tg3_property_frame f;
    tg3_error_stack_init(&e);
    p = plan_from_json(TASK_FIX_CURVES, &e);
    TASK_CHECK(p != NULL);
    if (!p) { tg3_error_stack_free(&e); return 1; }
    f = make_frame(p);

    /* Clip 2: STEP roughness keys at t=0,1,2 -> 0.1,0.5,0.9. */
    TASK_CHECK(tg3_property_plan_sample(p, 2, 0.999, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.1, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 2, 1.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.5, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 2, 1.5, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.5, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 2, 2.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.9, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 2, -1.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.1, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 2, 5.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.9, DBL_TOL_F32));

    tg3_property_frame_uninit(&f);
    tg3_property_plan_free(p);
    tg3_error_stack_free(&e);
    return 0;
}

static int case_normal_sparse_zero_base(void) {
    tg3_error_stack e;
    tg3_property_plan *p;
    tg3_property_frame f;
    tg3_error_stack_init(&e);
    p = plan_from_json(TASK_FIX_SPARSE, &e);
    TASK_CHECK(p != NULL);
    if (!p) { tg3_error_stack_free(&e); return 1; }
    f = make_frame(p);

    /* Accessor has NO bufferView: base is all zeros; sparse overrides
     * index 0 -> 0.3 and index 2 -> 0.9; key 1 stays 0. */
    TASK_CHECK(tg3_property_plan_sample(p, 0, 0.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.3, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 0, 0.5, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.15, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 0, 1.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.0, DBL_TOL));
    TASK_CHECK(tg3_property_plan_sample(p, 0, 1.5, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.45, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 0, 2.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.9, DBL_TOL_F32));

    tg3_property_frame_uninit(&f);
    tg3_property_plan_free(p);
    tg3_error_stack_free(&e);
    return 0;
}

static int case_normal_sparse_dense_base(void) {
    tg3_error_stack e;
    tg3_property_plan *p;
    tg3_property_frame f;
    tg3_error_stack_init(&e);
    p = plan_from_json(TASK_FIX_SPARSE_BASE, &e);
    TASK_CHECK(p != NULL);
    if (!p) { tg3_error_stack_free(&e); return 1; }
    f = make_frame(p);

    /* Dense base is all 0.1 at keys [0,1,2]; sparse overrides index 1 to 0.7
     * (indices bufferView + values bufferView), yielding [0.1, 0.7, 0.1]. */
    TASK_CHECK(tg3_property_plan_sample(p, 0, 0.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.1, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 0, 0.5, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.4, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 0, 1.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.7, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 0, 1.5, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.4, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 0, 2.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.1, DBL_TOL_F32));

    tg3_property_frame_uninit(&f);
    tg3_property_plan_free(p);
    tg3_error_stack_free(&e);
    return 0;
}

static int case_normal_interleaved_stride(void) {
    tg3_error_stack e;
    tg3_property_plan *p;
    tg3_property_frame f;
    tg3_error_stack_init(&e);
    p = plan_from_json(TASK_FIX_STRIDE, &e);
    TASK_CHECK(p != NULL);
    if (!p) { tg3_error_stack_free(&e); return 1; }
    f = make_frame(p);

    /* Clip 0: UBYTE normalized VEC4 with byteStride=8 and 4 padding bytes
     * per record: yellow (255,255,0) -> cyan (0,255,255), times [0,2]. */
    TASK_CHECK(tg3_property_plan_sample(p, 0, 0.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].base_color_factor[0], 1.0, DBL_TOL_F32));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[1], 1.0, DBL_TOL_F32));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[2], 0.0, DBL_TOL));
    TASK_CHECK(tg3_property_plan_sample(p, 0, 1.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].base_color_factor[0], 0.5, DBL_TOL_F32));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[1], 1.0, DBL_TOL_F32));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[2], 0.5, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 0, 2.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].base_color_factor[0], 0.0, DBL_TOL));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[1], 1.0, DBL_TOL_F32));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[2], 1.0, DBL_TOL_F32));

    /* Clip 1: SCALAR FLOAT with byteStride=8 and a dummy float per record. */
    TASK_CHECK(tg3_property_plan_sample(p, 1, 0.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.1, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 1, 1.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.5, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 1, 2.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.9, DBL_TOL_F32));

    tg3_property_frame_uninit(&f);
    tg3_property_plan_free(p);
    tg3_error_stack_free(&e);
    return 0;
}

static int case_normal_projection_and_points(void) {
    tg3_error_stack e;
    tg3_property_plan *p;
    tg3_property_frame f;
    tg3_error_stack_init(&e);
    p = plan_from_json(TASK_FIX_CAM, &e);
    TASK_CHECK(p != NULL);
    if (!p) { tg3_error_stack_free(&e); return 1; }
    f = make_frame(p);
    TASK_CHECK(f.camera_count == 2);

    /* Clip 0 drives camera 0 (yfov pi/2 -> 2*atan(0.5), f -> 2) with
     * znear=1, zfar=10, aspectRatio=1. */
    TASK_CHECK(tg3_property_plan_sample(p, 0, 1.0, 99.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.cameras[0].projection[0], 2.0, 1e-5));
    TASK_CHECK(nearly(f.cameras[0].projection[5], 2.0, 1e-5));
    TASK_CHECK(nearly(f.cameras[0].projection[11], -1.0, DBL_TOL));
    TASK_CHECK(nearly(f.cameras[0].projection[10], -11.0 / 9.0, DBL_TOL));
    TASK_CHECK(nearly(f.cameras[0].projection[14], -20.0 / 9.0, DBL_TOL));
    {
        uint32_t z;
        for (z = 0; z < 16; ++z) {
            if (z == 0 || z == 5 || z == 10 || z == 11 || z == 14) continue;
            TASK_CHECK(nearly(f.cameras[0].projection[z], 0.0, DBL_TOL));
        }
    }
    /* Projected points, not just the pointer text:
     * P=(0.5,0.25,-1) is on the near plane (z=-znear) and at x NDC 1. */
    {
        double ndc[3];
        project_point(f.cameras[0].projection, 0.5, 0.25, -1.0, ndc);
        TASK_CHECK(nearly(ndc[0], 1.0, 1e-5));
        TASK_CHECK(nearly(ndc[1], 0.5, 1e-5));
        TASK_CHECK(nearly(ndc[2], -1.0, 1e-5));
        project_point(f.cameras[0].projection, 0.0, 0.0, -2.0, ndc);
        TASK_CHECK(nearly(ndc[2], 1.0 / 9.0, 1e-5));
    }
    /* t=0 endpoint: f ~ 1. */
    TASK_CHECK(tg3_property_plan_sample(p, 0, 0.0, 99.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.cameras[0].projection[5], 1.0, 1e-5));
    TASK_CHECK(nearly(f.cameras[0].projection[0], 1.0, 1e-5));

    /* Clip 1 drives camera 1: infinite far (no zfar in JSON) and no
     * aspectRatio, so viewport_aspect=4/3 is consumed. */
    TASK_CHECK(tg3_property_plan_sample(p, 1, 0.0, 4.0 / 3.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.cameras[1].projection[5], 1.0, 1e-5));
    TASK_CHECK(nearly(f.cameras[1].projection[0], 0.75, 1e-5));
    TASK_CHECK(nearly(f.cameras[1].projection[10], -1.0, DBL_TOL));
    TASK_CHECK(nearly(f.cameras[1].projection[14], -1.0, DBL_TOL)); /* -2*znear=. -1 */
    TASK_CHECK(nearly(f.cameras[1].projection[11], -1.0, DBL_TOL));
    /* A different viewport aspect is a fresh baseline each sample. */
    TASK_CHECK(tg3_property_plan_sample(p, 1, 0.0, 2.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.cameras[1].projection[0], 0.5, 1e-5));
    /* Untouched camera 0 is rebuilt from its own JSON baseline. */
    TASK_CHECK(nearly(f.cameras[0].projection[5], 1.0, 1e-5));

    tg3_property_frame_uninit(&f);
    tg3_property_plan_free(p);
    tg3_error_stack_free(&e);
    return 0;
}

/* ======================================================================
 * INTERACTION group
 * ====================================================================== */

static int case_interaction_scrambled_same_frame(void) {
    tg3_error_stack e;
    tg3_property_plan *p;
    tg3_property_frame f;
    static const double order[] = {2.0, 0.0, 1.0, 0.5, -3.0, 1.5, 9.0};
    uint32_t oi;
    tg3_error_stack_init(&e);
    p = plan_from_json(TASK_FIX_CURVES, &e);
    TASK_CHECK(p != NULL);
    if (!p) { tg3_error_stack_free(&e); return 1; }
    f = make_frame(p);

    /* Out-of-order / backwards / clamped sampling of the same clip on the
     * same frame must always match the independent reference. */
    for (oi = 0; oi < sizeof(order) / sizeof(order[0]); ++oi) {
        double ref[4];
        uint32_t c;
        TASK_CHECK(tg3_property_plan_sample(p, 0, order[oi], 1.0, &f, &e)
                   == TG3_OK);
        ref_color(order[oi], ref);
        for (c = 0; c < 4; ++c)
            TASK_CHECK(nearly(f.materials[0].base_color_factor[c], ref[c],
                              DBL_TOL_F32));
    }

    /* Switching clips resets to the model baseline: sampling the cubic
     * roughness clip must restore the original red base color even though
     * the previous clip left animated color in the frame. */
    TASK_CHECK(tg3_property_plan_sample(p, 0, 1.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].base_color_factor[0], 128.0 / 255.0, DBL_TOL_F32));
    TASK_CHECK(tg3_property_plan_sample(p, 1, 1.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.55, DBL_TOL_F32));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[0], 1.0, DBL_TOL));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[1], 0.0, DBL_TOL));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[2], 0.0, DBL_TOL));
    TASK_CHECK(nearly(f.materials[0].metallic_factor, 0.2, DBL_TOL));

    /* STEP clip likewise starts from baseline color. */
    TASK_CHECK(tg3_property_plan_sample(p, 2, 1.5, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.5, DBL_TOL_F32));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[0], 1.0, DBL_TOL));

    /* Back to clip 0 at t=0: no residue from any earlier sample. */
    TASK_CHECK(tg3_property_plan_sample(p, 0, 0.0, 1.0, &f, &e) == TG3_OK);
    TASK_CHECK(nearly(f.materials[0].base_color_factor[0], 1.0, DBL_TOL));
    TASK_CHECK(nearly(f.materials[0].base_color_factor[1], 0.0, DBL_TOL));
    TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.25, DBL_TOL));

    tg3_property_frame_uninit(&f);
    tg3_property_plan_free(p);
    tg3_error_stack_free(&e);
    return 0;
}

static int case_interaction_two_frames_interleaved(void) {
    tg3_error_stack e;
    tg3_property_plan *p;
    tg3_property_frame a, b;
    tg3_error_stack_init(&e);
    p = plan_from_json(TASK_FIX_CURVES, &e);
    TASK_CHECK(p != NULL);
    if (!p) { tg3_error_stack_free(&e); return 1; }
    a = make_frame(p);
    b = make_frame(p);

    /* Interleave two frames at different times; each must keep its own
     * independent uniforms with no scratch leakage. */
    TASK_CHECK(tg3_property_plan_sample(p, 0, 2.0, 1.0, &a, &e) == TG3_OK);
    TASK_CHECK(nearly(a.materials[0].base_color_factor[0], 1.0, DBL_TOL));
    TASK_CHECK(nearly(a.materials[0].base_color_factor[1], 1.0, DBL_TOL));

    TASK_CHECK(tg3_property_plan_sample(p, 0, 0.0, 1.0, &b, &e) == TG3_OK);
    TASK_CHECK(nearly(b.materials[0].base_color_factor[0], 1.0, DBL_TOL));
    TASK_CHECK(nearly(b.materials[0].base_color_factor[1], 0.0, DBL_TOL));
    /* A unchanged by B's sample. */
    TASK_CHECK(nearly(a.materials[0].base_color_factor[1], 1.0, DBL_TOL));

    TASK_CHECK(tg3_property_plan_sample(p, 0, 0.0, 1.0, &a, &e) == TG3_OK);
    TASK_CHECK(nearly(a.materials[0].base_color_factor[1], 0.0, DBL_TOL));
    /* B still red. */
    TASK_CHECK(nearly(b.materials[0].base_color_factor[1], 0.0, DBL_TOL));

    TASK_CHECK(tg3_property_plan_sample(p, 0, 2.0, 1.0, &b, &e) == TG3_OK);
    TASK_CHECK(nearly(b.materials[0].base_color_factor[1], 1.0, DBL_TOL));
    /* A still red from its last sample. */
    TASK_CHECK(nearly(a.materials[0].base_color_factor[1], 0.0, DBL_TOL));

    /* Different clips on A while B holds the white color frame. */
    TASK_CHECK(tg3_property_plan_sample(p, 1, 1.0, 1.0, &a, &e) == TG3_OK);
    TASK_CHECK(nearly(a.materials[0].roughness_factor, 0.55, DBL_TOL_F32));
    TASK_CHECK(nearly(a.materials[0].base_color_factor[0], 1.0, DBL_TOL));
    TASK_CHECK(nearly(a.materials[0].base_color_factor[1], 0.0, DBL_TOL));
    /* B untouched: white color, baseline roughness. */
    TASK_CHECK(nearly(b.materials[0].base_color_factor[1], 1.0, DBL_TOL));
    TASK_CHECK(nearly(b.materials[0].roughness_factor, 0.25, DBL_TOL));

    tg3_property_frame_uninit(&a);
    tg3_property_frame_uninit(&b);
    tg3_property_plan_free(p);
    tg3_error_stack_free(&e);
    return 0;
}

static int case_interaction_failed_sample_keeps_frame(void) {
    tg3_error_stack e;
    tg3_property_plan *pbad;
    tg3_property_frame f;
    tg3_error_stack_init(&e);

    /* Out-of-range animated material factor at t=1 must fail and leave the
     * previously committed frame untouched. */
    pbad = plan_from_json(TASK_FIX_BADVAL, &e);
    TASK_CHECK(pbad != NULL);
    if (pbad) {
        f = make_frame(pbad);
        TASK_CHECK(tg3_property_plan_sample(pbad, 0, 0.0, 2.0, &f, &e) == TG3_OK);
        TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.2, DBL_TOL_F32));

        TASK_CHECK(tg3_property_plan_sample(pbad, 0, 1.0, 2.0, &f, &e)
                   != TG3_OK);
        TASK_CHECK(tg3_errors_has_error(&e) != 0);
        /* Public frame still holds the last successful result. */
        TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.2, DBL_TOL_F32));
        TASK_CHECK(nearly(f.materials[0].base_color_factor[0], 1.0, DBL_TOL));

        /* Non-finite time is rejected before evaluation. */
        TASK_CHECK(tg3_property_plan_sample(pbad, 0, NAN, 2.0, &f, &e)
                   != TG3_OK);
        TASK_CHECK(nearly(f.materials[0].roughness_factor, 0.2, DBL_TOL_F32));
        tg3_property_frame_uninit(&f);
        tg3_property_plan_free(pbad);
    }

    /* Invalid viewport aspect must not corrupt a good camera frame. Use a
     * fresh error stack: the parser treats a sticky has_error flag on a
     * reused stack as a parse failure, so diagnostics stacks are per-call. */
    {
        tg3_error_stack ec;
        tg3_property_plan *pcam;
        tg3_property_frame fc;
        tg3_error_stack_init(&ec);
        pcam = plan_from_json(TASK_FIX_CAM, &ec);
        TASK_CHECK(pcam != NULL);
        if (pcam) {
            fc = make_frame(pcam);
            TASK_CHECK(tg3_property_plan_sample(pcam, 0, 1.0, 1.0, &fc, &ec) == TG3_OK);
            TASK_CHECK(nearly(fc.cameras[0].projection[5], 2.0, 1e-5));
            TASK_CHECK(tg3_property_plan_sample(pcam, 0, 1.0, 0.0, &fc, &ec)
                       != TG3_OK);
            TASK_CHECK(tg3_property_plan_sample(pcam, 0, 1.0, -1.0, &fc, &ec)
                       != TG3_OK);
            TASK_CHECK(tg3_property_plan_sample(pcam, 0, 1.0, INFINITY, &fc, &ec)
                       != TG3_OK);
            TASK_CHECK(nearly(fc.cameras[0].projection[5], 2.0, 1e-5));
            tg3_property_frame_uninit(&fc);
            tg3_property_plan_free(pcam);
        }
        tg3_error_stack_free(&ec);
    }

    tg3_error_stack_free(&e);
    return 0;
}

/* ======================================================================
 * FAILURE group
 * ====================================================================== */

static int expect_create_fail(const char *json) {
    tg3_error_stack e;
    tg3_property_plan *p = NULL;
    tg3_error_code r;
    int ok;
    tg3_error_stack_init(&e);
    r = tg3_property_plan_create((const uint8_t *)json, strlen(json), NULL, &p, &e);
    ok = (r != TG3_OK) && (p == NULL) && tg3_errors_has_error(&e);
    if (!ok) {
        fprintf(stderr, "expected create failure but r=%d p=%p errs=%u\n",
                (int)r, (void *)p, tg3_errors_count(&e));
    }
    if (p) tg3_property_plan_free(p);
    tg3_error_stack_free(&e);
    return ok;
}

static int case_failure_unknown_pointer(void) {
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_UNKNOWN));
    /* A pointer that names an ordinary node path via the extension is an
     * unknown property target, not metadata to skip. */
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_NO_SLASH));
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_BAD_ESCAPE));
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_BAD_JSON));
    return 0;
}

static int case_failure_bad_indices_and_syntax(void) {
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_BAD_MAT_INDEX));
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_LEAD_MAT));
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_LEAD_CAM));
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_BAD_CAM_INDEX));
    return 0;
}

static int case_failure_node_and_path_rules(void) {
    /* target.path == "pointer" and node must not be specified together. */
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_NODE));
    /* KHR_animation_pointer on a non-"pointer" path is rejected. */
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_PATH));
    return 0;
}

static int case_failure_duplicate_and_overlap(void) {
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_DUP));
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_OVERLAP));
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_OVERLAP_REV));
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_COMP_DUP));
    return 0;
}

static int case_failure_incompatible_accessors(void) {
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_WIDTH));
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_COMP_WIDTH));
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_CUBIC_COUNT));
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_CUBIC_WIDTH));
    return 0;
}

static int case_failure_curve_data_validation(void) {
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_TIME_ORDER));
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_NAN_TIME));
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_NAN_OUT));
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_SPARSE_OOB));
    return 0;
}

static int case_failure_target_definition_and_resources(void) {
    /* zfar/aspectRatio have no default: absent keys cannot be targeted. */
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_NO_ZFAR));
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_NO_ASPECT));
    /* External buffer URIs are unsupported in this self-contained plan. */
    TASK_CHECK(expect_create_fail(TASK_FIX_FAIL_EXTERNAL));
    return 0;
}

static int case_failure_null_arguments(void) {
    tg3_error_stack e;
    tg3_property_plan *p = NULL;
    tg3_property_frame f;
    tg3_error_stack_init(&e);
    memset(&f, 0, sizeof(f));

    TASK_CHECK(tg3_property_plan_create(NULL, 0, NULL, &p, &e)
               == TG3_ERR_JSON_PARSE);
    TASK_CHECK(p == NULL);
    TASK_CHECK(tg3_property_plan_create((const uint8_t *)"{}", 2, NULL, NULL, &e)
               == TG3_ERR_INVALID_VALUE);
    TASK_CHECK(tg3_property_frame_init(NULL, &f) == TG3_ERR_INVALID_VALUE);
    TASK_CHECK(tg3_property_frame_init((const tg3_property_plan *)1, NULL)
               == TG3_ERR_INVALID_VALUE);
    TASK_CHECK(tg3_property_plan_sample(NULL, 0, 0.0, 1.0, &f, &e)
               == TG3_ERR_INVALID_VALUE);

    /* Out-of-range clip on a properly initialized frame (fresh stack). */
    {
        tg3_error_stack e2;
        tg3_property_plan *ok;
        tg3_property_frame ff;
        tg3_error_stack_init(&e2);
        ok = plan_from_json(TASK_FIX_SPARSE, &e2);
        TASK_CHECK(ok != NULL);
        if (ok) {
            ff = make_frame(ok);
            TASK_CHECK(tg3_property_plan_sample(ok, 99, 0.0, 1.0, &ff, &e2)
                       == TG3_ERR_INVALID_INDEX);
            tg3_property_frame_uninit(&ff);
            tg3_property_plan_free(ok);
        }
        tg3_error_stack_free(&e2);
    }

    /* Lifecycle calls on NULL must be safe. */
    tg3_property_frame_uninit(NULL);
    tg3_property_plan_free(NULL);
    tg3_error_stack_free(&e);
    return 0;
}

/* ======================================================================
 * Case table (consumed by task_support/driver.c)
 * ====================================================================== */

const struct task_case task_cases[] = {
    {"normal", "shipped_fixture_projection_and_curves", case_normal_shipped_fixture},
    {"normal", "normalized_integer_linear_color",       case_normal_normalized_linear},
    {"normal", "cubic_spline_tangent_dt",               case_normal_cubic_spline},
    {"normal", "step_interpolation_boundaries",         case_normal_step},
    {"normal", "sparse_zero_base_accessor",             case_normal_sparse_zero_base},
    {"normal", "sparse_override_dense_base",            case_normal_sparse_dense_base},
    {"normal", "interleaved_bytestride",                case_normal_interleaved_stride},
    {"normal", "projection_matrix_and_projected_points", case_normal_projection_and_points},

    {"interaction", "scrambled_times_same_frame",       case_interaction_scrambled_same_frame},
    {"interaction", "two_frames_interleaved",          case_interaction_two_frames_interleaved},
    {"interaction", "failed_sample_keeps_frame",        case_interaction_failed_sample_keeps_frame},

    {"failure", "unknown_pointer_targets",              case_failure_unknown_pointer},
    {"failure", "bad_indices_and_pointer_syntax",      case_failure_bad_indices_and_syntax},
    {"failure", "node_and_path_rules",                  case_failure_node_and_path_rules},
    {"failure", "duplicate_and_overlap_rejection",      case_failure_duplicate_and_overlap},
    {"failure", "incompatible_output_accessors",       case_failure_incompatible_accessors},
    {"failure", "curve_data_validation",               case_failure_curve_data_validation},
    {"failure", "target_definition_and_resources",     case_failure_target_definition_and_resources},
    {"failure", "null_arguments_and_lifecycle",        case_failure_null_arguments},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
