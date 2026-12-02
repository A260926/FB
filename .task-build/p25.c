#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "y262api.h"
enum{W=64,H=64};
static int pics;
static void cb(void*u,int k,y262_result_t*r){(void)u;if(k==Y262_RESULT_RECON){pics++;}}
int main(int argc,char**argv){
 int en_tc=argc>1; void*e; y262_configuration_t c; int i,rc,rc2;
 e=y262_create(&c); c.i_coded_width=c.i_display_width=W; c.i_coded_height=c.i_display_height=H;
 c.i_lookahead_pictures=10;c.i_bframes=2;c.i_keyframe_ref_distance=4;c.i_rcmode=BITRATE_CONTROL_CQ;
 c.i_quantizer=8;c.b_variance_aq=0;c.i_frame_rate_code=3;c.i_pulldown_frame_rate_code=3;
 c.b_timecode_enabled=en_tc; c.pf_result_callback=cb;
 rc=y262_initialize(e,&c); printf("init=%d\n",rc); assert(rc==0);
 uint8_t y[W*H]={0};
 for(i=0;i<60;i++){ y262_input_picture_t p; memset(&p,0,sizeof p); p.pui8_luma=y;p.pui8_cb=y;p.pui8_cr=y;p.i_frame_structure=0;
   rc=y262_push_input_picture(e,&p,i); assert(rc==Y262_PUSH_INPUT_CONTINUE);}
 for(i=0;i<512;i++){ rc2=y262_push_input_picture(e,NULL,60); if(rc2==Y262_PUSH_INPUT_FLUSHED){printf("flushed pics=%d\n",pics);break;} }
 y262_deinitialize(e); return 0;
}
