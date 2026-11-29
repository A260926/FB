#include <stdio.h>
#include <stdint.h>
#include <inttypes.h>
#include <string.h>
#include "typedef.h"
#include "input.h"
int main(void){
 bcg729EncoderChannelContextStruct*e=initBcg729EncoderChannel(0);
 bcg729DecoderChannelContextStruct*d=initBcg729DecoderChannel();if(!e||!d)return 2;
 uint64_t ph=1469598103934665603ULL,bh=ph,energy=0;unsigned nonzero=0;
 for(unsigned n=0;n<16;n++){
  int16_t in[80],out[80];uint8_t bs[10],len=0;task_input(n,in);
  bcg729Encoder(e,in,bs,&len);if(len!=10)return 3;
  bcg729Decoder(d,bs,len,0,0,0,out);
  if(memcmp(e->previousqLSF,d->previousLCodeWord,sizeof e->previousqLSF))return 4;
  if(memcmp(e->previousqLSPCoefficients,d->previousqLSP,sizeof d->previousqLSP))return 5;
  for(int j=0;j<10;j++)bh=(bh^bs[j])*1099511628211ULL;
  for(int j=0;j<80;j++){int32_t v=out[j];energy+=(uint64_t)(v*v);nonzero+=(v!=0);ph=(ph^(uint16_t)out[j])*1099511628211ULL;}
 }
 closeBcg729EncoderChannel(e);closeBcg729DecoderChannel(d);
 printf("G729_BASELINE frames=16 bytes=160 samples=1280 history_matches=16 nonzero=%u energy=%"PRIu64" bit_hash=%016"PRIx64" pcm_hash=%016"PRIx64"\n",nonzero,energy,bh,ph);
 return !(nonzero>100&&energy>100000);
}
