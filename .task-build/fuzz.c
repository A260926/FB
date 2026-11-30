#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include "config.h"
#include "funchook_internal.h"
#include <capstone/capstone.h>
static csh H;
static const uint32_t menu[]={
 0xd503201f,0x91000529,0x9100054a,0x9100056b,0x9100058c,0x910005ad,0x910005ce,0x910005ef,
 0x12000d29,0x12000d4a,0x12000d6b,0x12000d8c,0xd65f03c0,0xd65f0120,
 0xb9400d2b,0xa9402129,0xb900052a,0xaa0903ea,0x2a0903eb,0xf2800569,0xd280056a,0xd280056b,
 0xeb09027f,0xf9400529,0x58000049,0x5800008a,0x10000049,0x90000009,
 0x14000002,0x14000003,0x14000004,0x54000060,0x540000a0,0xb5000049,0xb500006a,0x36080049,0x3600006a,
 0x94000005,0xd63f0120,0xd61f0120
};
static uint32_t rnd(void){return (uint32_t)(rand()&0x7fffffff);}
int main(int argc,char**argv){
  long iters = argc>1?atol(argv[1]):2000; srand(12345);
  funchook_t *f=funchook_create(); cs_open(CS_ARCH_ARM64,CS_MODE_LITTLE_ENDIAN,&H); cs_option(H,CS_OPT_DETAIL,CS_OPT_ON);
  long ok=0,fail=0,bad=0,reject=0;
  for(long it=0;it<iters;it++){
    insn_t code[8]; size_t w = 2 + rnd()%6;
    for(size_t i=0;i<w;i++) code[i]=menu[rnd()%(sizeof menu/sizeof menu[0])];
    /* keep first two as instruction-ish majority; occasionally data */
    uint32_t live = (rnd()&1)?0:(rnd()&0xfe00);
    insn_t out[TRAMPOLINE_SIZE]; ip_displacement_t d; size_t n=0;
    int rv=funchook_make_trampoline_checked(f,&d,code,w*4,live,out,&n);
    if(rv==FUNCHOOK_ERROR_NO_AVAILABLE_REGISTERS){reject++;continue;}
    if(rv!=0){fail++; if(getenv("SHOWFAIL")) printf("FAIL rv=%d %s | w:",rv,funchook_error_message(f)); if(getenv("SHOWFAIL")){for(size_t q=0;q<w;q++)printf(" %08x",code[q]);printf("\n");} continue;}
    ok++;
    if(n==0||n>LITERAL_POOL_OFFSET){printf("BAD n=%zu it=%ld\n",n,it);bad++;continue;}
    cs_insn *ins; size_t cnt=cs_disasm(H,(uint8_t*)out,n*4,0x1000,0,&ins);
    if(cnt!=n){printf("BAD decode n=%zu cnt=%zu it=%ld w0=%08x w1=%08x\n",n,cnt,it,code[0],code[1]);bad++;}
    else cs_free(ins,cnt);
    int pool=0; for(int k=0;k<LITERAL_POOL_NUM;k++){uintptr_t v;memcpy(&v,out+LITERAL_POOL_OFFSET+2*k,sizeof v);if(v)pool++;}
    if(pool>LITERAL_POOL_NUM){printf("BAD pool\n");bad++;}
  }
  printf("fuzz iters=%ld ok=%ld fail=%ld reject=%ld bad=%ld\n",iters,ok,fail,reject,bad);
  return bad?1:0;
}
