#include "ltc.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    LTCEncoder *e=ltc_encoder_create(48000,25,LTC_TV_625_50,0);
    LTCDecoder *d=ltc_decoder_create(1920,32);
    SMPTETimecode t={0}; LTCFrameExt f; ltcsnd_sample_t pcm[4096];
    int count=0; ltc_off_t pos=((ltc_off_t)1<<33), last=-1;
    assert(e && d); t.hours=1; ltc_encoder_set_timecode(e,&t);
    for(int i=0;i<10;i++) {
        ltc_encoder_encode_frame(e);
        int n=ltc_encoder_copy_buffer(e,pcm); assert(n==1920);
        for(int p=0;p<n;) {
            int take=n-p<317?n-p:317;
            ltc_decoder_write(d,pcm+p,(size_t)take,pos+p); p+=take;
        }
        while(ltc_decoder_read(d,&f)==1) {
            SMPTETimecode got={0}; ltc_frame_to_time(&got,&f.ltc,0);
            assert(got.hours==1 && got.mins==0 && got.secs==0);
            assert(got.frame==count && !f.reverse);
            assert(f.off_start>((ltc_off_t)1<<32) && f.off_start>last);
            assert(llabs((f.off_end-f.off_start+1)-1920)<=2);
            if(last>=0) assert(llabs(f.off_start-last-1920)<=2);
            last=f.off_start; count++;
        }
        pos+=n; assert(ltc_encoder_inc_timecode(e)==0);
    }
    assert(count>=8);
    printf("CLOCK_BASELINE decoded=%d sample_step=1920 chunk=317 offset_gt_32bit=1\n",count);
    LTCFrame df; ltc_frame_reset(&df); df.dfbit=1;
    memset(&t,0,sizeof(t)); t.secs=59; t.frame=29;
    ltc_time_to_frame(&df,&t,LTC_TV_525_60,0);
    assert(ltc_frame_increment(&df,30,LTC_TV_525_60,0)==0);
    ltc_frame_to_time(&t,&df,0); assert(t.mins==1 && t.secs==0 && t.frame==2);
    assert(ltc_frame_decrement(&df,30,LTC_TV_525_60,0)==0);
    ltc_frame_to_time(&t,&df,0); assert(t.mins==0 && t.secs==59 && t.frame==29);
    printf("CLOCK_BASELINE df=00:00:59;29->00:01:00;02->00:00:59;29\n");
    ltc_decoder_free(d); ltc_encoder_free(e); return 0;
}
