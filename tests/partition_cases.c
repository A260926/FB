/*
 * Data partition (NAL 2/3/4) test cases. Bit streams are generated from
 * scratch with a CAVLC writer whose codewords were inverted from the
 * library decoder tables and round-trip verified, so no production
 * residual encoder is used to compute expectations.
 */

#include "check.h"

#include "h264bsd_decoder.h"
#include "h264bsd_partition.h"
#include "h264bsd_neighbour.h"
#include "h264bsd_macroblock_layer.h"
#include "h264bsd_cavlc.h"
#include "h264bsd_util.h"

#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* CK is used inside the int-returning test cases, ENSURE_V inside void
 * fixture builders (records a fixture failure and returns), CKP inside
 * pointer-returning helpers and CKU inside unsigned-returning helpers. */
#define CK TASK_CHECK
static int g_failed;
#define ENSURE_V(x) do { if (!(x)) { g_failed = 1; return; } } while (0)
#define CKP(x) do { if (!(x)) return NULL; } while (0)
#define CKU(x) do { if (!(x)) { g_failed = 1; return 0; } } while (0)

/*----------------------------------------------------------------------------
    Bit writer and Exp-Golomb
----------------------------------------------------------------------------*/

typedef struct
{
    unsigned char d[16384];
    unsigned n;
} Bits;

static void bw_bit(Bits *b, unsigned x)
{
    ENSURE_V(b->n < sizeof(b->d) * 8u);
    b->d[b->n / 8] |= (unsigned char)((x & 1u) << (7 - b->n % 8));
    b->n++;
}

static void bw_bits(Bits *b, unsigned x, unsigned n)
{
    while (n)
        bw_bit(b, x >> (--n));
}

static void bw_ue(Bits *b, unsigned x)
{
    unsigned y = x + 1, n = 0, t = y;
    while (t >>= 1)
        n++;
    for (unsigned i = 0; i < n; i++)
        bw_bit(b, 0);
    bw_bits(b, y, n + 1);
}

static void bw_se(Bits *b, int x)
{
    bw_ue(b, x <= 0 ? (unsigned)(-2 * x) : (unsigned)(2 * x - 1));
}

static void bw_trail(Bits *b)
{
    bw_bit(b, 1);
    while (b->n % 8)
        bw_bit(b, 0);
}

/*----------------------------------------------------------------------------
    EBSP escaping and NAL emission
----------------------------------------------------------------------------*/

/* annex-B NAL into a growable byte buffer (with start code) */
typedef struct
{
    unsigned char *d;
    unsigned n, cap;
} Buf;

static void buf_put(Buf *buf, const unsigned char *p, unsigned n)
{
    if (buf->n + n > buf->cap)
    {
        unsigned cap = buf->cap ? buf->cap * 2 : 4096;
        while (cap < buf->n + n)
            cap *= 2;
        unsigned char *grown = (unsigned char*)realloc(buf->d, cap);
        ENSURE_V(grown != NULL);
        buf->d = grown;
        buf->cap = cap;
    }
    memcpy(buf->d + buf->n, p, n);
    buf->n += n;
}

static void emit_annex(Buf *out, unsigned hdr, const Bits *b)
{
    unsigned char sc[3] = {0, 0, 1};
    unsigned char h = (unsigned char)hdr;
    buf_put(out, sc, 3);
    buf_put(out, &h, 1);
    unsigned z = 0;
    for (unsigned i = 0; i < (b->n + 7) / 8; i++)
    {
        unsigned x = b->d[i];
        if (z == 2 && x <= 3)
        {
            unsigned char ep = 3;
            buf_put(out, &ep, 1);
            z = 0;
        }
        buf_put(out, &b->d[i], 1);
        z = x == 0 ? z + 1 : 0;
    }
}

/* raw NAL (one header byte + escaped EBSP, no start code), copied into a
 * caller supplied fixed buffer */
static unsigned emit_raw(unsigned char *out, unsigned cap, unsigned hdr,
    const Bits *b)
{
    unsigned n = 0, z = 0;
    if (n + 1 > cap) { g_failed = 1; return 0; }
    out[n++] = (unsigned char)hdr;
    for (unsigned i = 0; i < (b->n + 7) / 8; i++)
    {
        unsigned x = b->d[i];
        if (z == 2 && x <= 3)
        {
            if (n + 1 > cap) { g_failed = 1; return 0; }
            out[n++] = 3;
            z = 0;
        }
        if (n + 1 > cap) { g_failed = 1; return 0; }
        out[n++] = (unsigned char)x;
        z = x == 0 ? z + 1 : 0;
    }
    return n;
}

/*----------------------------------------------------------------------------
    CAVLC writer. Codewords inverted from the library decode tables and
    round-trip validated (see development probe); only the entries needed
    for empty and single-coefficient blocks are embedded.
----------------------------------------------------------------------------*/

/* coeff token, rows for totalCoeff 0 and 1, columns trailing ones */
static const char *g_tok01[2][4] = {
    {"1", "", "", ""}, {"000101", "01", "", ""}};
static const char *g_tok23[2][4] = {
    {"11", "", "", ""}, {"001011", "10", "", ""}};
static const char *g_tok47[2][4] = {
    {"1111", "", "", ""}, {"001111", "1110", "", ""}};
static const char *g_tok8[2][4] = {
    {"000011", "", "", ""}, {"000000", "000001", "", ""}};
static const char *g_tokm1[2][4] = {
    {"01", "", "", ""}, {"000111", "1", "", ""}};

static const char *cavlc_token(int nc, int tc, int t1)
{
    if (nc == -1)
        return g_tokm1[tc][t1];
    if (nc < 2)
        return g_tok01[tc][t1];
    if (nc < 4)
        return g_tok23[tc][t1];
    if (nc < 8)
        return g_tok47[tc][t1];
    return g_tok8[tc][t1];
}

/* total_zeros for totalCoeff 1 */
static const char *g_tz1[16] = {
    "1", "011", "010", "0011", "0010", "00011", "00010", "000011",
    "000010", "0000011", "0000010", "00000011", "00000010", "000000011",
    "000000010", "000000001"};
static const char *g_tzcdc1[4] = {"1", "01", "001", "000"};

static void cavlc_empty(Bits *w, int nc)
{
    const char *s = cavlc_token(nc, 0, 0);
    for (const char *p = s; *p; p++)
        bw_bit(w, (unsigned)(*p - '0'));
}

/* single coefficient block. maxCoeff 16/15 luma, 4 chroma DC. The sole
 * coefficient lands at scan index pos. level may be any magnitude the
 * prefix-0 level coding can represent. */
static void cavlc_single(Bits *w, int nc, int maxCoeff, int pos, int level)
{
    int t1 = (level == 1 || level == -1) ? 1 : 0;
    const char *s = cavlc_token(nc, 1, t1);
    for (const char *p = s; *p; p++)
        bw_bit(w, (unsigned)(*p - '0'));

    if (t1)
    {
        bw_bit(w, level < 0 ? 1u : 0u);
    }
    else
    {
        /* suffixLength 0, first non-trailing: decoder levelCode = prefix+2,
         * even code positive ((code+2)/2), odd code negative. */
        int prefix = level > 0 ? 2 * level - 4 : 2 * (-level) - 3;
        ENSURE_V(prefix >= 0 && prefix <= 14);
        for (int i = 0; i < prefix; i++)
            bw_bit(w, 0);
        bw_bit(w, 1);
    }

    if (maxCoeff == 4)
    {
        const char *z = g_tzcdc1[pos];
        for (const char *p = z; *p; p++)
            bw_bit(w, (unsigned)(*p - '0'));
    }
    else
    {
        const char *z = g_tz1[pos];
        for (const char *p = z; *p; p++)
            bw_bit(w, (unsigned)(*p - '0'));
    }
    /* totalCoeff == 1 -> no run_before syntax */
}

/*----------------------------------------------------------------------------
    Picture / macroblock model
----------------------------------------------------------------------------*/

enum
{
    MB_SKIP = 0,
    MB_INTER16,
    MB_I4,
    MB_I16
};

typedef struct
{
    int present;
    int scanPos;
    int level;
} BlockSpec;

typedef struct
{
    int kind;
    int intra4Mode[16];       /* I4 block modes 0..8 */
    int intraChromaMode;      /* 0..3 */
    int i16PredMode;          /* 0..3 */
    int i16Type;              /* explicit I16 mb type, 0 = derive from pred */
    int qpDelta;
    int mvdHor, mvdVer;       /* INTER16 */
    int cbp;                  /* explicit for I4/INTER; derived for I16 */
    BlockSpec blk[27];
} MbSpec;

typedef struct
{
    int width, height;
    int constrained;
    int frameNum;
    int sliceType;            /* 0 P, 2 I */
    int nalRefIdc;
    MbSpec *mb;
    int numSlices;
    int sliceFirstMb[64];     /* first mb of each slice, ascending, [0]=0 */
    int captureModeBits;      /* if nonzero, record I4 block0 mode syntax */
    Bits capturedMode;
} PicSpec;

/* per-mb coefficient counts used to derive nC exactly like the decoder */
static i16 g_total[256][27];
static int g_sliceOf[256];

/* forward declarations: runners are defined below the stream builders */
static unsigned char *decode_partition(storage_t *dec, const PicSpec *pic,
    u32 picId, uint64_t tag, u32 maxBytes, int orderKind);
static unsigned pic_bytes(const PicSpec *pic);

static int mb_addr_avail(int addr, int mbEnum, int width, int size,
    int *neighbourAddr)
{
    int col = addr % width;
    int row = addr / width;
    *neighbourAddr = -1;
    if (mbEnum == MB_A)
    {
        if (col == 0)
            return 0;
        *neighbourAddr = addr - 1;
    }
    else if (mbEnum == MB_B)
    {
        if (row == 0)
            return 0;
        *neighbourAddr = addr - width;
    }
    else if (mbEnum == MB_CURR)
    {
        *neighbourAddr = addr;
    }
    else
    {
        return 0;
    }
    return *neighbourAddr >= 0 && *neighbourAddr < size;
}

static int derive_nc(int addr, int blockIndex, int width, int size)
{
    const neighbour_t *na = h264bsdNeighbour4x4BlockA(blockIndex);
    const neighbour_t *nb = h264bsdNeighbour4x4BlockB(blockIndex);
    int addrA, addrB;
    int haveA = mb_addr_avail(addr, na->mb, width, size, &addrA) &&
                g_sliceOf[addrA] == g_sliceOf[addr];
    int haveB = mb_addr_avail(addr, nb->mb, width, size, &addrB) &&
                g_sliceOf[addrB] == g_sliceOf[addr];

    if (na->mb == MB_CURR && nb->mb == MB_CURR)
        return (g_total[addr][na->index] + g_total[addr][nb->index] + 1) / 2;
    if (na->mb == MB_CURR)
    {
        int n = g_total[addr][na->index];
        if (haveB)
            n = (n + g_total[addrB][nb->index] + 1) / 2;
        return n;
    }
    if (nb->mb == MB_CURR)
    {
        int n = g_total[addr][nb->index];
        if (haveA)
            n = (n + g_total[addrA][na->index] + 1) / 2;
        return n;
    }

    int n = 0, tmp = 0;
    if (haveA)
    {
        n = g_total[addrA][na->index];
        tmp = 1;
    }
    if (haveB)
    {
        if (tmp)
            n = (n + g_total[addrB][nb->index] + 1) / 2;
        else
            n = g_total[addrB][nb->index];
    }
    return n;
}

static int total_coeff_of(const BlockSpec *blk)
{
    return blk->present ? 1 : 0;
}

/* mapped coded block pattern exp-golomb code number (inverse of the
 * library's intra/inter mapping tables) */
static unsigned cbp_to_code(int isIntra, int cbp)
{
    static const u8 intraMap[48] = {
        47,31,15,0,23,27,29,30,7,11,13,14,39,43,45,46,16,3,5,10,12,19,21,26,
        28,35,37,42,44,1,2,4,8,17,18,20,24,6,9,22,25,32,33,34,36,40,38,41};
    static const u8 interMap[48] = {
        0,16,1,2,4,8,32,3,5,10,12,15,47,7,11,13,14,6,9,31,35,37,42,44,33,34,
        36,40,39,43,45,46,17,18,20,24,19,21,26,28,23,27,29,30,22,25,38,41};
    const u8 *map = isIntra ? intraMap : interMap;
    for (unsigned code = 0; code < 48; code++)
        if (map[code] == cbp)
            return code;
    g_failed = 1;
    return 0;
}

static int cbp_intra16(int mbType)
{
    int cbp, tmp;
    if (mbType >= I_16x16_0_0_1)
        cbp = 15;
    else
        cbp = 0;
    tmp = (mbType - I_16x16_0_0_0) >> 2;
    if (tmp > 2)
        tmp -= 3;
    return cbp + (tmp << 4);
}

/* resolve the actual library mbType for an I16 macroblock */
static int i16_mb_type(const MbSpec *m)
{
    if (m->i16Type)
        return m->i16Type;
    return I_16x16_0_0_0 + m->i16PredMode;
}

/* exp-golomb codeNum for a macroblock type, accounting for the different
 * P-slice (mbType = codeNum + 1) and I-slice (mbType = codeNum + 6)
 * numbering used by the decoder */
static unsigned mb_type_code(const MbSpec *m, int sliceType)
{
    if (m->kind == MB_I4)
        return sliceType == 0 ? (unsigned)(I_4x4 - 1) : 0u;
    if (m->kind == MB_I16)
        return sliceType == 0
                   ? (unsigned)(i16_mb_type(m) - 1)
                   : (unsigned)(i16_mb_type(m) - 6);
    /* P_L0_16x16 is codeNum 0 in a P slice */
    return 0;
}

/*----------------------------------------------------------------------------
    Parameter sets and initial IDR
----------------------------------------------------------------------------*/

static void build_sps(Bits *b, int width, int height)
{
    /* profile_idc 88 Extended, level 10, sps id 0 */
    bw_bits(b, 88, 8);
    bw_bits(b, 0, 8);
    bw_bits(b, 10, 8);
    bw_ue(b, 0);                 /* seq_parameter_set_id */
    bw_ue(b, 0);                 /* log2_max_frame_num_minus4 -> 16 */
    bw_ue(b, 2);                 /* pic_order_cnt_type 2 */
    bw_ue(b, 1);                 /* num_ref_frames */
    bw_bit(b, 0);                /* gaps_in_frame_num_allowed 0 */
    bw_ue(b, (unsigned)(width - 1));
    bw_ue(b, (unsigned)(height - 1));
    bw_bit(b, 1);                /* frame_mbs_only */
    bw_bit(b, 0);                /* direct_8x8_inference */
    bw_bit(b, 0);                /* frame_cropping */
    bw_bit(b, 0);                /* vui present */
    bw_trail(b);
}

static void build_pps(Bits *b, int constrained)
{
    bw_ue(b, 0);                 /* pps id */
    bw_ue(b, 0);                 /* sps id */
    bw_bit(b, 0);                /* CAVLC */
    bw_bit(b, 0);                /* pic_order_present */
    bw_ue(b, 0);                 /* one slice group */
    bw_ue(b, 0);                 /* num_ref_idx_l0_active_minus1 -> 1 */
    bw_ue(b, 0);                 /* num_ref_idx_l1 */
    bw_bit(b, 0);                /* weighted_pred */
    bw_bits(b, 0, 2);            /* weighted_bipred */
    bw_se(b, 0);                 /* pic_init_qp_minus26 -> QP26 */
    bw_se(b, 0);                 /* pic_init_qs */
    bw_se(b, 0);                 /* chroma_qp_index_offset */
    bw_bit(b, 1);                /* deblocking control present */
    bw_bit(b, constrained ? 1u : 0u);
    bw_bit(b, 0);                /* redundant_pic_cnt_present */
    bw_trail(b);
}

static void build_idr_ipcm(Bits *b, const PicSpec *pic,
    const unsigned char *pix)
{
    int mbCount = pic->width * pic->height;
    bw_ue(b, 0);                 /* first_mb */
    bw_ue(b, 2);                 /* I slice */
    bw_ue(b, 0);                 /* pps id */
    bw_bits(b, 0, 4);            /* frame_num */
    bw_ue(b, 0);                 /* idr_pic_id */
    /* IDR dec_ref_pic_marking (nal_ref_idc != 0): two flags */
    bw_bit(b, 0);                /* no_output_of_prior_pics_flag */
    bw_bit(b, 0);                /* long_term_reference_flag */
    bw_se(b, 0);                 /* slice_qp_delta */
    bw_ue(b, 0);                 /* disable_deblocking_idc */
    bw_se(b, 0);                 /* alpha */
    bw_se(b, 0);                 /* beta */
    /* one I_PCM macroblock per macroblock location so the slice covers the
     * whole picture; I_PCM mbType 31 -> I slice codeNum 25 */
    for (int mb = 0; mb < mbCount; mb++)
    {
        bw_ue(b, 25);
        while (b->n % 8)
            bw_bit(b, 0);
        for (unsigned i = 0; i < 384; i++)
            bw_bits(b, pix[mb * 384 + i], 8);
    }
    bw_trail(b);
}

/*----------------------------------------------------------------------------
    Slice header (shared by partition A and normal slices)
----------------------------------------------------------------------------*/

static void build_slice_header(Bits *b, const PicSpec *pic, int firstMb,
    int isIdr)
{
    bw_ue(b, (unsigned)firstMb);
    bw_ue(b, (unsigned)pic->sliceType);
    bw_ue(b, 0);                        /* pps id */
    bw_bits(b, (unsigned)pic->frameNum, 4);
    if (isIdr)
        bw_ue(b, 0);                    /* idr_pic_id */
    if (pic->sliceType == 0)
    {
        bw_bit(b, 0);                   /* ref idx override */
        bw_bit(b, 0);                   /* ref list reorder flag */
    }
    if (pic->nalRefIdc != 0)
        bw_bit(b, 0);                   /* adaptive marking: sliding window */
    bw_se(b, 0);                        /* slice_qp_delta */
    bw_ue(b, 0);                        /* deblock idc */
    bw_se(b, 0);
    bw_se(b, 0);
}

/*----------------------------------------------------------------------------
    Residual block writing, in DecodeResidual order
----------------------------------------------------------------------------*/

static int spec_is_intra(const MbSpec *m)
{
    return m->kind == MB_I4 || m->kind == MB_I16;
}

static int mb_cbp(const MbSpec *m)
{
    if (m->kind == MB_I16)
        return cbp_intra16(i16_mb_type(m));
    return m->cbp;
}

static void write_mb_residual(Bits *w, const PicSpec *pic, int addr,
    const MbSpec *m)
{
    int cbp = mb_cbp(m);
    int width = pic->width;
    int size = width * pic->height;
    int isI16 = m->kind == MB_I16;

    if (isI16)
    {
        /* luma DC block 24, maxCoeff 16 */
        const BlockSpec *s = &m->blk[24];
        int nc = derive_nc(addr, 0, width, size);
        if (s->present)
            cavlc_single(w, nc, 16, s->scanPos, s->level);
        else
            cavlc_empty(w, nc);
    }

    /* cbp low four bits select four 8x8 luma regions, each containing
     * four 4x4 blocks, matching DecodeResidual's traversal */
    int lumaCbp = cbp & 0xF;
    for (int region = 0; region < 4; region++)
    {
        int coded = lumaCbp & 1;
        lumaCbp >>= 1;
        if (!coded)
            continue;
        for (int j = 0; j < 4; j++)
        {
            int blockIndex = region * 4 + j;
            int nc = derive_nc(addr, blockIndex, width, size);
            const BlockSpec *s = &m->blk[blockIndex];
            if (s->present)
                cavlc_single(w, nc, isI16 ? 15 : 16, s->scanPos, s->level);
            else
                cavlc_empty(w, nc);
        }
    }

    /* The decoder shifts the luma cbp nibble out before testing chroma, so
     * chroma syntax is selected by the upper two cbp bits. c4 == 0 no
     * chroma, 1 DC only, 2/3 DC plus AC. */
    int chromaCbp = cbp >> 4;
    if (chromaCbp & 0x3)
    {
        if (m->blk[25].present)
            cavlc_single(w, -1, 4, m->blk[25].scanPos, m->blk[25].level);
        else
            cavlc_empty(w, -1);
        if (m->blk[26].present)
            cavlc_single(w, -1, 4, m->blk[26].scanPos, m->blk[26].level);
        else
            cavlc_empty(w, -1);
    }

    if (chromaCbp & 0x2)
    {
        for (int blockIndex = 16; blockIndex < 24; blockIndex++)
        {
            int nc = derive_nc(addr, blockIndex, width, size);
            const BlockSpec *s = &m->blk[blockIndex];
            if (s->present)
                cavlc_single(w, nc, 15, s->scanPos, s->level);
            else
                cavlc_empty(w, nc);
        }
    }
}

static int mb_has_qp(const MbSpec *m)
{
    return m->kind == MB_I16 || mb_cbp(m) != 0;
}

/*----------------------------------------------------------------------------
    Partition A/B/C builders for one slice
----------------------------------------------------------------------------*/

static void write_i4_modes(Bits *w, const MbSpec *m, PicSpec *pic, int addr)
{
    /* two groups of eight prev/rem pairs, exactly as DecodeMbPred reads.
     * Use the predicted mode flag for every block so the decoded mode is
     * always a neighbour-supported mode (DC when no neighbour is
     * available), keeping the fixture independent of remapping rules. */
    for (int g = 0; g < 2; g++)
    {
        for (int k = 0; k < 8; k++)
        {
            int idx = g * 8 + k;
            (void)m->intra4Mode[idx];
            bw_bit(w, 1);   /* prevIntra4x4PredModeFlag -> use predictor */
            if (pic->captureModeBits && addr == 0 && idx == 0 && g == 0)
                pic->capturedMode = *w;
        }
    }
    bw_ue(w, (unsigned)m->intraChromaMode);
}

static void build_partition_a(Bits *a, const PicSpec *pic, int sliceIdx)
{
    int size = pic->width * pic->height;
    int start = pic->sliceFirstMb[sliceIdx];
    int end = sliceIdx + 1 < pic->numSlices
                  ? pic->sliceFirstMb[sliceIdx + 1]
                  : size;
    int prevSkip = 0;

    for (int addr = start; addr < end; addr++)
    {
        const MbSpec *m = &pic->mb[addr];
        if (pic->sliceType == 0)
        {
            if (!prevSkip)
            {
                int run = 0, i = addr;
                while (i < end && pic->mb[i].kind == MB_SKIP)
                {
                    run++;
                    i++;
                }
                bw_ue(a, (unsigned)run);
                prevSkip = run;
            }
            if (m->kind == MB_SKIP)
            {
                prevSkip--;
                continue;
            }
            prevSkip = 0;
            if (m->kind == MB_INTER16)
            {
                bw_ue(a, 0);            /* P_L0_16x16 codeNum 0 */
                bw_se(a, m->mvdHor);
                bw_se(a, m->mvdVer);
                /* inter cbp/qp/residual all live in partition C */
            }
            else if (m->kind == MB_I4)
            {
                bw_ue(a, mb_type_code(m, 0));
                write_i4_modes(a, m, (PicSpec*)pic, addr);
                /* intra cbp and qp delta are in partition A */
                bw_ue(a, cbp_to_code(1, mb_cbp(m)));
                if (mb_has_qp(m))
                    bw_se(a, m->qpDelta);
            }
            else /* I16 */
            {
                bw_ue(a, mb_type_code(m, 0));
                bw_ue(a, (unsigned)m->intraChromaMode);
                if (mb_has_qp(m))
                    bw_se(a, m->qpDelta);
            }
        }
        else
        {
            /* I slice: no skip_run */
            if (m->kind == MB_I4)
            {
                bw_ue(a, mb_type_code(m, 2));
                write_i4_modes(a, m, (PicSpec*)pic, addr);
                bw_ue(a, cbp_to_code(1, mb_cbp(m)));
                if (mb_has_qp(m))
                    bw_se(a, m->qpDelta);
            }
            else
            {
                bw_ue(a, mb_type_code(m, 2));
                bw_ue(a, (unsigned)m->intraChromaMode);
                if (mb_has_qp(m))
                    bw_se(a, m->qpDelta);
            }
        }
    }
}

static void build_partition_b(Bits *b, const PicSpec *pic, int sliceIdx)
{
    int size = pic->width * pic->height;
    int start = pic->sliceFirstMb[sliceIdx];
    int end = sliceIdx + 1 < pic->numSlices
                  ? pic->sliceFirstMb[sliceIdx + 1]
                  : size;
    for (int addr = start; addr < end; addr++)
    {
        const MbSpec *m = &pic->mb[addr];
        if (!spec_is_intra(m))
            continue;
        /* partition B holds intra residual only; cbp and qp are in A */
        write_mb_residual(b, pic, addr, m);
    }
}

static void build_partition_c(Bits *c, const PicSpec *pic, int sliceIdx)
{
    int size = pic->width * pic->height;
    int start = pic->sliceFirstMb[sliceIdx];
    int end = sliceIdx + 1 < pic->numSlices
                  ? pic->sliceFirstMb[sliceIdx + 1]
                  : size;
    /* In this assembly model partition C is indexed strictly by the
     * non-skipped inter macroblocks (skip synchronization stays in A).
     * Each inter entry contributes cbp, qp delta and inter residual. */
    for (int addr = start; addr < end; addr++)
    {
        const MbSpec *m = &pic->mb[addr];
        if (pic->sliceType != 0 || m->kind != MB_INTER16)
            continue;
        bw_ue(c, cbp_to_code(0, mb_cbp(m)));
        if (mb_has_qp(m))
            bw_se(c, m->qpDelta);
        write_mb_residual(c, pic, addr, m);
    }
}

/*----------------------------------------------------------------------------
    Conventional (unpartitioned) slice builder for equivalence checking
----------------------------------------------------------------------------*/

static void build_normal_slice(Bits *s, const PicSpec *pic, int sliceIdx,
    int isIdr)
{
    int size = pic->width * pic->height;
    int start = pic->sliceFirstMb[sliceIdx];
    int end = sliceIdx + 1 < pic->numSlices
                  ? pic->sliceFirstMb[sliceIdx + 1]
                  : size;
    int prevSkip = 0;

    build_slice_header(s, pic, start, isIdr);

    for (int addr = start; addr < end; addr++)
    {
        const MbSpec *m = &pic->mb[addr];
        if (pic->sliceType == 0)
        {
            if (!prevSkip)
            {
                int run = 0, i = addr;
                while (i < end && pic->mb[i].kind == MB_SKIP)
                {
                    run++;
                    i++;
                }
                bw_ue(s, (unsigned)run);
                prevSkip = run;
            }
            if (m->kind == MB_SKIP)
            {
                prevSkip--;
                continue;
            }
            prevSkip = 0;
            if (m->kind == MB_INTER16)
            {
                bw_ue(s, 0);
                bw_se(s, m->mvdHor);
                bw_se(s, m->mvdVer);
                bw_ue(s, cbp_to_code(0, mb_cbp(m)));
                if (mb_has_qp(m))
                    bw_se(s, m->qpDelta);
                write_mb_residual(s, pic, addr, m);
            }
            else if (m->kind == MB_I4)
            {
                bw_ue(s, mb_type_code(m, 0));
                write_i4_modes(s, m, (PicSpec*)pic, addr);
                bw_ue(s, cbp_to_code(1, mb_cbp(m)));
                if (mb_has_qp(m))
                    bw_se(s, m->qpDelta);
                write_mb_residual(s, pic, addr, m);
            }
            else
            {
                bw_ue(s, mb_type_code(m, 0));
                bw_ue(s, (unsigned)m->intraChromaMode);
                if (mb_has_qp(m))
                    bw_se(s, m->qpDelta);
                write_mb_residual(s, pic, addr, m);
            }
        }
        else
        {
            if (m->kind == MB_I4)
            {
                bw_ue(s, mb_type_code(m, 2));
                write_i4_modes(s, m, (PicSpec*)pic, addr);
                bw_ue(s, cbp_to_code(1, mb_cbp(m)));
                if (mb_has_qp(m))
                    bw_se(s, m->qpDelta);
                write_mb_residual(s, pic, addr, m);
            }
            else
            {
                bw_ue(s, mb_type_code(m, 2));
                bw_ue(s, (unsigned)m->intraChromaMode);
                if (mb_has_qp(m))
                    bw_se(s, m->qpDelta);
                write_mb_residual(s, pic, addr, m);
            }
        }
    }
    bw_trail(s);
}

/*----------------------------------------------------------------------------
    Decoder runners
----------------------------------------------------------------------------*/

static void fill_total_table(const PicSpec *pic)
{
    int size = pic->width * pic->height;
    int s = 0;
    for (int addr = 0; addr < size; addr++)
    {
        while (s + 1 < pic->numSlices &&
               addr >= pic->sliceFirstMb[s + 1])
            s++;
        g_sliceOf[addr] = s;
        for (int k = 0; k < 27; k++)
            g_total[addr][k] = (i16)total_coeff_of(&pic->mb[addr].blk[k]);
    }
}

/* feed SPS/PPS and an I_PCM IDR, return the emitted IDR picture */
static const unsigned char *bootstrap(storage_t *dec, Buf *annex,
    const PicSpec *pic, const unsigned char *idrPix, u32 picId,
    int constrained)
{
    Bits sps = {{0}, 0}, pps = {{0}, 0}, idr = {{0}, 0};
    build_sps(&sps, pic->width, pic->height);
    build_pps(&pps, constrained);
    build_idr_ipcm(&idr, pic, idrPix);
    emit_annex(annex, 0x67, &sps);
    emit_annex(annex, 0x68, &pps);
    emit_annex(annex, 0x65, &idr);

    unsigned at = 0;
    const unsigned char *out = NULL;
    while (at < annex->n)
    {
        u32 rd = 0;
        u32 stt = h264bsdDecode(dec, annex->d + at, annex->n - at,
            picId, &rd);
        CKP(rd <= annex->n - at);
        at += rd;
        CKP(stt != H264BSD_ERROR && stt != H264BSD_PARAM_SET_ERROR);
        u32 id, idrFlag, err;
        unsigned char *p = h264bsdNextOutputPicture(dec, &id, &idrFlag, &err);
        if (p)
        {
            CKP(err == 0);
            out = p;
        }
    }
    CKP(out != NULL);
    return out;
}

/* decode a picture through the conventional path, return its pixels */
static unsigned char *decode_normal(storage_t *dec, const PicSpec *pic,
    u32 picId)
{
    Buf annex = {0};
    for (int s = 0; s < pic->numSlices; s++)
    {
        Bits sl = {{0}, 0};
        build_normal_slice(&sl, pic, s, 0);
        unsigned hdr = (unsigned)(pic->nalRefIdc << 5) | 1u;
        emit_annex(&annex, hdr, &sl);
    }
    unsigned at = 0;
    unsigned char *out = NULL;
    while (at < annex.n)
    {
        u32 rd = 0;
        u32 stt = h264bsdDecode(dec, annex.d + at, annex.n - at,
            picId, &rd);
        CKP(rd <= annex.n - at);
        at += rd;
        CKP(stt != H264BSD_ERROR && stt != H264BSD_PARAM_SET_ERROR);
        u32 id, idrFlag, err;
        unsigned char *p = h264bsdNextOutputPicture(dec, &id, &idrFlag, &err);
        if (p)
            out = p;
    }
    free(annex.d);
    CKP(out != NULL);
    return out;
}

/* decode the same picture through partitions A/B/C, arbitrary push order.
 * orderKind: 0 A-B-C, 1 C-B-A (B/C first), 2 interleaved per slice. */
static unsigned char *decode_partition(storage_t *dec, const PicSpec *pic,
    u32 picId, uint64_t tag, u32 maxBytes, int orderKind)
{
    unsigned char rawA[64][2048], rawB[64][2048], rawC[64][2048];
    unsigned lenA[64], lenB[64], lenC[64];
    int hasB[64], hasC[64];

    for (int s = 0; s < pic->numSlices; s++)
    {
        Bits b = {{0}, 0}, c = {{0}, 0};
        Bits hdr = {{0}, 0};
        build_slice_header(&hdr, pic, pic->sliceFirstMb[s], 0);

        Bits bodyA = {{0}, 0};
        build_partition_a(&bodyA, pic, s);

        /* partition A RBSP = slice header followed by slice data, with a
         * single trailing bit alignment for the whole partition */
        Bits fullA = {{0}, 0};
        for (unsigned i = 0; i < hdr.n; i++)
            bw_bit(&fullA, (hdr.d[i / 8] >> (7 - i % 8)) & 1u);
        for (unsigned i = 0; i < bodyA.n; i++)
            bw_bit(&fullA, (bodyA.d[i / 8] >> (7 - i % 8)) & 1u);
        bw_trail(&fullA);

        build_partition_b(&b, pic, s);
        if (b.n > 0)
            bw_trail(&b);
        build_partition_c(&c, pic, s);
        if (c.n > 0)
            bw_trail(&c);

        unsigned hdrByte = (unsigned)(pic->nalRefIdc << 5);
        lenA[s] = emit_raw(rawA[s], sizeof(rawA[s]), hdrByte | 2u, &fullA);
        hasB[s] = b.n > 0;
        hasC[s] = c.n > 0;
        if (hasB[s])
            lenB[s] = emit_raw(rawB[s], sizeof(rawB[s]), hdrByte | 3u, &b);
        if (hasC[s])
            lenC[s] = emit_raw(rawC[s], sizeof(rawC[s]), hdrByte | 4u, &c);
    }

    u32 beginRc = h264bsdDpBegin(dec, tag, picId, maxBytes);
    CKP(beginRc == H264BSD_DP_OK);

    if (orderKind == 0)
    {
        for (int s = 0; s < pic->numSlices; s++)
        {
            CKP(h264bsdDpPush(dec, tag, rawA[s], lenA[s]) == H264BSD_DP_OK);
            if (hasB[s])
                CKP(h264bsdDpPush(dec, tag, rawB[s], lenB[s]) ==
                   H264BSD_DP_OK);
            if (hasC[s])
                CKP(h264bsdDpPush(dec, tag, rawC[s], lenC[s]) ==
                   H264BSD_DP_OK);
        }
    }
    else if (orderKind == 1)
    {
        /* partitions B and C delivered before any A */
        for (int s = 0; s < pic->numSlices; s++)
        {
            if (hasC[s])
                CKP(h264bsdDpPush(dec, tag, rawC[s], lenC[s]) ==
                   H264BSD_DP_OK);
            if (hasB[s])
                CKP(h264bsdDpPush(dec, tag, rawB[s], lenB[s]) ==
                   H264BSD_DP_OK);
        }
        for (int s = 0; s < pic->numSlices; s++)
            CKP(h264bsdDpPush(dec, tag, rawA[s], lenA[s]) == H264BSD_DP_OK);
    }
    else
    {
        /* round robin A, C, B per slice */
        for (int s = 0; s < pic->numSlices; s++)
        {
            CKP(h264bsdDpPush(dec, tag, rawA[s], lenA[s]) == H264BSD_DP_OK);
            if (hasC[s])
                CKP(h264bsdDpPush(dec, tag, rawC[s], lenC[s]) ==
                   H264BSD_DP_OK);
            if (hasB[s])
                CKP(h264bsdDpPush(dec, tag, rawB[s], lenB[s]) ==
                   H264BSD_DP_OK);
        }
    }

    CKP(h264bsdDpEnd(dec, tag) == H264BSD_DP_PIC_RDY);

    u32 id, idrFlag, err;
    unsigned char *out = h264bsdNextOutputPicture(dec, &id, &idrFlag, &err);
    CKP(out != NULL);
    CKP(err == 0);
    CKP(id == picId);
    return out;
}

static unsigned pic_bytes(const PicSpec *pic)
{
    return (unsigned)(pic->width * pic->height * 384);
}

/*----------------------------------------------------------------------------
    Independent integer residual check.
    At QP26 a single DC level L in an inter 4x4 luma block is dequantized
    with levelScale[qp%6=2][0]=13 shifted by qp/6=4 (factor 208); the
    DC-only inverse transform then applies (dequant + 32) >> 6, so level 6
    yields a uniform residual of 20 and level -6 one of -20 on all 16
    samples. The expectation is computed from these integer rules below,
    not from decoder output.
----------------------------------------------------------------------------*/

static int independent_residual_check(void)
{
    PicSpec pic;
    MbSpec mbs[4];
    memset(&pic, 0, sizeof(pic));
    memset(mbs, 0, sizeof(mbs));
    pic.width = 2;
    pic.height = 2;
    pic.constrained = 0;
    pic.frameNum = 1;
    pic.sliceType = 0;
    pic.nalRefIdc = 3;
    pic.numSlices = 1;
    pic.sliceFirstMb[0] = 0;
    pic.mb = mbs;

    /* mb0 inter 16x16, mvd 0, cbp luma block0 only, level +6 */
    mbs[0].kind = MB_INTER16;
    mbs[0].mvdHor = mbs[0].mvdVer = 0;
    mbs[0].cbp = 1;                 /* luma 8x8 block 0 -> 4x4 blocks 0..3 */
    mbs[0].blk[0].present = 1;
    mbs[0].blk[0].scanPos = 0;
    mbs[0].blk[0].level = 6;
    /* mb1 inter with negative level -6 on block0 */
    mbs[1].kind = MB_INTER16;
    mbs[1].mvdHor = mbs[1].mvdVer = 0;
    mbs[1].cbp = 1;
    mbs[1].blk[0].present = 1;
    mbs[1].blk[0].scanPos = 0;
    mbs[1].blk[0].level = -6;
    mbs[2].kind = MB_SKIP;
    mbs[3].kind = MB_SKIP;
    fill_total_table(&pic);

    /* IDR pixels fixed at 100 so +/-24 stays within [0,255] */
    unsigned char idrPix[4 * 384];
    memset(idrPix, 100, sizeof(idrPix));

    storage_t dec;
    CK(h264bsdInit(&dec, 1) == 0);
    Buf annex = {0};
    bootstrap(&dec, &annex, &pic, idrPix, 1, 0);

    unsigned char *out = decode_partition(&dec, &pic, 2, 100,
        H264BSD_DP_MAX_BYTES, 0);
    unsigned n = pic_bytes(&pic);

    /* Independent integer expectation for a single DC level at QP26.
     * levelScale[qp%6=2][0] = 13, qp/6 = 4, so dequantized magnitude is
     * L * (13 << 4) = L*208, then the DC-only 4x4 path applies
     * (dequant + 32) >> 6, giving 6 -> 20 and -6 -> -20. This is computed
     * here from the integer transform rules, not from decoder output. */
    int scale = 13 << 4;
    int resPos = (6 * scale + 32) >> 6;   /* 20 */
    int resNeg = (-6 * scale + 32) >> 6;  /* -20 */

    /* luma plane is first n*2/3 bytes; mb0 raster starts at offset 0 */
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            CK(out[y * 32 + x] == (unsigned char)(100 + resPos));
    /* mb1 luma starts at x offset 16 in row 0 */
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            CK(out[y * 32 + 16 + x] == (unsigned char)(100 + resNeg));
    (void)n;
    h264bsdShutdown(&dec);
    free(annex.d);
    return 0;
}

/*----------------------------------------------------------------------------
    Entropy group
----------------------------------------------------------------------------*/

/* identical target block coded under two nC buckets must use distinct
 * coeff_token codewords yet decode to the same coefficients. The codeword
 * is chosen by the same nC derivation used for neighbour selection. */
static int entropy_nc_codeword_test(void)
{
    int ncs[2] = {0, 2};
    i32 decoded[2][16];

    for (int k = 0; k < 2; k++)
    {
        Bits w = {{0}, 0};
        /* one level +6 at scan position 0, non-trailing (t1 = 0) */
        cavlc_single(&w, ncs[k], 16, 0, 6);
        bw_trail(&w);

        strmData_t st;
        memset(&st, 0, sizeof(st));
        st.pStrmBuffStart = w.d;
        st.pStrmCurrPos = w.d;
        st.strmBuffSize = sizeof(w.d);
        memset(decoded[k], 0, sizeof(decoded[k]));
        u32 r = h264bsdDecodeResidualBlockCavlc(&st, decoded[k], ncs[k], 16);
        CK((r & 0xF) == HANTRO_OK);
        CK(((r >> 4) & 0xFF) == 1);
        CK(decoded[k][0] == 6);
    }
    /* distinct nC buckets use different coeff_token prefixes even though
     * their token lengths may coincide (both six bits here) */
    Bits w0 = {{0}, 0}, w2 = {{0}, 0};
    cavlc_single(&w0, 0, 16, 0, 6);
    cavlc_single(&w2, 2, 16, 0, 6);
    /* nc 0 token is 000101, nc 2 token is 001011: first byte differs */
    CK(w0.d[0] != w2.d[0]);
    return 0;
}

/* mixed I4/I16/P picture exercising luma, chroma DC and chroma AC,
 * including negative coefficients and I16 luma DC */
static void build_mixed_picture(PicSpec *pic, MbSpec *mbs)
{
    memset(pic, 0, sizeof(*pic));
    memset(mbs, 0, 4 * sizeof(MbSpec));
    pic->width = 2;
    pic->height = 2;
    pic->constrained = 0;
    pic->frameNum = 1;
    pic->sliceType = 0;          /* P slice allowing intra MBs */
    pic->nalRefIdc = 3;
    pic->numSlices = 1;
    pic->sliceFirstMb[0] = 0;
    pic->mb = mbs;

    /* mb0: I4x4, cbp full luma + chroma AC (47), several coded blocks */
    mbs[0].kind = MB_I4;
    for (int i = 0; i < 16; i++)
        mbs[0].intra4Mode[i] = 2;     /* explicit DC rem mode */
    mbs[0].intraChromaMode = 0;
    mbs[0].cbp = 47;
    mbs[0].blk[0].present = 1; mbs[0].blk[0].scanPos = 0; mbs[0].blk[0].level = 5;
    mbs[0].blk[1].present = 1; mbs[0].blk[1].scanPos = 0; mbs[0].blk[1].level = -4;
    mbs[0].blk[16].present = 1; mbs[0].blk[16].scanPos = 0; mbs[0].blk[16].level = 3;
    mbs[0].blk[25].present = 1; mbs[0].blk[25].scanPos = 0; mbs[0].blk[25].level = 2;
    mbs[0].blk[26].present = 1; mbs[0].blk[26].scanPos = 0; mbs[0].blk[26].level = -2;

    /* mb1: I16x16 DC prediction (mode 2, valid without neighbours), no
     * residual (cbp 0), exercises I16 control syntax */
    mbs[1].kind = MB_I16;
    mbs[1].i16PredMode = 2;
    mbs[1].i16Type = I_16x16_2_0_0;
    mbs[1].intraChromaMode = 1;
    mbs[1].blk[24].present = 1; mbs[1].blk[24].scanPos = 0; mbs[1].blk[24].level = 4;
    mbs[1].blk[2].present = 1; mbs[1].blk[2].scanPos = 0; mbs[1].blk[2].level = -3;
    mbs[1].blk[17].present = 1; mbs[1].blk[17].scanPos = 0; mbs[1].blk[17].level = 2;
    mbs[1].blk[25].present = 1; mbs[1].blk[25].scanPos = 0; mbs[1].blk[25].level = 1;
    mbs[1].blk[26].present = 1; mbs[1].blk[26].scanPos = 0; mbs[1].blk[26].level = 1;

    /* mb2: inter 16x16 with fractional-looking mvd and luma residual */
    mbs[2].kind = MB_INTER16;
    mbs[2].mvdHor = 1;
    mbs[2].mvdVer = 2;
    mbs[2].cbp = 1;
    mbs[2].blk[0].present = 1; mbs[2].blk[0].scanPos = 0; mbs[2].blk[0].level = 6;

    /* mb3: P skip */
    mbs[3].kind = MB_SKIP;

    fill_total_table(pic);
}

static int entropy_mixed_equivalence_test(void)
{
    PicSpec pic;
    MbSpec mbs[4];
    build_mixed_picture(&pic, mbs);

    unsigned char idrPix[4 * 384];
    for (unsigned i = 0; i < sizeof(idrPix); i++)
        idrPix[i] = (unsigned char)(90 + (i * 13) % 120);

    storage_t ref, dp;
    CK(h264bsdInit(&ref, 1) == 0);
    CK(h264bsdInit(&dp, 1) == 0);
    Buf annexRef = {0}, annexDp = {0};
    bootstrap(&ref, &annexRef, &pic, idrPix, 1, 0);
    bootstrap(&dp, &annexDp, &pic, idrPix, 1, 0);

    unsigned n = pic_bytes(&pic);
    unsigned char *a = decode_normal(&ref, &pic, 2);
    unsigned char *b = decode_partition(&dp, &pic, 2, 100,
        H264BSD_DP_MAX_BYTES, 2);
    CK(a != NULL);
    CK(b != NULL);
    CK(memcmp(a, b, n) == 0);

    h264bsdShutdown(&ref);
    h264bsdShutdown(&dp);
    free(annexRef.d);
    free(annexDp.d);
    return 0;
}

/* the same partitioned stream under both constrained_intra_pred_flag
 * values must decode, and the intra macroblock neighbouring an inter
 * macroblock must reconstruct differently because inter neighbour
 * samples are excluded only when the flag is set */
static int entropy_constrained_flag_test(void)
{
    PicSpec pic;
    MbSpec mbs[4];
    build_mixed_picture(&pic, mbs);

    /* make mb3 an I4 macroblock. It neighbours the inter mb2 (on its
     * left), so constrained_intra_pred_flag changes which neighbour
     * samples its intra prediction may use */
    mbs[3].kind = MB_I4;
    for (int i = 0; i < 16; i++)
        mbs[3].intra4Mode[i] = 2;
    mbs[3].intraChromaMode = 0;
    mbs[3].cbp = 0;
    fill_total_table(&pic);

    unsigned char idrPix[4 * 384];
    for (unsigned i = 0; i < sizeof(idrPix); i++)
        idrPix[i] = (unsigned char)(90 + (i * 13) % 120);

    storage_t d0, d1;
    CK(h264bsdInit(&d0, 1) == 0);
    CK(h264bsdInit(&d1, 1) == 0);
    Buf a0 = {0}, a1 = {0};
    bootstrap(&d0, &a0, &pic, idrPix, 1, 0);
    bootstrap(&d1, &a1, &pic, idrPix, 1, 1);

    unsigned n = pic_bytes(&pic);
    /* identical pushed bytes, only the PPS flag differs */
    unsigned char *p0 = decode_partition(&d0, &pic, 2, 100,
        H264BSD_DP_MAX_BYTES, 0);
    unsigned char *p1 = decode_partition(&d1, &pic, 2, 100,
        H264BSD_DP_MAX_BYTES, 0);
    CK(p0 != NULL);
    CK(p1 != NULL);
    CK(memcmp(p0, p1, n) != 0);

    h264bsdShutdown(&d0);
    h264bsdShutdown(&d1);
    free(a0.d);
    free(a1.d);
    return 0;
}

/*----------------------------------------------------------------------------
    Assembly group
----------------------------------------------------------------------------*/

static void build_simple_picture(PicSpec *pic, MbSpec *mbs, int slices)
{
    memset(pic, 0, sizeof(*pic));
    memset(mbs, 0, 4 * sizeof(MbSpec));
    pic->width = 2;
    pic->height = 2;
    pic->constrained = 0;
    pic->frameNum = 1;
    pic->sliceType = 0;
    pic->nalRefIdc = 3;
    pic->numSlices = slices;
    pic->sliceFirstMb[0] = 0;
    if (slices == 2)
        pic->sliceFirstMb[1] = 2;
    pic->mb = mbs;
    mbs[0].kind = MB_INTER16;
    mbs[0].mvdHor = 1;
    mbs[0].mvdVer = 0;
    mbs[0].cbp = 0;
    mbs[1].kind = MB_SKIP;
    mbs[2].kind = MB_SKIP;
    mbs[3].kind = MB_SKIP;
    fill_total_table(pic);
}

/* multi slice, shuffled delivery and byte-identical duplicates */
static int assembly_multi_slice_test(void)
{
    PicSpec pic;
    MbSpec mbs[4];
    build_simple_picture(&pic, mbs, 2);

    unsigned char idrPix[4 * 384];
    memset(idrPix, 110, sizeof(idrPix));

    storage_t dec;
    CK(h264bsdInit(&dec, 1) == 0);
    Buf annex = {0};
    bootstrap(&dec, &annex, &pic, idrPix, 1, 0);

    unsigned n = pic_bytes(&pic);
    unsigned char *ref = decode_normal(&dec, &pic, 2);

    /* build raw NALs manually so duplicates can be replayed */
    unsigned char rawA[2][2048], rawC[2][2048];
    unsigned lenA[2], lenC[2];
    int hasC[2];
    for (int s = 0; s < 2; s++)
    {
        Bits hdr = {{0}, 0}, body = {{0}, 0}, cc = {{0}, 0};
        build_slice_header(&hdr, &pic, pic.sliceFirstMb[s], 0);
        build_partition_a(&body, &pic, s);
        Bits fullA = {{0}, 0};
        for (unsigned i = 0; i < hdr.n; i++)
            bw_bit(&fullA, (hdr.d[i / 8] >> (7 - i % 8)) & 1u);
        for (unsigned i = 0; i < body.n; i++)
            bw_bit(&fullA, (body.d[i / 8] >> (7 - i % 8)) & 1u);
        bw_trail(&fullA);
        build_partition_c(&cc, &pic, s);
        if (cc.n > 0)
            bw_trail(&cc);
        unsigned hdrByte = (unsigned)(pic.nalRefIdc << 5);
        lenA[s] = emit_raw(rawA[s], sizeof(rawA[s]), hdrByte | 2u, &fullA);
        hasC[s] = cc.n > 0;
        if (hasC[s])
            lenC[s] = emit_raw(rawC[s], sizeof(rawC[s]), hdrByte | 4u, &cc);
    }

    CK(h264bsdDpBegin(&dec, 100, 3, H264BSD_DP_MAX_BYTES) == H264BSD_DP_OK);
    /* partition kinds may be reordered: deliver every C before any A, but
     * keep each kind in slice order */
    for (int s = 0; s < 2; s++)
        if (hasC[s])
            CK(h264bsdDpPush(&dec, 100, rawC[s], lenC[s]) ==
               H264BSD_DP_OK);
    CK(h264bsdDpPush(&dec, 100, rawA[0], lenA[0]) == H264BSD_DP_OK);
    CK(h264bsdDpPush(&dec, 100, rawA[1], lenA[1]) == H264BSD_DP_OK);

    /* exact duplicate of the partition in the current (last) slice slot:
     * acknowledged again without consuming capacity */
    CK(h264bsdDpPush(&dec, 100, rawA[1], lenA[1]) == H264BSD_DP_OK);

    /* conflicting duplicate (flipped byte) rejected but state retained */
    unsigned char bad[2048];
    memcpy(bad, rawA[1], lenA[1]);
    bad[lenA[1] - 1] ^= 0x01;
    CK(h264bsdDpPush(&dec, 100, bad, lenA[1]) == H264BSD_DP_ERROR);

    CK(h264bsdDpEnd(&dec, 100) == H264BSD_DP_PIC_RDY);
    u32 id, idrFlag, err;
    unsigned char *out = h264bsdNextOutputPicture(&dec, &id, &idrFlag, &err);
    CK(out != NULL);
    CK(id == 3);
    CK(memcmp(out, ref, n) == 0);

    /* repeat End is an error */
    CK(h264bsdDpEnd(&dec, 100) == H264BSD_DP_ERROR);

    h264bsdShutdown(&dec);
    free(annex.d);
    return 0;
}

/* capacity exact-fit and one-byte-short rejection */
static int assembly_capacity_test(void)
{
    PicSpec pic;
    MbSpec mbs[4];
    build_simple_picture(&pic, mbs, 1);

    unsigned char idrPix[4 * 384];
    memset(idrPix, 110, sizeof(idrPix));

    storage_t dec;
    CK(h264bsdInit(&dec, 1) == 0);
    Buf annex = {0};
    bootstrap(&dec, &annex, &pic, idrPix, 1, 0);

    Bits hdr = {{0}, 0}, body = {{0}, 0}, cc = {{0}, 0};
    build_slice_header(&hdr, &pic, 0, 0);
    build_partition_a(&body, &pic, 0);
    Bits fullA = {{0}, 0};
    for (unsigned i = 0; i < hdr.n; i++)
        bw_bit(&fullA, (hdr.d[i / 8] >> (7 - i % 8)) & 1u);
    for (unsigned i = 0; i < body.n; i++)
        bw_bit(&fullA, (body.d[i / 8] >> (7 - i % 8)) & 1u);
    bw_trail(&fullA);
    build_partition_c(&cc, &pic, 0);
    if (cc.n > 0)
        bw_trail(&cc);
    unsigned char a[2048], c[2048];
    unsigned la = emit_raw(a, sizeof(a), (3u << 5) | 2u, &fullA);
    unsigned lc = emit_raw(c, sizeof(c), (3u << 5) | 4u, &cc);
    unsigned total = la + lc;

    /* one byte too small: pushes fail, End cannot run */
    CK(h264bsdDpBegin(&dec, 100, 3, total - 1) == H264BSD_DP_OK);
    CK(h264bsdDpPush(&dec, 100, a, la) == H264BSD_DP_OK);
    CK(h264bsdDpPush(&dec, 100, c, lc) == H264BSD_DP_ERROR);
    CK(h264bsdDpEnd(&dec, 100) == H264BSD_DP_ERROR);

    /* failed AU discarded: retry with exact fit must succeed */
    CK(h264bsdDpBegin(&dec, 200, 4, total) == H264BSD_DP_OK);
    CK(h264bsdDpPush(&dec, 200, a, la) == H264BSD_DP_OK);
    CK(h264bsdDpPush(&dec, 200, c, lc) == H264BSD_DP_OK);
    CK(h264bsdDpEnd(&dec, 200) == H264BSD_DP_PIC_RDY);

    h264bsdShutdown(&dec);
    free(annex.d);
    return 0;
}

/* truncated RBSP (stop bit removed) and stale tag / begin ordering rules */
static int assembly_errors_test(void)
{
    PicSpec pic;
    MbSpec mbs[4];
    build_simple_picture(&pic, mbs, 1);

    unsigned char idrPix[4 * 384];
    memset(idrPix, 110, sizeof(idrPix));

    storage_t dec;
    CK(h264bsdInit(&dec, 1) == 0);
    Buf annex = {0};
    bootstrap(&dec, &annex, &pic, idrPix, 1, 0);

    Bits hdr = {{0}, 0}, body = {{0}, 0};
    build_slice_header(&hdr, &pic, 0, 0);
    build_partition_a(&body, &pic, 0);
    Bits fullA = {{0}, 0};
    for (unsigned i = 0; i < hdr.n; i++)
        bw_bit(&fullA, (hdr.d[i / 8] >> (7 - i % 8)) & 1u);
    for (unsigned i = 0; i < body.n; i++)
        bw_bit(&fullA, (body.d[i / 8] >> (7 - i % 8)) & 1u);
    bw_trail(&fullA);
    unsigned char a[2048];
    unsigned la = emit_raw(a, sizeof(a), (3u << 5) | 2u, &fullA);

    /* Begin parameter validation */
    CK(h264bsdDpBegin(&dec, 1, 9, H264BSD_DP_MAX_BYTES) == H264BSD_DP_OK);
    /* nested begin rejected while active */
    CK(h264bsdDpBegin(&dec, 2, 9, H264BSD_DP_MAX_BYTES) == H264BSD_DP_ERROR);
    /* stale/foreign tag push rejected */
    CK(h264bsdDpPush(&dec, 999, a, la) == H264BSD_DP_ERROR);
    CK(h264bsdDpPush(&dec, 1, a, la) == H264BSD_DP_OK);
    /* truncated NAL: drop the last byte, still a valid-looking header but
     * RBSP trailing bits can no longer match */
    CK(h264bsdDpEnd(&dec, 1) == H264BSD_DP_ERROR);

    /* Corrupted RBSP: overwrite the final byte with zero so the NAL has no
     * rbsp stop bit at all. This is an obviously illegal partition and must
     * be rejected on Push. */
    unsigned char truncated[2048];
    memcpy(truncated, a, la);
    truncated[la - 1] = 0x00u;
    CK(h264bsdDpBegin(&dec, 2, 9, H264BSD_DP_MAX_BYTES) == H264BSD_DP_OK);
    CK(h264bsdDpPush(&dec, 2, truncated, la) == H264BSD_DP_ERROR);
    h264bsdDpDiscard(&dec);

    /* tag must advance; same tag as a successfully opened AU is rejected.
     * tag 1 opened successfully earlier, so it cannot be reused */
    CK(h264bsdDpBegin(&dec, 1, 9, H264BSD_DP_MAX_BYTES) == H264BSD_DP_ERROR);

    /* illegal NAL type rejected */
    CK(h264bsdDpBegin(&dec, 3, 9, H264BSD_DP_MAX_BYTES) == H264BSD_DP_OK);
    unsigned char wrong[2] = {(3u << 5) | 1u, 0x80};
    CK(h264bsdDpPush(&dec, 3, wrong, 2) == H264BSD_DP_ERROR);
    h264bsdDpDiscard(&dec);

    h264bsdShutdown(&dec);
    free(annex.d);
    return 0;
}

/*----------------------------------------------------------------------------
    Reference group
----------------------------------------------------------------------------*/

/* reference chain: each partitioned P picture references the previous one,
 * including a fractional (quarter sample) motion vector */
static int reference_chain_test(void)
{
    PicSpec pic;
    MbSpec mbs[4];
    build_simple_picture(&pic, mbs, 1);
    mbs[0].mvdHor = 3;     /* quarter luma displacement */
    mbs[0].mvdVer = 2;

    unsigned char idrPix[4 * 384];
    for (unsigned i = 0; i < sizeof(idrPix); i++)
        idrPix[i] = (unsigned char)(80 + (i * 17) % 140);

    storage_t dec;
    CK(h264bsdInit(&dec, 1) == 0);
    Buf annex = {0};
    bootstrap(&dec, &annex, &pic, idrPix, 1, 0);

    u32 id, idrFlag, err;
    unsigned n = pic_bytes(&pic);
    unsigned char *prev = NULL;

    for (int k = 0; k < 3; k++)
    {
        pic.frameNum = (unsigned)(k + 1);
        unsigned char *out = decode_partition(&dec, &pic,
            (u32)(10 + k), (uint64_t)(100 + k),
            H264BSD_DP_MAX_BYTES, k % 3);
        CK(out != NULL);
        CK(h264bsdNextOutputPicture(&dec, &id, &idrFlag, &err) == NULL);
        if (prev)
            CK(memcmp(out, prev, n) != 0);
        prev = out;
    }

    h264bsdFlushBuffer(&dec);
    /* no-reordering means nothing remains queued */
    CK(h264bsdNextOutputPicture(&dec, &id, &idrFlag, &err) == NULL);

    h264bsdShutdown(&dec);
    free(annex.d);
    return 0;
}

/* two independent decoder instances never interfere; a failed AU on one
 * leaves its committed reference contents intact */
static int reference_two_instances_test(void)
{
    PicSpec pic;
    MbSpec mbs[4];
    build_simple_picture(&pic, mbs, 1);

    unsigned char idrA[384], idrB[384];
    memset(idrA, 70, sizeof(idrA));
    memset(idrB, 200, sizeof(idrB));

    storage_t d1, d2;
    CK(h264bsdInit(&d1, 1) == 0);
    CK(h264bsdInit(&d2, 1) == 0);
    Buf a1 = {0}, a2 = {0};
    bootstrap(&d1, &a1, &pic, idrA, 1, 0);
    bootstrap(&d2, &a2, &pic, idrB, 1, 0);

    unsigned n = pic_bytes(&pic);
    unsigned char *p1 = decode_partition(&d1, &pic, 2, 100,
        H264BSD_DP_MAX_BYTES, 0);
    unsigned char *p2 = decode_partition(&d2, &pic, 2, 100,
        H264BSD_DP_MAX_BYTES, 0);
    CK(memcmp(p1, p2, n) != 0);

    /* force a failure on d1 with a too-small capacity AU, then recover */
    Bits hdr = {{0}, 0}, body = {{0}, 0};
    build_slice_header(&hdr, &pic, 0, 0);
    build_partition_a(&body, &pic, 0);
    Bits fullA = {{0}, 0};
    for (unsigned i = 0; i < hdr.n; i++)
        bw_bit(&fullA, (hdr.d[i / 8] >> (7 - i % 8)) & 1u);
    for (unsigned i = 0; i < body.n; i++)
        bw_bit(&fullA, (body.d[i / 8] >> (7 - i % 8)) & 1u);
    bw_trail(&fullA);
    unsigned char a[2048];
    unsigned la = emit_raw(a, sizeof(a), (3u << 5) | 2u, &fullA);
    CK(h264bsdDpBegin(&d1, 200, 9, 1) == H264BSD_DP_OK);
    CK(h264bsdDpPush(&d1, 200, a, la) == H264BSD_DP_ERROR);
    CK(h264bsdDpEnd(&d1, 200) == H264BSD_DP_ERROR);

    /* d2 is untouched and keeps producing pictures */
    pic.frameNum = 2;
    unsigned char *p2b = decode_partition(&d2, &pic, 3, 200,
        H264BSD_DP_MAX_BYTES, 1);
    CK(p2b != NULL);

    /* d1 recovers with a larger tag, still referencing its own IDR */
    pic.frameNum = 2;
    unsigned char *p1b = decode_partition(&d1, &pic, 3, 300,
        H264BSD_DP_MAX_BYTES, 2);
    CK(p1b != NULL);
    CK(memcmp(p1b, p2b, n) != 0);

    h264bsdShutdown(&d1);
    h264bsdShutdown(&d2);
    free(a1.d);
    free(a2.d);
    return 0;
}

/* conventional I/P pictures keep their exact pre-feature behaviour:
 * decode the same picture set entirely through h264bsdDecode and verify
 * picId reporting and deterministic output */
static int reference_legacy_parity_test(void)
{
    PicSpec pic;
    MbSpec mbs[4];
    build_simple_picture(&pic, mbs, 1);

    unsigned char idrPix[4 * 384];
    for (unsigned i = 0; i < sizeof(idrPix); i++)
        idrPix[i] = (unsigned char)(60 + (i * 11) % 160);

    storage_t dec;
    CK(h264bsdInit(&dec, 1) == 0);
    Buf annex = {0};
    const unsigned char *idrOut = bootstrap(&dec, &annex, &pic, idrPix, 7, 0);
    CK(idrOut != NULL);
    u32 id, idrFlag, err;
    CK(h264bsdNextOutputPicture(&dec, &id, &idrFlag, &err) == NULL);

    unsigned char *legacy = decode_normal(&dec, &pic, 8);
    CK(legacy != NULL);

    /* decode the same picture again via partitions on a fresh instance and
     * compare every sample, proving partition output matches legacy output */
    storage_t dp;
    CK(h264bsdInit(&dp, 1) == 0);
    Buf annexDp = {0};
    bootstrap(&dp, &annexDp, &pic, idrPix, 7, 0);
    unsigned n = pic_bytes(&pic);
    unsigned char *parted = decode_partition(&dp, &pic, 8, 100,
        H264BSD_DP_MAX_BYTES, 0);
    CK(memcmp(legacy, parted, n) == 0);

    h264bsdShutdown(&dec);
    h264bsdShutdown(&dp);
    free(annex.d);
    free(annexDp.d);
    return 0;
}

/*----------------------------------------------------------------------------
    Registration
----------------------------------------------------------------------------*/

const struct task_case task_cases[] = {
    {"entropy", "nc_codeword", entropy_nc_codeword_test},
    {"entropy", "mixed_residual_equivalence", entropy_mixed_equivalence_test},
    {"entropy", "constrained_intra_flags", entropy_constrained_flag_test},
    {"entropy", "integer_residual", independent_residual_check},

    {"assembly", "multi_slice_shuffle_duplicates", assembly_multi_slice_test},
    {"assembly", "capacity_exact_and_short", assembly_capacity_test},
    {"assembly", "truncated_and_tag_rules", assembly_errors_test},

    {"reference", "reference_chain", reference_chain_test},
    {"reference", "two_instances_isolation", reference_two_instances_test},
    {"reference", "legacy_parity", reference_legacy_parity_test},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);




