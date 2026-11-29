#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "yma_codec.h"
#define CHECK(x) do{if(!(x)){fprintf(stderr,"baseline failure line %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(void){
 uint8_t b[8]={0x77,0x7f,0xf0,0x80,0x12,0x34,0x56,0x78};
 int16_t d[16],pcm[16],round[16];uint8_t encoded[8];
 const int16_t expected[16]={480,1584,4224,-2032,-16848,-14528,-16640,-14720,-9472,-1520,8608,20448,-27584,5744,-13232,-16336};
 yma_decode(b,d,16);CHECK(!memcmp(d,expected,sizeof d));
 for(int i=0;i<16;i++)pcm[i]=(int16_t)((i*3701)%50000-25000);
 yma_encode(pcm,encoded,16,1);yma_decode(encoded,round,16);
 uint64_t sse=0;int nonzero=0;for(int i=0;i<16;i++){int64_t v=(int64_t)pcm[i]-round[i];sse+=(uint64_t)(v*v);nonzero|=round[i];}
 CHECK(nonzero);CHECK(sse>0&&sse<12000000000ULL);
 printf("BASELINE_OK samples=16 first=%d,%d,%d,%d last=%d roundtrip_sse=%llu\n",d[0],d[1],d[2],d[3],d[15],(unsigned long long)sse);
 return 0;
}
