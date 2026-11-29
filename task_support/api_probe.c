#include <stddef.h>
#include "adpcm-lib.h"
#include <assert.h>
#include <stdio.h>
int main(void){
    int16_t in[18]={0,0,100,200,300,-200,400,-400,500,-600,600,-800,700,-1000,800,-1200,900,-1400},out[18];
    unsigned char bits[64]={0};size_t bytes=0;
    void *p=adpcm_create_context(2,48000,0,NOISE_SHAPING_OFF);assert(p);
    assert(adpcm_set_stereo_beam(p,1,1,4)==1);
    assert(adpcm_encode_block(p,bits,&bytes,in,9)==1 && bytes==16);
    assert(adpcm_decode_block(out,bits,bytes,2)==9);
    long energy=0;for(int i=0;i<18;i++)energy+=(long)out[i]*out[i];assert(energy>0);
    adpcm_free_context(p);puts("API_PROBE_COMPLETE");return 0;
}
