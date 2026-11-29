#include "hxcmod.h"
#include "task_support/fixture.h"
#include <stdio.h>
#include <stdlib.h>
#define N 40000
static msample a[N*2],b[N*2];
static unsigned char m1[TASK_MOD_BYTES],m2[TASK_MOD_BYTES];
static void need(int v){if(!v){fputs("baseline PCM/state mismatch\n",stderr);exit(1);}}
int main(void){
 modcontext c1,c2;task_fixture(m1,1);memcpy(m2,m1,sizeof m1);need(hxcmod_init(&c1));need(hxcmod_init(&c2));need(hxcmod_setcfg(&c1,44100,0,0));need(hxcmod_setcfg(&c2,44100,0,0));need(hxcmod_load(&c1,m1,sizeof m1));need(hxcmod_load(&c2,m2,sizeof m2));need(c1.number_of_channels==4);
 hxcmod_fillbuffer(&c1,a,N,NULL);unsigned pos=0;while(pos<N){unsigned n=pos%31+1;if(n>N-pos)n=N-pos;hxcmod_fillbuffer(&c2,b+2*pos,n,NULL);pos+=n;}
 need(!memcmp(a,b,sizeof a));need(!memcmp(m1,m2,sizeof m1));unsigned long long energy=0;for(int i=0;i<N*2;i++)energy+=a[i]<0?-(long long)a[i]:a[i];need(energy>1000000);need(energy==79263394ULL);unsigned char original[TASK_MOD_BYTES];task_fixture(original,1);int changed=memcmp(m1+2108,original+2108,64)!=0;need(changed);
 printf("BASELINE frames=40000 channels=2 chunk_equal=1 source_mutation_equal=1 funk_changed=1 abs_sum=%llu\n",energy);
 hxcmod_unload(&c1);hxcmod_unload(&c2);return 0;
}
