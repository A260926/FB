/*
 * mpeg2_ivtc.c - offline field-matching entry point.
 *
 * Two passes over the unchanged MPEG-2 ES:
 *   1. analysis: decode in display order, expand fields from display_fbuf,
 *      score every legal 1/2/3-field segment and solve the global DP;
 *   2. replay: decode the original ES again and render the selected
 *      segments into tight callback planes.
 *
 * Only a small ring of compact field images plus one output picture is
 * retained as pixels (well below twelve encoded pictures); the O(fields)
 * state is cost/backtrack metadata.  No whole-film YUV is stored.
 */
#include "config.h"

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "mpeg2.h"
#include "mpeg2ivtc.h"
#include "ivtc_core.h"

#define IVTC_FIELD_TICKS 450450ULL   /* 27 MHz ticks per field at 30000/1001 */
#define IVTC_CHUNK       8192
#define IVTC_RING        4          /* compact all-plane field ring */
#define IVTC_LUMA_RING   3          /* analysis window is at most 3 fields */

/* High-water mark of pixel bytes owned by this entry (test/debug only). */
static uint64_t ivtc_peak_bytes;
static uint64_t ivtc_held_bytes;

uint64_t mpeg2_ivtc_internal_pixel_peak (void)
{
    return ivtc_peak_bytes;
}

void mpeg2_ivtc_internal_pixel_peak_reset (void)
{
    ivtc_peak_bytes = 0;
    ivtc_held_bytes = 0;
}

static void pixel_alloc (size_t n)
{
    ivtc_held_bytes += n;
    if (ivtc_held_bytes > ivtc_peak_bytes)
        ivtc_peak_bytes = ivtc_held_bytes;
}

static void pixel_free (size_t n)
{
    if (ivtc_held_bytes >= n)
        ivtc_held_bytes -= n;
    else
        ivtc_held_bytes = 0;
}

/* ------------------------------------------------------------------ */
/* Decoder walk                                                        */
/* ------------------------------------------------------------------ */

typedef struct {
    unsigned index;          /* global expanded-field number */
    unsigned parity;         /* 0 top/even rows, 1 bottom/odd rows */
    unsigned width, height;  /* encoded frame grid (Y) */
    unsigned cwidth, cheight;/* chroma grid */
    const uint8_t * plane[3];
    unsigned stride[3];      /* source plane row stride in bytes */
} ivtc_walk_field_t;

/* on_field returns 0 to continue; negative aborts the walk and is
 * propagated to mpeg2_ivtc. */
typedef int (* ivtc_field_fn) (void * user, const ivtc_walk_field_t * f);

typedef struct {
    const uint8_t * data;
    size_t size;
    ivtc_field_fn on_field;
    void * user;
    unsigned width, height, cwidth, cheight;
    int have_format;
    int saw_end;
    unsigned field_count;
} ivtc_walk_t;

static int emit_event_fields (ivtc_walk_t * w, const mpeg2_info_t * info)
{
    const mpeg2_picture_t * p = info->display_picture;
    const mpeg2_picture_t * q = info->display_picture_2nd;
    const mpeg2_fbuf_t * fb = info->display_fbuf;
    const mpeg2_sequence_t * s = info->sequence;

    if (!p || !fb || !s)
        return -1;

    w->width = s->picture_width; w->height = s->picture_height;
    w->cwidth = s->chroma_width; w->cheight = s->chroma_height;
    w->have_format = 1;

    /* Output/plane grids follow the coded picture dimensions (the task
     * guarantees 16-multiple sizes, so the 4:2:0 chroma grid is exactly
     * picture_width/2 x picture_height/2 even when the decoder rounds its
     * internal allocation height up for interlaced MB rows). */
    {
        unsigned cw = w->width / 2;
        unsigned ch = w->height / 2;
        if (p->nb_fields >= 2) {
            /* One frame picture: two field times, or three when
             * repeat_first_field makes the first field occupy another slot. */
            unsigned first = (p->flags & PIC_FLAG_TOP_FIELD_FIRST) ? 0U : 1U;
            unsigned par[3] = { first, 1U - first, first };
            unsigned nf = (p->nb_fields >= 3) ? 3U : 2U;
            unsigned j;
            for (j = 0; j < nf; ++j) {
                ivtc_walk_field_t f;
                memset (&f, 0, sizeof f);
                f.index = w->field_count++;
                f.parity = par[j];
                f.width = w->width; f.height = w->height;
                f.cwidth = cw; f.cheight = ch;
                f.plane[0] = fb->buf[0];
                f.plane[1] = fb->buf[1];
                f.plane[2] = fb->buf[2];
                f.stride[0] = s->width;
                f.stride[1] = s->chroma_width;
                f.stride[2] = s->chroma_width;
                { int crc = w->on_field (w->user, &f); if (crc != 0) return crc; }
            }
        } else {
            /* Field picture: this descriptor is one field; display_picture_2nd
             * carries its paired field when the decoder presents a pair. */
            ivtc_walk_field_t f;
            memset (&f, 0, sizeof f);
            f.index = w->field_count++;
            f.parity = (p->flags & PIC_FLAG_TOP_FIELD_FIRST) ? 0U : 1U;
            f.width = w->width; f.height = w->height;
            f.cwidth = cw; f.cheight = ch;
            f.plane[0] = fb->buf[0];
            f.plane[1] = fb->buf[1];
            f.plane[2] = fb->buf[2];
            f.stride[0] = s->width;
            f.stride[1] = s->chroma_width;
            f.stride[2] = s->chroma_width;
            { int crc = w->on_field (w->user, &f); if (crc != 0) return crc; }

            if (q && q->nb_fields == 1) {
                memset (&f, 0, sizeof f);
                f.index = w->field_count++;
                f.parity = (q->flags & PIC_FLAG_TOP_FIELD_FIRST) ? 0U : 1U;
                f.width = w->width; f.height = w->height;
                f.cwidth = cw; f.cheight = ch;
                f.plane[0] = fb->buf[0];
                f.plane[1] = fb->buf[1];
                f.plane[2] = fb->buf[2];
                f.stride[0] = s->width;
                f.stride[1] = s->chroma_width;
                f.stride[2] = s->chroma_width;
                { int crc = w->on_field (w->user, &f); if (crc != 0) return crc; }
            }
        }
    }
    return 0;
}

/* Returns 0 on a complete walk, -1 for a format/truncation/decoder error,
 * -2 if decoder allocation failed, -3 if the field callback aborted. */
static int walk_stream (const uint8_t * data, size_t size,
                        ivtc_field_fn on_field, void * user)
{
    mpeg2dec_t * dec;
    const mpeg2_info_t * info;
    ivtc_walk_t w;
    size_t off = 0;
    int rc = 0;

    memset (&w, 0, sizeof w);
    w.data = data; w.size = size;
    w.on_field = on_field; w.user = user;

    dec = mpeg2_init ();
    if (!dec)
        return -2;
    mpeg2_accel (0);
    info = mpeg2_info (dec);

    for (;;) {
        mpeg2_state_t s = mpeg2_parse (dec);

        if (s == STATE_BUFFER) {
            size_t n = size - off;
            if (n > IVTC_CHUNK)
                n = IVTC_CHUNK;
            if (n == 0)
                break;                  /* all input consumed */
            mpeg2_buffer (dec, (uint8_t *) (data + off),
                          (uint8_t *) (data + off + n));
            off += n;
            continue;
        }

        if (s == STATE_SEQUENCE || s == STATE_SEQUENCE_REPEATED ||
            s == STATE_SEQUENCE_MODIFIED) {
            const mpeg2_sequence_t * q = info->sequence;
            if (!q) { rc = -1; break; }
            if (!(q->flags & SEQ_FLAG_MPEG2) ||
                (q->flags & SEQ_FLAG_PROGRESSIVE_SEQUENCE)) {
                rc = -1; break;         /* not MPEG-2 or progressive */
            }
            if (q->frame_period != 900900U) {
                rc = -1; break;         /* only 30000/1001 is supported */
            }
            if ((q->picture_width & 15U) || (q->picture_height & 15U) ||
                q->picture_width == 0 || q->picture_height == 0) {
                rc = -1; break;         /* dimensions must be 16-multiples */
            }
            if (q->chroma_width != q->width / 2U ||
                q->chroma_height != q->height / 2U) {
                rc = -1; break;         /* only 4:2:0 */
            }
            if (w.have_format &&
                (q->picture_width != w.width ||
                 q->picture_height != w.height ||
                 q->chroma_width != w.cwidth ||
                 q->chroma_height != w.cheight)) {
                rc = -1; break;         /* mid-stream format change */
            }
            continue;
        }

        if (s == STATE_INVALID || s == STATE_INVALID_END) {
            rc = -1; break;
        }

        if ((s == STATE_SLICE || s == STATE_END) && info->display_fbuf) {
            int er = emit_event_fields (&w, info);
            if (er != 0) { rc = er; break; }
            if (s == STATE_END)
                w.saw_end = 1;
        }

        if (s == STATE_END)
            break;
    }

    mpeg2_close (dec);

    if (rc == 0 && !w.saw_end)
        rc = -1;                        /* truncated: no sequence end */
    return rc;
}

/* ------------------------------------------------------------------ */
/* Pass 1: cost table + global plan                                   */
/* ------------------------------------------------------------------ */

typedef struct {
    ivtc_seg_cost_t * tab;
    size_t cap;
    unsigned nfields;
    unsigned width, height;
    uint8_t * luma_ring[IVTC_LUMA_RING];
    unsigned ring_parity[IVTC_LUMA_RING];
    int alloc_failed;
} analysis_t;

static int analysis_field (void * user, const ivtc_walk_field_t * f)
{
    analysis_t * a = (analysis_t *) user;
    unsigned idx = f->index;
    unsigned k, slot;

    if (a->alloc_failed)
        return -2;
    if (idx >= a->nfields)
        a->nfields = idx + 1;
    if (a->tab == NULL) {
        a->width = f->width;
        a->height = f->height;
    }
    if (idx >= a->cap) {
        size_t nc = a->cap ? a->cap * 2 : 64;
        ivtc_seg_cost_t * nt = (ivtc_seg_cost_t *)
            realloc (a->tab, nc * sizeof (*nt));
        if (!nt) { a->alloc_failed = 1; return -2; }
        a->tab = nt;
        memset (a->tab + a->cap, 0, (nc - a->cap) * sizeof (*nt));
        a->cap = nc;
    }

    /* Lazily allocate the compact luma ring (three field images). */
    for (slot = 0; slot < IVTC_LUMA_RING; ++slot) {
        if (!a->luma_ring[slot]) {
            size_t bytes = (size_t) (f->height / 2) * f->width;
            a->luma_ring[slot] = (uint8_t *) malloc (bytes);
            if (!a->luma_ring[slot]) { a->alloc_failed = 1; return -2; }
            pixel_alloc (bytes);
        }
    }

    slot = idx % IVTC_LUMA_RING;
    a->ring_parity[slot] = f->parity;
    for (k = 0; k < f->height / 2; ++k) {
        const uint8_t * src = f->plane[0]
            + (size_t) (2 * k + f->parity) * f->stride[0];
        memcpy (a->luma_ring[slot] + (size_t) k * f->width, src, f->width);
    }

    /* 3-field window starting at idx-2 (all three fields available). */
    if (idx >= 2) {
        unsigned i0 = idx - 2;
        unsigned s0 = i0 % IVTC_LUMA_RING;
        unsigned s1 = (i0 + 1) % IVTC_LUMA_RING;
        unsigned s2 = idx % IVTC_LUMA_RING;
        ivtc_field_t v0, v1, v2;
        memset (&v0, 0, sizeof v0); memset (&v1, 0, sizeof v1);
        memset (&v2, 0, sizeof v2);
        v0.parity = a->ring_parity[s0]; v0.w = f->width; v0.h = f->height;
        v0.y = a->luma_ring[s0];
        v1.parity = a->ring_parity[s1]; v1.w = f->width; v1.h = f->height;
        v1.y = a->luma_ring[s1];
        v2.parity = a->ring_parity[s2]; v2.w = f->width; v2.h = f->height;
        v2.y = a->luma_ring[s2];
        ivtc_cost_window (&v0, &v1, &v2, &a->tab[i0]);
    }

    /* 2-field window starting at idx-1 (its 3-field window is filled when
     * the third field arrives). */
    if (idx >= 1) {
        unsigned i0 = idx - 1;
        unsigned s0 = i0 % IVTC_LUMA_RING;
        unsigned s1 = idx % IVTC_LUMA_RING;
        ivtc_field_t v0, v1;
        memset (&v0, 0, sizeof v0); memset (&v1, 0, sizeof v1);
        v0.parity = a->ring_parity[s0]; v0.w = f->width; v0.h = f->height;
        v0.y = a->luma_ring[s0];
        v1.parity = a->ring_parity[s1]; v1.w = f->width; v1.h = f->height;
        v1.y = a->luma_ring[s1];
        ivtc_cost_window (&v0, &v1, NULL, &a->tab[i0]);
    }

    return 0;
}

static void analysis_free (analysis_t * a)
{
    unsigned i;
    for (i = 0; i < IVTC_LUMA_RING; ++i) {
        if (a->luma_ring[i]) {
            size_t bytes = (size_t) (a->height / 2) * a->width;
            pixel_free (bytes);
            free (a->luma_ring[i]);
            a->luma_ring[i] = NULL;
        }
    }
    free (a->tab);
    a->tab = NULL;
}

/* ------------------------------------------------------------------ */
/* Pass 2: replay and emit                                             */
/* ------------------------------------------------------------------ */

typedef struct {
    const ivtc_plan_t * plan;
    mpeg2_ivtc_emit_fn emit;
    void * emit_arg;
    unsigned width, height, cwidth, cheight;
    uint8_t * ring[IVTC_RING][3];
    size_t ring_bytes[IVTC_RING][3];
    ivtc_field_t view[IVTC_RING];
    unsigned ring_parity[IVTC_RING];
    uint8_t * out[3];
    size_t out_bytes[3];
    unsigned next_seg;
    int emit_rc;
    int alloc_failed;
} replay_t;

static int replay_field (void * user, const ivtc_walk_field_t * f)
{
    replay_t * r = (replay_t *) user;
    unsigned idx = f->index;
    unsigned slot = idx % IVTC_RING;
    unsigned p, k;

    if (r->alloc_failed)
        return -2;

    if (r->width == 0) {
        size_t yb = (size_t) (f->height / 2) * f->width;
        size_t cb = (size_t) (f->cheight / 2) * f->cwidth;
        r->width = f->width; r->height = f->height;
        r->cwidth = f->cwidth; r->cheight = f->cheight;
        r->out_bytes[0] = (size_t) f->width * f->height;
        r->out_bytes[1] = (size_t) f->cwidth * f->cheight;
        r->out_bytes[2] = r->out_bytes[1];

        for (unsigned s = 0; s < IVTC_RING; ++s) {
            r->ring_bytes[s][0] = yb;
            r->ring_bytes[s][1] = cb;
            r->ring_bytes[s][2] = cb;
            for (p = 0; p < 3; ++p) {
                r->ring[s][p] = (uint8_t *) malloc (r->ring_bytes[s][p]);
                if (!r->ring[s][p]) { r->alloc_failed = 1; return -2; }
                pixel_alloc (r->ring_bytes[s][p]);
            }
        }
        for (p = 0; p < 3; ++p) {
            r->out[p] = (uint8_t *) malloc (r->out_bytes[p]);
            if (!r->out[p]) { r->alloc_failed = 1; return -2; }
            pixel_alloc (r->out_bytes[p]);
        }
    }

    /* Copy the field's parity rows (all planes) into the compact ring. */
    for (p = 0; p < 3; ++p) {
        unsigned wp = (p == 0) ? f->width : f->cwidth;
        unsigned hp = (p == 0) ? f->height / 2 : f->cheight / 2;
        unsigned stride = f->stride[p];
        for (k = 0; k < hp; ++k) {
            const uint8_t * src = f->plane[p]
                + (size_t) (2 * k + f->parity) * stride;
            memcpy (r->ring[slot][p] + (size_t) k * wp, src, wp);
        }
    }
    r->ring_parity[slot] = f->parity;
    r->view[slot].parity = f->parity;
    r->view[slot].w = f->width; r->view[slot].h = f->height;
    r->view[slot].cw = f->cwidth; r->view[slot].ch = f->cheight;
    r->view[slot].y = r->ring[slot][0];
    r->view[slot].cb = r->ring[slot][1];
    r->view[slot].cr = r->ring[slot][2];

    /* Emit every selected segment whose last field has now arrived. */
    while (r->next_seg < r->plan->nseg) {
        const ivtc_plan_seg_t * s = &r->plan->seg[r->next_seg];
        unsigned end = s->first + s->count - 1;
        uint8_t * planes[3];
        mpeg2_ivtc_frame_t fr;
        int rc;

        if (idx < end)
            break;

        planes[0] = r->out[0];
        planes[1] = r->out[1];
        planes[2] = r->out[2];

        if (s->count == 1) {
            ivtc_render_bob (&r->view[s->first % IVTC_RING], planes);
        } else if (s->count == 2) {
            ivtc_render_weave (&r->view[s->first % IVTC_RING],
                               &r->view[(s->first + 1) % IVTC_RING], planes);
        } else if (s->weave == 1) {
            ivtc_render_weave (&r->view[s->first % IVTC_RING],
                               &r->view[(s->first + 1) % IVTC_RING], planes);
        } else {
            ivtc_render_weave (&r->view[(s->first + 1) % IVTC_RING],
                               &r->view[(s->first + 2) % IVTC_RING], planes);
        }

        memset (&fr, 0, sizeof fr);
        fr.planes[0] = r->out[0];
        fr.planes[1] = r->out[1];
        fr.planes[2] = r->out[2];
        fr.width = r->width;
        fr.height = r->height;
        fr.first_field = s->first;
        fr.field_count = s->count;
        fr.start27 = (uint64_t) s->first * IVTC_FIELD_TICKS;
        fr.end27 = (uint64_t) (s->first + s->count) * IVTC_FIELD_TICKS;

        rc = r->emit (r->emit_arg, &fr);
        if (rc != 0) {
            r->emit_rc = rc;
            return -3;
        }
        ++r->next_seg;
    }
    return 0;
}

static void replay_free (replay_t * r)
{
    unsigned s, p;
    for (s = 0; s < IVTC_RING; ++s) {
        for (p = 0; p < 3; ++p) {
            if (r->ring[s][p]) {
                pixel_free (r->ring_bytes[s][p]);
                free (r->ring[s][p]);
                r->ring[s][p] = NULL;
            }
        }
    }
    for (p = 0; p < 3; ++p) {
        if (r->out[p]) {
            pixel_free (r->out_bytes[p]);
            free (r->out[p]);
            r->out[p] = NULL;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Public entry                                                        */
/* ------------------------------------------------------------------ */

int mpeg2_ivtc (const uint8_t * data, size_t size,
                const mpeg2_ivtc_options_t * options,
                mpeg2_ivtc_emit_fn emit, void * arg)
{
    analysis_t an;
    ivtc_plan_t plan;
    replay_t rp;
    ivtc_options_t core_opt;
    int rc;

    /* Empty stream: success, no callback. */
    if (size == 0)
        return 0;

    /* Non-empty stream requires all three of data/options/callback. */
    if (data == NULL || options == NULL || emit == NULL)
        return -1;

    if (options->bob_cost > 65535U ||
        options->cadence_cost > 65535U ||
        options->repeat_weight > 65535U ||
        options->repeat_weight > 32U)
        return -1;

    core_opt.bob_cost = options->bob_cost;
    core_opt.repeat_weight = options->repeat_weight;
    core_opt.cadence_cost = options->cadence_cost;

    /* Pass 1: analyse and plan.  Every format/truncation/parameter problem
     * is resolved here, before any callback can be delivered. */
    memset (&an, 0, sizeof an);
    rc = walk_stream (data, size, analysis_field, &an);
    if (rc == -2) {
        analysis_free (&an);
        return -2;
    }
    if (rc != 0 || an.nfields == 0) {
        analysis_free (&an);
        return -1;
    }

    if (ivtc_plan_solve (an.tab, an.nfields, &core_opt, &plan) != 0) {
        analysis_free (&an);
        return -2;
    }
    analysis_free (&an);

    /* The DP must produce a contiguous partition of the field stream. */
    {
        unsigned expect = 0, si;
        int ordered = 1;
        for (si = 0; si < plan.nseg; ++si) {
            if (plan.seg[si].first != expect ||
                plan.seg[si].count < 1 || plan.seg[si].count > 3) {
                ordered = 0;
                break;
            }
            expect += plan.seg[si].count;
        }
        if (!ordered || expect != an.nfields) {
            ivtc_plan_free (&plan);
            return -1;
        }
    }

    /* Pass 2: replay the original bytes and deliver selected frames. */
    memset (&rp, 0, sizeof rp);
    rp.plan = &plan;
    rp.emit = emit;
    rp.emit_arg = arg;
    rc = walk_stream (data, size, replay_field, &rp);
    replay_free (&rp);
    {
        unsigned planned = plan.nseg;
        ivtc_plan_free (&plan);

        if (rc == -3)
            return -3;           /* callback rejected; earlier frames stand */
        if (rc == -2)
            return -2;
        if (rc != 0 || rp.next_seg != planned)
            return -1;
    }
    return 0;
}
