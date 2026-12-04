/* marrow mixed-skeleton batch - one call over a heterogeneous group of items.
 *
 * A tile is the adjacent MRW_LANES items [base, base+live); every lane has its own skeleton,
 * clip, time and byte output offset. This TU owns:
 *   - the overflow-checked requirements query (output size = max interval end; scratch = one
 *     max-joint x 12 x MRW_LANES f32 tile),
 *   - the FULL pre-write validation pass (dispatch, format, per-item identity/time/alignment/
 *     overflow, buffer alignment/capacity, pairwise interval overlap) so a bad later item can
 *     never leave partial results,
 *   - the scalar tile kernel (bit-identical in operation order to looping mrw_clip_to_palette
 *     per item; it still walks the same 8-lane tile structure and reports the same counters),
 *   - backend dispatch to the SSE2/AVX2/AVX2-FMA wide kernels in marrow_mixed_*_*.c, whose
 *     shared cross-lane math lives in marrow_mixed_simd.h.
 *
 * No heap allocation, no threads, no global mutable state. */
#include "marrow_mixed_simd.h"

/* ------------------------------------------------------------------ overflow-safe math */

static int mixed_u64_mul(uint64_t a, uint64_t b, uint64_t *p) {
    if (b != 0 && a > UINT64_MAX / b) return 0;
    *p = a * b;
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

/* Output palette element size (bytes) for a format; 0 = unknown format. */
static uint32_t mixed_elem(mrw_palette_format f) {
    return f == MRW_PALETTE_F32 ? 4u : f == MRW_PALETTE_F16 ? 2u : 0u;
}

/* Minimum alignment (bytes) of an item's byte offset / the output base for a format. */
static uint32_t mixed_offset_align(uint32_t elem) {
    return elem == 4u ? MRW_ALIGN_ARRAY : 2u; /* f32: 16; f16: 2 */
}

/* Validate one item and compute its half-open output interval [start, end). Every byte product
 * is overflow-checked. On failure nothing is written to caller-visible state. */
static mrw_result mixed_item_interval(const mrw_mixed_item *it, uint32_t elem,
                                      uint64_t *out_start, uint64_t *out_end,
                                      uint32_t *out_joint_count) {
    if (!it || !it->skel || !it->clip) return MRW_E_RANGE; /* null item view pointers */
    if (!mrw_f32_finite(it->time)) return MRW_E_RANGE;     /* non-finite time */

    const mrw_skeleton_view *skel = it->skel;
    const mrw_clip_view *clip = it->clip;
    uint32_t jc = skel->joint_count;
    if (jc == 0 || clip->joint_count == 0) return MRW_E_FORMAT; /* loader invariants */
    if (skel->joint_count != clip->joint_count) return MRW_E_INCOMPATIBLE;
    if (!mrw_id_equal(&clip->skeleton_id, &skel->id)) return MRW_E_INCOMPATIBLE;
    if (clip->codec > 1u) return MRW_E_UNSUPPORTED; /* the loader already rejects this */

    uint32_t align = mixed_offset_align(elem);
    if (((uint64_t)it->palette_offset & (uint64_t)(align - 1u)) != 0) return MRW_E_ALIGN;

    uint64_t span;
    if (!mixed_u64_mul((uint64_t)jc, MRW_PALETTE_FLOATS, &span)) return MRW_E_OVERFLOW;
    if (!mixed_u64_mul(span, elem, &span))                    return MRW_E_OVERFLOW;

    uint64_t start = (uint64_t)it->palette_offset;
    if (start > UINT64_MAX - span) return MRW_E_OVERFLOW;
    uint64_t end = start + span;
    if (end > (uint64_t)SIZE_MAX) return MRW_E_OVERFLOW;

    if (out_start) *out_start = start;
    if (out_end)   *out_end   = end;
    if (out_joint_count) *out_joint_count = jc;
    return MRW_OK;
}

/* Scratch is one tile of max_jc x 12 components x MRW_LANES lanes, always f32, cache-line
 * rounded. Independent of object count and output format. */
static mrw_result mixed_scratch_bytes(uint32_t max_jc, size_t *out) {
    uint64_t v;
    if (!mixed_u64_mul((uint64_t)max_jc, MRW_PALETTE_FLOATS, &v)) return MRW_E_OVERFLOW;
    if (!mixed_u64_mul(v, MRW_LANES, &v))                    return MRW_E_OVERFLOW;
    if (!mixed_u64_mul(v, sizeof(float), &v))                return MRW_E_OVERFLOW;
    if (!mixed_u64_round_up_64(v, &v))                       return MRW_E_OVERFLOW;
    if (!mixed_u64_to_size(v, out))                          return MRW_E_OVERFLOW;
    return MRW_OK;
}

/* ------------------------------------------------------------------ requirements */

mrw_result mrw_batch_mixed_to_palette_requirements(
    const mrw_mixed_item *items, uint32_t count, mrw_palette_format format,
    mrw_mem_req *scratch, mrw_mem_req *output) {
    if (!scratch && !output) return MRW_E_RANGE;
    uint32_t elem = mixed_elem(format);
    if (elem == 0u) return MRW_E_RANGE;

    /* count==0: zero sizes with the canonical alignments; items may be NULL. No out-param is
     * touched until the whole (empty) validation succeeds. */
    if (count == 0u) {
        if (scratch) { scratch->size = 0; scratch->align = MRW_ALIGN_SECTION; } /* 64 */
        if (output)  { output->size  = 0; output->align  = MRW_ALIGN_ARRAY;   } /* 16 */
        return MRW_OK;
    }
    if (!items) return MRW_E_RANGE;

    uint64_t max_end = 0;
    uint32_t max_jc = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint64_t end = 0;
        uint32_t jc = 0;
        mrw_result rc = mixed_item_interval(&items[i], elem, NULL, &end, &jc);
        if (rc) return rc; /* failure: out params intentionally not written */
        if (end > max_end) max_end = end;
        if (jc > max_jc)   max_jc = jc;
    }

    size_t sbytes = 0;
    if (scratch) {
        mrw_result rc = mixed_scratch_bytes(max_jc, &sbytes);
        if (rc) return rc;
    }
    if (output && max_end > (uint64_t)SIZE_MAX) return MRW_E_OVERFLOW;

    /* All validation passed - publish the requirements. */
    if (scratch) { scratch->size = sbytes; scratch->align = MRW_ALIGN_SECTION; }
    if (output)  { output->size  = (size_t)max_end; output->align = MRW_ALIGN_ARRAY; }
    return MRW_OK;
}

/* ------------------------------------------------------------------ scalar tile kernel */

/* Scalar reference over the SAME tile structure and SoA scratch as the wide kernels. Per lane
 * the operation order is exactly mrw_clip_to_palette (frame -> bracket nlerp/lerp -> TRS affine
 * -> parent compose from this lane's own model column -> inverse-bind fold -> AoS store at this
 * item's offset), so the SCALAR backend is the bit-exact per-item reference. Lanes beyond a
 * short skeleton's joint count are skipped before any sample/parent/ib/output access. */
static mrw_result mixed_scalar_run(const mrw_mixed_item *items, uint32_t count,
                                   mrw_palette_format format, void *output,
                                   float *model, mrw_mixed_work *work) {
    const uint32_t elem = mixed_elem(format);
    uint8_t *out_bytes = (uint8_t *)output;

    for (uint32_t base = 0; base < count; ) {
        uint32_t live = count - base;
        if (live > MRW_LANES) live = MRW_LANES;

        uint32_t i0[MRW_LANES];
        float uu[MRW_LANES];
        int st[MRW_LANES];
        uint32_t max_jc = 0;

        ++work->tiles;
        for (uint32_t l = 0; l < live; ++l) {
            const mrw_mixed_item *it = &items[base + l];
            uint32_t jc = it->skel->joint_count;
            if (jc > max_jc) max_jc = jc;
            work->active_lane_joints += jc;
            st[l] = mrw_clip_frame(it->clip, it->time, &i0[l], &uu[l]);
        }
        work->joint_waves += max_jc;
        /* wide_joint_waves stays 0 on the scalar backend (contract). */

        for (uint32_t j = 0; j < max_jc; ++j) {
            for (uint32_t l = 0; l < live; ++l) {
                const mrw_mixed_item *it = &items[base + l];
                uint32_t jc = it->skel->joint_count;
                if (j >= jc) continue; /* finished short skeleton: no reads or writes */

                mrw_trs lj;
                if (st[l]) {
                    mrw_clip_sample(it->clip, j, 0, &lj);
                } else {
                    mrw_trs a, b;
                    mrw_clip_sample(it->clip, j, i0[l], &a);
                    mrw_clip_sample(it->clip, j, i0[l] + 1u, &b);
                    mrw_interp_trs(&a, &b, uu[l], &lj);
                }

                float local12[MRW_PALETTE_FLOATS], mj[MRW_PALETTE_FLOATS];
                mrw_trs_to_affine(&lj, local12);
                if (j == 0) {
                    memcpy(mj, local12, sizeof mj);
                } else {
                    uint16_t parent = 0;
                    mrw_skeleton_parent(it->skel, j, &parent); /* parent < j, own table */
                    float pm[MRW_PALETTE_FLOATS];
                    for (uint32_t c = 0; c < MRW_PALETTE_FLOATS; ++c)
                        pm[c] = MRW_MODEL_AT(model, parent, c, l);
                    mrw_affine_mul(pm, local12, mj);
                }
                for (uint32_t c = 0; c < MRW_PALETTE_FLOATS; ++c)
                    MRW_MODEL_AT(model, j, c, l) = mj[c];

                float ib[MRW_PALETTE_FLOATS], M[MRW_PALETTE_FLOATS];
                mrw_skeleton_inverse_bind(it->skel, j, ib);
                mrw_affine_mul(mj, ib, M); /* palette_j = model_j o inverse_bind_j */

                uint8_t *dst = out_bytes + it->palette_offset
                             + (size_t)j * MRW_PALETTE_FLOATS * (size_t)elem;
                if (format == MRW_PALETTE_F16) {
                    uint16_t *d16 = (uint16_t *)(void *)dst;
                    for (uint32_t c = 0; c < MRW_PALETTE_FLOATS; ++c)
                        d16[c] = mrw_f32_to_f16(M[c]);
                } else {
                    memcpy(dst, M, sizeof M);
                }
            }
        }

        base += live;
    }
    return MRW_OK;
}

/* ------------------------------------------------------------------ public entry */

mrw_result mrw_batch_mixed_to_palette(
    const mrw_dispatch *disp,
    const mrw_mixed_item *items, uint32_t count,
    mrw_palette_format format,
    void *output, size_t output_capacity,
    void *scratch, size_t scratch_capacity,
    mrw_mixed_stats *stats) {

    /* Dispatch first (same validation as the homogeneous batch: canonical feature set per
     * backend; a fabricated/contradictory value is MRW_E_UNSUPPORTED, never a silent downgrade). */
    if (!disp) return MRW_E_RANGE;
    mrw_result drc = mrw_batch_validate_dispatch(disp);
    if (drc) return drc;

    uint32_t elem = mixed_elem(format);
    if (elem == 0u) return MRW_E_RANGE;

    /* Empty batch: clean success; data pointers may be NULL; stats (if given) is zeroed. */
    if (count == 0u) {
        if (stats) {
            stats->tiles = 0;
            stats->joint_waves = 0;
            stats->active_lane_joints = 0;
            stats->wide_joint_waves = 0;
        }
        return MRW_OK;
    }

    if (!items || !output || !scratch) return MRW_E_RANGE;

    /* ---- full per-item validation + layout accumulation (no writes yet) ---- */
    uint64_t max_end = 0;
    uint32_t max_jc = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint64_t end = 0;
        uint32_t jc = 0;
        mrw_result rc = mixed_item_interval(&items[i], elem, NULL, &end, &jc);
        if (rc) return rc;
        if (end > max_end) max_end = end;
        if (jc > max_jc)   max_jc = jc;
    }

    size_t need_scratch = 0;
    mrw_result src = mixed_scratch_bytes(max_jc, &need_scratch);
    if (src) return src;

    /* scratch: 64-byte base alignment + capacity. */
    if (((uintptr_t)scratch & (MRW_ALIGN_SECTION - 1u)) != 0) return MRW_E_ALIGN;
    if (scratch_capacity < need_scratch) return MRW_E_CAPACITY;

    /* output base alignment (per-item offset alignment was checked above). */
    uint32_t out_align = mixed_offset_align(elem);
    if (((uintptr_t)output & (uintptr_t)(out_align - 1u)) != 0) return MRW_E_ALIGN;
    if (output_capacity < (size_t)max_end) return MRW_E_CAPACITY;

    /* Pairwise disjoint item intervals. Half-open intervals: adjacency ([a,a+S),[a+S,...)) is
     * fine; any positive overlap - including duplicate offsets - is MRW_E_RANGE. O(count^2)
     * pure comparisons, no allocation (the runtime never allocates). */
    for (uint32_t i = 0; i < count; ++i) {
        uint64_t a0 = 0, a1 = 0;
        (void)mixed_item_interval(&items[i], elem, &a0, &a1, NULL); /* already validated */
        for (uint32_t j = i + 1; j < count; ++j) {
            uint64_t b0 = 0, b1 = 0;
            (void)mixed_item_interval(&items[j], elem, &b0, &b1, NULL);
            if (a0 < b1 && b0 < a1) return MRW_E_RANGE;
        }
    }

    /* ---- all checks passed: evaluate. Stats are published only after kernel success, so a
     * kernel failure (none expected post-validation) preserves the caller's stats. ---- */
    float *model = (float *)scratch; /* one-tile across-lane SoA, always f32 */
    mrw_mixed_work work;
    memset(&work, 0, sizeof work);
    int use_f16c = (disp->features & MRW_FEAT_F16C) != 0;

    mrw_result rc;
    switch (disp->backend) {
        case MRW_BACKEND_SSE2:
            rc = mrw_mixed_kernel_sse2(items, count, format, use_f16c, output, model, &work);
            break;
        case MRW_BACKEND_AVX2:
            rc = (disp->features & MRW_FEAT_FMA)
               ? mrw_mixed_kernel_avx2_fma(items, count, format, use_f16c, output, model, &work)
               : mrw_mixed_kernel_avx2    (items, count, format, use_f16c, output, model, &work);
            break;
        default: /* MRW_BACKEND_SCALAR; validate_dispatch rejected anything else */
            rc = mixed_scalar_run(items, count, format, output, model, &work);
            break;
    }
    if (rc != MRW_OK) return rc;

    if (stats) {
        stats->tiles = work.tiles;
        stats->joint_waves = work.joint_waves;
        stats->active_lane_joints = work.active_lane_joints;
        stats->wide_joint_waves = work.wide_joint_waves;
    }
    return MRW_OK;
}
