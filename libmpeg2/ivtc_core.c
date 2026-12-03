/*
 * ivtc_core.c - cost model, global segmentation DP and picture rendering.
 *
 * The decision is a global dynamic program over the expanded field stream,
 * not a local comb threshold or fixed frame dropping.  See ivtc_core.h for
 * the contracts.
 */
#include "ivtc_core.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Metrics                                                             */
/* ------------------------------------------------------------------ */

static const uint8_t * woven_row (const ivtc_field_t * a,
                                 const ivtc_field_t * b, unsigned r)
{
    const ivtc_field_t * f = (((r & 1U) == a->parity) ? a : b);
    return f->y + (size_t) (r >> 1) * f->w;
}

int64_t ivtc_metric_C (const ivtc_field_t * a, const ivtc_field_t * b)
{
    const unsigned w = a->w, h = a->h;
    int64_t sum = 0;
    unsigned count = 0;

    /* Internal woven-luma rows only: r = 1 .. h-2. */
    for (unsigned r = 1; r + 1 < h; ++r) {
        const uint8_t * y  = woven_row (a, b, r);
        const uint8_t * up = woven_row (a, b, r - 1);
        const uint8_t * dn = woven_row (a, b, r + 1);
        for (unsigned x = 0; x < w; ++x) {
            int v = 2 * (int) y[x] - (int) up[x] - (int) dn[x];
            if (v < 0) v = -v;
            sum += v;
            ++count;
        }
    }
    return count ? (sum * 256) / (int64_t) count : 0;
}

int64_t ivtc_metric_R (const ivtc_field_t * a, const ivtc_field_t * c)
{
    const unsigned w = a->w;
    const unsigned rows = a->h / 2;
    int64_t sum = 0;

    for (unsigned k = 0; k < rows; ++k) {
        const uint8_t * p = a->y + (size_t) k * w;
        const uint8_t * q = c->y + (size_t) k * w;
        for (unsigned x = 0; x < w; ++x) {
            int v = (int) p[x] - (int) q[x];
            if (v < 0) v = -v;
            sum += v;
        }
    }
    return (rows * w) ? (sum * 256) / (int64_t) (rows * w) : 0;
}

void ivtc_cost_window (const ivtc_field_t * f0, const ivtc_field_t * f1,
                       const ivtc_field_t * f2, ivtc_seg_cost_t * t)
{
    memset (t, 0, sizeof (*t));
    t->legal2 = (f0->parity != f1->parity);
    if (t->legal2)
        t->c2 = ivtc_metric_C (f0, f1);

    if (f2) {
        t->legal3 = (f0->parity == f2->parity && f1->parity != f0->parity);
        if (t->legal3) {
            t->c3a = ivtc_metric_C (f0, f1);
            t->c3b = ivtc_metric_C (f1, f2);
            t->r3 = ivtc_metric_R (f0, f2);
            /* Tie between the two weave attempts favours the first pair. */
            t->weave3_first = (t->c3a <= t->c3b);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Global DP                                                           */
/* ------------------------------------------------------------------ */

#define ST_NONE 0   /* start of stream, or previous segment was a bob */
#define ST_W2   2   /* previous segment was a legal 2-field weave */
#define ST_W3   3   /* previous segment was a legal 3-field weave */
#define NSTATES 4

typedef struct {
    int64_t cost;
    unsigned nseg;
    int prev;          /* flat cell index of the predecessor, -1 at start */
    unsigned k;        /* segment length that enters this cell */
    unsigned reach;
} dp_cell_t;

static unsigned collect_chain (int flat, const dp_cell_t * cells,
                               unsigned * out)
{
    unsigned len = 0;
    int cur = flat;
    while (cur > 0) {              /* cell 0 is the virtual start */
        out[len++] = cells[cur].k;
        cur = cells[cur].prev;
    }
    /* The walk collected segments from last to first; reverse in place. */
    for (unsigned i = 0, j = len - 1; i < j; ++i, --j) {
        unsigned tmp = out[i]; out[i] = out[j]; out[j] = tmp;
    }
    return len;
}

/* Lexicographic tie rule: at the first segment that differs, the larger
 * field count wins.  Sequences have equal length when this is called.
 * Returns 1 if chain A is preferred, -1 if B is, 0 if identical. */
static int lex_prefer (const unsigned * a, unsigned na,
                       const unsigned * b, unsigned nb)
{
    unsigned n = na < nb ? na : nb;
    for (unsigned i = 0; i < n; ++i) {
        if (a[i] != b[i])
            return a[i] > b[i] ? 1 : -1;
    }
    return 0;
}

int ivtc_plan_solve (const ivtc_seg_cost_t * tab, unsigned n,
                     const ivtc_options_t * o, ivtc_plan_t * out)
{
    dp_cell_t * cells = NULL;
    unsigned * ka = NULL, * kb = NULL;
    ivtc_plan_seg_t * segs = NULL;
    unsigned best, nseg, count, i, st, k, pi;
    int rc = -1;

    memset (out, 0, sizeof (*out));
    if (n == 0)
        return 0;

    cells = (dp_cell_t *) calloc ((size_t) (n + 1) * NSTATES, sizeof (*cells));
    ka = (unsigned *) malloc ((size_t) (n + 1) * sizeof (*ka));
    kb = (unsigned *) malloc ((size_t) (n + 1) * sizeof (*kb));
    segs = (ivtc_plan_seg_t *) malloc ((size_t) n * sizeof (*segs));
    if (!cells || !ka || !kb || !segs)
        goto done;

    cells[0].cost = 0;
    cells[0].nseg = 0;
    cells[0].prev = -1;
    cells[0].k = 0;
    cells[0].reach = 1;

    for (i = 0; i < n; ++i) {
        for (st = 0; st < NSTATES; st = (st == 0 ? 2 : st == 2 ? 3 : 4)) {
            int pflat = (int) (i * NSTATES + st);
            dp_cell_t * p = &cells[pflat];
            if (!p->reach)
                continue;

            for (k = 1; k <= 3; ++k) {
                unsigned I = i + k;
                int tflat;
                dp_cell_t * t;
                int64_t seg_cost, cad = 0, cc;
                unsigned ns, cn;

                if (I > n)
                    break;

                if (k == 1) {
                    seg_cost = (int64_t) o->bob_cost;
                    ns = ST_NONE;
                } else if (k == 2) {
                    const ivtc_seg_cost_t * t0 = &tab[i];
                    if (!t0->legal2)
                        continue;
                    seg_cost = 2 * t0->c2;
                    ns = ST_W2;
                    if (st == ST_W2)
                        cad = (int64_t) o->cadence_cost;
                } else {
                    const ivtc_seg_cost_t * t0 = &tab[i];
                    int64_t cmin;
                    if (!t0->legal3)
                        continue;
                    cmin = t0->weave3_first ? t0->c3a : t0->c3b;
                    seg_cost = 3 * cmin
                             + (int64_t) o->repeat_weight * t0->r3;
                    ns = ST_W3;
                    if (st == ST_W3)
                        cad = (int64_t) o->cadence_cost;
                }

                cc = p->cost + seg_cost + cad;
                cn = p->nseg + 1;
                tflat = (int) (I * NSTATES + ns);
                t = &cells[tflat];

                if (t->reach) {
                    int better = 0;
                    if (cc < t->cost) {
                        better = 1;
                    } else if (cc == t->cost) {
                        if (cn < t->nseg) {
                            better = 1;
                        } else if (cn == t->nseg) {
                            unsigned na = collect_chain (pflat, cells, ka);
                            ka[na++] = k;
                            unsigned nb = collect_chain (tflat, cells, kb);
                            if (lex_prefer (ka, na, kb, nb) > 0)
                                better = 1;
                        }
                    }
                    if (!better)
                        continue;
                }

                t->reach = 1;
                t->cost = cc;
                t->nseg = cn;
                t->prev = pflat;
                t->k = k;
            }
        }
    }

    /* Choose the best terminal cadence state with the same tie rules. */
    best = n * NSTATES + ST_NONE;
    {
        static const unsigned terms[3] = { ST_NONE, ST_W2, ST_W3 };
        for (pi = 1; pi < 3; ++pi) {
            unsigned cur = n * NSTATES + terms[pi];
            unsigned b = best;
            if (!cells[cur].reach)
                continue;
            if (!cells[b].reach) {
                best = cur;
                continue;
            }
            if (cells[cur].cost != cells[b].cost) {
                if (cells[cur].cost < cells[b].cost) best = cur;
            } else if (cells[cur].nseg != cells[b].nseg) {
                if (cells[cur].nseg < cells[b].nseg) best = cur;
            } else {
                unsigned na = collect_chain ((int) cur, cells, ka);
                unsigned nb = collect_chain ((int) b, cells, kb);
                if (lex_prefer (ka, na, kb, nb) > 0)
                    best = cur;
            }
        }
    }

    if (!cells[best].reach)
        goto done;

    nseg = cells[best].nseg;
    count = 0;
    {
        int cur = (int) best;
        while (cur > 0) {
            dp_cell_t * c = &cells[cur];
            unsigned dst_i = (unsigned) (cur / NSTATES);
            unsigned first = dst_i - c->k;
            ivtc_plan_seg_t * s = &segs[count++];
            s->first = first;
            s->count = c->k;
            if (c->k == 1) {
                s->weave = 0;
                s->cost = (int64_t) o->bob_cost;
            } else if (c->k == 2) {
                s->weave = 1;
                s->cost = 2 * tab[first].c2;
            } else {
                s->weave = tab[first].weave3_first ? 1 : 2;
                s->cost = 3 * (s->weave == 1 ? tab[first].c3a
                                             : tab[first].c3b)
                        + (int64_t) o->repeat_weight * tab[first].r3;
            }
            cur = c->prev;
        }
    }
    /* Reverse into forward field order. */
    for (i = 0; i < count / 2; ++i) {
        ivtc_plan_seg_t tmp = segs[i];
        segs[i] = segs[count - 1 - i];
        segs[count - 1 - i] = tmp;
    }

    out->total_cost = cells[best].cost;
    out->nseg = nseg;
    out->seg = segs;
    segs = NULL;
    rc = 0;

done:
    free (cells);
    free (ka);
    free (kb);
    free (segs);
    return rc;
}

void ivtc_plan_free (ivtc_plan_t * p)
{
    if (!p)
        return;
    free (p->seg);
    p->seg = NULL;
    p->nseg = 0;
    p->total_cost = 0;
}

/* ------------------------------------------------------------------ */
/* Rendering                                                           */
/* ------------------------------------------------------------------ */

static void plane_geometry (const ivtc_field_t * f, int plane,
                           unsigned * wp, unsigned * hp,
                           const uint8_t ** base)
{
    if (plane == 0) {
        *wp = f->w; *hp = f->h; *base = f->y;
    } else if (plane == 1) {
        *wp = f->cw; *hp = f->ch; *base = f->cb;
    } else {
        *wp = f->cw; *hp = f->ch; *base = f->cr;
    }
}

void ivtc_render_bob (const ivtc_field_t * f, uint8_t * const planes[3])
{
    for (int p = 0; p < 3; ++p) {
        unsigned wp, hp;
        const uint8_t * base;
        uint8_t * out = planes[p];
        plane_geometry (f, p, &wp, &hp, &base);

        for (unsigned r = 0; r < hp; ++r) {
            if ((r & 1U) == f->parity) {
                unsigned k = r >> 1;
                memcpy (out + (size_t) r * wp,
                        base + (size_t) k * wp, wp);
            } else if (r == 0) {
                /* No row above: copy the nearest existing row. */
                memcpy (out, base, wp);
            } else if (r + 1 == hp) {
                /* No row below: copy the nearest existing row. */
                unsigned k = hp / 2 - 1;
                memcpy (out + (size_t) r * wp,
                        base + (size_t) k * wp, wp);
            } else {
                const uint8_t * a = base + (size_t) ((r - 1) >> 1) * wp;
                const uint8_t * b = base + (size_t) ((r + 1) >> 1) * wp;
                uint8_t * o = out + (size_t) r * wp;
                for (unsigned x = 0; x < wp; ++x)
                    o[x] = (uint8_t) (( (unsigned) a[x] + b[x] + 1) >> 1);
            }
        }
    }
}

void ivtc_render_weave (const ivtc_field_t * a, const ivtc_field_t * b,
                        uint8_t * const planes[3])
{
    for (int p = 0; p < 3; ++p) {
        unsigned wp, hp;
        const uint8_t * dummy;
        plane_geometry (a, p, &wp, &hp, &dummy);
        for (unsigned r = 0; r < hp; ++r) {
            const ivtc_field_t * owner =
                (((r & 1U) == a->parity) ? a : b);
            const uint8_t * base = (p == 0) ? owner->y
                                 : (p == 1) ? owner->cb : owner->cr;
            memcpy (planes[p] + (size_t) r * wp,
                    base + (size_t) (r >> 1) * wp, wp);
        }
    }
}
