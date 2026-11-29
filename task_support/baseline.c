#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ibxm-ac/ibxm.h"
#include "mod_fixture.h"
#define REQUIRE(x) do{if(!(x)){fprintf(stderr,"baseline failed line %d\n",__LINE__);exit(2);}}while(0)
int main(void){
 unsigned char bytes[2140];struct data d;char message[256]={0};struct module *m;struct replay *r;int *a,*b,n,i;long energy=0;
 make_mod(bytes);d.buffer=bytes;d.length=sizeof(bytes);m=module_load(&d,message);REQUIRE(m!=NULL);REQUIRE(m->num_channels==4);
 r=new_replay(m,32000,1);REQUIRE(r!=NULL);a=calloc(calculate_mix_buf_len(32000),sizeof(int));b=calloc(calculate_mix_buf_len(32000),sizeof(int));REQUIRE(a&&b);
 REQUIRE(replay_calculate_duration(r)==245760);n=replay_get_audio(r,a,0);REQUIRE(n==640);
 for(i=0;i<n*2;i++)energy+=labs(a[i]);REQUIRE(energy>100000);
 replay_set_sequence_pos(r,0);REQUIRE(replay_get_audio(r,b,0)==n);REQUIRE(memcmp(a,b,n*2*sizeof(int))==0);
 REQUIRE(replay_seek(r,1280)==1280);REQUIRE(replay_get_audio(r,b,0)==640);
 printf("BASELINE_PCM_OK channels=4 tick=640 duration=245760 energy=%ld reset_equal=1 seek=1280\n",energy);
 free(a);free(b);dispose_replay(r);dispose_module(m);return 0;
}
