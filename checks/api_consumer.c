#include "cmixer.h"
#include <assert.h>
typedef struct{int pos,reads,destroys;} State;
static void feed(cm_Event *e){State*s=e->udata;if(e->type==CM_EVENT_REWIND)s->pos=0;
 if(e->type==CM_EVENT_DESTROY)s->destroys++;
 if(e->type==CM_EVENT_SAMPLES){s->reads+=e->length/2;for(int i=0;i<e->length/2;i++){e->buffer[2*i]=e->buffer[2*i+1]=100;s->pos++;}}}
int main(void){cm_init(48000);State state={0};cm_SourceInfo i={feed,&state,48000,4};
 cm_RetimeKnot k[]={{0,0},{4,2}};cm_Source*s=cm_new_retimed_source(&i,k,2,2);assert(s && state.reads==4);
 cm_play(s);cm_Int16 out[4];cm_process(out,4);
 assert(out[0]==200 && out[1]==200 && out[2]==150 && out[3]==150);
 cm_destroy_source(s);assert(state.destroys==1);return 0;}
