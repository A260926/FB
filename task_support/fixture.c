#include "fixture.h"
#include <stdlib.h>
#include <string.h>
static struct fixture *state(sox_effect_t *e){return *(struct fixture**)e->priv;}
static int source(sox_effect_t *e,sox_sample_t *out,size_t *n){
 struct fixture *s=state(e);size_t i,left=256-s->source_pos;if(*n>left)*n=left;*n-=*n%2;
 for(i=0;i<*n;i++)out[i]=(sox_sample_t)((s->source_pos+i+1)*12345)*(i%2?-1:1);
 s->source_pos+=*n;return *n?SOX_SUCCESS:SOX_EOF;
}
static int sink(sox_effect_t *e,const sox_sample_t *in,sox_sample_t *out,size_t *n,size_t *m){
 struct fixture*s=state(e);(void)out;*m=0;if(s->received+*n>512)return SOX_EOF;
 memcpy(s->pcm+s->received,in,*n*sizeof(*in));s->received+=*n;return SOX_SUCCESS;
}
static int add(sox_effects_chain_t*c,sox_effect_handler_t const*h,struct fixture*s,sox_signalinfo_t*sig){
 sox_effect_t*e=sox_create_effect(h);int rc;*(struct fixture**)e->priv=s;rc=sox_add_effect(c,e,sig,sig);free(e);return rc;
}
sox_effects_chain_t *fixture_chain(struct fixture*s,int trim){
 static const sox_effect_handler_t in={"fixture_in",0,SOX_EFF_MCHAN,0,0,0,source,0,0,sizeof(void*)};
 static const sox_effect_handler_t out={"fixture_out",0,SOX_EFF_MCHAN,0,0,sink,0,0,0,sizeof(void*)};
 sox_signalinfo_t sig={8000,2,32,256,0};sox_effects_chain_t*c=sox_create_effects_chain(0,0);memset(s,0,sizeof(*s));
 if(add(c,&in,s,&sig))abort();
 if(trim){char*args[]={"5s","40s"};sox_effect_t*e=sox_create_effect(sox_find_effect("trim"));
 if(sox_effect_options(e,2,args)||sox_add_effect(c,e,&sig,&sig))abort();free(e);}
 if(add(c,&out,s,&sig))abort();return c;
}
