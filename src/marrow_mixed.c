/* marrow mixed-object batch - animate heterogeneous items (each with its own skeleton view, clip
 * view, time and output byte offset) MRW_LANES at a time into ONE caller-owned palette buffer.
 *
 * Everything here is the validate-then-evaluate scaffold plus the SCALAR reference kernel. The
 * per-ISA vector kernels (marrow_mixed_{sse2,avx2,avx2_fma}.c, all built from the shared
 * marrow_mixed_simd.h source) run the same vertical `wide` math the homogeneous batch uses. Only
 * the lane-crossing seams - each lane's keyframe gather, parent-model gather, inverse-bind gather,
 * and palette scatter - are assembled per lane; the quaternion nlerp, TRS→affine and both affine
 * multiplies are across-lane wide ops.
 *
 * Scratch is sized only by the batch MAX joint count and one MRW_LANES tile - never by the item
 * count or the summed joint count - so it stays O(max_joints) regardless of how many objects the
 * batch holds. No allocation anywhere. */
#include "marrow_internal.h"

/* ------------------------------------------------------------------ overflow-safe sizing */

static int mixed_u64_mul(uint64_t a, uint64_t b, uint64_t *p) {
    if (b != 0 && a > UINT64_MAX / b) return 0;
    *p = a * b;
    return 1;
}
static int mixed_u64_add(uint64_t a, uint64_t b, uint64_t *p) {
    if (a > UINT64_MAX - b) return 0;
    *p = a + b;
    return 1;
}
static int mixed_u64_round_up_64(uint64_t v, uint64_t *r) {
    if (v > UINT64_MAX - 63u) return 0;
    *r = (v + 63u) & ~(uint64_t)63u;
    return 1;
}
static int mixed_u64_to_size(uint64_t v, size_t *out) {
    if (v > (uint64_t)SIZE_MAX) return 0;
    *out = (size_t)v;
    return 1;
}

static uint32_t mixed_elem(mrw_palette_format f) {
    return f == MRW_PALETTE_F32 ? 4u : f == MRW_PALETTE_F16 ? 2u : 0u;
}

/* bytes one item's palette range occupies: joint_count*12*elem. 0 on overflow. */
static int mixed_item_bytes(uint32_t joint_count, uint32_t elem, uint64_t *bytes) {
    uint64_t v;
    if (!mixed_u64_mul(joint_count, MRW_PALETTE_FLOATS, &v)) return 0;
    if (!mixed_u64_mul(v, elem, &v))                       return 0;
    *bytes = v;
    return 1;
}

/* ------------------------------------------------------------------ shared plan / validation */

/* Validate every item (pointer, time, skeleton↔clip identity) and compute the batch sizes. This
 * is the SAME validation the requirements query performs, so an item the evaluator would reject is
 * already rejected by the query. Touches nothing the caller owns. On success:
 *   *out_maxj  = max skeleton joint_count over the items (0 if count==0)
 *   *out_scratch = maxj*12*MRW_LANES*4 rounded up to 64 (0 if count==0)
 *   *out_output  = max over items of palette_offset + item_bytes (0 if count==0)
 * Requirements and evaluation both pass exactly the outputs they need (NULL to skip). */
static mrw_result mixed_plan(const mrw_mixed_item *items, uint32_t count, uint32_t elem,
                             uint32_t *out_maxj, size_t *out_scratch, size_t *out_output) {
    uint32_t maxj = 0;
    uint64_t max_end = 0;

    if (count != 0) {
        if (!items) return MRW_E_RANGE;
        for (uint32_t i = 0; i < count; ++i) {
            const mrw_mixed_item *it = &items[i];
            const mrw_skeleton_view *sk = it->skel;
            const mrw_clip_view     *cl = it->clip;
            if (!sk || !cl) return MRW_E_RANGE;
            if (!mrw_f32_finite(it->time)) return MRW_E_RANGE;
            /* Per-item identity: this item's clip pairs with THIS item's skeleton. Nothing is
             * required of other items - independent blobs (even identical content) are fine. */
            if (sk->joint_count != cl->joint_count) return MRW_E_INCOMPATIBLE;
            if (!mrw_id_equal(&cl->skeleton_id, &sk->id)) return MRW_E_INCOMPATIBLE;
            if (sk->joint_count > maxj) maxj = sk->joint_count;

            uint64_t bytes, end;
            if (!mixed_item_bytes(sk->joint_count, elem, &bytes)) return MRW_E_OVERFLOW;
            if (!mixed_u64_add((uint64_t)it->palette_offset, bytes, &end)) return MRW_E_OVERFLOW;
            if (end > max_end) max_end = end;
        }
    }

    if (out_maxj) *out_maxj = maxj;
    if (out_scratch) {
        uint64_t v;
        if (!mixed_u64_mul(maxj, MRW_PALETTE_FLOATS, &v)) return MRW_E_OVERFLOW;
        if (!mixed_u64_mul(v, MRW_LANES, &v))             return MRW_E_OVERFLOW;
        if (!mixed_u64_mul(v, sizeof(float), &v))         return MRW_E_OVERFLOW;
        if (!mixed_u64_round_up_64(v, &v))                return MRW_E_OVERFLOW;
        if (!mixed_u64_to_size(v, out_scratch))           return MRW_E_OVERFLOW;
    }
    if (out_output) {
        if (!mixed_u64_to_size(max_end, out_output)) return MRW_E_OVERFLOW;
    }
    return MRW_OK;
}

mrw_result mrw_batch_mixed_to_palette_requirements(
    const mrw_mixed_item *items, uint32_t count, mrw_palette_format format,
    mrw_mem_req *out_scratch, mrw_mem_req *out_output) {
    if (!out_scratch && !out_output) return MRW_E_RANGE;
    uint32_t elem = mixed_elem(format);
    if (elem == 0) return MRW_E_RANGE;

    size_t scratch = 0, output = 0;
    mrw_result rc = mixed_plan(items, count, elem, NULL,
                               out_scratch ? &scratch : NULL,
                               out_output ? &output : NULL);
    if (rc) return rc; /* failed query writes NEITHER out-param */

    if (out_scratch) {
        out_scratch->size  = scratch;
        out_scratch->align = MRW_ALIGN_SECTION;                 /* 64 */
    }
    if (out_output) {
        out_output->size  = output;
        out_output->align = MRW_ALIGN_ARRAY;                    /* 16, even for f16 */
    }
    return MRW_OK;
}

/* ------------------------------------------------------------------ output scatter seam */

/* Write one joint's 12-component 3×4 entry at `output + item_offset + j*12*elem`. F32 stores the
 * floats; F16 narrows each with the shared RNE encoder (parity with the homogeneous f16 path). */
static inline void mixed_scatter(void *output, size_t item_offset, uint32_t j,
                                 mrw_palette_format fmt, const float m[12]) {
    uint8_t *p = (uint8_t *)output + item_offset + (size_t)j * MRW_PALETTE_FLOATS *
                 (fmt == MRW_PALETTE_F16 ? 2u : 4u);
    if (fmt == MRW_PALETTE_F16) {
        uint16_t *d = (uint16_t *)p;
        for (uint32_t c = 0; c < MRW_PALETTE_FLOATS; ++c) d[c] = mrw_f32_to_f16(m[c]);
    } else {
        memcpy(p, m, MRW_PALETTE_FLOATS * sizeof(float));
    }
}

/* ------------------------------------------------------------------ scalar kernel (reference) */

/* Same ops and order as looping mrw_clip_to_palette per item (bit-identical), but with the same
 * tile/joint-wave bookkeeping the vector kernels use. Lanes past `live`, and joints at or past a
 * lane's own joint count, are never sampled, never parent-resolved, never inverse-bound, never
 * written. */
mrw_result mrw_mixed_kernel_scalar(const mrw_mixed_item *items, uint32_t count,
                                   void *output, mrw_palette_format fmt,
                                   float *scratch, mrw_mixed_stats *stats) {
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
            } else { /* padded lane: no source pointers, never touched */
                sk[l] = NULL; cp[l] = NULL; off[l] = 0; jcv[l] = 0;
                i0v[l] = 0; uuv[l] = 0.0f; stv[l] = 1;
            }
        }
        if (stats) {
            stats->tiles += 1;
            stats->joint_waves += tile_jmax;
            stats->active_lane_joints += tile_active;
        }

        for (uint32_t j = 0; j < tile_jmax; ++j) {
            for (uint32_t l = 0; l < live; ++l) {
                if (j >= jcv[l]) continue; /* short skeleton already finished */
                const mrw_clip_view *clip = cp[l];
                mrw_trs lj;
                if (stv[l]) {
                    mrw_clip_sample(clip, j, 0, &lj);
                } else {
                    mrw_trs a, b;
                    mrw_clip_sample(clip, j, i0v[l],     &a);
                    mrw_clip_sample(clip, j, i0v[l] + 1, &b);
                    mrw_interp_trs(&a, &b, uuv[l], &lj);
                }
                float local12[MRW_PALETTE_FLOATS], mj[MRW_PALETTE_FLOATS];
                mrw_trs_to_affine(&lj, local12);
                if (j == 0) {
                    memcpy(mj, local12, sizeof mj);            /* joint 0 is the single root */
                } else {
                    uint16_t p = mrw_mixed_parent_at(sk[l], j);       /* per-lane parent, < j */
                    float pm[MRW_PALETTE_FLOATS];
                    for (uint32_t c = 0; c < MRW_PALETTE_FLOATS; ++c)
                        pm[c] = MRW_MODEL_AT(scratch, p, c, l);
                    mrw_affine_mul(pm, local12, mj);
                }
                for (uint32_t c = 0; c < MRW_PALETTE_FLOATS; ++c)
                    MRW_MODEL_AT(scratch, j, c, l) = mj[c];

                float ib[MRW_PALETTE_FLOATS], M[MRW_PALETTE_FLOATS];
                mrw_mixed_inverse_bind_at(sk[l], j, ib);
                mrw_affine_mul(mj, ib, M);
                mixed_scatter(output, off[l], j, fmt, M);
            }
        }
        base += live;
    }
    return MRW_OK;
}

/* ------------------------------------------------------------------ public entry: validate + dispatch */

mrw_result mrw_batch_mixed_to_palette(
    const mrw_dispatch *disp, const mrw_mixed_item *items, uint32_t count,
    mrw_palette_format format, void *output, size_t output_capacity,
    void *scratch, size_t scratch_capacity, mrw_mixed_stats *stats) {

    if (!disp) return MRW_E_RANGE;
    uint32_t elem = mixed_elem(format);
    if (elem == 0) return MRW_E_RANGE;
    if (count != 0 && !items) return MRW_E_RANGE;

    /* Validate the caller-owned dispatch before any ISA-specific code (same contract as the
     * homogeneous batch: no silent downgrade, contradictory feature bits → MRW_E_UNSUPPORTED). */
    mrw_result drc = mrw_batch_validate_dispatch(disp);
    if (drc) return drc;

    size_t need_scratch = 0, need_output = 0;
    mrw_result rc = mixed_plan(items, count, elem, NULL, &need_scratch, &need_output);
    if (rc) return rc;

    /* Empty batch: a clean no-op; data pointers may be NULL and capacities are not consulted. */
    if (count == 0) {
        if (stats) {
            memset(stats, 0, sizeof *stats);
        }
        return MRW_OK;
    }

    if (!output || !scratch) return MRW_E_RANGE;

    /* Alignment: scratch 64; every item's byte range base is `elem`-aligned (f32: 16, f16: 2)
     * and, for f32, so is the output base itself. */
    uint32_t out_align = (format == MRW_PALETTE_F16) ? elem : MRW_ALIGN_ARRAY;
    if (((uintptr_t)scratch & (MRW_ALIGN_SECTION - 1u)) != 0) return MRW_E_ALIGN;
    if (((uintptr_t)output  & (out_align         - 1u)) != 0) return MRW_E_ALIGN;
    for (uint32_t i = 0; i < count; ++i)
        if ((((uintptr_t)output + items[i].palette_offset) & (out_align - 1u)) != 0)
            return MRW_E_ALIGN;

    if (scratch_capacity < need_scratch) return MRW_E_CAPACITY;
    if (output_capacity  < need_output)  return MRW_E_CAPACITY;

    /* Duplicate or partially overlapping output ranges → MRW_E_RANGE. Interval overlap needs no
     * per-item storage (which scratch must not grow by): the O(n²) pairwise sweep below is done
     * before any byte is written. Two zero-length ranges never overlap. */
    for (uint32_t i = 0; i < count; ++i) {
        uint64_t bi, li, hi;
        if (!mixed_item_bytes(items[i].skel->joint_count, elem, &bi)) return MRW_E_OVERFLOW;
        li = (uint64_t)items[i].palette_offset;
        hi = li + bi;
        if (bi == 0) continue;
        for (uint32_t k = i + 1; k < count; ++k) {
            uint64_t bk, lk, hk;
            if (!mixed_item_bytes(items[k].skel->joint_count, elem, &bk)) return MRW_E_OVERFLOW;
            if (bk == 0) continue;
            lk = (uint64_t)items[k].palette_offset;
            hk = lk + bk;
            if (li < hk && lk < hi) return MRW_E_RANGE;
        }
    }

    /* All validation done; from here nothing can fail. Clear stats, then evaluate. */
    if (stats) {
        memset(stats, 0, sizeof *stats);
    }

    float *model = (float *)scratch; /* maxj × 12 × MRW_LANES f32, SoA (lane innermost) */
    switch (disp->backend) {
        case MRW_BACKEND_SSE2:
            return mrw_mixed_kernel_sse2(items, count, output, format, model, stats);
        case MRW_BACKEND_AVX2:
            return (disp->features & MRW_FEAT_FMA)
                 ? mrw_mixed_kernel_avx2_fma(items, count, output, format, model, stats)
                 : mrw_mixed_kernel_avx2    (items, count, output, format, model, stats);
        default: /* SCALAR - validate_dispatch already rejected anything else */
            return mrw_mixed_kernel_scalar(items, count, output, format, model, stats);
    }
}
