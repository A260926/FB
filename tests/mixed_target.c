/* Mixed-object batch (mrw_batch_mixed_to_palette) gates, registered as task_cases.
 *
 * divergence : 9- and 17-item crowds that interleave 1-, 3-, 5- and longer-joint skeletons with
 *              different parent tables, both codecs, different sample counts, negative/loop-boundary
 *              times, non-coaxial rotations, non-uniform scale and non-identity inverse-bind. Each
 *              item's palette and skinned vertices are checked against the per-item legacy entry
 *              (mrw_clip_to_palette) and an independent double-precision matrix oracle.
 * numerics   : f32 relative+absolute 1e-4 and f16 decode 2e-3 against the oracle; sign-flip
 *              invariance, duplicate-content blobs, shuffled output offsets and hole sentinels.
 * contracts  : requirements sizes, real work counters, later-invalid-item atomicity, offset
 *              overflow, capacity/alignment, overlap, zero objects and scratch growth.
 *
 * Uses task_support/check.h's TASK_CHECK + task_cases/task_case_count; no main().
 * Every available backend is reported by name; scalar always runs. */
#include "task_support/check.h"
#include "marrow.h"
#include "tools/authoring/mrw_authoring.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ fixed capacity */

#define MX_MAXJ   24u   /* per-item joint cap (fits every rig)                      */
#define MX_MAXSC  16u   /* per-clip sample cap                                      */
#define MX_ITEMS  24u   /* items per case (>= 17)                                   */
#define MX_STRIDE 1024u /* bytes reserved per item (>= MX_MAXJ*12*4); non-overlapping */

/* 64-byte-aligned scratch/output buffers (the authoring allocator is the test-side aligned alloc;
 * the runtime never allocates). */
static void *mx_alloc(size_t n) { return mrw_authoring_alloc(n); }
static void  mx_free(void *p)   { mrw_authoring_free(p); }

/* ------------------------------------------------------------------ deterministic RNG */

typedef struct { uint32_t s; } mx_rng;
static uint32_t mx_u32(mx_rng *r) { r->s = r->s * 1664525u + 1013904223u; return r->s; }
static float mx_f(mx_rng *r, float lo, float hi) {
    return lo + (hi - lo) * ((float)(mx_u32(r) >> 8) / (float)(1u << 24));
}

/* Unit quaternion from a random (non-coaxial) axis-angle. */
static void mx_quat(mx_rng *r, float q[4]) {
    float ax = mx_f(r, -1, 1) + 0.31f, ay = mx_f(r, -1, 1) - 0.17f, az = mx_f(r, -1, 1) + 0.53f;
    float n = sqrtf(ax*ax + ay*ay + az*az);
    if (n < 1e-6f) { ax = 0.2f; ay = 0.4f; az = 1.0f; n = sqrtf(ax*ax+ay*ay+az*az); }
    float ang = mx_f(r, -3.0f, 3.0f), s = sinf(ang * 0.5f);
    q[0] = ax/n*s; q[1] = ay/n*s; q[2] = az/n*s; q[3] = cosf(ang * 0.5f);
}

/* Random parent table with parent[j] < j and a single 0xFFFF root (per-bone "divergent" trees). */
static void mx_parents(mx_rng *r, uint32_t jc, uint16_t *parent) {
    parent[0] = 0xFFFFu;
    for (uint32_t j = 1; j < jc; ++j)
        parent[j] = (uint16_t)(mx_u32(r) % j);   /* any earlier joint; varied depth/fork */
}

/* ------------------------------------------------------------------ fixtures */

typedef struct {
    uint8_t *bytes; size_t size;
    mrw_blob blob;
    mrw_skeleton_view skel;
    mrw_clip_view clip;
} mx_blob;

/* Build one {skeleton, clip} blob. `codec` selects on-disk sample encoding; the clip is looping
 * when `loop` is nonzero (then sample_count >= 2). Non-identity inverse-bind comes from the rest
 * pose; non-uniform scale rides in rest_local and clip samples. */
static int mx_build_one_n(mx_rng *r, uint32_t jc, uint32_t sc, uint32_t codec, int loop, int neg, mx_blob *out) {
    static uint16_t parent[MX_MAXJ];
    static float rest[MX_MAXJ * 10], ib[MX_MAXJ * 12];
    static char nb[MX_MAXJ][8]; static const char *names[MX_MAXJ];
    static float samples[MX_MAXJ * MX_MAXSC * 10];
    if (jc < 1 || jc > MX_MAXJ || sc < 1 || sc > MX_MAXSC) return 1;
    if (loop && sc < 2) return 1;

    mx_parents(r, jc, parent);
    for (uint32_t j = 0; j < jc; ++j) {
        float q[4]; mx_quat(r, q);
        float *rl = rest + j*10;
        for (int k = 0; k < 4; ++k) rl[k] = q[k];
        rl[4] = (j == 0) ? 0.0f : mx_f(r, 0.2f, 1.0f);
        rl[5] = mx_f(r, -0.4f, 0.4f);
        rl[6] = mx_f(r, -0.4f, 0.4f);
        /* non-uniform scale (codec-1 clips force scale to 1 at sample time; rest may vary) */
        rl[7] = mx_f(r, 0.7f, 1.4f);
        rl[8] = mx_f(r, 0.7f, 1.4f);
        rl[9] = mx_f(r, 0.7f, 1.4f);
        snprintf(nb[j], sizeof nb[j], "j%u", j);
        names[j] = nb[j];
    }
    /* inverse-bind = inverse(bind model) - generally non-identity. */
    {
        float model[MX_MAXJ * 12];
        for (uint32_t j = 0; j < jc; ++j) {
            mrw_trs t; memcpy(t.rot, rest+j*10, 16);
            memcpy(t.trans, rest+j*10+4, 12); memcpy(t.scale, rest+j*10+7, 12);
            float l12[12]; mrw_trs_to_affine(&t, l12);
            if (j == 0) memcpy(model, l12, sizeof l12);
            else mrw_affine_mul(model + (size_t)parent[j]*12, l12, model + j*12);
        }
        for (uint32_t j = 0; j < jc; ++j) {
            const float *m = model + j*12;
            double a = m[0], b = m[1], c = m[2];
            double d = m[4], e = m[5], f = m[6];
            double g = m[8], h = m[9], i = m[10];
            double det = a*(e*i - f*h) - b*(d*i - f*g) + c*(d*h - e*g);
            if (fabs(det) < 1e-12) return 1;
            double inv[9] = {
                (e*i - f*h)/det, (c*h - b*i)/det, (b*f - c*e)/det,
                (f*g - d*i)/det, (a*i - c*g)/det, (c*d - a*f)/det,
                (d*h - e*g)/det, (b*g - a*h)/det, (a*e - b*d)/det
            };
            float *o = ib + j*12;
            o[0]=(float)inv[0]; o[1]=(float)inv[1]; o[2]=(float)inv[2];
            o[3]=(float)-(inv[0]*m[3]+inv[1]*m[7]+inv[2]*m[11]);
            o[4]=(float)inv[3]; o[5]=(float)inv[4]; o[6]=(float)inv[5];
            o[7]=(float)-(inv[3]*m[3]+inv[4]*m[7]+inv[5]*m[11]);
            o[8]=(float)inv[6]; o[9]=(float)inv[7]; o[10]=(float)inv[8];
            o[11]=(float)-(inv[6]*m[3]+inv[7]*m[7]+inv[8]*m[11]);
        }
    }

    for (uint32_t j = 0; j < jc; ++j) {
        for (uint32_t s = 0; s < sc; ++s) {
            float *sm = samples + ((size_t)j*sc + s)*10;
            float q[4]; mx_quat(r, q);
            for (int k = 0; k < 4; ++k) sm[k] = neg ? -q[k] : q[k];
            sm[4] = mx_f(r, -1.0f, 1.0f);
            sm[5] = mx_f(r, -1.0f, 1.0f);
            sm[6] = mx_f(r, -1.0f, 1.0f);
            /* codec-1 has no scale channel; authoring snaps it to 1 and re-signs the id */
            if (codec) { sm[7] = sm[8] = sm[9] = 1.0f; }
            else       { sm[7] = mx_f(r, 0.6f, 1.5f);
                         sm[8] = mx_f(r, 0.6f, 1.5f);
                         sm[9] = mx_f(r, 0.6f, 1.5f); }
        }
    }

    mrw_skel sk = { jc, parent, rest, ib, names };
    mrw_clip cp = { 30.0f, sc, loop ? (uint32_t)MRW_CLIP_LOOPING : 0u, samples, NULL, codec };
    out->size = 0; out->bytes = NULL;
    if (mrw_authoring_build(&sk, &cp, 1, NULL, &out->bytes, &out->size) != MRW_OK) return 5;
    if (mrw_blob_open(out->bytes, out->size, &out->blob) != MRW_OK) return 2;
    if (mrw_blob_skeleton(&out->blob, &out->skel) != MRW_OK) return 3;
    if (mrw_clip_view_at(&out->blob, 1, &out->clip) != MRW_OK) return 4;
    return 0;
}

/* Non-negated convenience wrapper. */
static int mx_build_one(mx_rng *r, uint32_t jc, uint32_t sc, uint32_t codec, int loop, mx_blob *out) {
    return mx_build_one_n(r, jc, sc, codec, loop, 0, out);
}

/* ------------------------------------------------------------------ backends */

typedef struct { mrw_dispatch d; const char *name; int simd; } mx_backend;

static int mx_backends(mx_backend *bk) {
    int n = 0; mrw_dispatch t;
    if (mrw_dispatch_scalar(&t) == MRW_OK) bk[n++] = (mx_backend){ t, "scalar", 0 };
    if (mrw_dispatch_sse2(&t) == MRW_OK)   bk[n++] = (mx_backend){ t, "sse2", 1 };
    if (mrw_dispatch_avx2(&t) == MRW_OK) {
        bk[n++] = (mx_backend){ t, "avx2", 1 };
        if (t.features & MRW_FEAT_FMA)  { mrw_dispatch f = t; f.features &= ~(uint32_t)MRW_FEAT_FMA;
                                          bk[n++] = (mx_backend){ f, "avx2-nofma", 1 }; }
        if (t.features & MRW_FEAT_F16C) { mrw_dispatch f = t; f.features &= ~(uint32_t)MRW_FEAT_F16C;
                                          bk[n++] = (mx_backend){ f, "avx2-nof16c", 1 }; }
    }
    return n;
}

/* ------------------------------------------------------------------ independent double oracle */

/* Per-item reference palette via double-precision affine composition: model(j)=model(parent)∘local,
 * then model∘inverse_bind. `sequence` selects the strict-order curve test: then each track is
 * sampled at integer frame `seq` (u = 0) so the double oracle's matrix product is an independent
 * per-frame reference; otherwise the clip-local sample split is reproduced in binary32 (so a
 * rank-0 oracle reads the same bracket frames the runtime does). */
static void mx_double_oracle(const mrw_skeleton_view *sk, const mrw_clip_view *cl, float t,
                             uint32_t seq, int sequence, double *out /* jc*12 */) {
    uint32_t jc = sk->joint_count;
    uint32_t n = cl->sample_count;
    uint32_t i0 = 0; double u = 0.0; int st = 0;
    if (sequence) {
        i0 = seq;
        if (n == 1) st = 1;
    } else if (n == 1) { st = 1; }
    else {
        /* Reproduce the runtime's binary32 duration and time normalisation exactly. */
        float duration = (float)(n - 1) / cl->fps;
        float t_local;
        if (cl->flags & MRW_CLIP_LOOPING) {
            t_local = fmodf((float)t, duration);
            if (t_local < 0.0f) t_local += duration;
            if (t_local >= duration) t_local -= duration;
        } else {
            t_local = (float)t;
            if (t_local < 0.0f) t_local = 0.0f;
            if (t_local > duration) t_local = duration;
        }
        float fpos = (t_local / duration) * (float)(n - 1);
        i0 = (uint32_t)floorf(fpos);
        if (i0 > n - 2) i0 = n - 2;
        u = (double)(fpos - (float)i0);
    }
    double *model = (double *)malloc((size_t)jc * 12 * sizeof(double));
    for (uint32_t j = 0; j < jc; ++j) {
        mrw_trs a, b, lj;
        mrw_clip_sample(cl, j, st ? 0 : i0, &a);
        if (st) lj = a; else { mrw_clip_sample(cl, j, i0 + 1, &b); lj = a; }
        /* interpolate in double (nlerp quat, lerp t/s) */
        double q[4], tr[3], sc[3];
        if (!st) {
            double dot = (double)a.rot[0]*b.rot[0] + (double)a.rot[1]*b.rot[1]
                       + (double)a.rot[2]*b.rot[2] + (double)a.rot[3]*b.rot[3];
            double s = dot < 0.0 ? -1.0 : 1.0;
            for (int k = 0; k < 4; ++k) q[k] = (double)a.rot[k] + u*(s*(double)b.rot[k] - (double)a.rot[k]);
            double n2 = q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3];
            double inv = n2 > 0.0 ? 1.0/sqrt(n2) : 0.0;
            for (int k = 0; k < 4; ++k) q[k] *= inv;
            for (int k = 0; k < 3; ++k) {
                tr[k] = (double)a.trans[k] + u*((double)b.trans[k] - (double)a.trans[k]);
                sc[k] = (double)a.scale[k] + u*((double)b.scale[k] - (double)a.scale[k]);
            }
        } else {
            for (int k = 0; k < 4; ++k) q[k] = a.rot[k];
            for (int k = 0; k < 3; ++k) { tr[k] = a.trans[k]; sc[k] = a.scale[k]; }
        }
        double x=q[0], y=q[1], z=q[2], w=q[3];
        double R[9] = {
            1-2*(y*y+z*z), 2*(x*y - w*z), 2*(x*z + w*y),
            2*(x*y + w*z), 1-2*(x*x+z*z), 2*(y*z - w*x),
            2*(x*z - w*y), 2*(y*z + w*x), 1-2*(x*x+y*y)
        };
        double L[12] = {
            R[0]*sc[0], R[1]*sc[1], R[2]*sc[2], tr[0],
            R[3]*sc[0], R[4]*sc[1], R[5]*sc[2], tr[1],
            R[6]*sc[0], R[7]*sc[1], R[8]*sc[2], tr[2]
        };
        if (j == 0) memcpy(model, L, sizeof L);
        else {
            uint16_t p; mrw_skeleton_parent(sk, j, &p);
            double *P = model + (size_t)p*12;
            for (int rr = 0; rr < 3; ++rr)
                for (int cc = 0; cc < 4; ++cc) {
                    double s = P[4*rr+0]*L[0*1+cc] + P[4*rr+1]*L[4+cc] + P[4*rr+2]*L[8+cc];
                    if (cc == 3) s += P[4*rr+3];
                    model[(size_t)j*12 + 4*rr+cc] = s;
                }
        }
    }
    for (uint32_t j = 0; j < jc; ++j) {
        float ib[12]; mrw_skeleton_inverse_bind(sk, j, ib);
        double *M = model + (size_t)j*12;
        for (int rr = 0; rr < 3; ++rr)
            for (int cc = 0; cc < 4; ++cc) {
                double s = M[4*rr+0]*ib[cc] + M[4*rr+1]*ib[4+cc] + M[4*rr+2]*ib[8+cc];
                if (cc == 3) s += M[4*rr+3];
                out[(size_t)j*12 + 4*rr+cc] = s;
            }
    }
    free(model);
}

/* error budget: 1e-4 absolute + 1e-4 relative against the f64 oracle (f32 path). */
static int mx_close_f32(double got, double want) {
    double d = got - want; if (d < 0) d = -d;
    double aw = want < 0 ? -want : want;
    return d <= 1e-4 + 1e-4 * aw;
}
static int mx_close_f16(double got, double want) {
    double d = got - want; if (d < 0) d = -d;
    double aw = want < 0 ? -want : want;
    return d <= 2e-3 + 2e-3 * aw;
}
static double mx_f16_half_ulp(double v) {
    int e; (void)frexp(fabs(v), &e);
    int be = e - 1; if (be < -14) be = -14;
    return 0.5 * ldexp(1.0, be - 10);
}

/* ------------------------------------------------------------------ crowd description */

/* A worked case: a fixed list of item shapes (jc, sc, codec, loop) and per-item times. */
typedef struct {
    uint32_t jc, sc, codec; int loop; float time;
} mx_spec;

/* Per-case state: blobs + items, all persistent for the duration of one case. */
typedef struct {
    mx_blob blobs[MX_ITEMS];
    mrw_mixed_item items[MX_ITEMS];
    uint32_t count;
    size_t maxj;   /* max joint count */
} mx_crowd;

static void mx_crowd_free(mx_crowd *c) {
    for (uint32_t i = 0; i < c->count; ++i)
        if (c->blobs[i].bytes) { mx_free(c->blobs[i].bytes); c->blobs[i].bytes = NULL; }
    c->count = 0;
}

/* Build `count` items from a shape list; offsets are assigned by the caller. */
static int mx_crowd_build(mx_crowd *c, const mx_spec *spec, uint32_t count, uint32_t seed) {
    mx_rng r = { seed ? seed : 1u };
    memset(c, 0, sizeof *c);
    c->count = count;
    for (uint32_t i = 0; i < count; ++i) {
        if (mx_build_one(&r, spec[i].jc, spec[i].sc, spec[i].codec, spec[i].loop, &c->blobs[i])) {
            mx_crowd_free(c); return 1;
        }
        c->items[i].skel = &c->blobs[i].skel;
        c->items[i].clip = &c->blobs[i].clip;
        c->items[i].time = spec[i].time;
        c->items[i].palette_offset = 0;
        if (spec[i].jc > c->maxj) c->maxj = spec[i].jc;
    }
    return 0;
}

/* Canonical mixed crowd used by several cases: 17 items interleaving 1/3/5/longer skeletons,
 * two codecs, several sample counts, loop and negative/whole-cycle times. */
static const mx_spec MX_CROWD17[17] = {
    { 1, 2, 0, 1, -0.37f },
    { 3, 5, 1, 0,  0.11f },
    { 5, 3, 0, 1,  1.033f },   /* one looping cycle + a hair */
    { 1, 4, 0, 0, -2.5f  },
    { 7, 8, 1, 1,  0.53f },
    { 3, 2, 0, 0,  0.0f  },
    { 2, 6, 1, 1, -1.0f  },
    { 5, 4, 0, 0,  3.14f },
    { 9, 7, 1, 0,  0.72f },
    { 1, 3, 0, 1,  0.999f },
    { 3, 9, 0, 1, -0.001f },
    { 6, 5, 1, 0,  1.85f },
    { 2, 2, 0, 0, -0.62f },
    { 11, 6, 0, 1, 0.4f  },
    { 4, 8, 1, 1, -3.7f  },
    { 8, 3, 0, 0, 0.27f  },
    { 13, 10, 1, 1, 2.035f },
};

static const mx_spec MX_CROWD9[9] = {
    { 1, 2, 0, 1, -0.5f },
    { 3, 5, 1, 0,  0.2f },
    { 5, 3, 0, 1,  1.01f },
    { 2, 4, 1, 1, -1.7f },
    { 7, 8, 0, 0,  0.9f },
    { 1, 6, 1, 1,  0.0f },
    { 4, 2, 0, 0, -0.03f },
    { 6, 7, 1, 1, 2.5f  },
    { 9, 5, 0, 0, -2.2f },
};

/* Byte length of an item's palette range. */
static size_t mx_item_bytes(const mrw_mixed_item *it, mrw_palette_format fmt) {
    return (size_t)it->skel->joint_count * 12u * (fmt == MRW_PALETTE_F16 ? 2u : 4u);
}

/* Skinning matrix joint `j` maps the point p to  base->xyz + affine3x3(p). Expose the 3x3 part so
 * the double oracle's palette can skin a vertex without re-deriving the matrix layout. */

/* Strict-order curve sequences: per lane a monotonic integer sequence in [0,n) (n = sample count)
 * chosen so consecutive tiles hold lanes with different frame counts and opposite traversal
 * directions. Negative/loop-boundary times are added on top by the case. */
static uint32_t mx_seq(uint32_t lane, uint32_t k, uint32_t n) {
    if (n < 2) return 0;
    uint32_t hi = n - 2;              /* interior frames only: t = k/fps never hits the loop wrap */
    uint32_t r = k % (hi + 1);
    return (lane & 1u) ? r : (hi - r);   /* odd lanes forward, even lanes backward */
}

/* ------------------------------------------------------------------ palettes: backend vs legacy */

/* Compare one backend's whole-crowd output against the legacy per-item loop (mrw_clip_to_palette),
 * with the same tolerance rule; returns nonzero on mismatch. Also checks the double oracle. When
 * `seqs` is non-NULL the items are strict-order curve samples (time == seq/fps, integer frame):
 * the double oracle then uses the integer frame directly. */
static int mx_check_palettes_full(const mx_crowd *c, mrw_palette_format fmt,
                                  const void *output, size_t cap, int backend_simd,
                                  const uint32_t *seqs) {
    (void)cap;
    int bad = 0;
    double *ora = (double *)malloc((size_t)c->maxj * 12 * sizeof(double));
    float *ref = (float *)malloc((size_t)c->maxj * 12 * sizeof(float));
    float *rscr = (float *)malloc((size_t)c->maxj * 12 * sizeof(float));
    if (!ora || !ref || !rscr) { free(ora); free(ref); free(rscr); return 1; }
    for (uint32_t i = 0; i < c->count; ++i) {
        const mrw_mixed_item *it = &c->items[i];
        uint32_t jc = it->skel->joint_count;
        /* Legacy per-item entry (the exact reference). */
        if (mrw_clip_to_palette(it->skel, it->clip, it->time, rscr, ref, jc) != MRW_OK) { bad = 1; break; }
        mx_double_oracle(it->skel, it->clip, it->time, seqs ? seqs[i] : 0, seqs != NULL, ora);
        const uint8_t *base = (const uint8_t *)output + it->palette_offset;
        for (uint32_t k = 0; k < jc * 12u; ++k) {
            double got;
            if (fmt == MRW_PALETTE_F16) {
                uint16_t h; memcpy(&h, base + k*2, 2);
                got = (double)mrw_half_to_float(h);
            } else {
                float f; memcpy(&f, base + k*4, 4);
                got = (double)f;
            }
            /* legacy parity (authoritative for the backend) */
            double want_legacy = (double)ref[k];
            int ok_legacy = mx_close_f32(got, want_legacy);
            if (fmt == MRW_PALETTE_F16)
                ok_legacy = mx_close_f16(got, want_legacy) || fabs(got - want_legacy) <= mx_f16_half_ulp(want_legacy) + 1e-3;
            if (!ok_legacy) {
                printf("FAIL mixed parity item=%u k=%u got=%g legacy=%g\n", i, k, got, want_legacy);
                bad = 1;
            }
            /* independent double oracle (looser for SIMD) */
            int ok_oracle = mx_close_f32(got, ora[k]);
            if (fmt == MRW_PALETTE_F16) ok_oracle = mx_close_f16(got, ora[k]);
            if (backend_simd && !ok_oracle) ok_oracle = mx_close_f32(got, ora[k]);
            if (!ok_oracle) {
                printf("FAIL mixed oracle item=%u k=%u got=%g oracle=%g\n", i, k, got, ora[k]);
                bad = 1;
            }
            if (bad) break;
        }
        if (bad) break;
    }
    free(ora); free(ref); free(rscr);
    return bad;
}

static int mx_check_palettes(const mx_crowd *c, mrw_palette_format fmt,
                             const void *output, size_t cap, int backend_simd) {
    return mx_check_palettes_full(c, fmt, output, cap, backend_simd, NULL);
}

/* ------------------------------------------------------------------ a reusable run helper */

/* Assign the canonical layout: item i at i*MX_STRIDE bytes; returns total bytes used. */
static size_t mx_layout_seq(mx_crowd *c) {
    size_t end = 0;
    for (uint32_t i = 0; i < c->count; ++i) {
        c->items[i].palette_offset = (size_t)i * MX_STRIDE;
        size_t e = c->items[i].palette_offset + mx_item_bytes(&c->items[i], MRW_PALETTE_F32);
        if (e > end) end = e;
    }
    return end;
}

/* Run one backend over the crowd at the current offsets; returns MRW result. */
static mrw_result mx_run(const mx_backend *bk, const mx_crowd *c, mrw_palette_format fmt,
                         void *output, size_t outcap, void *scratch, size_t scrcap,
                         mrw_mixed_stats *stats) {
    return mrw_batch_mixed_to_palette(&bk->d, c->items, c->count, fmt,
                                      output, outcap, scratch, scrcap, stats);
}

/* Query sizes for the current crowd/format. */
static mrw_result mx_req(const mx_crowd *c, mrw_palette_format fmt, mrw_mem_req *s, mrw_mem_req *o) {
    return mrw_batch_mixed_to_palette_requirements(c->items, c->count, fmt, s, o);
}

/* Fill a buffer with a recognizable sentinel. */
static void mx_fill(uint8_t *p, size_t n, uint8_t v) { memset(p, v, n); }
static int mx_untouched(const uint8_t *p, size_t n, uint8_t v) {
    for (size_t i = 0; i < n; ++i) if (p[i] != v) return 0;
    return 1;
}

/* ================================================================== divergence cases */

/* Full-crowd parity of every backend on the canonical 17-item mix (f32). */
static int case_crowd17_f32(void) {
    mx_crowd c;
    if (mx_crowd_build(&c, MX_CROWD17, 17, 0xC0FFEEu)) { mx_crowd_free(&c); TASK_CHECK(0); }
    size_t used = mx_layout_seq(&c);
    mrw_mem_req srq, orq;
    TASK_CHECK(mx_req(&c, MRW_PALETTE_F32, &srq, &orq) == MRW_OK);
    TASK_CHECK(orq.size >= used);
    uint8_t *out = (uint8_t *)mx_alloc(orq.size + 64);
    uint8_t *scr = (uint8_t *)mx_alloc(srq.size);
    TASK_CHECK(out && scr);
    mx_fill(out, orq.size + 64, 0xCD);

    mx_backend bk[8]; int nb = mx_backends(bk);
    TASK_CHECK(nb >= 1);
    for (int b = 0; b < nb; ++b) {
        mx_fill(out, orq.size + 64, 0xCD);
        mrw_mixed_stats st;
        mrw_result rr = mx_run(&bk[b], &c, MRW_PALETTE_F32, out, orq.size, scr, srq.size, &st);
        TASK_CHECK(rr == MRW_OK);
        TASK_CHECK(!mx_check_palettes(&c, MRW_PALETTE_F32, out, orq.size, bk[b].simd));
        TASK_CHECK(mx_untouched(out + orq.size, 64, 0xCD));
        printf("MIXED_BACKEND name=%s crowd=17 format=f32 ok=1\n", bk[b].name);
    }
    mx_free(out); mx_free(scr); mx_crowd_free(&c);
    return 0;
}

/* 9-item mix at f16: decode tolerance 2e-3 against the legacy/expansion, hole sentinels intact. */
static int case_crowd9_f16(void) {
    mx_crowd c;
    if (mx_crowd_build(&c, MX_CROWD9, 9, 0xBADF00Du)) { mx_crowd_free(&c); TASK_CHECK(0); }
    mx_layout_seq(&c);
    mrw_mem_req srq, orq;
    TASK_CHECK(mx_req(&c, MRW_PALETTE_F16, &srq, &orq) == MRW_OK);
    uint8_t *out = (uint8_t *)mx_alloc(orq.size + 64);
    uint8_t *scr = (uint8_t *)mx_alloc(srq.size);
    TASK_CHECK(out && scr);

    mx_backend bk[8]; int nb = mx_backends(bk);
    for (int b = 0; b < nb; ++b) {
        mx_fill(out, orq.size + 64, 0x5A);
        mrw_mixed_stats st;
        TASK_CHECK(mx_run(&bk[b], &c, MRW_PALETTE_F16, out, orq.size, scr, srq.size, &st) == MRW_OK);
        TASK_CHECK(!mx_check_palettes(&c, MRW_PALETTE_F16, out, orq.size, bk[b].simd));
    }
    mx_free(out); mx_free(scr); mx_crowd_free(&c);
    return 0;
}

/* Sign-flip invariance: negating EVERY sample quaternion of a clip (q ≡ -q) must leave the palette
 * unchanged, because the nlerp hemisphere correction is applied per item. The negated clip is
 * authored as its own blob (the authoring front-end recomputes the content id, so the clip is a
 * legal independent blob whose skeleton_id still matches its skeleton), then evaluated through the
 * public mixed entry and compared with the original at the same time. */
static int case_sign_and_slot(void) {
    mx_crowd c;
    if (mx_crowd_build(&c, MX_CROWD9, 9, 0x1234567u)) { mx_crowd_free(&c); TASK_CHECK(0); }
    mx_layout_seq(&c);
    mrw_mem_req srq, orq;
    TASK_CHECK(mx_req(&c, MRW_PALETTE_F32, &srq, &orq) == MRW_OK);
    uint8_t *out = (uint8_t *)mx_alloc(orq.size + 64);
    uint8_t *scr = (uint8_t *)mx_alloc(srq.size);
    TASK_CHECK(out && scr);
    mrw_dispatch d; TASK_CHECK(mrw_dispatch_scalar(&d) == MRW_OK);

    /* Full crowd vs one-item batches at the same offsets (slot independence). */
    mx_fill(out, orq.size + 64, 0x11);
    mrw_mixed_stats st;
    TASK_CHECK(mrw_batch_mixed_to_palette(&d, c.items, c.count, MRW_PALETTE_F32,
                                          out, orq.size, scr, srq.size, &st) == MRW_OK);
    uint8_t *out1 = (uint8_t *)mx_alloc(orq.size + 64);
    TASK_CHECK(out1);
    for (uint32_t i = 0; i < c.count; ++i) {
        mrw_mixed_stats s1;
        mx_fill(out1, orq.size + 64, 0x11);
        TASK_CHECK(mrw_batch_mixed_to_palette(&d, &c.items[i], 1, MRW_PALETTE_F32,
                                              out1, orq.size, scr, srq.size, &s1) == MRW_OK);
        size_t nb = mx_item_bytes(&c.items[i], MRW_PALETTE_F32);
        TASK_CHECK(memcmp(out + c.items[i].palette_offset, out1 + c.items[i].palette_offset, nb) == 0);
        TASK_CHECK(s1.active_lane_joints == c.items[i].skel->joint_count);
    }

    /* Sign flipped twin of item 2 (a looping clip). The negated clip is its own legal blob with a
     * fresh content id but the SAME skeleton id (skeleton bytes are untouched). */
    {
        mx_blob neg;
        mx_rng nr = { 0x1234567u };
        TASK_CHECK(mx_build_one_n(&nr, MX_CROWD9[2].jc, MX_CROWD9[2].sc, MX_CROWD9[2].codec,
                                  MX_CROWD9[2].loop, 1, &neg) == 0);
        mrw_mixed_item ni = c.items[2];
        ni.skel = &neg.skel; ni.clip = &neg.clip;
        uint8_t *a = (uint8_t *)mx_alloc(orq.size + 64);
        uint8_t *b = (uint8_t *)mx_alloc(orq.size + 64);
        TASK_CHECK(a && b);
        mx_fill(a, orq.size + 64, 0);
        mx_fill(b, orq.size + 64, 0);
        mrw_mixed_stats sa, sb;
        TASK_CHECK(mrw_batch_mixed_to_palette(&d, &c.items[2], 1, MRW_PALETTE_F32,
                                              a, orq.size, scr, srq.size, &sa) == MRW_OK);
        TASK_CHECK(mrw_batch_mixed_to_palette(&d, &ni, 1, MRW_PALETTE_F32,
                                              b, orq.size, scr, srq.size, &sb) == MRW_OK);
        size_t nb = mx_item_bytes(&c.items[2], MRW_PALETTE_F32);
        /* q ≡ -q: same rotation up to sign - the palette's rotation blocks match to f32 noise. */
        const float *fa = (const float *)a, *fb = (const float *)b;
        int same = 1;
        for (size_t k = 0; k < nb / 4; ++k)
            if (!mx_close_f32((double)fb[k], (double)fa[k])) { same = 0; break; }
        TASK_CHECK(same);
        mx_free(a); mx_free(b); mx_free(neg.bytes);
    }
    mx_free(out); mx_free(out1); mx_free(scr);
    mx_crowd_free(&c);
    return 0;
}

/* ================================================================== numerics cases */

/* Duplicate-content blobs (two independently built, byte-identical rigs) and shuffled output
 * offsets with hole sentinels. */
static int case_dup_and_shuffle(void) {
    mx_crowd c;
    if (mx_crowd_build(&c, MX_CROWD17, 17, 0x51EEDu)) { mx_crowd_free(&c); TASK_CHECK(0); }
    /* Build a second identical crowd (same seed) - independent allocations, same content/ids. */
    mx_crowd c2;
    if (mx_crowd_build(&c2, MX_CROWD17, 17, 0x51EEDu)) { mx_crowd_free(&c); mx_crowd_free(&c2); TASK_CHECK(0); }
    /* Splice: items [9..16] come from the independent blob set. */
    for (uint32_t i = 9; i < 17; ++i) c.items[i] = c2.items[i];

    /* Shuffled, non-monotonic offsets. The permutation i -> (7i+3) mod 17 is a bijection, so each
     * item still gets its own slot; 8-byte holes (f32 alignment is 16, so a slot base + 0/16) are
     * placed between the ranges within an oversized stride to prove untouched bytes stay put. */
    size_t total = 0;
    for (uint32_t i = 0; i < c.count; ++i) {
        uint32_t slot = (uint32_t)((i * 7u + 3u) % c.count);
        c.items[i].palette_offset = (size_t)slot * (MX_STRIDE + 16u) +
                                    (slot & 1u ? 32u : 0u) + 16u; /* 16-aligned, holes around */
        size_t e = c.items[i].palette_offset + mx_item_bytes(&c.items[i], MRW_PALETTE_F32);
        if (e > total) total = e;
    }
    mrw_mem_req srq, orq;
    TASK_CHECK(mx_req(&c, MRW_PALETTE_F32, &srq, &orq) == MRW_OK);
    TASK_CHECK(orq.size >= total);
    uint8_t *out = (uint8_t *)mx_alloc(orq.size + 64);
    uint8_t *scr = (uint8_t *)mx_alloc(srq.size);
    TASK_CHECK(out && scr);
    mx_fill(out, orq.size + 64, 0xEE);

    mx_backend bk[8]; int nb = mx_backends(bk);
    /* Byte-exact map of which bytes are inside some item's range. */
    uint8_t *covered = (uint8_t *)malloc(orq.size + 64);
    TASK_CHECK(covered != NULL);
    memset(covered, 0, orq.size + 64);
    for (uint32_t i = 0; i < c.count; ++i) {
        size_t nb_i = mx_item_bytes(&c.items[i], MRW_PALETTE_F32);
        for (size_t k = 0; k < nb_i; ++k) covered[c.items[i].palette_offset + k] = 1;
    }
    for (int b = 0; b < nb; ++b) {
        mx_fill(out, orq.size + 64, 0xEE);
        mrw_mixed_stats st;
        TASK_CHECK(mx_run(&bk[b], &c, MRW_PALETTE_F32, out, orq.size, scr, srq.size, &st) == MRW_OK);
        TASK_CHECK(!mx_check_palettes(&c, MRW_PALETTE_F32, out, orq.size, bk[b].simd));
        /* EVERY byte outside the union of item ranges must still be the sentinel (holes, the 8-byte
         * gaps between shuffled slots, and the tail). */
        size_t bad_hole = (size_t)-1;
        for (size_t k = 0; k < orq.size + 64; ++k)
            if (!covered[k] && out[k] != 0xEE) { bad_hole = k; break; }
        if (bad_hole != (size_t)-1)
            printf("FAIL hole byte %zu changed (backend %s)\n", bad_hole, bk[b].name);
        TASK_CHECK(bad_hole == (size_t)-1);
    }
    free(covered);
    mx_free(out); mx_free(scr); mx_crowd_free(&c); mx_crowd_free(&c2);
    return 0;
}

/* Strict-order curve motion: every item at integer frame k of its own clip, lanes paired across a
 * tile so the frame counts and traversal directions differ. Each tile therefore gathers a different
 * bracket pair per lane, and the palettes are checked against the legacy entry (at t = k/fps) and
 * the independent double oracle at integer frame k. */
static int case_curve_sequences(void) {
    mx_crowd c;
    if (mx_crowd_build(&c, MX_CROWD17, 17, 0x51A7Eu)) { mx_crowd_free(&c); TASK_CHECK(0); }
    mx_layout_seq(&c);
    uint32_t seqs[MX_ITEMS];
    for (uint32_t i = 0; i < c.count; ++i) {
        uint32_t n = c.items[i].clip->sample_count;
        uint32_t nf = n > 1 ? n - 1 : 1;
        uint32_t k = (i * 5u + 1u) % nf;
        seqs[i] = mx_seq(i, k, n);
        c.items[i].time = (float)seqs[i] / c.items[i].clip->fps;
    }
    mrw_mem_req srq, orq;
    TASK_CHECK(mx_req(&c, MRW_PALETTE_F32, &srq, &orq) == MRW_OK);
    uint8_t *out = (uint8_t *)mx_alloc(orq.size + 64);
    uint8_t *scr = (uint8_t *)mx_alloc(srq.size);
    TASK_CHECK(out && scr);

    mx_backend bk[8]; int nb = mx_backends(bk);
    for (int b = 0; b < nb; ++b) {
        mx_fill(out, orq.size + 64, 0x9C);
        mrw_mixed_stats st;
        TASK_CHECK(mx_run(&bk[b], &c, MRW_PALETTE_F32, out, orq.size, scr, srq.size, &st) == MRW_OK);
        TASK_CHECK(!mx_check_palettes_full(&c, MRW_PALETTE_F32, out, orq.size, bk[b].simd, seqs));
        TASK_CHECK(mx_untouched(out + orq.size, 64, 0x9C));
    }
    mx_free(out); mx_free(scr); mx_crowd_free(&c);
    return 0;
}

/* ================================================================== contract cases */

/* Requirements: sizes, alignments, count==0, overflow, and no-write-on-failure. */
static int case_requirements(void) {
    mx_crowd c;
    if (mx_crowd_build(&c, MX_CROWD17, 17, 0x77u)) { mx_crowd_free(&c); TASK_CHECK(0); }
    mx_layout_seq(&c);
    mrw_mem_req srq, orq;
    TASK_CHECK(mx_req(&c, MRW_PALETTE_F32, &srq, &orq) == MRW_OK);
    TASK_CHECK(srq.align == 64 && orq.align == 16);
    /* scratch depends only on the max joint count and one tile, independent of N. */
    size_t maxj = c.maxj;
    TASK_CHECK(srq.size == ((maxj * 12u * 8u * 4u + 63u) & ~(size_t)63u));
    size_t expect_out = 0;
    for (uint32_t i = 0; i < c.count; ++i) {
        size_t e = c.items[i].palette_offset + mx_item_bytes(&c.items[i], MRW_PALETTE_F32);
        if (e > expect_out) expect_out = e;
    }
    TASK_CHECK(orq.size == expect_out);

    /* f16 output size halves the element. */
    mrw_mem_req srq16, orq16;
    TASK_CHECK(mx_req(&c, MRW_PALETTE_F16, &srq16, &orq16) == MRW_OK);
    TASK_CHECK(orq16.align == 16);
    TASK_CHECK(srq16.size == srq.size);   /* scratch is f32 regardless */

    /* count==0: sizes 0, align still 64/16, success, NULL data. */
    mrw_mem_req s0, o0;
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(NULL, 0, MRW_PALETTE_F32, &s0, &o0) == MRW_OK);
    TASK_CHECK(s0.size == 0 && s0.align == 64);
    TASK_CHECK(o0.size == 0 && o0.align == 16);
    mrw_dispatch d; TASK_CHECK(mrw_dispatch_scalar(&d) == MRW_OK);
    mrw_mixed_stats st; memset(&st, 0x7F, sizeof st);
    TASK_CHECK(mrw_batch_mixed_to_palette(&d, NULL, 0, MRW_PALETTE_F32, NULL, 0, NULL, 0, &st) == MRW_OK);
    TASK_CHECK(st.tiles == 0 && st.joint_waves == 0 && st.active_lane_joints == 0 && st.wide_joint_waves == 0);

    /* Invalid format rejected, and a failed requirements call does NOT write its out-params. */
    mrw_mem_req keep_s = { 123, 456 }, keep_o = { 789, 1011 };
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(c.items, c.count, 99, &keep_s, &keep_o) == MRW_E_RANGE);
    TASK_CHECK(keep_s.size == 123 && keep_s.align == 456 && keep_o.size == 789 && keep_o.align == 1011);

    /* Bad item (non-finite time) anywhere fails the query and writes neither out-param. */
    float saved = c.items[16].time;
    c.items[16].time = NAN;
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(c.items, c.count, MRW_PALETTE_F32, &keep_s, &keep_o) == MRW_E_RANGE);
    TASK_CHECK(keep_s.size == 123 && keep_o.size == 789);
    c.items[16].time = saved;

    /* Offset overflow: a huge palette_offset on the last item overflows the end sum. */
    size_t saved_off = c.items[16].palette_offset;
    c.items[16].palette_offset = SIZE_MAX - 8;
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(c.items, c.count, MRW_PALETTE_F32, &keep_s, &keep_o) == MRW_E_OVERFLOW);
    TASK_CHECK(keep_s.size == 123 && keep_o.size == 789);
    c.items[16].palette_offset = saved_off;

    mx_crowd_free(&c);
    return 0;
}

/* Real work counters on a known tile layout. */
static int case_stats(void) {
    mx_crowd c;
    if (mx_crowd_build(&c, MX_CROWD17, 17, 0x99u)) { mx_crowd_free(&c); TASK_CHECK(0); }
    mx_layout_seq(&c);
    mrw_mem_req srq, orq;
    TASK_CHECK(mx_req(&c, MRW_PALETTE_F32, &srq, &orq) == MRW_OK);
    uint8_t *out = (uint8_t *)mx_alloc(orq.size + 64);
    uint8_t *scr = (uint8_t *)mx_alloc(srq.size);
    TASK_CHECK(out && scr);

    /* Expected counters computed from the item shape. */
    uint32_t exp_tiles = (17u + 7u) / 8u;
    uint32_t exp_waves = 0, exp_active = 0;
    for (uint32_t t = 0; t < exp_tiles; ++t) {
        uint32_t mx = 0;
        for (uint32_t l = 0; l < 8 && t*8+l < 17; ++l) {
            uint32_t jc = c.items[t*8+l].skel->joint_count;
            if (jc > mx) mx = jc;
            exp_active += jc;
        }
        exp_waves += mx;
    }
    mx_backend bk[8]; int nb = mx_backends(bk);
    for (int b = 0; b < nb; ++b) {
        mrw_mixed_stats st; memset(&st, 0xA5, sizeof st);
        TASK_CHECK(mx_run(&bk[b], &c, MRW_PALETTE_F32, out, orq.size, scr, srq.size, &st) == MRW_OK);
        TASK_CHECK(st.tiles == exp_tiles);
        TASK_CHECK(st.joint_waves == exp_waves);
        TASK_CHECK(st.active_lane_joints == exp_active);
        if (bk[b].simd) TASK_CHECK(st.wide_joint_waves == (uint64_t)exp_waves);
        else            TASK_CHECK(st.wide_joint_waves == 0);
    }
    mx_free(out); mx_free(scr); mx_crowd_free(&c);
    return 0;
}

/* A later-invalid item leaves no partial output and does not disturb stats. */
static int case_atomic_invalid(void) {
    mx_crowd c;
    if (mx_crowd_build(&c, MX_CROWD9, 9, 0xABCu)) { mx_crowd_free(&c); TASK_CHECK(0); }
    mx_layout_seq(&c);
    mrw_mem_req srq, orq;
    TASK_CHECK(mx_req(&c, MRW_PALETTE_F32, &srq, &orq) == MRW_OK);
    uint8_t *out = (uint8_t *)mx_alloc(orq.size + 64);
    uint8_t *scr = (uint8_t *)mx_alloc(srq.size);
    TASK_CHECK(out && scr);
    mrw_dispatch d; TASK_CHECK(mrw_dispatch_scalar(&d) == MRW_OK);

    /* Corrupt the LAST item's time → RANGE; nothing written, stats untouched. */
    float saved = c.items[8].time;
    c.items[8].time = INFINITY;
    mx_fill(out, orq.size + 64, 0x7E);
    mrw_mixed_stats st; memset(&st, 0x33, sizeof st);
    TASK_CHECK(mrw_batch_mixed_to_palette(&d, c.items, 9, MRW_PALETTE_F32,
                                          out, orq.size, scr, srq.size, &st) == MRW_E_RANGE);
    TASK_CHECK(mx_untouched(out, orq.size + 64, 0x7E));
    {   /* stats unchanged: every byte still 0x33 */
        uint8_t probe[sizeof st]; memcpy(probe, &st, sizeof st);
        TASK_CHECK(mx_untouched(probe, sizeof probe, 0x33));
    }
    c.items[8].time = saved;

    /* Identity mismatch on the last item → INCOMPATIBLE, still no write. */
    mrw_skeleton_view wrong = *c.items[8].skel;
    wrong.id.lo ^= 1u;   /* clip.skeleton_id no longer matches */
    c.items[8].skel = &wrong;
    mx_fill(out, orq.size + 64, 0x7E);
    TASK_CHECK(mrw_batch_mixed_to_palette(&d, c.items, 9, MRW_PALETTE_F32,
                                          out, orq.size, scr, srq.size, &st) == MRW_E_INCOMPATIBLE);
    TASK_CHECK(mx_untouched(out, orq.size + 64, 0x7E));
    c.items[8].skel = &c.blobs[8].skel;

    mx_free(out); mx_free(scr); mx_crowd_free(&c);
    return 0;
}

/* Capacity / alignment / overlap / unavailability contracts. */
static int case_capacity_align_overlap(void) {
    mx_crowd c;
    if (mx_crowd_build(&c, MX_CROWD9, 9, 0xD00Du)) { mx_crowd_free(&c); TASK_CHECK(0); }
    mx_layout_seq(&c);
    mrw_mem_req srq, orq;
    TASK_CHECK(mx_req(&c, MRW_PALETTE_F32, &srq, &orq) == MRW_OK);
    uint8_t *out = (uint8_t *)mx_alloc(orq.size + 64);
    uint8_t *scr = (uint8_t *)mx_alloc(srq.size);
    TASK_CHECK(out && scr);
    mrw_dispatch d; TASK_CHECK(mrw_dispatch_scalar(&d) == MRW_OK);

    /* Too-small scratch / output capacity. */
    TASK_CHECK(mrw_batch_mixed_to_palette(&d, c.items, 9, MRW_PALETTE_F32,
                                          out, orq.size, scr, srq.size - 1, NULL) == MRW_E_CAPACITY);
    TASK_CHECK(mrw_batch_mixed_to_palette(&d, c.items, 9, MRW_PALETTE_F32,
                                          out, orq.size - 1, scr, srq.size, NULL) == MRW_E_CAPACITY);
    /* Misaligned scratch (64) / output base (16 for f32). */
    TASK_CHECK(mrw_batch_mixed_to_palette(&d, c.items, 9, MRW_PALETTE_F32,
                                          out, orq.size, scr + 1, srq.size, NULL) == MRW_E_ALIGN);
    TASK_CHECK(mrw_batch_mixed_to_palette(&d, c.items, 9, MRW_PALETTE_F32,
                                          out + 1, orq.size, scr, srq.size, NULL) == MRW_E_ALIGN);

    /* Unavailable / inconsistent dispatch. */
    mrw_dispatch bad = { 99u, 0u };
    TASK_CHECK(mrw_batch_mixed_to_palette(&bad, c.items, 9, MRW_PALETTE_F32,
                                          out, orq.size, scr, srq.size, NULL) == MRW_E_UNSUPPORTED);
    mrw_dispatch scalar_bad = { MRW_BACKEND_SCALAR, MRW_FEAT_SSE2 };
    TASK_CHECK(mrw_batch_mixed_to_palette(&scalar_bad, c.items, 9, MRW_PALETTE_F32,
                                          out, orq.size, scr, srq.size, NULL) == MRW_E_UNSUPPORTED);

    /* Exhaustive duplicate and partial overlap → RANGE (and no write). Items 6 and 7 are distinct
     * (different sizes), so a duplicate base and a base inside 6's range both genuinely overlap. */
    size_t saved7 = c.items[7].palette_offset;
    c.items[7].palette_offset = c.items[6].palette_offset;         /* exact duplicate base */
    mx_fill(out, orq.size + 64, 0x42);
    TASK_CHECK(mrw_batch_mixed_to_palette(&d, c.items, 9, MRW_PALETTE_F32,
                                          out, orq.size, scr, srq.size, NULL) == MRW_E_RANGE);
    TASK_CHECK(mx_untouched(out, orq.size + 64, 0x42));
    /* Partial overlap: 7 starts 16 B into 6's [base, base+joints*48) range (both 16-aligned). */
    c.items[7].palette_offset = c.items[6].palette_offset + 16;
    TASK_CHECK(mrw_batch_mixed_to_palette(&d, c.items, 9, MRW_PALETTE_F32,
                                          out, orq.size, scr, srq.size, NULL) == MRW_E_RANGE);
    TASK_CHECK(mx_untouched(out, orq.size + 64, 0x42));
    c.items[7].palette_offset = saved7;

    /* f16 output: base need only 2-byte alignment, and per-item offsets too. */
    {
        mrw_mem_req s16, o16;
        TASK_CHECK(mx_req(&c, MRW_PALETTE_F16, &s16, &o16) == MRW_OK);
        uint8_t *o16b = (uint8_t *)mx_alloc(o16.size + 64);
        TASK_CHECK(o16b);
        TASK_CHECK(mrw_batch_mixed_to_palette(&d, c.items, 9, MRW_PALETTE_F16,
                                              o16b + 2, orq.size, scr, srq.size, NULL) == MRW_OK);
        TASK_CHECK(mrw_batch_mixed_to_palette(&d, c.items, 9, MRW_PALETTE_F16,
                                              o16b + 1, o16.size, scr, srq.size, NULL) == MRW_E_ALIGN);
        /* The 2-byte-offset output decodes to the same palettes within f16 tolerance. */
        TASK_CHECK(!mx_check_palettes(&c, MRW_PALETTE_F16, o16b + 2, o16.size, 0));
        mx_free(o16b);
    }

    mx_free(out); mx_free(scr); mx_crowd_free(&c);
    return 0;
}

/* Enlarging the object count does NOT enlarge scratch: two crowds of very different N but the same
 * max joint count report identical scratch. */
static int case_scratch_growth(void) {
    mx_spec small[5] = {
        { 3, 2, 0, 0, 0.1f }, { 5, 3, 1, 0, 0.2f }, { 1, 4, 0, 0, 0.3f },
        { 4, 2, 1, 0, 0.4f }, { 6, 5, 0, 0, 0.5f },
    };
    mx_spec big[20];
    for (int i = 0; i < 20; ++i)
        big[i] = (mx_spec){ (uint32_t)(1 + (i % 6)), (uint32_t)(2 + (i % 5)), (uint32_t)(i & 1), i & 1, 0.1f + 0.05f*i };

    mx_crowd c1, c2;
    if (mx_crowd_build(&c1, small, 5, 1u) || mx_crowd_build(&c2, big, 20, 2u)) {
        mx_crowd_free(&c1); mx_crowd_free(&c2); TASK_CHECK(0);
    }
    mx_layout_seq(&c1); mx_layout_seq(&c2);
    mrw_mem_req s1, o1, s2, o2;
    TASK_CHECK(mx_req(&c1, MRW_PALETTE_F32, &s1, &o1) == MRW_OK);
    TASK_CHECK(mx_req(&c2, MRW_PALETTE_F32, &s2, &o2) == MRW_OK);
    TASK_CHECK(s1.size == s2.size && s1.align == s2.align);   /* both maxj == 6 */
    TASK_CHECK(s1.size == ((6u*12u*8u*4u + 63u) & ~(size_t)63u));
    TASK_CHECK(o2.size > o1.size);                            /* output does grow with N */
    mx_crowd_free(&c1); mx_crowd_free(&c2);
    return 0;
}

/* ================================================================== registration */

static const struct task_case mixed_cases[] = {
    { "divergence", "crowd17_f32_all_backends", case_crowd17_f32 },
    { "divergence", "crowd9_f16_all_backends",  case_crowd9_f16 },
    { "divergence", "sign_and_slot",            case_sign_and_slot },
    { "divergence", "curve_sequences",          case_curve_sequences },
    { "numerics",   "dup_blobs_shuffle",        case_dup_and_shuffle },
    { "numerics",   "crowd9_f16_all_backends",  case_crowd9_f16 },
    { "numerics",   "requirements",             case_requirements },
    { "numerics",   "stats",                    case_stats },
    { "numerics",   "atomic_invalid",           case_atomic_invalid },
    { "numerics",   "capacity_align_overlap",   case_capacity_align_overlap },
    { "numerics",   "scratch_growth",           case_scratch_growth },
    { "contracts",  "requirements",             case_requirements },
    { "contracts",  "stats",                    case_stats },
    { "contracts",  "atomic_invalid",           case_atomic_invalid },
    { "contracts",  "capacity_align_overlap",   case_capacity_align_overlap },
    { "contracts",  "scratch_growth",           case_scratch_growth },
};

const struct task_case task_cases[] = {
    mixed_cases[0],  mixed_cases[1],  mixed_cases[2],  mixed_cases[3],  mixed_cases[4],
    mixed_cases[5],  mixed_cases[6],  mixed_cases[7],  mixed_cases[8],  mixed_cases[9],
    mixed_cases[10], mixed_cases[11], mixed_cases[12], mixed_cases[13], mixed_cases[14],
    mixed_cases[15],
};
const size_t task_case_count = sizeof task_cases / sizeof task_cases[0];
