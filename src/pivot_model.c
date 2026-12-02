/*
pivot_model.c

Symbolic value model: bump arena, byte origins with writer history, register
and little-endian region memory, and RET target classification.  All values
are abstract; no modeled byte is ever executed or read from host memory.
*/

#include <stdlib.h>
#include <string.h>

#include "pivot_internal.h"

#define ARENA_CHUNK (64u * 1024u)

void arena_init(Arena *a)
{
    a->first = NULL;
    a->cur = NULL;
}

void arena_free(Arena *a)
{
    AChunk *c = a->first;
    while (c != NULL) {
        AChunk *next = c->next;
        free(c);
        c = next;
    }
    a->first = NULL;
    a->cur = NULL;
}

void *arena_alloc(Arena *a, size_t size)
{
    if (size != 0) {
        /* Keep natural alignment for every allocation. */
        size = (size + sizeof(uint64_t) - 1) & ~(sizeof(uint64_t) - 1);
        if (a->cur == NULL || a->cur->used + size > a->cur->cap) {
            size_t cap = ARENA_CHUNK;
            if (size > cap) cap = size;
            AChunk *c = (AChunk *)malloc(sizeof(AChunk) + cap);
            if (c == NULL) return NULL;
            c->next = NULL;
            c->used = 0;
            c->cap = cap;
            if (a->cur != NULL) a->cur->next = c;
            else a->first = c;
            a->cur = c;
        }
        void *p = a->cur->data + a->cur->used;
        a->cur->used += size;
        return p;
    }
    return NULL;
}

/* ---- Origins ----------------------------------------------------------- */

POrigin origin_input(int32_t off)
{
    POrigin o;
    memset(&o, 0, sizeof(o));
    o.kind = PO_INPUT;
    o.idx = off;
    return o;
}

POrigin origin_stack(int32_t off)
{
    POrigin o;
    memset(&o, 0, sizeof(o));
    o.kind = PO_STACK;
    o.idx = off;
    return o;
}

POrigin origin_register(uint8_t reg, uint8_t lane)
{
    POrigin o;
    memset(&o, 0, sizeof(o));
    o.kind = PO_REG;
    o.reg = reg;
    o.lane = lane;
    return o;
}

POrigin origin_constant(uint8_t v)
{
    POrigin o;
    memset(&o, 0, sizeof(o));
    o.kind = PO_CONST;
    o.cval = v;
    return o;
}

POrigin origin_pointer(uint8_t base, int64_t off)
{
    POrigin o;
    memset(&o, 0, sizeof(o));
    o.kind = PO_PTR;
    o.pbase = base;
    o.poff = off;
    return o;
}

POrigin origin_opaque(void)
{
    POrigin o;
    memset(&o, 0, sizeof(o));
    o.kind = PO_OPAQUE;
    return o;
}

/* Structural equality of writer chains; depth is bounded by the path cap. */
static int hist_equal(const PHist *a, const PHist *b)
{
    while (a != NULL && b != NULL) {
        if (a->instruction_offset != b->instruction_offset) return 0;
        a = a->parent;
        b = b->parent;
    }
    return a == b;
}

/* ---- Values ------------------------------------------------------------ */

PValue value_constant(uint64_t c)
{
    PValue v;
    memset(&v, 0, sizeof(v));
    v.kind = V_CONST;
    v.u.c = c;
    return v;
}

PValue value_pointer(uint8_t base, int64_t off)
{
    PValue v;
    memset(&v, 0, sizeof(v));
    v.kind = V_PTR;
    v.u.p.base = base;
    v.u.p.off = off;
    return v;
}

PValue value_opaque(void)
{
    PValue v;
    memset(&v, 0, sizeof(v));
    v.kind = V_OPAQUE;
    return v;
}

PValue value_initial_gpr(Arena *a, uint8_t reg)
{
    PValue v;
    memset(&v, 0, sizeof(v));
    v.kind = V_BYTES;
    POrigin *b = (POrigin *)arena_alloc(a, 8 * sizeof(POrigin));
    if (b == NULL) { v.kind = V_OPAQUE; return v; }
    for (unsigned lane = 0; lane < 8; lane++)
        b[lane] = origin_register(reg, (uint8_t)lane);
    v.u.b = b;
    return v;
}

void value_lane(const PValue *v, unsigned lane, POrigin *out)
{
    switch (v->kind) {
    case V_CONST:
        *out = origin_constant((uint8_t)(v->u.c >> (8u * lane)));
        out->hist = v->hist;
        break;
    case V_PTR:
        *out = origin_pointer(v->u.p.base, v->u.p.off);
        out->hist = v->hist;
        break;
    case V_BYTES:
        *out = v->u.b[lane];
        break;
    default:
        *out = origin_opaque();
        break;
    }
}

int checked_add_i64(int64_t a, int64_t b, int64_t *out)
{
    return __builtin_add_overflow(a, b, out);
}

int region_in_bounds(int64_t off, unsigned n)
{
    return off >= PIVOT_REGION_LO &&
           off <= (int64_t)PIVOT_REGION_HI - (int64_t)n + 1 &&
           off + (int64_t)n - 1 <= PIVOT_REGION_HI;
}

/* ---- Path state -------------------------------------------------------- */

void state_init(Arena *a, PathState *st)
{
    memset(st, 0, sizeof(*st));
    (void)a;
    for (unsigned r = 0; r < PIVOT_GPR_COUNT; r++)
        st->regs[r] = value_opaque();
}

void state_copy(Arena *a, PathState *dst, const PathState *src)
{
    *dst = *src;
    dst->mem_cap = src->mem_count + 8;
    dst->mem = (PStore *)malloc(dst->mem_cap * sizeof(PStore));
    if (dst->mem != NULL && src->mem_count != 0)
        memcpy(dst->mem, src->mem, src->mem_count * sizeof(PStore));
    (void)a;
}

void state_release(PathState *st)
{
    free(st->mem);
    st->mem = NULL;
    st->mem_count = st->mem_cap = 0;
}

/* ---- Symbolic memory --------------------------------------------------- */

static const POrigin *mem_find(const PathState *st, uint8_t base, int32_t off)
{
    for (size_t i = st->mem_count; i > 0; i--) {
        const PStore *s = &st->mem[i - 1];
        if (s->base == base && s->off == off) return &s->origin;
    }
    return NULL;
}

static POrigin initial_origin(uint8_t base, int32_t off)
{
    return base == PIVOT_BASE_A ? origin_input(off) : origin_stack(off);
}

int mem_load(Arena *a, const PathState *st, uint8_t base, int64_t off,
             unsigned width_bits, PValue *out)
{
    unsigned n = width_bits / 8u;
    if (!region_in_bounds(off, n)) return -1;

    POrigin *lanes = (POrigin *)arena_alloc(a, 8 * sizeof(POrigin));
    if (lanes == NULL) return -1;
    for (unsigned i = 0; i < 8; i++) lanes[i] = origin_opaque();

    for (unsigned i = 0; i < n; i++) {
        int32_t boff = (int32_t)(off + (int64_t)i);
        const POrigin *found = mem_find(st, base, boff);
        lanes[i] = found != NULL ? *found : initial_origin(base, boff);
    }

    if (n == 8) {
        int all_const = 1, all_ptr = 1, same_hist = 1;
        uint8_t pb = lanes[0].pbase;
        int64_t po = lanes[0].poff;
        const PHist *h0 = lanes[0].hist;
        uint64_t cval = 0;
        for (unsigned i = 0; i < 8; i++) {
            if (lanes[i].kind != PO_CONST) all_const = 0;
            if (lanes[i].kind != PO_PTR || lanes[i].pbase != pb ||
                lanes[i].poff != po)
                all_ptr = 0;
            if (!hist_equal(lanes[i].hist, h0)) same_hist = 0;
            cval |= (uint64_t)lanes[i].cval << (8u * i);
        }
        if (all_const && same_hist) {
            PValue v = value_constant(cval);
            v.hist = h0;
            *out = v;
            return 0;
        }
        if (all_ptr && same_hist) {
            PValue v = value_pointer(pb, po);
            v.hist = h0;
            *out = v;
            return 0;
        }
    }

    PValue v;
    memset(&v, 0, sizeof(v));
    v.kind = V_BYTES;
    v.u.b = lanes;
    *out = v;
    return 0;
}

int mem_store(Arena *a, PathState *st, uint32_t writer_offset,
              uint8_t base, int64_t off, unsigned width_bits,
              const PValue *src)
{
    unsigned n = width_bits / 8u;
    if (!region_in_bounds(off, n)) return -1;

    for (unsigned i = 0; i < n; i++) {
        int32_t boff = (int32_t)(off + (int64_t)i);
        POrigin lane;
        value_lane(src, i, &lane);

        const POrigin *prev = mem_find(st, base, boff);
        PHist *node = (PHist *)arena_alloc(a, sizeof(PHist));
        if (node == NULL) return -1;
        node->instruction_offset = writer_offset;
        node->parent = prev != NULL ? prev->hist : NULL;
        lane.hist = node;

        if (st->mem_count == st->mem_cap) {
            size_t cap = st->mem_cap == 0 ? 16 : st->mem_cap * 2;
            PStore *grown = (PStore *)realloc(st->mem, cap * sizeof(PStore));
            if (grown == NULL) return -1;
            st->mem = grown;
            st->mem_cap = cap;
        }
        st->mem[st->mem_count].base = base;
        st->mem[st->mem_count].off = boff;
        st->mem[st->mem_count].origin = lane;
        st->mem_count++;
    }
    return 0;
}

/* ---- Register writes --------------------------------------------------- */

static POrigin *lane_array(Arena *a, const PValue *v)
{
    POrigin *b = (POrigin *)arena_alloc(a, 8 * sizeof(POrigin));
    if (b == NULL) return NULL;
    for (unsigned i = 0; i < 8; i++) value_lane(v, i, &b[i]);
    return b;
}

void reg_write(Arena *a, PathState *st, uint8_t reg64, unsigned width_bits,
               const PValue *src)
{
    if (width_bits == 64) {
        st->regs[reg64] = *src;
        return;
    }

    POrigin *out = lane_array(a, &st->regs[reg64]);
    if (out == NULL) {
        st->regs[reg64] = value_opaque();
        return;
    }
    unsigned n = width_bits / 8u;
    for (unsigned i = 0; i < n; i++)
        value_lane(src, i, &out[i]);
    if (width_bits == 32) {
        /* A 32-bit GPR write zeroes the upper 32 bits. */
        for (unsigned i = 4; i < 8; i++)
            out[i] = origin_constant(0);
    }
    /* 8/16-bit writes preserve the untouched lanes. */

    PValue v;
    memset(&v, 0, sizeof(v));
    v.kind = V_BYTES;
    v.u.b = out;
    st->regs[reg64] = v;
}

/* ---- Classification ---------------------------------------------------- */

uint8_t classify_target(const POrigin target[8])
{
    int saw_input = 0, saw_other = 0;
    for (unsigned i = 0; i < 8; i++) {
        switch (target[i].kind) {
        case PO_INPUT:
            saw_input = 1;
            break;
        case PO_CONST:
            break;
        default:
            saw_other = 1;
            break;
        }
    }
    if (saw_other) return PIVOT_CLASS_UNKNOWN;
    if (!saw_input) return PIVOT_CLASS_FIXED;

    int all_input = 1;
    for (unsigned i = 0; i < 8; i++)
        if (target[i].kind != PO_INPUT) all_input = 0;
    if (all_input) {
        int distinct = 1;
        for (unsigned i = 0; i < 8 && distinct; i++)
            for (unsigned j = i + 1; j < 8; j++)
                if (target[i].idx == target[j].idx) { distinct = 0; break; }
        if (distinct) return PIVOT_CLASS_CONTROLLED;
    }
    return PIVOT_CLASS_CONSTRAINED;
}
