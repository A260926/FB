#include "fixture.h"
int main(void) {
    void (*setter)(ASS_Renderer*,int)=ass_set_karaoke_local;
    ASS_Library*l=ass_library_init();if(!l)return 1;
    ASS_Renderer*r=make_renderer(l);ASS_Track*t=make_track(l,"{\\pos(320,180)\\kf100}MMMM");
    if(!r||!t)return 2;setter(r,1);
    int change;uint64_t n=coverage(ass_render_frame(r,t,500,&change));
    if(n<100000)return 3;
    printf("KARAOKE_API_OK coverage=%llu\n",(unsigned long long)n);
    ass_free_track(t);ass_renderer_done(r);ass_library_done(l);return 0;
}
