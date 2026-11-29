/* CC0-1.0. input.h frame 0, fresh encoder, VAD disabled.
 * Expected minimum: lexicographic enumeration of all 262144 tuples using the
 * specified integer reconstruction and the initial four MA rows.
 * This finite observation supplies no production search or pruning algorithm. */
#ifndef TASK_FIRST_FRAME_H
#define TASK_FIRST_FRAME_H
#include <stdint.h>
static const uint16_t task_first_best[4]={1,17,16,10};
static const uint16_t task_first_old[4]={1,121,9,8};
static const int16_t task_first_lsf[10]={1283,2708,5368,7846,10418,12988,15565,18131,20709,23277};
static const uint16_t task_first_weights[10]={14993,7196,4893,5061,5863,5851,4883,4883,4878,10376};
#define TASK_FIRST_COST UINT64_C(2239886612)
#define TASK_FIRST_OLD_COST UINT64_C(3634982122)
#endif
