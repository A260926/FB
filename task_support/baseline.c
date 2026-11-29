#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "twolame.h"
#define CHECK(c) do {if(!(c)){fprintf(stderr,"baseline fail: %s\n",#c);exit(1);}}while(0)
static int run(int chunks, unsigned char *out){
 twolame_options *o=twolame_init(); CHECK(o);
 CHECK(twolame_set_num_channels(o,2)==0);
 CHECK(twolame_set_in_samplerate(o,44100)==0); CHECK(twolame_set_out_samplerate(o,44100)==0);
 CHECK(twolame_set_bitrate(o,96)==0);CHECK(twolame_set_mode(o,TWOLAME_JOINT_STEREO)==0);
 CHECK(twolame_set_error_protection(o,1)==0);CHECK(twolame_set_verbosity(o,0)==0);
 CHECK(twolame_init_params(o)==0);
 short pcm[1152*6*2];
 for(int i=0;i<1152*6;i++){pcm[2*i]=(short)(15000*sin(i*.057));pcm[2*i+1]=(short)(11000*sin(i*.093));}
 int total=0,pos=0;
 while(pos<1152*6){int n=chunks?137:1152*6;if(n>1152*6-pos)n=1152*6-pos;
 int k=twolame_encode_buffer_interleaved(o,pcm+pos*2,n,out+total,32768-total);CHECK(k>=0);total+=k;pos+=n;}
 int k=twolame_encode_flush(o,out+total,32768-total);CHECK(k>=0);total+=k;twolame_close(&o);return total;
}
int main(void){unsigned char a[32768],b[32768];int na=run(0,a),nb=run(1,b);CHECK(na==nb&&na>0);CHECK(!memcmp(a,b,na));
 int pos=0,frames=0,joint=0;while(pos<na){CHECK(pos+4<=na);unsigned char *h=a+pos;CHECK(h[0]==255&&(h[1]&0xfe)==0xfc);CHECK(((h[1]>>1)&3)==2);
 const int rates[16]={0,32,48,56,64,80,96,112,128,160,192,224,256,320,384,0};int rate=rates[h[2]>>4];CHECK(rate==96);CHECK(((h[2]>>2)&3)==0);
 int bytes=144000*rate/44100+((h[2]>>1)&1);CHECK(pos+bytes<=na);joint+=((h[3]>>6)==1);pos+=bytes;frames++;}
 CHECK(pos==na&&frames==6&&joint>0);printf("TWOLAME_BASELINE frames=%d bytes=%d joint=%d chunks_equal=1 crc=1\n",frames,na,joint);return 0;}
