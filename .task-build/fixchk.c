#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "config.h"
#include "funchook_internal.h"
/* funchook_fix_code isn't easily callable without an entry; instead check
 * the relative/absolute jump encodings the file still emits via the baseline
 * path already. Just ensure symbols exist. */
extern int funchook_make_trampoline(funchook_t*, ip_displacement_t*, const insn_t*, insn_t*, size_t*);
int main(){
  funchook_t *f=funchook_create(); insn_t code[64]; for(int i=0;i<64;i++)code[i]=0xd503201f; insn_t out[TRAMPOLINE_SIZE]; size_t n=0; ip_displacement_t d;
  int rv=funchook_make_trampoline(f,&d,code,out,&n);
  printf("rv=%d n=%zu ok=%d\n",rv,n,rv==0&&out[3]==0xd61f0120u);
  return 0;
}
