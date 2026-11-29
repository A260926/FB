#include <lc3.h>
#include <lc3_stereo.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#define C(x) do{if(!(x)){fprintf(stderr,"consumer:%d\n",__LINE__);return 2;}}while(0)
int main(void){
 lc3_stereo_t ctx=lc3_stereo_create(10000,16000,48000);C(ctx);
 void *em[2],*dm[2];lc3_encoder_t e[2];lc3_decoder_t d[2];
 for(int j=0;j<2;j++){em[j]=calloc(1,lc3_encoder_size(10000,48000));dm[j]=calloc(1,lc3_decoder_size(10000,48000));C(em[j]&&dm[j]);e[j]=lc3_setup_encoder(10000,16000,48000,em[j]);d[j]=lc3_setup_decoder(10000,16000,48000,dm[j]);C(e[j]&&d[j]);}
 unsigned char p[2][80];int16_t pcm[960],reference[960],out[960];unsigned mask=99;
 for(int f=0;f<4;f++){
  for(int i=0;i<480;i++){pcm[2*i]=(int16_t)(6000*sin((f*480+i)*0.041));pcm[2*i+1]=(int16_t)(-0.75*pcm[2*i]);out[2*i]=out[2*i+1]=123;}
  for(int j=0;j<2;j++){C(lc3_encode(e[j],LC3_PCM_FORMAT_S16,pcm+j,2,80,p[j])==0);C(lc3_decode(d[j],p[j],80,LC3_PCM_FORMAT_S16,reference+j,2)==0);}
  C(lc3_stereo_decode(ctx,p[0],80,p[1],-1,out,480,&mask)==-1);C(mask==99);for(int i=0;i<960;i++)C(out[i]==123);
  C(lc3_stereo_decode(ctx,p[0],80,f==3?NULL:p[1],f==3?0:80,out,480,&mask)==0);C(mask==(f==3?2u:0u));
  for(int i=0;i<480;i++){C(out[2*i]==reference[2*i]);if(f<3)C(out[2*i+1]==reference[2*i+1]);}mask=99;
 }
 lc3_stereo_destroy(ctx);lc3_stereo_destroy(NULL);for(int j=0;j<2;j++){free(em[j]);free(dm[j]);}
 puts("STEREO_CONSUMER good=3 loss=1 atomic=4");return 0;
}
