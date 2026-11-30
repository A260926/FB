#include <stdio.h>
#include <stdint.h>
#include "config.h"
#include "funchook_internal.h"
int main(){
  funchook_t *f=funchook_create();
  insn_t code[4]={0x94000005U,0x91000529U,0xd65f03c0U,0xd65f03c0U};
  insn_t out[TRAMPOLINE_SIZE]; ip_displacement_t d; size_t n=0;
  int rv=funchook_make_trampoline(f,&d,code,out,&n);
  printf("legacy BL rv=%d n=%zu msg=%s\n",rv,n,rv?funchook_error_message(f):"");
  for(size_t i=0;i<n;i++)printf(" %zu: %08x\n",i,out[i]);
  n=0;
  rv=funchook_make_trampoline_checked(f,&d,code,sizeof code,0,out,&n);
  printf("checked BL rv=%d n=%zu msg=%s\n",rv,n,funchook_error_message(f));
  return 0;
}
