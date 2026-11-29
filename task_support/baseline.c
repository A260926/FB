#include "fixture.h"
int main(void) {
    ASS_Library*l=ass_library_init();if(!l)return 1;
    ASS_Renderer*r=make_renderer(l);ASS_Track*t=make_track(l,"{\\pos(320,180)\\frz90\\kf100}MMMM");
    if(!r||!t||t->n_events!=1)return 2;
    int change;uint64_t a=coverage(ass_render_frame(r,t,250,&change));
    uint64_t b=coverage(ass_render_frame(r,t,750,&change));
    if(a<100000||a!=b)return 3;
    printf("KARAOKE_BASELINE events=1 coverage=%llu constant_coverage=yes\n",(unsigned long long)a);
    ass_free_track(t);ass_renderer_done(r);ass_library_done(l);return 0;
}
