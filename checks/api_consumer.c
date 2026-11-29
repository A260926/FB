#include "aacdec.h"
#include <assert.h>
int main(void) {
 HAACDecoder d=AACInitDecoder(); AACFrameInfo f={0};
 short out[1024]; unsigned char raw[]={1,0x18,0x20,7}; unsigned char *p=raw; int n=4;
 assert(d); f.nChans=1; f.sampRateCore=22050; f.profile=AAC_PROFILE_LC;
 assert(AACSetRawBlockParamsEx(d,0,&f,960)==0);
 assert(AACDecode(d,&p,&n,out)==0); AACGetLastFrameInfo(d,&f);
 assert(f.outputSamps==960); for(int i=0;i<960;i++) assert(out[i]==0);
 AACFreeDecoder(d); return 0;
}
