#include <stdio.h>
#include <stdint.h>
#include "config.h"
#include "funchook_internal.h"
int main(){
  funchook_t *f=funchook_create(); ip_displacement_t d; size_t n=0; insn_t out[TRAMPOLINE_SIZE];
  insn_t code[]={0xb1000400U,0x54000041U,0xd1000800U,0xd65f03c0U};
  int rv=funchook_make_trampoline(f,&d,code,out,&n);
  printf("rv=%d n=%zu\n",rv,n);
  for(size_t i=0;i<n;i++)printf(" %zu: %08x\n",i,out[i]);
  for(int i=0;i<3;i++){uintptr_t v;*(uintptr_t*)&v=*(uintptr_t*)(out+LITERAL_POOL_OFFSET+2*i);if(v)printf(" pool%d=func+%ld\n",i,(long)(v-(uintptr_t)code));}
  return 0;
}
