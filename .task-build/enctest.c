#include "tests/pc_cavlc.h"
#include <stdio.h>
static void dump(const char*name,const int*c,int nmax,int nc){
  PCBW w; pc_bw_init(&w); unsigned n=pc_cavlc(&w,c,nmax,nc);
  printf("%s n=%u nc=%d bits=%u: ",name,n,nc,w.n);
  for(unsigned i=0;i<w.n;i++) putchar((w.d[i/8]>>(7-i%8))&1?'1':'0');
  printf("\n"); pc_bw_free(&w);
}
int main(void){
  int b2[16]={2}; dump("bi2{2} nc1",b2,16,1);
  int b0[16]={4,-3}; dump("mb1bi0{4,-3} nc0",b0,16,0);
  int be[16]={0}; dump("empty nc2",be,16,2);
  int b5[16]={-1}; dump("bi5{-1} nc0",b5,16,0);
  int b8[16]={3}; dump("bi8{3} nc1",b8,16,1);
  return 0;
}
