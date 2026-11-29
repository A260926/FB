#include "fixture.h"
#include <stdint.h>
int main(void){ASS_Library*l=ass_library_init();if(!l)return 2;ASS_Renderer*r=fixture_renderer(l);if(!r)return 3;ASS_Track*t=fixture_track(l);if(!t||t->n_events!=1)return 4;int change=0;ASS_Image*i=ass_render_frame(r,t,1000,&change);unsigned long long sum=0;unsigned images=0;for(;i;i=i->next){images++;for(int y=0;y<i->h;y++)for(int x=0;x<i->w;x++)sum+=i->bitmap[y*i->stride+x];}if(!images||!sum)return 5;printf("events=1 images=%u fill_coverage=%llu\n",images,sum);ass_free_track(t);ass_renderer_done(r);ass_library_done(l);return 0;}
