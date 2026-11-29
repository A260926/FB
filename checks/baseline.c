#include "cmixer.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {int pos,reads,destroys;} State;
static int l(int n){return ((n%17)-8)*100;}
static int r(int n){return -(n%13)*80;}
static void source(cm_Event *e){State *s=e->udata;if(e->type==CM_EVENT_REWIND)s->pos=0;
 if(e->type==CM_EVENT_DESTROY)s->destroys++;
 if(e->type==CM_EVENT_SAMPLES){s->reads++;for(int i=0;i<e->length/2;i++){e->buffer[2*i]=l(s->pos);e->buffer[2*i+1]=r(s->pos);s->pos++;}}}
int main(void){cm_init(48000);State state={0};cm_SourceInfo info={source,&state,48000,400};
 cm_Source *s=cm_new_source(&info);assert(s);cm_Int16 out[514];memset(out,0x55,sizeof out);cm_play(s);cm_process(out,512);
 for(int i=0;i<256;i++){assert(out[2*i]==l(i));assert(out[2*i+1]==r(i));}assert(out[512]==0x5555);
 cm_pause(s);cm_process(out,8);for(int i=0;i<8;i++)assert(out[i]==0);
 cm_stop(s);cm_set_pitch(s,0.5);cm_play(s);cm_process(out,512);
 for(int i=0;i<256;i++){int n=i/2;int lv=l(n),rv=r(n);if(i&1){lv+=(l(n+1)-lv)>>1;rv+=(r(n+1)-rv)>>1;}assert(out[2*i]==lv);assert(out[2*i+1]==rv);}
 cm_destroy_source(s);assert(state.destroys==1);assert(state.reads>0);
 printf("BASELINE_CMIXER_OK direct_frames=256 half_speed_frames=256 paused_zero=8 destroyed=%d reads=%d\n",state.destroys,state.reads);return 0;}
