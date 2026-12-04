/*
 * tests/mixed_target.c - task_support driver cases for the heterogeneous mixed batch.
 *
 * Registers the three required groups (divergence / numerics / contracts) through
 * task_support/check.h and the task_cases/task_case_count table consumed by task_support/driver.c.
 * It has NO main().
 *
 * The scene is built entirely with the in-repo authoring library: six skeletons of 1/3/3/5/5/9
 * joints with different branching parent tables, two codecs per skeleton, different sample
 * counts/fps/loop flags, non-coaxial rotations, non-uniform scales (codec 0) and non-unit
 * inverse-binds (exact inverses of the authored bind hierarchy). A 17-item roster interleaves
 * them with negative times and whole-cycle boundaries; the 9-item prefix exercises the two-tile
 * split. Palettes are checked against the per-item old sampling entry (mrw_clip_to_palette) and
 * against an independent double-precision TRS/hierarchy/matrix oracle used to skin weighted
 * vertices. Special layouts cover sign reversal, an independent identical-content blob, shuffled
 * offsets with hole sentinels, exact work counts and the full contract/validation matrix.
 */
#include "task_support/check.h"
#include "marrow.h"
#include "marrow_internal.h" /* mrw_clip_frame for the double oracle's frame selection */
#include "tools/authoring/mrw_authoring.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------------ scene constants */

#define MX_RIGS 6u
#define MX_JC   9u
#define MX_NS   7u
#define MX_V    16u
#define N_ROSTER 17u

static const uint32_t RIG_JC[MX_RIGS] = {1, 3, 3, 5, 5, 9};

/* Distinct branching / chain parent tables; parent[j] < j, parent[0] = 0xFFFF. */
static const uint16_t RIG_PARENT[MX_RIGS][MX_JC] = {
    {0xFFFFu, 0,     0,     0,     0,     0,     0,     0,     0},
    {0xFFFFu, 0,     0,     0,     0,     0,     0,     0,     0}, /* fork: 1,2 -> root */
    {0xFFFFu, 0,     1,     0,     0,     0,     0,     0,     0}, /* chain 0-1-2 */
    {0xFFFFu, 0,     0,     1,     1,     0,     0,     0,     0}, /* fork under 1 */
    {0xFFFFu, 0,     1,     0,     3,     0,     0,     0,     0}, /* mixed forks */
    {0xFFFFu, 0,     1,     2,     1,     4,     5,     0,     7}  /* long chain+forks */
};

/* Per-clip sample counts / fps / loop flags, indexed [rig][clip] (clip 0 = codec 0,
 * clip 1 = codec 1 scale-free). */
static const uint32_t CLIP_NS[MX_RIGS][2]  = {{2,3},{3,2},{5,4},{4,6},{6,3},{7,5}};
static const float    CLIP_FPS[MX_RIGS][2] = {{1.f,1.5f},{2.f,1.f},{1.f,0.5f},
                                              {0.5f,2.f},{1.5f,1.f},{1.f,1.25f}};

enum { T_ABS = 0, T_DUR_MUL = 1, T_NEG_DUR_MUL = 2 };
typedef struct { uint8_t rig; uint8_t clip; uint8_t mode; float x; } tspec_t;

/* 17 objects interleaving 1/3/5/9-joint rigs, both codecs, negative and cycle-boundary times. */
static const tspec_t ROSTER[N_ROSTER] = {
    {0,0,T_ABS,         0.0f},    /*  0 jc1  codec0 t=0 */
    {1,1,T_ABS,        -0.5f},    /*  1 jc3  codec1 neg (non-loop rig1) */
    {2,0,T_DUR_MUL,     1.0f},    /*  2 jc3  codec0 exactly one cycle */
    {3,1,T_ABS,         2.5f},    /*  3 jc5  codec1 at its clamp duration */
    {4,0,T_NEG_DUR_MUL, 1.0f},    /*  4 jc5  codec0 t=-D */
    {5,1,T_ABS,         0.375f},  /*  5 jc9  codec1 */
    {0,1,T_DUR_MUL,     2.0f},    /*  6 jc1  codec1 two cycles */
    {1,0,T_ABS,        -1.0f},    /*  7 tile1 lane0 jc3 codec0 negative */
    {2,1,T_ABS,         3.0f},    /*  8 jc3  codec1 */
    {3,0,T_ABS,         0.5f},    /*  9 jc5  codec0 */
    {4,1,T_ABS,        -0.25f},   /* 10 jc5  codec1 negative */
    {5,0,T_DUR_MUL,     1.0f},    /* 11 jc9  codec0 cycle boundary */
    {0,0,T_ABS,         0.5f},    /* 12 jc1  codec0 */
    {1,1,T_NEG_DUR_MUL, 1.0f},    /* 13 jc3  codec1 -D (non-loop clamp) */
    {2,0,T_ABS,        -3.0f},    /* 14 jc3  codec0 negative */
    {3,1,T_ABS,         0.0f},    /* 15 jc5  codec1 t=0 */
    {5,0,T_ABS,         7.0f}     /* 16 last tile lone lane jc9 codec0 */
};

/* ------------------------------------------------------------------ scene data */

typedef struct {
    uint8_t *bytes; size_t size;
    mrw_blob blob;
    mrw_skeleton_view skel;
    mrw_clip_view clip[2];
    float dur[2];
    uint32_t jc;
    /* weighted mesh in bind/model space */
    uint32_t nv;
    double vp[MX_V][3];
    uint32_t vj[MX_V][2];
    float    vw[MX_V][2];
} rig_t;

typedef struct {
    rig_t rig[MX_RIGS];
    /* Independent allocation with byte-identical content to rig 0. */
    uint8_t *twin_bytes; size_t twin_size; mrw_blob twin_blob;
    mrw_skeleton_view twin_skel; mrw_clip_view twin_clip[2];
    /* Rig-0 skeleton with a clip whose quaternions are all sign-flipped. */
    uint8_t *sign_bytes; size_t sign_size; mrw_blob sign_blob;
    mrw_skeleton_view sign_skel; mrw_clip_view sign_clip;
    int ready;
} scene_t;

static scene_t G;

/* ------------------------------------------------------------------ small math */

static void quat_axis_angle(float ax, float ay, float az, float ang, float q[4]) {
    float n = sqrtf(ax*ax + ay*ay + az*az);
    if (n == 0.0f) { q[0]=q[1]=q[2]=0.0f; q[3]=1.0f; return; }
    float h = ang * 0.5f, s = sinf(h);
    q[0] = (ax/n) * s; q[1] = (ay/n) * s; q[2] = (az/n) * s; q[3] = cosf(h);
}

/* Deterministic non-coaxial animated local TRS for (rig r, joint j, frame f, clip k). */
static void gen_sample(uint32_t r, uint32_t j, uint32_t f, uint32_t k,
                       const float *rest10, float out10[10]) {
    memcpy(out10, rest10, 40);
    float ax = 0.35f + 0.13f*j + 0.07f*f + 0.05f*r;
    float ay = 0.72f - 0.09f*j + 0.11f*f;
    float az = 0.21f + 0.17f*j - 0.06f*f + 0.03f*r;
    float ang = 0.22f + 0.05f*(j % 4u) + 0.09f*f + 0.03f*r;
    float q[4];
    quat_axis_angle(ax, ay, az, ang, q);
    out10[0]=q[0]; out10[1]=q[1]; out10[2]=q[2]; out10[3]=q[3];
    out10[4] = rest10[4] + 0.06f*sinf(1.7f*j + 0.9f*f + r);
    out10[5] = rest10[5] + 0.05f*cosf(1.1f*j + 1.3f*f);
    out10[6] = rest10[6] + 0.04f*sinf(0.7f*j + 1.9f*f + 2.0f*r);
    if (k == 0u) { /* codec 0: real non-uniform, positive scales */
        out10[7]  = 1.0f + 0.12f*sinf(1.3f*j + 0.9f*f + r);
        out10[8]  = 1.0f + 0.10f*cosf(0.7f*j + 1.1f*f + 0.5f*r);
        out10[9]  = 1.0f + 0.08f*sinf(0.5f*j + 1.7f*f + 2.0f*r);
    } else { /* codec 1 source stream is snapped to scale exactly 1 */
        out10[7]=out10[8]=out10[9]=1.0f;
    }
}

/* Double-precision affine helpers (independent oracle). 12 floats = row-major 3x4. */
static void d_mul(const double a[12], const double b[12], double o[12]) {
    double c[12];
    for (int r = 0; r < 3; ++r) {
        double a0=a[4*r+0], a1=a[4*r+1], a2=a[4*r+2], at=a[4*r+3];
        c[4*r+0] = a0*b[0] + a1*b[4] + a2*b[8];
        c[4*r+1] = a0*b[1] + a1*b[5] + a2*b[9];
        c[4*r+2] = a0*b[2] + a1*b[6] + a2*b[10];
        c[4*r+3] = a0*b[3] + a1*b[7] + a2*b[11] + at;
    }
    memcpy(o, c, sizeof c);
}
static void d_trs_affine(const double q[4], const double t[3], const double s[3], double o[12]) {
    double x=q[0], y=q[1], z=q[2], w=q[3];
    double xx=x*x, yy=y*y, zz=z*z, xy=x*y, xz=x*z, yz=y*z, wx=w*x, wy=w*y, wz=w*z;
    double r00=1-2*(yy+zz), r01=2*(xy-wz),       r02=2*(xz+wy);
    double r10=2*(xy+wz),    r11=1-2*(xx+zz),    r12=2*(yz-wx);
    double r20=2*(xz-wy),    r21=2*(yz+wx),       r22=1-2*(xx+yy);
    o[0]=r00*s[0]; o[1]=r01*s[1]; o[2]=r02*s[2]; o[3]=t[0];
    o[4]=r10*s[0]; o[5]=r11*s[1]; o[6]=r12*s[2]; o[7]=t[1];
    o[8]=r20*s[0]; o[9]=r21*s[1]; o[10]=r22*s[2]; o[11]=t[2];
}
/* Invert an affine [R|t] (well-conditioned rig matrices); output row-major 3x4. */
static void d_affine_inverse(const double a[12], double o[12]) {
    double R[9] = {a[0],a[1],a[2], a[4],a[5],a[6], a[8],a[9],a[10]};
    double c[9];
    c[0]= R[4]*R[8]-R[5]*R[7]; c[1]=-(R[3]*R[8]-R[5]*R[6]); c[2]= R[3]*R[7]-R[4]*R[6];
    c[3]=-(R[1]*R[8]-R[2]*R[7]); c[4]= R[0]*R[8]-R[2]*R[6]; c[5]=-(R[0]*R[7]-R[2]*R[5]);
    c[6]= R[1]*R[5]-R[2]*R[4]; c[7]=-(R[0]*R[5]-R[2]*R[3]); c[8]= R[0]*R[4]-R[1]*R[3];
    double det = R[0]*c[0] + R[1]*c[1] + R[2]*c[2];
    double inv[9]; /* invR[row][col] = cof[col][row]/det (adjugate transpose) */
    for (int r = 0; r < 3; ++r)
        for (int cc = 0; cc < 3; ++cc)
            inv[r*3+cc] = c[cc*3+r] / det;
    double t[3] = {a[3], a[7], a[11]};
    for (int r = 0; r < 3; ++r) {
        o[4*r+0]=inv[r*3+0]; o[4*r+1]=inv[r*3+1]; o[4*r+2]=inv[r*3+2];
        o[4*r+3] = -(inv[r*3+0]*t[0] + inv[r*3+1]*t[1] + inv[r*3+2]*t[2]);
    }
}
static void d_quat_nlerp(const double a[4], const double b[4], double u, double o[4]) {
    double dot = a[0]*b[0]+a[1]*b[1]+a[2]*b[2]+a[3]*b[3];
    double s = dot < 0.0 ? -1.0 : 1.0;
    double q[4];
    for (int k = 0; k < 4; ++k) q[k] = a[k] + u*(s*b[k] - a[k]);
    double n2 = q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3];
    double inv = n2 > 0.0 ? 1.0/sqrt(n2) : 0.0;
    for (int k = 0; k < 4; ++k) o[k] = q[k]*inv;
}

/* Independent double-precision palette for one item: same frame selection (mrw_clip_frame)
 * but all interpolation / TRS / hierarchy / inverse-bind math in double, hand-written. */
static void double_palette(const mrw_skeleton_view *skel, const mrw_clip_view *clip,
                           float t, double P[MX_JC][12]) {
    uint32_t i0 = 0; float uf = 0.0f;
    int st = mrw_clip_frame(clip, t, &i0, &uf);
    double u = (double)uf;
    double model[MX_JC][12];
    for (uint32_t j = 0; j < skel->joint_count; ++j) {
        mrw_trs sa, sb, lj;
        if (st) {
            mrw_clip_sample(clip, j, 0, &lj);
        } else {
            mrw_clip_sample(clip, j, i0, &sa);
            mrw_clip_sample(clip, j, i0 + 1u, &sb);
            mrw_quat_nlerp(sa.rot, sb.rot, uf, lj.rot); /* f32 helper keeps frame parity */
            for (int k = 0; k < 3; ++k) {
                lj.trans[k] = sa.trans[k] + uf*(sb.trans[k]-sa.trans[k]);
                lj.scale[k] = sa.scale[k] + uf*(sb.scale[k]-sa.scale[k]);
            }
        }
        double q[4] = {lj.rot[0],lj.rot[1],lj.rot[2],lj.rot[3]};
        double tt[3] = {lj.trans[0],lj.trans[1],lj.trans[2]};
        double ss[3] = {lj.scale[0],lj.scale[1],lj.scale[2]};
        double local[12];
        d_trs_affine(q, tt, ss, local);
        if (j == 0) {
            memcpy(model[j], local, sizeof local);
        } else {
            uint16_t parent = 0;
            mrw_skeleton_parent(skel, j, &parent);
            d_mul(model[parent], local, model[j]);
        }
        float ibf[12];
        mrw_skeleton_inverse_bind(skel, j, ibf);
        double ib[12];
        for (int c = 0; c < 12; ++c) ib[c] = (double)ibf[c];
        d_mul(model[j], ib, P[j]);
    }
}

/* Skin the rig's mesh with a palette (float or double promoted by caller). */
static void skin_with_double(const rig_t *rig, const double P[MX_JC][12], double out[MX_V][3]) {
    for (uint32_t v = 0; v < rig->nv; ++v) {
        double acc[3] = {0,0,0};
        for (int w = 0; w < 2; ++w) {
            float wt = rig->vw[v][w];
            if (wt == 0.0f) continue;
            uint32_t j = rig->vj[v][w];
            const double *M = P[j];
            const double *p = rig->vp[v];
            for (int r = 0; r < 3; ++r)
                acc[r] += (double)wt * (M[4*r+0]*p[0] + M[4*r+1]*p[1] +
                                        M[4*r+2]*p[2] + M[4*r+3]);
        }
        out[v][0]=acc[0]; out[v][1]=acc[1]; out[v][2]=acc[2];
    }
}
static void skin_with_float(const rig_t *rig, const float *pal, double out[MX_V][3]) {
    double P[MX_JC][12];
    for (uint32_t j = 0; j < rig->jc; ++j)
        for (int c = 0; c < 12; ++c) P[j][c] = (double)pal[j*12+c];
    skin_with_double(rig, P, out);
}

/* ------------------------------------------------------------------ scene construction */

static void build_rig(uint32_t r, rig_t *rg) {
    uint32_t jc = RIG_JC[r];
    memset(rg, 0, sizeof *rg);
    rg->jc = jc; /* after the memset above */

    uint16_t parent[MX_JC];
    float rest[MX_JC*10];
    for (uint32_t j = 0; j < jc; ++j) {
        parent[j] = RIG_PARENT[r][j];
        float *rr = rest + j*10;
        /* Rest pose: small non-coaxial rotations + compact translations so bind matrices and
         * their inverses carry real rotations while coordinates stay meter-small (f16-friendly). */
        float q[4];
        quat_axis_angle(0.4f + 0.1f*j, 0.6f, 0.25f + 0.05f*r, 0.12f + 0.03f*(j%3u), q);
        rr[0]=q[0]; rr[1]=q[1]; rr[2]=q[2]; rr[3]=q[3];
        rr[4]=0.0f;
        rr[5]=(j==0?0.0f:0.30f + 0.05f*(j%3u)); /* local Y step (parent space) */
        rr[6]=(j==0?0.0f:0.10f*(j%2u));
        rr[7]=rr[8]=rr[9]=1.0f;
    }

    /* Bind model hierarchy in float (the same public primitives the runtime uses), then exact
     * double inverse-bind matrices stored as f32. */
    float bmodel[MX_JC][12];
    float ib[MX_JC*12];
    for (uint32_t j = 0; j < jc; ++j) {
        mrw_trs rt;
        memcpy(&rt.rot[0], rest + j*10, 40); /* mrw_trs is exactly q4+t3+s3 */
        float local12[12];
        mrw_trs_to_affine(&rt, local12);
        if (j == 0) memcpy(bmodel[j], local12, sizeof local12);
        else mrw_affine_mul(bmodel[parent[j]], local12, bmodel[j]);
        double bd[12], inv[12];
        for (int c = 0; c < 12; ++c) bd[c] = (double)bmodel[j][c];
        d_affine_inverse(bd, inv);
        for (int c = 0; c < 12; ++c) ib[j*12+c] = (float)inv[c];
    }

    /* Mesh: one rigid vertex at every joint's bind translation, plus one 50/50 blend vertex
     * between each joint and its first child (where a child exists). */
    rg->nv = 0;
    for (uint32_t j = 0; j < jc && rg->nv < MX_V; ++j) {
        uint32_t v = rg->nv++;
        rg->vp[v][0] = bmodel[j][3]; rg->vp[v][1] = bmodel[j][7]; rg->vp[v][2] = bmodel[j][11];
        rg->vj[v][0] = j; rg->vw[v][0] = 1.0f;
        rg->vj[v][1] = j; rg->vw[v][1] = 0.0f;
    }
    for (uint32_t j = 0; j < jc && rg->nv < MX_V; ++j) {
        uint32_t child = j + 1u;
        while (child < jc && RIG_PARENT[r][child] != j) ++child;
        if (child < jc) {
            uint32_t v = rg->nv++;
            rg->vp[v][0] = 0.5*(bmodel[j][3]   + bmodel[child][3]);
            rg->vp[v][1] = 0.5*(bmodel[j][7]   + bmodel[child][7]);
            rg->vp[v][2] = 0.5*(bmodel[j][11]  + bmodel[child][11]);
            rg->vj[v][0]=j; rg->vw[v][0]=0.5f;
            rg->vj[v][1]=child; rg->vw[v][1]=0.5f;
        }
    }

    char names[MX_JC][16];
    const char *np[MX_JC];
    for (uint32_t j = 0; j < jc; ++j) { snprintf(names[j], sizeof names[j], "rig%u_j%u", r, j); np[j] = names[j]; }
    mrw_skel sk = {jc, parent, rest, ib, np};

    float samp0[MX_JC*MX_NS*10], samp1[MX_JC*MX_NS*10];
    mrw_clip clips[2];
    for (uint32_t k = 0; k < 2; ++k) {
        uint32_t ns = CLIP_NS[r][k];
        float *dst = k == 0 ? samp0 : samp1;
        for (uint32_t j = 0; j < jc; ++j)
            for (uint32_t f = 0; f < ns; ++f)
                gen_sample(r, j, f, k, rest + j*10, dst + (j*ns + f)*10);
        uint32_t flags = MRW_CLIP_LOOPING;
        if (k == 1u && (r & 1u)) flags = 0; /* odd rigs' codec-1 clips are non-looping */
        clips[k].fps = CLIP_FPS[r][k];
        clips[k].sample_count = ns;
        clips[k].flags = flags;
        clips[k].samples = dst;
        clips[k].root_track = NULL;
        clips[k].codec = k; /* 0 raw TRS, 1 scale-free */
        rg->dur[k] = (ns > 1) ? (float)(ns - 1u) / CLIP_FPS[r][k] : 0.0f;
    }

    mrw_result rc = mrw_authoring_build(&sk, clips, 2, NULL, &rg->bytes, &rg->size);
    if (rc != MRW_OK) { printf("scene build rig%u rc=%u\n", r, rc); return; }
    if (mrw_blob_open(rg->bytes, rg->size, &rg->blob) != MRW_OK) { printf("scene open rig%u\n", r); return; }
    if (mrw_blob_skeleton(&rg->blob, &rg->skel) != MRW_OK) { printf("scene skel rig%u\n", r); return; }
    if (mrw_clip_view_at(&rg->blob, 1, &rg->clip[0]) != MRW_OK) { printf("scene clip0 rig%u\n", r); return; }
    if (mrw_clip_view_at(&rg->blob, 2, &rg->clip[1]) != MRW_OK) { printf("scene clip1 rig%u\n", r); return; }
}

static void build_scene(void) {
    if (G.ready) return;
    memset(&G, 0, sizeof G);
    for (uint32_t r = 0; r < MX_RIGS; ++r) build_rig(r, &G.rig[r]);

    /* Independent identical-content twin of rig 0: rebuild the same authoring inputs. */
    {
        rig_t tmp;
        build_rig(0, &tmp);
        G.twin_bytes = tmp.bytes; G.twin_size = tmp.size; G.twin_blob = tmp.blob;
        G.twin_skel = tmp.skel;
        G.twin_clip[0] = tmp.clip[0]; G.twin_clip[1] = tmp.clip[1];
    }

    /* Sign-flipped clip on rig 0's skeleton content. Regenerate rig0 codec0 samples and negate
     * every quaternion component (q -> -q, the same rotation). */
    {
        uint32_t r = 0, jc = RIG_JC[0];
        uint16_t parent[MX_JC]; float rest[MX_JC*10], ib[MX_JC*12];
        for (uint32_t j = 0; j < jc; ++j) parent[j] = RIG_PARENT[r][j];
        /* Reconstruct rig0 rest/ib exactly as build_rig does (deterministic formulas). */
        for (uint32_t j = 0; j < jc; ++j) {
            float *rr = rest + j*10; float q[4];
            quat_axis_angle(0.4f + 0.1f*j, 0.6f, 0.25f + 0.05f*r, 0.12f + 0.03f*(j%3u), q);
            rr[0]=q[0]; rr[1]=q[1]; rr[2]=q[2]; rr[3]=q[3];
            rr[4]=0; rr[5]=(j==0?0.f:0.30f+0.05f*(j%3u)); rr[6]=(j==0?0.f:0.10f*(j%2u));
            rr[7]=rr[8]=rr[9]=1.f;
        }
        float bmodel[MX_JC][12];
        for (uint32_t j = 0; j < jc; ++j) {
            mrw_trs rt; memcpy(&rt.rot[0], rest + j*10, 40);
            float l12[12]; mrw_trs_to_affine(&rt, l12);
            if (j == 0) memcpy(bmodel[j], l12, sizeof l12);
            else mrw_affine_mul(bmodel[parent[j]], l12, bmodel[j]);
            double bd[12], inv[12]; for (int c=0;c<12;++c) bd[c]=(double)bmodel[j][c];
            d_affine_inverse(bd, inv); for (int c=0;c<12;++c) ib[j*12+c]=(float)inv[c];
        }
        uint32_t ns = CLIP_NS[0][0];
        static float sign_samp[MX_JC*MX_NS*10];
        for (uint32_t j = 0; j < jc; ++j)
            for (uint32_t f = 0; f < ns; ++f) {
                gen_sample(0, j, f, 0, rest + j*10, sign_samp + (j*ns+f)*10);
                float *s = sign_samp + (j*ns+f)*10;
                s[0]=-s[0]; s[1]=-s[1]; s[2]=-s[2]; s[3]=-s[3];
            }
        char name[16] = "sign"; const char *np[1] = {name};
        mrw_skel sk = {jc, parent, rest, ib, np};
        mrw_clip cl = {CLIP_FPS[0][0], ns, MRW_CLIP_LOOPING, sign_samp, NULL, 0};
        if (mrw_authoring_build(&sk, &cl, 1, NULL, &G.sign_bytes, &G.sign_size) == MRW_OK) {
            mrw_blob_open(G.sign_bytes, G.sign_size, &G.sign_blob);
            mrw_blob_skeleton(&G.sign_blob, &G.sign_skel);
            mrw_clip_view_at(&G.sign_blob, 1, &G.sign_clip);
        }
    }
    G.ready = 1;
}

/* ------------------------------------------------------------------ roster -> items */

static float resolve_time(const tspec_t *sp) {
    float D = G.rig[sp->rig].dur[sp->clip];
    if (sp->mode == T_DUR_MUL) return D * sp->x;
    if (sp->mode == T_NEG_DUR_MUL) return -D * sp->x;
    return sp->x;
}
static void fill_item(const tspec_t *sp, mrw_mixed_item *it) {
    it->skel = &G.rig[sp->rig].skel;
    it->clip = &G.rig[sp->rig].clip[sp->clip];
    it->time = resolve_time(sp);
    it->palette_offset = 0;
}
/* Compact sequential layout; returns total byte span (= max interval end). */
static size_t layout_compact(mrw_mixed_item *items, const tspec_t *specs, uint32_t n,
                             mrw_palette_format fmt) {
    uint32_t elem = fmt == MRW_PALETTE_F16 ? 2u : 4u;
    size_t cur = 0;
    for (uint32_t i = 0; i < n; ++i) {
        items[i].palette_offset = cur;
        cur += (size_t)G.rig[specs[i].rig].jc * MRW_PALETTE_FLOATS * elem;
    }
    return cur;
}
/* Shuffled slot layout with big 64-aligned holes; item i takes slot (i*7 mod n) (a
 * permutation for n=9 and n=17 since gcd(7,n)=1). Slots are reserved at MAX joint span so
 * intervals never enter the gaps. Returns max interval end. */
static size_t layout_holes(mrw_mixed_item *items, const tspec_t *specs, uint32_t n,
                           mrw_palette_format fmt) {
    uint32_t elem = fmt == MRW_PALETTE_F16 ? 2u : 4u;
    size_t slot[N_ROSTER];
    size_t cur = 256;
    for (uint32_t sl = 0; sl < n; ++sl) {
        slot[sl] = cur;
        cur += (size_t)MX_JC * MRW_PALETTE_FLOATS * elem + 128u;
        cur = (cur + 63u) & ~(size_t)63u;
    }
    size_t max_end = 0;
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t p = (uint32_t)((i * 7u) % n);
        items[i].palette_offset = slot[p];
        size_t end = slot[p] + (size_t)G.rig[specs[i].rig].jc * MRW_PALETTE_FLOATS * elem;
        if (end > max_end) max_end = end;
    }
    return max_end;
}

static void expected_counts(const tspec_t *specs, uint32_t n,
                            uint64_t *tiles, uint64_t *jw, uint64_t *alj) {
    *tiles = n ? (uint64_t)((n + MRW_LANES - 1u) / MRW_LANES) : 0;
    *jw = 0; *alj = 0;
    for (uint32_t base = 0; base < n; base += MRW_LANES) {
        uint32_t live = n - base;
        if (live > MRW_LANES) live = MRW_LANES;
        uint32_t mx = 0;
        for (uint32_t l = 0; l < live; ++l) {
            uint32_t jc = G.rig[specs[base+l].rig].jc;
            *alj += jc;
            if (jc > mx) mx = jc;
        }
        *jw += mx;
    }
}

/* ------------------------------------------------------------------ comparison */

static double cmp_f32_against_old(const mrw_mixed_item *items, uint32_t n,
                                  const void *out_bytes, mrw_palette_format fmt,
                                  double abs_tol, double rel_tol, int *bad) {
    double max_err = 0.0; *bad = 0;
    float ref_model[MX_JC*MRW_PALETTE_FLOATS];
    float ref_pal[MX_JC*MRW_PALETTE_FLOATS];
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t jc = items[i].skel->joint_count;
        if (mrw_clip_to_palette(items[i].skel, items[i].clip, items[i].time,
                               ref_model, ref_pal, jc) != MRW_OK) { *bad = -1; return max_err; }
        if (fmt == MRW_PALETTE_F16) {
            const uint16_t *got16 = (const uint16_t *)((const uint8_t *)out_bytes
                                                        + items[i].palette_offset);
            for (uint32_t c = 0; c < jc*MRW_PALETTE_FLOATS; ++c) {
                float g = mrw_half_to_float(got16[c]);
                double e = fabs((double)g - (double)ref_pal[c]);
                double tol = abs_tol + rel_tol * fabs((double)ref_pal[c]);
                if (e > max_err) max_err = e;
                if (e > tol) ++*bad;
            }
        } else {
            const float *got = (const float *)((const uint8_t *)out_bytes
                                               + items[i].palette_offset);
            for (uint32_t c = 0; c < jc*MRW_PALETTE_FLOATS; ++c) {
                double e = fabs((double)got[c] - (double)ref_pal[c]);
                double tol = abs_tol + rel_tol * fabs((double)ref_pal[c]);
                if (e > max_err) max_err = e;
                if (e > tol) ++*bad;
            }
        }
    }
    return max_err;
}

/* Verify every byte not covered by an item interval still equals sentinel. */
static int holes_intact(const mrw_mixed_item *items, uint32_t n, mrw_palette_format fmt,
                        const uint8_t *buf, size_t buf_len, uint8_t sentinel) {
    uint32_t elem = fmt == MRW_PALETTE_F16 ? 2u : 4u;
    for (size_t b = 0; b < buf_len; ++b) {
        int covered = 0;
        for (uint32_t i = 0; i < n; ++i) {
            size_t s = items[i].palette_offset;
            size_t e = s + (size_t)items[i].skel->joint_count*MRW_PALETTE_FLOATS*elem;
            if (b >= s && b < e) { covered = 1; break; }
        }
        if (!covered && buf[b] != sentinel) return 0;
    }
    return 1;
}

/* Run one backend over an already-laid-out batch and check result + exact stats + parity. */
static int check_backend(const mrw_dispatch *d, const char *name,
                         const mrw_mixed_item *items, uint32_t n, mrw_palette_format fmt,
                         void *out, size_t out_cap, void *scr, size_t scr_cap,
                         mrw_mixed_stats *st, uint64_t exp_tiles, uint64_t exp_jw,
                         uint64_t exp_alj, double tol_abs, double tol_rel) {
    mrw_result rc = mrw_batch_mixed_to_palette(d, items, n, fmt, out, out_cap, scr, scr_cap, st);
    TASK_CHECK(rc == MRW_OK);
    TASK_CHECK(st->tiles == exp_tiles);
    TASK_CHECK(st->joint_waves == exp_jw);
    TASK_CHECK(st->active_lane_joints == exp_alj);
    uint64_t exp_wide = (d->backend == MRW_BACKEND_SCALAR) ? 0 : exp_jw;
    TASK_CHECK(st->wide_joint_waves == exp_wide);
    int bad = 0;
    double mx = cmp_f32_against_old(items, n, out, fmt, tol_abs, tol_rel, &bad);
    TASK_CHECK(bad == 0);
    TASK_CHECK(mx <= tol_abs + tol_rel * 4.0 + 1e-9); /* report-scale guard */
    printf("  MIXED_BACKEND_RUN %s rc=0 max_err=%.3g bad=%d stats=%llu/%llu/%llu/%llu\n",
           name, mx, bad, (unsigned long long)st->tiles, (unsigned long long)st->joint_waves,
           (unsigned long long)st->active_lane_joints, (unsigned long long)st->wide_joint_waves);
    return 0;
}

typedef struct { const char *name; mrw_dispatch d; int available; } backend_slot_t;

/* Enumerate scalar + SSE2 + AVX2 (+no-FMA AVX2 + AVX2-FMA) via the public constructors.
 * Backends the host cannot run are reported unavailable and skipped (the scalar path is the
 * mandatory one; SSE2 is the x86_64 baseline this task builds for). */
static uint32_t enumerate_backends(backend_slot_t b[5]) {
    mrw_dispatch d;
    memset(b, 0, sizeof(backend_slot_t)*5);
    b[0].name = "scalar";
    if (mrw_dispatch_scalar(&d) == MRW_OK) { b[0].d = d; b[0].available = 1; }
    b[1].name = "sse2";
    if (mrw_dispatch_sse2(&d) == MRW_OK) { b[1].d = d; b[1].available = 1; }
    b[2].name = "avx2";
    if (mrw_dispatch_avx2(&d) == MRW_OK) { b[2].d = d; b[2].available = 1; }
    b[3].name = "avx2_nofma";
    if (b[2].available) {
        b[3].d.backend = MRW_BACKEND_AVX2;
        b[3].d.features = MRW_FEAT_SSE2 | MRW_FEAT_AVX | MRW_FEAT_AVX2 | MRW_FEAT_OSXSAVE_YMM
                        | MRW_FEAT_F16C; /* canonical no-FMA combo -> marrow_mixed_kernel_avx2 */
        b[3].available = 1;
    }
    b[4].name = "avx2_fma";
    if (b[2].available && (b[2].d.features & MRW_FEAT_FMA)) { b[4].d = b[2].d; b[4].available = 1; }
    for (uint32_t i = 0; i < 5; ++i)
        printf("MIXED_BACKEND_REPORT %s available=%d\n", b[i].name, b[i].available);
    return 5;
}

static void *alloc_aligned(size_t n) { return mrw_authoring_alloc(n ? n : 1u); }

/* ------------------------------------------------------------------ group: divergence */

static int case_divergence_roster(void) {
    build_scene();
    TASK_CHECK(G.ready);
    backend_slot_t b[5];
    enumerate_backends(b);
    TASK_CHECK(b[0].available); /* scalar must run */
    TASK_CHECK(b[1].available); /* x86_64 baseline: SSE2 always usable */

    for (uint32_t ni = 0; ni < 2; ++ni) {
        uint32_t n = ni == 0 ? 9u : N_ROSTER;
        mrw_mixed_item items[N_ROSTER];
        for (uint32_t i = 0; i < n; ++i) fill_item(&ROSTER[i], &items[i]);
        size_t need = layout_compact(items, ROSTER, n, MRW_PALETTE_F32);

        mrw_mem_req sr, orr;
        TASK_CHECK(mrw_batch_mixed_to_palette_requirements(items, n, MRW_PALETTE_F32, &sr, &orr) == MRW_OK);
        TASK_CHECK(orr.size == need);
        TASK_CHECK(orr.align == 16u && sr.align == 64u);
        size_t expect_scratch = ((size_t)MX_JC*12u*MRW_LANES*4u + 63u) & ~(size_t)63u;
        TASK_CHECK(sr.size == expect_scratch);

        void *out = alloc_aligned(orr.size);
        void *scr = alloc_aligned(sr.size);
        TASK_CHECK(out && scr);
        memset(out, 0xCC, orr.size);

        uint64_t et, ej, ea;
        expected_counts(ROSTER, n, &et, &ej, &ea);
        printf("DIVERGENCE roster n=%u expected tiles=%llu joint_waves=%llu active=%llu\n",
               n, (unsigned long long)et, (unsigned long long)ej, (unsigned long long)ea);

        for (uint32_t bi = 0; bi < 5; ++bi) {
            if (!b[bi].available) continue;
            mrw_mixed_stats st; memset(&st, 0x77, sizeof st);
            TASK_CHECK(check_backend(&b[bi].d, b[bi].name, items, n, MRW_PALETTE_F32,
                                     out, orr.size, scr, sr.size, &st, et, ej, ea,
                                     1e-4, 1e-4) == 0);
        }
        mrw_authoring_free(out); mrw_authoring_free(scr);
    }
    return 0;
}

static int case_divergence_sign_twin(void) {
    build_scene();
    /* 8-item mixture with explicit (time) pairing: normal rig0 clips, the independent
     * identical-content twin blob, and the sign-flipped quaternion clip. Pair indices share
     * (rig content, clip kind, time) so sign/twin equality is a real same-pose comparison. */
    mrw_mixed_item items[8];
    /* source: 0 = rig0 blob, 1 = independent twin blob, 2 = sign-flipped blob; clip 0/1. */
    struct { uint8_t src; uint8_t clip; float t; } plan[8] = {
        {0, 0,  0.3f},  /* 0 rig0 codec0 normal A */
        {1, 0,  0.3f},  /* 1 twin codec0, same content/time as 0 */
        {2, 0,  0.3f},  /* 2 sign codec0, same time as 0 */
        {0, 1,  0.7f},  /* 3 rig0 codec1 normal B */
        {1, 1,  0.7f},  /* 4 twin codec1, same content/time as 3 */
        {0, 0, -0.2f},  /* 5 rig0 codec0 normal C */
        {2, 0, -0.2f},  /* 6 sign codec0, same time as 5 */
        {1, 0, -0.2f}   /* 7 twin codec0, same content/time as 5 */
    };
    for (uint32_t i = 0; i < 8; ++i) {
        items[i].time = plan[i].t;
        items[i].palette_offset = (size_t)i * 512u;
        if (plan[i].src == 1u) {
            items[i].skel = &G.twin_skel;
            items[i].clip = &G.twin_clip[plan[i].clip];
        } else if (plan[i].src == 2u) {
            items[i].skel = &G.sign_skel;
            items[i].clip = &G.sign_clip;
        } else {
            items[i].skel = &G.rig[0].skel;
            items[i].clip = &G.rig[0].clip[plan[i].clip];
        }
    }
    /* Content identity: the twin is a byte-identical independent rebuild of rig 0 (same names
     * too) so its id matches; the sign blob keeps rig0's parent/inverse-bind GEOMETRY but uses
     * its own name, so its id is intentionally different - its clip must pair with ITS skel. */
    TASK_CHECK(mrw_id_equal(&G.twin_skel.id, &G.rig[0].skel.id));
    TASK_CHECK(mrw_id_equal(&G.twin_clip[0].skeleton_id, &G.rig[0].skel.id));
    TASK_CHECK(mrw_id_equal(&G.sign_clip.skeleton_id, &G.sign_skel.id));
    TASK_CHECK(!mrw_id_equal(&G.sign_skel.id, &G.rig[0].skel.id)); /* names differ */
    {
        uint32_t jc0 = G.rig[0].skel.joint_count;
        TASK_CHECK(memcmp(G.sign_skel.base + G.sign_skel.parent_off,
                          G.rig[0].skel.base + G.rig[0].skel.parent_off,
                          jc0 * MRW_PARENT_STRIDE) == 0);
        TASK_CHECK(memcmp(G.sign_skel.base + G.sign_skel.inverse_bind_off,
                          G.rig[0].skel.base + G.rig[0].skel.inverse_bind_off,
                          jc0 * MRW_INVERSE_BIND_STRIDE) == 0);
    }

    mrw_mem_req sr, orr;
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(items, 8, MRW_PALETTE_F32, &sr, &orr) == MRW_OK);
    size_t cap = (size_t)items[7].palette_offset + MX_JC*12*4 + 64;
    void *out = alloc_aligned(cap), *scr = alloc_aligned(sr.size);
    TASK_CHECK(out && scr);
    memset(out, 0x11, cap);

    backend_slot_t b[5]; enumerate_backends(b);
    for (uint32_t bi = 0; bi < 5; ++bi) {
        if (!b[bi].available) continue;
        mrw_mixed_stats st;
        mrw_result rc = mrw_batch_mixed_to_palette(&b[bi].d, items, 8, MRW_PALETTE_F32,
                                                   out, cap, scr, sr.size, &st);
        TASK_CHECK(rc == MRW_OK);
        int bad = 0;
        double mx = cmp_f32_against_old(items, 8, out, MRW_PALETTE_F32, 1e-4, 1e-4, &bad);
        TASK_CHECK(bad == 0);
        printf("  MIXED_SPECIAL %s sign/twin max_err=%.3g bad=%d\n", b[bi].name, mx, bad);
        const uint32_t nc = G.rig[0].jc*12u;
        /* Same-pose pairs: twin vs original (independent blob, identical bytes) and
         * sign-flipped quaternions vs the normal clip (q and -q yield the same matrix). */
        static const uint32_t pair_a[3][2] = {{1,0},{4,3},{7,5}}; /* twin -> normal */
        static const uint32_t pair_s[2][2] = {{2,0},{6,5}};       /* sign -> normal */
        for (uint32_t p = 0; p < 3; ++p) {
            const float *ga = (const float *)((uint8_t*)out + items[pair_a[p][0]].palette_offset);
            const float *gn = (const float *)((uint8_t*)out + items[pair_a[p][1]].palette_offset);
            for (uint32_t c = 0; c < nc; ++c)
                TASK_CHECK(fabs((double)ga[c] - (double)gn[c]) <= 1e-4 + 1e-4*fabs((double)gn[c]));
        }
        for (uint32_t p = 0; p < 2; ++p) {
            const float *gs = (const float *)((uint8_t*)out + items[pair_s[p][0]].palette_offset);
            const float *gn = (const float *)((uint8_t*)out + items[pair_s[p][1]].palette_offset);
            for (uint32_t c = 0; c < nc; ++c)
                TASK_CHECK(fabs((double)gs[c] - (double)gn[c]) <= 1e-4 + 1e-4*fabs((double)gn[c]));
        }
    }
    mrw_authoring_free(out); mrw_authoring_free(scr);
    return 0;
}

static int case_divergence_tail_short_lanes(void) {
    build_scene();
    /* 17 items in a HOLE layout: the last tile has exactly one live 9-joint lane, while tile 0
     * and tile 1 contain 1-joint lanes that finish long before the 9-joint waves. Verify parity
     * and that hole bytes (including gaps around short entries) are untouched. */
    mrw_mixed_item items[N_ROSTER];
    for (uint32_t i = 0; i < N_ROSTER; ++i) fill_item(&ROSTER[i], &items[i]);
    size_t need = layout_holes(items, ROSTER, N_ROSTER, MRW_PALETTE_F32);
    mrw_mem_req sr, orr;
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(items, N_ROSTER, MRW_PALETTE_F32, &sr, &orr) == MRW_OK);
    TASK_CHECK(orr.size == need);
    size_t cap = need + 128;
    uint8_t *out = alloc_aligned(cap);
    void *scr = alloc_aligned(sr.size);
    TASK_CHECK(out && scr);
    memset(out, 0xA5, cap);

    backend_slot_t b[5]; enumerate_backends(b);
    uint64_t et, ej, ea; expected_counts(ROSTER, N_ROSTER, &et, &ej, &ea);
    for (uint32_t bi = 0; bi < 5; ++bi) {
        if (!b[bi].available) continue;
        mrw_mixed_stats st;
        TASK_CHECK(mrw_batch_mixed_to_palette(&b[bi].d, items, N_ROSTER, MRW_PALETTE_F32,
                                              out, orr.size, scr, sr.size, &st) == MRW_OK);
        TASK_CHECK(st.tiles == et && st.joint_waves == ej && st.active_lane_joints == ea);
        TASK_CHECK(st.wide_joint_waves == (b[bi].d.backend == MRW_BACKEND_SCALAR ? 0 : ej));
        int bad = 0;
        double mx = cmp_f32_against_old(items, N_ROSTER, out, MRW_PALETTE_F32, 1e-4, 1e-4, &bad);
        TASK_CHECK(bad == 0);
        TASK_CHECK(holes_intact(items, N_ROSTER, MRW_PALETTE_F32, out, orr.size, 0xA5));
        TASK_CHECK(holes_intact(items, N_ROSTER, MRW_PALETTE_F32, out + need, 128, 0xA5));
        printf("  MIXED_TAIL %s max_err=%.3g holes_intact=1\n", b[bi].name, mx);
    }
    mrw_authoring_free(out); mrw_authoring_free(scr);
    return 0;
}

/* ------------------------------------------------------------------ group: numerics */

static int case_numerics_double_vertices(void) {
    build_scene();
    mrw_mixed_item items[N_ROSTER];
    for (uint32_t i = 0; i < N_ROSTER; ++i) fill_item(&ROSTER[i], &items[i]);
    size_t need = layout_compact(items, ROSTER, N_ROSTER, MRW_PALETTE_F32);
    mrw_mem_req sr, orr;
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(items, N_ROSTER, MRW_PALETTE_F32, &sr, &orr) == MRW_OK);
    void *out = alloc_aligned(orr.size), *scr = alloc_aligned(sr.size);
    TASK_CHECK(out && scr);

    backend_slot_t b[5]; enumerate_backends(b);
    for (uint32_t bi = 0; bi < 5; ++bi) {
        if (!b[bi].available) continue;
        mrw_mixed_stats st;
        TASK_CHECK(mrw_batch_mixed_to_palette(&b[bi].d, items, N_ROSTER, MRW_PALETTE_F32,
                                              out, orr.size, scr, sr.size, &st) == MRW_OK);
        double worst_vertex_err = 0.0;
        for (uint32_t i = 0; i < N_ROSTER; ++i) {
            uint32_t r = ROSTER[i].rig;
            const rig_t *rg = &G.rig[r];
            double Poracle[MX_JC][12];
            double_palette(items[i].skel, items[i].clip, items[i].time, Poracle);
            double q_oracle[MX_V][3], q_mixed[MX_V][3], q_old[MX_V][3];
            skin_with_double(rg, Poracle, q_oracle);
            const float *got = (const float *)((const uint8_t*)out + items[i].palette_offset);
            skin_with_float(rg, got, q_mixed);
            float ref_model[MX_JC*12], ref_pal[MX_JC*12];
            TASK_CHECK(mrw_clip_to_palette(items[i].skel, items[i].clip, items[i].time,
                                           ref_model, ref_pal, rg->jc) == MRW_OK);
            skin_with_float(rg, ref_pal, q_old);
            for (uint32_t v = 0; v < rg->nv; ++v)
                for (int a = 0; a < 3; ++a) {
                    double em = fabs(q_mixed[v][a] - q_oracle[v][a]);
                    double eo = fabs(q_old[v][a]   - q_oracle[v][a]);
                    double tol_m = 1e-4 + 1e-4*fabs(q_oracle[v][a]);
                    TASK_CHECK(em <= tol_m);
                    TASK_CHECK(eo <= 1e-5 + 1e-5*fabs(q_oracle[v][a]));
                    if (em > worst_vertex_err) worst_vertex_err = em;
                }
        }
        printf("  MIXED_DOUBLE_VERTICES %s worst_vertex_err=%.3g\n", b[bi].name, worst_vertex_err);
    }
    mrw_authoring_free(out); mrw_authoring_free(scr);
    return 0;
}

static int case_numerics_f16(void) {
    build_scene();
    mrw_mixed_item items[N_ROSTER];
    for (uint32_t i = 0; i < N_ROSTER; ++i) fill_item(&ROSTER[i], &items[i]);
    size_t need = layout_compact(items, ROSTER, N_ROSTER, MRW_PALETTE_F16);
    mrw_mem_req sr, orr;
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(items, N_ROSTER, MRW_PALETTE_F16, &sr, &orr) == MRW_OK);
    TASK_CHECK(orr.align == 16u); /* query still recommends 16 */
    void *out = alloc_aligned(orr.size), *scr = alloc_aligned(sr.size);
    TASK_CHECK(out && scr);

    backend_slot_t b[5]; enumerate_backends(b);
    for (uint32_t bi = 0; bi < 5; ++bi) {
        if (!b[bi].available) continue;
        mrw_mixed_stats st;
        TASK_CHECK(mrw_batch_mixed_to_palette(&b[bi].d, items, N_ROSTER, MRW_PALETTE_F16,
                                              out, orr.size, scr, sr.size, &st) == MRW_OK);
        int bad = 0;
        double mx = cmp_f32_against_old(items, N_ROSTER, out, MRW_PALETTE_F16, 2e-3, 0.0, &bad);
        TASK_CHECK(bad == 0); /* decoded f16 within 2e-3 absolute of the f32 reference */
        /* Weighted vertices through the decoded f16 palette vs the double oracle. */
        double worst = 0.0;
        for (uint32_t i = 0; i < N_ROSTER; ++i) {
            const rig_t *rg = &G.rig[ROSTER[i].rig];
            const uint16_t *g16 = (const uint16_t *)((const uint8_t*)out + items[i].palette_offset);
            float dec[MX_JC*12];
            for (uint32_t c = 0; c < rg->jc*12u; ++c) dec[c] = mrw_half_to_float(g16[c]);
            double qf[MX_V][3], qo[MX_V][3], P[MX_JC][12];
            skin_with_float(rg, dec, qf);
            double_palette(items[i].skel, items[i].clip, items[i].time, P);
            skin_with_double(rg, P, qo);
            for (uint32_t v = 0; v < rg->nv; ++v)
                for (int a = 0; a < 3; ++a) {
                    double e = fabs(qf[v][a]-qo[v][a]);
                    if (e > worst) worst = e;
                    TASK_CHECK(e <= 2.5e-3);
                }
        }
        printf("  MIXED_F16 %s max_palette_decode_err=%.3g worst_vertex_err=%.3g bad=%d\n",
               b[bi].name, mx, worst, bad);
    }

    /* f16 accepts a merely 2-byte-aligned base and an even nonzero offset. */
    {
        mrw_dispatch ds; mrw_dispatch_scalar(&ds);
        mrw_mixed_item it; fill_item(&ROSTER[0], &it); it.palette_offset = 2u;
        mrw_mem_req sr2, or2;
        TASK_CHECK(mrw_batch_mixed_to_palette_requirements(&it, 1, MRW_PALETTE_F16, &sr2, &or2) == MRW_OK);
        size_t allocn = or2.size + 128;
        uint8_t *base = alloc_aligned(allocn);
        uint8_t *odd_base = base + 2; /* 2-byte aligned only */
        void *scr2 = alloc_aligned(sr2.size);
        mrw_mixed_stats st;
        TASK_CHECK(mrw_batch_mixed_to_palette(&ds, &it, 1, MRW_PALETTE_F16, odd_base,
                                              allocn - 2, scr2, sr2.size, &st) == MRW_OK);
        const uint16_t *dst = (const uint16_t *)(odd_base + it.palette_offset);
        float ref_model[12], ref_pal[12];
        TASK_CHECK(mrw_clip_to_palette(it.skel, it.clip, it.time, ref_model, ref_pal, 1) == MRW_OK);
        for (uint32_t c = 0; c < 12; ++c)
            TASK_CHECK(fabs((double)mrw_half_to_float(dst[c]) - (double)ref_pal[c]) <= 2e-3);
        mrw_authoring_free(base); mrw_authoring_free(scr2);
    }
    mrw_authoring_free(out); mrw_authoring_free(scr);
    return 0;
}

static int case_numerics_boundary_times(void) {
    build_scene();
    /* Explicit boundary sweep over every rig/clip: 0, exact +D, exact -D, 2D, and far
     * negative/positive (non-loop clips clamp). Compare scalar + SSE2 to the old entry. */
    mrw_mixed_item items[MX_RIGS*2u*5u];
    uint32_t n = 0;
    float special[5];
    for (uint32_t r = 0; r < MX_RIGS; ++r)
        for (uint32_t k = 0; k < 2; ++k) {
            float D = G.rig[r].dur[k];
            special[0] = 0.0f;
            special[1] = D;
            special[2] = -D;
            special[3] = 2.0f*D;
            special[4] = (k == 1u && (r & 1u)) ? 100.0f : -100.0f;
            for (uint32_t q = 0; q < 5; ++q) {
                tspec_t sp = {(uint8_t)r, (uint8_t)k, T_ABS, special[q]};
                fill_item(&sp, &items[n]);
                items[n].palette_offset = (size_t)n * 512u;
                ++n;
            }
        }
    TASK_CHECK(n == MX_RIGS*2u*5u);
    mrw_mem_req sr, orr;
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(items, n, MRW_PALETTE_F32, &sr, &orr) == MRW_OK);
    size_t cap = (size_t)(n-1)*512u + MX_JC*12*4 + 64;
    void *out = alloc_aligned(cap), *scr = alloc_aligned(sr.size);
    TASK_CHECK(out && scr);
    backend_slot_t b[5]; enumerate_backends(b);
    for (uint32_t bi = 0; bi < 2; ++bi) { /* scalar + sse2 guaranteed here */
        if (!b[bi].available) continue;
        mrw_mixed_stats st;
        TASK_CHECK(mrw_batch_mixed_to_palette(&b[bi].d, items, n, MRW_PALETTE_F32,
                                              out, cap, scr, sr.size, &st) == MRW_OK);
        int bad = 0;
        double mx = cmp_f32_against_old(items, n, out, MRW_PALETTE_F32, 1e-4, 1e-4, &bad);
        TASK_CHECK(bad == 0);
        printf("  MIXED_BOUNDARY %s n=%u max_err=%.3g bad=%d\n", b[bi].name, n, mx, bad);
    }
    mrw_authoring_free(out); mrw_authoring_free(scr);
    return 0;
}

/* ------------------------------------------------------------------ group: contracts */

static int case_contract_layout_offsets_holes(void) {
    build_scene();
    mrw_mixed_item items[N_ROSTER];
    for (uint32_t i = 0; i < N_ROSTER; ++i) fill_item(&ROSTER[i], &items[i]);
    size_t need = layout_holes(items, ROSTER, N_ROSTER, MRW_PALETTE_F32);
    mrw_mem_req sr, orr;
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(items, N_ROSTER, MRW_PALETTE_F32, &sr, &orr) == MRW_OK);
    TASK_CHECK(orr.size == need);
    uint8_t *out = alloc_aligned(need + 256);
    void *scr = alloc_aligned(sr.size);
    TASK_CHECK(out && scr);
    memset(out, 0x5A, need + 256);

    mrw_dispatch ds, dse;
    TASK_CHECK(mrw_dispatch_scalar(&ds) == MRW_OK);
    TASK_CHECK(mrw_dispatch_sse2(&dse) == MRW_OK);
    mrw_mixed_stats st;
    TASK_CHECK(mrw_batch_mixed_to_palette(&ds, items, N_ROSTER, MRW_PALETTE_F32,
                                          out, need, scr, sr.size, &st) == MRW_OK);
    int bad = 0;
    double mx = cmp_f32_against_old(items, N_ROSTER, out, MRW_PALETTE_F32, 1e-4, 1e-4, &bad);
    TASK_CHECK(bad == 0);
    TASK_CHECK(mx <= 1e-4);
    TASK_CHECK(holes_intact(items, N_ROSTER, MRW_PALETTE_F32, out, need, 0x5A));
    TASK_CHECK(holes_intact(items, N_ROSTER, MRW_PALETTE_F32, out + need, 256, 0x5A));
    /* Same layout through SSE2 must also preserve every hole. */
    TASK_CHECK(mrw_batch_mixed_to_palette(&dse, items, N_ROSTER, MRW_PALETTE_F32,
                                          out, need, scr, sr.size, &st) == MRW_OK);
    TASK_CHECK(holes_intact(items, N_ROSTER, MRW_PALETTE_F32, out, need, 0x5A));
    printf("  MIXED_LAYOUT shuffled_offsets+holes checked n=%u need=%zu\n", N_ROSTER, need);
    mrw_authoring_free(out); mrw_authoring_free(scr);
    return 0;
}

static int case_contract_validation_atomicity(void) {
    build_scene();
    mrw_dispatch ds; mrw_dispatch_scalar(&ds);
    mrw_mem_req sr, orr;
    mrw_mixed_item good[3];
    for (uint32_t i = 0; i < 3; ++i) { fill_item(&ROSTER[i], &good[i]); good[i].palette_offset = (size_t)i*256u; }
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(good, 3, MRW_PALETTE_F32, &sr, &orr) == MRW_OK);
    void *out = alloc_aligned(orr.size + 256), *scr = alloc_aligned(sr.size);
    TASK_CHECK(out && scr);

    /* Bad format. */
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(good, 3, 999u, &sr, &orr) == MRW_E_RANGE);
    TASK_CHECK(mrw_batch_mixed_to_palette(&ds, good, 3, 999u, out, orr.size, scr, sr.size, NULL) == MRW_E_RANGE);

    /* Null items array / null view pointers. */
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(NULL, 1, MRW_PALETTE_F32, &sr, &orr) == MRW_E_RANGE);
    TASK_CHECK(mrw_batch_mixed_to_palette(&ds, NULL, 1, MRW_PALETTE_F32, out, orr.size, scr, sr.size, NULL) == MRW_E_RANGE);
    {
        mrw_mixed_item bad = good[0]; bad.skel = NULL;
        TASK_CHECK(mrw_batch_mixed_to_palette_requirements(&bad, 1, MRW_PALETTE_F32, &sr, &orr) == MRW_E_RANGE);
        bad = good[0]; bad.clip = NULL;
        TASK_CHECK(mrw_batch_mixed_to_palette_requirements(&bad, 1, MRW_PALETTE_F32, &sr, &orr) == MRW_E_RANGE);
    }

    /* Non-finite time. */
    {
        mrw_mixed_item bad = good[0]; bad.time = NAN;
        TASK_CHECK(mrw_batch_mixed_to_palette_requirements(&bad, 1, MRW_PALETTE_F32, &sr, &orr) == MRW_E_RANGE);
        bad.time = INFINITY;
        TASK_CHECK(mrw_batch_mixed_to_palette_requirements(&bad, 1, MRW_PALETTE_F32, &sr, &orr) == MRW_E_RANGE);
    }

    /* Identity / pairing mismatch: rig1 (jc3 fork) skeleton with rig2 (jc3 chain) clip. */
    {
        mrw_mixed_item mismatch;
        mismatch.skel = &G.rig[1].skel; mismatch.clip = &G.rig[2].clip[0];
        mismatch.time = 0.25f; mismatch.palette_offset = 0;
        TASK_CHECK(mrw_batch_mixed_to_palette_requirements(&mismatch, 1, MRW_PALETTE_F32, &sr, &orr) == MRW_E_INCOMPATIBLE);
        mrw_mixed_stats st; memset(&st, 0x3C, sizeof st);
        TASK_CHECK(mrw_batch_mixed_to_palette(&ds, &mismatch, 1, MRW_PALETTE_F32,
                                              out, orr.size, scr, sr.size, &st) == MRW_E_INCOMPATIBLE);
        /* Failure must preserve the caller's stats struct. */
        TASK_CHECK(st.tiles == 0x3C3C3C3C3C3C3C3CULL);
        TASK_CHECK(st.joint_waves == 0x3C3C3C3C3C3C3C3CULL);
        TASK_CHECK(st.active_lane_joints == 0x3C3C3C3C3C3C3C3CULL);
        TASK_CHECK(st.wide_joint_waves == 0x3C3C3C3C3C3C3C3CULL);
    }

    /* Dispatch validation. */
    {
        mrw_dispatch bad;
        bad.backend = 99u; bad.features = 0;
        TASK_CHECK(mrw_batch_mixed_to_palette(&bad, good, 3, MRW_PALETTE_F32, out, orr.size, scr, sr.size, NULL) == MRW_E_UNSUPPORTED);
        bad.backend = MRW_BACKEND_SCALAR; bad.features = MRW_FEAT_SSE2;
        TASK_CHECK(mrw_batch_mixed_to_palette(&bad, good, 3, MRW_PALETTE_F32, out, orr.size, scr, sr.size, NULL) == MRW_E_UNSUPPORTED);
        bad.backend = MRW_BACKEND_SSE2; bad.features = 0;
        TASK_CHECK(mrw_batch_mixed_to_palette(&bad, good, 3, MRW_PALETTE_F32, out, orr.size, scr, sr.size, NULL) == MRW_E_UNSUPPORTED);
        TASK_CHECK(mrw_batch_mixed_to_palette(NULL, good, 3, MRW_PALETTE_F32, out, orr.size, scr, sr.size, NULL) == MRW_E_RANGE);
    }

    /* Requirements failure must not write its out params. */
    {
        mrw_mem_req magic_sr = {0x123456789ABCDEF0ULL, 0x0102030405060708ULL};
        mrw_mem_req magic_or = {0x1111222233334444ULL, 0x5555666677778888ULL};
        mrw_mixed_item bad = good[0]; bad.time = NAN;
        TASK_CHECK(mrw_batch_mixed_to_palette_requirements(&bad, 1, MRW_PALETTE_F32,
                                                            &magic_sr, &magic_or) == MRW_E_RANGE);
        TASK_CHECK(magic_sr.size == (size_t)0x123456789ABCDEF0ULL);
        TASK_CHECK(magic_sr.align == (size_t)0x0102030405060708ULL);
        TASK_CHECK(magic_or.size == (size_t)0x1111222233334444ULL);
        TASK_CHECK(magic_or.align == (size_t)0x5555666677778888ULL);
    }

    /* A LATE invalid item leaves all output bytes and the stats struct untouched. */
    {
        mrw_mixed_item batch[9];
        for (uint32_t i = 0; i < 9; ++i) { fill_item(&ROSTER[i], &batch[i]); batch[i].palette_offset = (size_t)i*1024u; }
        mrw_mem_req rs, ro;
        TASK_CHECK(mrw_batch_mixed_to_palette_requirements(batch, 9, MRW_PALETTE_F32, &rs, &ro) == MRW_OK);
        size_t bcap = (size_t)8*1024u + MX_JC*12*4 + 64;
        uint8_t *bout = alloc_aligned(bcap); void *bscr = alloc_aligned(rs.size);
        TASK_CHECK(bout && bscr);
        memset(bout, 0xEE, bcap);
        mrw_mixed_stats st;
        memset(&st, 0xAB, sizeof st);
        volatile uint64_t magic_tiles = 0xABABABABABABABABULL;
        TASK_CHECK(st.tiles == magic_tiles);
        batch[8].time = NAN; /* last item invalid */
        TASK_CHECK(mrw_batch_mixed_to_palette(&ds, batch, 9, MRW_PALETTE_F32,
                                              bout, bcap, bscr, rs.size, &st) == MRW_E_RANGE);
        for (size_t b = 0; b < bcap; ++b) TASK_CHECK(bout[b] == 0xEE);
        TASK_CHECK(st.tiles == 0xABABABABABABABABULL);
        TASK_CHECK(st.joint_waves == 0xABABABABABABABABULL);
        TASK_CHECK(st.active_lane_joints == 0xABABABABABABABABULL);
        TASK_CHECK(st.wide_joint_waves == 0xABABABABABABABABULL);
        /* Late overlap also aborts before writes. */
        memset(bout, 0xEE, bcap);
        fill_item(&ROSTER[8], &batch[8]);
        batch[8].palette_offset = batch[0].palette_offset; /* duplicate of item 0 */
        TASK_CHECK(mrw_batch_mixed_to_palette(&ds, batch, 9, MRW_PALETTE_F32,
                                              bout, bcap, bscr, rs.size, &st) == MRW_E_RANGE);
        for (size_t b = 0; b < bcap; ++b) TASK_CHECK(bout[b] == 0xEE);
        mrw_authoring_free(bout); mrw_authoring_free(bscr);
        mrw_authoring_free(out); mrw_authoring_free(scr);
    }
    return 0;
}

static int case_contract_sizing_alignment_overlap_zero(void) {
    build_scene();
    mrw_dispatch ds; mrw_dispatch_scalar(&ds);

    /* count=0 requirements: size 0, aligns 64/16 for both formats; NULL items OK. */
    mrw_mem_req sr, orr;
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(NULL, 0, MRW_PALETTE_F32, &sr, &orr) == MRW_OK);
    TASK_CHECK(sr.size == 0 && sr.align == 64u);
    TASK_CHECK(orr.size == 0 && orr.align == 16u);
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(NULL, 0, MRW_PALETTE_F16, &sr, &orr) == MRW_OK);
    TASK_CHECK(sr.align == 64u && orr.align == 16u && orr.size == 0);

    /* count=0 entry: success with NULL pointers and stats zeroed. */
    mrw_mixed_stats st; memset(&st, 0xCD, sizeof st);
    TASK_CHECK(mrw_batch_mixed_to_palette(&ds, NULL, 0, MRW_PALETTE_F32, NULL, 0, NULL, 0, &st) == MRW_OK);
    TASK_CHECK(st.tiles == 0 && st.joint_waves == 0 && st.active_lane_joints == 0 && st.wide_joint_waves == 0);
    TASK_CHECK(mrw_batch_mixed_to_palette(&ds, NULL, 0, MRW_PALETTE_F16, NULL, 0, NULL, 0, NULL) == MRW_OK);

    /* Scratch scales only with the batch MAX joint count and one tile: identical for
     * count 9 / 17 / 100 (all referencing the 9-joint rig), and format-independent. */
    mrw_mixed_item big[100];
    for (uint32_t i = 0; i < 100; ++i) {
        big[i].skel = &G.rig[5].skel; big[i].clip = &G.rig[5].clip[0];
        big[i].time = 0.25f; big[i].palette_offset = 0;
    }
    mrw_mem_req s9, o9, s17, o17, s100, o100, s16, o16;
    mrw_mixed_item it9[9], it17[N_ROSTER];
    for (uint32_t i = 0; i < 9; ++i) fill_item(&ROSTER[i], &it9[i]);
    for (uint32_t i = 0; i < N_ROSTER; ++i) fill_item(&ROSTER[i], &it17[i]);
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(it9, 9, MRW_PALETTE_F32, &s9, &o9) == MRW_OK);
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(it17, 17, MRW_PALETTE_F32, &s17, &o17) == MRW_OK);
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(big, 100, MRW_PALETTE_F32, &s100, &o100) == MRW_OK);
    TASK_CHECK(mrw_batch_mixed_to_palette_requirements(big, 100, MRW_PALETTE_F16, &s16, &o16) == MRW_OK);
    size_t expect_scratch = ((size_t)MX_JC*12u*MRW_LANES*4u + 63u) & ~(size_t)63u;
    TASK_CHECK(s9.size == expect_scratch && s17.size == expect_scratch && s100.size == expect_scratch);
    TASK_CHECK(s16.size == expect_scratch);
    TASK_CHECK(s9.size != o9.size); /* scratch and output are different quantities */
    printf("  MIXED_SCRATCH_GROWTH max_jc=%u scratch=%zu invariant across 9/17/100 objects\n",
           MX_JC, expect_scratch);

    /* Offset arithmetic overflow (aligned huge offset + span wraps). */
    {
        mrw_mixed_item ov;
        ov.skel = &G.rig[0].skel; ov.clip = &G.rig[0].clip[0];
        ov.time = 0.1f; ov.palette_offset = (size_t)0xFFFFFFFFFFFFFFF0ULL;
        mrw_mem_req rs2, ro2;
        TASK_CHECK(mrw_batch_mixed_to_palette_requirements(&ov, 1, MRW_PALETTE_F32, &rs2, &ro2) == MRW_E_OVERFLOW);
        void *out = alloc_aligned(256), *scr = alloc_aligned(64);
        TASK_CHECK(mrw_batch_mixed_to_palette(&ds, &ov, 1, MRW_PALETTE_F32, out, 256, scr, 64, NULL) == MRW_E_OVERFLOW);
        mrw_authoring_free(out); mrw_authoring_free(scr);
    }

    /* Capacity and alignment. */
    {
        mrw_mixed_item it; fill_item(&ROSTER[0], &it); it.palette_offset = 0;
        mrw_mem_req rs, ro;
        TASK_CHECK(mrw_batch_mixed_to_palette_requirements(&it, 1, MRW_PALETTE_F32, &rs, &ro) == MRW_OK);
        uint8_t *out = alloc_aligned(ro.size + 64);
        void *scr = alloc_aligned(rs.size + 64);
        TASK_CHECK(out && scr);
        TASK_CHECK(mrw_batch_mixed_to_palette(&ds, &it, 1, MRW_PALETTE_F32, out, ro.size - 1, scr, rs.size, NULL) == MRW_E_CAPACITY);
        TASK_CHECK(mrw_batch_mixed_to_palette(&ds, &it, 1, MRW_PALETTE_F32, out, ro.size, (uint8_t*)scr + 1, rs.size, NULL) == MRW_E_ALIGN);
        TASK_CHECK(mrw_batch_mixed_to_palette(&ds, &it, 1, MRW_PALETTE_F32, out + 4, ro.size, scr, rs.size, NULL) == MRW_E_ALIGN);
        mrw_mixed_item badoff = it; badoff.palette_offset = 4;
        TASK_CHECK(mrw_batch_mixed_to_palette(&ds, &badoff, 1, MRW_PALETTE_F32, out, ro.size, scr, rs.size, NULL) == MRW_E_ALIGN);
        /* Happy path with exactly the queried capacities. */
        mrw_mixed_stats st;
        TASK_CHECK(mrw_batch_mixed_to_palette(&ds, &it, 1, MRW_PALETTE_F32, out, ro.size, scr, rs.size, &st) == MRW_OK);
        TASK_CHECK(st.tiles == 1 && st.active_lane_joints == 1 && st.wide_joint_waves == 0);
        mrw_authoring_free(out); mrw_authoring_free(scr);
    }

    /* Overlap / duplicate / adjacency. */
    {
        mrw_mixed_item a, b;
        fill_item(&ROSTER[0], &a); fill_item(&ROSTER[0], &b);
        a.palette_offset = 0; b.palette_offset = 0; /* duplicate */
        mrw_mem_req rs, ro;
        TASK_CHECK(mrw_batch_mixed_to_palette_requirements(&a, 1, MRW_PALETTE_F32, &rs, &ro) == MRW_OK);
        void *out = alloc_aligned(4096), *scr = alloc_aligned(rs.size);
        mrw_mixed_item pair[2] = {a, b};
        TASK_CHECK(mrw_batch_mixed_to_palette(&ds, pair, 2, MRW_PALETTE_F32, out, 4096, scr, rs.size, NULL) == MRW_E_RANGE);
        b.palette_offset = 16; /* partial overlap: [16,64) vs [0,48) */
        pair[1] = b;
        TASK_CHECK(mrw_batch_mixed_to_palette(&ds, pair, 2, MRW_PALETTE_F32, out, 4096, scr, rs.size, NULL) == MRW_E_RANGE);
        b.palette_offset = 48; /* adjacent, disjoint */
        pair[1] = b;
        mrw_mixed_stats st;
        TASK_CHECK(mrw_batch_mixed_to_palette(&ds, pair, 2, MRW_PALETTE_F32, out, 4096, scr, rs.size, &st) == MRW_OK);
        TASK_CHECK(st.active_lane_joints == 2 && st.tiles == 1);
        /* Both adjacent entries independently match the old entry. */
        float refm[12], refp[12];
        TASK_CHECK(mrw_clip_to_palette(a.skel, a.clip, a.time, refm, refp, 1) == MRW_OK);
        TASK_CHECK(memcmp(out, refp, 12*sizeof(float)) == 0);
        const float *gb = (const float *)((uint8_t*)out + 48);
        TASK_CHECK(mrw_clip_to_palette(b.skel, b.clip, b.time, refm, refp, 1) == MRW_OK);
        int same = 0; for (int c = 0; c < 12; ++c) if (gb[c] != refp[c]) ++same;
        TASK_CHECK(same == 0);
        mrw_authoring_free(out); mrw_authoring_free(scr);
    }
    return 0;
}

static int case_contract_stats_counts(void) {
    build_scene();
    mrw_dispatch ds, dse;
    TASK_CHECK(mrw_dispatch_scalar(&ds) == MRW_OK);
    TASK_CHECK(mrw_dispatch_sse2(&dse) == MRW_OK);
    mrw_mem_req sr, orr;
    mrw_mixed_item items[N_ROSTER];
    for (uint32_t n = 1; n <= N_ROSTER; ++n) {
        for (uint32_t i = 0; i < n; ++i) fill_item(&ROSTER[i], &items[i]);
        size_t need = layout_compact(items, ROSTER, n, MRW_PALETTE_F32);
        TASK_CHECK(mrw_batch_mixed_to_palette_requirements(items, n, MRW_PALETTE_F32, &sr, &orr) == MRW_OK);
        TASK_CHECK(orr.size == need);
        void *out = alloc_aligned(orr.size), *scr = alloc_aligned(sr.size);
        TASK_CHECK(out && scr);
        uint64_t et, ej, ea; expected_counts(ROSTER, n, &et, &ej, &ea);
        mrw_mixed_stats st; memset(&st, 0, sizeof st);
        TASK_CHECK(mrw_batch_mixed_to_palette(&ds, items, n, MRW_PALETTE_F32, out, orr.size, scr, sr.size, &st) == MRW_OK);
        TASK_CHECK(st.tiles == et);
        TASK_CHECK(st.joint_waves == ej);
        TASK_CHECK(st.active_lane_joints == ea);
        TASK_CHECK(st.wide_joint_waves == 0); /* scalar reports no wide waves */
        /* NULL stats is accepted. */
        TASK_CHECK(mrw_batch_mixed_to_palette(&ds, items, n, MRW_PALETTE_F32, out, orr.size, scr, sr.size, NULL) == MRW_OK);
        mrw_authoring_free(out); mrw_authoring_free(scr);
    }
    /* SSE2: wide_joint_waves == joint_waves at n=1 and n=17. */
    for (uint32_t ni = 0; ni < 2; ++ni) {
        uint32_t n = ni == 0 ? 1u : N_ROSTER;
        for (uint32_t i = 0; i < n; ++i) fill_item(&ROSTER[i], &items[i]);
        size_t need = layout_compact(items, ROSTER, n, MRW_PALETTE_F32);
        TASK_CHECK(mrw_batch_mixed_to_palette_requirements(items, n, MRW_PALETTE_F32, &sr, &orr) == MRW_OK);
        void *out = alloc_aligned(orr.size), *scr = alloc_aligned(sr.size);
        mrw_mixed_stats st;
        TASK_CHECK(mrw_batch_mixed_to_palette(&dse, items, n, MRW_PALETTE_F32, out, orr.size, scr, sr.size, &st) == MRW_OK);
        uint64_t et, ej, ea; expected_counts(ROSTER, n, &et, &ej, &ea);
        TASK_CHECK(st.tiles == et && st.joint_waves == ej && st.active_lane_joints == ea);
        TASK_CHECK(st.wide_joint_waves == ej);
        printf("  MIXED_STATS n=%u tiles=%llu joint_waves=%llu active=%llu wide=%llu\n",
               n, (unsigned long long)st.tiles, (unsigned long long)st.joint_waves,
               (unsigned long long)st.active_lane_joints, (unsigned long long)st.wide_joint_waves);
        mrw_authoring_free(out); mrw_authoring_free(scr);
    }
    return 0;
}

/* ------------------------------------------------------------------ registration */

const struct task_case task_cases[] = {
    {"divergence", "roster_9_17_all_backends",      case_divergence_roster},
    {"divergence", "sign_flip_independent_twin",    case_divergence_sign_twin},
    {"divergence", "tail_tile_short_skeletons",     case_divergence_tail_short_lanes},
    {"numerics",   "double_precision_vertices",     case_numerics_double_vertices},
    {"numerics",   "f16_decode_and_vertices",     case_numerics_f16},
    {"numerics",   "boundary_times",                case_numerics_boundary_times},
    {"contracts",  "shuffled_offsets_hole_sentinels", case_contract_layout_offsets_holes},
    {"contracts",  "validation_all_or_nothing",      case_contract_validation_atomicity},
    {"contracts",  "sizing_align_capacity_overlap_zero", case_contract_sizing_alignment_overlap_zero},
    {"contracts",  "real_work_counts",              case_contract_stats_counts},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
