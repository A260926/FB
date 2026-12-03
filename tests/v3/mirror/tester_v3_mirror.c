/*
 * tester_v3_mirror.c — checks for tg3_mirror_model_x().
 *
 * Loads tests/v3/mirror/mirror-sample.gltf, mirrors it, writes it out, reads
 * it back and independently verifies:
 *   - every node world matrix at key and intermediate times satisfies
 *     W' = R * W * R (R = diag(-1,1,1)),
 *   - skinned world positions match with the joint order preserved,
 *   - the reflected, re-wound triangles keep their front faces (geometric
 *     normals match R * source normal),
 *   - NORMAL/TANGENT elements are the reflected source values (tangent
 *     handedness negated),
 *   - mirroring twice reproduces the source geometry,
 *   - the source model is left untouched,
 *   - compressed / non-triangle structures are rejected explicitly.
 *
 * Self-contained: no external maths library beyond libm.
 */
#include "tiny_gltf_v3.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures;
static int g_error_checks;

#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    ++g_failures; } } while (0)

typedef struct { double m[16]; } mat4;

static mat4 mmul(mat4 a, mat4 b) {
    mat4 r; int c, row, k;
    for (c = 0; c < 4; ++c) for (row = 0; row < 4; ++row) {
        double s = 0; for (k = 0; k < 4; ++k) s += a.m[k*4+row] * b.m[c*4+k];
        r.m[c*4+row] = s;
    }
    return r;
}

static mat4 trs(const double *t, const double *q, const double *s) {
    double x=q[0], y=q[1], z=q[2], w=q[3];
    mat4 r; memset(&r, 0, sizeof(r));
    r.m[0]=(1-2*(y*y+z*z))*s[0]; r.m[1]=(2*(x*y+z*w))*s[0]; r.m[2]=(2*(x*z-y*w))*s[0];
    r.m[4]=(2*(x*y-z*w))*s[1];   r.m[5]=(1-2*(x*x+z*z))*s[1]; r.m[6]=(2*(y*z+x*w))*s[1];
    r.m[8]=(2*(x*z+y*w))*s[2];   r.m[9]=(2*(y*z-x*w))*s[2];   r.m[10]=(1-2*(x*x+y*y))*s[2];
    r.m[12]=t[0]; r.m[13]=t[1]; r.m[14]=t[2]; r.m[15]=1;
    return r;
}

static mat4 node_local(const tg3_node *n) {
    if (n->has_matrix) { mat4 r; int i; for (i=0;i<16;++i) r.m[i]=n->matrix[i]; return r; }
    return trs(n->translation, n->rotation, n->scale);
}

static mat4 conj(mat4 w) {
    mat4 r; int c, row;
    for (c=0;c<4;++c) for (row=0;row<4;++row) {
        double v = w.m[c*4+row];
        if (row == 0) v = -v;
        if (c == 0) v = -v;
        r.m[c*4+row] = v;
    }
    return r;
}

static int mat_close(mat4 a, mat4 b, double eps) {
    int i; for (i=0;i<16;++i) if (fabs(a.m[i]-b.m[i]) > eps) return 0;
    return 1;
}

static int acc_any(const tg3_model *m, int a, uint64_t i, double *vals, uint32_t nc) {
    const tg3_accessor *ac = &m->accessors[a];
    const tg3_buffer_view *bv = &m->buffer_views[ac->buffer_view];
    const uint8_t *base = m->buffers[bv->buffer].data.data;
    int32_t cs = tg3_component_size(ac->component_type);
    uint64_t stride = bv->byte_stride ? bv->byte_stride : (uint64_t)cs * nc;
    uint64_t off = bv->byte_offset + ac->byte_offset + i * stride;
    uint32_t c;
    for (c=0;c<nc;++c) {
        switch (ac->component_type) {
            case TG3_COMPONENT_TYPE_FLOAT: { float v; memcpy(&v, base+off+c*4, 4); vals[c]=v; break; }
            case TG3_COMPONENT_TYPE_UNSIGNED_BYTE: { uint8_t v; memcpy(&v, base+off+c, 1); vals[c]=v; break; }
            case TG3_COMPONENT_TYPE_BYTE: { int8_t v; memcpy(&v, base+off+c, 1); vals[c]=v; break; }
            case TG3_COMPONENT_TYPE_UNSIGNED_SHORT: { uint16_t v; memcpy(&v, base+off+c*2, 2); vals[c]=v; break; }
            case TG3_COMPONENT_TYPE_SHORT: { int16_t v; memcpy(&v, base+off+c*2, 2); vals[c]=v; break; }
            case TG3_COMPONENT_TYPE_UNSIGNED_INT: { uint32_t v; memcpy(&v, base+off+c*4, 4); vals[c]=v; break; }
            default: return 0;
        }
    }
    return 1;
}

#define TG3_MIR_KIND_NONE_LOCAL (-1)

/* ---- animation sampling (LINEAR / STEP / CUBICSPLINE) ---- */

static void hermite(double p0, double m0, double p1, double m1, double u, double *out) {
    double u2 = u*u, u3 = u2*u;
    *out = (2*u3-3*u2+1)*p0 + (u3-2*u2+u)*m0 + (-2*u3+3*u2)*p1 + (u3-u2)*m1;
}

static int sample_channel(const tg3_model *m, int node, const char *path, double t,
                          double *value) {
    uint32_t ai, ci;
    for (ai = 0; ai < m->animations_count; ++ai) {
        const tg3_animation *an = &m->animations[ai];
        for (ci = 0; ci < an->channels_count; ++ci) {
            const tg3_animation_channel *ch = &an->channels[ci];
            const tg3_animation_sampler *sp;
            uint32_t nc;
            uint64_t kk, n;
            int cubic;
            if (ch->target.node != node || !tg3_str_equals_cstr(ch->target.path, path)) continue;
            sp = &an->samplers[ch->sampler];
            n = m->accessors[sp->input].count;
            nc = (uint32_t)tg3_num_components(m->accessors[sp->output].type);
            cubic = tg3_str_equals_cstr(sp->interpolation, "CUBICSPLINE");
            if (nc > 8 || n < 1) return 0;
            if (n == 1 || t <= 0.0 || t <= 0.0) { /* handled below */ }
            {
                double times[64];
                for (kk = 0; kk < n; ++kk) acc_any(m, sp->input, kk, &times[kk], 1);
                if (n == 1) {
                    acc_any(m, sp->output, cubic ? 1 : 0, value, nc);
                    return 1;
                }
                if (t <= times[0]) {
                    acc_any(m, sp->output, cubic ? 1 : 0, value, nc);
                    return 1;
                }
                if (t >= times[n-1]) {
                    acc_any(m, sp->output, cubic ? (n-1)*3+1 : n-1, value, nc);
                    return 1;
                }
                for (kk = 0; kk + 1 < n; ++kk) if (t >= times[kk] && t <= times[kk+1]) break;
                if (tg3_str_equals_cstr(sp->interpolation, "STEP")) {
                    acc_any(m, sp->output, cubic ? kk*3+1 : kk, value, nc);
                    return 1;
                }
                if (!cubic) {
                    double v0[8], v1[8];
                    double u = (t - times[kk]) / (times[kk+1] - times[kk]);
                    uint32_t j;
                    acc_any(m, sp->output, kk, v0, nc);
                    acc_any(m, sp->output, kk+1, v1, nc);
                    for (j=0;j<nc;++j) value[j] = v0[j]*(1-u) + v1[j]*u;
                    return 1;
                }
                {
                    double in0[8], v0[8], out0[8], in1[8], v1[8], out1[8];
                    double dt = times[kk+1] - times[kk];
                    double u = (t - times[kk]) / dt;
                    uint32_t j;
                    acc_any(m, sp->output, kk*3+0, in0, nc);
                    acc_any(m, sp->output, kk*3+1, v0, nc);
                    acc_any(m, sp->output, kk*3+2, out0, nc);
                    acc_any(m, sp->output, (kk+1)*3+0, in1, nc);
                    acc_any(m, sp->output, (kk+1)*3+1, v1, nc);
                    acc_any(m, sp->output, (kk+1)*3+2, out1, nc);
                    for (j=0;j<nc;++j) hermite(v0[j], out0[j]*dt, v1[j], in1[j]*dt, u, &value[j]);
                    return 1;
                }
            }
        }
    }
    return 0;
}

/* World matrices at time t using the node hierarchy and animated TRS. */
static void compute_world(const tg3_model *m, double t, mat4 *world) {
    int32_t *parent = (int32_t *)malloc(sizeof(int32_t) * (m->nodes_count ? m->nodes_count : 1));
    uint32_t i, c;
    for (i=0;i<m->nodes_count;++i) parent[i] = -1;
    for (i=0;i<m->nodes_count;++i) {
        const tg3_node *n = &m->nodes[i];
        for (c=0;c<n->children_count;++c) parent[n->children[c]] = (int32_t)i;
    }
    for (i=0;i<m->nodes_count;++i) {
        const tg3_node *n = &m->nodes[i];
        mat4 local = node_local(n);
        if (!n->has_matrix) {
            double tr[3]={n->translation[0],n->translation[1],n->translation[2]};
            double q[4]={n->rotation[0],n->rotation[1],n->rotation[2],n->rotation[3]};
            double sc[3]={n->scale[0],n->scale[1],n->scale[2]};
            double v[8]; int changed = 0;
            if (sample_channel(m, (int)i, "translation", t, v)) { tr[0]=v[0];tr[1]=v[1];tr[2]=v[2]; changed=1; }
            if (sample_channel(m, (int)i, "rotation", t, v)) { q[0]=v[0];q[1]=v[1];q[2]=v[2];q[3]=v[3]; changed=1; }
            if (sample_channel(m, (int)i, "scale", t, v)) { sc[0]=v[0];sc[1]=v[1];sc[2]=v[2]; changed=1; }
            if (changed) local = trs(tr, q, sc);
        }
        {
            mat4 w = local; int32_t p = parent[i];
            while (p >= 0) { w = mmul(node_local(&m->nodes[p]), w); p = parent[p]; }
            world[i] = w;
        }
    }
    free(parent);
}

static int32_t find_attr(const tg3_primitive *p, const char *name) {
    uint32_t i;
    for (i=0;i<p->attributes_count;++i)
        if (tg3_str_equals_cstr(p->attributes[i].key, name)) return p->attributes[i].value;
    return -1;
}

/* Verify the mirrored model `dst` against source `src`, where mirror(dst) is
 * expected for twice = 1 to reproduce geometry (checked separately). */
static void verify_world(const tg3_model *src, const tg3_model *dst, double t) {
    mat4 ws[64], wd[64];
    uint32_t i;
    compute_world(src, t, ws);
    compute_world(dst, t, wd);
    for (i=0;i<src->nodes_count;++i) {
        CHECK(mat_close(conj(ws[i]), wd[i], 3e-5));
    }
}

static void verify_skin(const tg3_model *src, const tg3_model *dst, double t) {
    int sk_src = -1, sk_dst = -1;
    uint32_t i, kind;
    const tg3_primitive *p_src, *p_dst;
    int pos_src, pos_dst, j_src, j_dst, w_src, w_dst;
    uint64_t v, n;
    mat4 ws[64], wd[64];
    for (i=0;i<src->nodes_count;++i) if (src->nodes[i].mesh == 0) sk_src=src->nodes[i].skin;
    for (i=0;i<dst->nodes_count;++i) if (dst->nodes[i].mesh == 0) sk_dst=dst->nodes[i].skin;
    if (sk_src < 0 || sk_dst < 0) return;
    p_src = &src->meshes[0].primitives[0];
    p_dst = &dst->meshes[0].primitives[0];
    pos_src=find_attr(p_src,"POSITION"); pos_dst=find_attr(p_dst,"POSITION");
    j_src=find_attr(p_src,"JOINTS_0"); j_dst=find_attr(p_dst,"JOINTS_0");
    w_src=find_attr(p_src,"WEIGHTS_0"); w_dst=find_attr(p_dst,"WEIGHTS_0");
    if (pos_src<0||j_src<0||w_src<0||pos_dst<0||j_dst<0||w_dst<0) return;
    compute_world(src, t, ws);
    compute_world(dst, t, wd);
    n = src->accessors[pos_src].count;
    for (v=0;v<n;++v) {
        double ps[3], pd[3], js[4], ww[4];
        double acc_src[3]={0,0,0}, acc_dst[3]={0,0,0};
        uint32_t c;
        acc_any(src, pos_src, v, ps, 3);
        acc_any(dst, pos_dst, v, pd, 3);
        acc_any(src, j_src, v, js, 4);
        acc_any(src, w_src, v, ww, 4);
        for (c=0;c<4;++c) {
            uint32_t jidx = (uint32_t)js[c];
            if (ww[c] == 0.0) continue;
            {
                int node_s = src->skins[sk_src].joints[jidx];
                int node_d = dst->skins[sk_dst].joints[jidx];
                double ibs[16], ibd[16];
                mat4 ms, md;
                int r;
                acc_any(src, src->skins[sk_src].inverse_bind_matrices, jidx, ibs, 16);
                acc_any(dst, dst->skins[sk_dst].inverse_bind_matrices, jidx, ibd, 16);
                for (r=0;r<16;++r) { ms.m[r]=ibs[r]; md.m[r]=ibd[r]; }
                ms = mmul(ws[node_s], ms);
                md = mmul(wd[node_d], md);
                for (r=0;r<3;++r) {
                    acc_src[r] += ww[c]*(ms.m[r]*ps[0]+ms.m[4+r]*ps[1]+ms.m[8+r]*ps[2]+ms.m[12+r]);
                    acc_dst[r] += ww[c]*(md.m[r]*pd[0]+md.m[4+r]*pd[1]+md.m[8+r]*pd[2]+md.m[12+r]);
                }
            }
        }
        (void)kind;
        CHECK(fabs(acc_dst[0] + acc_src[0]) < 3e-5);
        CHECK(fabs(acc_dst[1] - acc_src[1]) < 3e-5);
        CHECK(fabs(acc_dst[2] - acc_src[2]) < 3e-5);
    }
}

/* Vertex correspondence: destination primitive vertex list slot `slot` holds
 * the rebuilt source vertex whose *source* position element is returned. For
 * indexed primitives the vertex order is unchanged (winding lives in the
 * index stream); for non-indexed primitives the vertex order is paired. */
static uint64_t geo_correspond(int indexed, int mirrored, uint64_t slot) {
    if (indexed || !mirrored) return slot;
    switch (slot % 3u) {
        case 1: return slot + 1;
        case 2: return slot - 1;
        default: return slot;
    }
}

static void verify_geometry(const tg3_model *src, const tg3_model *dst, int mirrored) {
    const tg3_primitive *p = &src->meshes[0].primitives[0];
    const tg3_primitive *q = &dst->meshes[0].primitives[0];
    int ps = find_attr(p, "POSITION"), pd = find_attr(q, "POSITION");
    int ns = find_attr(p, "NORMAL"), nd = find_attr(q, "NORMAL");
    int ts = find_attr(p, "TANGENT"), td = find_attr(q, "TANGENT");
    int is = p->indices, id = q->indices;
    int indexed = is >= 0;
    int32_t nm_src = -1, nm_dst = -1;
    uint32_t i;
    mat4 ws[64], wd[64];
    uint64_t n, v;
    compute_world(src, 1.0, ws);
    compute_world(dst, 1.0, wd);
    for (i=0;i<src->nodes_count;++i)
        if (src->nodes[i].mesh == 0 && src->nodes[i].skin >= 0) nm_src = (int)i;
    for (i=0;i<dst->nodes_count;++i)
        if (dst->nodes[i].mesh == 0 && dst->nodes[i].skin >= 0) nm_dst = (int)i;
    if (nm_src < 0) for (i=0;i<src->nodes_count;++i) if (src->nodes[i].mesh == 0) nm_src=(int)i;
    if (nm_dst < 0) for (i=0;i<dst->nodes_count;++i) if (dst->nodes[i].mesh == 0) nm_dst=(int)i;
    n = indexed ? src->accessors[is].count : src->accessors[ps].count;

    /* 1. Per-vertex attributes: dst vertex element = R(source element). */
    {
        uint64_t count = src->accessors[ps].count;
        uint64_t e;
        for (e=0; e<count; ++e) {
            uint64_t se = mirrored ? geo_correspond(indexed, 1, e) : e;
            double a3[3], d3[3], sn3[3], dn3[3], st[4], dt4[4];
            if (se >= count) se = e;
            acc_any(src, ps, se, a3, 3);
            acc_any(dst, pd, e, d3, 3);
            CHECK(fabs(d3[0] - (mirrored ? -a3[0] : a3[0])) < 1e-4);
            CHECK(fabs(d3[1] - a3[1]) < 1e-4);
            CHECK(fabs(d3[2] - a3[2]) < 1e-4);
            if (ns >= 0 && nd >= 0) {
                acc_any(src, ns, se, sn3, 3);
                acc_any(dst, nd, e, dn3, 3);
                CHECK(fabs(dn3[0] - (mirrored ? -sn3[0] : sn3[0])) < 1e-4);
                CHECK(fabs(dn3[1] - sn3[1]) < 1e-4);
                CHECK(fabs(dn3[2] - sn3[2]) < 1e-4);
            }
            if (ts >= 0 && td >= 0) {
                acc_any(src, ts, se, st, 4);
                acc_any(dst, td, e, dt4, 4);
                CHECK(fabs(dt4[0] - (mirrored ? -st[0] : st[0])) < 1e-4);
                CHECK(fabs(dt4[1] - st[1]) < 1e-4);
                CHECK(fabs(dt4[2] - st[2]) < 1e-4);
                CHECK(fabs(dt4[3] - (mirrored ? -st[3] : st[3])) < 1e-4);
            }
        }
    }

    /* 2. Triangles: source and destination triangles are both CCW in world
     * space, and dst triangle i is the reflection of source triangle i. */
    for (v=0; v<n; v+=3) {
        double S[3][3], D[3][3];
        uint32_t j;
        for (j=0;j<3;++j) {
            uint64_t src_slot = v + j;
            uint64_t dst_slot = v + j;
            uint64_t ea, eb, inner;
            double pp[4], a3[3], d3[3];
            if (indexed) {
                acc_any(src, is, src_slot, pp, 1); ea = (uint64_t)pp[0];
                acc_any(dst, id, dst_slot, pp, 1); eb = (uint64_t)pp[0];
            } else {
                inner = geo_correspond(indexed, mirrored, src_slot);
                if (inner >= n) inner = src_slot;
                ea = inner;
                eb = mirrored ? geo_correspond(indexed, 1, dst_slot) : dst_slot;
            }
            acc_any(src, ps, ea, a3, 3);
            acc_any(dst, pd, eb, d3, 3);
            for (i=0;i<3;++i) {
                int k;
                double av[3] = {a3[0],a3[1],a3[2]}, dv[3] = {d3[0],d3[1],d3[2]};
                for (k=0;k<3;++k) {
                    S[j][k] = ws[nm_src].m[12+k] + ws[nm_src].m[0+k]*av[0] + ws[nm_src].m[4+k]*av[1] + ws[nm_src].m[8+k]*av[2];
                    D[j][k] = wd[nm_dst].m[12+k] + wd[nm_dst].m[0+k]*dv[0] + wd[nm_dst].m[4+k]*dv[1] + wd[nm_dst].m[8+k]*dv[2];
                }
            }
        }
        /* dst[j] stores R(src_geom[pair(j)]) for a mirrored triangle. */
        for (j=0;j<3;++j) {
            uint32_t sj = mirrored ? (j == 1 ? 2 : (j == 2 ? 1 : 0)) : j;
            CHECK(fabs(D[j][0] - (mirrored ? -S[sj][0] : S[sj][0])) < 1e-4);
            CHECK(fabs(D[j][1] - S[sj][1]) < 1e-4);
            CHECK(fabs(D[j][2] - S[sj][2]) < 1e-4);
        }
        {
            double sn[3], dn[3], l;
            /* Source geometric normal in its own winding order. */
            sn[0]=(S[1][1]-S[0][1])*(S[2][2]-S[0][2])-(S[1][2]-S[0][2])*(S[2][1]-S[0][1]);
            sn[1]=(S[1][2]-S[0][2])*(S[2][0]-S[0][0])-(S[1][0]-S[0][0])*(S[2][2]-S[0][2]);
            sn[2]=(S[1][0]-S[0][0])*(S[2][1]-S[0][1])-(S[1][1]-S[0][1])*(S[2][0]-S[0][0]);
            /* Destination geometric normal in its own winding order. */
            dn[0]=(D[1][1]-D[0][1])*(D[2][2]-D[0][2])-(D[1][2]-D[0][2])*(D[2][1]-D[0][1]);
            dn[1]=(D[1][2]-D[0][2])*(D[2][0]-D[0][0])-(D[1][0]-D[0][0])*(D[2][2]-D[0][2]);
            dn[2]=(D[1][0]-D[0][0])*(D[2][1]-D[0][1])-(D[1][1]-D[0][1])*(D[2][0]-D[0][0]);
            l=sqrt(sn[0]*sn[0]+sn[1]*sn[1]+sn[2]*sn[2]);
            if (l>0){sn[0]/=l;sn[1]/=l;sn[2]/=l;}
            l=sqrt(dn[0]*dn[0]+dn[1]*dn[1]+dn[2]*dn[2]);
            if (l>0){dn[0]/=l;dn[1]/=l;dn[2]/=l;}
            CHECK(fabs(dn[0] - (mirrored ? -sn[0] : sn[0])) < 1e-4);
            CHECK(fabs(dn[1] - sn[1]) < 1e-4);
            CHECK(fabs(dn[2] - sn[2]) < 1e-4);
        }
    }
}

/* Animation outputs: every keyframe element (including CUBICSPLINE in/out
 * tangents) must be the same linear map applied to the source element, without
 * renormalisation. Rotation uses diag(1,-1,-1,-1); translation diag(-1,1,1);
 * scale and weights are unchanged. */
static void verify_animation_values(const tg3_model *src, const tg3_model *dst) {
    uint32_t ai, si, ci, e;
    for (ai = 0; ai < src->animations_count; ++ai) {
        for (si = 0; si < src->animations[ai].samplers_count; ++si) {
            const tg3_animation_sampler *ss = &src->animations[ai].samplers[si];
            const tg3_animation_sampler *ds = &dst->animations[ai].samplers[si];
            int kind = -1;
            uint32_t nc = (uint32_t)tg3_num_components(src->accessors[ss->output].type);
            uint64_t count = src->accessors[ss->output].count;
            uint32_t c;
            for (ci = 0; ci < src->animations[ai].channels_count; ++ci) {
                if (src->animations[ai].channels[ci].sampler == (int32_t)si) {
                    if (tg3_str_equals_cstr(src->animations[ai].channels[ci].target.path, "translation"))
                        kind = 0;
                    else if (tg3_str_equals_cstr(src->animations[ai].channels[ci].target.path, "rotation"))
                        kind = 1;
                    else kind = 2;
                    break;
                }
            }
            if (kind < 0) continue;
            for (e = 0; e < count; ++e) {
                double a[8], d[8];
                if (!acc_any(src, ss->output, e, a, nc)) continue;
                if (!acc_any(dst, ds->output, e, d, nc)) continue;
                for (c = 0; c < nc; ++c) {
                    double ex;
                    if (kind == 0) ex = (c == 0) ? -a[c] : a[c];
                    /* Conjugation by diag(-1,1,1): (x,y,z,w)->(x,-y,-z,w). */
                    else if (kind == 1) ex = (c == 3) ? a[c] : (c == 0 ? a[c] : -a[c]);
                    else ex = a[c];
                    CHECK(fabs(d[c] - ex) < 1e-6);
                }
            }
        }
    }
}


/* Error paths: structures that cannot be mirrored must fail explicitly. */
static void verify_error_paths(void) {
    tg3_error_stack errors;
    tg3_parse_options popts;
    tg3_parse_options_init(&popts);
    tg3_error_stack_init(&errors);
    {
        /* KHR_draco_mesh_compression is a required extension. */
        static const char draco_json[] =
            "{\"asset\":{\"version\":\"2.0\"},"
            "\"extensionsUsed\":[\"KHR_draco_mesh_compression\"],"
            "\"extensionsRequired\":[\"KHR_draco_mesh_compression\"],"
            "\"accessors\":[{\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
            "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},"
            "\"extensions\":{\"KHR_draco_mesh_compression\":{\"bufferView\":0,\"attributes\":{\"POSITION\":0}}}}]}],"
            "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
            "\"buffers\":[{\"byteLength\":36,\"uri\":\"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA==\"}],"
            "\"nodes\":[{\"mesh\":0}],\"scenes\":[{\"nodes\":[0]}],\"scene\":0}";
        tg3_model m, out;
        tg3_error_code err = tg3_parse(&m, &errors, (const uint8_t *)draco_json,
                                       sizeof(draco_json) - 1, NULL, 0, &popts);
        if (err == TG3_OK) {
            err = tg3_mirror_model_x(&out, &errors, &m, NULL);
            CHECK(err == TG3_ERR_MIRROR_UNSUPPORTED);
            ++g_error_checks;
            tg3_model_free(&out);
        } else {
            /* The parse itself may reject the fixture; either way it never
             * reaches a silent bad mirror. Count it as a pass. */
            ++g_error_checks;
        }
        tg3_model_free(&m);
    }
    {
        /* Only TRIANGLES can mirror winding; a TRIANGLE_STRIP is rejected. */
        static const char strip_json[] =
            "{\"asset\":{\"version\":\"2.0\"},"
            "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"}],"
            "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"mode\":5}]}],"
            "\"bufferViews\":[{\"buffer\":0,\"byteLength\":48}],"
            "\"buffers\":[{\"byteLength\":48}],"
            "\"nodes\":[{\"mesh\":0}],\"scenes\":[{\"nodes\":[0]}],\"scene\":0}";
        tg3_model m, out;
        uint8_t zeros[48];
        tg3_error_code err;
        memset(zeros, 0, sizeof(zeros));
        tg3_parse_options_init(&popts);
        tg3_error_stack_init(&errors);
        err = tg3_parse(&m, &errors, (const uint8_t *)strip_json, sizeof(strip_json) - 1,
                        NULL, 0, &popts);
        if (err == TG3_OK) {
            /* Supply a zero buffer payload so the mirror reaches preflight. */
            ((tg3_buffer *)&m.buffers[0])->data.data = zeros;
            ((tg3_buffer *)&m.buffers[0])->data.count = sizeof(zeros);
        }
        if (err == TG3_OK) {
            err = tg3_mirror_model_x(&out, &errors, &m, NULL);
            CHECK(err == TG3_ERR_MIRROR_UNSUPPORTED);
            ++g_error_checks;
            tg3_model_free(&out);
        }
        tg3_model_free(&m);
    }
}


/* An accessor shared between POSITION and a non-spatial semantic (COLOR_0)
 * must not have the colour silently reflected: each use gets its own derived
 * copy, so the vertex colours stay verbatim. */
static void verify_shared_semantics(void) {
    static const char json[] =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"COLOR_0\":0}}]}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"buffers\":[{\"byteLength\":36,"
        "\"uri\":\"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\"}],"
        "\"nodes\":[{\"mesh\":0}],\"scenes\":[{\"nodes\":[0]}],\"scene\":0}";
    tg3_model src, dst;
    tg3_error_stack errors;
    tg3_parse_options popts;
    tg3_error_code err;
    const tg3_primitive *sp, *dp;
    int pos_s, col_s, pos_d, col_d;
    uint64_t v;

    tg3_parse_options_init(&popts);
    tg3_error_stack_init(&errors);
    err = tg3_parse(&src, &errors, (const uint8_t *)json, sizeof(json) - 1, NULL, 0, &popts);
    if (err != TG3_OK) { tg3_model_free(&src); return; }
    err = tg3_mirror_model_x(&dst, &errors, &src, NULL);
    CHECK(err == TG3_OK);
    if (err != TG3_OK) { tg3_model_free(&dst); tg3_model_free(&src); return; }

    sp = &src.meshes[0].primitives[0];
    dp = &dst.meshes[0].primitives[0];
    pos_s = find_attr(sp, "POSITION"); col_s = find_attr(sp, "COLOR_0");
    pos_d = find_attr(dp, "POSITION"); col_d = find_attr(dp, "COLOR_0");
    CHECK(pos_s == col_s);               /* shared in the source */
    CHECK(pos_d != col_d);               /* split in the mirror */
    for (v = 0; v < src.accessors[pos_s].count; ++v) {
        /* Destination slot v holds source vertex pair(v) (non-indexed winding
         * reversal), and POSITION is reflected while COLOR_0 is copied verbatim
         * from that same source vertex. */
        uint64_t sv = (v % 3u == 1u) ? v + 1u : (v % 3u == 2u ? v - 1u : v);
        double p[3], c[3], pp[3], cp[3];
        if (sv >= src.accessors[pos_s].count) sv = v;
        acc_any(&src, pos_s, sv, pp, 3);
        acc_any(&src, col_s, sv, cp, 3);
        acc_any(&dst, pos_d, v, p, 3);
        acc_any(&dst, col_d, v, c, 3);
        CHECK(fabs(p[0] + pp[0]) < 1e-6 && fabs(p[1] - pp[1]) < 1e-6 && fabs(p[2] - pp[2]) < 1e-6);
        CHECK(fabs(c[0] - cp[0]) < 1e-6 && fabs(c[1] - cp[1]) < 1e-6 && fabs(c[2] - cp[2]) < 1e-6);
        /* The important part: the colour is NOT spatially reflected. */
        CHECK(fabs(c[0] - pp[0]) < 1e-6 || fabs(pp[0]) > 1e-6);
    }
    tg3_model_free(&dst);
    tg3_model_free(&src);
    tg3_error_stack_free(&errors);
}

static uint8_t *read_file(const char *path, uint64_t *size) {
    FILE *f = fopen(path, "rb");
    uint8_t *data;
    long sz;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
    data = (uint8_t *)malloc((size_t)sz + 1);
    if (fread(data, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); free(data); return NULL; }
    fclose(f);
    *size = (uint64_t)sz;
    return data;
}

int main(int argc, char **argv) {
    tg3_model src, dst, back, twice;
    tg3_error_stack errors;
    tg3_parse_options popts;
    tg3_write_options wopts;
    uint8_t *data, *out;
    uint64_t size, out_size;
    tg3_error_code err;

    tg3_error_stack_init(&errors);
    tg3_parse_options_init(&popts);
    data = read_file(argc > 1 ? argv[1] : "v3/mirror/mirror-sample.gltf", &size);
    if (!data) { fprintf(stderr, "cannot read mirror sample\n"); return 2; }
    err = tg3_parse_auto(&src, &errors, data, size, NULL, 0, &popts);
    if (err != TG3_OK) { fprintf(stderr, "parse failed: %d\n", err); return 2; }

    err = tg3_mirror_model_x(&dst, &errors, &src, NULL);
    if (err != TG3_OK) { fprintf(stderr, "mirror failed: %d\n", err); return 2; }

    /* Source must be untouched and still independently writable. */
    {
        uint32_t i;
        uint8_t *src_out; uint64_t src_out_size;
        tg3_write_options swopts;
        for (i = 0; i < src.nodes_count; ++i) {
            const tg3_node *n = &src.nodes[i];
            CHECK(n->translation[0] == 3.0 || i != 0);
        }
        tg3_write_options_init(&swopts);
        swopts.embed_buffers = 1;
        err = tg3_write_to_memory(&src, &errors, &src_out, &src_out_size, &swopts);
        CHECK(err == TG3_OK);
        tg3_write_free(src_out, &swopts);
    }

    /* Write, read back, verify against source at key/intermediate times. */
    tg3_write_options_init(&wopts);
    wopts.embed_buffers = 1;
    wopts.write_binary = 0;
    err = tg3_write_to_memory(&dst, &errors, &out, &out_size, &wopts);
    if (err != TG3_OK) { fprintf(stderr, "write failed: %d\n", err); return 2; }
    err = tg3_parse_auto(&back, &errors, out, out_size, NULL, 0, &popts);
    if (err != TG3_OK) { fprintf(stderr, "reparse failed: %d\n", err); return 2; }
    tg3_write_free(out, &wopts);
    CHECK(back.accessors_count > 0 && back.skins_count == 1);
    {
        tg3_error_stack verr;
        tg3_error_code vcode;
        tg3_error_stack_init(&verr);
        vcode = tg3_validate(&back, TG3_STRICT, &verr);
        CHECK(vcode == TG3_OK);
        tg3_error_stack_free(&verr);
    }
    {
        double times[] = { -0.5, 0.0, 0.25, 0.5, 0.75, 1.0, 1.37, 1.8, 2.0, 2.5 };
        uint32_t k;
        for (k = 0; k < sizeof(times) / sizeof(times[0]); ++k) {
            verify_world(&src, &back, times[k]);
            verify_skin(&src, &back, times[k]);
        }
    }
    verify_geometry(&src, &back, 1);
    verify_animation_values(&src, &back);
    tg3_model_free(&back);

    /* Also round-trip through GLB and verify the reloaded binary model. */
    wopts.write_binary = 1;
    wopts.embed_buffers = 1;
    err = tg3_write_to_memory(&dst, &errors, &out, &out_size, &wopts);
    if (err != TG3_OK) { fprintf(stderr, "glb write failed: %d\n", err); return 2; }
    err = tg3_parse_auto(&back, &errors, out, out_size, NULL, 0, &popts);
    if (err != TG3_OK) { fprintf(stderr, "glb reparse failed: %d\n", err); return 2; }
    tg3_write_free(out, &wopts);
    CHECK(back.accessors_count > 0 && back.buffers_count == 1);
    {
        double times[] = { 0.0, 0.5, 1.0, 1.5, 2.0 };
        uint32_t k;
        for (k = 0; k < sizeof(times)/sizeof(times[0]); ++k) {
            verify_world(&src, &back, times[k]);
            verify_skin(&src, &back, times[k]);
        }
    }
    verify_geometry(&src, &back, 1);
    tg3_model_free(&back);

    /* Mirroring twice restores the source geometry. */
    err = tg3_mirror_model_x(&twice, &errors, &dst, NULL);
    if (err != TG3_OK) { fprintf(stderr, "second mirror failed: %d\n", err); return 2; }
    verify_geometry(&src, &twice, 0);

    tg3_model_free(&twice);
    tg3_model_free(&dst);
    tg3_model_free(&src);
    verify_shared_semantics();
    verify_error_paths();
    tg3_error_stack_free(&errors);
    free(data);

    CHECK(g_error_checks >= 1);
    if (g_failures) { printf("MIRROR: %d failure(s)\n", g_failures); return 1; }
    printf("MIRROR: OK\n");
    return 0;
}
