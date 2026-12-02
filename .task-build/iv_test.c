#include "y262.h"
int main(void){
  int r = y262_timecode_is_valid(30, 0, 0, 10, 0, 0);
  fprintf(stderr,"RESULT=%d\n", r);
  return 0;
}
