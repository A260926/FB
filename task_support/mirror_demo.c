/*
 * mirror_demo.c — self-contained X-axis mirror showcase + independent
 * verification for the TinyGLTF v3 tg3_mirror_x() transform.
 *
 * Build (see task_support/mirror_check.sh):
 *   cc -O2 -std=c11 -Wall -Wextra -I. \
 *      task_support/mirror_demo.c tiny_gltf_v3.c -lm -o mirror_demo
 *   ./mirror_demo [output_dir]
 *
 * The program hand-builds a glTF 2.0 GLB in memory that exercises:
 *   - one mesh shared by two nodes (SharedAsymTriangle on PropL/PropR);
 *   - an asymmetric indexed triangle with float POSITION/NORMAL/TANGENT
 *     in a byte-strided (interleaved) bufferView;
 *   - morph targets (POSITION + NORMAL deltas);
 *   - an unindexed triangle;
 *   - a sparse POSITION accessor (base + sparse overrides);
 *   - a skinned 4-vertex arm with JOINTS_0/WEIGHTS_0, two joints and
 *     MAT4 inverse bind matrices in original joint order;
 *   - TRS nodes, one explicit matrix node, a hierarchy;
 *   - STEP (PropR rotation), LINEAR (Bone1 translation) and
 *     CUBICSPLINE (Bone0 rotation, with non-zero in/out tangents) tracks.
 *
 * It then: mirrors with the library, writes GLB + embedded JSON glTF,
 * reads both back, mirrors the readback a second time, and checks the
 * results with its own hand-rolled matrix/quaternion/Hermite/skinning
 * math (nothing here calls the library's transform or matrix helpers):
 *   - every node world matrix at keyframes and intermediate times is
 *     R * M * R (R = diag(-1,1,1)) between source and mirror;
 *   - independently sampled bone world points are reflected;
 *   - triangle normals recomputed from the rewound indices match the
 *     reflected stored normals / reflected original face normal;
 *   - sparse/interleaved/shared accessor data is mapped exactly once;
 *   - mirroring twice returns to the source geometry and matrices;
 *   - unsupported structures (Draco, LINES, quantized POSITION,
 *     conflicting shared accessor, meshopt extension) are rejected;
 *   - the source model is never mutated and still serializes.
 *
 * Exit code 0 = all checks passed.
 */

#include "tiny_gltf_v3.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include <stdarg.h>
#include <sys/stat.h>

/* ------------------------------------------------------------------ */
/* Small test harness                                                  */
/* ------------------------------------------------------------------ */

static int g_checks = 0;
static int g_failures = 0;

static void check_fail(const char *file, int line, const char *fmt, ...) {
    va_list ap;
    printf("  [FAIL] %s:%d: ", file, line);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}

#define CK(cond, ...) do { \
    g_checks++; \
    if (!(cond)) { g_failures++; check_fail(__FILE__, __LINE__, __VA_ARGS__); } \
} while (0)

static int approx_tol(double a, double b, double tol) {
    double d = fabs(a - b);
    double s = fmax(1.0, fmax(fabs(a), fabs(b)));
    return d <= tol * s + 1e-12;
}

static int ck_vec3(const double a[3], const double b[3], double tol,
                   const char *what) {
    int ok = approx_tol(a[0], b[0], tol) && approx_tol(a[1], b[1], tol) &&
             approx_tol(a[2], b[2], tol);
    if (!ok) {
        printf("  [FAIL] %s = (%.9g, %.9g, %.9g) expected (%.9g, %.9g, %.9g)\n",
               what, a[0], a[1], a[2], b[0], b[1], b[2]);
        g_failures++;
    }
    g_checks++;
    return ok;
}

/* ------------------------------------------------------------------ */
/* Little-endian byte / dynamic buffers                                */
/* ------------------------------------------------------------------ */

typedef struct {
    uint8_t *p;
    size_t n, cap;
} BB;

static void bb_reserve(BB *b, size_t add) {
    if (b->n + add <= b->cap) return;
    size_t cap = b->cap ? b->cap : 4096;
    while (cap < b->n + add) cap *= 2;
    b->p = (uint8_t *)realloc(b->p, cap);
    if (!b->p) { fprintf(stderr, "OOM in BB\n"); exit(3); }
    b->cap = cap;
}

static void bb_bytes(BB *b, const void *d, size_t n) {
    bb_reserve(b, n);
    memcpy(b->p + b->n, d, n);
    b->n += n;
}

static void bb_pad4(BB *b) {
    static const uint8_t zeros[4] = {0, 0, 0, 0};
    size_t pad = (4u - (b->n & 3u)) & 3u;
    if (pad) bb_bytes(b, zeros, pad);
}

static void put_u32le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void bb_u16(BB *b, uint16_t v) {
    uint8_t t[2];
    t[0] = (uint8_t)(v & 0xFFu);
    t[1] = (uint8_t)((v >> 8) & 0xFFu);
    bb_bytes(b, t, 2);
}

static void bb_u8(BB *b, uint8_t v) { bb_bytes(b, &v, 1); }

static void bb_f32(BB *b, float v) {
    uint32_t u;
    memcpy(&u, &v, 4);
    uint8_t t[4];
    put_u32le(t, u);
    bb_bytes(b, t, 4);
}

typedef struct {
    char *s;
    size_t n, cap;
} JB;

static void jf(JB *j, const char *fmt, ...) {
    va_list ap, ap2;
    int n;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) n = 0;
    if (j->n + (size_t)n + 1 > j->cap) {
        size_t cap = j->cap ? j->cap : 4096;
        while (cap < j->n + (size_t)n + 1) cap *= 2;
        j->s = (char *)realloc(j->s, cap);
        if (!j->s) { fprintf(stderr, "OOM in JB\n"); exit(3); }
        j->cap = cap;
    }
    vsnprintf(j->s + j->n, j->cap - j->n, fmt, ap2);
    va_end(ap2);
    j->n += (size_t)n;
}

static void write_file(const char *path, const uint8_t *data, uint64_t len) {
    FILE *f = fopen(path, "wb");
    if (!f) { fprintf(stderr, "cannot open %s for writing\n", path); exit(4); }
    if (len && fwrite(data, 1, (size_t)len, f) != (size_t)len) {
        fprintf(stderr, "short write to %s\n", path); exit(4);
    }
    fclose(f);
}

/* Assemble a GLB container from a JSON text and a binary buffer. */
static void assemble_glb(const char *json, size_t json_len, const BB *bin,
                         uint8_t **out, uint64_t *out_len) {
    size_t json_pad = (4u - (json_len & 3u)) & 3u;
    size_t bin_pad = (4u - (bin->n & 3u)) & 3u;
    uint32_t json_chunk = (uint32_t)(json_len + json_pad);
    uint32_t bin_chunk = (uint32_t)(bin->n + bin_pad);
    uint32_t total = 12u + 8u + json_chunk + 8u + bin_chunk;
    uint8_t *g = (uint8_t *)malloc(total);
    size_t o = 0;
    if (!g) { fprintf(stderr, "OOM GLB\n"); exit(3); }
    /* header */
    put_u32le(g + o, 0x46546C67u); o += 4; /* "glTF" */
    put_u32le(g + o, 2u); o += 4;
    put_u32le(g + o, total); o += 4;
    /* JSON chunk */
    put_u32le(g + o, json_chunk); o += 4;
    memcpy(g + o, "JSON", 4); o += 4;
    memcpy(g + o, json, json_len); o += json_len;
    memset(g + o, ' ', json_pad); o += json_pad;
    /* BIN chunk */
    put_u32le(g + o, bin_chunk); o += 4;
    memcpy(g + o, "BIN\0", 4); o += 4;
    memcpy(g + o, bin->p, bin->n); o += bin->n;
    memset(g + o, 0, bin_pad); o += bin_pad;
    CK(o == total, "GLB assembly size %zu == %u", o, total);
    *out = g;
    *out_len = (uint64_t)total;
}

/* ------------------------------------------------------------------ */
/* Hand-rolled linear algebra (column-major glTF matrices)             */
/* ------------------------------------------------------------------ */

typedef struct { double m[16]; } M4;

static void m4_id(M4 *o) {
    memset(o, 0, sizeof(*o));
    o->m[0] = o->m[5] = o->m[10] = o->m[15] = 1.0;
}

static void m4_mul(M4 *o, const M4 *a, const M4 *b) {
    M4 t;
    int c, r, k;
    for (c = 0; c < 4; ++c)
        for (r = 0; r < 4; ++r) {
            double sum = 0.0;
            for (k = 0; k < 4; ++k)
                sum += a->m[k * 4 + r] * b->m[c * 4 + k];
            t.m[c * 4 + r] = sum;
        }
    *o = t;
}

static void m4_from_trs(M4 *o, const double t[3], const double q[4],
                        const double s[3]) {
    double x = q[0], y = q[1], z = q[2], w = q[3];
    double n = sqrt(x * x + y * y + z * z + w * w);
    if (n > 1e-12) { x /= n; y /= n; z /= n; w /= n; }
    memset(o, 0, sizeof(*o));
    o->m[0] = (1.0 - 2.0 * (y * y + z * z)) * s[0];
    o->m[1] = (2.0 * (x * y + w * z)) * s[0];
    o->m[2] = (2.0 * (x * z - w * y)) * s[0];
    o->m[4] = (2.0 * (x * y - w * z)) * s[1];
    o->m[5] = (1.0 - 2.0 * (x * x + z * z)) * s[1];
    o->m[6] = (2.0 * (y * z + w * x)) * s[1];
    o->m[8] = (2.0 * (x * z + w * y)) * s[2];
    o->m[9] = (2.0 * (y * z - w * x)) * s[2];
    o->m[10] = (1.0 - 2.0 * (x * x + y * y)) * s[2];
    o->m[12] = t[0];
    o->m[13] = t[1];
    o->m[14] = t[2];
    o->m[15] = 1.0;
}

static void m4_reflect_x_conj(M4 *o, const M4 *m) {
    static const int flip[] = {1, 2, 3, 4, 8, 12};
    int i;
    *o = *m;
    for (i = 0; i < 6; ++i) o->m[flip[i]] = -o->m[flip[i]];
}

static void m4_point(const M4 *m, const double p[3], double out[3]) {
    double x = p[0], y = p[1], z = p[2];
    double w = m->m[3] * x + m->m[7] * y + m->m[11] * z + m->m[15];
    double ox = m->m[0] * x + m->m[4] * y + m->m[8] * z + m->m[12];
    double oy = m->m[1] * x + m->m[5] * y + m->m[9] * z + m->m[13];
    double oz = m->m[2] * x + m->m[6] * y + m->m[10] * z + m->m[14];
    if (fabs(w) > 1e-15) { ox /= w; oy /= w; oz /= w; }
    out[0] = ox; out[1] = oy; out[2] = oz;
}

static void v3_sub(const double a[3], const double b[3], double o[3]) {
    o[0] = a[0] - b[0]; o[1] = a[1] - b[1]; o[2] = a[2] - b[2];
}

static void v3_cross(const double a[3], const double b[3], double o[3]) {
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}

static void v3_norm(double v[3]) {
    double l = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 1e-15) { v[0] /= l; v[1] /= l; v[2] /= l; }
}

static void q_rot_y(double deg, double q[4]) {
    double a = deg * 3.14159265358979323846 / 180.0 * 0.5;
    q[0] = 0.0; q[1] = sin(a); q[2] = 0.0; q[3] = cos(a);
}

static void q_rot_z(double deg, double q[4]) {
    double a = deg * 3.14159265358979323846 / 180.0 * 0.5;
    q[0] = 0.0; q[1] = 0.0; q[2] = sin(a); q[3] = cos(a);
}

/* ------------------------------------------------------------------ */
/* Accessor reader with sparse + strided/interleaved support            */
/* ------------------------------------------------------------------ */

static uint64_t demo_read_index(const uint8_t *p, int ct) {
    switch (ct) {
        case 5121: return p[0];
        case 5123: return (uint64_t)p[0] | ((uint64_t)p[1] << 8);
        case 5125:
            return (uint64_t)p[0] | ((uint64_t)p[1] << 8) |
                   ((uint64_t)p[2] << 16) | ((uint64_t)p[3] << 24);
        default: return 0;
    }
}

static int demo_decode_component(const uint8_t *p, int ct, double *out) {
    switch (ct) {
        case 5120: { int8_t v; memcpy(&v, p, 1); *out = (double)v; return 1; }
        case 5121: *out = (double)p[0]; return 1;
        case 5122: { int16_t v = (int16_t)(p[0] | (p[1] << 8)); *out = (double)v; return 1; }
        case 5123: *out = (double)(uint16_t)(p[0] | (p[1] << 8)); return 1;
        case 5124: { int32_t v; uint32_t u = (uint32_t)(p[0] | (p[1] << 8) |
                      (p[2] << 16) | ((uint32_t)p[3] << 24)); memcpy(&v, &u, 4);
                     *out = (double)v; return 1; }
        case 5125:
            *out = (double)(uint32_t)(p[0] | (p[1] << 8) | (p[2] << 16) |
                                      ((uint32_t)p[3] << 24));
            return 1;
        case 5126: { float f; uint32_t u = (uint32_t)(p[0] | (p[1] << 8) |
                         (p[2] << 16) | ((uint32_t)p[3] << 24)); memcpy(&f, &u, 4);
                     *out = (double)f; return 1; }
        case 5130: { double d; memcpy(&d, p, 8); *out = d; return 1; }
        default: return 0;
    }
}

/* Materialize an accessor's effective values (sparse overrides applied)
 * into a freshly malloc'd array of count*num_components doubles. */
static double *acc_materialize(const tg3_model *m, int ai) {
    const tg3_accessor *a = &m->accessors[ai];
    int nc = tg3_num_components(a->type);
    int cs = tg3_component_size(a->component_type);
    size_t total = (size_t)a->count * (size_t)nc;
    double *out = (double *)calloc(total ? total : 1, sizeof(double));
    int64_t *ov = NULL;
    const uint8_t *base = NULL;
    int stride = cs * nc;
    const uint8_t *svals = NULL;
    int sv_stride = cs * nc;

    if (a->sparse.is_sparse) {
        uint64_t k, sc = (uint64_t)a->sparse.count;
        ov = (int64_t *)malloc((size_t)a->count * sizeof(int64_t));
        for (uint64_t i = 0; i < a->count; ++i) ov[i] = -1;
        if (a->sparse.indices.buffer_view >= 0) {
            const tg3_buffer_view *sibv = &m->buffer_views[a->sparse.indices.buffer_view];
            const tg3_buffer *sib = &m->buffers[sibv->buffer];
            int sics = tg3_component_size(a->sparse.indices.component_type);
            const uint8_t *sip = sib->data.data + sibv->byte_offset +
                                 a->sparse.indices.byte_offset;
            for (k = 0; k < sc; ++k) {
                uint64_t idx = demo_read_index(sip + k * (uint64_t)sics,
                                               a->sparse.indices.component_type);
                if (idx < a->count) ov[idx] = (int64_t)k;
            }
        }
        if (a->sparse.values.buffer_view >= 0) {
            const tg3_buffer_view *svbv = &m->buffer_views[a->sparse.values.buffer_view];
            const tg3_buffer *svb = &m->buffers[svbv->buffer];
            svals = svb->data.data + svbv->byte_offset +
                    a->sparse.values.byte_offset;
        }
    }
    if (a->buffer_view >= 0) {
        const tg3_buffer_view *bv = &m->buffer_views[a->buffer_view];
        const tg3_buffer *b = &m->buffers[bv->buffer];
        base = b->data.data + bv->byte_offset + a->byte_offset;
        if (bv->byte_stride > 0) stride = (int)bv->byte_stride;
    }
    for (uint64_t i = 0; i < a->count; ++i) {
        int override = ov ? (int)ov[i] : -1;
        for (int c = 0; c < nc; ++c) {
            const uint8_t *p;
            if (override >= 0 && svals)
                p = svals + (uint64_t)override * (uint64_t)sv_stride +
                    (uint64_t)c * (uint64_t)cs;
            else if (base)
                p = base + i * (uint64_t)stride + (uint64_t)c * (uint64_t)cs;
            else
                continue;
            demo_decode_component(p, a->component_type,
                                  &out[i * (uint64_t)nc + c]);
        }
    }
    free(ov);
    return out;
}

/* ------------------------------------------------------------------ */
/* Independent animation sampling (STEP / LINEAR / CUBICSPLINE)        */
/* ------------------------------------------------------------------ */

static int interpolation_is_cubic(const tg3_animation_sampler *s) {
    return s->interpolation.len == 11 &&
           memcmp(s->interpolation.data, "CUBICSPLINE", 11) == 0;
}
static int interpolation_is_step(const tg3_animation_sampler *s) {
    return s->interpolation.len == 4 &&
           memcmp(s->interpolation.data, "STEP", 4) == 0;
}

/* Sample one channel at time t into out[nc] (nc = 3 translation/scale
 * or 4 rotation). Uses the same Hermite definition as glTF. */
static void sample_channel(const tg3_model *m, int anim_i, int ch_i,
                          double t, double *out, int nc) {
    const tg3_animation *an = &m->animations[anim_i];
    const tg3_animation_channel *ch = &an->channels[ch_i];
    const tg3_animation_sampler *s = &an->samplers[ch->sampler];
    double *times = acc_materialize(m, s->input);
    double *vals = acc_materialize(m, s->output);
    uint32_t nkeys = m->accessors[s->input].count;
    uint32_t k;
    memset(out, 0, (size_t)nc * sizeof(double));
    if (nkeys == 0) { free(times); free(vals); return; }

    if (t <= times[0]) {
        uint32_t base = interpolation_is_cubic(s) ? nc : 0;
        for (int c = 0; c < nc; ++c) out[c] = vals[base + c];
        free(times); free(vals); return;
    }
    if (t >= times[nkeys - 1]) {
        uint32_t base = interpolation_is_cubic(s)
                            ? (nkeys - 1u) * 3u * (uint32_t)nc + (uint32_t)nc
                            : (nkeys - 1u) * (uint32_t)nc;
        for (int c = 0; c < nc; ++c) out[c] = vals[base + c];
        free(times); free(vals); return;
    }
    uint32_t seg = 0;
    for (k = 0; k + 1 < nkeys; ++k) {
        if (t >= times[k] && t < times[k + 1]) { seg = k; break; }
        seg = k;
    }
    double t0 = times[seg], t1 = times[seg + 1];
    double u = (t - t0) / (t1 - t0);
    double dt = t1 - t0;
    if (interpolation_is_cubic(s)) {
        /* per key: [inTangent(nc), value(nc), outTangent(nc)] */
        const double *v0 = &vals[(size_t)seg * 3u * nc + nc];
        const double *o0 = &vals[(size_t)seg * 3u * nc + 2u * nc];
        const double *v1 = &vals[(size_t)(seg + 1) * 3u * nc + nc];
        const double *i1 = &vals[(size_t)(seg + 1) * 3u * nc];
        double h00 = 2.0 * u * u * u - 3.0 * u * u + 1.0;
        double h10 = u * u * u - 2.0 * u * u + u;
        double h01 = -2.0 * u * u * u + 3.0 * u * u;
        double h11 = u * u * u - u * u;
        for (int c = 0; c < nc; ++c)
            out[c] = h00 * v0[c] + h10 * dt * o0[c] +
                     h01 * v1[c] + h11 * dt * i1[c];
    } else if (interpolation_is_step(s)) {
        for (int c = 0; c < nc; ++c) out[c] = vals[(size_t)seg * nc + c];
    } else {
        for (int c = 0; c < nc; ++c) {
            double a = vals[(size_t)seg * nc + c];
            double b = vals[(size_t)(seg + 1) * nc + c];
            out[c] = a + (b - a) * u;
        }
    }
    free(times);
    free(vals);
}

typedef struct {
    int has_t, has_q, has_s;
    double t[3], q[4], s[3];
} Pose;

static void build_poses(const tg3_model *m, double t, Pose *poses) {
    uint32_t ai, ci;
    memset(poses, 0, (size_t)m->nodes_count * sizeof(Pose));
    for (ai = 0; ai < m->animations_count; ++ai) {
        const tg3_animation *an = &m->animations[ai];
        for (ci = 0; ci < an->channels_count; ++ci) {
            const tg3_animation_channel *ch = &an->channels[ci];
            int ni = ch->target.node;
            if (ni < 0 || (uint32_t)ni >= m->nodes_count) continue;
            if (tg3_str_equals_cstr(ch->target.path, "translation")) {
                sample_channel(m, (int)ai, (int)ci, t, poses[ni].t, 3);
                poses[ni].has_t = 1;
            } else if (tg3_str_equals_cstr(ch->target.path, "rotation")) {
                sample_channel(m, (int)ai, (int)ci, t, poses[ni].q, 4);
                poses[ni].has_q = 1;
            } else if (tg3_str_equals_cstr(ch->target.path, "scale")) {
                sample_channel(m, (int)ai, (int)ci, t, poses[ni].s, 3);
                poses[ni].has_s = 1;
            }
            /* weights tracks do not affect node transforms here */
        }
    }
}

static void node_local_matrix(const tg3_model *m, int ni, const Pose *p,
                              M4 *out) {
    const tg3_node *n = &m->nodes[ni];
    if (n->has_matrix) {
        memcpy(out->m, n->matrix, sizeof(out->m));
        return;
    }
    double t[3] = {n->translation[0], n->translation[1], n->translation[2]};
    double q[4] = {n->rotation[0], n->rotation[1], n->rotation[2], n->rotation[3]};
    double s[3] = {n->scale[0], n->scale[1], n->scale[2]};
    if (p[ni].has_t) memcpy(t, p[ni].t, sizeof(t));
    if (p[ni].has_q) memcpy(q, p[ni].q, sizeof(q));
    if (p[ni].has_s) memcpy(s, p[ni].s, sizeof(s));
    m4_from_trs(out, t, q, s);
}

static void eval_walk(const tg3_model *m, int ni, const M4 *parent,
                      const Pose *poses, M4 *world) {
    M4 loc, w;
    uint32_t i;
    node_local_matrix(m, ni, poses, &loc);
    if (parent) m4_mul(&w, parent, &loc);
    else w = loc;
    world[ni] = w;
    for (i = 0; i < m->nodes[ni].children_count; ++i)
        eval_walk(m, m->nodes[ni].children[i], &w, poses, world);
}

static M4 *eval_worlds(const tg3_model *m, double t) {
    Pose *poses = (Pose *)calloc(m->nodes_count ? m->nodes_count : 1,
                                 sizeof(Pose));
    M4 *world = (M4 *)calloc(m->nodes_count ? m->nodes_count : 1, sizeof(M4));
    int scene = m->default_scene >= 0 ? m->default_scene : 0;
    uint32_t i;
    build_poses(m, t, poses);
    if (m->scenes_count > 0 && (uint32_t)scene < m->scenes_count) {
        const tg3_scene *sc = &m->scenes[scene];
        for (i = 0; i < sc->nodes_count; ++i)
            eval_walk(m, sc->nodes[i], NULL, poses, world);
    }
    free(poses);
    return world;
}

/* ------------------------------------------------------------------ */
/* Showcase model construction                                         */
/* ------------------------------------------------------------------ */

/* Raw authored data (also used by the non-mutation check). */
static const double STAR_P[3][3] = {
    {0.0, 0.0, 0.0},
    {2.0, 0.0, 0.5},
    {0.5, 1.5, 0.0}
};
static const float STAR_T[3][4] = {
    {1.0f, 0.0f, 0.0f, 1.0f},
    {0.0f, 1.0f, 0.0f, -1.0f},
    {0.5f, 0.5f, 0.70710678f, 1.0f}
};

/* Buffer view / accessor index map (see JSON emission below). */
enum {
    BV_STAR = 0, BV_IDX, BV_MPOS, BV_MNRM, BV_UPOS, BV_UNRM,
    BV_SBASE, BV_SIDX, BV_SVAL, BV_SKIN, BV_SKINPOS, BV_SKINNRM,
    BV_IBM, BV_TCUB, BV_ROTCUB, BV_TLIN, BV_TRA, BV_TSTEP, BV_ROTSTEP,
    BV_COUNT
};
enum {
    A_STARPOS = 0, A_STARNRM, A_STARTAN, A_STARIDX, A_MPOS, A_MNRM,
    A_UPOS, A_UNRM, A_SPOS, A_JOINTS, A_WEIGHTS, A_SKINPOS, A_SKINNRM,
    A_IBM, A_TCUB, A_ROTCUB, A_TLIN, A_TRA, A_TSTEP, A_ROTSTEP,
    A_COUNT
};

static void build_showcase_glb(uint8_t **out, uint64_t *out_len) {
    BB bin;
    JB json;
    size_t bv_off[BV_COUNT], bv_len[BV_COUNT];
    double star_n[3];
    uint32_t i;
    memset(&bin, 0, sizeof(bin));
    memset(&json, 0, sizeof(json));

    /* Star face normal from the authored winding [0,1,2]. */
    {
        double e1[3], e2[3];
        v3_sub(STAR_P[1], STAR_P[0], e1);
        v3_sub(STAR_P[2], STAR_P[0], e2);
        v3_cross(e1, e2, star_n);
        v3_norm(star_n);
    }

    /* BV_STAR: interleaved POSITION(3f) NORMAL(3f) TANGENT(4f), stride 40 */
    bv_off[BV_STAR] = bin.n;
    for (i = 0; i < 3; ++i) {
        bb_f32(&bin, (float)STAR_P[i][0]);
        bb_f32(&bin, (float)STAR_P[i][1]);
        bb_f32(&bin, (float)STAR_P[i][2]);
        bb_f32(&bin, (float)star_n[0]);
        bb_f32(&bin, (float)star_n[1]);
        bb_f32(&bin, (float)star_n[2]);
        bb_f32(&bin, STAR_T[i][0]);
        bb_f32(&bin, STAR_T[i][1]);
        bb_f32(&bin, STAR_T[i][2]);
        bb_f32(&bin, STAR_T[i][3]);
    }
    bv_len[BV_STAR] = bin.n - bv_off[BV_STAR];
    bb_pad4(&bin);

    /* BV_IDX: star indices u16 [0,1,2] */
    bv_off[BV_IDX] = bin.n;
    bb_u16(&bin, 0); bb_u16(&bin, 1); bb_u16(&bin, 2);
    bv_len[BV_IDX] = bin.n - bv_off[BV_IDX];
    bb_pad4(&bin);

    /* Morph target deltas. */
    bv_off[BV_MPOS] = bin.n;
    {
        const float d[3][3] = {{0.1f, 0.0f, 0.0f},
                               {-0.2f, 0.3f, 0.0f},
                               {0.0f, 0.0f, -0.4f}};
        for (i = 0; i < 3; ++i)
            for (int c = 0; c < 3; ++c) bb_f32(&bin, d[i][c]);
    }
    bv_len[BV_MPOS] = bin.n - bv_off[BV_MPOS];
    bb_pad4(&bin);

    bv_off[BV_MNRM] = bin.n;
    {
        const float d[3][3] = {{0.0f, 0.1f, 0.0f},
                               {0.1f, 0.0f, 0.0f},
                               {0.0f, 0.0f, 0.2f}};
        for (i = 0; i < 3; ++i)
            for (int c = 0; c < 3; ++c) bb_f32(&bin, d[i][c]);
    }
    bv_len[BV_MNRM] = bin.n - bv_off[BV_MNRM];
    bb_pad4(&bin);

    /* Unindexed triangle. */
    bv_off[BV_UPOS] = bin.n;
    {
        const float p[3][3] = {{-1.0f, 0.0f, 0.0f},
                               {1.0f, 0.0f, 0.0f},
                               {0.0f, 1.0f, 0.0f}};
        for (i = 0; i < 3; ++i)
            for (int c = 0; c < 3; ++c) bb_f32(&bin, p[i][c]);
    }
    bv_len[BV_UPOS] = bin.n - bv_off[BV_UPOS];
    bb_pad4(&bin);

    bv_off[BV_UNRM] = bin.n;
    for (i = 0; i < 3; ++i) {
        bb_f32(&bin, 0.0f); bb_f32(&bin, 0.0f); bb_f32(&bin, 1.0f);
    }
    bv_len[BV_UNRM] = bin.n - bv_off[BV_UNRM];
    bb_pad4(&bin);

    /* Sparse POSITION: dense base triangle + one override at vertex 2. */
    bv_off[BV_SBASE] = bin.n;
    {
        const float p[3][3] = {{0.0f, 0.0f, 0.0f},
                               {1.0f, 0.0f, 0.0f},
                               {0.0f, 1.0f, 0.0f}};
        for (i = 0; i < 3; ++i)
            for (int c = 0; c < 3; ++c) bb_f32(&bin, p[i][c]);
    }
    bv_len[BV_SBASE] = bin.n - bv_off[BV_SBASE];
    bb_pad4(&bin);

    bv_off[BV_SIDX] = bin.n;
    bb_u16(&bin, 2);
    bv_len[BV_SIDX] = bin.n - bv_off[BV_SIDX];
    bb_pad4(&bin);

    bv_off[BV_SVAL] = bin.n;
    bb_f32(&bin, 0.25f); bb_f32(&bin, 0.75f); bb_f32(&bin, 0.5f);
    bv_len[BV_SVAL] = bin.n - bv_off[BV_SVAL];
    bb_pad4(&bin);

    /* Arm mesh interleaved JOINTS_0 (4 u8) + WEIGHTS_0 (4 f32), stride 20 */
    bv_off[BV_SKIN] = bin.n;
    {
        const uint8_t joints[4][4] = {{0, 0, 0, 0}, {0, 1, 0, 0},
                                      {0, 1, 0, 0}, {1, 0, 0, 0}};
        const float weights[4][4] = {{1.0f, 0.0f, 0.0f, 0.0f},
                                     {0.5f, 0.5f, 0.0f, 0.0f},
                                     {0.5f, 0.5f, 0.0f, 0.0f},
                                     {1.0f, 0.0f, 0.0f, 0.0f}};
        for (i = 0; i < 4; ++i) {
            for (int c = 0; c < 4; ++c) bb_u8(&bin, joints[i][c]);
            for (int c = 0; c < 4; ++c) bb_f32(&bin, weights[i][c]);
        }
    }
    bv_len[BV_SKIN] = bin.n - bv_off[BV_SKIN];
    bb_pad4(&bin);

    /* Arm bind positions (near the two-bone chain). */
    bv_off[BV_SKINPOS] = bin.n;
    {
        const float p[4][3] = {{0.0f, 0.45f, 0.0f},
                                {0.0f, 0.55f, 0.0f},
                                {0.0f, 1.05f, 0.0f},
                                {0.0f, 1.15f, 0.0f}};
        for (i = 0; i < 4; ++i)
            for (int c = 0; c < 3; ++c) bb_f32(&bin, p[i][c]);
    }
    bv_len[BV_SKINPOS] = bin.n - bv_off[BV_SKINPOS];
    bb_pad4(&bin);

    bv_off[BV_SKINNRM] = bin.n;
    for (i = 0; i < 4; ++i) {
        bb_f32(&bin, 0.0f); bb_f32(&bin, 0.0f); bb_f32(&bin, 1.0f);
    }
    bv_len[BV_SKINNRM] = bin.n - bv_off[BV_SKINNRM];
    bb_pad4(&bin);

    /* IBMs (one MAT4 accessor with count == joints count): bind worlds
     * are T(0,-1,0) for Bone0 and T(0,-0.4,0) for Bone1 (ArmRig
     * T(0,-1.5) * Bone0 T(0,0.5) * Bone1 T(0,0.6)); IBM = inverse. */
    bv_off[BV_IBM] = bin.n;
    {
        float m[16];
        M4 im;
        int c;
        m4_id(&im); im.m[13] = 1.0; /* IBM0 = T(0,1,0) */
        for (c = 0; c < 16; ++c) m[c] = (float)im.m[c];
        for (i = 0; i < 16; ++i) bb_f32(&bin, m[i]);
        m4_id(&im); im.m[13] = 0.4; /* IBM1 = T(0,0.4,0) */
        for (c = 0; c < 16; ++c) m[c] = (float)im.m[c];
        for (i = 0; i < 16; ++i) bb_f32(&bin, m[i]);
    }
    bv_len[BV_IBM] = bin.n - bv_off[BV_IBM];
    bb_pad4(&bin);

    /* Cubic rotation track for Bone0: times [0, .5, 1]. */
    bv_off[BV_TCUB] = bin.n;
    bb_f32(&bin, 0.0f); bb_f32(&bin, 0.5f); bb_f32(&bin, 1.0f);
    bv_len[BV_TCUB] = bin.n - bv_off[BV_TCUB];
    bb_pad4(&bin);

    bv_off[BV_ROTCUB] = bin.n;
    {
        double qid[4] = {0, 0, 0, 1};
        double q1[4]; q_rot_y(60.0, q1);
        double q2[4]; q_rot_y(-30.0, q2);
        /* key0: inTan(0), value=identity, outTan=(0,0,0,0.5) */
        float k0[3][4] = {
            {0, 0, 0, 0},
            {(float)qid[0], (float)qid[1], (float)qid[2], (float)qid[3]},
            {0, 0, 0, 0.5f}
        };
        /* key1: inTan=(.05,.1,0,-.05), value=RotY60, outTan=(-.05,.2,.1,0) */
        float k1[3][4] = {
            {0.05f, 0.1f, 0.0f, -0.05f},
            {(float)q1[0], (float)q1[1], (float)q1[2], (float)q1[3]},
            {-0.05f, 0.2f, 0.1f, 0.0f}
        };
        /* key2: inTan=(0,.1,-.1,0), value=RotY-30, outTan(0) */
        float k2[3][4] = {
            {0.0f, 0.1f, -0.1f, 0.0f},
            {(float)q2[0], (float)q2[1], (float)q2[2], (float)q2[3]},
            {0, 0, 0, 0}
        };
        const float *keys[3] = {&k0[0][0], &k1[0][0], &k2[0][0]};
        for (i = 0; i < 3; ++i)
            for (int j = 0; j < 12; ++j) bb_f32(&bin, keys[i][j]);
    }
    bv_len[BV_ROTCUB] = bin.n - bv_off[BV_ROTCUB];
    bb_pad4(&bin);

    /* LINEAR translation track for Bone1: times [0,1], values y .6 -> .9 */
    bv_off[BV_TLIN] = bin.n;
    bb_f32(&bin, 0.0f); bb_f32(&bin, 1.0f);
    bv_len[BV_TLIN] = bin.n - bv_off[BV_TLIN];
    bb_pad4(&bin);

    bv_off[BV_TRA] = bin.n;
    bb_f32(&bin, 0.0f); bb_f32(&bin, 0.6f); bb_f32(&bin, 0.0f);
    bb_f32(&bin, 0.0f); bb_f32(&bin, 0.9f); bb_f32(&bin, 0.0f);
    bv_len[BV_TRA] = bin.n - bv_off[BV_TRA];
    bb_pad4(&bin);

    /* STEP rotation track for PropR: times [0,.5], RotZ20 -> RotZ-45. */
    bv_off[BV_TSTEP] = bin.n;
    bb_f32(&bin, 0.0f); bb_f32(&bin, 0.5f);
    bv_len[BV_TSTEP] = bin.n - bv_off[BV_TSTEP];
    bb_pad4(&bin);

    bv_off[BV_ROTSTEP] = bin.n;
    {
        double qa[4], qb[4];
        q_rot_z(20.0, qa);
        q_rot_z(-45.0, qb);
        for (int c = 0; c < 4; ++c) bb_f32(&bin, (float)qa[c]);
        for (int c = 0; c < 4; ++c) bb_f32(&bin, (float)qb[c]);
    }
    bv_len[BV_ROTSTEP] = bin.n - bv_off[BV_ROTSTEP];
    bb_pad4(&bin);

    /* ---- JSON ---- */
    jf(&json, "{\"asset\":{\"version\":\"2.0\",\"generator\":\"mirror_demo\"},");
    jf(&json, "\"buffers\":[{\"byteLength\":%zu}],", bin.n);
    jf(&json, "\"bufferViews\":[");
    for (i = 0; i < BV_COUNT; ++i) {
        int target = (i == BV_STAR || i == BV_SKIN) ? 34962 :
                     (i == BV_IDX) ? 34963 : 0;
        jf(&json, "{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu",
           bv_off[i], bv_len[i]);
        if (i == BV_STAR) jf(&json, ",\"byteStride\":40,\"target\":34962");
        if (i == BV_SKIN) jf(&json, ",\"byteStride\":20,\"target\":34962");
        if (target == 34963 && i == BV_IDX) jf(&json, ",\"target\":34963");
        jf(&json, "}%s", i + 1 < BV_COUNT ? "," : "");
    }
    jf(&json, "],");

    jf(&json, "\"accessors\":[");
    /* 0 star position (BV_STAR off 0) */
    jf(&json, "{\"bufferView\":%d,\"byteOffset\":0,\"componentType\":5126,"
              "\"count\":3,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[2,1.5,0.5]},",
       BV_STAR);
    /* 1 star normal (off 12) */
    jf(&json, "{\"bufferView\":%d,\"byteOffset\":12,\"componentType\":5126,"
              "\"count\":3,\"type\":\"VEC3\"},", BV_STAR);
    /* 2 star tangent (off 24) */
    jf(&json, "{\"bufferView\":%d,\"byteOffset\":24,\"componentType\":5126,"
              "\"count\":3,\"type\":\"VEC4\"},", BV_STAR);
    /* 3 star indices */
    jf(&json, "{\"bufferView\":%d,\"byteOffset\":0,\"componentType\":5123,"
              "\"count\":3,\"type\":\"SCALAR\"},", BV_IDX);
    /* 4 morph pos */
    jf(&json, "{\"bufferView\":%d,\"componentType\":5126,\"count\":3,"
              "\"type\":\"VEC3\"},", BV_MPOS);
    /* 5 morph normal */
    jf(&json, "{\"bufferView\":%d,\"componentType\":5126,\"count\":3,"
              "\"type\":\"VEC3\"},", BV_MNRM);
    /* 6 unindexed pos */
    jf(&json, "{\"bufferView\":%d,\"componentType\":5126,\"count\":3,"
              "\"type\":\"VEC3\"},", BV_UPOS);
    /* 7 unindexed normal */
    jf(&json, "{\"bufferView\":%d,\"componentType\":5126,\"count\":3,"
              "\"type\":\"VEC3\"},", BV_UNRM);
    /* 8 sparse position */
    jf(&json, "{\"bufferView\":%d,\"componentType\":5126,\"count\":3,"
              "\"type\":\"VEC3\",\"sparse\":{\"count\":1,"
              "\"indices\":{\"bufferView\":%d,\"byteOffset\":0,"
              "\"componentType\":5123},"
              "\"values\":{\"bufferView\":%d,\"byteOffset\":0}}},",
       BV_SBASE, BV_SIDX, BV_SVAL);
    /* 9 joints */
    jf(&json, "{\"bufferView\":%d,\"byteOffset\":0,\"componentType\":5121,"
              "\"count\":4,\"type\":\"VEC4\"},", BV_SKIN);
    /* 10 weights */
    jf(&json, "{\"bufferView\":%d,\"byteOffset\":4,\"componentType\":5126,"
              "\"count\":4,\"type\":\"VEC4\"},", BV_SKIN);
    /* 11 skin pos */
    jf(&json, "{\"bufferView\":%d,\"componentType\":5126,\"count\":4,"
              "\"type\":\"VEC3\"},", BV_SKINPOS);
    /* 12 skin normal */
    jf(&json, "{\"bufferView\":%d,\"componentType\":5126,\"count\":4,"
              "\"type\":\"VEC3\"},", BV_SKINNRM);
    /* 13 skin inverse bind matrices: count == joints count (2) */
    jf(&json, "{\"bufferView\":%d,\"componentType\":5126,\"count\":2,"
              "\"type\":\"MAT4\"},", BV_IBM);
    /* 14 cubic times */
    jf(&json, "{\"bufferView\":%d,\"componentType\":5126,\"count\":3,"
              "\"type\":\"SCALAR\"},", BV_TCUB);
    /* 16 cubic rotation output: 3 keys * 3 vec4 */
    jf(&json, "{\"bufferView\":%d,\"componentType\":5126,\"count\":9,"
              "\"type\":\"VEC4\"},", BV_ROTCUB);
    /* 17 linear times */
    jf(&json, "{\"bufferView\":%d,\"componentType\":5126,\"count\":2,"
              "\"type\":\"SCALAR\"},", BV_TLIN);
    /* 18 linear translation values */
    jf(&json, "{\"bufferView\":%d,\"componentType\":5126,\"count\":2,"
              "\"type\":\"VEC3\"},", BV_TRA);
    /* 19 step times */
    jf(&json, "{\"bufferView\":%d,\"componentType\":5126,\"count\":2,"
              "\"type\":\"SCALAR\"},", BV_TSTEP);
    /* 20 step rotation values */
    jf(&json, "{\"bufferView\":%d,\"componentType\":5126,\"count\":2,"
              "\"type\":\"VEC4\"}]", BV_ROTSTEP);
    jf(&json, ",");

    jf(&json, "\"materials\":[{\"name\":\"PropMat\","
              "\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.8,0.2,0.2,1.0],"
              "\"metallicFactor\":0.1,\"roughnessFactor\":0.6}}],");

    jf(&json, "\"meshes\":[");
    /* 0 shared asymmetric tangent triangle with morph */
    jf(&json, "{\"name\":\"SharedAsymTriangle\",\"weights\":[0.35],"
              "\"primitives\":[{\"material\":0,"
              "\"attributes\":{\"POSITION\":%d,\"NORMAL\":%d,\"TANGENT\":%d},"
              "\"indices\":%d,"
              "\"targets\":[{\"POSITION\":%d,\"NORMAL\":%d}]}]},",
       A_STARPOS, A_STARNRM, A_STARTAN, A_STARIDX, A_MPOS, A_MNRM);
    /* 1 unindexed triangle */
    jf(&json, "{\"name\":\"UnindexedTri\",\"primitives\":[{"
              "\"attributes\":{\"POSITION\":%d,\"NORMAL\":%d}}]},",
       A_UPOS, A_UNRM);
    /* 2 sparse position triangle */
    jf(&json, "{\"name\":\"SparseTri\",\"primitives\":[{"
              "\"attributes\":{\"POSITION\":%d}}]},", A_SPOS);
    /* 3 skinned arm (the shared meshes array is closed by the jf below) */
    jf(&json, "{\"name\":\"ArmMesh\",\"primitives\":[{"
              "\"attributes\":{\"POSITION\":%d,\"NORMAL\":%d,"
              "\"JOINTS_0\":%d,\"WEIGHTS_0\":%d}}]}",
       A_SKINPOS, A_SKINNRM, A_JOINTS, A_WEIGHTS);
    jf(&json, "],");

    /* Nodes: 0 PropL (TRS, shared mesh0), 1 PropR (TRS + STEP rot track,
     * shared mesh0), 2 MatNode (explicit matrix, mesh1), 3 SparseNode
     * (mesh2), 4 ArmRig (parent of SkinMeshNode/Bone0), 5 SkinMeshNode
     * (mesh3 + skin0), 6 Bone0 (joint0, cubic rot), 7 Bone1 (joint1,
     * linear translation). */
    {
        double ql[4]; q_rot_y(30.0, ql);
        double qr0[4]; q_rot_z(20.0, qr0);
        M4 mm, tr, rx;
        m4_from_trs(&tr, (double[]){1.5, 1.0, -0.7},
                    (double[]){0, 0, 0, 1}, (double[]){1, 1, 1});
        /* RotX(45deg): q = (sin22.5,0,0,cos22.5) */
        m4_from_trs(&rx, (double[]){0, 0, 0},
                    (double[]){0.3826834323650898, 0, 0, 0.9238795325112867},
                    (double[]){1, 1, 1});
        m4_mul(&mm, &tr, &rx);
        jf(&json, "\"nodes\":[");
        jf(&json, "{\"name\":\"PropL\",\"mesh\":0,"
                  "\"translation\":[-2.0,0.5,0.25],"
                  "\"rotation\":[%.17g,%.17g,%.17g,%.17g],"
                  "\"scale\":[1.2,1.0,0.8]},",
           ql[0], ql[1], ql[2], ql[3]);
        jf(&json, "{\"name\":\"PropR\",\"mesh\":0,"
                  "\"translation\":[2.0,-0.5,0.0],"
                  "\"rotation\":[%.17g,%.17g,%.17g,%.17g],"
                  "\"scale\":[0.9,1.1,1.0]},",
           qr0[0], qr0[1], qr0[2], qr0[3]);
        jf(&json, "{\"name\":\"MatNode\",\"mesh\":1,\"matrix\":["
                  "%.17g,%.17g,%.17g,%.17g,"
                  "%.17g,%.17g,%.17g,%.17g,"
                  "%.17g,%.17g,%.17g,%.17g,"
                  "%.17g,%.17g,%.17g,%.17g]},",
           mm.m[0], mm.m[1], mm.m[2], mm.m[3],
           mm.m[4], mm.m[5], mm.m[6], mm.m[7],
           mm.m[8], mm.m[9], mm.m[10], mm.m[11],
           mm.m[12], mm.m[13], mm.m[14], mm.m[15]);
        jf(&json, "{\"name\":\"SparseNode\",\"mesh\":2,"
                  "\"translation\":[0.0,2.5,0.0]},");
        jf(&json, "{\"name\":\"ArmRig\",\"translation\":[0.0,-1.5,0.0],"
                  "\"children\":[5,6]},");
        jf(&json, "{\"name\":\"SkinMeshNode\",\"mesh\":3,\"skin\":0},");
        jf(&json, "{\"name\":\"Bone0\",\"translation\":[0.0,0.5,0.0],"
                  "\"children\":[7]},");
        jf(&json, "{\"name\":\"Bone1\",\"translation\":[0.0,0.6,0.0]}],");
    }

    jf(&json, "\"skins\":[{\"name\":\"ArmSkin\",\"joints\":[6,7],"
              "\"inverseBindMatrices\":%d}],", A_IBM);

    jf(&json, "\"animations\":[{\"name\":\"ShowcaseAnim\",\"channels\":["
              "{\"sampler\":0,\"target\":{\"node\":6,\"path\":\"rotation\"}},"
              "{\"sampler\":1,\"target\":{\"node\":7,\"path\":\"translation\"}},"
              "{\"sampler\":2,\"target\":{\"node\":1,\"path\":\"rotation\"}}],"
              "\"samplers\":["
              "{\"input\":%d,\"output\":%d,\"interpolation\":\"CUBICSPLINE\"},"
              "{\"input\":%d,\"output\":%d,\"interpolation\":\"LINEAR\"},"
              "{\"input\":%d,\"output\":%d,\"interpolation\":\"STEP\"}]}],",
       A_TCUB, A_ROTCUB, A_TLIN, A_TRA, A_TSTEP, A_ROTSTEP);

    jf(&json, "\"scenes\":[{\"name\":\"Scene\",\"nodes\":[0,1,2,3,4]}],"
              "\"scene\":0}");

    assemble_glb(json.s, json.n, &bin, out, out_len);
    free(json.s);
    free(bin.p);
}

/* Tiny shared-accessor model: one POSITION accessor used by two meshes'
 * primitives (compatible sharing; must be transformed exactly once). */
static void build_shared_glb(uint8_t **out, uint64_t *out_len) {
    BB bin;
    JB json;
    memset(&bin, 0, sizeof(bin));
    memset(&json, 0, sizeof(json));
    bb_f32(&bin, 1.0f); bb_f32(&bin, 2.0f); bb_f32(&bin, 3.0f);
    bb_f32(&bin, -4.0f); bb_f32(&bin, 5.0f); bb_f32(&bin, 6.0f);
    bb_f32(&bin, 7.0f); bb_f32(&bin, -8.0f); bb_f32(&bin, 9.0f);
    bb_pad4(&bin);
    jf(&json, "{\"asset\":{\"version\":\"2.0\"},"
              "\"buffers\":[{\"byteLength\":%zu}],"
              "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,"
              "\"byteLength\":36,\"target\":34962}],"
              "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,"
              "\"count\":3,\"type\":\"VEC3\"}],"
              "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]},"
              "{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}],"
              "\"nodes\":[{\"mesh\":0},{\"mesh\":1}],"
              "\"scenes\":[{\"nodes\":[0,1]}],\"scene\":0}", bin.n);
    assemble_glb(json.s, json.n, &bin, out, out_len);
    free(json.s);
    free(bin.p);
}

/* ------------------------------------------------------------------ */
/* Verification                                                        */
/* ------------------------------------------------------------------ */

static void print_error_stack(const tg3_error_stack *es) {
    uint32_t i;
    if (!es) return;
    for (i = 0; i < es->count; ++i) {
        const tg3_error_entry *e = tg3_errors_get(es, i);
        printf("    error[%u] code=%d: %s\n", i, (int)e->code,
               e->message ? e->message : "(null)");
    }
}

static void check_geometry(const tg3_model *src, const tg3_model *dst,
                           const char *tag) {
    double *sp, *dp;
    uint32_t i, c;
    printf("  geometry checks (%s)\n", tag);

    /* Star POSITION/NORMAL: R map; TANGENT: (-x,y,z,-w). */
    sp = acc_materialize(src, A_STARPOS); dp = acc_materialize(dst, A_STARPOS);
    for (i = 0; i < 3; ++i) {
        double exp[3] = {-sp[i * 3], sp[i * 3 + 1], sp[i * 3 + 2]};
        ck_vec3(&dp[i * 3], exp, 1e-7, "star POSITION'");
    }
    free(sp); free(dp);

    sp = acc_materialize(src, A_STARNRM); dp = acc_materialize(dst, A_STARNRM);
    for (i = 0; i < 3; ++i) {
        double exp[3] = {-sp[i * 3], sp[i * 3 + 1], sp[i * 3 + 2]};
        ck_vec3(&dp[i * 3], exp, 1e-7, "star NORMAL'");
    }
    free(sp); free(dp);

    sp = acc_materialize(src, A_STARTAN); dp = acc_materialize(dst, A_STARTAN);
    for (i = 0; i < 3; ++i) {
        CK(approx_tol(dp[i * 4 + 0], -sp[i * 4 + 0], 1e-7) &&
           approx_tol(dp[i * 4 + 1],  sp[i * 4 + 1], 1e-7) &&
           approx_tol(dp[i * 4 + 2],  sp[i * 4 + 2], 1e-7) &&
           approx_tol(dp[i * 4 + 3], -sp[i * 4 + 3], 1e-7),
           "star TANGENT' vertex %u = (%.5g,%.5g,%.5g,%.5g)", i,
           dp[i*4], dp[i*4+1], dp[i*4+2], dp[i*4+3]);
    }
    free(sp); free(dp);

    /* Indices rewound: [0,1,2] -> [2,1,0]. */
    dp = acc_materialize(dst, A_STARIDX);
    CK(dp[0] == 2.0 && dp[1] == 1.0 && dp[2] == 0.0,
       "star indices rewound to [2,1,0], got [%g,%g,%g]", dp[0], dp[1], dp[2]);
    free(dp);

    /* Winding + normal consistency: recompute the front-face normal from
     * the mirrored positions and the NEW index order, compare with the
     * reflected original face normal and the stored flat normal. */
    {
        double *pp = acc_materialize(dst, A_STARPOS);
        double *ii = acc_materialize(dst, A_STARIDX);
        double *nn = acc_materialize(dst, A_STARNRM);
        double *ps = acc_materialize(src, A_STARPOS);
        double p[3][3], id[3];
        double e1[3], e2[3], ng[3], nold[3], rno[3], dot;
        for (i = 0; i < 3; ++i)
            for (c = 0; c < 3; ++c) p[i][c] = pp[i * 3 + c];
        for (i = 0; i < 3; ++i) id[i] = ii[i];
        v3_sub(p[(int)id[1]], p[(int)id[0]], e1);
        v3_sub(p[(int)id[2]], p[(int)id[0]], e2);
        v3_cross(e1, e2, ng); v3_norm(ng);
        {
            double o1[3], o2[3];
            v3_sub(STAR_P[1], STAR_P[0], o1);
            v3_sub(STAR_P[2], STAR_P[0], o2);
            v3_cross(o1, o2, nold); v3_norm(nold);
        }
        rno[0] = -nold[0]; rno[1] = nold[1]; rno[2] = nold[2];
        dot = ng[0]*rno[0] + ng[1]*rno[1] + ng[2]*rno[2];
        CK(dot > 0.999999, "rewound geometric normal %.6f,%.6f,%.6f matches "
           "R*old face normal %.6f,%.6f,%.6f (dot=%.8f)",
           ng[0], ng[1], ng[2], rno[0], rno[1], rno[2], dot);
        dot = ng[0]*nn[0] + ng[1]*nn[1] + ng[2]*nn[2];
        CK(dot > 0.999999, "rewound geometric normal matches stored NORMAL' "
           "(dot=%.8f)", dot);
        printf("    face normal old=(%.6f,%.6f,%.6f) -> mirrored front="
               "(%.6f,%.6f,%.6f)\n", nold[0], nold[1], nold[2],
               ng[0], ng[1], ng[2]);
        free(pp); free(ii); free(nn); free(ps);
    }

    /* Sparse accessor: effective values (base + override) map via R. */
    sp = acc_materialize(src, A_SPOS); dp = acc_materialize(dst, A_SPOS);
    for (i = 0; i < 3; ++i) {
        double exp[3] = {-sp[i * 3], sp[i * 3 + 1], sp[i * 3 + 2]};
        ck_vec3(&dp[i * 3], exp, 1e-7, "sparse POSITION' effective");
    }
    CK(approx_tol(dp[2*3+0], -0.25, 1e-7) &&
       approx_tol(dp[2*3+1], 0.75, 1e-7) &&
       approx_tol(dp[2*3+2], 0.5, 1e-7),
       "sparse override vertex mirrored to (-0.25,0.75,0.5), got (%.4g,%.4g,%.4g)",
       dp[6], dp[7], dp[8]);
    free(sp); free(dp);

    /* Unindexed + arm positions. */
    sp = acc_materialize(src, A_UPOS); dp = acc_materialize(dst, A_UPOS);
    for (i = 0; i < 3; ++i) {
        double exp[3] = {-sp[i*3], sp[i*3+1], sp[i*3+2]};
        ck_vec3(&dp[i*3], exp, 1e-7, "unindexed POSITION'");
    }
    free(sp); free(dp);

    sp = acc_materialize(src, A_SKINPOS); dp = acc_materialize(dst, A_SKINPOS);
    for (i = 0; i < 4; ++i) {
        double exp[3] = {-sp[i*3], sp[i*3+1], sp[i*3+2]};
        ck_vec3(&dp[i*3], exp, 1e-7, "arm POSITION'");
    }
    free(sp); free(dp);

    /* IBMs: one MAT4 accessor with count == joint count (2 matrices),
     * each conjugated M -> R M R. */
    {
        double *sm = acc_materialize(src, A_IBM);
        double *dm = acc_materialize(dst, A_IBM);
        for (int mat = 0; mat < 2; ++mat) {
            M4 a, e;
            memcpy(a.m, sm + mat * 16, 16 * sizeof(double));
            m4_reflect_x_conj(&e, &a);
            for (c = 0; c < 16; ++c)
                CK(approx_tol(dm[mat * 16 + c], e.m[c], 1e-9),
                   "IBM matrix %d slot %d mirrored (got %.9g exp %.9g)",
                   mat, c, dm[mat * 16 + c], e.m[c]);
        }
        free(sm); free(dm);
    }

    /* Animation tracks: rotation quaternion groups use Q map on every
     * group (values + cubic tangents); translation uses R; times unchanged. */
    {
        double *sr = acc_materialize(src, A_ROTCUB);
        double *dr = acc_materialize(dst, A_ROTCUB);
        for (i = 0; i < 9; ++i) {
            CK(approx_tol(dr[i*4+0], sr[i*4+0], 1e-7) &&
               approx_tol(dr[i*4+1], -sr[i*4+1], 1e-7) &&
               approx_tol(dr[i*4+2], -sr[i*4+2], 1e-7) &&
               approx_tol(dr[i*4+3], sr[i*4+3], 1e-7),
               "cubic rotation group %u mapped by q'=(x,-y,-z,w)", i);
        }
        free(sr); free(dr);
        sr = acc_materialize(src, A_ROTSTEP);
        dr = acc_materialize(dst, A_ROTSTEP);
        for (i = 0; i < 2; ++i) {
            CK(approx_tol(dr[i*4+1], -sr[i*4+1], 1e-7) &&
               approx_tol(dr[i*4+2], -sr[i*4+2], 1e-7),
               "step rotation key %u q-mapped", i);
        }
        free(sr); free(dr);
        sr = acc_materialize(src, A_TRA);
        dr = acc_materialize(dst, A_TRA);
        for (i = 0; i < 2; ++i) {
            CK(approx_tol(dr[i*3+0], -sr[i*3+0], 1e-7) &&
               approx_tol(dr[i*3+1], sr[i*3+1], 1e-7) &&
               approx_tol(dr[i*3+2], sr[i*3+2], 1e-7),
               "linear translation key %u R-mapped", i);
        }
        free(sr); free(dr);
        for (int at = A_TCUB; at <= A_TSTEP; at += 2) {
            double *st = acc_materialize(src, at);
            double *dt = acc_materialize(dst, at);
            uint32_t cnt = (uint32_t)src->accessors[at].count;
            for (i = 0; i < cnt; ++i)
                CK(approx_tol(dt[i], st[i], 1e-12),
                   "time accessor %d key %u unchanged", at, i);
            free(st); free(dt);
        }
    }

    /* Node structs: TRS maps and matrix conjugation. */
    for (i = 0; i < src->nodes_count; ++i) {
        const tg3_node *sn = &src->nodes[i];
        const tg3_node *dn = &dst->nodes[i];
        if (sn->has_matrix) {
            M4 a, e;
            memcpy(a.m, sn->matrix, sizeof(a.m));
            m4_reflect_x_conj(&e, &a);
            for (c = 0; c < 16; ++c)
                CK(approx_tol(dn->matrix[c], e.m[c], 1e-12),
                   "node %u matrix slot %d conjugated", i, c);
        } else {
            CK(approx_tol(dn->translation[0], -sn->translation[0], 1e-12) &&
               approx_tol(dn->translation[1], sn->translation[1], 1e-12) &&
               approx_tol(dn->translation[2], sn->translation[2], 1e-12),
               "node %u translation R-mapped", i);
            CK(approx_tol(dn->rotation[0], sn->rotation[0], 1e-12) &&
               approx_tol(dn->rotation[1], -sn->rotation[1], 1e-12) &&
               approx_tol(dn->rotation[2], -sn->rotation[2], 1e-12) &&
               approx_tol(dn->rotation[3], sn->rotation[3], 1e-12),
               "node %u rotation q-mapped", i);
            CK(approx_tol(dn->scale[0], sn->scale[0], 1e-12) &&
               approx_tol(dn->scale[1], sn->scale[1], 1e-12) &&
               approx_tol(dn->scale[2], sn->scale[2], 1e-12),
               "node %u scale unchanged", i);
        }
    }
    /* Joint order preserved. */
    CK(dst->skins_count == 1 && dst->skins[0].joints_count == 2 &&
       dst->skins[0].joints[0] == 6 && dst->skins[0].joints[1] == 7,
       "skin joint order preserved [6,7]");
}

/* Check W_dst(t) == R W_src(t) R for every node (reflect=1) or
 * W_dst == W_src (reflect=0, used for the double mirror). */
static void check_world_conjugacy(const tg3_model *src, const tg3_model *dst,
                                  const char *tag, const double *times, int nt,
                                  int reflect) {
    int ti, ni;
    printf("  world-matrix %s checks (%s)\n", reflect ? "conjugacy" : "identity", tag);
    for (ti = 0; ti < nt; ++ti) {
        M4 *ws = eval_worlds(src, times[ti]);
        M4 *wd = eval_worlds(dst, times[ti]);
        for (ni = 0; ni < (int)src->nodes_count; ++ni) {
            M4 expect;
            if (reflect) m4_reflect_x_conj(&expect, &ws[ni]);
            else expect = ws[ni];
            for (int k = 0; k < 16; ++k) {
                CK(approx_tol(wd[ni].m[k], expect.m[k], 2e-4),
                   "t=%.2f node %d slot %d: dst=%.9g expected %.9g",
                   times[ti], ni, k, wd[ni].m[k], expect.m[k]);
            }
        }
        /* Print independently sampled bone positions at key/intermediate t. */
        if (tag[0] == 'g' || tag[0] == 'j') {
            double bs[3], bd[3];
            m4_point(&ws[6], (double[]){0, 0, 0}, bs);
            m4_point(&wd[6], (double[]){0, 0, 0}, bd);
            printf("    t=%4.2f Bone0 world origin src=(%8.4f,%8.4f,%8.4f) "
                   "mir=(%8.4f,%8.4f,%8.4f)\n", times[ti],
                   bs[0], bs[1], bs[2], bd[0], bd[1], bd[2]);
        }
        free(ws); free(wd);
    }
}

/* Independent skinning sample check: skinned arm vertices must reflect. */
static void check_skinning(const tg3_model *src, const tg3_model *dst,
                           const double *times, int nt) {
    int ti, v;
    printf("  skinning sample checks\n");
    double *jnt = acc_materialize(src, A_JOINTS);
    double *wgt_s = acc_materialize(src, A_WEIGHTS);
    double *pos_s = acc_materialize(src, A_SKINPOS);
    double *jnt_d = acc_materialize(dst, A_JOINTS);
    double *wgt_d = acc_materialize(dst, A_WEIGHTS);
    double *pos_d = acc_materialize(dst, A_SKINPOS);
    double *ibm_s = acc_materialize(src, A_IBM); /* 2 MAT4, 32 doubles */
    double *ibm_d = acc_materialize(dst, A_IBM);

    for (ti = 0; ti < nt; ++ti) {
        M4 *ws = eval_worlds(src, times[ti]);
        M4 *wd = eval_worlds(dst, times[ti]);
        for (v = 0; v < 4; ++v) {
            double ps[3] = {pos_s[v*3], pos_s[v*3+1], pos_s[v*3+2]};
            double pd[3] = {pos_d[v*3], pos_d[v*3+1], pos_d[v*3+2]};
            double ss[3] = {0,0,0}, sd[3] = {0,0,0};
            double wsum_s = 0, wsum_d = 0;
            for (int k = 0; k < 4; ++k) {
                double wv_s = wgt_s[v*4+k], wv_d = wgt_d[v*4+k];
                int ji_s = (int)jnt[v*4+k];
                int ji_d = (int)jnt_d[v*4+k];
                if (wv_s <= 0.0 && wv_d <= 0.0) continue;
                /* joint attribute values index the skin.joints array; in
                 * this model skin joints are node [6,7] and JOINTS values
                 * are 0/1. */
                int node_s = src->skins[0].joints[ji_s];
                int node_d = dst->skins[0].joints[ji_d];
                M4 Bs, Bd, Sk_s, Sk_d, ps2, pd2;
                int ibm_idx = ji_s < 2 ? ji_s : 0;
                memcpy(Bs.m, ibm_s + ibm_idx * 16, 16 * sizeof(double));
                memcpy(Bd.m, ibm_d + ibm_idx * 16, 16 * sizeof(double));
                m4_mul(&Sk_s, &ws[node_s], &Bs);
                m4_mul(&Sk_d, &wd[node_d], &Bd);
                m4_point(&Sk_s, ps, ps2.m);
                m4_point(&Sk_d, pd, pd2.m);
                ss[0] += wv_s * ps2.m[0]; ss[1] += wv_s * ps2.m[1]; ss[2] += wv_s * ps2.m[2];
                sd[0] += wv_d * pd2.m[0]; sd[1] += wv_d * pd2.m[1]; sd[2] += wv_d * pd2.m[2];
                wsum_s += wv_s; wsum_d += wv_d;
            }
            if (wsum_s > 1e-9) { ss[0]/=wsum_s; ss[1]/=wsum_s; ss[2]/=wsum_s; }
            if (wsum_d > 1e-9) { sd[0]/=wsum_d; sd[1]/=wsum_d; sd[2]/=wsum_d; }
            /* At t=0 the authored IBMs make the skin matrices identity, so
             * the independently computed source skinning must reproduce the
             * bind positions (guards against a vacuous zero computation). */
            if (ti == 0) {
                double bind[3] = {pos_s[v*3], pos_s[v*3+1], pos_s[v*3+2]};
                ck_vec3(ss, bind, 1e-5, "t=0 skinning reproduces bind pose");
            }
            double expd[3] = {-ss[0], ss[1], ss[2]};
            ck_vec3(sd, expd, 2e-4, "skinned arm vertex' = R(skinned)");
            if (v == 1 && (ti == 2 || ti == 3))
                printf("    t=%.2f skinned V1 src=(%8.4f,%8.4f,%8.4f) "
                       "mir=(%8.4f,%8.4f,%8.4f)\n", times[ti],
                       ss[0], ss[1], ss[2], sd[0], sd[1], sd[2]);
        }
        free(ws); free(wd);
    }
    free(jnt); free(wgt_s); free(pos_s); free(jnt_d); free(wgt_d); free(pos_d);
    free(ibm_s); free(ibm_d);
}

/* Double mirror must reproduce the source accessor values exactly. */
static void check_double_mirror(const tg3_model *src, const tg3_model *twice) {
    const int accs[] = {A_STARPOS, A_STARNRM, A_STARTAN, A_STARIDX, A_MPOS,
                        A_MNRM, A_UPOS, A_UNRM, A_SPOS, A_SKINPOS, A_SKINNRM,
                        A_IBM, A_ROTCUB, A_TRA, A_ROTSTEP};
    printf("  double-mirror restoration checks\n");
    for (unsigned ai = 0; ai < sizeof(accs)/sizeof(accs[0]); ++ai) {
        double *s = acc_materialize(src, accs[ai]);
        double *t = acc_materialize(twice, accs[ai]);
        uint32_t n = src->accessors[accs[ai]].count *
                     tg3_num_components(src->accessors[accs[ai]].type);
        for (uint32_t i = 0; i < n; ++i)
            CK(approx_tol(t[i], s[i], 1e-9),
               "double mirror accessor %d component %u restored (%.9g vs %.9g)",
               accs[ai], i, t[i], s[i]);
        free(s); free(t);
    }
    for (uint32_t ni = 0; ni < src->nodes_count; ++ni) {
        const tg3_node *sn = &src->nodes[ni];
        const tg3_node *tn = &twice->nodes[ni];
        if (sn->has_matrix) {
            for (int k = 0; k < 16; ++k)
                CK(approx_tol(tn->matrix[k], sn->matrix[k], 1e-12),
                   "double mirror node %u matrix slot %d", ni, k);
        } else {
            CK(approx_tol(tn->translation[0], sn->translation[0], 1e-12) &&
               approx_tol(tn->rotation[1], sn->rotation[1], 1e-12) &&
               approx_tol(tn->rotation[2], sn->rotation[2], 1e-12),
               "double mirror node %u TRS restored", ni);
        }
    }
}

/* ---- Error / rejection cases ---------------------------------------- */

static void expect_rejected_json(const char *name, const char *json,
                                 const char *expect_sub) {
    tg3_model m;
    tg3_error_stack es;
    tg3_parse_options po;
    tg3_model dst;
    tg3_error_stack es2;
    tg3_error_code rc;
    memset(&m, 0, sizeof(m));
    memset(&dst, 0, sizeof(dst));
    tg3_error_stack_init(&es);
    tg3_error_stack_init(&es2);
    tg3_parse_options_init(&po);
    rc = tg3_parse(&m, &es, (const uint8_t *)json, strlen(json), NULL, 0, &po);
    if (rc != TG3_OK) {
        printf("  [FAIL] %s: fixture itself failed to parse (rc=%d)\n", name, rc);
        print_error_stack(&es);
        g_failures++; g_checks++;
        tg3_error_stack_free(&es); tg3_error_stack_free(&es2);
        tg3_model_free(&m);
        return;
    }
    rc = tg3_mirror_x(&m, &dst, &es2, NULL);
    CK(rc == TG3_ERR_TRANSFORM_UNSUPPORTED,
       "%s: expected TG3_ERR_TRANSFORM_UNSUPPORTED(90), got %d", name, (int)rc);
    CK(tg3_errors_has_error(&es2) != 0, "%s: error stack should report", name);
    CK(dst.arena_ == NULL, "%s: failed dst should stay empty", name);
    if (expect_sub && es2.count) {
        const char *msg = tg3_errors_get(&es2, 0)->message;
        CK(msg && strstr(msg, expect_sub) != NULL,
           "%s: diagnostic should contain '%s', got '%s'", name, expect_sub,
           msg ? msg : "(null)");
    }
    printf("  rejected %-28s rc=%d: %s\n", name, (int)rc,
           es2.count ? (tg3_errors_get(&es2, 0)->message ?
                        tg3_errors_get(&es2, 0)->message : "(msg)") : "(no diag)");
    tg3_error_stack_free(&es);
    tg3_error_stack_free(&es2);
    tg3_model_free(&m);
}

static void check_error_cases(void) {
    printf("  unsupported-structure rejection checks\n");
    expect_rejected_json("KHR_draco",
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"extensionsUsed\":[\"KHR_draco_mesh_compression\"],"
        "\"extensionsRequired\":[\"KHR_draco_mesh_compression\"],"
        "\"accessors\":[{\"type\":\"VEC3\",\"componentType\":5126,\"count\":3}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},"
        "\"extensions\":{\"KHR_draco_mesh_compression\":{\"bufferView\":0}}}]}]}",
        "KHR_draco_mesh_compression");
    expect_rejected_json("LINES mode",
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"accessors\":[{\"type\":\"VEC3\",\"componentType\":5126,\"count\":2}],"
        "\"meshes\":[{\"primitives\":[{\"mode\":1,"
        "\"attributes\":{\"POSITION\":0}}]}]}",
        "only TRIANGLES");
    expect_rejected_json("quantized POSITION",
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"accessors\":[{\"type\":\"VEC3\",\"componentType\":5123,\"count\":3}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}",
        "float32");
    /* One VEC4 FLOAT accessor shared by a TANGENT attribute (T4 map) and
     * a rotation sampler output (Q4 map): incompatible mappings. */
    expect_rejected_json("conflicting shared VEC4",
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"accessors\":[{\"type\":\"VEC4\",\"componentType\":5126,\"count\":9},"
        "{\"type\":\"SCALAR\",\"componentType\":5126,\"count\":3},"
        "{\"type\":\"VEC3\",\"componentType\":5126,\"count\":3}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":2,"
        "\"TANGENT\":0}}]}],"
        "\"nodes\":[{\"name\":\"n\"}],"
        "\"animations\":[{\"channels\":[{\"sampler\":0,"
        "\"target\":{\"node\":0,\"path\":\"rotation\"}}],"
        "\"samplers\":[{\"input\":1,\"output\":0}]}]}",
        "shared by incompatible");
    /* 16 base64 chars -> 12 zero bytes, matching buffer.byteLength. */
    expect_rejected_json("EXT_meshopt_compression",
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"byteLength\":12,"
        "\"uri\":\"data:application/octet-stream;base64,AAAAAAAAAAAAAAAA\"}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":12,"
        "\"extensions\":{\"EXT_meshopt_compression\":{\"buffer\":0,"
        "\"byteOffset\":0,\"byteLength\":12,\"byteStride\":12,"
        "\"mode\":\"ATTRIBUTES\"}}}],"
        "\"accessors\":[{\"bufferView\":0,\"type\":\"VEC3\","
        "\"componentType\":5126,\"count\":1}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}",
        "unsupported extension");
    expect_rejected_json("KHR_animation_pointer",
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"extensionsUsed\":[\"KHR_animation_pointer\"],"
        "\"extensionsRequired\":[\"KHR_animation_pointer\"]}",
        "KHR_animation_pointer");
    /* Unknown animation path must be rejected, not guessed. */
    expect_rejected_json("unknown anim path",
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"accessors\":[{\"type\":\"SCALAR\",\"componentType\":5126,\"count\":2},"
        "{\"type\":\"VEC3\",\"componentType\":5126,\"count\":2},"
        "{\"type\":\"VEC3\",\"componentType\":5126,\"count\":3}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":2}}]}],"
        "\"nodes\":[{\"name\":\"n\"}],"
        "\"animations\":[{\"channels\":[{\"sampler\":0,"
        "\"target\":{\"node\":0,\"path\":\"morphTarget\"}}],"
        "\"samplers\":[{\"input\":0,\"output\":1}]}]}",
        "unsupported path");
}

static void check_shared_accessor_positive(void) {
    uint8_t *glb; uint64_t len;
    tg3_model src, mir;
    tg3_error_stack es;
    tg3_parse_options po;
    tg3_error_code rc;
    double *p;
    printf("  compatible shared-accessor positive check\n");
    build_shared_glb(&glb, &len);
    memset(&src, 0, sizeof(src));
    memset(&mir, 0, sizeof(mir));
    tg3_error_stack_init(&es);
    tg3_parse_options_init(&po);
    rc = tg3_parse_glb(&src, &es, glb, len, NULL, 0, &po);
    CK(rc == TG3_OK, "shared fixture parse rc=%d", (int)rc);
    if (rc == TG3_OK) {
        rc = tg3_mirror_x(&src, &mir, &es, NULL);
        CK(rc == TG3_OK, "shared-accessor mirror rc=%d", (int)rc);
        if (rc == TG3_OK) {
            p = acc_materialize(&mir, 0);
            /* original: (1,2,3)(-4,5,6)(7,-8,9) -> x negated once */
            CK(approx_tol(p[0], -1, 1e-7) && approx_tol(p[1], 2, 1e-7) &&
               approx_tol(p[2], 3, 1e-7) &&
               approx_tol(p[3], 4, 1e-7) && approx_tol(p[4], 5, 1e-7) &&
               approx_tol(p[5], 6, 1e-7) &&
               approx_tol(p[6], -7, 1e-7) && approx_tol(p[7], -8, 1e-7) &&
               approx_tol(p[8], 9, 1e-7),
               "shared POSITION accessor flipped exactly once: "
               "(%.3g,%.3g,%.3g)/(%.3g,%.3g,%.3g)/(%.3g,%.3g,%.3g)",
               p[0],p[1],p[2],p[3],p[4],p[5],p[6],p[7],p[8]);
            free(p);
            tg3_model_free(&mir);
        }
        /* Source still serializes after the mirror call. */
        {
            tg3_write_options wo;
            uint8_t *wd = NULL; uint64_t ws = 0;
            tg3_error_stack esw;
            tg3_error_stack_init(&esw);
            tg3_write_options_init(&wo);
            wo.write_binary = 1;
            rc = tg3_write_to_memory(&src, &esw, &wd, &ws, &wo);
            CK(rc == TG3_OK && ws > 100, "source still writable after mirror "
               "(rc=%d size=%llu)", (int)rc, (unsigned long long)ws);
            tg3_write_free(wd, &wo);
            tg3_error_stack_free(&esw);
        }
        tg3_model_free(&src);
    }
    tg3_error_stack_free(&es);
    free(glb);
}

/* ------------------------------------------------------------------ */
/* Main                                                                */
/* ------------------------------------------------------------------ */

int main(int argc, char **argv) {
    const char *outdir = argc > 1 ? argv[1] : "mirror_demo_out";
    char path[1100];
    uint8_t *src_glb = NULL;
    uint64_t src_len = 0;
    tg3_model src, mir, back, backj, twice;
    tg3_error_stack es, es2;
    tg3_parse_options po;
    tg3_write_options wo;
    tg3_error_code rc;
    uint8_t *wglb = NULL; uint64_t wglb_len = 0;
    uint8_t *wjson = NULL; uint64_t wjson_len = 0;
    const double times[5] = {0.0, 0.23, 0.5, 0.71, 1.0};

    mkdir(outdir, 0755);
    printf("== tg3_mirror_x self-contained showcase ==\n");

    memset(&src, 0, sizeof(src));
    memset(&mir, 0, sizeof(mir));
    memset(&back, 0, sizeof(back));
    memset(&backj, 0, sizeof(backj));
    memset(&twice, 0, sizeof(twice));
    tg3_error_stack_init(&es);
    tg3_error_stack_init(&es2);
    tg3_parse_options_init(&po);
    tg3_write_options_init(&wo);

    /* 1. Build and save the source model. */
    build_showcase_glb(&src_glb, &src_len);
    snprintf(path, sizeof(path), "%s/source.glb", outdir);
    write_file(path, src_glb, src_len);
    printf("  built source GLB: %llu bytes -> %s\n",
           (unsigned long long)src_len, path);

    /* 2. Load it with the library. */
    rc = tg3_parse_glb(&src, &es, src_glb, src_len, NULL, 0, &po);
    if (rc != TG3_OK) {
        printf("source parse failed rc=%d\n", (int)rc);
        print_error_stack(&es);
        return 2;
    }
    printf("  parsed source: %u meshes, %u nodes, %u accessors, %u skins, "
           "%u animations\n", src.meshes_count, src.nodes_count,
           src.accessors_count, src.skins_count, src.animations_count);

    /* Sanity: source raw geometry matches authored constants (proves the
     * builder and reader agree). */
    {
        double *p = acc_materialize(&src, A_STARPOS);
        for (uint32_t i = 0; i < 3; ++i)
            ck_vec3(&p[i*3], (double *)STAR_P[i], 1e-6, "authored star P");
        free(p);
    }

    /* 3. Mirror into an independent model. */
    rc = tg3_mirror_x(&src, &mir, &es2, NULL);
    if (rc != TG3_OK) {
        printf("tg3_mirror_x failed rc=%d\n", (int)rc);
        print_error_stack(&es2);
        return 2;
    }
    printf("  tg3_mirror_x OK -> independent model (%u nodes)\n", mir.nodes_count);

    /* 4. Write mirrored GLB and embedded JSON glTF. */
    tg3_write_options_init(&wo);
    wo.write_binary = 1; wo.pretty_print = 0;
    rc = tg3_write_to_memory(&mir, &es2, &wglb, &wglb_len, &wo);
    CK(rc == TG3_OK, "write mirrored GLB rc=%d", (int)rc);
    snprintf(path, sizeof(path), "%s/mirrored.glb", outdir);
    write_file(path, wglb, wglb_len);
    printf("  wrote mirrored GLB: %llu bytes -> %s\n",
           (unsigned long long)wglb_len, path);

    tg3_write_options_init(&wo);
    wo.write_binary = 0; wo.pretty_print = 1; wo.embed_buffers = 1;
    rc = tg3_write_to_memory(&mir, &es2, &wjson, &wjson_len, &wo);
    CK(rc == TG3_OK, "write mirrored embedded glTF rc=%d", (int)rc);
    snprintf(path, sizeof(path), "%s/mirrored.gltf", outdir);
    write_file(path, wjson, wjson_len);
    printf("  wrote mirrored embedded glTF: %llu bytes -> %s\n",
           (unsigned long long)wjson_len, path);

    /* 5. Read both back. */
    tg3_error_stack es3;
    tg3_error_stack_init(&es3);
    rc = tg3_parse_glb(&back, &es3, wglb, wglb_len, NULL, 0, &po);
    CK(rc == TG3_OK, "readback mirrored GLB rc=%d", (int)rc);
    if (rc != TG3_OK) print_error_stack(&es3);
    rc = tg3_parse(&backj, &es3, wjson, wjson_len, NULL, 0, &po);
    CK(rc == TG3_OK, "readback mirrored glTF rc=%d", (int)rc);
    if (rc != TG3_OK) print_error_stack(&es3);

    /* 6. Mirror the readback a second time. */
    rc = tg3_mirror_x(&back, &twice, &es3, NULL);
    CK(rc == TG3_OK, "second mirror rc=%d", (int)rc);
    if (rc == TG3_OK) {
        uint8_t *w2 = NULL; uint64_t w2len = 0;
        tg3_write_options wo2;
        tg3_write_options_init(&wo2);
        wo2.write_binary = 1; wo2.pretty_print = 0;
        rc = tg3_write_to_memory(&twice, &es3, &w2, &w2len, &wo2);
        CK(rc == TG3_OK, "write twice-mirrored GLB rc=%d", (int)rc);
        snprintf(path, sizeof(path), "%s/twice.glb", outdir);
        write_file(path, w2, w2len);
        printf("  wrote twice-mirrored GLB: %llu bytes -> %s\n",
               (unsigned long long)w2len, path);
        tg3_write_free(w2, &wo2);
    }

    /* 7. Independent numerical verification. */
    check_geometry(&src, &back, "glb-readback");
    check_geometry(&src, &backj, "json-readback");
    check_world_conjugacy(&src, &back, "glb", times, 5, 1);
    check_world_conjugacy(&src, &backj, "json", times, 5, 1);
    check_skinning(&src, &back, times, 5);
    if (twice.arena_) {
        check_double_mirror(&src, &twice);
        check_world_conjugacy(&src, &twice, "twice", times, 5, 0);
    }

    /* 8. Source model untouched: authored star data still present and the
     * source serializes (reuse by other exporters). */
    {
        double *p = acc_materialize(&src, A_STARPOS);
        CK(approx_tol(p[1*3+0], 2.0, 1e-7) && approx_tol(p[2*3+1], 1.5, 1e-7),
           "source POSITION payload unchanged after mirror");
        free(p);
        CK(src.nodes[0].translation[0] == -2.0 &&
           src.nodes[2].has_matrix == 1,
           "source node fields unchanged");
    }

    /* 9. Rejection + sharing cases. */
    check_error_cases();
    check_shared_accessor_positive();

    /* Cleanup. */
    tg3_write_free(wglb, &wo);
    tg3_write_free(wjson, &wo);
    free(src_glb);
    tg3_model_free(&mir);
    tg3_model_free(&back);
    tg3_model_free(&backj);
    if (twice.arena_) tg3_model_free(&twice);
    tg3_model_free(&src);
    tg3_error_stack_free(&es);
    tg3_error_stack_free(&es2);
    tg3_error_stack_free(&es3);

    printf("\n== checks: %d, failures: %d ==\n", g_checks, g_failures);
    if (g_failures == 0) {
        printf("MIRROR_DEMO_PASS\n");
        return 0;
    }
    printf("MIRROR_DEMO_FAIL\n");
    return 1;
}
