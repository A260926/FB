#define LZ4F_STATIC_LINKING_ONLY
#include "lz4frame.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern unsigned long g_lz4f_scratch_promotions;
static size_t build(unsigned char* out,size_t cap,const unsigned char*src,size_t n,
                    LZ4F_blockSizeID_t bs,int linked,int cs,int bc,int cc){
    LZ4F_preferences_t p;memset(&p,0,sizeof p);
    p.frameInfo.blockSizeID=bs;p.frameInfo.blockMode=linked?LZ4F_blockLinked:LZ4F_blockIndependent;
    p.frameInfo.contentSize=cs?n:0;p.frameInfo.blockChecksumFlag=bc;p.frameInfo.contentChecksumFlag=cc;
    LZ4F_cctx*c;LZ4F_createCompressionContext(&c,LZ4F_VERSION);
    size_t h=LZ4F_compressBegin(c,out,cap,&p);
    size_t u=LZ4F_compressUpdate(c,out+h,cap-h,src,n,NULL);
    size_t e=LZ4F_compressEnd(c,out+h+u,cap-h-u,NULL);
    LZ4F_freeCompressionContext(c);return h+u+e;
}
int main(void){
    size_t n=70000; unsigned char*src=malloc(n);
    unsigned x=99; for(size_t i=0;i<n;i++){x=x*1103515245u+12345u;src[i]=(unsigned char)(x>>13);}
    size_t cap=LZ4F_compressFrameBound(n,NULL)+64; unsigned char*f=malloc(cap);
    size_t fn=build(f,cap,src,n,LZ4F_max4MB,1,1,0,0);
    LZ4F_dctx*d;LZ4F_createDecompressionContext(&d,LZ4F_VERSION);
    unsigned char*dst=malloc(1024);
    size_t pos=0,hint=7,calls=0,out=0;
    while(pos<fn){
        size_t take=hint?hint:4; if(take>fn-pos)take=fn-pos;
        size_t used=0;
        for(;;){
            size_t sl=take-used,dl=1024;
            size_t r=LZ4F_decompress(d,dst,&dl,f+pos+used,&sl,NULL);
            used+=sl;out+=dl;calls++;
            if(LZ4F_isError(r)){printf("ERR %s\n",LZ4F_getErrorName(r));return 1;}
            hint=r;
            if(r==0)break;
            if(used==take&&dl<1024)break;
            if(calls>2000000){printf("RUNAWAY pos=%zu used=%zu take=%zu sl=%zu dl=%zu hint=%zu stage\n",pos,used,take,sl,dl,hint);return 2;}
        }
        pos+=used; if(hint==0)break;
    }
    printf("done out=%zu calls=%zu promotions=%lu\n",out,calls,g_lz4f_scratch_promotions);
    return 0;
}
