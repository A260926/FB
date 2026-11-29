#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "defines.h"
#include "codec2.h"
#include "codec2_internal.h"
#include "quantise.h"
#define CHECK(x) do {if(!(x)){fprintf(stderr,"BASELINE_FAIL line=%d %s\n",__LINE__,#x);return 1;}}while(0)
int main(void){
 struct CODEC2 *enc=codec2_create(CODEC2_MODE_700C), *dec=codec2_create(CODEC2_MODE_700C);
 CHECK(enc && dec);CHECK(codec2_samples_per_frame(enc)==320);CHECK(codec2_bits_per_frame(enc)==28);CHECK(codec2_bytes_per_frame(enc)==4);
 short input[320],out[322];unsigned char packet[4];double power=0;unsigned nonzero=0;float last[20]={0};
 for(int f=0;f<12;f++){
  for(int i=0;i<320;i++){int t=f*320+i;double hz=120.0+f*7;input[i]=(short)(3500*sin(2*3.141592653589793*hz*t/8000)+800*cos(2*3.141592653589793*2*hz*t/8000));}
  codec2_encode(enc,packet,input);CHECK((packet[3]&15)==0);
  unsigned b=0;int idx[4];idx[0]=unpack_natural_or_gray(packet,&b,9,0);idx[1]=unpack_natural_or_gray(packet,&b,9,0);idx[2]=unpack_natural_or_gray(packet,&b,4,0);idx[3]=unpack_natural_or_gray(packet,&b,6,0);CHECK(b==28);
  float right[20],nom[20],mean;
  newamp1_indexes_to_rate_K_vec(right,nom,dec->rate_K_sample_freqs_kHz,20,&mean,idx,NULL,dec->post_filter_en);
  float surface[80];newamp1_interpolate(surface,last,right,20);
  for(int i=0;i<4;i++)for(int k=0;k<20;k++){float want=last[k]*(1-i/4.0f)+right[k]*(i/4.0f);CHECK(fabsf(surface[i*20+k]-want)<1e-5f);}
  out[0]=12345;out[321]=-12345;codec2_decode(dec,out+1,packet);CHECK(out[0]==12345 && out[321]==-12345);
  for(int i=1;i<=320;i++){power+=(double)out[i]*out[i];nonzero+=out[i]!=0;}
  for(int k=0;k<20;k++){CHECK(isfinite(dec->prev_rate_K_vec_[k]));CHECK(fabsf(dec->prev_rate_K_vec_[k]-right[k])<1e-5f);last[k]=right[k];}
  CHECK(isfinite(dec->ex_phase));CHECK(fabsf(dec->ex_phase)<3.142f);
 }
 CHECK(nonzero>3000);CHECK(power>1000000);printf("BASELINE_700C frames=12 bits=28 samples=3840\n");printf("BASELINE_ENDPOINT intervals=12 fixed_subframes=4 interpolation_checks=960\n");printf("BASELINE_PCM nonzero=%u power=%.0f phase_finite=1\n",nonzero,power);
 codec2_destroy(enc);codec2_destroy(dec);puts("BASELINE_COMPLETE");return 0;
}
