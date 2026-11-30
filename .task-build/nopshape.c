#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "config.h"
#include "funchook_internal.h"
int main(void){
  insn_t code[2]={0xd503201fU,0xd503201fU}, out[TRAMPOLINE_SIZE]; size_t n=0; ip_displacement_t d;
  funchook_t *f=funchook_create();
  int rv=funchook_make_trampoline_checked(f,&d,code,8,0,out,&n);
  printf("rv=%d n=%zu w0=%08x w1=%08x w2=%08x w3=%08x pool=func+%ld\n",rv,n,out[0],out[1],out[2],out[3],
    (long)(*(uintptr_t*)(out+LITERAL_POOL_OFFSET)-(uintptr_t)code));
  n=0; rv=funchook_make_trampoline_checked(f,&d,code,8,0xfe00,out,&n);
  printf("alllive rv=%d n=%zu\n",rv,n);
  return 0;
}
