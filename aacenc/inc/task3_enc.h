/*
 * task3_enc.h - fixed 3.0-layout (SCE tag=0 C + CPE tag=0 L/R) encoder
 * path.
 *
 * The legacy 1/2-channel path in aacenc_core.c is untouched; when
 * AACENC_CONFIG.nChannelsOut == TASK3_CHANNELS the core delegates here.
 *
 * Design invariants required by the task:
 *  - three real MDCT / psychoacoustic / quantization channels; C owns an
 *    independent block-switching and threshold history, L/R keep the
 *    original synchronized common-window / grouping / M/S rules;
 *  - one shared 64-bit phase budget, one shared bit reservoir and one frame
 *    ceiling (see task3_enc.c for the exact integer formulas);
 *  - PE-driven dynamic allocation between the two elements with in-frame
 *    re-quantization if the ceiling is threatened;
 *  - exactly one ADTS header (channelConfiguration=3), one END / fill /
 *    alignment settlement per access unit; raw output carries the same
 *    two audio elements without the ADTS header.
 */
#ifndef _TASK3_ENC_H_
#define _TASK3_ENC_H_

#include "aacenc_core.h"
#include "task3_obs.h"

#define TASK3_EL_COUNT 2   /* element 0 = SCE(C), element 1 = CPE(L/R) */

/* Per-instance persistent state for the 3.0 path.  All large arrays are
 * embedded so a single mem_malloc block owns the context; the pointer fields
 * inside PSY_DATA / QC_OUT_CHANNEL point into the embedded buffers. */
typedef struct Task3Enc {
    AAC_ENCODER *enc;

    int sampleRate;
    int bitRate;
    Word16 sampIndex;
    Word16 bandwidth;

    /* ---- shared exact frame budget / reservoir ledger ---- */
    uint64_t phase;            /* 64-bit byte-compensation phase remainder */
    int32_t  resBits;          /* current shared reservoir (bits) */
    int32_t  resCap;           /* legal upper clamp for the reservoir */
    int32_t  avgFloorBits;     /* floor(bitRate*1024/sampleRate) */
    int      frameIndex;       /* complete frames encoded on this instance */

    /* ---- psychoacoustic configurations (shared tables) ---- */
    PSY_CONFIGURATION_LONG  confLong;
    PSY_CONFIGURATION_SHORT confShort;

    /* ---- per-channel real psy state: 0=C, 1=L, 2=R ---- */
    PSY_DATA   psyData[TASK3_CHANNELS];
    TNS_DATA   tnsData[TASK3_CHANNELS];
    Word32     tnsScratch[TASK3_CHANNELS * FRAME_LEN_LONG];
    Word32     mdctSpecBuf[TASK3_CHANNELS * FRAME_LEN_LONG];
    Word16     delayBuf[TASK3_CHANNELS * BLOCK_SWITCHING_OFFSET];

    /* ---- psy output: one channel view per physical channel and one
     * PSY_OUT_ELEMENT per audio element (SCE uses row 0 of its own) ---- */
    PSY_OUT_CHANNEL  psyOutCh[TASK3_CHANNELS];
    PSY_OUT_ELEMENT  psyOutEl[TASK3_EL_COUNT];

    /* ---- quantization output channels with owned backing storage ---- */
    QC_OUT_CHANNEL qcCh[TASK3_CHANNELS];
    Word16  quantBuf[TASK3_CHANNELS * FRAME_LEN_LONG];
    Word16  scfBuf[TASK3_CHANNELS * MAX_GROUPED_SFB];
    UWord16 maxBuf[TASK3_CHANNELS * MAX_GROUPED_SFB];

    /* ---- per-element threshold / PE history and bit distribution ---- */
    ADJ_THR_STATE adj[TASK3_EL_COUNT];
    QC_OUT_ELEMENT qEl[TASK3_EL_COUNT];
    Word16 chDist[TASK3_EL_COUNT][2];
    Word16 logFF[TASK3_EL_COUNT][2][MAX_GROUPED_SFB];
    Word16 logNRL[TASK3_EL_COUNT][2][MAX_GROUPED_SFB];
    Word16 logEn[TASK3_EL_COUNT][2][MAX_GROUPED_SFB];

    /* ---- scratch bit buffer for exact per-element bit measurement ---- */
    struct BIT_BUF scratchBB;
    UWord8 scratchBytes[16384];

    /* ---- read-only observation snapshot for task_support tests ---- */
    Task3FrameStats stats;
} Task3Enc;

/* Allocate and initialize the 3.0 context for an opened encoder. */
Word16 Task3Open(AAC_ENCODER *hAacEnc, const AACENC_CONFIG *config);

/* Encode exactly one complete 1024-sample-per-channel interleaved PCM frame
 * (3072 samples) into outBytes and set *numOutBytes to the frame length. */
Word16 Task3EncodeFrame(AAC_ENCODER *aacEnc,
                        Word16 *timeSignal,
                        UWord8 *outBytes,
                        VO_U32 *numOutBytes);

/* Release the context allocated by Task3Open. */
void Task3Close(AAC_ENCODER *hAacEnc, VO_MEM_OPERATOR *pMemOP);

#endif /* _TASK3_ENC_H_ */
