#include "ilbc/interface/ilbc.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#define MUST(x) do {if(!(x)){fprintf(stderr,"BASELINE_FAIL line=%d %s\n",__LINE__,#x);return 1;}}while(0)
static void speech(int16_t *x,int n,int offset) {
  for(int i=0;i<n;i++){double t=(i+offset)/8000.0; x[i]=(int16_t)(9000*sin(6.283185307179586*173*t)+2200*sin(6.283185307179586*347*t));}
}
int main(void) {
  iLBC_encinst_t *e20=0,*e30=0; iLBC_decinst_t *a=0,*b=0,*cold=0;
  int16_t x[240], packet[25], y[240], z[240], type=0;
  MUST(!WebRtcIlbcfix_EncoderCreate(&e20)&&!WebRtcIlbcfix_EncoderCreate(&e30));
  MUST(!WebRtcIlbcfix_DecoderCreate(&a)&&!WebRtcIlbcfix_DecoderCreate(&b)&&!WebRtcIlbcfix_DecoderCreate(&cold));
  MUST(!WebRtcIlbcfix_EncoderInit(e20,20)&&!WebRtcIlbcfix_EncoderInit(e30,30));
  MUST(!WebRtcIlbcfix_DecoderInit(a,20)&&!WebRtcIlbcfix_DecoderInit(b,20));
  double energy=0;
  for(int f=0;f<8;f++) {
    speech(x,160,f*160); MUST(WebRtcIlbcfix_Encode(e20,x,160,packet)==38);
    MUST(WebRtcIlbcfix_Decode(a,packet,38,y,&type)==160&&type==1);
    MUST(WebRtcIlbcfix_Decode(b,packet,38,z,&type)==160&&!memcmp(y,z,320));
    for(int i=0;i<160;i++) energy+=(double)y[i]*y[i];
  }
  MUST(energy>10000); printf("ILBC_BASELINE mode=20 frames=8 samples=1280 deterministic=1 nonzero=1\n");
  speech(x,240,1280); MUST(WebRtcIlbcfix_Encode(e30,x,240,packet)==50);
  MUST(!WebRtcIlbcfix_DecoderInit(cold,30));
  MUST(WebRtcIlbcfix_Decode(a,packet,50,y,&type)==240);
  MUST(WebRtcIlbcfix_Decode(cold,packet,50,z,&type)==240);
  MUST(!memcmp(y,z,480)); printf("MODE_SWITCH_EXISTING cold_equal=1 samples=240\n");
  MUST(WebRtcIlbcfix_DecodePlc(a,y,1)==240);
  printf("ILBC_PLC_BASELINE lost_ms=30 samples=240\n");
  WebRtcIlbcfix_EncoderFree(e20);WebRtcIlbcfix_EncoderFree(e30);
  WebRtcIlbcfix_DecoderFree(a);WebRtcIlbcfix_DecoderFree(b);WebRtcIlbcfix_DecoderFree(cold);
  return 0;
}
