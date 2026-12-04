/*
 * target_ledger.h - independent integer ledger for the task3 shared frame
 * budget / byte-compensation phase / bit reservoir.
 *
 * This is a from-scratch implementation of the formulas in the task
 * specification, kept separate from the encoder's own ledger so the budget
 * group can cross-check the observation snapshot frame by frame.  All
 * arithmetic is 64-bit where the spec asks for 64-bit phase math.
 */
#ifndef TASK_SUPPORT_TARGET_LEDGER_H
#define TASK_SUPPORT_TARGET_LEDGER_H

#include <stdint.h>

#define T3L_MAX_FRAME_BITS 18432
#define T3L_COEF_TOTAL     (6144 * 3)

typedef struct {
    uint64_t phase;      /* carried phase remainder (units of bitRate*1024) */
    int      res;        /* current shared reservoir, bits */
    int      cap;        /* reservoir clamp ceiling, bits */
    int      avgFloor;   /* floor(bitRate*1024/sampleRate) */
    int      frames;
} T3Ledger;

static void t3l_init(T3Ledger *L, int bitRate, int sampleRate)
{
    L->phase = 0;
    L->avgFloor = (int)((int64_t)bitRate * 1024 / sampleRate);
    L->cap = (int)(8 * ((T3L_COEF_TOTAL - L->avgFloor) / 8));
    L->res = L->cap;      /* initial reservoir is the cap */
    L->frames = 0;
}

/* Advance one genuinely encoded complete frame.  rawBits is the actual
 * raw_data_block size in bits (ADTS header excluded).  Returns the new
 * reservoir level; out parameters receive the frame's budget values. */
static int t3l_step(T3Ledger *L, int bitRate, int sampleRate, int rawBits,
                    uint64_t *phaseRemainder, int *avgBytes, int *avgBits,
                    int *resIn, int *ceiling)
{
    uint64_t den = 8ULL * (uint64_t)sampleRate;
    int rIn = L->res;
    int rOut;

    L->phase += (uint64_t)bitRate * 1024ULL;
    *avgBytes = (int)(L->phase / den);
    L->phase %= den;
    *phaseRemainder = L->phase;
    *avgBits = *avgBytes * 8;

    *resIn = rIn;
    *ceiling = *avgBits + rIn;
    if (*ceiling > T3L_MAX_FRAME_BITS)
        *ceiling = T3L_MAX_FRAME_BITS;

    rOut = rIn + *avgBits - rawBits;
    if (rOut < 0) rOut = 0;
    if (rOut > L->cap) rOut = L->cap;
    L->res = rOut;
    L->frames++;
    return rOut;
}

#endif /* TASK_SUPPORT_TARGET_LEDGER_H */
