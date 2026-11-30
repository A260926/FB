#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "config.h"
#include "funchook_internal.h"
int main(){
  funchook_t *f=funchook_create();
  insn_t code[64]; for(int i=0;i<64;i++)code[i]=0xd503201f;
  code[0]=0x10000040U;
  insn_t out[TRAMPOLINE_SIZE]; ip_displacement_t d; size_t n=0;
  int rv=funchook_make_trampoline_checked(f,&d,code,8,0,out,&n);
  printf("rv=%d n=%zu\n",rv,n);
  for(size_t i=0;i<n;i++)printf(" %zu: %08x rd=%u delta_bytes=%ld\n",i,out[i],out[i]&31,
   (long)(int64_t)((((int32_t)(out[i]<<8))>>11)&~(int32_t)3));
  for(int i=0;i<3;i++){uintptr_t v;memcpy(&v,out+LITERAL_POOL_OFFSET+2*i,sizeof v);if(v)printf(" pool%d=func+%ld\n",i,(long)(v-(uintptr_t)code));}
  return 0;
}
