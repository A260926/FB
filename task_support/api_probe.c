#include "twolame.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#define CHECK(c) do{if(!(c))return 1;}while(0)
int main(void){twolame_options*o=twolame_init();CHECK(o);CHECK(twolame_set_noise_shaping(o,.75)==0);CHECK(twolame_get_noise_shaping(o)==.75);CHECK(twolame_set_noise_shaping(o,1.0)<0);CHECK(twolame_get_noise_shaping(o)==.75);
 CHECK(twolame_set_num_channels(o,1)==0);CHECK(twolame_set_mode(o,TWOLAME_MONO)==0);CHECK(twolame_set_in_samplerate(o,44100)==0);CHECK(twolame_set_out_samplerate(o,44100)==0);CHECK(twolame_set_bitrate(o,64)==0);CHECK(twolame_init_params(o)==0);short pcm[1152];for(int i=0;i<1152;i++)pcm[i]=(short)(12000*sin(i*.1));unsigned char out[8192];int n=twolame_encode_buffer(o,pcm,pcm,1152,out,sizeof(out));CHECK(n>4);CHECK(out[0]==255&&(out[1]&0xe0)==0xe0);twolame_close(&o);puts("NOISE_API_PROBE encoded=1");return 0;}
