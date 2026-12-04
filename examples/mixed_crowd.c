/*
 * examples/mixed_crowd.c - heterogeneous crowd demo for mrw_batch_mixed_to_palette.
 *
 * Builds two skeleton kinds (a 3-joint branching rig and a 5-joint chain rig), each with two
 * clips exercising both codecs (0 = raw TRS with non-uniform scale, 1 = scale-free q+t), then
 * submits ONE mixed group whose lanes differ in skeleton, clip, codec, time and output byte
 * offset. The new entry evaluates the whole group across SIMD tiles; the example skins a small
 * per-object mesh with the resulting palettes and writes mixed_crowd.obj into the directory
 * given as argv[1]. It re-reads the OBJ, checks its contents, and prints MIXED_CROWD_DEMO_OK.
 *
 * Built by task_support/target.sh against the marrow archive + the in-repo authoring lib.
 * C11, no graphics window, no external assets, no runtime allocation inside marrow.
 */
#if !defined(_MSC_VER) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200112L /* mkdir(2) under strict -std=c11 */
#endif
#include "marrow.h"
#include "tools/authoring/mrw_authoring.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>

#if defined(__unix__) || defined(__APPLE__)
#  include <sys/stat.h>
#  include <sys/types.h>
#endif

#define MAXJ 9
#define MAXO 6

typedef struct {
    uint8_t *bytes; size_t size;
    mrw_blob blob;
    mrw_skeleton_view skel;
    mrw_clip_view clip[2];
    uint32_t jc;
    float bind_pos[MAXJ][3]; /* one mesh vertex per joint at its bind translation */
} crowd_rig;

static void axis_quat(float ax, float ay, float az, float ang, float q[4]) {
    float n = sqrtf(ax*ax + ay*ay + az*az);
    if (n <= 0.0f) { q[0]=q[1]=q[2]=0.f; q[3]=1.f; return; }
    float h = 0.5f*ang, s = sinf(h);
    q[0]=ax/n*s; q[1]=ay/n*s; q[2]=az/n*s; q[3]=cosf(h);
}

/* Build one rig with two clips (codec 0/1). Parent tables differ between the two kinds. */
static int build_rig(crowd_rig *r, uint32_t kind) {
    uint32_t jc = kind == 0 ? 3u : 5u;
    r->jc = jc;
    uint16_t parent[MAXJ];
    float rest[MAXJ*10], ib[MAXJ*12];
    static const uint16_t p_fork[5]  = {0xFFFF, 0, 0, 0, 0};
    static const uint16_t p_chain[5] = {0xFFFF, 0, 1, 2, 3};
    const uint16_t *pt = kind == 0 ? p_fork : p_chain;
    for (uint32_t j = 0; j < jc; ++j) {
        parent[j] = pt[j];
        float q[4];
        axis_quat(0.4f + 0.1f*j, 0.6f, 0.25f, 0.12f + 0.03f*(j%3u), q);
        float *rr = rest + j*10;
        rr[0]=q[0]; rr[1]=q[1]; rr[2]=q[2]; rr[3]=q[3];
        rr[4]=0.f; rr[5]=j==0?0.f:0.32f + 0.05f*(j%3u); rr[6]=j==0?0.f:0.08f*(j%2u);
        rr[7]=rr[8]=rr[9]=1.f;
    }
    /* inverse-bind = inverse of the float bind hierarchy (via the public affine math). */
    float bmodel[MAXJ][12];
    for (uint32_t j = 0; j < jc; ++j) {
        mrw_trs rt; memcpy(&rt.rot[0], rest + j*10, 40);
        float l12[12]; mrw_trs_to_affine(&rt, l12);
        if (j == 0) memcpy(bmodel[j], l12, sizeof l12);
        else mrw_affine_mul(bmodel[parent[j]], l12, bmodel[j]);
        /* small hand-written 3x4 inverse for these well-conditioned rig matrices */
        float R[9] = {bmodel[j][0],bmodel[j][1],bmodel[j][2], bmodel[j][4],bmodel[j][5],bmodel[j][6],
                      bmodel[j][8],bmodel[j][9],bmodel[j][10]};
        float c[9];
        c[0]=R[4]*R[8]-R[5]*R[7]; c[1]=-(R[3]*R[8]-R[5]*R[6]); c[2]=R[3]*R[7]-R[4]*R[6];
        c[3]=-(R[1]*R[8]-R[2]*R[7]); c[4]=R[0]*R[8]-R[2]*R[6]; c[5]=-(R[0]*R[7]-R[2]*R[5]);
        c[6]=R[1]*R[5]-R[2]*R[4]; c[7]=-(R[0]*R[5]-R[2]*R[3]); c[8]=R[0]*R[4]-R[1]*R[3];
        float det = R[0]*c[0]+R[1]*c[1]+R[2]*c[2];
        float invR[9];
        for (int rr = 0; rr < 3; ++rr) for (int cc = 0; cc < 3; ++cc) invR[rr*3+cc] = c[cc*3+rr]/det;
        float *ibj = ib + j*12;
        for (int rr = 0; rr < 3; ++rr) {
            ibj[4*rr+0]=invR[rr*3+0]; ibj[4*rr+1]=invR[rr*3+1]; ibj[4*rr+2]=invR[rr*3+2];
            ibj[4*rr+3] = -(invR[rr*3+0]*bmodel[j][3] + invR[rr*3+1]*bmodel[j][7] + invR[rr*3+2]*bmodel[j][11]);
        }
        r->bind_pos[j][0]=bmodel[j][3]; r->bind_pos[j][1]=bmodel[j][7]; r->bind_pos[j][2]=bmodel[j][11];
    }

    char names[MAXJ][16]; const char *np[MAXJ];
    for (uint32_t j = 0; j < jc; ++j) { snprintf(names[j], sizeof names[j], "crowd_%s_j%u", kind?"chain":"fork", j); np[j]=names[j]; }
    mrw_skel sk = {jc, parent, rest, ib, np};

    uint32_t ns[2] = {4, 3};
    float samp0[MAXJ*4*10], samp1[MAXJ*3*10];
    mrw_clip clips[2];
    for (uint32_t k = 0; k < 2; ++k) {
        uint32_t n = ns[k];
        float *dst = k == 0 ? samp0 : samp1;
        for (uint32_t j = 0; j < jc; ++j)
            for (uint32_t f = 0; f < n; ++f) {
                float *s = dst + (j*n+f)*10;
                memcpy(s, rest + j*10, 40);
                float q[4];
                axis_quat(0.35f+0.13f*j+0.07f*f, 0.72f-0.09f*j+0.11f*f,
                          0.21f+0.17f*j-0.06f*f, 0.22f+0.05f*(j%4u)+0.09f*f+0.03f*kind, q);
                s[0]=q[0]; s[1]=q[1]; s[2]=q[2]; s[3]=q[3];
                s[4]+=0.06f*sinf(1.7f*j+0.9f*f+kind);
                s[5]+=0.05f*cosf(1.1f*j+1.3f*f);
                s[6]+=0.04f*sinf(0.7f*j+1.9f*f+2.f*kind);
                if (k == 0) {
                    s[7]=1.f+0.12f*sinf(1.3f*j+0.9f*f+kind);
                    s[8]=1.f+0.10f*cosf(0.7f*j+1.1f*f+0.5f*kind);
                    s[9]=1.f+0.08f*sinf(0.5f*j+1.7f*f+2.f*kind);
                } else { s[7]=s[8]=s[9]=1.f; }
            }
        clips[k].fps = k == 0 ? 1.0f : 1.5f;
        clips[k].sample_count = n;
        clips[k].flags = MRW_CLIP_LOOPING;
        clips[k].samples = dst;
        clips[k].root_track = NULL;
        clips[k].codec = k;
    }
    if (mrw_authoring_build(&sk, clips, 2, NULL, &r->bytes, &r->size) != MRW_OK) {
        fprintf(stderr, "authoring build failed for rig %u\n", kind); return 1;
    }
    if (mrw_blob_open(r->bytes, r->size, &r->blob) != MRW_OK) { fprintf(stderr, "blob open failed\n"); return 1; }
    if (mrw_blob_skeleton(&r->blob, &r->skel) != MRW_OK) { fprintf(stderr, "skeleton view failed\n"); return 1; }
    if (mrw_clip_view_at(&r->blob, 1, &r->clip[0]) != MRW_OK) return 1;
    if (mrw_clip_view_at(&r->blob, 2, &r->clip[1]) != MRW_OK) return 1;
    return 0;
}

static void skin_joint_vertex(const float pal12[12], const float p[3], float out[3]) {
    for (int r = 0; r < 3; ++r)
        out[r] = pal12[4*r+0]*p[0] + pal12[4*r+1]*p[1] + pal12[4*r+2]*p[2] + pal12[4*r+3];
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    if (!dir || !dir[0]) { fprintf(stderr, "usage: mixed_crowd <output-dir>\n"); return 2; }

    crowd_rig rigs[2];
    memset(rigs, 0, sizeof rigs);
    if (build_rig(&rigs[0], 0) || build_rig(&rigs[1], 1)) return 1;
    printf("built rigs: fork jc=%u codecs=0/1; chain jc=%u codecs=0/1\n", rigs[0].jc, rigs[1].jc);

    /* Six objects: both rig kinds x both codecs, with varied times and deliberately shuffled
     * byte offsets (gaps kept as sentinel). Offsets are 64-byte aligned and disjoint. */
    struct { uint32_t rig; uint32_t clip; float t; size_t off; } plan[MAXO] = {
        {0, 0, 0.40f,  256},
        {1, 1, 0.80f, 2048},
        {0, 1, 0.90f,  768},
        {1, 0, 0.60f, 3072},
        {0, 0, 1.25f, 1280},
        {1, 1, 1.10f, 4096}
    };
    mrw_mixed_item items[MAXO];
    for (uint32_t i = 0; i < MAXO; ++i) {
        items[i].skel = &rigs[plan[i].rig].skel;
        items[i].clip = &rigs[plan[i].rig].clip[plan[i].clip];
        items[i].time = plan[i].t;
        items[i].palette_offset = plan[i].off;
    }

    mrw_dispatch disp;
    if (mrw_dispatch_detect(&disp) != MRW_OK) { fprintf(stderr, "dispatch detect failed\n"); return 1; }
    printf("dispatch backend=%u features=0x%x\n", (unsigned)disp.backend, (unsigned)disp.features);

    mrw_mem_req sr, orr;
    if (mrw_batch_mixed_to_palette_requirements(items, MAXO, MRW_PALETTE_F32, &sr, &orr) != MRW_OK) {
        fprintf(stderr, "mixed requirements failed\n"); return 1;
    }
    size_t out_cap = orr.size + 256;
    float *out = (float *)mrw_authoring_alloc(out_cap);
    void *scr = mrw_authoring_alloc(sr.size);
    if (!out || !scr) { fprintf(stderr, "alloc failed\n"); return 1; }
    memset(out, 0x5A, out_cap);

    mrw_mixed_stats stats;
    mrw_result rc = mrw_batch_mixed_to_palette(&disp, items, MAXO, MRW_PALETTE_F32,
                                                out, orr.size, scr, sr.size, &stats);
    if (rc != MRW_OK) { fprintf(stderr, "mixed palette failed rc=%u\n", rc); return 1; }
    printf("mixed stats tiles=%llu joint_waves=%llu active_lane_joints=%llu wide_joint_waves=%llu\n",
           (unsigned long long)stats.tiles, (unsigned long long)stats.joint_waves,
           (unsigned long long)stats.active_lane_joints, (unsigned long long)stats.wide_joint_waves);
    if (stats.tiles != 1u || stats.active_lane_joints !=
            (uint64_t)(rigs[0].jc*3u + rigs[1].jc*3u)) {
        fprintf(stderr, "unexpected stats\n"); return 1;
    }

    /* Self-check: every object's palette against the per-item old sampling entry. */
    float ref_model[MAXJ*12], ref_pal[MAXJ*12];
    double worst = 0.0;
    for (uint32_t i = 0; i < MAXO; ++i) {
        uint32_t jc = items[i].skel->joint_count;
        if (mrw_clip_to_palette(items[i].skel, items[i].clip, items[i].time,
                               ref_model, ref_pal, jc) != MRW_OK) { fprintf(stderr, "ref failed %u\n", i); return 1; }
        const float *got = (const float *)((const uint8_t *)out + items[i].palette_offset);
        for (uint32_t c = 0; c < jc*12u; ++c) {
            double e = fabs((double)got[c] - (double)ref_pal[c]);
            double tol = 1e-4 + 1e-4*fabs((double)ref_pal[c]);
            if (e > worst) worst = e;
            if (e > tol) { fprintf(stderr, "palette mismatch object %u c%u e=%g\n", i, c, e); return 1; }
        }
    }
    printf("palette self-check vs per-item entry: worst_err=%.3g\n", worst);

    /* Skin one vertex per joint of each object and emit the OBJ. */
    char path[1024];
    int wrote = snprintf(path, sizeof path, "%s/mixed_crowd.obj", dir);
    if (wrote <= 0 || (size_t)wrote >= sizeof path) { fprintf(stderr, "bad output dir\n"); return 1; }
    FILE *f = fopen(path, "wb");
    if (!f) {
#if defined(__unix__) || defined(__APPLE__)
        if (mkdir(dir, 0755) == 0 || errno == EEXIST) f = fopen(path, "wb");
#endif
        if (!f) { fprintf(stderr, "cannot open %s\n", path); return 1; }
    }
    fprintf(f, "# marrow mixed_crowd demo - skinned vertices from mrw_batch_mixed_to_palette\n");
    uint32_t total_verts = 0;
    for (uint32_t i = 0; i < MAXO; ++i) {
        crowd_rig *r = &rigs[plan[i].rig];
        const float *pal = (const float *)((const uint8_t *)out + items[i].palette_offset);
        fprintf(f, "o MixedCrowdObject_%u_rig%u_codec%u\n", i, plan[i].rig, plan[i].clip);
        uint32_t base = total_verts + 1;
        for (uint32_t j = 0; j < r->jc; ++j) {
            float sk[3];
            skin_joint_vertex(pal + (size_t)j*12, r->bind_pos[j], sk);
            if (!isfinite(sk[0]) || !isfinite(sk[1]) || !isfinite(sk[2])) {
                fprintf(stderr, "non-finite skinned vertex obj%u joint%u\n", i, j); fclose(f); return 1;
            }
            fprintf(f, "v %.6f %.6f %.6f\n", sk[0], sk[1], sk[2]);
            ++total_verts;
        }
        /* simple fan of triangles over the joint vertices (indices are 1-based OBJ). */
        for (uint32_t j = 1; j + 1 < r->jc; ++j)
            fprintf(f, "f %u %u %u\n", base, base + j, base + j + 1u);
    }
    if (fclose(f) != 0) { fprintf(stderr, "write failed\n"); return 1; }
    printf("wrote %s with %u skinned vertices\n", path, total_verts);
    if (total_verts < 2) { fprintf(stderr, "too few vertices\n"); return 1; }

    /* Re-read the OBJ and check the content the harness awk also gates on. */
    FILE *chk = fopen(path, "rb");
    if (!chk) { fprintf(stderr, "cannot re-open OBJ\n"); return 1; }
    char line[256]; uint32_t vlines = 0;
    while (fgets(line, sizeof line, chk)) {
        if (line[0] == 'v' && line[1] == ' ') {
            float x, y, z;
            if (sscanf(line + 2, "%f %f %f", &x, &y, &z) != 3) { fclose(chk); fprintf(stderr, "bad v line\n"); return 1; }
            if (!isfinite(x) || !isfinite(y) || !isfinite(z)) { fclose(chk); fprintf(stderr, "non-finite OBJ vertex\n"); return 1; }
            ++vlines;
        }
    }
    fclose(chk);
    if (vlines < 2) { fprintf(stderr, "OBJ content check failed: %u v lines\n", vlines); return 1; }
    printf("OBJ content check ok: %u valid 'v x y z' lines\n", vlines);

    mrw_authoring_free(out);
    mrw_authoring_free(scr);
    for (uint32_t i = 0; i < 2; ++i) mrw_authoring_free(rigs[i].bytes);
    puts("MIXED_CROWD_DEMO_OK");
    return 0;
}
