#include <stddef.h>
#include "adpcm-lib.h"
#include <assert.h>
#include <stdio.h>
int main(int argc,char **argv){assert(argc==2);FILE *f=fopen(argv[1],"rb");assert(f);
    unsigned char data[73];size_t n=fread(data,1,sizeof data,f);assert(!ferror(f));fclose(f);assert(n==72);
    int16_t pcm[130];assert(adpcm_decode_block(pcm,data,n,2)==65);assert(pcm[0]==-10000 && pcm[1]==-8000);
    long long e=0,energy=0;for(int i=0;i<65;++i){int a=pcm[2*i]-((i*997%20001)-10000),b=pcm[2*i+1]-((i*313%16001)-8000);e+=(long long)a*a+(long long)b*b;energy+=(long long)pcm[2*i]*pcm[2*i]+(long long)pcm[2*i+1]*pcm[2*i+1];}
    assert(e<1000000000LL && energy>1000000);printf("EXAMPLE_COMPLETE frames=65 sse=%lld\n",e);return 0;}
