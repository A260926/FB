#include <lc3.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#define REQUIRE(x) do {if(!(x)){fprintf(stderr,"baseline failed line=%d\n",__LINE__);return 1;}}while(0)
int main(void) {
 const int rates[]={8000,16000,24000,32000,48000};
 int cases=0,frames=0,plc=0; double energy=0;
 for(int k=0;k<11;k++) {
  int dt=k<5?7500:10000,sr=rates[k%5],out=k==10?48000:sr;
  int ns=lc3_frame_samples(dt,out); REQUIRE(ns>0 && ns<=480);
  void *em[2],*dm[2]; lc3_encoder_t e[2];lc3_decoder_t d[2];
  for(int ch=0;ch<2;ch++) {
   em[ch]=calloc(1,lc3_encoder_size(dt,out));dm[ch]=calloc(1,lc3_decoder_size(dt,out)); REQUIRE(em[ch]&&dm[ch]);
   e[ch]=lc3_setup_encoder(dt,sr,out,em[ch]);d[ch]=lc3_setup_decoder(dt,sr,out,dm[ch]); REQUIRE(e[ch]&&d[ch]);
  }
  int16_t in[960],pcm[960];unsigned char packet[2][80];double local=0;
  for(int f=0;f<8;f++) {
   for(int i=0;i<ns;i++) {double t=(double)(f*ns+i)/out;in[2*i]=(int16_t)(7000*sin(6.283185307179586*317*t));in[2*i+1]=(int16_t)(-0.5*in[2*i]);pcm[2*i]=pcm[2*i+1]=0;}
   for(int ch=0;ch<2;ch++) {
    REQUIRE(lc3_encode(e[ch],LC3_PCM_FORMAT_S16,in+ch,2,80,packet[ch])==0);
    int lost=f==3&&ch==1;int ret=lc3_decode(d[ch],lost?NULL:packet[ch],lost?0:80,LC3_PCM_FORMAT_S16,pcm+ch,2);
    REQUIRE(ret==(lost?1:0));if(lost)plc++;
   }
   for(int i=0;i<2*ns;i++)local+=(double)pcm[i]*pcm[i];
   frames++;
  }
  REQUIRE(isfinite(local)&&local>1e6);energy+=local;cases++;
  printf("PAIR dt=%d sr=%d pcm=%d frames=8 energy=%.0f\n",dt,sr,out,local);
  for(int ch=0;ch<2;ch++){free(em[ch]);free(dm[ch]);}
 }
 REQUIRE(cases==11 && frames==88 && plc==11 && energy>1e8);
 printf("LC3_BASELINE pairs=%d frames=%d plc=%d energy=%.0f\n",cases,frames,plc,energy);return 0;
}
