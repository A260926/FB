/* marrow mixed-batch SIMD kernel - ONE source, instantiated per ISA.
 *
 * Each ISA translation unit defines its MRW_ISA_* selector and MRW_MIXED_KERNEL (the exported
 * function name) before including this file. The tile contract matches the scalar kernel: the
 * next MRW_LANES input entries are one tile, lane l carries its own skeleton, clip, time, parent
 * table, joint count and output byte offset.
 *
 * What is shared across lanes (the `wide` path, inherited from marrow_batch_kernel.h):
 *   - quaternion nlerp + translation/scale lerp of the two bracket keyframes,
 *   - TRS→affine,
 *   - the parent-model affine multiply and the inverse-bind palette multiply.
 * What is assembled PER LANE (the lane-crossing seams):
 *   - the two keyframes (f32, per-lane frame index from that lane's own clip),
 *   - the parent inverse-bind and the parent model entry (from that lane's own skeleton cache),
 *   - the final 3×4 → AoS scatter (live lanes only).
 *
 * Short lanes (joint index past that lane's own joint_count) and padded tail lanes never read a
 * sample, a parent table, an inverse-bind, or their output range.
 *
 * Inputs are fully validated by the dispatcher in marrow_mixed.c before the kernel runs; `model`
 * is the validated maxj × 12 × MRW_LANES f32 SoA scratch. */
#include "marrow_batch_kernel.h"

#ifndef MRW_MIXED_KERNEL
#  error "define MRW_MIXED_KERNEL (the kernel function name) before including marrow_mixed_simd.h"
#endif

#if !defined(MRW_ISA_AVX2)
  #define MRW_MIXED_SUB (MRW_LANES / MRW_W) /* SSE2: 2 subgroups of 4 lanes */
#else
  #define MRW_MIXED_SUB 1u                  /* AVX2: 1 group of 8 lanes */
#endif

/* Pack MRW_W per-lane bracket TRS (already decoded, scale-filled) into the 10 wide A_/B_
 * components. Same lane-addressable-union form as the homogeneous path's pack (kept local here so
 * this TU does not depend on that header's gather section being instantiated). */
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
                            void *output, mrw_palette_format fmt,
                            float *model, mrw_mixed_stats *stats) {
    for (uint32_t base = 0; base < count; ) {
        uint32_t live = count - base;
        if (live > MRW_LANES) live = MRW_LANES;

        const mrw_skeleton_view *sk[MRW_LANES];
        const mrw_clip_view     *cp[MRW_LANES];
        size_t   off[MRW_LANES];
        uint32_t jcv[MRW_LANES], i0v[MRW_LANES];
        float    uuv[MRW_LANES];
        int      stv[MRW_LANES];

        uint32_t tile_jmax = 0, tile_active = 0;
        for (uint32_t l = 0; l < MRW_LANES; ++l) {
            if (l < live) {
                const mrw_mixed_item *it = &items[base + l];
                sk[l] = it->skel; cp[l] = it->clip; off[l] = it->palette_offset;
                jcv[l] = it->skel->joint_count;
                stv[l] = mrw_clip_frame(cp[l], it->time, &i0v[l], &uuv[l]);
                if (jcv[l] > tile_jmax) tile_jmax = jcv[l];
                tile_active += jcv[l];
            } else {
                sk[l] = NULL; cp[l] = NULL; off[l] = 0; jcv[l] = 0;
                i0v[l] = 0; uuv[l] = 0.0f; stv[l] = 1;
            }
        }
        if (stats) {
            stats->tiles += 1;
            stats->joint_waves += tile_jmax;
            stats->active_lane_joints += tile_active;
            stats->wide_joint_waves += tile_jmax;
        }

        for (uint32_t j = 0; j < tile_jmax; ++j) {
            for (uint32_t g = 0; g < MRW_MIXED_SUB; ++g) {
                const uint32_t L = g * MRW_W;

                /* Per-lane brackets decoded (SAFE for inactive lanes: fall back to frame 0 so the
                 * blob read stays in range), packed into A_/B_ wide components. */
                mrw_trs A[MRW_W], B[MRW_W];
                for (uint32_t k = 0; k < MRW_W; ++k) {
                    uint32_t lane = L + k;
                    if (j < jcv[lane]) {
                        const mrw_clip_view *clip = cp[lane];
                        if (stv[lane]) {
                            mrw_clip_sample(clip, j, 0, &A[k]);
                            B[k] = A[k];
                        } else {
                            mrw_clip_sample(clip, j, i0v[lane],     &A[k]);
                            mrw_clip_sample(clip, j, i0v[lane] + 1, &B[k]);
                        }
                    } else {
                        A[k].rot[0]=0; A[k].rot[1]=0; A[k].rot[2]=0; A[k].rot[3]=1;
                        A[k].trans[0]=A[k].trans[1]=A[k].trans[2]=0;
                        A[k].scale[0]=A[k].scale[1]=A[k].scale[2]=1;
                        B[k] = A[k];
                    }
                }
                mrw_w A_[10], B_[10];
                mrw_mixed_pack_trs(A, B, A_, B_);
                mrw_w Uv = mrw_w_loadu(&uuv[L]);

                /* ---- shared VERTICAL pose math ---- */
                mrw_w qx, qy, qz, qw;
                mrw_quat_nlerp_w(A_[0], A_[1], A_[2], A_[3], B_[0], B_[1], B_[2], B_[3],
                                 Uv, &qx, &qy, &qz, &qw);
                mrw_w tx = mrw_w_fma(Uv, mrw_w_sub(B_[4], A_[4]), A_[4]);
                mrw_w ty = mrw_w_fma(Uv, mrw_w_sub(B_[5], A_[5]), A_[5]);
                mrw_w tz = mrw_w_fma(Uv, mrw_w_sub(B_[6], A_[6]), A_[6]);
                mrw_w sx = mrw_w_fma(Uv, mrw_w_sub(B_[7], A_[7]), A_[7]);
                mrw_w sy = mrw_w_fma(Uv, mrw_w_sub(B_[8], A_[8]), A_[8]);
                mrw_w sz = mrw_w_fma(Uv, mrw_w_sub(B_[9], A_[9]), A_[9]);
                mrw_w la[12];
                mrw_trs_to_affine_w(qx, qy, qz, qw, tx, ty, tz, sx, sy, sz, la);

                /* ---- per-lane parent-model gather → shared VERTICAL compose ---- */
                mrw_w mj[12];
                if (j == 0) {
                    for (int c = 0; c < 12; ++c) mj[c] = la[c];
                } else {
                    mrw_w pm[12];
                    for (int c = 0; c < 12; ++c) {
                        mrw_wu u; /* gather one component across this subgroup's lanes */
                        for (uint32_t k = 0; k < MRW_W; ++k) {
                            uint32_t lane = L + k;
                            if (j < jcv[lane])
                                u.f[k] = MRW_MODEL_AT(model, mrw_mixed_parent_at(sk[lane], j), c, lane);
                            else
                                u.f[k] = 0.0f;
                        }
                        pm[c] = u.v;
                    }
                    mrw_affine_mul_w(pm, la, mj);
                }
                /* Cache the tile's model row (scratch only - inactive lanes write scratch they
                 * own and never read it back; nothing caller-visible is touched). */
                for (int c = 0; c < 12; ++c)
                    mrw_w_store(&MRW_MODEL_AT(model, j, c, L), mj[c]);

                /* ---- per-lane inverse-bind gather, shared VERTICAL palette fold ---- */
                mrw_w ibw[12];
                for (int c = 0; c < 12; ++c) {
                    mrw_wu u;
                    for (uint32_t k = 0; k < MRW_W; ++k) {
                        uint32_t lane = L + k;
                        if (j < jcv[lane]) {
                            float ib[MRW_PALETTE_FLOATS];
                            mrw_mixed_inverse_bind_at(sk[lane], j, ib);
                            u.f[k] = ib[c];
                        } else {
                            u.f[k] = 0.0f;
                        }
                    }
                    ibw[c] = u.v;
                }
                mrw_w Mj[12];
                mrw_affine_mul_w(mj, ibw, Mj);

                /* ---- SoA (this subgroup's lanes) → AoS scatter, live lanes only ---- */
                _Alignas(MRW_W_ALIGN) float msoa[MRW_PALETTE_FLOATS][MRW_W];
                for (int c = 0; c < 12; ++c) mrw_w_store(&msoa[c][0], Mj[c]);
                for (uint32_t k = 0; k < MRW_W; ++k) {
                    uint32_t lane = L + k;
                    if (j >= jcv[lane]) continue; /* inactive: never touches output */
                    uint8_t *p = (uint8_t *)output + off[lane] +
                                 (size_t)j * MRW_PALETTE_FLOATS *
                                 (fmt == MRW_PALETTE_F16 ? 2u : 4u);
                    if (fmt == MRW_PALETTE_F16) {
                        uint16_t *dst = (uint16_t *)p;
                        for (int c = 0; c < 12; ++c) dst[c] = mrw_f32_to_f16(msoa[c][k]);
                    } else {
                        float *dst = (float *)p;
                        for (int c = 0; c < 12; ++c) dst[c] = msoa[c][k];
                    }
                }
            }
        }
        base += live;
    }
    return MRW_OK;
}
