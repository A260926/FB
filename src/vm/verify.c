/*
 * Read-only operand-stack proof for QVM images.
 *
 * The analysis decodes the original little-endian image without ever writing
 * to it, partitions the code into ENTER-delimited procedures, propagates the
 * operand stack through the real stack effects of vm.c, merges both sides of
 * every conditional branch, and requires loops to converge to a fixed point.
 * CALL/JUMP targets are tracked as bounded sets of exact uint32 constants.
 *
 * This file contains only the verification logic and VM_CreateVerified.  The
 * original loader (VM_Create) is left untouched; validated images are handed
 * to it from a private writable copy because it byte-swaps the header in
 * place.
 */

#include "vm.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------------- */
/* Local opcode mirror (values match opcode_t in vm.c).                       */
/* ------------------------------------------------------------------------- */

enum {
    VOP_UNDEF = 0,
    VOP_IGNORE,
    VOP_BREAK,
    VOP_ENTER,
    VOP_LEAVE,
    VOP_CALL,
    VOP_PUSH,
    VOP_POP,
    VOP_CONST,
    VOP_LOCAL,
    VOP_JUMP,
    VOP_EQ,
    VOP_NE,
    VOP_LTI,
    VOP_LEI,
    VOP_GTI,
    VOP_GEI,
    VOP_LTU,
    VOP_LEU,
    VOP_GTU,
    VOP_GEU,
    VOP_EQF,
    VOP_NEF,
    VOP_LTF,
    VOP_LEF,
    VOP_GTF,
    VOP_GEF,
    VOP_LOAD1,
    VOP_LOAD2,
    VOP_LOAD4,
    VOP_STORE1,
    VOP_STORE2,
    VOP_STORE4,
    VOP_ARG,
    VOP_BLOCK_COPY,
    VOP_SEX8,
    VOP_SEX16,
    VOP_NEGI,
    VOP_ADD,
    VOP_SUB,
    VOP_DIVI,
    VOP_DIVU,
    VOP_MODI,
    VOP_MODU,
    VOP_MULI,
    VOP_MULU,
    VOP_BAND,
    VOP_BOR,
    VOP_BXOR,
    VOP_BCOM,
    VOP_LSH,
    VOP_RSHI,
    VOP_RSHU,
    VOP_NEGF,
    VOP_ADDF,
    VOP_SUBF,
    VOP_DIVF,
    VOP_MULF,
    VOP_CVIF,
    VOP_CVFI,
    VOP_MAX
};

#define VMV_MAX_SLOTS 255
#define VMV_MAX_BSS 10485760
#define VMV_HEADER 32

/* ------------------------------------------------------------------------- */
/* Bounded value sets.                                                       */
/* ------------------------------------------------------------------------- */

#define VSET_MAX 8

typedef struct {
    unsigned char unknown;
    unsigned char n;
    uint32_t      v[VSET_MAX];
} vset;

static vset vs_unknown(void)
{
    vset r;
    r.unknown = 1;
    r.n       = 0;
    return r;
}

static vset vs_one(uint32_t x)
{
    vset r;
    r.unknown = 0;
    r.n       = 1;
    r.v[0]    = x;
    return r;
}

static int vs_eq(const vset* a, const vset* b)
{
    int i, j;
    if (a->unknown || b->unknown)
    {
        return a->unknown && b->unknown;
    }
    if (a->n != b->n)
    {
        return 0;
    }
    for (i = 0; i < a->n; ++i)
    {
        int found = 0;
        for (j = 0; j < b->n; ++j)
        {
            if (a->v[i] == b->v[j])
            {
                found = 1;
                break;
            }
        }
        if (!found)
        {
            return 0;
        }
    }
    return 1;
}

/* Returns 0 when the set would exceed eight members (caller turns it into
 * unknown). */
static int vs_add(vset* r, uint32_t x)
{
    int i;
    for (i = 0; i < r->n; ++i)
    {
        if (r->v[i] == x)
        {
            return 1;
        }
    }
    if (r->n >= VSET_MAX)
    {
        return 0;
    }
    r->v[r->n++] = x;
    return 1;
}

static vset vs_union(const vset* a, const vset* b)
{
    vset r;
    int  i;
    if (a->unknown || b->unknown)
    {
        return vs_unknown();
    }
    r.unknown = 0;
    r.n       = 0;
    for (i = 0; i < a->n; ++i)
    {
        if (!vs_add(&r, a->v[i]))
        {
            return vs_unknown();
        }
    }
    for (i = 0; i < b->n; ++i)
    {
        if (!vs_add(&r, b->v[i]))
        {
            return vs_unknown();
        }
    }
    return r;
}

static vset vs_binop(int op, const vset* a, const vset* b)
{
    vset r;
    int  i, j;
    if (a->unknown || b->unknown)
    {
        return vs_unknown();
    }
    r.unknown = 0;
    r.n       = 0;
    for (i = 0; i < a->n; ++i)
    {
        for (j = 0; j < b->n; ++j)
        {
            uint32_t x = a->v[i];
            uint32_t y = b->v[j];
            uint32_t z;
            switch (op)
            {
            case VOP_ADD:
                z = x + y;
                break;
            case VOP_SUB:
                z = x - y;
                break;
            case VOP_BAND:
                z = x & y;
                break;
            case VOP_BOR:
                z = x | y;
                break;
            case VOP_BXOR:
                z = x ^ y;
                break;
            default:
                return vs_unknown();
            }
            if (!vs_add(&r, z))
            {
                return vs_unknown();
            }
        }
    }
    return r;
}

/* LSH / RSHU with a known count in 0..31 only. */
static vset vs_shift(int op, const vset* a, const vset* b)
{
    vset r;
    int  i, j;
    if (a->unknown || b->unknown)
    {
        return vs_unknown();
    }
    r.unknown = 0;
    r.n       = 0;
    for (i = 0; i < a->n; ++i)
    {
        for (j = 0; j < b->n; ++j)
        {
            uint32_t x = a->v[i];
            uint32_t y = b->v[j];
            uint32_t z;
            if (y > 31u)
            {
                return vs_unknown();
            }
            z = (op == VOP_LSH) ? (uint32_t)(x << y) : (uint32_t)(x >> y);
            if (!vs_add(&r, z))
            {
                return vs_unknown();
            }
        }
    }
    return r;
}

static uint32_t vmv_sex8(uint32_t x)
{
    x &= 0xffu;
    return (x & 0x80u) ? (x | 0xffffff00u) : x;
}

static uint32_t vmv_sex16(uint32_t x)
{
    x &= 0xffffu;
    return (x & 0x8000u) ? (x | 0xffff0000u) : x;
}

static vset vs_unop(int op, const vset* a)
{
    vset r;
    int  i;
    if (a->unknown)
    {
        return vs_unknown();
    }
    r.unknown = 0;
    r.n       = 0;
    for (i = 0; i < a->n; ++i)
    {
        uint32_t x = a->v[i];
        uint32_t z;
        switch (op)
        {
        case VOP_NEGI:
            z = (uint32_t)(0u - x);
            break;
        case VOP_BCOM:
            z = ~x;
            break;
        case VOP_SEX8:
            z = vmv_sex8(x);
            break;
        case VOP_SEX16:
            z = vmv_sex16(x);
            break;
        default:
            return vs_unknown();
        }
        if (!vs_add(&r, z))
        {
            return vs_unknown();
        }
    }
    return r;
}

/* ------------------------------------------------------------------------- */
/* Decoded instructions and analysis context.                                */
/* ------------------------------------------------------------------------- */

typedef struct {
    unsigned char op;
    int32_t       imm;
    int           proc;
} vinsn;

typedef struct {
    unsigned char visited;
    int           height;
    vset*         slots; /* allocated to height, may be NULL for height 0 */
} vnode;

typedef struct {
    int callee;
    int weight; /* stack depth at the call site minus one */
    int insn;   /* original instruction ordinal of the call site */
} vedge;

typedef struct {
    vedge* e;
    int    n;
    int    cap;
} vedges;

typedef struct {
    const uint8_t* data;
    size_t         len;
    vinsn*         code;
    int            count;
    int*           procStart;
    int*           procEnd;
    int*           frameOfProc;
    int            procCount;
    vnode*         nodes;
    int*           work;
    int            workN;
    int            workCap;
    vedges*        edges;
    unsigned char* reachable;
    int*           localPeak;
    unsigned       peak;
    unsigned       procedures;
    vmVerifyReport* rep;
} vctx;

/* ------------------------------------------------------------------------- */
/* Helpers.                                                                  */
/* ------------------------------------------------------------------------- */

static uint32_t vmv_rd32(const uint8_t* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static int32_t vmv_rdi32(const uint8_t* p)
{
    return (int32_t)vmv_rd32(p);
}

static int vfail(vctx* c, int status, int instruction, const char* fmt, ...)
{
    va_list ap;
    if (c->rep)
    {
        c->rep->instruction  = instruction;
        c->rep->operand_peak = 0;
        c->rep->procedures   = 0;
        c->rep->reason[0]    = 0;
        va_start(ap, fmt);
        vsnprintf(c->rep->reason, sizeof(c->rep->reason), fmt, ap);
        va_end(ap);
        if (!c->rep->reason[0])
        {
            strncpy(c->rep->reason, "verification failed",
                    sizeof(c->rep->reason) - 1);
            c->rep->reason[sizeof(c->rep->reason) - 1] = 0;
        }
    }
    return status;
}

static int vmv_isfour(int op)
{
    if (op == VOP_ENTER || op == VOP_LEAVE || op == VOP_CONST ||
        op == VOP_LOCAL || op == VOP_BLOCK_COPY)
    {
        return 1;
    }
    return op >= VOP_EQ && op <= VOP_GEF;
}

static int vmv_isbranch(int op)
{
    return op >= VOP_EQ && op <= VOP_GEF;
}

static int vpush_work(vctx* c, int idx)
{
    if (c->workN >= c->workCap)
    {
        int  ncap = c->workCap ? c->workCap * 2 : 64;
        int* nw   = (int*)realloc(c->work, (size_t)ncap * sizeof(int));
        if (!nw)
        {
            return vfail(c, VM_VERIFY_INVALID, idx,
                         "out of memory during verification");
        }
        c->work    = nw;
        c->workCap = ncap;
    }
    c->work[c->workN++] = idx;
    return 0;
}

/* Merge an incoming frame into the fixed point state of instruction idx.
 * Returns 0 on success, VM_VERIFY_INVALID on a height conflict. */
static int vmerge(vctx* c, int idx, int height, const vset* slots)
{
    vnode* n;
    int    k;
    int    changed = 0;

    if (height < 0 || height > VMV_MAX_SLOTS)
    {
        return vfail(c, VM_VERIFY_INVALID, idx,
                     "operand stack height %d exceeds %d slots", height,
                     VMV_MAX_SLOTS);
    }
    n = &c->nodes[idx];
    if (!n->visited)
    {
        n->visited = 1;
        n->height  = height;
        n->slots   = NULL;
        if (height > 0)
        {
            n->slots = (vset*)malloc((size_t)height * sizeof(vset));
            if (!n->slots)
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "out of memory during verification");
            }
            memcpy(n->slots, slots, (size_t)height * sizeof(vset));
        }
        return vpush_work(c, idx);
    }
    if (n->height != height)
    {
        return vfail(c, VM_VERIFY_INVALID, idx,
                     "inconsistent operand stack height at instruction %d "
                     "(%d vs %d)",
                     idx, n->height, height);
    }
    for (k = 0; k < height; ++k)
    {
        vset m = vs_union(&n->slots[k], &slots[k]);
        if (!vs_eq(&m, &n->slots[k]))
        {
            n->slots[k] = m;
            changed     = 1;
        }
    }
    if (changed)
    {
        return vpush_work(c, idx);
    }
    return 0;
}

static int vedge_add(vctx* c, int from, int callee, int weight, int insn)
{
    vedges* el = &c->edges[from];
    int     i;
    for (i = 0; i < el->n; ++i)
    {
        if (el->e[i].callee == callee)
        {
            if (weight > el->e[i].weight)
            {
                el->e[i].weight = weight;
                el->e[i].insn   = insn;
            }
            return 0;
        }
    }
    if (el->n >= el->cap)
    {
        int    ncap = el->cap ? el->cap * 2 : 8;
        vedge* ne =
            (vedge*)realloc(el->e, (size_t)ncap * sizeof(vedge));
        if (!ne)
        {
            return vfail(c, VM_VERIFY_INVALID, insn,
                         "out of memory during verification");
        }
        el->e   = ne;
        el->cap = ncap;
    }
    el->e[el->n].callee = callee;
    el->e[el->n].weight = weight;
    el->e[el->n].insn   = insn;
    el->n++;
    return 0;
}

static int vcheck_entry_frame(vctx* c, int proc)
{
    int f = c->frameOfProc[proc];
    if (f < 0)
    {
        return vfail(c, VM_VERIFY_INVALID, c->procStart[proc],
                     "procedure entry has invalid frame size");
    }
    return 0;
}

static int vfallthrough(vctx* c, int idx, int height, const vset* slots)
{
    int proc = c->code[idx].proc;
    int next = idx + 1;
    if (next >= c->procEnd[proc])
    {
        return vfail(c, VM_VERIFY_INVALID, idx,
                     "control falls off procedure at instruction %d", idx);
    }
    return vmerge(c, next, height, slots);
}

/* ------------------------------------------------------------------------- */
/* Header validation and decoding.                                           */
/* ------------------------------------------------------------------------- */

static int vmv_decode(vctx* c)
{
    const uint8_t* p;
    int32_t        magic, icount, coff, clen, doff, dlen, llen, blen;
    int            i;
    size_t         pos;

    if (!c->data)
    {
        return vfail(c, VM_VERIFY_INVALID, -1, "null image pointer");
    }
    if (c->len < VMV_HEADER)
    {
        return vfail(c, VM_VERIFY_INVALID, -1,
                     "image is shorter than the header");
    }
    if (c->len > (size_t)VM_MAX_IMAGE_SIZE)
    {
        return vfail(c, VM_VERIFY_INVALID, -1, "image exceeds maximum size");
    }

    magic  = vmv_rdi32(c->data + 0);
    icount = vmv_rdi32(c->data + 4);
    coff   = vmv_rdi32(c->data + 8);
    clen   = vmv_rdi32(c->data + 12);
    doff   = vmv_rdi32(c->data + 16);
    dlen   = vmv_rdi32(c->data + 20);
    llen   = vmv_rdi32(c->data + 24);
    blen   = vmv_rdi32(c->data + 28);

    if ((uint32_t)magic != (uint32_t)VM_MAGIC)
    {
        return vfail(c, VM_VERIFY_INVALID, -1, "invalid magic number");
    }
    if (icount <= 0)
    {
        return vfail(c, VM_VERIFY_INVALID, -1,
                     "instruction count must be positive");
    }
    if (coff < 0 || clen < 0 || doff < 0 || dlen < 0 || llen < 0 || blen < 0)
    {
        return vfail(c, VM_VERIFY_INVALID, -1,
                     "negative segment length or offset");
    }
    if (coff < VMV_HEADER || doff < VMV_HEADER)
    {
        return vfail(c, VM_VERIFY_INVALID, -1,
                     "segment starts overlap the header");
    }
    if ((dlen & 3) != 0)
    {
        return vfail(c, VM_VERIFY_INVALID, -1,
                     "data segment length is not a multiple of four");
    }
    if (blen > VMV_MAX_BSS)
    {
        return vfail(c, VM_VERIFY_INVALID, -1, "bss segment is too large");
    }
    if ((int64_t)coff + (int64_t)clen > (int64_t)c->len)
    {
        return vfail(c, VM_VERIFY_INVALID, -1,
                     "code segment exceeds image size");
    }
    if ((int64_t)doff + (int64_t)dlen + (int64_t)llen > (int64_t)c->len)
    {
        return vfail(c, VM_VERIFY_INVALID, -1,
                     "data segment exceeds image size");
    }
    if (clen > 0 && (int64_t)dlen + (int64_t)llen > 0)
    {
        int64_t cend = (int64_t)coff + clen;
        int64_t dend = (int64_t)doff + dlen + llen;
        if ((int64_t)coff < dend && (int64_t)doff < cend)
        {
            return vfail(c, VM_VERIFY_INVALID, -1,
                         "code and data segments overlap");
        }
    }
    if (icount > clen)
    {
        return vfail(c, VM_VERIFY_INVALID, -1,
                     "instruction count exceeds code length");
    }

    c->count = icount;
    c->code  = (vinsn*)malloc((size_t)c->count * sizeof(vinsn));
    if (!c->code)
    {
        return vfail(c, VM_VERIFY_INVALID, -1,
                     "out of memory during verification");
    }

    p   = c->data + coff;
    pos = 0;
    for (i = 0; i < c->count; ++i)
    {
        unsigned char op;
        size_t        remaining = (size_t)clen - pos;
        if (pos >= (size_t)clen)
        {
            return vfail(c, VM_VERIFY_INVALID, i,
                         "truncated instruction %d", i);
        }
        op = p[pos++];
        if (op == VOP_UNDEF || op >= VOP_MAX)
        {
            return vfail(c, VM_VERIFY_INVALID, i, "invalid opcode 0x%02x",
                         (unsigned)op);
        }
        c->code[i].op   = op;
        c->code[i].imm  = 0;
        c->code[i].proc = -1;
        remaining       = (size_t)clen - pos;
        if (vmv_isfour(op))
        {
            if (remaining < 4)
            {
                return vfail(c, VM_VERIFY_INVALID, i,
                             "truncated instruction %d immediate", i);
            }
            c->code[i].imm = vmv_rdi32(p + pos);
            pos += 4;
        }
        else if (op == VOP_ARG)
        {
            if (remaining < 1)
            {
                return vfail(c, VM_VERIFY_INVALID, i,
                             "truncated instruction %d immediate", i);
            }
            c->code[i].imm = (int32_t)p[pos++];
        }
    }
    if (pos != (size_t)clen)
    {
        return vfail(c, VM_VERIFY_INVALID, -1,
                     "code length is not exactly consumed by %d instructions",
                     c->count);
    }
    return 0;
}

static int vmv_partition(vctx* c)
{
    int i, np = 0, cur = -1;

    c->procStart = (int*)malloc((size_t)c->count * sizeof(int));
    c->procEnd   = (int*)malloc((size_t)c->count * sizeof(int));
    if (!c->procStart || !c->procEnd)
    {
        return vfail(c, VM_VERIFY_INVALID, -1,
                     "out of memory during verification");
    }
    for (i = 0; i < c->count; ++i)
    {
        if (c->code[i].op == VOP_ENTER)
        {
            c->procStart[np] = i;
            cur              = np;
            np++;
        }
        if (cur < 0)
        {
            return vfail(c, VM_VERIFY_INVALID, i,
                         "instruction 0 must be ENTER");
        }
        c->code[i].proc  = cur;
        c->procEnd[cur] = i + 1;
    }
    if (c->code[0].op != VOP_ENTER)
    {
        return vfail(c, VM_VERIFY_INVALID, 0, "instruction 0 must be ENTER");
    }
    c->procCount = np;

    c->frameOfProc = (int*)malloc((size_t)np * sizeof(int));
    if (!c->frameOfProc)
    {
        return vfail(c, VM_VERIFY_INVALID, -1,
                     "out of memory during verification");
    }
    for (i = 0; i < np; ++i)
    {
        int f = c->code[c->procStart[i]].imm;
        if (f < 0 || (f & 3) != 0)
        {
            /* Unreachable procedures are decoded but need not have valid
             * stack flow; their frame size only matters once reached. */
            c->frameOfProc[i] = -1;
            continue;
        }
        c->frameOfProc[i] = f;
    }
    return 0;
}

/* Structurally invalid direct branch operands are rejected even when the
 * containing procedure is unreachable. */
static int vmv_check_branches(vctx* c)
{
    int i;
    for (i = 0; i < c->count; ++i)
    {
        if (vmv_isbranch(c->code[i].op))
        {
            int t = c->code[i].imm;
            if (t < 0 || t >= c->count)
            {
                return vfail(c, VM_VERIFY_INVALID, i,
                             "conditional branch target %d out of range", t);
            }
            if (c->code[t].proc != c->code[i].proc)
            {
                return vfail(c, VM_VERIFY_INVALID, i,
                             "conditional branch jumps into another "
                             "procedure");
            }
        }
    }
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Stack flow dataflow.                                                      */
/* ------------------------------------------------------------------------- */

static int vmv_run(vctx* c)
{
    c->nodes        = (vnode*)calloc((size_t)c->count, sizeof(vnode));
    c->edges        = (vedges*)calloc((size_t)c->procCount, sizeof(vedges));
    c->reachable    = (unsigned char*)calloc((size_t)c->procCount, 1);
    c->localPeak    = (int*)calloc((size_t)c->procCount, sizeof(int));
    if (!c->nodes || !c->edges || !c->reachable || !c->localPeak)
    {
        return vfail(c, VM_VERIFY_INVALID, -1,
                     "out of memory during verification");
    }
    c->reachable[0] = 1;
    if (vcheck_entry_frame(c, 0) != 0)
    {
        return VM_VERIFY_INVALID;
    }
    {
        vset empty;
        empty.unknown = 0;
        empty.n       = 0;
        if (vmerge(c, 0, 0, &empty) != 0)
        {
            return VM_VERIFY_INVALID;
        }
    }

    while (c->workN > 0)
    {
        int          idx = c->work[--c->workN];
        vnode*       nd  = &c->nodes[idx];
        int          h   = nd->height;
        int          op  = c->code[idx].op;
        int          proc = c->code[idx].proc;
        vset         cur[VMV_MAX_SLOTS + 1];
        int          rc;

        if (h < 0 || h > VMV_MAX_SLOTS)
        {
            return vfail(c, VM_VERIFY_INVALID, idx,
                         "invalid operand stack height");
        }
        if (h > 0)
        {
            memcpy(cur, nd->slots, (size_t)h * sizeof(vset));
        }
        if (h > c->localPeak[proc])
        {
            c->localPeak[proc] = h;
        }

        switch (op)
        {
        case VOP_ENTER:
        case VOP_IGNORE:
        case VOP_BREAK:
            rc = vfallthrough(c, idx, h, cur);
            break;

        case VOP_PUSH:
            if (h + 1 > VMV_MAX_SLOTS)
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "operand stack exceeds %d slots",
                             VMV_MAX_SLOTS);
            }
            cur[h++] = vs_unknown();
            rc       = vfallthrough(c, idx, h, cur);
            break;

        case VOP_POP:
            if (h < 1)
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "operand stack underflow");
            }
            h--;
            rc = vfallthrough(c, idx, h, cur);
            break;

        case VOP_CONST:
            if (h + 1 > VMV_MAX_SLOTS)
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "operand stack exceeds %d slots",
                             VMV_MAX_SLOTS);
            }
            cur[h++] = vs_one((uint32_t)c->code[idx].imm);
            rc       = vfallthrough(c, idx, h, cur);
            break;

        case VOP_LOCAL:
            if (h + 1 > VMV_MAX_SLOTS)
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "operand stack exceeds %d slots",
                             VMV_MAX_SLOTS);
            }
            cur[h++] = vs_unknown();
            rc       = vfallthrough(c, idx, h, cur);
            break;

        case VOP_LEAVE:
            if (h != 1)
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "LEAVE returns %d values, expected exactly one",
                             h);
            }
            if (c->frameOfProc[proc] < 0 ||
                (c->frameOfProc[proc] & 3) != 0 ||
                c->code[idx].imm != c->frameOfProc[proc])
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "LEAVE frame size %d does not match ENTER "
                             "frame size %d",
                             c->code[idx].imm, c->frameOfProc[proc]);
            }
            rc = 0; /* terminator */
            break;

        case VOP_JUMP:
        {
            vset tset;
            int  k;
            if (h < 1)
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "operand stack underflow");
            }
            tset = cur[h - 1];
            h--;
            rc = 0;
            if (!tset.unknown)
            {
                /* Targets are validated after the stack sets converge; only
                 * feasible same-procedure targets are propagated here. */
                for (k = 0; k < tset.n && rc == 0; ++k)
                {
                    int32_t t = (int32_t)tset.v[k];
                    if (t >= 0 && t < c->count &&
                        c->code[t].proc == proc)
                    {
                        rc = vmerge(c, (int)t, h, cur);
                    }
                }
            }
            break;
        }

        case VOP_CALL:
        {
            vset tset;
            int  k;
            if (h < 1)
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "operand stack underflow");
            }
            tset = cur[h - 1];
            rc   = 0;
            if (!tset.unknown)
            {
                for (k = 0; k < tset.n && rc == 0; ++k)
                {
                    int32_t t = (int32_t)tset.v[k];
                    int     callee;
                    if (t < 0)
                    {
                        continue; /* system call id, returns one unknown */
                    }
                    if (t >= c->count || c->code[t].op != VOP_ENTER)
                    {
                        continue; /* reported after convergence */
                    }
                    callee               = c->code[t].proc;
                    c->reachable[callee] = 1;
                    if (vcheck_entry_frame(c, callee) != 0)
                    {
                        return VM_VERIFY_INVALID;
                    }                    if (vedge_add(c, proc, callee, h - 1, idx) != 0)
                    {
                        return VM_VERIFY_INVALID;
                    }
                    {
                        vset empty;
                        empty.unknown = 0;
                        empty.n       = 0;
                        rc = vmerge(c, c->procStart[callee], 0, &empty);
                    }
                }
            }
            if (rc != 0)
            {
                break;
            }
            cur[h - 1] = vs_unknown(); /* single return value */
            rc         = vfallthrough(c, idx, h, cur);
            break;
        }

        case VOP_EQ:
        case VOP_NE:
        case VOP_LTI:
        case VOP_LEI:
        case VOP_GTI:
        case VOP_GEI:
        case VOP_LTU:
        case VOP_LEU:
        case VOP_GTU:
        case VOP_GEU:
        case VOP_EQF:
        case VOP_NEF:
        case VOP_LTF:
        case VOP_LEF:
        case VOP_GTF:
        case VOP_GEF:
            if (h < 2)
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "operand stack underflow");
            }
            h -= 2;
            /* Both successors participate; conditions are not pruned. */
            rc = vmerge(c, c->code[idx].imm, h, cur);
            if (rc == 0)
            {
                rc = vfallthrough(c, idx, h, cur);
            }
            break;

        case VOP_LOAD1:
        case VOP_LOAD2:
        case VOP_LOAD4:
            if (h < 1)
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "operand stack underflow");
            }
            cur[h - 1] = vs_unknown();
            rc         = vfallthrough(c, idx, h, cur);
            break;

        case VOP_STORE1:
        case VOP_STORE2:
        case VOP_STORE4:
        case VOP_BLOCK_COPY:
            if (h < 2)
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "operand stack underflow");
            }
            h -= 2;
            rc = vfallthrough(c, idx, h, cur);
            break;

        case VOP_ARG:
            if (h < 1)
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "operand stack underflow");
            }
            h--;
            rc = vfallthrough(c, idx, h, cur);
            break;

        case VOP_NEGI:
        case VOP_BCOM:
        case VOP_SEX8:
        case VOP_SEX16:
            if (h < 1)
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "operand stack underflow");
            }
            cur[h - 1] = vs_unop(op, &cur[h - 1]);
            rc         = vfallthrough(c, idx, h, cur);
            break;

        case VOP_NEGF:
        case VOP_CVIF:
        case VOP_CVFI:
            if (h < 1)
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "operand stack underflow");
            }
            cur[h - 1] = vs_unknown();
            rc         = vfallthrough(c, idx, h, cur);
            break;

        case VOP_ADD:
        case VOP_SUB:
        case VOP_BAND:
        case VOP_BOR:
        case VOP_BXOR:
            if (h < 2)
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "operand stack underflow");
            }
            cur[h - 2] = vs_binop(op, &cur[h - 2], &cur[h - 1]);
            h--;
            rc = vfallthrough(c, idx, h, cur);
            break;

        case VOP_LSH:
        case VOP_RSHU:
            if (h < 2)
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "operand stack underflow");
            }
            cur[h - 2] = vs_shift(op, &cur[h - 2], &cur[h - 1]);
            h--;
            rc = vfallthrough(c, idx, h, cur);
            break;

        case VOP_DIVI:
        case VOP_DIVU:
        case VOP_MODI:
        case VOP_MODU:
        case VOP_MULI:
        case VOP_MULU:
        case VOP_RSHI:
        case VOP_ADDF:
        case VOP_SUBF:
        case VOP_DIVF:
        case VOP_MULF:
            if (h < 2)
            {
                return vfail(c, VM_VERIFY_INVALID, idx,
                             "operand stack underflow");
            }
            cur[h - 2] = vs_unknown();
            h--;
            rc = vfallthrough(c, idx, h, cur);
            break;

        default:
            return vfail(c, VM_VERIFY_INVALID, idx, "unhandled opcode %d",
                         op);
        }
        if (rc != 0)
        {
            return rc;
        }
    }
    return 0;
}

/* After the stack dataflow converged, re-check every reachable indirect
 * control transfer against its final target set. */
static int vmv_check_control_after(vctx* c)
{
    int idx;
    for (idx = 0; idx < c->count; ++idx)
    {
        vnode* n = &c->nodes[idx];
        int    op = c->code[idx].op;
        int    proc;
        vset   tset;
        int    k;
        if (!n->visited)
        {
            continue;
        }
        if (op != VOP_CALL && op != VOP_JUMP)
        {
            continue;
        }
        if (n->height < 1)
        {
            continue; /* underflow already reported */
        }
        proc = c->code[idx].proc;
        tset = n->slots[n->height - 1];
        if (tset.unknown)
        {
            return vfail(c, VM_VERIFY_UNPROVEN, idx,
                         op == VOP_CALL ? "call target is unknown"
                                        : "indirect jump target is unknown");
        }
        for (k = 0; k < tset.n; ++k)
        {
            int32_t t = (int32_t)tset.v[k];
            if (op == VOP_CALL)
            {
                if (t < 0)
                {
                    continue;
                }
                if (t >= c->count || c->code[t].op != VOP_ENTER)
                {
                    return vfail(c, VM_VERIFY_INVALID, idx,
                                 "call target %d is not a procedure entry",
                                 (int)t);
                }
            }
            else
            {
                if (t < 0 || t >= c->count || c->code[t].proc != proc)
                {
                    return vfail(c, VM_VERIFY_INVALID, idx,
                                 "indirect jump target %d is not in the "
                                 "procedure",
                                 (int)t);
                }
            }
        }
    }
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Procedure summaries, recursion and peak.                                  */
/* ------------------------------------------------------------------------- */

typedef struct {
    int* cto;
    int* cw;
    int* cinsn;
} cedges;

static int vmv_summarize(vctx* c)
{
    int  P = c->procCount;
    int  i, k;
    int* comp   = NULL;
    int* order  = NULL;
    int* stk    = NULL;
    char* seen   = NULL;
    int* rstart = NULL;
    int* rfill  = NULL;
    int* rcnt   = NULL;
    int* radj   = NULL;
    int  on = 0, total = 0, cid = 0;
    int* clp    = NULL;
    int* ceoff  = NULL;
    int* cecnt  = NULL;
    cedges ce;
    int  cecount = 0;
    int* indeg  = NULL;
    int* queue  = NULL;
    int* topo   = NULL;
    int  qh = 0, qt = 0, tn = 0;
    int* F      = NULL;
    int  rc     = VM_VERIFY_OK;
    int  root;

    ce.cto = ce.cw = ce.cinsn = NULL;
    comp  = (int*)malloc((size_t)P * sizeof(int));
    order = (int*)malloc((size_t)P * sizeof(int));
    stk   = (int*)malloc((size_t)P * sizeof(int));
    seen  = (char*)calloc((size_t)P, 1);
    if (!comp || !order || !stk || !seen)
    {
        rc = vfail(c, VM_VERIFY_INVALID, -1,
                   "out of memory during verification");
        goto done;
    }
    for (i = 0; i < P; ++i)
    {
        comp[i] = -1;
    }

    /* Kosaraju pass 1: finish order over reachable procedures. */
    for (i = 0; i < P; ++i)
    {
        if (!c->reachable[i] || seen[i])
        {
            continue;
        }
        seen[i] = 1;
        stk[0]  = i;
        {
            int  top  = 0;
            int* epos = (int*)calloc((size_t)P, sizeof(int));
            if (!epos)
            {
                rc = vfail(c, VM_VERIFY_INVALID, -1,
                           "out of memory during verification");
                goto done;
            }
            while (top >= 0)
            {
                int u = stk[top];
                if (epos[u] < c->edges[u].n)
                {
                    int v = c->edges[u].e[epos[u]].callee;
                    epos[u]++;
                    if (!seen[v])
                    {
                        seen[v] = 1;
                        stk[++top] = v;
                    }
                }
                else
                {
                    order[on++] = u;
                    top--;
                }
            }
            free(epos);
        }
    }

    /* Reverse adjacency for pass 2. */
    rcnt = (int*)calloc((size_t)P, sizeof(int));
    if (!rcnt)
    {
        rc = vfail(c, VM_VERIFY_INVALID, -1,
                   "out of memory during verification");
        goto done;
    }
    for (i = 0; i < P; ++i)
    {
        if (!c->reachable[i])
        {
            continue;
        }
        for (k = 0; k < c->edges[i].n; ++k)
        {
            rcnt[c->edges[i].e[k].callee]++;
            total++;
        }
    }
    rstart = (int*)malloc((size_t)(P + 1) * sizeof(int));
    rfill  = (int*)malloc((size_t)(P + 1) * sizeof(int));
    radj   = (int*)malloc((size_t)(total ? total : 1) * sizeof(int));
    if (!rstart || !rfill || !radj)
    {
        rc = vfail(c, VM_VERIFY_INVALID, -1,
                   "out of memory during verification");
        goto done;
    }
    rstart[0] = 0;
    for (i = 0; i < P; ++i)
    {
        rstart[i + 1] = rstart[i] + rcnt[i];
    }
    for (i = 0; i < P; ++i)
    {
        rfill[i] = rstart[i];
    }
    for (i = 0; i < P; ++i)
    {
        if (!c->reachable[i])
        {
            continue;
        }
        for (k = 0; k < c->edges[i].n; ++k)
        {
            int v          = c->edges[i].e[k].callee;
            radj[rfill[v]++] = i;
        }
    }

    /* Pass 2: assign components in reverse finish order. */
    for (i = on - 1; i >= 0; --i)
    {
        int u = order[i];
        if (comp[u] >= 0)
        {
            continue;
        }
        comp[u] = cid;
        {
            int top = 0;
            stk[0]  = u;
            while (top >= 0)
            {
                int x = stk[top--];
                int j;
                for (j = rstart[x]; j < rstart[x + 1]; ++j)
                {
                    int v = radj[j];
                    if (comp[v] < 0)
                    {
                        comp[v] = cid;
                        stk[++top] = v;
                    }
                }
            }
        }
        cid++;
    }

    clp   = (int*)calloc((size_t)cid, sizeof(int));
    ceoff = (int*)calloc((size_t)(cid + 1), sizeof(int));
    cecnt = (int*)calloc((size_t)cid, sizeof(int));
    indeg = (int*)calloc((size_t)cid, sizeof(int));
    queue = (int*)malloc((size_t)cid * sizeof(int));
    topo  = (int*)malloc((size_t)cid * sizeof(int));
    F     = (int*)calloc((size_t)cid, sizeof(int));
    if (!clp || !ceoff || !cecnt || !indeg || !queue || !topo || !F)
    {
        rc = vfail(c, VM_VERIFY_INVALID, -1,
                   "out of memory during verification");
        goto done;
    }

    /* Local peaks and cycle growth detection. */
    for (i = 0; i < P; ++i)
    {
        if (!c->reachable[i])
        {
            continue;
        }
        if (c->localPeak[i] > clp[comp[i]])
        {
            clp[comp[i]] = c->localPeak[i];
        }
        for (k = 0; k < c->edges[i].n; ++k)
        {
            int v = c->edges[i].e[k].callee;
            if (comp[v] == comp[i] && c->edges[i].e[k].weight > 0)
            {
                rc = vfail(c, VM_VERIFY_UNPROVEN, c->edges[i].e[k].insn,
                           "recursive cycle accumulates suspended stack "
                           "values");
                goto done;
            }
        }
    }

    /* Compact inter-component edges. */
    for (i = 0; i < P; ++i)
    {
        if (!c->reachable[i])
        {
            continue;
        }
        for (k = 0; k < c->edges[i].n; ++k)
        {
            int v = c->edges[i].e[k].callee;
            if (comp[v] != comp[i])
            {
                cecnt[comp[i]]++;
                cecount++;
            }
        }
    }
    ceoff[0] = 0;
    for (i = 0; i < cid; ++i)
    {
        ceoff[i + 1] = ceoff[i] + cecnt[i];
    }
    ce.cto   = (int*)malloc((size_t)(cecount ? cecount : 1) * sizeof(int));
    ce.cw    = (int*)malloc((size_t)(cecount ? cecount : 1) * sizeof(int));
    ce.cinsn = (int*)malloc((size_t)(cecount ? cecount : 1) * sizeof(int));
    if (!ce.cto || !ce.cw || !ce.cinsn)
    {
        rc = vfail(c, VM_VERIFY_INVALID, -1,
                   "out of memory during verification");
        goto done;
    }
    {
        int* fill = (int*)malloc((size_t)cid * sizeof(int));
        if (!fill)
        {
            rc = vfail(c, VM_VERIFY_INVALID, -1,
                       "out of memory during verification");
            goto done;
        }
        for (i = 0; i < cid; ++i)
        {
            fill[i] = ceoff[i];
        }
        for (i = 0; i < P; ++i)
        {
            if (!c->reachable[i])
            {
                continue;
            }
            for (k = 0; k < c->edges[i].n; ++k)
            {
                int v = c->edges[i].e[k].callee;
                int a = comp[i];
                if (comp[v] == a)
                {
                    continue;
                }
                {
                    int at       = fill[a]++;
                    ce.cto[at]   = comp[v];
                    ce.cw[at]    = c->edges[i].e[k].weight;
                    ce.cinsn[at] = c->edges[i].e[k].insn;
                }
            }
        }
        free(fill);
    }
    for (i = 0; i < cecount; ++i)
    {
        indeg[ce.cto[i]]++;
    }
    for (i = 0; i < cid; ++i)
    {
        if (indeg[i] == 0)
        {
            queue[qt++] = i;
        }
    }
    while (qh < qt)
    {
        int a = queue[qh++];
        topo[tn++] = a;
        for (i = ceoff[a]; i < ceoff[a + 1]; ++i)
        {
            if (--indeg[ce.cto[i]] == 0)
            {
                queue[qt++] = ce.cto[i];
            }
        }
    }
    if (tn != cid)
    {
        rc = vfail(c, VM_VERIFY_INVALID, -1,
                   "internal component ordering failure");
        goto done;
    }

    /* Sinks first: a callee's peak is added to the caller's depth minus one. */
    for (i = tn - 1; i >= 0; --i)
    {
        int a    = topo[i];
        int best = clp[a];
        for (k = ceoff[a]; k < ceoff[a + 1]; ++k)
        {
            int cand = ce.cw[k] + F[ce.cto[k]];
            if (cand > VMV_MAX_SLOTS)
            {
                rc = vfail(c, VM_VERIFY_INVALID, ce.cinsn[k],
                           "operand peak exceeds %d slots across a call",
                           VMV_MAX_SLOTS);
                goto done;
            }
            if (cand > best)
            {
                best = cand;
            }
        }
        F[a] = best;
    }

    root = comp[0];
    c->peak = (unsigned)F[root];
    if (c->peak > (unsigned)VMV_MAX_SLOTS)
    {
        rc = vfail(c, VM_VERIFY_INVALID, 0,
                   "operand peak exceeds %d slots", VMV_MAX_SLOTS);
        goto done;
    }
    c->procedures = 0;
    for (i = 0; i < P; ++i)
    {
        if (c->reachable[i])
        {
            c->procedures++;
        }
    }

done:
    free(comp);
    free(order);
    free(stk);
    free(seen);
    free(rcnt);
    free(rstart);
    free(rfill);
    free(radj);
    free(clp);
    free(ceoff);
    free(cecnt);
    free(indeg);
    free(queue);
    free(topo);
    free(F);
    free(ce.cto);
    free(ce.cw);
    free(ce.cinsn);
    return rc;
}

/* ------------------------------------------------------------------------- */
/* Cleanup and public entry points.                                          */
/* ------------------------------------------------------------------------- */

static void vmv_cleanup(vctx* c)
{
    int i;
    if (c->nodes)
    {
        for (i = 0; i < c->count; ++i)
        {
            free(c->nodes[i].slots);
        }
    }
    if (c->edges)
    {
        for (i = 0; i < c->procCount; ++i)
        {
            free(c->edges[i].e);
        }
    }
    free(c->code);
    free(c->procStart);
    free(c->procEnd);
    free(c->frameOfProc);
    free(c->nodes);
    free(c->work);
    free(c->edges);
    free(c->reachable);
    free(c->localPeak);
    memset(c, 0, sizeof(*c));
}

int VM_VerifyQVM(const uint8_t* data, size_t len, vmVerifyReport* report)
{
    vctx c;
    int  rc;

    if (!report)
    {
        return VM_VERIFY_INVALID;
    }
    memset(report, 0, sizeof(*report));
    report->instruction = -1;

    memset(&c, 0, sizeof(c));
    c.data = data;
    c.len  = len;
    c.rep  = report;

    rc = vmv_decode(&c);
    if (rc == VM_VERIFY_OK)
    {
        rc = vmv_partition(&c);
    }
    if (rc == VM_VERIFY_OK)
    {
        rc = vmv_check_branches(&c);
    }
    if (rc == VM_VERIFY_OK)
    {
        rc = vmv_run(&c);
    }
    if (rc == VM_VERIFY_OK)
    {
        rc = vmv_check_control_after(&c);
    }
    if (rc == VM_VERIFY_OK)
    {
        rc = vmv_summarize(&c);
    }
    if (rc == VM_VERIFY_OK)
    {
        report->instruction  = -1;
        report->operand_peak = c.peak;
        report->procedures   = c.procedures;
        report->reason[0]    = 0;
    }
    vmv_cleanup(&c);
    return rc;
}

int VM_CreateVerified(vm_t* vm, const char* name, const uint8_t* data,
                      size_t len, intptr_t (*systemCalls)(vm_t*, intptr_t*),
                      vmVerifyReport* report)
{
    uint8_t* copy;
    int      rc;

    if (!report)
    {
        return VM_VERIFY_INVALID;
    }
    if (!vm)
    {
        memset(report, 0, sizeof(*report));
        report->instruction = -1;
        strncpy(report->reason, "null vm", sizeof(report->reason) - 1);
        return VM_VERIFY_INVALID;
    }
    if (!name || !data || !systemCalls)
    {
        memset(report, 0, sizeof(*report));
        report->instruction = -1;
        report->operand_peak = 0;
        report->procedures   = 0;
        strncpy(report->reason, "null required argument",
                sizeof(report->reason) - 1);
        return VM_VERIFY_INVALID;
    }

    rc = VM_VerifyQVM(data, len, report);
    if (rc != VM_VERIFY_OK)
    {
        /* Verification rejection: vm, host allocation and system calls are
         * untouched. */
        return rc;
    }

    /* The original loader byte-swaps the header in place, so hand it a
     * private writable copy; the caller's bytes stay immutable. */
    copy = (uint8_t*)malloc(len ? len : 1);
    if (!copy)
    {
        memset(report, 0, sizeof(*report));
        report->instruction  = -1;
        report->operand_peak = 0;
        report->procedures   = 0;
        strncpy(report->reason, "allocation of image copy failed",
                sizeof(report->reason) - 1);
        return VM_VERIFY_INVALID;
    }
    memcpy(copy, data, len);

    rc = VM_Create(vm, name, copy, (int)len, systemCalls);
    free(copy);

    if (rc != 0)
    {
        /* VM_Create/VM_Free already released their buffers; make sure the
         * caller sees the incoming all-zero state and a clean report. */
        memset(vm, 0, sizeof(*vm));
        memset(report, 0, sizeof(*report));
        report->instruction  = -1;
        report->operand_peak = 0;
        report->procedures   = 0;
        strncpy(report->reason,
                "creation failed after successful verification",
                sizeof(report->reason) - 1);
        return VM_VERIFY_INVALID;
    }
    return VM_VERIFY_OK;
}
