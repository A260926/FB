#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "config.h"
#include "funchook_internal.h"
static void one(const char *t, insn_t *code, size_t bytes, uint32_t live){
  funchook_t *f=funchook_create(); insn_t out[TRAMPOLINE_SIZE]; ip_displacement_t d; size_t n=0;
  int rv=funchook_make_trampoline_checked(f,&d,code,bytes,live,out,&n);
  printf("%s rv=%d n=%zu msg=%s\n",t,rv,n,rv?funchook_error_message(f):"");
  for(size_t i=0;i<n;i++)printf(" %zu: %08x rd=%u rn=%u\n",i,out[i],out[i]&31,(out[i]>>5)&31);
  for(int i=0;i<3;i++){uintptr_t v;memcpy(&v,out+LITERAL_POOL_OFFSET+2*i,sizeof v);if(v)printf(" pool%d=func+%ld\n",i,(long)(v-(uintptr_t)code));}
}
int main(){
  insn_t a[]={0x90000009U,0xd80000a0U,0xd503201fU,0xd503201fU,0xd503201fU,0xd503201fU};
  one("adrp+prfm",a,2*sizeof(insn_t),0);
  insn_t b[]={0x58000080U,0xf2800569U,0xd65f03c0U,0x11223344U};
  one("litdest_x0_used",b,3*sizeof(insn_t),0);
  return 0;
}
