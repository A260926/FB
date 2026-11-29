#include "pt-stream.h"
#include <assert.h>
int main(void){uint8_t b[]={2,130,2,130,2,130,2,130,2,130,2,130,2,130,2,130,2,35};struct pt_config c;pt_config_init(&c);struct pt_stream_decoder*d=pt_stream_alloc(&c);assert(d);
 struct pt_event ev[4];size_t u=99,n=99;assert(pt_stream_step(d,b,sizeof b,1,&u,ev,4,&n)==pt_stream_done);assert(u==18 && n==1 && ev[0].type==ptev_disabled && ev[0].status_update && ev[0].ip_suppressed);
 struct pt_stream_stats s;assert(pt_stream_get_stats(d,&s)==0 && s.accepted_bytes==18 && s.committed_packets==2 && s.emitted_events==1 && s.peak_retained_raw<=32);
 assert(pt_stream_reset(d)==0);assert(pt_stream_get_stats(d,&s)==0 && s.accepted_bytes==0);pt_stream_free(d);return 0;}
