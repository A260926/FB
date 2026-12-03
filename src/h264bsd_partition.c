/*
 * Data partition (H.264 NAL unit types 2/3/4, partitions A/B/C) assembly
 * and decoding. Partition A carries the slice header and the macroblock
 * control syntax, partition B carries intra coded macroblock residual
 * data and partition C inter coded macroblock residual data. The three
 * partitions are delivered out of band and possibly out of order, then
 * reassembled here and decoded with the same macroblock, transform,
 * prediction, clipping and deblocking machinery as ordinary slices.
 */

#include "h264bsd_partition.h"

#include "h264bsd_byte_stream.h"
#include "h264bsd_cavlc.h"
#include "h264bsd_deblocking.h"
#include "h264bsd_dpb.h"
#include "h264bsd_macroblock_layer.h"
#include "h264bsd_neighbour.h"
#include "h264bsd_pic_order_cnt.h"
#include "h264bsd_slice_data.h"
#include "h264bsd_slice_header.h"
#include "h264bsd_storage.h"
#include "h264bsd_util.h"
#include "h264bsd_vlc.h"

#include <stdlib.h>
#include <string.h>

/*------------------------------------------------------------------------------
    Local defines
------------------------------------------------------------------------------*/

#define DP_KIND_A 0u
#define DP_KIND_B 1u
#define DP_KIND_C 2u

/* Initial number of slice slots, grown on demand. */
#define DP_SLICE_GRANULE 8u

/*------------------------------------------------------------------------------
    Local data types
------------------------------------------------------------------------------*/

typedef struct
{
    u8 *rbsp;          /* emulation prevention removed, NAL header stripped */
    u32 rbspSize;
    u8 *ebsp;          /* exact NAL bytes as handed in by the application */
    u32 present;
    u32 nalLen;        /* original NAL length, used for duplicate compares */
    u32 nalRefIdc;
} dpPart_t;

typedef struct
{
    u32 present;               /* partition A for this slice has been seen */
    u32 firstMb;               /* first_mb_in_slice, slice identity */
    nalUnit_t nal;
    sliceHeader_t header;
    /* read position in partition A right after the slice header, where the
     * slice data syntax begins */
    strmData_t aHeaderEnd;
    dpPart_t part[3];
} dpSlice_t;

struct h264bsdDpState
{
    uint64_t tag;
    u32 picId;
    u32 maxBytes;
    u32 usedBytes;
    u32 ended;
    u32 count[3];       /* number of NALs accepted per partition kind */
    u32 capSlices;
    dpSlice_t *slices;
};

/* per macroblock decoding context selecting the A/B/C stream readers */
typedef struct
{
    strmData_t *a;
    strmData_t *b;
    strmData_t *c;
    u32 haveB;
    u32 haveC;
} dpMbCtx_t;

/*------------------------------------------------------------------------------
    Local function prototypes
------------------------------------------------------------------------------*/

static u32 DpRemoveEmulation(const u8 *ebsp, u32 len, u8 **rbsp,
    u32 *rbspLen);
static void DpFreeState(struct h264bsdDpState *st);
static u32 DpCheckConfig(storage_t *pStorage);
static u32 DpCbpIntra16x16(mbType_e mbType);
static u32 DpDecodeMbPred(strmData_t *pStrmData, mbPred_t *pMbPred,
    mbType_e mbType, u32 numRefIdxActive);
static u32 DpDecodeSubMbPred(strmData_t *pStrmData, subMbPred_t *pSubMbPred,
    mbType_e mbType, u32 numRefIdxActive);
static u32 DpDetermineNc(mbStorage_t *pMb, u32 blockIndex, i16 *pTotalCoeff);
static u32 DpDecodeResidual(dpMbCtx_t *ctx, residual_t *pResidual,
    mbStorage_t *pMb, mbType_e mbType, u32 codedBlockPattern);
static u32 DpDecodeMacroblockLayer(dpMbCtx_t *ctx, macroblockLayer_t *pMbLayer,
    mbStorage_t *pMb, u32 sliceType, u32 numRefIdxActive);
static u32 DpDecodeSliceData(storage_t *pStorage, dpSlice_t *slice,
    image_t *currImage);
static u32 DpValidateMarking(sliceHeader_t *sh);
static u32 DpDecodePicture(storage_t *pStorage, struct h264bsdDpState *st);

/*------------------------------------------------------------------------------
    Remove emulation prevention bytes from an EBSP. Mirrors the rules of
    h264bsdExtractNalUnit but works on an application owned copy.
------------------------------------------------------------------------------*/
static u32 DpRemoveEmulation(const u8 *ebsp, u32 len, u8 **rbsp,
    u32 *rbspLen)
{
    u32 i, zeroCount;
    u8 *out;

    out = (u8*)malloc(len ? len : 1u);
    if (out == NULL)
        return HANTRO_NOK;

    zeroCount = 0;
    *rbspLen = 0;
    for (i = 0; i < len; i++)
    {
        u8 byte = ebsp[i];
        if (zeroCount == 2 && byte == 0x03)
        {
            /* emulation prevention byte shall not be the last byte and the
             * following byte shall be 0..3 */
            if (i + 1u >= len || ebsp[i + 1] > 0x03)
            {
                free(out);
                return HANTRO_NOK;
            }
            zeroCount = 0;
            continue;
        }
        /* raw RBSP shall not contain 0x000000, 0x000001 or 0x000002 */
        if (zeroCount == 2 && byte <= 0x02)
        {
            free(out);
            return HANTRO_NOK;
        }
        out[(*rbspLen)++] = byte;
        zeroCount = byte == 0 ? zeroCount + 1 : 0;
    }

    *rbsp = out;
    return HANTRO_OK;
}

/*------------------------------------------------------------------------------
    Release every allocation owned by a partition state, then the state.
------------------------------------------------------------------------------*/
static void DpFreeState(struct h264bsdDpState *st)
{
    u32 i, k;

    if (st == NULL)
        return;

    if (st->slices != NULL)
    {
        for (i = 0; i < st->capSlices; i++)
        {
            for (k = 0; k < 3; k++)
            {
                free(st->slices[i].part[k].rbsp);
                free(st->slices[i].part[k].ebsp);
            }
        }
        free(st->slices);
    }
    free(st);
}

void h264bsdDpDiscard(storage_t *pStorage)
{
    if (pStorage == NULL)
        return;
    DpFreeState(pStorage->dpState);
    pStorage->dpState = NULL;
}

/*------------------------------------------------------------------------------
    Reject bitstream configurations outside the supported partition range.
    The conventional h264bsdDecode entry keeps its existing capabilities.
------------------------------------------------------------------------------*/
static u32 DpCheckConfig(storage_t *pStorage)
{
    seqParamSet_t *sps;
    picParamSet_t *pps;

    if (pStorage->activeSps == NULL || pStorage->activePps == NULL)
        return HANTRO_NOK;

    sps = pStorage->activeSps;
    pps = pStorage->activePps;

    /* Extended profile only, progressive 8-bit YUV420, POC type 2, no frame
     * num gaps, single slice group, no redundant slices, CAVLC and no
     * weighted prediction. The SPS/PPS parsers already reject field coding,
     * CABAC and weighted prediction, check the remaining constraints. */
    if (sps->profileIdc != 88u)
        return HANTRO_NOK;
    if (sps->picOrderCntType != 2u)
        return HANTRO_NOK;
    if (sps->gapsInFrameNumValueAllowedFlag != HANTRO_FALSE)
        return HANTRO_NOK;
    if (pps->numSliceGroups != 1u)
        return HANTRO_NOK;
    if (pps->redundantPicCntPresentFlag != HANTRO_FALSE)
        return HANTRO_NOK;
    if (pps->constrainedIntraPredFlag > 1u)
        return HANTRO_NOK;

    return HANTRO_OK;
}

/* A syntactically valid RBSP always ends in rbsp_trailing_bits whose stop
 * one bit makes the final byte non-zero. A zero final byte therefore has no
 * terminator and is an obviously illegal partition. Full trailing bit
 * validation is also performed while decoding in DpDecodeSliceData. */
static u32 DpCheckTrailingBits(const u8 *rbsp, u32 rbspLen)
{
    if (rbspLen == 0u)
        return HANTRO_NOK;
    if (rbsp[rbspLen - 1u] == 0x00u)
        return HANTRO_NOK;
    return HANTRO_OK;
}

/* Read first_mb_in_slice (the leading exp-golomb symbol of the RBSP) from a
 * partition A NAL body without keeping any decoder state. Used to identify
 * the slice for duplicate/conflict detection. */
static u32 DpPeekFirstMb(const u8 *ebsp, u32 length, u32 *firstMb)
{
    u8 *rbsp = NULL;
    u32 rbspLen = 0;
    strmData_t strm;
    u32 value;
    u32 rc;

    if (DpRemoveEmulation(ebsp, length, &rbsp, &rbspLen) != HANTRO_OK)
        return HANTRO_NOK;

    memset(&strm, 0, sizeof(strm));
    strm.pStrmBuffStart = rbsp;
    strm.pStrmCurrPos = rbsp;
    strm.strmBuffSize = rbspLen;

    rc = h264bsdDecodeExpGolombUnsigned(&strm, &value);
    free(rbsp);
    if (rc != HANTRO_OK)
        return HANTRO_NOK;
    *firstMb = value;
    return HANTRO_OK;
}

/*------------------------------------------------------------------------------
    Open a partitioned access unit.
------------------------------------------------------------------------------*/
u32 h264bsdDpBegin(storage_t *pStorage, uint64_t auTag, u32 picId,
    u32 maxBytes)
{
    struct h264bsdDpState *st;

    if (pStorage == NULL)
        return H264BSD_DP_ERROR;

    /* parameter errors while an access unit is active must not disturb it */
    if (pStorage->dpState != NULL)
        return H264BSD_DP_ERROR;

    /* only callable between pictures, and only after the parameter sets and
     * the initial IDR have established the decoding context */
    if (pStorage->picStarted != HANTRO_FALSE)
        return H264BSD_DP_ERROR;
    if (pStorage->mb == NULL || pStorage->activeSps == NULL)
        return H264BSD_DP_ERROR;
    if (maxBytes < 1u || maxBytes > H264BSD_DP_MAX_BYTES)
        return H264BSD_DP_ERROR;
    if (auTag <= pStorage->dpLastTag)
        return H264BSD_DP_ERROR;
    if (DpCheckConfig(pStorage) != HANTRO_OK)
        return H264BSD_DP_ERROR;

    st = (struct h264bsdDpState*)calloc(1, sizeof(*st));
    if (st == NULL)
        return H264BSD_DP_ERROR;

    st->slices = (dpSlice_t*)calloc(DP_SLICE_GRANULE, sizeof(dpSlice_t));
    if (st->slices == NULL)
    {
        free(st);
        return H264BSD_DP_ERROR;
    }
    st->capSlices = DP_SLICE_GRANULE;
    st->tag = auTag;
    st->picId = picId;
    st->maxBytes = maxBytes;

    pStorage->dpState = st;
    /* the tag is consumed by a successful Begin, so it can never be reused
     * even if the access unit later fails and is discarded */
    pStorage->dpLastTag = auTag;
    return H264BSD_DP_OK;
}

/*------------------------------------------------------------------------------
    Accept one partition NAL unit.
------------------------------------------------------------------------------*/
u32 h264bsdDpPush(storage_t *pStorage, uint64_t auTag, const u8 *nal,
    u32 length)
{
    struct h264bsdDpState *st;
    u32 kind, idx, forbidden, refIdc, nalType;
    u8 *rbsp = NULL;
    u8 *ebspCopy = NULL;
    u32 rbspLen = 0;
    dpSlice_t *sl;
    dpPart_t *part;

    if (pStorage == NULL || nal == NULL || length == 0u)
        return H264BSD_DP_ERROR;

    st = pStorage->dpState;
    if (st == NULL || st->ended || auTag != st->tag)
        return H264BSD_DP_ERROR;

    /* NAL header: forbidden_zero_bit, nal_ref_idc, nal_unit_type */
    forbidden = (nal[0] >> 7) & 0x1u;
    refIdc = (nal[0] >> 5) & 0x3u;
    nalType = nal[0] & 0x1fu;
    if (forbidden || (nalType < 2u) || (nalType > 4u) || length < 2u)
        return H264BSD_DP_ERROR;
    kind = nalType - 2u;

    /* Byte identical retransmission of any partition already held for this
     * access unit is acknowledged without consuming capacity. */
    for (idx = 0; idx < st->count[kind]; idx++)
    {
        dpPart_t *held = &st->slices[idx].part[kind];
        if (held->present && held->nalLen == length &&
            memcmp(held->ebsp, nal, length) == 0)
            return H264BSD_DP_OK;
    }

    /* Partition A carries first_mb_in_slice which uniquely identifies the
     * slice; use it to detect a conflicting retransmission targeting an
     * existing slice and to assign the slot. B and C partitions are paired
     * by arrival order instead. */
    if (kind == DP_KIND_A)
    {
        u32 firstMb;
        if (DpPeekFirstMb(nal + 1, length - 1u, &firstMb) != HANTRO_OK)
            return H264BSD_DP_ERROR;
        for (idx = 0; idx < st->count[kind]; idx++)
        {
            if (st->slices[idx].present &&
                st->slices[idx].firstMb == firstMb)
                return H264BSD_DP_ERROR; /* same slice, changed bytes */
        }
    }

    /* genuinely new partition: occupies the next slice slot */
    idx = st->count[kind];

    /* grow slice storage if B/C arrive before any A */
    if (idx >= st->capSlices)
    {
        u32 newCap = st->capSlices + DP_SLICE_GRANULE;
        dpSlice_t *grown = (dpSlice_t*)realloc(st->slices,
            newCap * sizeof(dpSlice_t));
        if (grown == NULL)
            return H264BSD_DP_ERROR;
        memset(grown + st->capSlices, 0,
            DP_SLICE_GRANULE * sizeof(dpSlice_t));
        st->slices = grown;
        st->capSlices = newCap;
    }

    sl = &st->slices[idx];
    part = &sl->part[kind];

    if (part->present)
        return H264BSD_DP_ERROR;

    if (DpRemoveEmulation(nal + 1, length - 1u, &rbsp, &rbspLen) != HANTRO_OK)
        return H264BSD_DP_ERROR;
    if (rbspLen == 0u)
    {
        free(rbsp);
        return H264BSD_DP_ERROR;
    }
    /* reject truncated or malformed RBSP without valid trailing bits */
    if (DpCheckTrailingBits(rbsp, rbspLen) != HANTRO_OK)
    {
        free(rbsp);
        return H264BSD_DP_ERROR;
    }

    /* all NAL units of one access unit shall share nal_ref_idc */
    if (st->usedBytes != 0u)
    {
        u32 k, i, match = 0;
        for (k = 0; k < 3 && !match; k++)
        {
            for (i = 0; i < st->count[k]; i++)
            {
                if (st->slices[i].part[k].present &&
                    st->slices[i].part[k].nalRefIdc == refIdc)
                {
                    match = 1;
                    break;
                }
            }
        }
        if (!match)
        {
            free(rbsp);
            return H264BSD_DP_ERROR;
        }
    }

    if (st->usedBytes + length < st->usedBytes ||
        st->usedBytes + length > st->maxBytes)
    {
        free(rbsp);
        return H264BSD_DP_ERROR;
    }

    ebspCopy = (u8*)malloc(length);
    if (ebspCopy == NULL)
    {
        free(rbsp);
        return H264BSD_DP_ERROR;
    }
    memcpy(ebspCopy, nal, length);

    part->rbsp = rbsp;
    part->rbspSize = rbspLen;
    part->ebsp = ebspCopy;
    part->nalLen = length;
    part->nalRefIdc = refIdc;
    part->present = 1u;
    st->usedBytes += length;
    st->count[kind]++;

    if (kind == DP_KIND_A)
    {
        u32 firstMb;
        sl->present = 1u;
        sl->nal.nalRefIdc = refIdc;
        sl->nal.nalUnitType = NAL_CODED_SLICE;
        if (DpPeekFirstMb(nal + 1, length - 1u, &firstMb) == HANTRO_OK)
            sl->firstMb = firstMb;
    }

    return H264BSD_DP_OK;
}

/*------------------------------------------------------------------------------
    Copy of the static CbpIntra16x16 helper, identical semantics.
------------------------------------------------------------------------------*/
static u32 DpCbpIntra16x16(mbType_e mbType)
{
    u32 cbp, tmp;

    if (mbType >= I_16x16_0_0_1)
        cbp = 15;
    else
        cbp = 0;

    tmp = (mbType - I_16x16_0_0_0) >> 2;
    if (tmp > 2)
        tmp -= 3;

    cbp += tmp << 4;
    return(cbp);
}

/*------------------------------------------------------------------------------
    Copy of the static DecodeMbPred helper.
------------------------------------------------------------------------------*/
static u32 DpDecodeMbPred(strmData_t *pStrmData, mbPred_t *pMbPred,
    mbType_e mbType, u32 numRefIdxActive)
{
    u32 tmp, i, j, value;
    i32 itmp;

    switch (h264bsdMbPartPredMode(mbType))
    {
        case PRED_MODE_INTER:
            if (numRefIdxActive > 1)
            {
                for (i = h264bsdNumMbPart(mbType), j = 0; i--; j++)
                {
                    tmp = h264bsdDecodeExpGolombTruncated(pStrmData, &value,
                        (u32)(numRefIdxActive > 2));
                    if (tmp != HANTRO_OK || value >= numRefIdxActive)
                        return(HANTRO_NOK);
                    pMbPred->refIdxL0[j] = value;
                }
            }

            for (i = h264bsdNumMbPart(mbType), j = 0; i--; j++)
            {
                tmp = h264bsdDecodeExpGolombSigned(pStrmData, &itmp);
                if (tmp != HANTRO_OK)
                    return(tmp);
                pMbPred->mvdL0[j].hor = (i16)itmp;

                tmp = h264bsdDecodeExpGolombSigned(pStrmData, &itmp);
                if (tmp != HANTRO_OK)
                    return(tmp);
                pMbPred->mvdL0[j].ver = (i16)itmp;
            }
            break;

        case PRED_MODE_INTRA4x4:
            for (itmp = 0, i = 0; itmp < 2; itmp++)
            {
                value = h264bsdShowBits32(pStrmData);
                tmp = 0;
                for (j = 8; j--; i++)
                {
                    pMbPred->prevIntra4x4PredModeFlag[i] =
                        value & 0x80000000 ? HANTRO_TRUE : HANTRO_FALSE;
                    value <<= 1;
                    if (!pMbPred->prevIntra4x4PredModeFlag[i])
                    {
                        pMbPred->remIntra4x4PredMode[i] = value>>29;
                        value <<= 3;
                        tmp++;
                    }
                }
                if (h264bsdFlushBits(pStrmData, 8 + 3*tmp) == END_OF_STREAM)
                    return(HANTRO_NOK);
            }
            /* fall through */

        case PRED_MODE_INTRA16x16:
            tmp = h264bsdDecodeExpGolombUnsigned(pStrmData, &value);
            if (tmp != HANTRO_OK || value > 3)
                return(HANTRO_NOK);
            pMbPred->intraChromaPredMode = value;
            break;
    }

    return(HANTRO_OK);
}

/*------------------------------------------------------------------------------
    Copy of the static DecodeSubMbPred helper.
------------------------------------------------------------------------------*/
static u32 DpDecodeSubMbPred(strmData_t *pStrmData, subMbPred_t *pSubMbPred,
    mbType_e mbType, u32 numRefIdxActive)
{
    u32 tmp, i, j, value;
    i32 itmp;

    for (i = 0; i < 4; i++)
    {
        tmp = h264bsdDecodeExpGolombUnsigned(pStrmData, &value);
        if (tmp != HANTRO_OK || value > 3)
            return(HANTRO_NOK);
        pSubMbPred->subMbType[i] = (subMbType_e)value;
    }

    if ((numRefIdxActive > 1) && (mbType != P_8x8ref0))
    {
        for (i = 0; i < 4; i++)
        {
            tmp = h264bsdDecodeExpGolombTruncated(pStrmData, &value,
                (u32)(numRefIdxActive > 2));
            if (tmp != HANTRO_OK || value >= numRefIdxActive)
                return(HANTRO_NOK);
            pSubMbPred->refIdxL0[i] = value;
        }
    }

    for (i = 0; i < 4; i++)
    {
        j = 0;
        for (value = h264bsdNumSubMbPart(pSubMbPred->subMbType[i]);
             value--; j++)
        {
            tmp = h264bsdDecodeExpGolombSigned(pStrmData, &itmp);
            if (tmp != HANTRO_OK)
                return(tmp);
            pSubMbPred->mvdL0[i][j].hor = (i16)itmp;

            tmp = h264bsdDecodeExpGolombSigned(pStrmData, &itmp);
            if (tmp != HANTRO_OK)
                return(tmp);
            pSubMbPred->mvdL0[i][j].ver = (i16)itmp;
        }
    }

    return(HANTRO_OK);
}

/*------------------------------------------------------------------------------
    Copy of the static DetermineNc helper. Neighbour state lives in the
    macroblock storage and is never reset when switching B/C readers.
------------------------------------------------------------------------------*/
static u32 DpDetermineNc(mbStorage_t *pMb, u32 blockIndex, i16 *pTotalCoeff)
{
    u32 tmp;
    i32 n;
    const neighbour_t *neighbourA, *neighbourB;
    u8 neighbourAindex, neighbourBindex;

    neighbourA = h264bsdNeighbour4x4BlockA(blockIndex);
    neighbourB = h264bsdNeighbour4x4BlockB(blockIndex);
    neighbourAindex = neighbourA->index;
    neighbourBindex = neighbourB->index;
    if (neighbourA->mb == MB_CURR && neighbourB->mb == MB_CURR)
    {
        n = (pTotalCoeff[neighbourAindex] +
             pTotalCoeff[neighbourBindex] + 1)>>1;
    }
    else if (neighbourA->mb == MB_CURR)
    {
        n = pTotalCoeff[neighbourAindex];
        if (h264bsdIsNeighbourAvailable(pMb, pMb->mbB))
            n = (n + pMb->mbB->totalCoeff[neighbourBindex] + 1) >> 1;
    }
    else if (neighbourB->mb == MB_CURR)
    {
        n = pTotalCoeff[neighbourBindex];
        if (h264bsdIsNeighbourAvailable(pMb, pMb->mbA))
            n = (n + pMb->mbA->totalCoeff[neighbourAindex] + 1) >> 1;
    }
    else
    {
        n = tmp = 0;
        if (h264bsdIsNeighbourAvailable(pMb, pMb->mbA))
        {
            n = pMb->mbA->totalCoeff[neighbourAindex];
            tmp = 1;
        }
        if (h264bsdIsNeighbourAvailable(pMb, pMb->mbB))
        {
            if (tmp)
                n = (n + pMb->mbB->totalCoeff[neighbourBindex] + 1) >> 1;
            else
                n = pMb->mbB->totalCoeff[neighbourBindex];
        }
    }
    return((u32)n);
}

/*------------------------------------------------------------------------------
    Decode the residual of one macroblock. Intra syntax categories read
    partition B, inter categories read partition C. The nC derivation and
    coefficient storage are shared exactly as in the non-partition path.
------------------------------------------------------------------------------*/
static u32 DpDecodeResidual(dpMbCtx_t *ctx, residual_t *pResidual,
    mbStorage_t *pMb, mbType_e mbType, u32 codedBlockPattern)
{
    u32 i, j, tmp;
    i32 nc;
    u32 blockCoded;
    u32 blockIndex;
    u32 is16x16;
    u32 isIntra;
    i32 (*level)[16];
    strmData_t *resStrm;

    level = pResidual->level;
    isIntra = (h264bsdMbPartPredMode(mbType) != PRED_MODE_INTER);
    /* intra residual lives in B, inter residual in C */
    resStrm = isIntra ? ctx->b : ctx->c;
    if (resStrm == NULL)
        return(HANTRO_NOK);

    if (h264bsdMbPartPredMode(mbType) == PRED_MODE_INTRA16x16)
    {
        nc = (i32)DpDetermineNc(pMb, 0, pResidual->totalCoeff);
        tmp = h264bsdDecodeResidualBlockCavlc(resStrm, level[24], nc, 16);
        if ((tmp & 0xF) != HANTRO_OK)
            return(tmp);
        pResidual->totalCoeff[24] = (tmp >> 4) & 0xFF;
        is16x16 = HANTRO_TRUE;
    }
    else
        is16x16 = HANTRO_FALSE;

    for (i = 4, blockIndex = 0; i--;)
    {
        blockCoded = codedBlockPattern & 0x1;
        codedBlockPattern >>= 1;
        if (blockCoded)
        {
            for (j = 4; j--; blockIndex++)
            {
                nc = (i32)DpDetermineNc(pMb, blockIndex,
                    pResidual->totalCoeff);
                if (is16x16)
                {
                    tmp = h264bsdDecodeResidualBlockCavlc(resStrm,
                        level[blockIndex] + 1, nc, 15);
                    pResidual->coeffMap[blockIndex] = tmp >> 15;
                }
                else
                {
                    tmp = h264bsdDecodeResidualBlockCavlc(resStrm,
                        level[blockIndex], nc, 16);
                    pResidual->coeffMap[blockIndex] = tmp >> 16;
                }
                if ((tmp & 0xF) != HANTRO_OK)
                    return(tmp);
                pResidual->totalCoeff[blockIndex] = (tmp >> 4) & 0xFF;
            }
        }
        else
            blockIndex += 4;
    }

    blockCoded = codedBlockPattern & 0x3;
    if (blockCoded)
    {
        tmp = h264bsdDecodeResidualBlockCavlc(resStrm, level[25], -1, 4);
        if ((tmp & 0xF) != HANTRO_OK)
            return(tmp);
        pResidual->totalCoeff[25] = (tmp >> 4) & 0xFF;
        tmp = h264bsdDecodeResidualBlockCavlc(resStrm, level[25]+4, -1, 4);
        if ((tmp & 0xF) != HANTRO_OK)
            return(tmp);
        pResidual->totalCoeff[26] = (tmp >> 4) & 0xFF;
    }

    blockCoded = codedBlockPattern & 0x2;
    if (blockCoded)
    {
        for (i = 8; i--; blockIndex++)
        {
            nc = (i32)DpDetermineNc(pMb, blockIndex, pResidual->totalCoeff);
            tmp = h264bsdDecodeResidualBlockCavlc(resStrm,
                level[blockIndex] + 1, nc, 15);
            if ((tmp & 0xF) != HANTRO_OK)
                return(tmp);
            pResidual->totalCoeff[blockIndex] = (tmp >> 4) & 0xFF;
            pResidual->coeffMap[blockIndex] = (tmp >> 15);
        }
    }

    return(HANTRO_OK);
}

/*------------------------------------------------------------------------------
    Decode one macroblock layer with control syntax from partition A and
    residual syntax from partition B/C.
------------------------------------------------------------------------------*/
static u32 DpDecodeMacroblockLayer(dpMbCtx_t *ctx, macroblockLayer_t *pMbLayer,
    mbStorage_t *pMb, u32 sliceType, u32 numRefIdxActive)
{
    u32 tmp, value;
    i32 itmp;
    mbPartPredMode_e partMode;

    memset(pMbLayer, 0, sizeof(macroblockLayer_t));

    tmp = h264bsdDecodeExpGolombUnsigned(ctx->a, &value);
    if (tmp != HANTRO_OK)
        return(tmp);

    if (IS_I_SLICE(sliceType))
    {
        if ((value + 6) > 30)
            return(HANTRO_NOK);
        pMbLayer->mbType = (mbType_e)(value + 6);
    }
    else
    {
        if ((value + 1) > 30)
            return(HANTRO_NOK);
        pMbLayer->mbType = (mbType_e)(value + 1);
    }

    /* I_PCM has no data partition syntax */
    if (pMbLayer->mbType == I_PCM)
        return(HANTRO_NOK);

    partMode = h264bsdMbPartPredMode(pMbLayer->mbType);
    if ((partMode == PRED_MODE_INTER) &&
        (h264bsdNumMbPart(pMbLayer->mbType) == 4))
    {
        tmp = DpDecodeSubMbPred(ctx->a, &pMbLayer->subMbPred,
            pMbLayer->mbType, numRefIdxActive);
    }
    else
    {
        tmp = DpDecodeMbPred(ctx->a, &pMbLayer->mbPred,
            pMbLayer->mbType, numRefIdxActive);
    }
    if (tmp != HANTRO_OK)
        return(tmp);

    /* Intra macroblocks carry coded_block_pattern and mb_qp_delta in
     * partition A; inter macroblocks carry them in partition C. The
     * residual itself is read from B (intra) or C (inter). */
    {
        strmData_t *ctrlStrm =
            (partMode == PRED_MODE_INTER) ? ctx->c : ctx->a;

        if (partMode != PRED_MODE_INTRA16x16)
        {
            if (ctrlStrm == NULL)
                return(HANTRO_NOK);
            tmp = h264bsdDecodeExpGolombMapped(ctrlStrm, &value,
                (u32)(partMode == PRED_MODE_INTRA4x4));
            if (tmp != HANTRO_OK)
                return(tmp);
            pMbLayer->codedBlockPattern = value;
        }
        else
            pMbLayer->codedBlockPattern = DpCbpIntra16x16(pMbLayer->mbType);

        if (pMbLayer->codedBlockPattern ||
            (partMode == PRED_MODE_INTRA16x16))
        {
            if (ctrlStrm == NULL)
                return(HANTRO_NOK);
            tmp = h264bsdDecodeExpGolombSigned(ctrlStrm, &itmp);
            if (tmp != HANTRO_OK || (itmp < -26) || (itmp > 25))
                return(HANTRO_NOK);
            pMbLayer->mbQpDelta = itmp;

            tmp = DpDecodeResidual(ctx, &pMbLayer->residual, pMb,
                pMbLayer->mbType, pMbLayer->codedBlockPattern);
            if (tmp != HANTRO_OK)
                return(tmp);
        }
    }

    return(HANTRO_OK);
}

/*------------------------------------------------------------------------------
    Decode one slice with its A/B/C partition readers. Modelled on
    h264bsdDecodeSliceData, but macroblock layers are read through the
    partition aware parser.
------------------------------------------------------------------------------*/
static u32 DpDecodeSliceData(storage_t *pStorage, dpSlice_t *slice,
    image_t *currImage)
{
    u8 mbData[384 + 15 + 32];
    u8 *data;
    u32 tmp;
    u32 skipRun;
    u32 prevSkipped;
    u32 currMbAddr;
    u32 moreMbs;
    u32 mbCount;
    i32 qpY;
    macroblockLayer_t *mbLayer;
    dpMbCtx_t ctx;
    strmData_t strmA, strmB, strmC;

    data = (u8*)ALIGN(mbData, 16);
    mbLayer = pStorage->mbLayer;

    memset(&strmA, 0, sizeof(strmA));
    memset(&strmB, 0, sizeof(strmB));
    memset(&strmC, 0, sizeof(strmC));

    /* partition A holds header plus slice data; resume right after the
     * header that was parsed during access unit validation */
    strmA = slice->aHeaderEnd;
    if (strmA.pStrmBuffStart == NULL)
    {
        strmA.pStrmBuffStart = slice->part[DP_KIND_A].rbsp;
        strmA.pStrmCurrPos = strmA.pStrmBuffStart;
        strmA.strmBuffSize = slice->part[DP_KIND_A].rbspSize;
    }

    ctx.a = &strmA;
    ctx.b = NULL;
    ctx.c = NULL;
    ctx.haveB = 0;
    ctx.haveC = 0;

    if (slice->part[DP_KIND_B].present)
    {
        strmB.pStrmBuffStart = slice->part[DP_KIND_B].rbsp;
        strmB.pStrmCurrPos = strmB.pStrmBuffStart;
        strmB.strmBuffSize = slice->part[DP_KIND_B].rbspSize;
        ctx.b = &strmB;
        ctx.haveB = 1;
    }
    if (slice->part[DP_KIND_C].present)
    {
        strmC.pStrmBuffStart = slice->part[DP_KIND_C].rbsp;
        strmC.pStrmCurrPos = strmC.pStrmBuffStart;
        strmC.strmBuffSize = slice->part[DP_KIND_C].rbspSize;
        ctx.c = &strmC;
        ctx.haveC = 1;
    }

    currMbAddr = slice->header.firstMbInSlice;
    skipRun = 0;
    prevSkipped = HANTRO_FALSE;

    pStorage->slice->sliceId++;
    pStorage->slice->lastMbAddr = 0;
    mbCount = 0;
    qpY = (i32)pStorage->activePps->picInitQp + slice->header.sliceQpDelta;

    do
    {
        mbStorage_t *currMb = pStorage->mb + currMbAddr;

        if (currMb->decoded)
            return(HANTRO_NOK);

        currMb->sliceId = pStorage->slice->sliceId;
        currMb->disableDeblockingFilterIdc =
            slice->header.disableDeblockingFilterIdc;
        currMb->filterOffsetA = slice->header.sliceAlphaC0Offset;
        currMb->filterOffsetB = slice->header.sliceBetaOffset;
        currMb->chromaQpIndexOffset =
            pStorage->activePps->chromaQpIndexOffset;

        if (!IS_I_SLICE(slice->header.sliceType))
        {
            if (!prevSkipped)
            {
                tmp = h264bsdDecodeExpGolombUnsigned(&strmA, &skipRun);
                if (tmp != HANTRO_OK)
                    return(tmp);
                if (skipRun > (pStorage->picSizeInMbs - currMbAddr))
                    return(HANTRO_NOK);
                if (skipRun)
                {
                    prevSkipped = HANTRO_TRUE;
                    memset(&mbLayer->mbPred, 0, sizeof(mbPred_t));
                    mbLayer->mbType = P_Skip;
                }
            }
        }

        if (skipRun)
        {
            skipRun--;
        }
        else
        {
            prevSkipped = HANTRO_FALSE;
            tmp = DpDecodeMacroblockLayer(&ctx, mbLayer, currMb,
                slice->header.sliceType,
                slice->header.numRefIdxL0Active);
            if (tmp != HANTRO_OK)
                return(tmp);
        }

        tmp = h264bsdDecodeMacroblock(currMb, mbLayer, currImage,
            pStorage->dpb, &qpY, currMbAddr,
            pStorage->activePps->constrainedIntraPredFlag, data);
        if (tmp != HANTRO_OK)
            return(tmp);

        if (currMb->decoded == 1)
            mbCount++;

        moreMbs = (h264bsdMoreRbspData(&strmA) || skipRun) ?
            HANTRO_TRUE : HANTRO_FALSE;

        if (IS_I_SLICE(slice->header.sliceType))
            pStorage->slice->lastMbAddr = currMbAddr;

        currMbAddr = h264bsdNextMbAddress(pStorage->sliceGroupMap,
            pStorage->picSizeInMbs, currMbAddr);
        if (moreMbs && !currMbAddr)
            return(HANTRO_NOK);

    } while (moreMbs);

    if ((pStorage->slice->numDecodedMbs + mbCount) > pStorage->picSizeInMbs)
        return(HANTRO_NOK);
    pStorage->slice->numDecodedMbs += mbCount;

    /* every partition has its own RBSP stop bit and alignment */
    if (h264bsdRbspTrailingBits(&strmA) != HANTRO_OK)
        return(HANTRO_NOK);
    if (ctx.haveB && h264bsdRbspTrailingBits(&strmB) != HANTRO_OK)
        return(HANTRO_NOK);
    if (ctx.haveC && h264bsdRbspTrailingBits(&strmC) != HANTRO_OK)
        return(HANTRO_NOK);

    return(HANTRO_OK);
}

/*------------------------------------------------------------------------------
    Reference picture marking may only use short term sliding window
    semantics in the supported range.
------------------------------------------------------------------------------*/
static u32 DpValidateMarking(sliceHeader_t *sh)
{
    u32 i;

    if (!sh->decRefPicMarking.adaptiveRefPicMarkingModeFlag)
        return(HANTRO_OK);

    for (i = 0; i < MAX_NUM_MMC_OPERATIONS; i++)
    {
        u32 op = sh->decRefPicMarking.operation[i].
            memoryManagementControlOperation;
        if (op == 0)
            break;
        /* mmco 1 marks a short term reference unused and stays within the
         * short term range; long term related operations are rejected */
        if (op != 1)
            return(HANTRO_NOK);
    }
    return(HANTRO_OK);
}

/*------------------------------------------------------------------------------
    Validate and decode the fully assembled access unit.
------------------------------------------------------------------------------*/
static u32 DpDecodePicture(storage_t *pStorage, struct h264bsdDpState *st)
{
    u32 tmp, i;
    u32 numSlices;
    i32 picOrderCnt;
    mbStorage_t *mbBackup;
    u32 savedSliceId, savedNumDecoded, savedLastMb;
    u32 prevFirstMb, frameNum, refIdc, ppsId, sliceType;
    nalUnit_t firstNal;

    numSlices = st->count[DP_KIND_A];
    if (numSlices == 0u)
        return(HANTRO_NOK);
    /* no orphan B/C partitions */
    if (st->count[DP_KIND_B] > numSlices || st->count[DP_KIND_C] > numSlices)
        return(HANTRO_NOK);
    for (i = 0; i < numSlices; i++)
    {
        if (!st->slices[i].present ||
            !st->slices[i].part[DP_KIND_A].present)
            return(HANTRO_NOK);
    }

    /* parse and cross check every partition A header */
    prevFirstMb = 0xFFFFFFFFu;
    frameNum = 0;
    refIdc = 0xFFFFFFFFu;
    ppsId = 0xFFFFFFFFu;
    sliceType = 0xFFFFFFFFu;
    for (i = 0; i < numSlices; i++)
    {
        dpSlice_t *sl = &st->slices[i];
        strmData_t strm;

        memset(&strm, 0, sizeof(strm));
        strm.pStrmBuffStart = sl->part[DP_KIND_A].rbsp;
        strm.pStrmCurrPos = strm.pStrmBuffStart;
        strm.strmBuffSize = sl->part[DP_KIND_A].rbspSize;

        tmp = h264bsdDecodeSliceHeader(&strm, &sl->header,
            pStorage->activeSps, pStorage->activePps, &sl->nal);
        if (tmp != HANTRO_OK)
            return(HANTRO_NOK);
        /* remember where the slice data syntax starts in partition A */
        sl->aHeaderEnd = strm;

        if (i == 0)
        {
            if (sl->header.firstMbInSlice != 0u)
                return(HANTRO_NOK);
            frameNum = sl->header.frameNum;
            refIdc = sl->nal.nalRefIdc;
            ppsId = sl->header.picParameterSetId;
            sliceType = sl->header.sliceType;
            if (!IS_I_SLICE(sliceType) && !IS_P_SLICE(sliceType))
                return(HANTRO_NOK);
        }
        else
        {
            /* strict macroblock order, no overlap and no gap */
            if (sl->header.firstMbInSlice <= prevFirstMb)
                return(HANTRO_NOK);
            if (sl->header.frameNum != frameNum ||
                sl->nal.nalRefIdc != refIdc ||
                sl->header.picParameterSetId != ppsId)
                return(HANTRO_NOK);
            /* all slices of one picture share the I/P slice category */
            if (IS_I_SLICE(sliceType) != IS_I_SLICE(sl->header.sliceType))
                return(HANTRO_NOK);
            if (IS_P_SLICE(sliceType) != IS_P_SLICE(sl->header.sliceType))
                return(HANTRO_NOK);
        }

        if (sl->header.redundantPicCnt != 0)
            return(HANTRO_NOK);
        if (sl->header.firstMbInSlice >= pStorage->picSizeInMbs)
            return(HANTRO_NOK);
        if (DpValidateMarking(&sl->header) != HANTRO_OK)
            return(HANTRO_NOK);
        if (IS_P_SLICE(sl->header.sliceType) &&
            sl->header.refPicListReordering.refPicListReorderingFlagL0)
        {
            u32 j;
            for (j = 0; j < MAX_NUM_REF_PICS + 1; j++)
            {
                u32 cmd = sl->header.refPicListReordering.command[j].
                    reorderingOfPicNumsIdc;
                if (cmd == 3)
                    break;
                if (cmd == 2)
                    return(HANTRO_NOK);
            }
        }
        prevFirstMb = sl->header.firstMbInSlice;
    }

    /* back up macroblock and slice state so a failed decode leaves the
     * committed decoder state untouched */
    mbBackup = (mbStorage_t*)malloc(pStorage->picSizeInMbs *
        sizeof(mbStorage_t));
    if (mbBackup == NULL)
        return(HANTRO_NOK);
    memcpy(mbBackup, pStorage->mb,
        pStorage->picSizeInMbs * sizeof(mbStorage_t));
    savedSliceId = pStorage->slice->sliceId;
    savedNumDecoded = pStorage->slice->numDecodedMbs;
    savedLastMb = pStorage->slice->lastMbAddr;

    pStorage->numConcealedMbs = 0;
    pStorage->currentPicId = st->picId;
    pStorage->validSliceInAccessUnit = HANTRO_TRUE;
    pStorage->picStarted = HANTRO_TRUE;

    tmp = h264bsdCheckGapsInFrameNum(pStorage->dpb, frameNum,
        refIdc != 0,
        pStorage->activeSps->gapsInFrameNumValueAllowedFlag);
    if (tmp != HANTRO_OK)
        goto fail;

    pStorage->currImage->data = h264bsdAllocateDpbImage(pStorage->dpb);

    for (i = 0; i < numSlices; i++)
    {
        dpSlice_t *sl = &st->slices[i];

        pStorage->sliceHeader[0] = sl->header;
        pStorage->prevNalUnit[0] = sl->nal;

        h264bsdComputeSliceGroupMap(pStorage,
            sl->header.sliceGroupChangeCycle);
        h264bsdInitRefPicList(pStorage->dpb);
        tmp = h264bsdReorderRefPicList(pStorage->dpb,
            &sl->header.refPicListReordering, sl->header.frameNum,
            sl->header.numRefIdxL0Active);
        if (tmp != HANTRO_OK)
            goto fail;

        tmp = DpDecodeSliceData(pStorage, sl, pStorage->currImage);
        if (tmp != HANTRO_OK)
            goto fail;
    }

    if (!h264bsdIsEndOfPicture(pStorage))
        goto fail;

    /* full success: filter, advance POC, mark references and output */
    h264bsdFilterPicture(pStorage->currImage, pStorage->mb);
    h264bsdResetStorage(pStorage);

    firstNal = st->slices[0].nal;
    picOrderCnt = h264bsdDecodePicOrderCnt(pStorage->poc,
        pStorage->activeSps, &st->slices[0].header, &firstNal);

    if (refIdc != 0)
    {
        tmp = h264bsdMarkDecRefPic(pStorage->dpb,
            &st->slices[0].header.decRefPicMarking,
            pStorage->currImage, frameNum, picOrderCnt,
            HANTRO_FALSE, st->picId, pStorage->numConcealedMbs);
    }
    else
    {
        tmp = h264bsdMarkDecRefPic(pStorage->dpb, NULL,
            pStorage->currImage, frameNum, picOrderCnt,
            HANTRO_FALSE, st->picId, pStorage->numConcealedMbs);
    }
    if (tmp != HANTRO_OK)
        goto fail;

    pStorage->picStarted = HANTRO_FALSE;
    pStorage->validSliceInAccessUnit = HANTRO_FALSE;
    free(mbBackup);
    return(HANTRO_OK);

fail:
    /* restore all decoder state modified during the failed attempt */
    memcpy(pStorage->mb, mbBackup,
        pStorage->picSizeInMbs * sizeof(mbStorage_t));
    pStorage->slice->sliceId = savedSliceId;
    pStorage->slice->numDecodedMbs = savedNumDecoded;
    pStorage->slice->lastMbAddr = savedLastMb;
    pStorage->picStarted = HANTRO_FALSE;
    pStorage->validSliceInAccessUnit = HANTRO_FALSE;
    free(mbBackup);
    return(HANTRO_NOK);
}

/*------------------------------------------------------------------------------
    Assemble and decode the access unit.
------------------------------------------------------------------------------*/
u32 h264bsdDpEnd(storage_t *pStorage, uint64_t auTag)
{
    struct h264bsdDpState *st;
    u32 result;

    if (pStorage == NULL)
        return H264BSD_DP_ERROR;

    st = pStorage->dpState;
    if (st == NULL || st->ended || auTag != st->tag)
        return H264BSD_DP_ERROR;

    st->ended = 1u;

    result = DpDecodePicture(pStorage, st);
    if (result == HANTRO_OK)
        pStorage->dpLastTag = st->tag;

    /* success or failure, all staged data is consumed/discarded */
    h264bsdDpDiscard(pStorage);

    return result == HANTRO_OK ? H264BSD_DP_PIC_RDY : H264BSD_DP_ERROR;
}
