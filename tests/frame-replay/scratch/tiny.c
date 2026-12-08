#define LZ4F_STATIC_LINKING_ONLY
#include "lz4frame.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern unsigned long g_lz4f_scratch_promotions;
static size_t build(unsigned char*o,size_t cap,const unsigned char*s,size_t n,LZ4F_blockSizeID_t bs,int lk,int cs,int bc,int cc){
 LZ4F_preferences_t p;memset(&p,0,sizeof p);p.frameInfo.blockSizeID=bs;p.frameInfo.blockMode=lk;
 p.frameInfo.contentSize=cs?n:0;p.frameInfo.blockChecksumFlag=bc;p.frameInfo.contentChecksumFlag=cc;
 LZ4F_cctx*c;LZ4F_createCompressionContext(&c,LZ4F_VERSION);
 size_t h=LZ4F_compressBegin(c,o,cap,&p),u=LZ4F_compressUpdate(c,o+h,cap-h,s,n,NULL),
 e=LZ4F_compressEnd(c,o+h+u,cap-h-u,NULL);LZ4F_freeCompressionContext(c);return h+u+e;}
int main(int ac,char**av){
 size_t n=atoi(av[1]);int bs=atoi(av[2]),lk=atoi(av[3]),cs=atoi(av[4]),bc=atoi(av[5]),cc=atoi(av[6]);size_t cap=atoi(av[7]);
 unsigned char*s=malloc(n?n:1);for(size_t i=0;i<n;i++)s[i]=(unsigned char)(i*7+3);
 size_t fc=LZ4F_compressFrameBound(n,NULL)+64;unsigned char*f=malloc(fc);
 size_t fn=build(f,fc,s,n,bs?LZ4F_max4MB:LZ4F_max64KB,lk,cs,bc,cc);
 LZ4F_dctx*d;LZ4F_createDecompressionContext(&d,LZ4F_VERSION);
 unsigned char*dst=malloc(cap);size_t pos=0,hint=7,calls=0,out=0;
 while(pos<fn){size_t take=hint?hint:4;if(take>fn-pos)take=fn-pos;size_t used=0;
  for(;;){size_t sl=take-used,dl=cap;size_t r=LZ4F_decompress(d,dst,&dl,f+pos+used,&sl,NULL);
   used+=sl;out+=dl;calls++;if(LZ4F_isError(r)){printf("ERR %s\n",LZ4F_getErrorName(r));return 1;}
   hint=r;if(r==0)break;if(used==take&&dl<cap)break;if(calls>30){printf("RUNAWAY hint=%zu sl=%zu dl=%zu used=%zu take=%zu pos=%zu fn=%zu\n",hint,sl,dl,used,take,pos,fn);return 2;}}
  pos+=used;if(hint==0)break;}
 printf("ok n=%zu out=%zu calls=%zu promo=%lu\n",n,out,calls,g_lz4f_scratch_promotions);return 0;}
