/* Fixed consumer: checks the new public API, supplies no implementation. */
#include "fixture.h"
#include <stdio.h>
int main(void){struct fixture f;sox_effects_chain_t*c=fixture_chain(&f,0);
 sox_render_session_t*s=sox_render_session_create(c);size_t n=99,total=0;sox_bool done=sox_false;int rc;
 if(!s||f.received)return 2;
 rc=sox_render_session_step(s,0,&n,&done);if(rc!=SOX_SUCCESS||n||done||f.received)return 3;
 while(!done){size_t before=f.received;rc=sox_render_session_step(s,7,&n,&done);
 if(rc!=SOX_SUCCESS||n>7||f.received-before!=2*n||total+n>128)return 4;total+=n;}
 if(total!=128||f.received!=256)return 5;
 for(n=0;n<256;n++)if(f.pcm[n]!=(sox_sample_t)((n+1)*12345)*(n%2?-1:1))return 6;
 n=99;if(sox_render_session_step(s,7,&n,&done)!=SOX_SUCCESS||n||!done)return 7;
 sox_render_session_delete(s);sox_delete_effects_chain(c);puts("API_CONSUMER frames=128 exact");return 0;}
