/*
 * tester_v3_mirror.c — unit tests for tg3_mirror_x() (X-axis reflection
 * bake) in the TinyGLTF v3 C library.
 *
 * Build/run via tests/Makefile (target tester_v3_mirror), or:
 *   cc -std=c11 -Wall -Wextra -I.. tester_v3_mirror.c ../tiny_gltf_v3.c -lm
 *
 * The test hand-builds a small GLB with an indexed float
 * POSITION/NORMAL/TANGENT triangle, a TRS node with a rotation, an
 * explicit matrix node and a CUBICSPLINE rotation track (with tangents),
 * then verifies the clone-and-mirror contract, the double-mirror
 * involution, source immutability, write/readback and rejection of
 * unsupported structures.
 */

#include "tiny_gltf_v3.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>

static int g_checks = 0;
static int g_failures = 0;

static void failf(const char *file, int line, const char *fmt, ...) {
    va_list ap;
    printf("  [FAIL] %s:%d: ", file, line);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}

#define CK(cond, ...) do { \
    g_checks++; \
    if (!(cond)) { g_failures++; failf(__FILE__, __LINE__, __VA_ARGS__); } \
} while (0)

static int feq(double a, double b, double tol) {
    return fabs(a - b) <= tol * fmax(1.0, fmax(fabs(a), fabs(b))) + 1e-12;
}

/* ---------------- minimal little-endian GLB builder ---------------- */

typedef struct { uint8_t *p; size_t n, cap; } BB;

static void bb_reserve(BB *b, size_t add) {
    if (b->n + add <= b->cap) return;
    size_t cap = b->cap ? b->cap : 4096;
    while (cap < b->n + add) cap *= 2;
    b->p = (uint8_t *)realloc(b->p, cap);
    if (!b->p) { fprintf(stderr, "OOM\n"); exit(3); }
    b->cap = cap;
}
static void bb_bytes(BB *b, const void *d, size_t n) {
    bb_reserve(b, n);
    memcpy(b->p + b->n, d, n);
    b->n += n;
}
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void bb_f32(BB *b, float v) { uint32_t u; memcpy(&u, &v, 4); uint8_t t[4]; put32(t, u); bb_bytes(b, t, 4); }
static void bb_u16(BB *b, uint16_t v) { uint8_t t[2] = {(uint8_t)v, (uint8_t)(v >> 8)}; bb_bytes(b, t, 2); }
static void bb_pad4(BB *b) { static const uint8_t z[4] = {0}; size_t pad = (4 - (b->n & 3)) & 3; if (pad) bb_bytes(b, z, pad); }

static uint8_t *assemble_glb(const char *json, size_t jlen, const BB *bin,
                            uint64_t *out_len) {
    size_t jpad = (4 - (jlen & 3)) & 3;
    size_t bpad = (4 - (bin->n & 3)) & 3;
    uint32_t jc = (uint32_t)(jlen + jpad), bc = (uint32_t)(bin->n + bpad);
    uint32_t total = 12 + 8 + jc + 8 + bc;
    uint8_t *g = (uint8_t *)malloc(total);
    size_t o = 0;
    if (!g) exit(3);
    put32(g + o, 0x46546C67u); o += 4;
    put32(g + o, 2); o += 4;
    put32(g + o, total); o += 4;
    put32(g + o, jc); o += 4;
    memcpy(g + o, "JSON", 4); o += 4;
    memcpy(g + o, json, jlen); o += jlen;
    memset(g + o, ' ', jpad); o += jpad;
    put32(g + o, bc); o += 4;
    memcpy(g + o, "BIN\0", 4); o += 4;
    memcpy(g + o, bin->p, bin->n); o += bin->n;
    memset(g + o, 0, bpad); o += bpad;
    CK(o == total, "glb assembly size");
    *out_len = total;
    return g;
}

/* ---------------- accessor reader (tight/strided, no sparse here) -- */

static double *read_f32_accessor(const tg3_model *m, int ai) {
    const tg3_accessor *a = &m->accessors[ai];
    int nc = tg3_num_components(a->type);
    double *out = (double *)calloc((size_t)a->count * nc, sizeof(double));
    const uint8_t *base;
    int stride;
    uint64_t i;
    int c;
    if (a->buffer_view < 0) return out;
    {
        const tg3_buffer_view *bv = &m->buffer_views[a->buffer_view];
        const tg3_buffer *b = &m->buffers[bv->buffer];
        base = b->data.data + bv->byte_offset + a->byte_offset;
        stride = bv->byte_stride > 0 ? (int)bv->byte_stride : 4 * nc;
    }
    for (i = 0; i < a->count; ++i)
        for (c = 0; c < nc; ++c) {
            float f;
            const uint8_t *p = base + i * (uint64_t)stride + (uint64_t)c * 4;
            uint32_t u = (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                         ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
            memcpy(&f, &u, 4);
            out[i * nc + c] = (double)f;
        }
    return out;
}

static double *read_u16_accessor(const tg3_model *m, int ai) {
    const tg3_accessor *a = &m->accessors[ai];
    double *out = (double *)calloc(a->count, sizeof(double));
    const tg3_buffer_view *bv = &m->buffer_views[a->buffer_view];
    const tg3_buffer *b = &m->buffers[bv->buffer];
    const uint8_t *base = b->data.data + bv->byte_offset + a->byte_offset;
    uint64_t i;
    for (i = 0; i < a->count; ++i)
        out[i] = (double)(uint16_t)(base[i * 2] | (base[i * 2 + 1] << 8));
    return out;
}

/* ---------------- model construction ---------------- */

static uint8_t *build_mini_glb(uint64_t *len) {
    BB bin;
    char json[8192];
    int jn;
    size_t off_pos, off_nrm, off_tan, off_idx, off_rot, off_time;
    memset(&bin, 0, sizeof(bin));

    off_pos = bin.n;
    bb_f32(&bin, 0.0f); bb_f32(&bin, 0.0f); bb_f32(&bin, 0.0f);
    bb_f32(&bin, 2.0f); bb_f32(&bin, 0.0f); bb_f32(&bin, 0.5f);
    bb_f32(&bin, 0.5f); bb_f32(&bin, 1.5f); bb_f32(&bin, 0.0f);
    bb_pad4(&bin);

    off_nrm = bin.n;
    bb_f32(&bin, -0.6f); bb_f32(&bin, 0.2f); bb_f32(&bin, 0.77459667f);
    bb_f32(&bin, -0.6f); bb_f32(&bin, 0.2f); bb_f32(&bin, 0.77459667f);
    bb_f32(&bin, -0.6f); bb_f32(&bin, 0.2f); bb_f32(&bin, 0.77459667f);
    bb_pad4(&bin);

    off_tan = bin.n;
    bb_f32(&bin, 1.0f); bb_f32(&bin, 0.0f); bb_f32(&bin, 0.0f); bb_f32(&bin, 1.0f);
    bb_f32(&bin, 0.0f); bb_f32(&bin, 1.0f); bb_f32(&bin, 0.0f); bb_f32(&bin, -1.0f);
    bb_f32(&bin, 0.5f); bb_f32(&bin, 0.5f); bb_f32(&bin, 0.70710678f); bb_f32(&bin, -1.0f);
    bb_pad4(&bin);

    off_idx = bin.n;
    bb_u16(&bin, 0); bb_u16(&bin, 1); bb_u16(&bin, 2);
    bb_pad4(&bin);

    off_rot = bin.n;
    /* key0: inTan / value(identity) / outTan */
    bb_f32(&bin, 0); bb_f32(&bin, 0); bb_f32(&bin, 0); bb_f32(&bin, 0);
    bb_f32(&bin, 0); bb_f32(&bin, 0); bb_f32(&bin, 0); bb_f32(&bin, 1);
    bb_f32(&bin, 0); bb_f32(&bin, 0); bb_f32(&bin, 0); bb_f32(&bin, 0.5f);
    /* key1: inTan / value RotY60=(0,.5,0,.8660254) / outTan */
    bb_f32(&bin, 0.1f); bb_f32(&bin, -0.2f); bb_f32(&bin, 0.3f); bb_f32(&bin, 0);
    bb_f32(&bin, 0); bb_f32(&bin, 0.5f); bb_f32(&bin, 0); bb_f32(&bin, 0.8660254f);
    bb_f32(&bin, -0.1f); bb_f32(&bin, 0.2f); bb_f32(&bin, -0.3f); bb_f32(&bin, 0.1f);
    /* key2: inTan / value RotY-30=(0,-.258819,0,.9659258) / outTan */
    bb_f32(&bin, 0); bb_f32(&bin, 0.1f); bb_f32(&bin, -0.1f); bb_f32(&bin, 0);
    bb_f32(&bin, 0); bb_f32(&bin, -0.25881905f); bb_f32(&bin, 0); bb_f32(&bin, 0.9659258f);
    bb_f32(&bin, 0); bb_f32(&bin, 0); bb_f32(&bin, 0); bb_f32(&bin, 0);
    bb_pad4(&bin);

    off_time = bin.n;
    bb_f32(&bin, 0.0f); bb_f32(&bin, 0.5f); bb_f32(&bin, 1.0f);
    bb_pad4(&bin);

    jn = snprintf(json, sizeof(json),
        "{"
        "\"asset\":{\"version\":\"2.0\",\"generator\":\"tester_v3_mirror\"},"
        "\"buffers\":[{\"byteLength\":%zu}],"
        "\"bufferViews\":["
        "{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":36,\"target\":34962},"
        "{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":36,\"target\":34962},"
        "{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":48,\"target\":34962},"
        "{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":6,\"target\":34963},"
        "{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":144},"
        "{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":12}"
        "],"
        "\"accessors\":["
        "{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
        "{\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
        "{\"bufferView\":2,\"componentType\":5126,\"count\":3,\"type\":\"VEC4\"},"
        "{\"bufferView\":3,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"},"
        "{\"bufferView\":4,\"componentType\":5126,\"count\":9,\"type\":\"VEC4\"},"
        "{\"bufferView\":5,\"componentType\":5126,\"count\":3,\"type\":\"SCALAR\"}"
        "],"
        "\"meshes\":[{\"name\":\"MiniTri\",\"primitives\":[{"
        "\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TANGENT\":2},"
        "\"indices\":3}]}],"
        "\"nodes\":["
        "{\"name\":\"Bone\",\"rotation\":[0,0,0.17364817766693033,0.984807753012208]},"
        "{\"name\":\"Mat\",\"matrix\":[1,0,0,0, 0,1,0,0, 0,0,1,0, 1,2,3,1]}"
        "],"
        "\"animations\":[{\"channels\":[{\"sampler\":0,"
        "\"target\":{\"node\":0,\"path\":\"rotation\"}}],"
        "\"samplers\":[{\"input\":5,\"output\":4,\"interpolation\":\"CUBICSPLINE\"}]}],"
        "\"scenes\":[{\"nodes\":[0,1]}],\"scene\":0"
        "}",
        bin.n, off_pos, off_nrm, off_tan, off_idx, off_rot, off_time);
    CK(jn > 0 && (size_t)jn < sizeof(json), "mini JSON fits (%d)", jn);
    {
        uint8_t *glb = assemble_glb(json, (size_t)jn, &bin, len);
        free(bin.p);
        return glb;
    }
}

/* ---------------- tests ---------------- */

static void test_mirror_contract(void) {
    uint64_t glb_len = 0;
    uint8_t *glb = build_mini_glb(&glb_len);
    tg3_model src, mir, twice, reread;
    tg3_error_stack es, es2;
    tg3_parse_options po;
    tg3_error_code rc;
    double *p0 = NULL, *n0 = NULL, *t0 = NULL, *idx = NULL, *rot = NULL;
    double *pm, *nm, *tm, *idxm, *rotm;
    double *pt;
    tg3_write_options wo;
    uint8_t *wd = NULL; uint64_t wl = 0;

    memset(&src, 0, sizeof(src));
    memset(&mir, 0, sizeof(mir));
    memset(&twice, 0, sizeof(twice));
    memset(&reread, 0, sizeof(reread));
    tg3_error_stack_init(&es);
    tg3_error_stack_init(&es2);
    tg3_parse_options_init(&po);

    rc = tg3_parse_glb(&src, &es, glb, glb_len, NULL, 0, &po);
    CK(rc == TG3_OK, "parse mini GLB rc=%d", (int)rc);
    if (rc != TG3_OK) {
        uint32_t i;
        for (i = 0; i < es.count; ++i)
            printf("    parse error: %s\n", tg3_errors_get(&es, i)->message);
        tg3_error_stack_free(&es); tg3_error_stack_free(&es2);
        free(glb);
        return;
    }
    CK(src.nodes_count == 2 && src.accessors_count == 6, "counts");

    /* Source authored values are what we expect. */
    p0 = read_f32_accessor(&src, 0);
    CK(feq(p0[3], 2.0, 1e-6) && feq(p0[7], 1.5, 1e-6), "source positions authored");
    CK(feq(src.nodes[0].rotation[2], 0.17364817766693033, 1e-12),
       "source Bone static rotation");
    CK(src.nodes[1].has_matrix && feq(src.nodes[1].matrix[12], 1.0, 1e-12),
       "source Mat matrix");

    rc = tg3_mirror_x(&src, &mir, &es2, NULL);
    CK(rc == TG3_OK, "tg3_mirror_x rc=%d", (int)rc);
    CK(tg3_errors_has_error(&es2) == 0, "mirror error stack clean");
    if (rc != TG3_OK) {
        uint32_t i;
        for (i = 0; i < es2.count; ++i)
            printf("    mirror error: %s\n", tg3_errors_get(&es2, i)->message);
    }

    if (rc == TG3_OK) {
        /* Geometry maps. */
        pm = read_f32_accessor(&mir, 0);
        CK(feq(pm[0], 0, 1e-7) && feq(pm[3], -2.0, 1e-7) &&
           feq(pm[4], 0, 1e-7) && feq(pm[5], 0.5, 1e-7) &&
           feq(pm[6], -0.5, 1e-7) && feq(pm[7], 1.5, 1e-7) &&
           feq(pm[8], 0, 1e-7), "mirrored POSITION = R(p)");

        nm = read_f32_accessor(&mir, 1);
        CK(feq(nm[0], 0.6, 1e-7) && feq(nm[1], 0.2, 1e-7) &&
           feq(nm[2], 0.77459667, 1e-7), "mirrored NORMAL = R(n)");

        tm = read_f32_accessor(&mir, 2);
        CK(feq(tm[0], -1, 1e-7) && feq(tm[3], -1, 1e-7) &&
           feq(tm[4], 0, 1e-7) && feq(tm[7], 1, 1e-7) &&
           feq(tm[8], -0.5, 1e-7) && feq(tm[11], 1, 1e-7),
           "mirrored TANGENT x flipped and w handedness flipped");

        idx = read_u16_accessor(&src, 3);
        idxm = read_u16_accessor(&mir, 3);
        CK(idx[0] == 0 && idx[1] == 1 && idx[2] == 2, "source indices");
        CK(idxm[0] == 2 && idxm[1] == 1 && idxm[2] == 0,
           "mirrored indices rewound [2,1,0]");

        /* Node TRS / matrix maps. */
        CK(feq(mir.nodes[0].rotation[0], 0, 1e-12) &&
           feq(mir.nodes[0].rotation[1], 0, 1e-12) &&
           feq(mir.nodes[0].rotation[2], -0.17364817766693033, 1e-12) &&
           feq(mir.nodes[0].rotation[3], 0.984807753012208, 1e-12),
           "Bone quaternion mapped (x,-y,-z,w)");
        CK(mir.nodes[1].has_matrix, "Mat keeps matrix form");
        CK(feq(mir.nodes[1].matrix[12], -1.0, 1e-12) &&
           feq(mir.nodes[1].matrix[13], 2.0, 1e-12) &&
           feq(mir.nodes[1].matrix[14], 3.0, 1e-12) &&
           feq(mir.nodes[1].matrix[0], 1.0, 1e-12) &&
           feq(mir.nodes[1].matrix[5], 1.0, 1e-12) &&
           feq(mir.nodes[1].matrix[10], 1.0, 1e-12) &&
           feq(mir.nodes[1].matrix[15], 1.0, 1e-12),
           "matrix node conjugated M -> RMR (translation x negated)");

        /* Cubic rotation output: same linear q map on every group,
         * including the six tangent vectors; no normalization. */
        rot = read_f32_accessor(&src, 4);
        rotm = read_f32_accessor(&mir, 4);
        {
            int g;
            for (g = 0; g < 9; ++g) {
                CK(feq(rotm[g * 4 + 0], rot[g * 4 + 0], 1e-6) &&
                   feq(rotm[g * 4 + 1], -rot[g * 4 + 1], 1e-6) &&
                   feq(rotm[g * 4 + 2], -rot[g * 4 + 2], 1e-6) &&
                   feq(rotm[g * 4 + 3], rot[g * 4 + 3], 1e-6),
                   "cubic group %d q-mapped (incl. tangents)", g);
            }
            /* The non-unit out-tangent (0,0,0,0.5) receives the same Q4
             * linear map as values (which leaves w unchanged); it must stay
             * a raw derivative rather than being normalized to (0,0,0,1). */
            CK(feq(rotm[2 * 4 + 3], 0.5, 1e-6),
               "cubic out-tangent kept as raw derivative (w=0.5, not normalized)");
        }

        /* Source untouched after the clone transform. */
        CK(feq(src.nodes[0].rotation[2], 0.17364817766693033, 1e-12),
           "source node rotation unchanged");
        {
            double *p = read_f32_accessor(&src, 0);
            CK(feq(p[3], 2.0, 1e-6), "source position payload unchanged");
            free(p);
        }

        /* Mirrored model is independently writable and readable. */
        tg3_write_options_init(&wo);
        wo.write_binary = 1; wo.pretty_print = 0;
        rc = tg3_write_to_memory(&mir, &es2, &wd, &wl, &wo);
        CK(rc == TG3_OK && wl > 100, "mirrored model writes GLB rc=%d", (int)rc);
        if (rc == TG3_OK) {
            tg3_error_stack es3;
            tg3_error_stack_init(&es3);
            rc = tg3_parse_glb(&reread, &es3, wd, wl, NULL, 0, &po);
            CK(rc == TG3_OK, "written GLB reads back rc=%d", (int)rc);
            if (rc == TG3_OK) {
                double *q = read_f32_accessor(&reread, 0);
                CK(feq(q[3], -2.0, 1e-6), "readback mirrored position");
                free(q);
            }
            tg3_error_stack_free(&es3);
        }
        tg3_write_free(wd, &wo);

        /* Double mirror restores the original geometry and indices. */
        rc = tg3_mirror_x(&mir, &twice, &es2, NULL);
        CK(rc == TG3_OK, "second mirror rc=%d", (int)rc);
        if (rc == TG3_OK) {
            pt = read_f32_accessor(&twice, 0);
            CK(feq(pt[3], 2.0, 1e-6) && feq(pt[6], 0.5, 1e-6),
               "double mirror restores positions");
            {
                double *it = read_u16_accessor(&twice, 3);
                CK(it[0] == 0 && it[1] == 1 && it[2] == 2,
                   "double mirror restores winding");
                free(it);
            }
            {
                double *rt = read_f32_accessor(&twice, 4);
                int g;
                for (g = 0; g < 36; ++g)
                    CK(feq(rt[g], rot[g], 1e-6),
                       "double mirror restores cubic data component %d", g);
                free(rt);
            }
            free(pt);
            tg3_model_free(&twice);
        }

        free(pm); free(nm); free(tm); free(idxm); free(rotm);
    }

    free(p0); free(n0); free(t0); free(idx); free(rot);
    free(glb);
    tg3_model_free(&src);
    tg3_model_free(&mir);
    if (reread.arena_) tg3_model_free(&reread);
    tg3_error_stack_free(&es);
    tg3_error_stack_free(&es2);
}

/* ---------------- rejection cases (in-memory JSON) ---------------- */

static void expect_rejected(const char *name, const char *json) {
    tg3_model m, dst;
    tg3_error_stack es, es2;
    tg3_parse_options po;
    tg3_error_code rc;
    memset(&m, 0, sizeof(m));
    memset(&dst, 0, sizeof(dst));
    tg3_error_stack_init(&es);
    tg3_error_stack_init(&es2);
    tg3_parse_options_init(&po);
    rc = tg3_parse(&m, &es, (const uint8_t *)json, strlen(json), NULL, 0, &po);
    CK(rc == TG3_OK, "%s fixture parses rc=%d", name, (int)rc);
    if (rc == TG3_OK) {
        rc = tg3_mirror_x(&m, &dst, &es2, NULL);
        CK(rc == TG3_ERR_TRANSFORM_UNSUPPORTED,
           "%s rejected with code 90, got %d", name, (int)rc);
        CK(tg3_errors_has_error(&es2), "%s diagnostic recorded", name);
        CK(dst.arena_ == NULL, "%s dst empty on failure", name);
    }
    tg3_error_stack_free(&es);
    tg3_error_stack_free(&es2);
    tg3_model_free(&m);
}

static void test_rejections(void) {
    expect_rejected("draco",
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"extensionsRequired\":[\"KHR_draco_mesh_compression\"],"
        "\"accessors\":[{\"type\":\"VEC3\",\"componentType\":5126,\"count\":3}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}");
    expect_rejected("triangle-strip",
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"accessors\":[{\"type\":\"VEC3\",\"componentType\":5126,\"count\":3}],"
        "\"meshes\":[{\"primitives\":[{\"mode\":5,\"attributes\":{\"POSITION\":0}}]}]}");
    expect_rejected("non-float-normal",
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"accessors\":["
        "{\"type\":\"VEC3\",\"componentType\":5126,\"count\":3},"
        "{\"type\":\"VEC3\",\"componentType\":5123,\"count\":3}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1}}]}]}");
    expect_rejected("shared-conflict",
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"accessors\":["
        "{\"type\":\"VEC4\",\"componentType\":5126,\"count\":9},"
        "{\"type\":\"SCALAR\",\"componentType\":5126,\"count\":3},"
        "{\"type\":\"VEC3\",\"componentType\":5126,\"count\":3}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":2,\"TANGENT\":0}}]}],"
        "\"nodes\":[{\"name\":\"n\"}],"
        "\"animations\":[{\"channels\":[{\"sampler\":0,"
        "\"target\":{\"node\":0,\"path\":\"rotation\"}}],"
        "\"samplers\":[{\"input\":1,\"output\":0}]}]}");
    {
        tg3_model m;
        tg3_error_stack es;
        tg3_error_code rc;
        memset(&m, 0, sizeof(m));
        tg3_error_stack_init(&es);
        rc = tg3_mirror_x(NULL, &m, &es, NULL);
        CK(rc != TG3_OK, "NULL source rejected");
        tg3_error_stack_free(&es);
    }
}

int main(void) {
    printf("== tester_v3_mirror: tg3_mirror_x API ==\n");
    test_mirror_contract();
    test_rejections();
    printf("mirror tester: %d checks, %d failures\n", g_checks, g_failures);
    if (g_failures == 0) {
        printf("TESTER_V3_MIRROR_PASS\n");
        return 0;
    }
    printf("TESTER_V3_MIRROR_FAIL\n");
    return 1;
}
