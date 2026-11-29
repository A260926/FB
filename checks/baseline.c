#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "adpcm-lib.h"
#define CHECK(x) do {if(!(x)){fprintf(stderr,"baseline failure line %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(void){
 int16_t pcm[34],dec[66]; uint8_t out[128]; size_t bytes=0; uint64_t sse=0;
 for(int i=0;i<17;i++){pcm[2*i]=(i*1709)%20000-10000;pcm[2*i+1]=(i&1)?1200:-1200;}
 void *c=adpcm_create_context(2,8000,1,NOISE_SHAPING_DYNAMIC);CHECK(c);
 CHECK(adpcm_encode_block(c,out,&bytes,pcm,17)==1);CHECK(bytes==24);
 CHECK(adpcm_decode_block(dec,out,bytes,2)==17);CHECK(dec[0]==pcm[0]&&dec[1]==pcm[1]);
 for(int i=0;i<34;i++){int64_t d=(int64_t)pcm[i]-dec[i];sse+=(uint64_t)(d*d);}
 CHECK(sse>0&&sse<1000000000ULL);adpcm_free_context(c);
 uint8_t hand[8]={0,0,0,0,0x77,0xff,0,0};
 CHECK(adpcm_decode_block(dec,hand,8,1)==9);CHECK(dec[0]==0&&dec[1]==11&&dec[2]==41&&dec[3]==-22&&dec[4]==-158);
 printf("BASELINE_OK frames=17 channels=2 bytes=%zu sse=%llu independent_decode=11,41,-22,-158\n",bytes,(unsigned long long)sse);return 0;
}
