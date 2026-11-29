/* Public interface to add as include/mpeg2ivtc.h. No implementation supplied.
 * Domain/cost/tie/error/ownership contracts are specified in prompt.md.
 * task_support/witnesses.md gives finite independent content witnesses;
 * their expected segments are consequences of the same general contract.
 * The demo uses {bob_cost=16384, repeat_weight=4, cadence_cost=4096}.
 */
#ifndef MPEG2_IVTC_H
#define MPEG2_IVTC_H
#include <stddef.h>
#include <stdint.h>
typedef struct { uint32_t bob_cost, repeat_weight, cadence_cost; } mpeg2_ivtc_options_t;
typedef struct {
 const uint8_t *planes[3]; /* tight Y,Cb,Cr; valid only within callback */
 unsigned width,height;
 uint64_t first_field; unsigned field_count;
 uint64_t start27,end27;
} mpeg2_ivtc_frame_t;
typedef int (*mpeg2_ivtc_emit_fn)(void*,const mpeg2_ivtc_frame_t*); /* 0 accepts */
int mpeg2_ivtc(const uint8_t*,size_t,const mpeg2_ivtc_options_t*,mpeg2_ivtc_emit_fn,void*);
#endif
