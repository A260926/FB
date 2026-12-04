/* marrow mixed-skeleton batch - shared wide tile kernel.
 *
 * One source for the per-ISA translation units marrow_mixed_{sse2,avx2,avx2_fma}.c. Each TU
 * defines exactly one of MRW_ISA_SSE2 / MRW_ISA_AVX2 (and, for AVX2, optionally MRW_ISA_FMA)
 * and MRW_MIXED_KERNEL (the exported symbol name) before including this header.
 *
 * Tile = the adjacent MRW_LANES (8) items [base, base+live). Unlike the homogeneous batch every
 * lane brings its OWN skeleton/clip/time/offset: joint counts, parent tables, codec, frame
 * counts, fps, loop flags and times all differ. The lane-crossing SEAMS are therefore assembled
 * per lane (keyframe reads from each lane's clip bytes; parent-model gathers from each lane's
 * own parent index into its own SoA column; inverse-bind packs from each lane's skeleton; the
 * final AoS store goes to each item's own byte offset). The math that the task requires to stay
 * cross-instance wide - hemisphere nlerp of quaternions, TRS->affine, and the hierarchy /
 * inverse-bind affine multiplies - runs through the shared vertical mrw_w helpers from
 * marrow_batch_kernel.h, so SSE2 is 4-wide (two subgroups per 8-lane tile) and AVX2 is 8-wide.
 *
 * The SoA scratch is the SAME layout as the homogeneous batch:
 *   MRW_MODEL_AT(model, j, c, l) = model[((j*12 + c)*MRW_LANES) + l]
 * with tile lane l in [0, MRW_LANES). Each lane only ever reads its own column l and its own
 * parent indices p < j, so a lane can never pick up another lane's parent bone. Lanes that are
 * padded (l >= live in the tail tile) or whose short skeleton has no joint j (j >= jc_l) are
 * fed an identity dummy at every seam and are NEVER read from their samples/parent/inverse-bind
 * and NEVER written to output.
 *
 * Inputs are fully validated by marrow_mixed.c before this kernel is called. No allocation. */
#ifndef MRW_MIXED_SIMD_H
#define MRW_MIXED_SIMD_H

#include "marrow_internal.h"

/* Counters accumulated at the actual tile / joint-wave / active-lane processing points and
 * copied into the public mrw_mixed_stats by the dispatcher on success. */
typedef struct mrw_mixed_work {
    uint64_t tiles;
    uint64_t joint_waves;
    uint64_t active_lane_joints;
    uint64_t wide_joint_waves; /* vector TUs count every joint wave; the scalar TU leaves 0 */
} mrw_mixed_work;

mrw_result mrw_mixed_kernel_sse2    (const mrw_mixed_item *items, uint32_t count,
                                     mrw_palette_format out_format, int use_f16c,
                                     void *output, float *model, mrw_mixed_work *work);
mrw_result mrw_mixed_kernel_avx2    (const mrw_mixed_item *items, uint32_t count,
                                     mrw_palette_format out_format, int use_f16c,
                                     void *output, float *model, mrw_mixed_work *work);
mrw_result mrw_mixed_kernel_avx2_fma(const mrw_mixed_item *items, uint32_t count,
                                     mrw_palette_format out_format, int use_f16c,
                                     void *output, float *model, mrw_mixed_work *work);

#if defined(MRW_MIXED_KERNEL)

#include "marrow_batch_kernel.h" /* wide math helpers + mrw_w / mrw_wu */

#ifndef MRW_W
#  error "marrow_mixed_simd.h: define MRW_ISA_SSE2 or MRW_ISA_AVX2 before including"
#endif

/* Identity 3x4 affine {R=I | t=0}: ones at component indices 0,5,10. */
static const float mrw_mixed_id12[MRW_PALETTE_FLOATS] = {
    1.0f, 0.0f, 0.0f, 0.0f,
    0.0f, 1.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 1.0f, 0.0f
};

/* Pack MRW_W per-lane bracket TRS (already decoded; codec-1 scale filled with 1) into the 10
 * wide component registers. Same lane-addressable-union trick as the homogeneous gather pack. */
static inline void mrw_mixed_pack_trs(const mrw_trs *A, const mrw_trs *B,
                                       mrw_w A_[10], mrw_w B_[10]) {
    mrw_wu ax, ay, az, aw, atx, aty, atz, asx, asy, asz;
    mrw_wu bx, by, bz, bw, btx, bty, btz, bsx, bsy, bsz;
    for (uint32_t k = 0; k < MRW_W; ++k) {
        ax.f[k]=A[k].rot[0]; ay.f[k]=A[k].rot[1]; az.f[k]=A[k].rot[2]; aw.f[k]=A[k].rot[3];
        atx.f[k]=A[k].trans[0]; aty.f[k]=A[k].trans[1]; atz.f[k]=A[k].trans[2];
        asx.f[k]=A[k].scale[0]; asy.f[k]=A[k].scale[1]; asz.f[k]=A[k].scale[2];
        bx.f[k]=B[k].rot[0]; by.f[k]=B[k].rot[1]; bz.f[k]=B[k].rot[2]; bw.f[k]=B[k].rot[3];
        btx.f[k]=B[k].trans[0]; bty.f[k]=B[k].trans[1]; btz.f[k]=B[k].trans[2];
        bsx.f[k]=B[k].scale[0]; bsy.f[k]=B[k].scale[1]; bsz.f[k]=B[k].scale[2];
    }
    A_[0]=ax.v; A_[1]=ay.v; A_[2]=az.v; A_[3]=aw.v;
    A_[4]=atx.v; A_[5]=aty.v; A_[6]=atz.v; A_[7]=asx.v; A_[8]=asy.v; A_[9]=asz.v;
    B_[0]=bx.v; B_[1]=by.v; B_[2]=bz.v; B_[3]=bw.v;
    B_[4]=btx.v; B_[5]=bty.v; B_[6]=btz.v; B_[7]=bsx.v; B_[8]=bsy.v; B_[9]=bsz.v;
}

mrw_result MRW_MIXED_KERNEL(const mrw_mixed_item *items, uint32_t count,
                            mrw_palette_format out_format, int use_f16c,
                            void *output, float *model, mrw_mixed_work *work) {
    (void)use_f16c; /* the per-lane mixed scatter narrows with the parity-equal scalar RNE
                      * converter (the wide math itself already runs at the TU's ISA/FMA level). */
    const uint32_t SUB  = MRW_LANES / MRW_W; /* subgroups per 8-lane tile: 1 (AVX2) / 2 (SSE2) */
    const uint32_t elem = (out_format == MRW_PALETTE_F16) ? 2u : 4u;
    uint8_t *out_bytes = (uint8_t *)output;

    for (uint32_t base = 0; base < count; ) {
        uint32_t live = count - base;
        if (live > MRW_LANES) live = MRW_LANES;

        /* Per-tile per-lane resolved state. Only [0,live) items exist; the arrays are fully
         * zero-initialized so padded subgroup lanes feed safe dummies. */
        const mrw_skeleton_view *lskel[MRW_LANES];
        const mrw_clip_view     *lclip[MRW_LANES];
        size_t                    loff[MRW_LANES];
        uint32_t                  ljc[MRW_LANES];
        uint32_t                  li0[MRW_LANES] = {0,0,0,0,0,0,0,0};
        float                     lu[MRW_LANES]  = {0.f,0.f,0.f,0.f,0.f,0.f,0.f,0.f};
        int                       lst[MRW_LANES] = {0,0,0,0,0,0,0,0};
        uint32_t max_jc = 0;

        ++work->tiles;
        for (uint32_t l = 0; l < live; ++l) {
            const mrw_mixed_item *it = &items[base + l];
            lskel[l] = it->skel;
            lclip[l] = it->clip;
            loff[l]  = it->palette_offset;
            ljc[l]   = it->skel->joint_count;
            if (ljc[l] > max_jc) max_jc = ljc[l];
            work->active_lane_joints += ljc[l];
            /* Frame state reads only clip HEADER fields + the finite time - never samples. */
            lst[l] = mrw_clip_frame(it->clip, it->time, &li0[l], &lu[l]);
        }
        work->joint_waves      += max_jc;
        work->wide_joint_waves += max_jc;

        for (uint32_t j = 0; j < max_jc; ++j) {
            for (uint32_t g = 0; g < SUB; ++g) {
                const uint32_t L = g * MRW_W; /* first tile lane of this wide subgroup */

                /* ---- per-lane keyframe gather + pack into wide A_/B_ ---- */
                mrw_trs A[MRW_W], B[MRW_W];
                for (uint32_t k = 0; k < MRW_W; ++k) {
                    uint32_t l = L + k;
                    if (l < live && j < ljc[l]) {
                        const mrw_clip_view *c = lclip[l];
                        const uint32_t stride = c->codec ? MRW_ROOT_SAMPLE_STRIDE
                                                         : MRW_CLIP_SAMPLE_STRIDE; /* 28 / 40 B */
                        const uint8_t *sbase = c->base + c->samples_off;
                        const size_t jrun = (size_t)j * c->sample_count; /* joint j's run */
                        if (lst[l]) {
                            memcpy(&A[k], sbase + (jrun + 0u) * stride, stride);
                            B[k] = A[k];
                        } else {
                            uint32_t f = li0[l];
                            memcpy(&A[k], sbase + (jrun + f)     * stride, stride);
                            memcpy(&B[k], sbase + (jrun + f + 1u) * stride, stride);
                        }
                        if (c->codec) { /* scale-free encoding: scale is implicitly (1,1,1) */
                            A[k].scale[0] = A[k].scale[1] = A[k].scale[2] = 1.0f;
                            B[k].scale[0] = B[k].scale[1] = B[k].scale[2] = 1.0f;
                        }
                    } else {
                        /* padded lane or a short skeleton that already finished: identity dummy,
                         * touching no sample bytes. */
                        memset(&A[k], 0, sizeof A[k]);
                        A[k].rot[3] = 1.0f;
                        A[k].scale[0] = A[k].scale[1] = A[k].scale[2] = 1.0f;
                        B[k] = A[k];
                    }
                }
                mrw_w A_[10], B_[10];
                mrw_mixed_pack_trs(A, B, A_, B_);
                mrw_w Uv = mrw_w_loadu(&lu[L]);

                /* ---- wide interpolation: nlerp quat, lerp trans + non-uniform scale ---- */
                mrw_w qx, qy, qz, qw;
                mrw_quat_nlerp_w(A_[0], A_[1], A_[2], A_[3], B_[0], B_[1], B_[2], B_[3],
                                 Uv, &qx, &qy, &qz, &qw);
                mrw_w tx = mrw_w_fma(Uv, mrw_w_sub(B_[4], A_[4]), A_[4]);
                mrw_w ty = mrw_w_fma(Uv, mrw_w_sub(B_[5], A_[5]), A_[5]);
                mrw_w tz = mrw_w_fma(Uv, mrw_w_sub(B_[6], A_[6]), A_[6]);
                mrw_w sx = mrw_w_fma(Uv, mrw_w_sub(B_[7], A_[7]), A_[7]);
                mrw_w sy = mrw_w_fma(Uv, mrw_w_sub(B_[8], A_[8]), A_[8]);
                mrw_w sz = mrw_w_fma(Uv, mrw_w_sub(B_[9], A_[9]), A_[9]);
                mrw_w la[MRW_PALETTE_FLOATS];
                mrw_trs_to_affine_w(qx, qy, qz, qw, tx, ty, tz, sx, sy, sz, la);

                /* ---- hierarchy compose per lane, parent gathered from THAT lane's table ---- */
                mrw_w mj[MRW_PALETTE_FLOATS];
                if (j == 0) {
                    /* joint 0 is every skeleton's root (parent 0xFFFF): model(0) = local(0). */
                    for (uint32_t c = 0; c < MRW_PALETTE_FLOATS; ++c) mj[c] = la[c];
                } else {
                    mrw_wu pmu[MRW_PALETTE_FLOATS];
                    for (uint32_t c = 0; c < MRW_PALETTE_FLOATS; ++c) {
                        for (uint32_t k = 0; k < MRW_W; ++k) {
                            uint32_t l = L + k;
                            if (l < live && j < ljc[l]) {
                                uint16_t parent = mrw_rd_u16(
                                    lskel[l]->base + lskel[l]->parent_off
                                    + (size_t)j * MRW_PARENT_STRIDE); /* parent < j (validated) */
                                pmu[c].f[k] = MRW_MODEL_AT(model, parent, c, l);
                            } else {
                                pmu[c].f[k] = mrw_mixed_id12[c]; /* unused dummy lane */
                            }
                        }
                    }
                    mrw_w pm[MRW_PALETTE_FLOATS];
                    for (uint32_t c = 0; c < MRW_PALETTE_FLOATS; ++c) pm[c] = pmu[c].v;
                    mrw_affine_mul_w(pm, la, mj); /* model(j) = model(parent) o local(j) */
                }
                for (uint32_t c = 0; c < MRW_PALETTE_FLOATS; ++c)
                    mrw_w_store(&MRW_MODEL_AT(model, j, c, L), mj[c]);

                /* ---- per-lane inverse-bind pack, then wide M_j = model(j) o ib(j) ---- */
                mrw_wu ibu[MRW_PALETTE_FLOATS];
                for (uint32_t c = 0; c < MRW_PALETTE_FLOATS; ++c) {
                    for (uint32_t k = 0; k < MRW_W; ++k) {
                        uint32_t l = L + k;
                        if (l < live && j < ljc[l]) {
                            float ib[MRW_PALETTE_FLOATS];
                            memcpy(ib, lskel[l]->base + lskel[l]->inverse_bind_off
                                        + (size_t)j * MRW_INVERSE_BIND_STRIDE,
                                   MRW_INVERSE_BIND_STRIDE);
                            ibu[c].f[k] = ib[c];
                        } else {
                            ibu[c].f[k] = mrw_mixed_id12[c];
                        }
                    }
                }
                mrw_w ibw[MRW_PALETTE_FLOATS];
                for (uint32_t c = 0; c < MRW_PALETTE_FLOATS; ++c) ibw[c] = ibu[c].v;
                mrw_w Mj[MRW_PALETTE_FLOATS];
                mrw_affine_mul_w(mj, ibw, Mj);

                /* ---- park the wide result, scatter ACTIVE lanes to their own byte offset ---- */
                _Alignas(MRW_W_ALIGN) float park[MRW_PALETTE_FLOATS][MRW_W];
                for (uint32_t c = 0; c < MRW_PALETTE_FLOATS; ++c) mrw_w_store(park[c], Mj[c]);
                for (uint32_t k = 0; k < MRW_W; ++k) {
                    uint32_t l = L + k;
                    if (!(l < live && j < ljc[l])) continue; /* empty/finished lane: no output */
                    uint8_t *dst = out_bytes + loff[l]
                                 + (size_t)j * MRW_PALETTE_FLOATS * (size_t)elem;
                    if (out_format == MRW_PALETTE_F16) {
                        uint16_t *d16 = (uint16_t *)(void *)dst;
                        for (uint32_t c = 0; c < MRW_PALETTE_FLOATS; ++c)
                            d16[c] = mrw_f32_to_f16(park[c][k]); /* RNE, parity with old entry */
                    } else {
                        float M[MRW_PALETTE_FLOATS];
                        for (uint32_t c = 0; c < MRW_PALETTE_FLOATS; ++c) M[c] = park[c][k];
                        memcpy(dst, M, sizeof M);
                    }
                }
            }
        }

        base += live; /* advances exactly to count (unsigned wrap impossible: live<=count-base) */
    }
    return MRW_OK;
}

#endif /* MRW_MIXED_KERNEL */

#endif /* MRW_MIXED_SIMD_H */
