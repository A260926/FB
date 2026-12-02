#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "y262api.h"
enum{W=64,H=64};
static uint8_t *bs; static int len;
static void cb(void*u,int k,y262_result_t*r){
 (void)u;
 if(k==Y262_RESULT_BITSTREAM){ int n=r->bitstream_unit.i_unit_length; bs=realloc(bs,len+n); memcpy(bs+len,r->bitstream_unit.pui8_unit,n); len+=n; }
}
static void parse(void){
 int don=0; for(int k=0;k+8<=len;k++){ if(bs[k]==0&&bs[k+1]==0&&bs[k+2]==1){
   int code=bs[k+3];
   if(code==0xb8) printf("GOP\n");
   else if(code==0){int tr=((int)bs[k+4]<<2)|((bs[k+5]>>6)&3); int pt=(bs[k+5]>>3)&7; if(tr==0||pt==1) printf("PIC decode#%d tr=%d type=%d\n", don, tr, pt); don++;}
 }}
}
int main(void){
 void*e; y262_configuration_t c; int i,rc;
 e=y262_create(&c); c.i_coded_width=c.i_display_width=W;c.i_coded_height=c.i_display_height=H;
 c.i_lookahead_pictures=10;c.i_bframes=2;c.i_keyframe_ref_distance=4;c.i_rcmode=BITRATE_CONTROL_CQ;
 c.i_quantizer=8;c.b_variance_aq=0;c.i_frame_rate_code=1;c.i_pulldown_frame_rate_code=4;
 c.pf_result_callback=cb;
 rc=y262_initialize(e,&c); assert(rc==0);
 uint8_t y[W*H]={0};
 for(i=0;i<100;i++){ y262_input_picture_t p; memset(&p,0,sizeof p); p.pui8_luma=y;p.pui8_cb=y;p.pui8_cr=y;
   p.i_frame_structure=(i%4==0||i%4==2)?Y262_INPUT_PICTURE_FRAME_PROGRESSIVE_REPEAT:Y262_INPUT_PICTURE_FRAME_PROGRESSIVE;
   rc=y262_push_input_picture(e,&p,i); assert(rc==0);}
 for(i=0;i<512;i++){rc=y262_push_input_picture(e,NULL,100); if(rc==1)break;}
 y262_deinitialize(e); parse(); free(bs); return 0;
}
