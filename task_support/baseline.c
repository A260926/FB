#include <stddef.h>
#include "adpcm-lib.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
int main(void) {
    int16_t pcm[130], decoded[194];
    uint8_t encoded[256];
    uint64_t hash=UINT64_C(14695981039346656037), sse=0;
    for(int i=0;i<65;++i){pcm[2*i]=(i*997%20001)-10000;pcm[2*i+1]=(i*313%16001)-8000;}
    for(int mode=0;mode<3;++mode){
        int shaping=mode==0?NOISE_SHAPING_OFF:mode==1?NOISE_SHAPING_STATIC:NOISE_SHAPING_DYNAMIC;
        void *ctx=adpcm_create_context(2,48000,2,shaping);assert(ctx);
        for(int block=0;block<2;++block)for(int bps=2;bps<=5;++bps){
            memset(encoded,0,sizeof encoded);size_t size=0;
            assert(adpcm_encode_block_ex(ctx,encoded,&size,pcm,65,bps));
            assert(size==(size_t)adpcm_sample_count_to_block_size(65,2,bps));
            int n=adpcm_decode_block_ex(decoded,encoded,size,2,bps);assert(n==65);
            assert(decoded[0]==pcm[0] && decoded[1]==pcm[1]);
            uint64_t energy=0;
            for(int i=0;i<130;++i){int64_t e=(int64_t)decoded[i]-pcm[i];sse+=e*e;energy+=(int64_t)decoded[i]*decoded[i];}
            assert(energy>1000000 && energy<UINT64_C(130)*32768*32768);
            for(size_t i=0;i<size;++i){hash^=encoded[i];hash*=UINT64_C(1099511628211);}
        }
        adpcm_free_context(ctx);
    }
    assert(sse==UINT64_C(20656864938));
    assert(hash==UINT64_C(0xfc9648a572d5f12d));
    printf("ADPCM_BASELINE blocks=24 frames=65 hash=%016" PRIx64 " sse=%" PRIu64 "\n",hash,sse);
    return 0;
}
