/*
 * marrow mixed-object crowd - ONE batch call over heterogeneous characters.
 *
 * Builds (in memory, via the checked authoring emitter) two different skeletons - a 4-joint
 * "prop" and a 7-joint "character" - each with its own clip, and encodes one clip per codec
 * (0 = raw TRS, 1 = scale-free). A small crowd of 10 items then interleaves those objects at
 * different times and output byte offsets, and a SINGLE mrw_batch_mixed_to_palette call skins
 * every character's vertices through each item's own skeleton, clip and palette.
 *
 *   mixed_crowd <output-directory>
 *
 * Writes <dir>/mixed_crowd.obj (skinned vertices + faces for every character) and prints
 * MIXED_CROWD_DEMO_OK after re-reading and checking the file. This is a demo, not the library:
 * it allocates (the runtime never does). No window, no extra assets.
 */
#include "marrow.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_MSC_VER)
#  include <malloc.h>
static void *aligned_block(size_t align, size_t size) { return _aligned_malloc(size, align); }
static void  aligned_block_free(void *p) { _aligned_free(p); }
#else
static void *aligned_block(size_t align, size_t size) {
    size_t rem = size % align;
    if (rem) size += align - rem;
    return aligned_alloc(align, size);
}
static void  aligned_block_free(void *p) { free(p); }
#endif

/* The checked authoring emitter lives in tools/ (offline, not the runtime). The target build links
 * its object next to the library. */
#include "tools/authoring/mrw_authoring.h"

#define MAX_ITEMS 10u
#define MAX_JOINTS 8u
#define MAX_SAMPLES 6u
#define PAL_STRIDE 512u /* bytes reserved per item (>= MAX_JOINTS*12*4) */

typedef struct {
    uint8_t *bytes; size_t size;
    mrw_blob blob;
    mrw_skeleton_view skel;
    mrw_clip_view clip;
} demo_object;

/* A tiny deterministic LCG so the demo is reproducible without <stdlib.h> rand(). */
static uint32_t lcg_state;
static uint32_t lcg_u32(void) { lcg_state = lcg_state * 1664525u + 1013904223u; return lcg_state; }
static float lcg_f(float lo, float hi) {
    return lo + (hi - lo) * ((float)(lcg_u32() >> 8) / (float)(1u << 24));
}

/* Unit quaternion from a random (non-coaxial) axis-angle. */
static void rand_quat(float q[4]) {
    float ax = lcg_f(-1, 1) + 0.3f, ay = lcg_f(-1, 1) - 0.2f, az = lcg_f(-1, 1) + 0.6f;
    float n = sqrtf(ax*ax + ay*ay + az*az);
    if (n < 1e-6f) { ax = 0.2f; ay = 0.4f; az = 1.0f; n = sqrtf(ax*ax+ay*ay+az*az); }
    float ang = lcg_f(-2.8f, 2.8f), s = sinf(ang * 0.5f);
    q[0] = ax/n*s; q[1] = ay/n*s; q[2] = az/n*s; q[3] = cosf(ang * 0.5f);
}

/* Build a skeleton (jc joints, a forked parent table) + one clip, into its own blob. */
static int build_object(uint32_t jc, uint32_t sc, uint32_t codec, int loop, demo_object *o) {
    static uint16_t parent[MAX_JOINTS];
    static float rest[MAX_JOINTS*10], ib[MAX_JOINTS*12];
    static char names_buf[MAX_JOINTS][8];
    static const char *names[MAX_JOINTS];
    static float samples[MAX_JOINTS*MAX_SAMPLES*10];
    if (jc < 1 || jc > MAX_JOINTS || sc < 1 || sc > MAX_SAMPLES) return 1;

    parent[0] = 0xFFFFu;
    for (uint32_t j = 1; j < jc; ++j) parent[j] = (uint16_t)(lcg_u32() % j);
    for (uint32_t j = 0; j < jc; ++j) {
        float q[4]; rand_quat(q);
        float *rl = rest + j*10;
        for (int k = 0; k < 4; ++k) rl[k] = q[k];
        rl[4] = (j == 0) ? 0.0f : lcg_f(0.3f, 1.1f);
        rl[5] = lcg_f(-0.3f, 0.3f); rl[6] = lcg_f(-0.3f, 0.3f);
        rl[7] = lcg_f(0.8f, 1.3f); rl[8] = lcg_f(0.8f, 1.3f); rl[9] = lcg_f(0.8f, 1.3f);
        snprintf(names_buf[j], sizeof names_buf[j], "j%u", j);
        names[j] = names_buf[j];
    }
    /* inverse-bind = inverse(bind model) - non-identity. */
    {
        float model[MAX_JOINTS*12];
        for (uint32_t j = 0; j < jc; ++j) {
            mrw_trs t; memcpy(t.rot, rest+j*10, 16);
            memcpy(t.trans, rest+j*10+4, 12); memcpy(t.scale, rest+j*10+7, 12);
            float l12[12]; mrw_trs_to_affine(&t, l12);
            if (j == 0) memcpy(model, l12, sizeof l12);
            else mrw_affine_mul(model + (size_t)parent[j]*12, l12, model + j*12);
        }
        for (uint32_t j = 0; j < jc; ++j) {
            const float *m = model + j*12;
            double a=m[0],b=m[1],c=m[2],d=m[4],e=m[5],f=m[6],g=m[8],h=m[9],i=m[10];
            double det = a*(e*i-f*h) - b*(d*i-f*g) + c*(d*h-e*g);
            if (fabs(det) < 1e-12) return 2;
            double inv[9] = {
                (e*i-f*h)/det, (c*h-b*i)/det, (b*f-c*e)/det,
                (f*g-d*i)/det, (a*i-c*g)/det, (c*d-a*f)/det,
                (d*h-e*g)/det, (b*g-a*h)/det, (a*e-b*d)/det
            };
            float *o12 = ib + j*12;
            o12[0]=(float)inv[0]; o12[1]=(float)inv[1]; o12[2]=(float)inv[2];
            o12[3]=(float)-(inv[0]*m[3]+inv[1]*m[7]+inv[2]*m[11]);
            o12[4]=(float)inv[3]; o12[5]=(float)inv[4]; o12[6]=(float)inv[5];
            o12[7]=(float)-(inv[3]*m[3]+inv[4]*m[7]+inv[5]*m[11]);
            o12[8]=(float)inv[6]; o12[9]=(float)inv[7]; o12[10]=(float)inv[8];
            o12[11]=(float)-(inv[6]*m[3]+inv[7]*m[7]+inv[8]*m[11]);
        }
    }
    for (uint32_t j = 0; j < jc; ++j)
        for (uint32_t s = 0; s < sc; ++s) {
            float *sm = samples + ((size_t)j*sc + s)*10;
            float q[4]; rand_quat(q);
            for (int k = 0; k < 4; ++k) sm[k] = q[k];
            sm[4] = lcg_f(-0.8f, 0.8f); sm[5] = lcg_f(-0.8f, 0.8f); sm[6] = lcg_f(-0.8f, 0.8f);
            if (codec) { sm[7] = sm[8] = sm[9] = 1.0f; }
            else { sm[7] = lcg_f(0.7f, 1.4f); sm[8] = lcg_f(0.7f, 1.4f); sm[9] = lcg_f(0.7f, 1.4f); }
        }

    mrw_skel sk = { jc, parent, rest, ib, names };
    mrw_clip cp = { 24.0f, sc, loop ? (uint32_t)MRW_CLIP_LOOPING : 0u, samples, NULL, codec };
    o->bytes = NULL; o->size = 0;
    if (mrw_authoring_build(&sk, &cp, 1, NULL, &o->bytes, &o->size) != MRW_OK) return 3;
    if (mrw_blob_open(o->bytes, o->size, &o->blob) != MRW_OK) return 4;
    if (mrw_blob_skeleton(&o->blob, &o->skel) != MRW_OK) return 5;
    if (mrw_clip_view_at(&o->blob, 1, &o->clip) != MRW_OK) return 6;
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s <output-directory>\n", argv[0]); return 2; }
    const char *out_dir = argv[1];
    lcg_state = 0x5EED1234u;

    /* Four distinct objects: two skeletons × two codecs (both loop pins differ too). */
    demo_object objects[4];
    if (build_object(4, 5, 0, 1, &objects[0]) ||   /* 4-joint prop,   codec 0, looping */
        build_object(4, 4, 1, 0, &objects[1]) ||   /* 4-joint prop,   codec 1, clamped */
        build_object(7, 6, 0, 0, &objects[2]) ||   /* 7-joint char,   codec 0, clamped */
        build_object(7, 5, 1, 1, &objects[3])) {    /* 7-joint char,   codec 1, looping */
        fprintf(stderr, "demo: could not author the .mrw blobs\n");
        return 3;
    }

    /* The crowd: interleave objects, vary time (negative and past a whole loop cycle) and give
     * each item its own output byte offset with small holes between ranges. */
    static const uint32_t which[MAX_ITEMS] = { 0, 2, 1, 3, 0, 3, 2, 1, 0, 2 };
    static const float    times[MAX_ITEMS] = { 0.0f, 0.21f, -0.13f, 0.47f, 1.02f,
                                               -0.7f, 0.33f, 0.05f, 0.66f, -2.1f };
    mrw_mixed_item items[MAX_ITEMS];
    size_t offsets[MAX_ITEMS];
    for (uint32_t i = 0; i < MAX_ITEMS; ++i) {
        items[i].skel = &objects[which[i]].skel;
        items[i].clip = &objects[which[i]].clip;
        items[i].time = times[i];
        offsets[i] = (size_t)i * (PAL_STRIDE + 16u) + 16u;   /* 16-byte aligned + holes */
        items[i].palette_offset = offsets[i];
    }

    mrw_mem_req scratch_req, output_req;
    mrw_result r = mrw_batch_mixed_to_palette_requirements(items, MAX_ITEMS, MRW_PALETTE_F32,
                                                          &scratch_req, &output_req);
    if (r != MRW_OK) { fprintf(stderr, "demo: requirements failed (%u)\n", (unsigned)r); return 4; }

    void *scratch = aligned_block(64, scratch_req.size ? scratch_req.size : 64);
    void *output  = aligned_block(16, output_req.size ? output_req.size : 16);
    if (!scratch || !output) { fprintf(stderr, "demo: out of memory\n"); return 5; }

    /* The single heterogeneous call - scalar here for a boring, portable demo. */
    mrw_dispatch disp;
    if (mrw_dispatch_scalar(&disp) != MRW_OK) { fprintf(stderr, "demo: no dispatch\n"); return 6; }
    mrw_mixed_stats stats;
    r = mrw_batch_mixed_to_palette(&disp, items, MAX_ITEMS, MRW_PALETTE_F32,
                                   output, output_req.size, scratch, scratch_req.size, &stats);
    if (r != MRW_OK) { fprintf(stderr, "demo: mixed batch failed (%u)\n", (unsigned)r); return 7; }

    /* Skin one triangle per joint of every item: bind-space vertex -> palette -> world. This reads
     * the palette the batch just wrote, at each item's own offset. */
    const char *path = NULL;
    char path_buf[1024];
    snprintf(path_buf, sizeof path_buf, "%s/mixed_crowd.obj", out_dir);
    path = path_buf;
    FILE *fp = fopen(path, "w");
    if (!fp) { fprintf(stderr, "demo: cannot open %s\n", path); return 8; }

    const float *pal = (const float *)output;
    unsigned vertex_base = 1;
    for (uint32_t i = 0; i < MAX_ITEMS; ++i) {
        uint32_t jc = items[i].skel->joint_count;
        const float *P = (const float *)((const uint8_t *)output + items[i].palette_offset);
        for (uint32_t j = 0; j < jc; ++j) {
            const float *m = P + (size_t)j*12;
            /* a small bind-space triangle around the joint's bind translation (m's 4th column) */
            float bx = m[3], by = m[7], bz = m[11];
            for (int k = 0; k < 3; ++k) {
                float lx = (k == 1 ? 0.12f : 0.0f), ly = (k == 2 ? 0.12f : 0.0f), lz = 0.0f;
                float wx = m[0]*lx + m[1]*ly + m[2]*lz + m[3];
                float wy = m[4]*lx + m[5]*ly + m[6]*lz + m[7];
                float wz = m[8]*lx + m[9]*ly + m[10]*lz + m[11];
                (void)bx; (void)by; (void)bz;
                fprintf(fp, "v %.6f %.6f %.6f\n", (double)wx, (double)wy, (double)wz);
            }
            fprintf(fp, "f %u %u %u\n", vertex_base, vertex_base+1, vertex_base+2);
            vertex_base += 3;
        }
    }
    fclose(fp);

    /* Re-open and check the OBJ really holds every character's skinned vertices. */
    unsigned want_v = 0;
    for (uint32_t i = 0; i < MAX_ITEMS; ++i) want_v += items[i].skel->joint_count * 3u;

    fp = fopen(path, "r");
    if (!fp) { fprintf(stderr, "demo: %s vanished\n", path); return 9; }
    unsigned vcount = 0, fcount = 0; double sum = 0.0; int nonempty = 1;
    char line[256];
    while (fgets(line, sizeof line, fp)) {
        if (line[0] == 'v' && line[1] == ' ') {
            double x, y, z;
            if (sscanf(line + 2, "%lf %lf %lf", &x, &y, &z) == 3) {
                ++vcount; sum += fabs(x) + fabs(y) + fabs(z);
            }
        } else if (line[0] == 'f' && line[1] == ' ') {
            ++fcount;
        }
    }
    fclose(fp);
    if (vcount < 2) nonempty = 0;
    if (vcount != want_v || fcount != want_v / 3u || !(sum > 0.0) || !nonempty) {
        fprintf(stderr, "demo: OBJ content check failed (v=%u want=%u f=%u sum=%g)\n",
                vcount, want_v, fcount, sum);
        return 10;
    }
    if (stats.tiles == 0 || stats.active_lane_joints == 0) {
        fprintf(stderr, "demo: batch did no work\n");
        return 11;
    }

    printf("MIXED_CROWD items=%u tiles=%u active_lane_joints=%u vertices=%u file=%s\n",
           (unsigned)MAX_ITEMS, (unsigned)stats.tiles, (unsigned)stats.active_lane_joints,
           vcount, path);
    printf("MIXED_CROWD_DEMO_OK\n");

    (void)pal;
    aligned_block_free(output);
    aligned_block_free(scratch);
    for (int i = 0; i < 4; ++i) mrw_authoring_free(objects[i].bytes);
    return 0;
}
