#include "aacdec.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
 HAACDecoder d=AACInitDecoder(); AACFrameInfo f={0}; short out[4098];
 unsigned char raw[]={0x01,0x18,0x20,0x07};
 assert(d); f.nChans=1; f.sampRateCore=22050; f.profile=AAC_PROFILE_LC;
 assert(AACSetRawBlockParams(d,0,&f)==0);
 for(int k=0;k<4;k++) {
  memset(out,0x55,sizeof(out)); unsigned char *p=raw; int left=sizeof(raw);
  int rc=AACDecode(d,&p,&left,out); assert(rc==0); assert(left==0);
  AACGetLastFrameInfo(d,&f); assert(f.nChans==1 && f.outputSamps==1024);
  for(int i=0;i<1024;i++) assert(out[i]==0);
  assert(out[1024]==0x5555);
 }
 AACFreeDecoder(d);
 puts("BASELINE_AAC_OK frames=4 samples_per_channel=1024 zero_pcm=4096 guard=preserved");
 return 0;
}
