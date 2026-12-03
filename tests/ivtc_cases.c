/*
 * ivtc_cases.c - offline IVTC verification suite (no main).
 *
 * Registered groups (see task_support/check.h and task_support/driver.c):
 *   matching : small synthetic field sequences, independent exhaustive
 *              enumeration of every legal segmentation, cross-checked
 *              against the shared DP for global cost, tie rules and pixels;
 *              includes a concrete greedy-longest-first wrong-phase example.
 *   cadence  : hand-computed cadence_cost state transitions and tie breaks.
 *   replay   : real MPEG-2 ES through the public mpeg2_ivtc entry
 *              (B-reorder, TFF/BFF, RFF, paired field pictures, cadence
 *              switching), full Y/Cb/Cr comparison against an independent
 *              decoder+brute-force oracle, timing, replay identity, pixel
 *              peak and the API error contract.
 */
#include "../task_support/check.h"

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mpeg2.h"
#include "mpeg2ivtc.h"
#include "../libmpeg2/ivtc_core.h"

/* ================================================================== */
/* Generic helpers                                                     */
/* ================================================================== */

static uint8_t * tc_read_file (const char * path, size_t * out_n)
{
    FILE * f = fopen (path, "rb");
    long n;
    uint8_t * buf;
    if (!f) { fprintf (stderr, "TC cannot open %s\n", path); return NULL; }
    if (fseek (f, 0, SEEK_END) != 0 || (n = ftell (f)) < 0) {
        fclose (f); return NULL;
    }
    rewind (f);
    buf = (uint8_t *) malloc ((size_t) n ? (size_t) n : 1);
    if (!buf) { fclose (f); return NULL; }
    if ((size_t) fread (buf, 1, (size_t) n, f) != (size_t) n) {
        free (buf); fclose (f); return NULL;
    }
    fclose (f);
    *out_n = (size_t) n;
    return buf;
}

#define TC_MAX_FRAMES 128
typedef struct {
    mpeg2_ivtc_frame_t meta[TC_MAX_FRAMES];
    uint8_t * pix[TC_MAX_FRAMES][3];
    size_t    pixn[TC_MAX_FRAMES][3];
    unsigned n;
} tc_collector;

static int tc_collect_cb (void * v, const mpeg2_ivtc_frame_t * f)
{
    tc_collector * c = (tc_collector *) v;
    unsigned i, p;
    if (!f || c->n >= TC_MAX_FRAMES)
        return -1;
    i = c->n++;
    c->meta[i] = *f;
    for (p = 0; p < 3; ++p) {
        size_t count = (p == 0)
            ? (size_t) f->width * f->height
            : (size_t) f->width * f->height / 4;
        c->pixn[i][p] = count;
        c->pix[i][p] = (uint8_t *) malloc (count);
        if (!c->pix[i][p])
            return -1;
        memcpy (c->pix[i][p], f->planes[p], count);
    }
    return 0;
}

static void tc_collector_free (tc_collector * c)
{
    unsigned i, p;
    for (i = 0; i < c->n; ++i)
        for (p = 0; p < 3; ++p) {
            free (c->pix[i][p]);
            c->pix[i][p] = NULL;
        }
    c->n = 0;
}

typedef struct { unsigned accept; unsigned seen; } tc_fail_cb;
static int tc_fail_emit (void * v, const mpeg2_ivtc_frame_t * f)
{
    tc_fail_cb * s = (tc_fail_cb *) v;
    (void) f;
    if (s->seen < s->accept) { ++s->seen; return 0; }
    return -1;
}

/* ================================================================== */
/* Independent oracle: fields, metrics, brute force, renderer, decode  */
/* ================================================================== */

typedef struct {
    unsigned parity, w, h, cw, ch;
    uint8_t * y, * cb, * cr;
} tc_field;

typedef struct {
    int64_t c2, c3a, c3b, r3;
    unsigned legal2, legal3, w3first;
} tc_seg;

typedef struct {
    unsigned ks[64];
    unsigned n;
    int64_t cost;
} tc_sol;

typedef struct {
    uint32_t bob, rw, cad;
} tc_opt;

static unsigned tc_wov (const tc_field * a, const tc_field * b,
                        unsigned r, unsigned x)
{
    const tc_field * f = (((r & 1U) == a->parity) ? a : b);
    return f->y[(size_t) (r >> 1) * f->w + x];
}

static int64_t tc_C (const tc_field * a, const tc_field * b)
{
    unsigned w = a->w, h = a->h, r, x, cnt = 0;
    int64_t sum = 0;
    for (r = 1; r + 1 < h; ++r)
        for (x = 0; x < w; ++x) {
            int v = 2 * (int) tc_wov (a, b, r, x)
                  - (int) tc_wov (a, b, r - 1, x)
                  - (int) tc_wov (a, b, r + 1, x);
            if (v < 0) v = -v;
            sum += v; ++cnt;
        }
    return cnt ? (sum * 256) / (int64_t) cnt : 0;
}

static int64_t tc_R (const tc_field * a, const tc_field * c)
{
    unsigned w = a->w, rows = a->h / 2, k, x, cnt = 0;
    int64_t sum = 0;
    for (k = 0; k < rows; ++k)
        for (x = 0; x < w; ++x) {
            int v = (int) a->y[(size_t) k * w + x]
                  - (int) c->y[(size_t) k * w + x];
            if (v < 0) v = -v;
            sum += v; ++cnt;
        }
    return cnt ? (sum * 256) / (int64_t) cnt : 0;
}

static void tc_build_tab (const tc_field * F, unsigned n, tc_seg * tab)
{
    unsigned i;
    memset (tab, 0, sizeof (tc_seg) * n);
    for (i = 0; i < n; ++i) {
        if (i + 1 < n && F[i].parity != F[i + 1].parity) {
            tab[i].legal2 = 1;
            tab[i].c2 = tc_C (&F[i], &F[i + 1]);
        }
        if (i + 2 < n && F[i].parity == F[i + 2].parity &&
            F[i + 1].parity != F[i].parity) {
            tab[i].legal3 = 1;
            tab[i].c3a = tc_C (&F[i], &F[i + 1]);
            tab[i].c3b = tc_C (&F[i + 1], &F[i + 2]);
            tab[i].r3 = tc_R (&F[i], &F[i + 2]);
            tab[i].w3first = (tab[i].c3a <= tab[i].c3b);
        }
    }
}

static int tc_sol_better (const tc_sol * c, const tc_sol * b)
{
    unsigned i;
    if (c->cost != b->cost) return c->cost < b->cost;
    if (c->n != b->n) return c->n < b->n;
    for (i = 0; i < c->n && i < b->n; ++i)
        if (c->ks[i] != b->ks[i])
            return c->ks[i] > b->ks[i];
    return 0;
}

static void tc_enum_rec (const tc_seg * tab, unsigned n, const tc_opt * o,
                         unsigned pos, unsigned last,
                         unsigned * ks, unsigned nk, int64_t cost,
                         tc_sol * best)
{
    unsigned k;
    if (pos == n) {
        tc_sol cand;
        memcpy (cand.ks, ks, nk * sizeof *ks);
        cand.n = nk; cand.cost = cost;
        if (best->n == 0 || tc_sol_better (&cand, best))
            *best = cand;
        return;
    }
    for (k = 1; k <= 3 && pos + k <= n; ++k) {
        int64_t add = 0;
        unsigned nlast = 0;
        if (k == 1) {
            add = (int64_t) o->bob;
            nlast = 0;
        } else if (k == 2) {
            if (!tab[pos].legal2) continue;
            add = 2 * tab[pos].c2;
            if (last == 2) add += (int64_t) o->cad;
            nlast = 2;
        } else {
            int64_t cmin;
            if (!tab[pos].legal3) continue;
            cmin = tab[pos].w3first ? tab[pos].c3a : tab[pos].c3b;
            add = 3 * cmin + (int64_t) o->rw * tab[pos].r3;
            if (last == 3) add += (int64_t) o->cad;
            nlast = 3;
        }
        ks[nk] = k;
        tc_enum_rec (tab, n, o, pos + k, nlast, ks, nk + 1, cost + add, best);
    }
}

static void tc_brute (const tc_seg * tab, unsigned n, const tc_opt * o,
                      tc_sol * best)
{
    unsigned ks[64];
    memset (best, 0, sizeof *best);
    tc_enum_rec (tab, n, o, 0, 0, ks, 0, 0, best);
}

static void tc_render_bob (const tc_field * f, uint8_t * yp, uint8_t * cp[2])
{
    int p;
    for (p = 0; p < 3; ++p) {
        unsigned wp = p == 0 ? f->w : f->cw;
        unsigned hp = p == 0 ? f->h : f->ch;
        const uint8_t * base = p == 0 ? f->y : p == 1 ? f->cb : f->cr;
        uint8_t * out = p == 0 ? yp : cp[p - 1];
        unsigned r;
        for (r = 0; r < hp; ++r) {
            if ((r & 1U) == f->parity) {
                memcpy (out + (size_t) r * wp,
                        base + (size_t) (r >> 1) * wp, wp);
            } else if (r == 0) {
                memcpy (out, base, wp);
            } else if (r + 1 == hp) {
                memcpy (out + (size_t) r * wp,
                        base + (size_t) (hp / 2 - 1) * wp, wp);
            } else {
                const uint8_t * a = base + (size_t) ((r - 1) >> 1) * wp;
                const uint8_t * b = base + (size_t) ((r + 1) >> 1) * wp;
                uint8_t * o = out + (size_t) r * wp;
                unsigned x;
                for (x = 0; x < wp; ++x)
                    o[x] = (uint8_t) (((unsigned) a[x] + b[x] + 1) >> 1);
            }
        }
    }
}

static void tc_render_weave (const tc_field * a, const tc_field * b,
                             uint8_t * yp, uint8_t * cp[2])
{
    int p;
    for (p = 0; p < 3; ++p) {
        unsigned wp = p == 0 ? a->w : a->cw;
        unsigned hp = p == 0 ? a->h : a->ch;
        uint8_t * out = p == 0 ? yp : cp[p - 1];
        unsigned r;
        for (r = 0; r < hp; ++r) {
            const tc_field * o = (((r & 1U) == a->parity) ? a : b);
            const uint8_t * base = p == 0 ? o->y : p == 1 ? o->cb : o->cr;
            memcpy (out + (size_t) r * wp,
                    base + (size_t) (r >> 1) * wp, wp);
        }
    }
}

typedef struct {
    tc_field * f;
    unsigned n, cap;
    unsigned w, h, cw, ch;
} tc_oracle_stream;

static int tc_oracle_add (tc_oracle_stream * os, unsigned parity,
                          unsigned w, unsigned h, unsigned cw, unsigned ch,
                          const uint8_t * const planes[3],
                          const unsigned stride[3])
{
    tc_field * f;
    unsigned k;
    if (os->n >= os->cap) {
        unsigned nc = os->cap ? os->cap * 2 : 16;
        tc_field * nf = (tc_field *) realloc (os->f, nc * sizeof *nf);
        if (!nf) return -1;
        os->f = nf; os->cap = nc;
    }
    f = &os->f[os->n++];
    memset (f, 0, sizeof *f);
    f->parity = parity; f->w = w; f->h = h; f->cw = cw; f->ch = ch;
    f->y = (uint8_t *) malloc ((size_t) (h / 2) * w);
    f->cb = (uint8_t *) malloc ((size_t) (ch / 2) * cw);
    f->cr = (uint8_t *) malloc ((size_t) (ch / 2) * cw);
    if (!f->y || !f->cb || !f->cr) return -1;
    for (k = 0; k < h / 2; ++k)
        memcpy (f->y + (size_t) k * w,
                planes[0] + (size_t) (2 * k + parity) * stride[0], w);
    for (k = 0; k < ch / 2; ++k) {
        memcpy (f->cb + (size_t) k * cw,
                planes[1] + (size_t) (2 * k + parity) * stride[1], cw);
        memcpy (f->cr + (size_t) k * cw,
                planes[2] + (size_t) (2 * k + parity) * stride[2], cw);
    }
    return 0;
}

static int tc_oracle_decode (const char * path, tc_oracle_stream * os)
{
    size_t size, off = 0;
    uint8_t * data = tc_read_file (path, &size);
    mpeg2dec_t * dec;
    const mpeg2_info_t * info;
    if (!data) return -1;
    memset (os, 0, sizeof *os);
    dec = mpeg2_init ();
    if (!dec) { free (data); return -1; }
    mpeg2_accel (0);
    info = mpeg2_info (dec);

    for (;;) {
        mpeg2_state_t s = mpeg2_parse (dec);
        if (s == STATE_BUFFER) {
            size_t n = size - off;
            if (n > 8192) n = 8192;
            if (!n) break;
            mpeg2_buffer (dec, data + off, data + off + n);
            off += n;
            continue;
        }
        if (s == STATE_INVALID || s == STATE_INVALID_END) { mpeg2_close (dec); free (data); return -1; }
        if ((s == STATE_SLICE || s == STATE_END) && info->display_fbuf) {
            const mpeg2_picture_t * p = info->display_picture;
            const mpeg2_picture_t * q = info->display_picture_2nd;
            const mpeg2_fbuf_t * fb = info->display_fbuf;
            const mpeg2_sequence_t * sq = info->sequence;
            const uint8_t * planes[3] = { fb->buf[0], fb->buf[1], fb->buf[2] };
            unsigned stride[3] = { sq->width, sq->chroma_width, sq->chroma_width };
            unsigned w = sq->picture_width, h = sq->picture_height;
            unsigned cw = w / 2, ch = h / 2;
            os->w = w; os->h = h; os->cw = cw; os->ch = ch;
            if (p->nb_fields >= 2) {
                unsigned first = (p->flags & PIC_FLAG_TOP_FIELD_FIRST) ? 0U : 1U;
                unsigned par[3] = { first, 1U - first, first };
                unsigned nf = p->nb_fields >= 3 ? 3U : 2U;
                unsigned j;
                for (j = 0; j < nf; ++j)
                    if (tc_oracle_add (os, par[j], w, h, cw, ch, planes, stride)) {
                        mpeg2_close (dec); free (data); return -2;
                    }
            } else {
                unsigned pp = (p->flags & PIC_FLAG_TOP_FIELD_FIRST) ? 0U : 1U;
                if (tc_oracle_add (os, pp, w, h, cw, ch, planes, stride)) {
                    mpeg2_close (dec); free (data); return -2;
                }
                if (q && q->nb_fields == 1) {
                    unsigned qp = (q->flags & PIC_FLAG_TOP_FIELD_FIRST) ? 0U : 1U;
                    if (tc_oracle_add (os, qp, w, h, cw, ch, planes, stride)) {
                        mpeg2_close (dec); free (data); return -2;
                    }
                }
            }
        }
        if (s == STATE_END) break;
    }
    mpeg2_close (dec);
    free (data);
    return 0;
}

static void tc_oracle_free (tc_oracle_stream * os)
{
    unsigned i;
    for (i = 0; i < os->n; ++i) { free (os->f[i].y); free (os->f[i].cb); free (os->f[i].cr); }
    free (os->f);
    memset (os, 0, sizeof *os);
}

static void tc_solution_render (const tc_field * F, const tc_seg * tab,
                               const tc_sol * sol, unsigned fi,
                               uint8_t * yp, uint8_t * cp[2])
{
    unsigned start = 0, j;
    for (j = 0; j < fi; ++j) start += sol->ks[j];
    unsigned k = sol->ks[fi];
    if (k == 1) {
        tc_render_bob (&F[start], yp, cp);
    } else if (k == 2) {
        tc_render_weave (&F[start], &F[start + 1], yp, cp);
    } else {
        if (tab[start].w3first)
            tc_render_weave (&F[start], &F[start + 1], yp, cp);
        else
            tc_render_weave (&F[start + 1], &F[start + 2], yp, cp);
    }
}

/* ================================================================== */
/* MATCHING group                                                      */
/* ================================================================== */

static uint32_t tc_rng_state = 0x12345678U;
static uint32_t tc_rng (void)
{
    uint32_t x = tc_rng_state;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    tc_rng_state = x;
    return x;
}

static void tc_make_field (tc_field * f, ivtc_field_t * v, unsigned parity,
                           unsigned w, unsigned h, int mode)
{
    unsigned cw = w / 2, ch = h / 2, k, x;
    memset (f, 0, sizeof *f);
    f->parity = parity; f->w = w; f->h = h; f->cw = cw; f->ch = ch;
    f->y = (uint8_t *) malloc ((size_t) (h / 2) * w);
    f->cb = (uint8_t *) malloc ((size_t) (ch / 2) * cw);
    f->cr = (uint8_t *) malloc ((size_t) (ch / 2) * cw);
    for (k = 0; k < h / 2; ++k)
        for (x = 0; x < w; ++x) {
            if (mode == 0)
                f->y[(size_t) k * w + x] = (uint8_t) (tc_rng () >> 24);
            else if (mode == 1)
                f->y[(size_t) k * w + x] = (uint8_t) (30 + 12 * k + (x & 7));
            else
                f->y[(size_t) k * w + x] = (uint8_t) (60 + 20 * parity + (k & 3));
        }
    for (k = 0; k < ch / 2; ++k)
        for (x = 0; x < cw; ++x) {
            f->cb[(size_t) k * cw + x] = (uint8_t) (100 + (tc_rng () >> 28));
            f->cr[(size_t) k * cw + x] = (uint8_t) (150 - (tc_rng () >> 28));
        }
    memset (v, 0, sizeof *v);
    v->parity = parity; v->w = w; v->h = h; v->cw = cw; v->ch = ch;
    v->y = f->y; v->cb = f->cb; v->cr = f->cr;
}

static void tc_free_fields (tc_field * F, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; ++i) { free (F[i].y); free (F[i].cb); free (F[i].cr); }
}

/* Returns 0 on full agreement; TASK_CHECK failures return 1 via the macro. */
static int tc_check_plan_vs_brute (const tc_field * F, const ivtc_field_t * V,
                                   unsigned n, const tc_opt * o)
{
    tc_seg * tab = (tc_seg *) calloc (n ? n : 1, sizeof *tab);
    ivtc_seg_cost_t * ctab = (ivtc_seg_cost_t *) calloc (n ? n : 1, sizeof *ctab);
    tc_sol best;
    ivtc_options_t co = { o->bob, o->rw, o->cad };
    ivtc_plan_t plan;
    unsigned i, fi, p;

    tc_build_tab (F, n, tab);
    for (i = 0; i < n; ++i) {
        if (i + 2 < n)
            ivtc_cost_window (&V[i], &V[i + 1], &V[i + 2], &ctab[i]);
        else if (i + 1 < n)
            ivtc_cost_window (&V[i], &V[i + 1], NULL, &ctab[i]);
    }
    tc_brute (tab, n, o, &best);
    if (ivtc_plan_solve (ctab, n, &co, &plan) != 0) {
        fprintf (stderr, "core solve failed\n");
        free (tab); free (ctab);
        return 1;
    }

    TASK_CHECK (plan.nseg == best.n);
    TASK_CHECK (plan.total_cost == best.cost);
    {
        unsigned start = 0;
        for (fi = 0; fi < best.n; ++fi) {
            unsigned k = best.ks[fi];
            const ivtc_plan_seg_t * ps = &plan.seg[fi];
            TASK_CHECK (ps->first == start && ps->count == k);
            if (k == 3)
                TASK_CHECK (ps->weave == (tab[start].w3first ? 1U : 2U));
            else if (k == 2)
                TASK_CHECK (ps->weave == 1);
            else
                TASK_CHECK (ps->weave == 0);
            start += k;
        }
    }

    for (fi = 0; fi < best.n; ++fi) {
        unsigned W = F[0].w, H = F[0].h, CW = F[0].cw, CH = F[0].ch;
        uint8_t * cy[3], * oy[3];
        uint8_t * cp[2], * op[2];
        size_t sz[3] = { (size_t) W * H, (size_t) CW * CH, (size_t) CW * CH };
        uint8_t * cplanes[3];
        unsigned start = 0, j;
        for (j = 0; j < fi; ++j) start += best.ks[j];
        for (p = 0; p < 3; ++p) {
            cy[p] = (uint8_t *) malloc (sz[p]);
            oy[p] = (uint8_t *) malloc (sz[p]);
            if (!cy[p] || !oy[p]) return 2;
            cplanes[p] = cy[p];
        }
        cp[0] = cy[1]; cp[1] = cy[2];
        op[0] = oy[1]; op[1] = oy[2];

        const ivtc_plan_seg_t * ps = &plan.seg[fi];
        if (ps->count == 1)
            ivtc_render_bob (&V[ps->first], cplanes);
        else if (ps->count == 2)
            ivtc_render_weave (&V[ps->first], &V[ps->first + 1], cplanes);
        else if (ps->weave == 1)
            ivtc_render_weave (&V[ps->first], &V[ps->first + 1], cplanes);
        else
            ivtc_render_weave (&V[ps->first + 1], &V[ps->first + 2], cplanes);
        tc_solution_render (F, tab, &best, fi, oy[0], op);

        for (p = 0; p < 3; ++p)
            TASK_CHECK (memcmp (cy[p], oy[p], sz[p]) == 0);

        for (p = 0; p < 3; ++p) { free (cy[p]); free (oy[p]); }
    }

    ivtc_plan_free (&plan);
    free (tab); free (ctab);
    return 0;
}

static int case_matching_exhaustive (void)
{
    static const unsigned pats[][12] = {
        {0,1,0,1,0,1,0,1,0,1,0,1},
        {1,0,1,0,1,0,1,0,1,0,1,0},
        {0,1,0,0,1,0,1,0,0,1,0,1},
        {0,0,0,0,0,0,0,0,0,0,0,0},
        {0,1,0,1,0,0,1,0,1,0,1,0},
    };
    static const tc_opt opts[] = {
        {16384, 4, 4096},
        {0, 4, 4096},
        {100, 32, 7},
        {65535, 32, 65535},
        {1, 0, 0},
    };
    unsigned pi, oi, n, mode, i;
    tc_field F[14];
    ivtc_field_t V[14];

    tc_rng_state = 0xABCDEF01U;
    for (pi = 0; pi < sizeof pats / sizeof pats[0]; ++pi) {
        for (n = 1; n <= 9; ++n) {
            for (mode = 0; mode < 3; ++mode) {
                for (i = 0; i < n; ++i)
                    tc_make_field (&F[i], &V[i], pats[pi][i], 16, 16, (int) mode);
                for (oi = 0; oi < sizeof opts / sizeof opts[0]; ++oi) {
                    if (tc_check_plan_vs_brute (F, V, n, &opts[oi]) != 0) {
                        tc_free_fields (F, n);
                        return 1;
                    }
                }
                tc_free_fields (F, n);
            }
        }
    }
    for (n = 10; n <= 14; ++n) {
        for (i = 0; i < n; ++i)
            tc_make_field (&F[i], &V[i], i & 1U, 32, 32, 0);
        if (tc_check_plan_vs_brute (F, V, n, &opts[0]) != 0) { tc_free_fields (F, n); return 1; }
        if (tc_check_plan_vs_brute (F, V, n, &opts[2]) != 0) { tc_free_fields (F, n); return 1; }
        tc_free_fields (F, n);
    }
    printf("MATCHING_EXHAUSTIVE patterns=5 n=1..9 modes=3 options=5 plus geometry n=10..14\n");
    return 0;
}

/* Concrete greedy-longest-first wrong-phase example.
 * Four constant fields, alternating parity, C=R=0, options
 * {bob=16384, repeat=4, cadence=4096}:
 *   greedy longest-first takes [3] then bob [1] -> cost 16384;
 *   global optimum is [2,2] with one cadence surcharge -> cost 4096. */
static int case_matching_greedy_phase (void)
{
    tc_field F[4];
    ivtc_field_t V[4];
    tc_seg tab[4];
    tc_sol best;
    tc_opt o = { 16384, 4, 4096 };
    ivtc_options_t co = { 16384, 4, 4096 };
    ivtc_seg_cost_t ctab[4];
    ivtc_plan_t plan;
    unsigned gpos = 0, gks[8], gn = 0, glast = 0, i;
    int64_t gcost = 0;

    for (i = 0; i < 4; ++i)
        tc_make_field (&F[i], &V[i], i & 1U, 16, 16, 2);
    for (i = 0; i < 4; ++i) {
        memset (F[i].y, 40, (size_t) (F[i].h / 2) * F[i].w);
        memset (F[i].cb, 88, (size_t) (F[i].ch / 2) * F[i].cw);
        memset (F[i].cr, 168, (size_t) (F[i].ch / 2) * F[i].cw);
    }
    tc_build_tab (F, 4, tab);
    memset (ctab, 0, sizeof ctab);
    for (i = 0; i < 4; ++i) {
        if (i + 2 < 4) ivtc_cost_window (&V[i], &V[i + 1], &V[i + 2], &ctab[i]);
        else if (i + 1 < 4) ivtc_cost_window (&V[i], &V[i + 1], NULL, &ctab[i]);
    }
    tc_brute (tab, 4, &o, &best);
    TASK_CHECK (ivtc_plan_solve (ctab, 4, &co, &plan) == 0);

    while (gpos < 4) {
        unsigned k = 1;
        if (gpos + 2 <= 4 && tab[gpos].legal3) k = 3;
        else if (gpos + 1 <= 4 && tab[gpos].legal2) k = 2;
        gks[gn++] = k;
        if (k == 1) { gcost += (int64_t) o.bob; glast = 0; }
        else if (k == 2) {
            gcost += 2 * tab[gpos].c2;
            if (glast == 2) gcost += o.cad;
            glast = 2;
        } else {
            gcost += 3 * (tab[gpos].w3first ? tab[gpos].c3a : tab[gpos].c3b)
                   + (int64_t) o.rw * tab[gpos].r3;
            if (glast == 3) gcost += o.cad;
            glast = 3;
        }
        gpos += k;
    }

    printf("GREEDY_PHASE_EXAMPLE fields=4 constant C=R=0 opts={16384,4,4096}\n");
    printf("  greedy longest-first=");
    for (i = 0; i < gn; ++i) printf("%u%c", gks[i], i + 1 < gn ? '+' : '\n');
    printf("  greedy realized cost=%lld ; global optimum=", (long long) gcost);
    for (i = 0; i < best.n; ++i) printf("%u%c", best.ks[i], i + 1 < best.n ? '+' : '\n');
    printf("  global cost=%lld ; core cost=%lld\n",
           (long long) best.cost, (long long) plan.total_cost);

    TASK_CHECK (gn == 2 && gks[0] == 3 && gks[1] == 1);
    TASK_CHECK (gcost == 16384);
    TASK_CHECK (best.n == 2 && best.ks[0] == 2 && best.ks[1] == 2);
    TASK_CHECK (best.cost == 4096);
    TASK_CHECK (plan.nseg == 2 && plan.seg[0].count == 2 && plan.seg[1].count == 2);
    TASK_CHECK (plan.total_cost == 4096);
    TASK_CHECK (gcost > best.cost);
    ivtc_plan_free (&plan);
    tc_free_fields (F, 4);
    return 0;
}

/* ================================================================== */
/* CADENCE group                                                       */
/* ================================================================== */

static int cadence_table_case (const char * name, unsigned n,
                               ivtc_seg_cost_t * tab,
                               uint32_t bob, uint32_t rw, uint32_t cad,
                               const unsigned * want_k, unsigned want_n,
                               int64_t want_cost)
{
    ivtc_options_t o = { bob, rw, cad };
    ivtc_plan_t plan;
    unsigned i;
    (void) name;
    TASK_CHECK (ivtc_plan_solve (tab, n, &o, &plan) == 0);
    TASK_CHECK (plan.nseg == want_n);
    for (i = 0; i < want_n; ++i)
        TASK_CHECK (plan.seg[i].count == want_k[i]);
    TASK_CHECK (plan.total_cost == want_cost);
    ivtc_plan_free (&plan);
    return 0;
}

static int case_cadence_same_count (void)
{
    ivtc_seg_cost_t tab[4];
    unsigned want[2] = { 2, 2 };
    memset (tab, 0, sizeof tab);
    tab[0].legal2 = 1; tab[0].c2 = 0;
    tab[2].legal2 = 1; tab[2].c2 = 0;
    TASK_CHECK (cadence_table_case ("same2", 4, tab, 1000, 0, 9, want, 2, 9) == 0);
    TASK_CHECK (cadence_table_case ("same2-demo", 4, tab, 16384, 4, 4096, want, 2, 4096) == 0);
    return 0;
}

static int case_cadence_bob_clears (void)
{
    ivtc_seg_cost_t tab[4];
    unsigned want[3] = { 2, 1, 1 };
    memset (tab, 0, sizeof tab);
    tab[0].legal2 = 1; tab[0].c2 = 0;
    tab[2].legal2 = 1; tab[2].c2 = 0;
    TASK_CHECK (cadence_table_case ("bob-clears", 4, tab, 0, 0, 9, want, 3, 0) == 0);
    return 0;
}

static int case_cadence_three_chain_and_switch (void)
{
    tc_field F[6]; ivtc_field_t V[6]; tc_seg tab[6];
    ivtc_seg_cost_t ctab[6]; ivtc_options_t co = { 16384, 4, 4096 };
    ivtc_plan_t plan; unsigned i;
    int rc = 0;
    for (i = 0; i < 6; ++i)
        tc_make_field (&F[i], &V[i], i & 1U, 16, 16, 2);
    for (i = 0; i < 6; ++i) {
        memset (F[i].y, 40, (size_t) (F[i].h / 2) * F[i].w);
        memset (F[i].cb, 88, (size_t) (F[i].ch / 2) * F[i].cw);
        memset (F[i].cr, 168, (size_t) (F[i].ch / 2) * F[i].cw);
    }
    tc_build_tab (F, 6, tab);
    memset (ctab, 0, sizeof ctab);
    for (i = 0; i < 6; ++i) {
        if (i + 2 < 6) ivtc_cost_window (&V[i], &V[i + 1], &V[i + 2], &ctab[i]);
        else if (i + 1 < 6) ivtc_cost_window (&V[i], &V[i + 1], NULL, &ctab[i]);
    }
    TASK_CHECK (ivtc_plan_solve (ctab, 6, &co, &plan) == 0);
    TASK_CHECK (plan.nseg == 2);
    TASK_CHECK (plan.seg[0].count == 3 && plan.seg[1].count == 3);
    TASK_CHECK (plan.total_cost == 4096);
    ivtc_plan_free (&plan);
    tc_free_fields (F, 6);

    {
        ivtc_seg_cost_t ztab[5];
        unsigned want[2] = { 3, 2 };
        memset (ztab, 0, sizeof ztab);
        for (i = 0; i < 5; ++i) { ztab[i].legal2 = 1; ztab[i].legal3 = 1; }
        TASK_CHECK (cadence_table_case ("alternate", 5, ztab, 16384, 4, 4096,
                                        want, 2, 0) == 0);
    }
    return rc;
}

/* ================================================================== */
/* REPLAY group                                                        */
/* ================================================================== */

/* Run the public entry on a real fixture and compare every frame with
 * the independent decoder+brute-force oracle. */
static int tc_replay_oracle_match (const char * path,
                                   const mpeg2_ivtc_options_t * opt,
                                   tc_collector * c)
{
    size_t size;
    uint8_t * data = tc_read_file (path, &size);
    tc_oracle_stream os;
    tc_seg * tab;
    tc_sol best;
    tc_opt oo;
    unsigned fi, p;

    if (!data) return 1;
    memset (c, 0, sizeof *c);
    TASK_CHECK (mpeg2_ivtc (data, size, opt, tc_collect_cb, c) == 0);

    TASK_CHECK (tc_oracle_decode (path, &os) == 0);
    TASK_CHECK (os.n > 0);

    tab = (tc_seg *) calloc (os.n, sizeof *tab);
    oo.bob = opt->bob_cost; oo.rw = opt->repeat_weight; oo.cad = opt->cadence_cost;
    tc_build_tab (os.f, os.n, tab);
    tc_brute (tab, os.n, &oo, &best);

    TASK_CHECK (c->n == best.n);

    for (fi = 0; fi < best.n; ++fi) {
        unsigned start = 0, j;
        uint8_t * yp, * cp[2];
        size_t sz[3] = { (size_t) os.w * os.h,
                         (size_t) os.cw * os.ch,
                         (size_t) os.cw * os.ch };
        for (j = 0; j < fi; ++j) start += best.ks[j];
        yp = (uint8_t *) malloc (sz[0]);
        cp[0] = (uint8_t *) malloc (sz[1]);
        cp[1] = (uint8_t *) malloc (sz[2]);
        if (!yp || !cp[0] || !cp[1]) return 2;
        tc_solution_render (os.f, tab, &best, fi, yp, cp);

        const mpeg2_ivtc_frame_t * fr = &c->meta[fi];
        unsigned k = best.ks[fi];
        TASK_CHECK (fr->first_field == start);
        TASK_CHECK (fr->field_count == k);
        TASK_CHECK (fr->start27 == (uint64_t) start * 450450ULL);
        TASK_CHECK (fr->end27 == (uint64_t) (start + k) * 450450ULL);
        TASK_CHECK (fr->width == os.w && fr->height == os.h);
        for (p = 0; p < 3; ++p) {
            const uint8_t * wantp = (p == 0) ? yp : cp[p - 1];
            TASK_CHECK (c->pixn[fi][p] == sz[p]);
            TASK_CHECK (memcmp (c->pix[fi][p], wantp, sz[p]) == 0);
        }
        free (yp); free (cp[0]); free (cp[1]);
    }

    tc_oracle_free (&os);
    free (tab);
    tc_collector_free (c);
    free (data);
    return 0;
}

static int case_replay_witnesses (void)
{
    static const mpeg2_ivtc_options_t def = { 16384, 4, 4096 };
    static const mpeg2_ivtc_options_t zerob = { 0, 4, 4096 };
    tc_collector c;

    TASK_CHECK (tc_replay_oracle_match ("fixtures/witness-a.m2v", &def, &c) == 0);
    TASK_CHECK (tc_replay_oracle_match ("fixtures/witness-a.m2v", &zerob, &c) == 0);
    TASK_CHECK (tc_replay_oracle_match ("fixtures/witness-b.m2v", &def, &c) == 0);

    /* Hand-checkable constant content through the public entry. */
    {
        tc_collector ca;
        size_t n;
        uint8_t * d = tc_read_file ("fixtures/witness-a.m2v", &n);
        memset (&ca, 0, sizeof ca);
        TASK_CHECK (d != NULL);
        TASK_CHECK (mpeg2_ivtc (d, n, &def, tc_collect_cb, &ca) == 0);
        TASK_CHECK (ca.n == 2);
        TASK_CHECK (ca.meta[0].first_field == 0 && ca.meta[0].field_count == 2);
        TASK_CHECK (ca.meta[1].first_field == 2 && ca.meta[1].field_count == 2);
        for (unsigned fr = 0; fr < 2; ++fr)
            for (unsigned p = 0; p < 3; ++p) {
                unsigned expect = p == 0 ? 40 : p == 1 ? 88 : 168;
                for (size_t j = 0; j < ca.pixn[fr][p]; ++j)
                    TASK_CHECK (ca.pix[fr][p][j] == expect);
            }
        tc_collector_free (&ca);
        free (d);
    }
    return 0;
}

static int case_replay_telecine_breorder (void)
{
    static const mpeg2_ivtc_options_t def = { 16384, 4, 4096 };
    tc_collector c;
    TASK_CHECK (tc_replay_oracle_match ("fixtures/telecine.m2v", &def, &c) == 0);

    {
        tc_collector cc;
        size_t n;
        uint8_t * d = tc_read_file ("fixtures/telecine.m2v", &n);
        static const unsigned want_k[8] = { 2, 3, 2, 3, 2, 3, 2, 3 };
        unsigned expect_first = 0, sum_fields = 0, i;
        memset (&cc, 0, sizeof cc);
        TASK_CHECK (d != NULL);
        TASK_CHECK (mpeg2_ivtc (d, n, &def, tc_collect_cb, &cc) == 0);
        TASK_CHECK (cc.n == 8);
        for (i = 0; i < cc.n; ++i) {
            TASK_CHECK (cc.meta[i].first_field == expect_first);
            TASK_CHECK (cc.meta[i].field_count == want_k[i]);
            TASK_CHECK (cc.meta[i].start27 == (uint64_t) expect_first * 450450ULL);
            TASK_CHECK (cc.meta[i].end27 == (uint64_t) (expect_first + want_k[i]) * 450450ULL);
            expect_first += want_k[i];
            sum_fields += want_k[i];
        }
        TASK_CHECK (expect_first == 20 && sum_fields == 20);
        TASK_CHECK (cc.meta[cc.n - 1].end27 == 9009000ULL);
        TASK_CHECK (cc.pix[0][0][0] >= 30 && cc.pix[0][0][0] <= 34);
        tc_collector_free (&cc);
        free (d);
    }
    return 0;
}

static int case_replay_field_orders (void)
{
    static const mpeg2_ivtc_options_t def = { 16384, 4, 4096 };
    tc_collector c;
    const char * paths[2] = { "fixtures/ivtc-fields.m2v", "fixtures/ivtc-fields-bff.m2v" };
    unsigned pi, k, x, p;

    TASK_CHECK (tc_replay_oracle_match (paths[0], &def, &c) == 0);
    TASK_CHECK (tc_replay_oracle_match (paths[1], &def, &c) == 0);

    for (pi = 0; pi < 2; ++pi) {
        tc_collector cc;
        size_t n;
        uint8_t * d = tc_read_file (paths[pi], &n);
        memset (&cc, 0, sizeof cc);
        TASK_CHECK (d != NULL);
        TASK_CHECK (mpeg2_ivtc (d, n, &def, tc_collect_cb, &cc) == 0);
        TASK_CHECK (cc.n == 4);
        for (k = 0; k < 4; ++k) {
            unsigned top_v = 100 + 8 * (2 * k);
            unsigned bot_v = 100 + 8 * (2 * k + 1);
            unsigned cbt = 120 + 3 * (2 * k), cbb = 120 + 3 * (2 * k + 1);
            unsigned crt = 130 - 2 * (2 * k), crb = 130 - 2 * (2 * k + 1);
            const uint8_t * y = cc.pix[k][0];
            const uint8_t * cb = cc.pix[k][1];
            const uint8_t * cr = cc.pix[k][2];
            for (x = 0; x < 32; ++x) {
                TASK_CHECK (y[(size_t) (2 * k) * 32 + x] == top_v);
                TASK_CHECK (y[(size_t) (2 * k + 1) * 32 + x] == bot_v);
            }
            for (x = 0; x < 16; ++x) {
                TASK_CHECK (cb[(size_t) (2 * k) * 16 + x] == cbt);
                TASK_CHECK (cb[(size_t) (2 * k + 1) * 16 + x] == cbb);
                TASK_CHECK (cr[(size_t) (2 * k) * 16 + x] == crt);
                TASK_CHECK (cr[(size_t) (2 * k + 1) * 16 + x] == crb);
            }
        }
        tc_collector_free (&cc);
        free (d);
    }
    (void) p;
    return 0;
}

static int case_replay_rff_and_const_cadence (void)
{
    static const mpeg2_ivtc_options_t def = { 16384, 4, 4096 };
    static const mpeg2_ivtc_options_t zero = { 0, 0, 0 };
    tc_collector c;

    TASK_CHECK (tc_replay_oracle_match ("fixtures/ivtc-rff.m2v", &def, &c) == 0);
    {
        tc_collector cc;
        size_t n;
        uint8_t * d = tc_read_file ("fixtures/ivtc-rff.m2v", &n);
        memset (&cc, 0, sizeof cc);
        TASK_CHECK (d != NULL);
        TASK_CHECK (mpeg2_ivtc (d, n, &def, tc_collect_cb, &cc) == 0);
        TASK_CHECK (cc.n == 2);
        TASK_CHECK (cc.meta[0].first_field == 0 && cc.meta[0].field_count == 3);
        TASK_CHECK (cc.meta[1].first_field == 3 && cc.meta[1].field_count == 3);
        TASK_CHECK (cc.meta[1].end27 == 2702700ULL);
        for (unsigned fr = 0; fr < 2; ++fr)
            for (unsigned p = 0; p < 3; ++p) {
                unsigned expect = p == 0 ? 40 : p == 1 ? 88 : 168;
                for (size_t j = 0; j < cc.pixn[fr][p]; ++j)
                    TASK_CHECK (cc.pix[fr][p][j] == expect);
            }
        tc_collector_free (&cc);
        free (d);
    }

    TASK_CHECK (tc_replay_oracle_match ("fixtures/ivtc-fields-const.m2v", &def, &c) == 0);
    {
        tc_collector cc;
        size_t n;
        uint8_t * d = tc_read_file ("fixtures/ivtc-fields-const.m2v", &n);
        static const unsigned wk[3] = { 3, 2, 3 };
        static const uint64_t wst[3] = { 0, 1351350ULL, 2252250ULL };
        unsigned i, fr, p, j;
        memset (&cc, 0, sizeof cc);
        TASK_CHECK (d != NULL);
        TASK_CHECK (mpeg2_ivtc (d, n, &def, tc_collect_cb, &cc) == 0);
        TASK_CHECK (cc.n == 3);
        for (i = 0; i < 3; ++i) {
            TASK_CHECK (cc.meta[i].field_count == wk[i]);
            TASK_CHECK (cc.meta[i].start27 == wst[i]);
        }
        TASK_CHECK (cc.meta[2].end27 == 3603600ULL);
        for (fr = 0; fr < 3; ++fr)
            for (p = 0; p < 3; ++p)
                for (j = 0; j < cc.pixn[fr][p]; ++j)
                    TASK_CHECK (cc.pix[fr][p][j] == 128);
        tc_collector_free (&cc);

        {
            tc_collector zc;
            memset (&zc, 0, sizeof zc);
            TASK_CHECK (mpeg2_ivtc (d, n, &zero, tc_collect_cb, &zc) == 0);
            TASK_CHECK (zc.n == 3);
            TASK_CHECK (zc.meta[0].field_count == 3 &&
                         zc.meta[1].field_count == 3 &&
                         zc.meta[2].field_count == 2);
            tc_collector_free (&zc);
        }
        free (d);
    }
    return 0;
}

static int case_replay_identity_peak (void)
{
    static const mpeg2_ivtc_options_t def = { 16384, 4, 4096 };
    size_t n;
    uint8_t * d = tc_read_file ("fixtures/ivtc-fields-const.m2v", &n);
    tc_collector a, b;
    uint8_t * snap;
    unsigned i, p;
    TASK_CHECK (d != NULL);
    snap = (uint8_t *) malloc (n);
    memcpy (snap, d, n);

    memset (&a, 0, sizeof a); memset (&b, 0, sizeof b);
    TASK_CHECK (mpeg2_ivtc (d, n, &def, tc_collect_cb, &a) == 0);
    TASK_CHECK (mpeg2_ivtc (d, n, &def, tc_collect_cb, &b) == 0);
    TASK_CHECK (a.n == b.n);
    for (i = 0; i < a.n; ++i) {
        TASK_CHECK (a.meta[i].first_field == b.meta[i].first_field);
        TASK_CHECK (a.meta[i].field_count == b.meta[i].field_count);
        TASK_CHECK (a.meta[i].start27 == b.meta[i].start27);
        TASK_CHECK (a.meta[i].end27 == b.meta[i].end27);
        for (p = 0; p < 3; ++p)
            TASK_CHECK (a.pixn[i][p] == b.pixn[i][p] &&
                        memcmp (a.pix[i][p], b.pix[i][p], a.pixn[i][p]) == 0);
    }
    TASK_CHECK (memcmp (d, snap, n) == 0);
    free (snap);
    tc_collector_free (&a);
    tc_collector_free (&b);
    free (d);

    mpeg2_ivtc_internal_pixel_peak_reset ();
    {
        tc_collector c;
        size_t tn;
        uint8_t * t = tc_read_file ("fixtures/telecine.m2v", &tn);
        uint64_t peak, cap;
        memset (&c, 0, sizeof c);
        TASK_CHECK (t != NULL);
        TASK_CHECK (mpeg2_ivtc (t, tn, &def, tc_collect_cb, &c) == 0);
        peak = mpeg2_ivtc_internal_pixel_peak ();
        cap = (uint64_t) 64 * 64 * 3 / 2 * 12;
        printf("PIXEL_PEAK telecine64 peak=%llu bytes cap12pictures=%llu\n",
               (unsigned long long) peak, (unsigned long long) cap);
        TASK_CHECK (peak > 0 && peak <= cap);
        tc_collector_free (&c);
        free (t);
    }
    return 0;
}

static int case_replay_api_contract (void)
{
    static const mpeg2_ivtc_options_t def = { 16384, 4, 4096 };
    size_t n;
    uint8_t * d = tc_read_file ("fixtures/witness-a.m2v", &n);
    tc_collector c;
    tc_fail_cb fc;
    TASK_CHECK (d != NULL);

    TASK_CHECK (mpeg2_ivtc (NULL, 0, NULL, NULL, NULL) == 0);
    memset (&c, 0, sizeof c);
    TASK_CHECK (mpeg2_ivtc (d, 0, &def, tc_collect_cb, &c) == 0 && c.n == 0);

    memset (&c, 0, sizeof c);
    TASK_CHECK (mpeg2_ivtc (NULL, n, &def, tc_collect_cb, &c) == -1 && c.n == 0);
    TASK_CHECK (mpeg2_ivtc (d, n, NULL, tc_collect_cb, &c) == -1 && c.n == 0);
    TASK_CHECK (mpeg2_ivtc (d, n, &def, NULL, &c) == -1);

    {
        mpeg2_ivtc_options_t bad = def;
        memset (&c, 0, sizeof c);
        bad.bob_cost = 65536;
        TASK_CHECK (mpeg2_ivtc (d, n, &bad, tc_collect_cb, &c) == -1 && c.n == 0);
        bad = def; bad.cadence_cost = 70000;
        TASK_CHECK (mpeg2_ivtc (d, n, &bad, tc_collect_cb, &c) == -1 && c.n == 0);
        bad = def; bad.repeat_weight = 33;
        TASK_CHECK (mpeg2_ivtc (d, n, &bad, tc_collect_cb, &c) == -1 && c.n == 0);
        bad = def; bad.repeat_weight = 65536;
        TASK_CHECK (mpeg2_ivtc (d, n, &bad, tc_collect_cb, &c) == -1 && c.n == 0);
        bad = def; bad.bob_cost = 0; bad.repeat_weight = 0; bad.cadence_cost = 0;
        TASK_CHECK (mpeg2_ivtc (d, n, &bad, tc_collect_cb, &c) == 0);
        tc_collector_free (&c);
    }

    memset (&c, 0, sizeof c);
    TASK_CHECK (mpeg2_ivtc (d, n / 2, &def, tc_collect_cb, &c) == -1 && c.n == 0);
    {
        size_t tn;
        uint8_t * t = tc_read_file ("fixtures/telecine.m2v", &tn);
        TASK_CHECK (t != NULL);
        memset (&c, 0, sizeof c);
        TASK_CHECK (mpeg2_ivtc (t, tn / 2, &def, tc_collect_cb, &c) == -1 && c.n == 0);
        tc_collector_free (&c);
        free (t);
    }

    memset (&fc, 0, sizeof fc); fc.accept = 1;
    TASK_CHECK (mpeg2_ivtc (d, n, &def, tc_fail_emit, &fc) == -3);
    TASK_CHECK (fc.seen == 1);

    memset (&fc, 0, sizeof fc); fc.accept = 0;
    TASK_CHECK (mpeg2_ivtc (d, n, &def, tc_fail_emit, &fc) == -3);
    TASK_CHECK (fc.seen == 0);

    free (d);
    return 0;
}

/* ================================================================== */
/* Registration                                                        */
/* ================================================================== */

const struct task_case task_cases[] = {
    { "matching", "exhaustive_small_sequences", case_matching_exhaustive },
    { "matching", "greedy_wrong_phase_example", case_matching_greedy_phase },
    { "cadence",  "same_count_surcharge",       case_cadence_same_count },
    { "cadence",  "bob_clears_state",           case_cadence_bob_clears },
    { "cadence",  "three_chain_and_switch",     case_cadence_three_chain_and_switch },
    { "replay",   "witness_four_field_contract", case_replay_witnesses },
    { "replay",   "telecine_b_reorder_32",      case_replay_telecine_breorder },
    { "replay",   "tff_bff_field_pairs",        case_replay_field_orders },
    { "replay",   "rff_and_const_cadence",      case_replay_rff_and_const_cadence },
    { "replay",   "identity_replay_peak",       case_replay_identity_peak },
    { "replay",   "api_error_contract",         case_replay_api_contract },
};
const size_t task_case_count = sizeof (task_cases) / sizeof (task_cases[0]);
