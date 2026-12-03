/*
 * Copyright (C) 2026 h264bsd partition extension
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/*------------------------------------------------------------------------------

    Data partitioning input layer for h264bsd.

    The module accumulates NAL units of types 2 (DPA / A: slice header and
    macroblock control syntax), 3 (DPB / B: intra residual) and 4 (DPC / C:
    inter residual) per access unit tag.  At End() the partitions are merged
    back into ordinary per-slice slice NAL units by walking the A control
    syntax and splicing the exact residual bit ranges taken from B/C at the
    matching macroblock positions (H.264 7.3.2.9 / 7.4.2.9).  The residual
    walks use the same CAVLC block grammar and neighbour totalCoeff context
    as the production decoder, so nC is derived continuously across the B/C
    readers instead of restarting per partition.

    The merged NALs are then fed to the unchanged h264bsdDecode entry point,
    which performs prediction, inverse transform, deblocking, POC and DPB
    commit.  All merge/validation work happens on private scratch buffers;
    the committed decoder state is only touched once a candidate merge is
    fully built, and a failed decode rolls the per-picture scratch state back
    so the caller can retry with a fresh tag.

    Association of B/C NALs to slices is deterministic: A slices are ordered
    by first_mb_in_slice and assigned slice ids 0..n-1; the k-th B (resp. C)
    NAL in arrival order belongs to the k-th canonical slice that declares
    that residual category.  This is the only association a Push-only API
    (no slice id argument) can provide, and it makes arbitrary interleaving
    of the three partition kinds and out-of-order A delivery safe.

------------------------------------------------------------------------------*/

#include "h264bsd_partition.h"

#include "h264bsd_decoder.h"
#include "h264bsd_nal_unit.h"
#include "h264bsd_slice_header.h"
#include "h264bsd_macroblock_layer.h"
#include "h264bsd_cavlc.h"
#include "h264bsd_neighbour.h"
#include "h264bsd_vlc.h"
#include "h264bsd_util.h"

#include <stdlib.h>
#include <string.h>

/* public return codes (see h264bsd_partition.h) */
#define DP_RC_OK       0u
#define DP_RC_END_OK   1u
#define DP_RC_ERROR    2u

#define DP_NAL_A       2u   /* data partition A (control) */
#define DP_NAL_B       3u   /* data partition B (intra residual) */
#define DP_NAL_C       4u   /* data partition C (inter residual) */

#define DP_MAX_BYTES   1048576u

#define DP_I16_FIRST   I_16x16_0_0_0   /* 7 */
#define DP_I16_LAST    I_16x16_3_2_1   /* 30 */

#define DP_BAD_MB      0xFFFFFFFFu

typedef struct
{
    u8  *raw;        /* complete NAL as pushed (header + EBSP), copied */
    u32  rawLen;
    u8  *rbsp;       /* emulation-prevention removed copy, incl. header byte */
    u32  rbspLen;
    u8   kind;       /* 2/3/4 */
    u8   refIdc;
    u32  seq;        /* push order within the AU */
    u32  firstMb;    /* A only: first_mb_in_slice, DP_BAD_MB if not parsed */
} DpNal;

typedef struct
{
    u32  addr;       /* macroblock address (raster, single slice group) */
    u32  slice;      /* canonical slice id, 0 based, first_mb order */
    u32  mbType;     /* mbType_e */
    u32  cbp;
    u32  coded;      /* 1 if an A macroblock_layer control was parsed */
    u8   part;       /* 0 no residual, DP_NAL_B or DP_NAL_C */
    u32  ctrlEnd;    /* bit offset in A rbsp right after control syntax */
    DpNal *chunkNal; /* matched B/C NAL */
    u32  chunkStart; /* bit offset in chunkNal->rbsp of the residual */
    u32  chunkEnd;
} DpMb;

typedef struct
{
    DpNal      *a;
    sliceHeader_t sh;
    u32         sid;
    u32         firstMb;
    u32         lastAddr;
    u32        *addrs;  /* MB addresses in A stream order */
    u32         nMb;
    u32         trailBit; /* A rbsp bit offset of RBSP trailing bits */
    DpNal      *b;
    DpNal      *c;
    strmData_t  bStrm;
    strmData_t  cStrm;
} DpSlice;

typedef struct DpSession
{
    storage_t  *st;
    uint64_t    tag;
    u32         picId;
    u32         maxBytes;
    u32         usedBytes;
    u32         internal;   /* >0 while re-entering h264bsdDecode from End */

    DpNal      *nals;
    u32         nNals;
    u32         capNals;
    u32         seq;

    u32         picSize;
    DpSlice    *sl;
    u32         nSl;
    DpMb       *mb;         /* indexed by macroblock address */
} DpSession;

typedef struct DpLink
{
    uint64_t   lastTag;
    u32        hasLast;
    DpSession *active;
} DpLink;

/*------------------------------------------------------------------------------
 * small dynamic bit writer (MSB first), used to assemble merged slice NALs
 *----------------------------------------------------------------------------*/

typedef struct
{
    u8  *d;
    u32  cap;
    u32  bits;
} DpBW;

static void dpBwInit(DpBW *w) { w->d = NULL; w->cap = 0; w->bits = 0; }

static u32 dpBwEnsure(DpBW *w, u32 addBits)
{
    u32 need = (w->bits + addBits + 7u) >> 3;
    if (need > w->cap)
    {
        u32 oldCap = w->cap;
        u32 cap = w->cap ? w->cap : 256u;
        u8 *nd;
        while (cap < need) cap <<= 1;
        nd = (u8*)realloc(w->d, cap);
        if (!nd) return DP_RC_ERROR;
        w->d = nd;
        w->cap = cap;
        memset(w->d + oldCap, 0, cap - oldCap);
    }
    return DP_RC_OK;
}

static void dpBwPut(DpBW *w, u32 val, u32 n)
{
    u32 i;
    if (dpBwEnsure(w, n) != DP_RC_OK)
        return; /* allocation failure surfaces via length checks */
    for (i = n; i-- > 0; )
    {
        u32 byte = w->bits >> 3;
        u32 off  = 7u - (w->bits & 7u);
        if ((val >> i) & 1u)
            w->d[byte] |= (u8)(1u << off);
        else
            w->d[byte] &= (u8)~(1u << off);
        w->bits++;
    }
}

static void dpBwCopyBits(DpBW *w, const u8 *src, u32 srcBit, u32 n)
{
    u32 i;
    for (i = 0; i < n; i++)
    {
        u32 bit = (src[(srcBit + i) >> 3] >>
                   (7u - ((srcBit + i) & 7u))) & 1u;
        dpBwPut(w, bit, 1);
    }
}

static void dpBwFree(DpBW *w) { free(w->d); w->d = NULL; w->cap = w->bits = 0; }

/* Re-insert emulation prevention bytes into a raw RBSP. */
static u8* dpEscape(const u8 *rbsp, u32 len, u32 *outLen)
{
    u32 cap = len + (len >> 2) + 16u;
    u8 *out = (u8*)malloc(cap);
    u32 o = 0, z = 0, i;
    if (!out) return NULL;
    for (i = 0; i < len; i++)
    {
        u8 b = rbsp[i];
        if (z == 2 && b <= 0x03u)
        {
            out[o++] = 0x03;
            z = 0;
        }
        out[o++] = b;
        if (b == 0) z++; else z = 0;
    }
    *outLen = o;
    return out;
}

/* Remove emulation prevention bytes from an EBSP NAL (header included). */
static u8* dpUnescape(const u8 *in, u32 len, u32 *outLen)
{
    u8 *out = (u8*)malloc(len ? len : 1);
    u32 o = 0, z = 0, i;
    if (!out) return NULL;
    for (i = 0; i < len; i++)
    {
        u8 b = in[i];
        if (z == 2 && b == 0x03u)
        {
            /* emulation prevention byte must not be the final byte and the
             * following byte must be <= 3 */
            if (i + 1 >= len || in[i + 1] > 0x03u)
            {
                free(out);
                return NULL;
            }
            z = 0;
            continue;
        }
        if (z == 2 && b <= 0x02u)
        {
            /* illegal 00 00 00/01/02 sequence inside a standalone NAL */
            free(out);
            return NULL;
        }
        out[o++] = b;
        if (b == 0) z++; else z = 0;
    }
    *outLen = o;
    return out;
}

static void dpReaderInit(strmData_t *s, u8 *buf, u32 len, u32 skipBits)
{
    memset(s, 0, sizeof(*s));
    s->pStrmBuffStart = buf;
    s->pStrmCurrPos = buf;
    s->strmBuffSize = len;
    s->bitPosInWord = 0;
    s->strmBuffReadBits = 0;
    if (skipBits)
        (void)h264bsdFlushBits(s, skipBits);
}

static DpLink* dpGetLink(storage_t *st, u32 create)
{
    DpLink *l = (DpLink*)st->dpLink;
    if (!l && create)
    {
        l = (DpLink*)calloc(1, sizeof(DpLink));
        if (l) st->dpLink = l;
    }
    return l;
}

static void dpNalFree(DpNal *n)
{
    if (!n) return;
    free(n->raw);
    free(n->rbsp);
    memset(n, 0, sizeof(*n));
}

static void dpSessionFree(DpSession *s)
{
    u32 i;
    if (!s) return;
    for (i = 0; i < s->nNals; i++)
        dpNalFree(&s->nals[i]);
    free(s->nals);
    if (s->sl)
    {
        for (i = 0; i < s->nSl; i++)
            free(s->sl[i].addrs);
        free(s->sl);
    }
    free(s->mb);
    free(s);
}

/* Peek first_mb_in_slice from an A NAL for Push-time conflict detection. */
static u32 dpPeekFirstMb(const DpNal *a)
{
    strmData_t r;
    u32 value = 0;
    dpReaderInit(&r, a->rbsp, a->rbspLen, 8); /* skip NAL header byte */
    if (h264bsdDecodeExpGolombUnsigned(&r, &value) != HANTRO_OK)
        return DP_BAD_MB;
    return value;
}

/*------------------------------------------------------------------------------
 * Public entry points
 *----------------------------------------------------------------------------*/

u32 h264bsdDpBegin(storage_t *pStorage, uint64_t auTag, u32 picId,
    u32 maxBytes)
{
    DpLink *l;
    DpSession *s;

    if (!pStorage)
        return DP_RC_ERROR;
    if (maxBytes < 1u || maxBytes > DP_MAX_BYTES)
        return DP_RC_ERROR;

    l = dpGetLink(pStorage, 1);
    if (!l)
        return DP_RC_ERROR;
    if (l->active)
        return DP_RC_ERROR;                 /* an AU is already active */
    if (l->hasLast && auTag <= l->lastTag)
        return DP_RC_ERROR;                 /* tags must strictly increase */

    /* parameter sets and the initial IDR must already be committed and the
     * decoder must be idle between pictures */
    if (!pStorage->activeSps || !pStorage->activePps || !pStorage->mb ||
        pStorage->pendingActivation || pStorage->picStarted)
        return DP_RC_ERROR;

    s = (DpSession*)calloc(1, sizeof(DpSession));
    if (!s)
        return DP_RC_ERROR;
    s->st = pStorage;
    s->tag = auTag;
    s->picId = picId;
    s->maxBytes = maxBytes;
    s->picSize = pStorage->picSizeInMbs;

    l->active = s;
    l->lastTag = auTag;
    l->hasLast = 1;
    return DP_RC_OK;
}

u32 h264bsdDpPush(storage_t *pStorage, uint64_t auTag, const u8 *nal,
    u32 length)
{
    DpLink *l;
    DpSession *s;
    u8 hdr, kind;
    u32 i, rbspLen, firstMb;
    u8 *rbsp;
    DpNal *rec;

    if (!pStorage || !nal || length == 0)
        return DP_RC_ERROR;
    l = (DpLink*)pStorage->dpLink;
    if (!l || !l->active)
        return DP_RC_ERROR;
    s = l->active;
    if (s->tag != auTag)
        return DP_RC_ERROR;                 /* stale/wrong tag */

    hdr = nal[0];
    if (hdr & 0x80u)                         /* forbidden_zero_bit */
        return DP_RC_ERROR;
    kind = (u8)(hdr & 0x1Fu);
    if (kind < DP_NAL_A || kind > DP_NAL_C)
        return DP_RC_ERROR;                  /* this interface only takes 2/3/4 */

    /* exact duplicate of an already received partition: accepted, free */
    for (i = 0; i < s->nNals; i++)
    {
        if (s->nals[i].rawLen == length &&
            memcmp(s->nals[i].raw, nal, length) == 0)
            return DP_RC_OK;
    }

    /* capacity is accounted over distinct held NAL bytes */
    if ((unsigned long long)s->usedBytes + length >
        (unsigned long long)s->maxBytes)
        return DP_RC_ERROR;

    rbsp = dpUnescape(nal, length, &rbspLen);
    if (!rbsp)
        return DP_RC_ERROR;

    firstMb = DP_BAD_MB;
    if (kind == DP_NAL_A)
    {
        DpNal tmp;
        memset(&tmp, 0, sizeof(tmp));
        tmp.rbsp = rbsp;
        tmp.rbspLen = rbspLen;
        firstMb = dpPeekFirstMb(&tmp);
        if (firstMb == DP_BAD_MB || firstMb >= s->picSize)
        {
            free(rbsp);
            return DP_RC_ERROR;
        }
        /* conflicting duplicate of the same slice identity */
        for (i = 0; i < s->nNals; i++)
        {
            if (s->nals[i].kind == DP_NAL_A &&
                s->nals[i].firstMb == firstMb)
            {
                free(rbsp);
                return DP_RC_ERROR;
            }
        }
    }

    if (s->nNals == s->capNals)
    {
        u32 cap = s->capNals ? s->capNals * 2u : 16u;
        DpNal *nn = (DpNal*)realloc(s->nals, cap * sizeof(DpNal));
        if (!nn)
        {
            free(rbsp);
            return DP_RC_ERROR;
        }
        s->nals = nn;
        s->capNals = cap;
    }
    rec = &s->nals[s->nNals++];
    memset(rec, 0, sizeof(*rec));
    rec->raw = (u8*)malloc(length);
    if (!rec->raw)
    {
        free(rbsp);
        s->nNals--;
        return DP_RC_ERROR;
    }
    memcpy(rec->raw, nal, length);
    rec->rawLen = length;
    rec->rbsp = rbsp;
    rec->rbspLen = rbspLen;
    rec->kind = kind;
    rec->refIdc = (u8)((hdr >> 5) & 0x03u);
    rec->seq = s->seq++;
    rec->firstMb = firstMb;
    s->usedBytes += length;
    return DP_RC_OK;
}

u32 h264bsdDpExternalBlocked(storage_t *pStorage)
{
    DpLink *l;
    if (!pStorage)
        return 0;
    l = (DpLink*)pStorage->dpLink;
    if (l && l->active && !l->active->internal)
        return 1;
    return 0;
}

void h264bsdDpFlushAbort(storage_t *pStorage)
{
    DpLink *l;
    if (!pStorage)
        return;
    l = (DpLink*)pStorage->dpLink;
    if (l && l->active)
    {
        dpSessionFree(l->active);
        l->active = NULL;
    }
}

void h264bsdDpShutdown(storage_t *pStorage)
{
    DpLink *l;
    if (!pStorage)
        return;
    l = (DpLink*)pStorage->dpLink;
    if (l)
    {
        if (l->active)
            dpSessionFree(l->active);
        free(l);
        pStorage->dpLink = NULL;
    }
}

/*------------------------------------------------------------------------------
 * Merge machinery
 *----------------------------------------------------------------------------*/

/* nC derivation mirroring DetermineNc() in h264bsd_macroblock_layer.c but
 * reading the scratch totalCoeff table built while walking partitions in
 * macroblock order.  slId[addr] is the canonical slice id+1 for every MB;
 * neighbours in a different slice are unavailable exactly as
 * h264bsdIsNeighbourAvailable() requires. */
static i32 dpNc(const i16 *tcAll, const u8 *slId, u32 picWidth, u32 addr,
    u32 blockIndex)
{
    const neighbour_t *nA = h264bsdNeighbour4x4BlockA(blockIndex);
    const neighbour_t *nB = h264bsdNeighbour4x4BlockB(blockIndex);
    const i16 *cur = tcAll + (size_t)addr * 27;
    u32 id = slId[addr];
    u32 aExists = (addr % picWidth) != 0;
    u32 bExists = addr >= picWidth;
    u32 aAddr = addr - 1;
    u32 bAddr = addr - picWidth;
    u32 aAvail = aExists && slId[aAddr] == id;
    u32 bAvail = bExists && slId[bAddr] == id;
    i32 n;

    if (nA->mb == MB_CURR && nB->mb == MB_CURR)
    {
        n = ((i32)cur[nA->index] + (i32)cur[nB->index] + 1) >> 1;
    }
    else if (nA->mb == MB_CURR)
    {
        n = cur[nA->index];
        if (bAvail)
            n = (n + (i32)tcAll[(size_t)bAddr * 27 + nB->index] + 1) >> 1;
    }
    else if (nB->mb == MB_CURR)
    {
        n = cur[nB->index];
        if (aAvail)
            n = (n + (i32)tcAll[(size_t)aAddr * 27 + nA->index] + 1) >> 1;
    }
    else
    {
        i32 tmp = 0;
        n = 0;
        if (aAvail)
        {
            n = tcAll[(size_t)aAddr * 27 + nA->index];
            tmp = 1;
        }
        if (bAvail)
        {
            i32 bn = tcAll[(size_t)bAddr * 27 + nB->index];
            if (tmp)
                n = (n + bn + 1) >> 1;
            else
                n = bn;
        }
    }
    return n;
}

/* Walk one macroblock residual chunk (the exact block sequence of
 * DecodeResidual) using the production CAVLC decoder purely to advance the
 * reader and validate the codewords.  Records the chunk bit span. */
static u32 dpWalkChunk(i16 *tcAll, u8 *slId, u32 picWidth,
    strmData_t *r, DpMb *m)
{
    i16 *cur = tcAll + (size_t)m->addr * 27;
    i32 scratchLevel[16];
    u32 startBit = r->strmBuffReadBits;
    u32 cbp = m->cbp;
    u32 blockIndex = 0;
    u32 is16 = (m->mbType >= DP_I16_FIRST && m->mbType <= DP_I16_LAST);
    u32 i, j, tmp;

    memset(cur, 0, 27 * sizeof(i16));
    slId[m->addr] = (u8)(m->slice + 1u);

    if (is16)
    {
        i32 nc = dpNc(tcAll, slId, picWidth, m->addr, 0);
        tmp = h264bsdDecodeResidualBlockCavlc(r, scratchLevel, nc, 16);
        if ((tmp & 0xFu) != HANTRO_OK)
            return DP_RC_ERROR;
        cur[24] = (i16)((tmp >> 4) & 0xFFu);
    }

    for (i = 4; i-- > 0; )
    {
        u32 blockCoded = cbp & 0x1u;
        cbp >>= 1;
        if (blockCoded)
        {
            for (j = 4; j-- > 0; blockIndex++)
            {
                i32 nc = dpNc(tcAll, slId, picWidth, m->addr, blockIndex);
                if (is16)
                    tmp = h264bsdDecodeResidualBlockCavlc(r, scratchLevel,
                        nc, 15);
                else
                    tmp = h264bsdDecodeResidualBlockCavlc(r, scratchLevel,
                        nc, 16);
                if ((tmp & 0xFu) != HANTRO_OK)
                    return DP_RC_ERROR;
                cur[blockIndex] = (i16)((tmp >> 4) & 0xFFu);
            }
        }
        else
        {
            blockIndex += 4;
        }
    }

    if (cbp & 0x3u)
    {
        tmp = h264bsdDecodeResidualBlockCavlc(r, scratchLevel, -1, 4);
        if ((tmp & 0xFu) != HANTRO_OK)
            return DP_RC_ERROR;
        cur[25] = (i16)((tmp >> 4) & 0xFFu);
        tmp = h264bsdDecodeResidualBlockCavlc(r, scratchLevel, -1, 4);
        if ((tmp & 0xFu) != HANTRO_OK)
            return DP_RC_ERROR;
        cur[26] = (i16)((tmp >> 4) & 0xFFu);
    }

    if (cbp & 0x2u)
    {
        for (i = 8; i-- > 0; blockIndex++)
        {
            i32 nc = dpNc(tcAll, slId, picWidth, m->addr, blockIndex);
            tmp = h264bsdDecodeResidualBlockCavlc(r, scratchLevel, nc, 15);
            if ((tmp & 0xFu) != HANTRO_OK)
                return DP_RC_ERROR;
            cur[blockIndex] = (i16)((tmp >> 4) & 0xFFu);
        }
    }

    m->chunkStart = startBit;
    m->chunkEnd = r->strmBuffReadBits;
    return DP_RC_OK;
}

/* Parse one A NAL: slice header plus the control-only macroblock sequence. */
static u32 dpParseA(DpSession *s, DpSlice *sl, DpNal *a, u32 sid)
{
    strmData_t r;
    nalUnit_t nu;
    macroblockLayer_t layer;
    u32 addr, skipRun, prevSkipped, mbCount = 0;
    u32 picWidth = s->st->activeSps->picWidthInMbs;

    sl->a = a;
    sl->sid = sid;
    sl->firstMb = a->firstMb;
    dpReaderInit(&r, a->rbsp, a->rbspLen, 8);

    nu.nalUnitType = NAL_CODED_SLICE; /* the A layer carries a non-IDR slice */
    nu.nalRefIdc = a->refIdc;
    if (h264bsdDecodeSliceHeader(&r, &sl->sh, s->st->activeSps,
            s->st->activePps, &nu) != HANTRO_OK)
        return DP_RC_ERROR;

    if (sl->sh.firstMbInSlice != a->firstMb)
        return DP_RC_ERROR;
    if (sl->sh.sliceType != P_SLICE && sl->sh.sliceType != I_SLICE &&
        sl->sh.sliceType != P_SLICE + 5 && sl->sh.sliceType != I_SLICE + 5)
        return DP_RC_ERROR;
    if (sl->sh.picParameterSetId != s->st->activePpsId)
        return DP_RC_ERROR;
    if (sl->sh.decRefPicMarking.adaptiveRefPicMarkingModeFlag ||
        sl->sh.decRefPicMarking.longTermReferenceFlag)
        return DP_RC_ERROR; /* short-term only scope */

    /* single slice group -> the map is the identity map; compute it anyway so
     * that NextMbAddress behaves exactly as in the production slice loop */
    h264bsdComputeSliceGroupMap(s->st, sl->sh.sliceGroupChangeCycle);

    sl->addrs = (u32*)malloc((s->picSize + 1) * sizeof(u32));
    if (!sl->addrs)
        return DP_RC_ERROR;

    addr = sl->sh.firstMbInSlice;
    skipRun = 0;
    prevSkipped = 0;

    for (;;)
    {
        DpMb *m;
        u32 more, nxt;

        if (addr >= s->picSize)
            return DP_RC_ERROR;
        m = &s->mb[addr];
        m->addr = addr;
        m->slice = sid;

        if (!IS_I_SLICE(sl->sh.sliceType))
        {
            if (!prevSkipped)
            {
                if (h264bsdDecodeExpGolombUnsigned(&r, &skipRun) != HANTRO_OK)
                    return DP_RC_ERROR;
                if (skipRun > s->picSize - addr)
                    return DP_RC_ERROR;
                if (skipRun)
                    prevSkipped = 1;
            }
        }

        if (skipRun)
        {
            skipRun--;
            m->mbType = P_Skip;
            m->coded = 0;
            m->part = 0;
        }
        else
        {
            mbPartPredMode_e pm;
            prevSkipped = 0;   /* a coded MB ends the previous skip run */
            memset(&layer, 0, sizeof(layer));
            if (h264bsdDecodeMacroblockControl(&r, &layer,
                    sl->sh.sliceType, sl->sh.numRefIdxL0Active) != HANTRO_OK)
                return DP_RC_ERROR;
            m->mbType = layer.mbType;
            m->cbp = layer.codedBlockPattern;
            m->coded = 1;
            m->ctrlEnd = r.strmBuffReadBits;

            pm = h264bsdMbPartPredMode(layer.mbType);
            if (pm == PRED_MODE_INTRA4x4)
                m->part = layer.codedBlockPattern ? DP_NAL_B : 0;
            else if (pm == PRED_MODE_INTRA16x16)
                m->part = DP_NAL_B; /* I16 always carries the luma DC block */
            else
                m->part = layer.codedBlockPattern ? DP_NAL_C : 0;
        }

        sl->addrs[mbCount++] = addr;
        sl->nMb = mbCount;
        sl->lastAddr = addr;

        more = (h264bsdMoreRbspData(&r) || skipRun) ? 1u : 0u;
        nxt = h264bsdNextMbAddress(s->st->sliceGroupMap, s->picSize, addr);
        if (more && nxt == 0)
            return DP_RC_ERROR;
        if (!more)
        {
            sl->trailBit = r.strmBuffReadBits;
            break;
        }
        addr = nxt;
        if (addr == 0)
            return DP_RC_ERROR;
    }

    (void)picWidth;
    return DP_RC_OK;
}

/* Order the A NALs by first_mb_in_slice, parse them and validate that the
 * slices tile the picture exactly once with consistent frame identity. */
static u32 dpPrepareSlices(DpSession *s)
{
    DpNal **as = NULL;
    u32 nA = 0, i, j;
    u8 *covered;

    for (i = 0; i < s->nNals; i++)
        if (s->nals[i].kind == DP_NAL_A)
            nA++;
    if (nA == 0)
        return DP_RC_ERROR;                 /* no A -> orphan B/C */

    as = (DpNal**)malloc(nA * sizeof(DpNal*));
    if (!as)
        return DP_RC_ERROR;
    for (i = 0, j = 0; i < s->nNals; i++)
        if (s->nals[i].kind == DP_NAL_A)
            as[j++] = &s->nals[i];

    /* canonical slice order: ascending first_mb_in_slice */
    for (i = 0; i < nA; i++)
        for (j = i + 1; j < nA; j++)
            if (as[j]->firstMb < as[i]->firstMb)
            {
                DpNal *t = as[i]; as[i] = as[j]; as[j] = t;
            }

    s->nSl = nA;
    s->sl = (DpSlice*)calloc(nA, sizeof(DpSlice));
    s->mb = (DpMb*)calloc(s->picSize, sizeof(DpMb));
    covered = (u8*)calloc(s->picSize, 1);
    if (!s->sl || !s->mb || !covered)
    {
        free(as); free(covered);
        return DP_RC_ERROR;
    }

    for (i = 0; i < nA; i++)
    {
        if (dpParseA(s, &s->sl[i], as[i], i) != DP_RC_OK)
        {
            free(as); free(covered);
            return DP_RC_ERROR;
        }
    }
    free(as);

    /* every macroblock covered exactly once */
    for (i = 0; i < s->nSl; i++)
    {
        u32 k;
        for (k = 0; k < s->sl[i].nMb; k++)
        {
            u32 a = s->sl[i].addrs[k];
            if (a >= s->picSize || covered[a])
            {
                free(covered);
                return DP_RC_ERROR;
            }
            covered[a] = 1;
        }
    }
    for (i = 0; i < s->picSize; i++)
        if (!covered[i])
        {
            free(covered);
            return DP_RC_ERROR;            /* coverage gap */
        }
    free(covered);

    /* contiguous raster partition and consistent frame identity */
    if (s->sl[0].firstMb != 0)
        return DP_RC_ERROR;
    for (i = 0; i < s->nSl; i++)
    {
        if (i > 0 && s->sl[i].firstMb != s->sl[i - 1].lastAddr + 1u)
            return DP_RC_ERROR;            /* overlap/gap between slices */
        if (s->sl[i].sh.frameNum != s->sl[0].sh.frameNum ||
            s->sl[i].a->refIdc != s->sl[0].a->refIdc)
            return DP_RC_ERROR;
    }
    if (s->sl[nA - 1].lastAddr != s->picSize - 1u)
        return DP_RC_ERROR;

    /* scope restrictions for the new partition path */
    if (s->st->activeSps->profileIdc != 88u)
        return DP_RC_ERROR;                /* Extended profile only */
    if (s->st->activePps->numSliceGroups != 1u)
        return DP_RC_ERROR;
    if (s->st->activeSps->picOrderCntType != 2u)
        return DP_RC_ERROR;

    return DP_RC_OK;
}

/* Collect B/C NALs in arrival order and the canonical slice ids that need
 * that residual kind. */
static u32 dpCollectResidual(DpSession *s, u8 kind, DpNal ***candsOut,
    u32 *nCandOut, u32 **needSlicesOut, u32 *nNeedOut)
{
    DpNal **cands;
    u32 *need;
    u32 nCand = 0, nNeed = 0, i;

    for (i = 0; i < s->nNals; i++)
        if (s->nals[i].kind == kind)
            nCand++;
    {
        u32 sid;
        for (sid = 0; sid < s->nSl; sid++)
        {
            u32 k, has = 0;
            for (k = 0; k < s->sl[sid].nMb; k++)
                if (s->mb[s->sl[sid].addrs[k]].part == kind)
                    has = 1;
            if (has)
                nNeed++;
        }
    }

    cands = (DpNal**)malloc((nCand ? nCand : 1) * sizeof(DpNal*));
    need = (u32*)malloc((nNeed ? nNeed : 1) * sizeof(u32));
    if (!cands || !need)
    {
        free(cands); free(need);
        return DP_RC_ERROR;
    }
    nCand = 0;
    nNeed = 0;
    for (i = 0; i < s->nNals; i++)
        if (s->nals[i].kind == kind)
            cands[nCand++] = &s->nals[i];
    for (i = 0; i < s->nSl; i++)
    {
        u32 k, has = 0;
        for (k = 0; k < s->sl[i].nMb; k++)
            if (s->mb[s->sl[i].addrs[k]].part == kind)
                has = 1;
        if (has)
            need[nNeed++] = i;
    }

    *candsOut = cands;
    *nCandOut = nCand;
    *needSlicesOut = need;
    *nNeedOut = nNeed;
    return DP_RC_OK;
}

/* Walk every residual chunk and assemble one ordinary slice EBSP per A
 * slice.  On success returns allocated arrays through outMerged/outLen. */
static u32 dpBuildMerged(DpSession *s, DpNal **bFor, DpNal **cFor,
    u8 ***outMerged, u32 **outLen)
{
    i16 *tcAll;
    u8 *slId;
    u8 **merged;
    u32 *mLen;
    u32 picWidth = s->st->activeSps->picWidthInMbs;
    u32 sid, a;

    tcAll = (i16*)calloc((size_t)s->picSize * 27, sizeof(i16));
    slId = (u8*)calloc(s->picSize, 1);
    merged = (u8**)calloc(s->nSl, sizeof(u8*));
    mLen = (u32*)calloc(s->nSl, sizeof(u32));
    if (!tcAll || !slId || !merged || !mLen)
    {
        free(tcAll); free(slId); free(merged); free(mLen);
        return DP_RC_ERROR;
    }

    /* Every macroblock belongs to a slice (including skip / zero-CBP ones
     * whose totalCoeff stay zero); mark all addresses so nC neighbour
     * availability matches the production decoder's sliceId test. */
    for (a = 0; a < s->picSize; a++)
        slId[a] = (u8)(s->mb[a].slice + 1u);

    for (sid = 0; sid < s->nSl; sid++)
    {
        DpSlice *sl = &s->sl[sid];
        dpReaderInit(&sl->bStrm, bFor[sid] ? bFor[sid]->rbsp : NULL,
            bFor[sid] ? bFor[sid]->rbspLen : 0, bFor[sid] ? 8 : 0);
        dpReaderInit(&sl->cStrm, cFor[sid] ? cFor[sid]->rbsp : NULL,
            cFor[sid] ? cFor[sid]->rbspLen : 0, cFor[sid] ? 8 : 0);
        sl->b = bFor[sid];
        sl->c = cFor[sid];
    }

    /* walk all macroblocks in global address (= canonical decode) order */
    for (a = 0; a < s->picSize; a++)
    {
        DpMb *m = &s->mb[a];
        DpSlice *sl;
        if (m->slice >= s->nSl)
            goto fail;
        sl = &s->sl[m->slice];
        if (m->part == DP_NAL_B)
        {
            if (!sl->b)
                goto fail;
            m->chunkNal = sl->b;
            if (dpWalkChunk(tcAll, slId, picWidth, &sl->bStrm, m) != DP_RC_OK)
                goto fail;
        }
        else if (m->part == DP_NAL_C)
        {
            if (!sl->c)
                goto fail;
            m->chunkNal = sl->c;
            if (dpWalkChunk(tcAll, slId, picWidth, &sl->cStrm, m) != DP_RC_OK)
                goto fail;
        }
    }

    /* every partition reader must end exactly on its RBSP trailing bits */
    for (sid = 0; sid < s->nSl; sid++)
    {
        DpSlice *sl = &s->sl[sid];
        if (sl->b && h264bsdRbspTrailingBits(&sl->bStrm) != HANTRO_OK)
            goto fail;
        if (sl->c && h264bsdRbspTrailingBits(&sl->cStrm) != HANTRO_OK)
            goto fail;
    }

    /* assemble one ordinary slice NAL per A slice */
    for (sid = 0; sid < s->nSl; sid++)
    {
        DpSlice *sl = &s->sl[sid];
        DpBW w;
        u32 cursor = 8; /* skip the A NAL header byte in the source rbsp */
        u32 k;
        u32 rbspLen;
        u8 *rbsp;

        dpBwInit(&w);
        dpBwPut(&w, (u32)((sl->a->refIdc << 5) | NAL_CODED_SLICE), 8);

        for (k = 0; k < sl->nMb; k++)
        {
            DpMb *m = &s->mb[sl->addrs[k]];
            if (m->coded)
            {
                if (m->ctrlEnd < cursor)
                {
                    dpBwFree(&w);
                    goto fail;
                }
                dpBwCopyBits(&w, sl->a->rbsp, cursor, m->ctrlEnd - cursor);
                cursor = m->ctrlEnd;
                if (m->part)
                {
                    if (!m->chunkNal || m->chunkEnd <= m->chunkStart)
                    {
                        dpBwFree(&w);
                        goto fail;
                    }
                    dpBwCopyBits(&w, m->chunkNal->rbsp, m->chunkStart,
                        m->chunkEnd - m->chunkStart);
                }
            }
        }
        if (sl->trailBit < cursor)
        {
            dpBwFree(&w);
            goto fail;
        }
        dpBwCopyBits(&w, sl->a->rbsp, cursor, sl->trailBit - cursor);

        /* fresh RBSP trailing: stop bit then zero alignment */
        dpBwPut(&w, 1, 1);
        while (w.bits & 7u)
            dpBwPut(&w, 0, 1);

        rbspLen = w.bits >> 3;
        rbsp = dpEscape(w.d, rbspLen, &mLen[sid]);
        dpBwFree(&w);
        if (!rbsp)
            goto fail;
        merged[sid] = rbsp;
    }

    free(tcAll);
    free(slId);
    *outMerged = merged;
    *outLen = mLen;
    return DP_RC_OK;

fail:
    for (sid = 0; sid < s->nSl; sid++)
        free(merged[sid]);
    free(merged);
    free(mLen);
    free(tcAll);
    free(slId);
    return DP_RC_ERROR;
}

static void dpRollbackDecode(storage_t *st)
{
    h264bsdResetStorage(st);
    st->picStarted = 0;
    st->validSliceInAccessUnit = 0;
    st->skipRedundantSlices = 0;
    st->prevBufNotFinished = 0;
}

/* Feed a fully merged AU (one NAL per slice, canonical first_mb order) to
 * the unchanged decoder.  Returns DP_RC_OK only when the last slice completes
 * the picture and the decoder committed it. */
static u32 dpDecodeMerged(DpSession *s, u8 **merged, u32 *mLen)
{
    u32 sid;
    u32 lastStatus = H264BSD_RDY;

    s->internal++;
    for (sid = 0; sid < s->nSl; sid++)
    {
        u32 readBytes = 0;
        u32 status = h264bsdDecode(s->st, merged[sid], mLen[sid], s->picId,
            &readBytes);
        if (status == H264BSD_ERROR || status == H264BSD_PARAM_SET_ERROR ||
            status == H264BSD_MEMALLOC_ERROR)
        {
            s->internal--;
            dpRollbackDecode(s->st);
            return DP_RC_ERROR;
        }
        lastStatus = status;
    }
    s->internal--;

    if (lastStatus != H264BSD_PIC_RDY)
    {
        dpRollbackDecode(s->st);
        return DP_RC_ERROR;
    }
    return DP_RC_OK;
}

static void dpFreeMerged(u8 **merged, u32 *mLen, u32 n)
{
    u32 i;
    if (!merged)
        return;
    for (i = 0; i < n; i++)
        free(merged[i]);
    free(merged);
    free(mLen);
}

static u32 dpEndRun(DpSession *s)
{
    DpNal **bCands = NULL, **cCands = NULL;
    u32 nB = 0, nC = 0;
    u32 *bNeed = NULL, *cNeed = NULL;
    u32 nBNeed = 0, nCNeed = 0;
    DpNal **bFor, **cFor;
    u8 **merged = NULL;
    u32 *mLen = NULL;
    u32 i, rc = DP_RC_ERROR;

    if (dpPrepareSlices(s) != DP_RC_OK)
        return DP_RC_ERROR;

    if (dpCollectResidual(s, DP_NAL_B, &bCands, &nB, &bNeed, &nBNeed) != DP_RC_OK)
        goto out;
    if (dpCollectResidual(s, DP_NAL_C, &cCands, &nC, &cNeed, &nCNeed) != DP_RC_OK)
        goto out;

    /* Arrival-order association within each kind onto canonical slices. */
    if (nB != nBNeed || nC != nCNeed)
        goto out;

    bFor = (DpNal**)calloc(s->nSl, sizeof(DpNal*));
    cFor = (DpNal**)calloc(s->nSl, sizeof(DpNal*));
    if (!bFor || !cFor)
    {
        free(bFor); free(cFor);
        goto out;
    }
    for (i = 0; i < nBNeed; i++)
        bFor[bNeed[i]] = bCands[i];
    for (i = 0; i < nCNeed; i++)
        cFor[cNeed[i]] = cCands[i];

    rc = dpBuildMerged(s, bFor, cFor, &merged, &mLen);
    if (rc == DP_RC_OK)
        rc = dpDecodeMerged(s, merged, mLen);

    dpFreeMerged(merged, mLen, s->nSl);
    free(bFor);
    free(cFor);

out:
    free(bCands); free(cCands);
    free(bNeed); free(cNeed);
    return rc;
}

u32 h264bsdDpEnd(storage_t *pStorage, uint64_t auTag)
{
    DpLink *l;
    DpSession *s;
    u32 rc;

    if (!pStorage)
        return DP_RC_ERROR;
    l = (DpLink*)pStorage->dpLink;
    if (!l || !l->active)
        return DP_RC_ERROR;            /* no active AU (repeat End included) */
    s = l->active;
    if (s->tag != auTag)
        return DP_RC_ERROR;            /* wrong tag: keep the AU active */

    rc = dpEndRun(s) == DP_RC_OK ? DP_RC_END_OK : DP_RC_ERROR;

    /* End always terminates the AU: success committed, failure discarded */
    l->active = NULL;
    dpSessionFree(s);
    return rc;
}
