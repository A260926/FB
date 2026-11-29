/* Deterministic ordinary PCM fixture, CC0-1.0; 8000 Hz, mono, 80/frame. */
#ifndef TASK_INPUT_H
#define TASK_INPUT_H
#include <stdint.h>
static void task_input(unsigned frame,int16_t x[80]) {
 for(unsigned i=0;i<80;i++) {
  unsigned n=frame*80+i;
  int a=(int)((n*137U)%18001U)-9000;
  int b=(int)((n*43U+frame*257U)%10007U)-5003;
  int c=((n/17U)&1U)?2000:-2000;
  x[i]=(int16_t)(a+b+c);
 }
}
#endif
