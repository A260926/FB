/*
 * ivtc_core.h - field matching / segmentation core for mpeg2_ivtc.
 *
 * Pure C99, no decoder dependency: the production entry (mpeg2_ivtc.c) and
 * the exhaustive tests (tests/ivtc_cases.c) share the same cost model,
 * dynamic program and renderer.
 *
 * Field pixel layout: a field is the rows of one parity of the decoded
 * frame plane.  parity 0 is the top field (full-grid rows 0,2,4,...) and
 * parity 1 is the bottom field (rows 1,3,5,...).  The compact field image
 * stores only the field's own rows, tightly packed:
 *   y  : (h/2) * w bytes
 *   cb : (ch/2) * cw bytes, with cw = w/2, ch = h/2 for 4:2:0
 *   cr : same
 */
#ifndef LIBMPEG2_IVTC_CORE_H
#define LIBMPEG2_IVTC_CORE_H

#include <stdint.h>
#include <stddef.h>

typedef struct {
    uint32_t bob_cost;        /* 0..65535 */
    uint32_t repeat_weight;   /* 0..65535, additionally <= 32 at the API */
    uint32_t cadence_cost;     /* 0..65535 */
} ivtc_options_t;

typedef struct {
    unsigned parity;          /* 0 = top/even rows, 1 = bottom/odd rows */
    unsigned w, h;            /* luma full-plane grid dimensions */
    unsigned cw, ch;          /* chroma full-plane grid dimensions */
    const uint8_t * y;
    const uint8_t * cb;
    const uint8_t * cr;
} ivtc_field_t;

/* Per-start-field segment features.  Raw metrics are kept so the DP can
 * apply the option weights. */
typedef struct {
    unsigned legal2;          /* the two fields have opposite parity */
    unsigned legal3;          /* parity sequence is p, 1-p, p */
    unsigned weave3_first;    /* for a 3-field segment: C(first,second) <=
                                 C(second,third), so weave the first pair */
    int64_t c2;               /* C of the 2-field weave */
    int64_t c3a;              /* C of the first-two weave of a 3 segment */
    int64_t c3b;              /* C of the last-two weave */
    int64_t r3;               /* R between field 1 and field 3 */
} ivtc_seg_cost_t;

typedef struct {
    unsigned first;           /* global index of the segment's first field */
    unsigned count;           /* 1, 2 or 3 field times */
    unsigned weave;           /* 0 = bob (count 1); 1 = the pair / first two
                                 of a 3 segment; 2 = last two of a 3 segment */
    int64_t cost;             /* segment cost excluding cadence surcharge */
} ivtc_plan_seg_t;

typedef struct {
    int64_t total_cost;       /* minimum total including cadence */
    unsigned nseg;
    ivtc_plan_seg_t * seg;    /* owned array, freed with ivtc_plan_free */
} ivtc_plan_t;

/* Comb metric C: floor(256 * mean over internal woven-luma rows of
 * |2*y - up - down|).  a and b must have opposite parity. */
int64_t ivtc_metric_C (const ivtc_field_t * a, const ivtc_field_t * b);

/* Repeat metric R: floor(256 * mean |field1 - field3|) over corresponding
 * luma field pixels.  a and c must share parity. */
int64_t ivtc_metric_R (const ivtc_field_t * a, const ivtc_field_t * c);

/* Fill the cost table entry for a segment starting at f0.  f1 is the next
 * field (required), f2 is the third field or NULL when unavailable. */
void ivtc_cost_window (const ivtc_field_t * f0, const ivtc_field_t * f1,
                        const ivtc_field_t * f2, ivtc_seg_cost_t * t);

/* Solve the global segmentation.  Returns 0 on success, -1 on allocation
 * failure.  The plan is always initialised (call ivtc_plan_free). */
int ivtc_plan_solve (const ivtc_seg_cost_t * tab, unsigned n,
                     const ivtc_options_t * o, ivtc_plan_t * out);
void ivtc_plan_free (ivtc_plan_t * p);

/* Render one output picture into three tight planes.  The caller provides
 * buffers of w*h, (w/2)*(h/2), (w/2)*(h/2) bytes respectively; the plane
 * strides are the tight widths. */
void ivtc_render_bob (const ivtc_field_t * f, uint8_t * const planes[3]);
void ivtc_render_weave (const ivtc_field_t * a, const ivtc_field_t * b,
                        uint8_t * const planes[3]);

/* Test/debug high-water mark of pixel bytes held by the production entry's
 * bounded rings/output buffer (not part of the public ABI contract). */
uint64_t mpeg2_ivtc_internal_pixel_peak (void);
void mpeg2_ivtc_internal_pixel_peak_reset (void);

#endif /* LIBMPEG2_IVTC_CORE_H */
