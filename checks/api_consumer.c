#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "adpcm-lib.h"
int main(void){
 int16_t pcm[2]={0,11},d[9];uint8_t b[8];adpcm_bridge_result r;
 memset(b,0xcc,sizeof b);
 if(adpcm_encode_bridge(b,sizeof b,pcm,2,0,11,8,100,&r)!=ADPCM_BRIDGE_OK)return 1;
 if(r.bytes!=8||r.sse!=0||b[4]!=7||b[5]||b[6]||b[7])return 2;
 if(adpcm_decode_block(d,b,r.bytes,1)!=9||d[0]||d[1]!=11)return 3;
 puts("BRIDGE_CONSUMER_OK");return 0;
}
