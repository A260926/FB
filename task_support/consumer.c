#include "ltc.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    LTCClockConfig c; memset(&c,0,sizeof(c));
    c.fps=25; c.direction=1; c.min_samples_per_frame=1800;
    c.max_samples_per_frame=2000; c.capacity=16;
    ltc_frame_reset(&c.origin);
    LTCClock *clock=ltc_clock_create(&c); assert(clock);
    double lo=-1,hi=-1;
    assert(ltc_clock_bounds(clock,&c.origin,&lo,&hi)==LTC_CLOCK_UNLOCKED);
    assert(lo==-1 && hi==-1);
    for(int i=0;i<4;i++) {
        LTCFrameExt f; SMPTETimecode t={0}; memset(&f,0,sizeof(f));
        ltc_frame_reset(&f.ltc); t.frame=(unsigned char)i;
        ltc_time_to_frame(&f.ltc,&t,LTC_TV_625_50,0);
        f.off_start=10000+1920*i; f.off_end=f.off_start+1919;
        assert(ltc_clock_add(clock,&f)==LTC_CLOCK_OK);
    }
    LTCFrame target=c.origin; SMPTETimecode t={0}; t.frame=5;
    ltc_time_to_frame(&target,&t,LTC_TV_625_50,0);
    assert(ltc_clock_bounds(clock,&target,&lo,&hi)==LTC_CLOCK_OK);
    assert(fabs(lo-19600)<1e-6 && fabs(hi-19600)<1e-6);
    assert(ltc_clock_reset(clock,&c)==LTC_CLOCK_OK);
    assert(ltc_clock_bounds(clock,&target,&lo,&hi)==LTC_CLOCK_UNLOCKED);
    ltc_clock_free(clock);
    puts("CLOCK_CONSUMER sample=19600 reset=unlocked");
    return 0;
}
