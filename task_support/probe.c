#include "hxcmod.h"
#include "task_support/fixture.h"
#include <stdio.h>
#include <stdlib.h>
static void need(int v){if(!v){fputs("bandlimited production consumer mismatch\n",stderr);exit(1);}}
static void verify(const msample* pcm){need(pcm[0]>-32&&pcm[0]<32);for(int n=64;n<512;n++){need(pcm[2*n]>=2046&&pcm[2*n]<=2050);need(pcm[2*n+1]==0);}}
int main(int argc,char**argv){msample pcm[1024];
 if(argc==2){FILE*f=fopen(argv[1],"rb");need(f!=NULL);for(int i=0;i<1024;i++){int a=fgetc(f),b=fgetc(f);need(a>=0&&b>=0);pcm[i]=(short)(a|(b<<8));}need(fgetc(f)==EOF);need(!ferror(f));fclose(f);verify(pcm);puts("EXAMPLE_FRESH_PCM_OK");return 0;}
 unsigned char m[TASK_MOD_BYTES];task_fixture(m,0);modcontext c;need(hxcmod_init(&c));need(hxcmod_setcfg(&c,44100,0,0));need(hxcmod_load(&c,m,sizeof m));need(hxcmod_set_bandlimited(&c,1)==1);hxcmod_fillbuffer(&c,pcm,512,NULL);verify(pcm);need(hxcmod_set_bandlimited(&c,0)==0);hxcmod_unload(&c);puts("NEW_API_BANDLIMITED_DC_OK");return 0;}
