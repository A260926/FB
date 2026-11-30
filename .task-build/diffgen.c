#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include "config.h"
#include "funchook_internal.h"
/* menu with relocation-relevant instructions; print every byte generated */
static uint32_t rnd(void){return (uint32_t)(rand()&0x7fffffff);}
static const uint32_t menu[]={
 0xd503201f,0x91000529,0x9100054a,0x9100056b,0x9100058c,0x910005ad,0x910005ce,0x910005ef,
 0xd65f03c0,0xd65f0120,0xb9400d2b,0xb900052a,0xaa0903ea,0x2a0903eb,0xf2800569,0xd280056a,
 0xeb09027f,0xf9400529,0x58000049,0x5800008a,0x580000cb,0x10000049,0x1000006a,0x90000009,
 0x14000002,0x14000003,0x14000004,0x94000005,0x94000006,0x54000060,0x540000a0,0xb5000049,0xb500006a,
 0x36080049,0x3600006a,0xd80000a0,0xf9800129,0xb9800129,0x3dc00129,0xbd400129,0xfd400129
};
int main(int argc,char**argv){
  long iters = argc>1?atol(argv[1]):2000; unsigned seed = argc>2?(unsigned)atol(argv[2]):1; srand(seed);
  funchook_t *f=funchook_create();
  for(long it=0;it<iters;it++){
    insn_t code[64]; size_t w=2+rnd()%10; /* first two always valid instructions mostly */
    for(size_t i=0;i<w;i++){
      size_t k=rnd()%(sizeof menu/sizeof menu[0]);
      code[i]=menu[k];
      /* occasionally plant data words */
      if(rnd()%9==0) code[i]=0xdeadbeefu;
    }
    if((code[0]&0xFFFF0000u)==0) code[0]=0xd503201f; /* avoid UDF-as-first from random data */
    insn_t out[TRAMPOLINE_SIZE]; ip_displacement_t d; size_t n=0;
    int rv=funchook_make_trampoline(f,&d,code,out,&n);
    printf("it=%ld rv=%d n=%zu\n",it,rv,n);
    for(size_t i=0;i<n;i++)printf("%08x ",out[i]);printf("\n");
    for(int i=0;i<LITERAL_POOL_NUM;i++){uintptr_t v;memcpy(&v,out+LITERAL_POOL_OFFSET+2*i,sizeof v);printf("p%ld=%lx ",(long)i,v? (unsigned long)(v-(uintptr_t)code)+(unsigned long)0x1000:0UL);} printf("\n");
  }
  return 0;
}
