/* verify promotion never fires on valid frames, and peak allocation stays bounded for small messages */
#define LZ4F_STATIC_LINKING_ONLY
#include "lz4frame.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern unsigned long g_lz4f_scratch_promotions;

static size_t g_live, g_peak;
static void* a_alloc(void* o, size_t s){(void)o;void*p=malloc(s+16);if(!p)return NULL;((size_t*)p)[0]=s;g_live+=s;if(g_live>g_peak)g_peak=g_live;return(char*)p+16;}
static void* a_calloc(void* o, size_t s){void*p=a_alloc(o,s);if(p)memset(p,0,s);return p;}
static void a_free(void* o, void* p){(void)o;if(!p)return;size_t*h=(size_t*)((char*)p-16);g_live-=h[0];free(h);}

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

static void dec(LZ4F_dctx*d,const unsigned char*f,size_t n,size_t outcap,size_t seg){
    unsigned char*dst=malloc(outcap);size_t pos=0,hint=7,calls=0;
    while(pos<n){size_t take=seg==(size_t)-1?(hint?hint:4):seg;if(take==0)take=n-pos;if(take>n-pos)take=n-pos;
        size_t used=0;for(;;){size_t sl=take-used,dl=outcap;
            size_t r=LZ4F_decompress(d,dst,&dl,f+pos+used,&sl,NULL);
            used+=sl;if(LZ4F_isError(r)){printf("UNEXPECTED ERR %s\n",LZ4F_getErrorName(r));exit(1);}
            hint=r;calls++;
            if(r==0)break;
            if(used==take&&dl<outcap)break;
            if(calls>5000000){fprintf(stderr,"RUNAWAY n=%zu cap=%zu seg=%zu pos=%zu hint=%zu sl=%zu dl=%zu used=%zu take=%zu\n",n,outcap,seg,pos,hint,sl,dl,used,take);exit(3);}}
        pos+=used;if(hint==0)break;}
    free(dst);
}

int main(void){
    /* incompressible content inside large-block frames, plus compressible, across frame variants */
    size_t sizes[]={1,1024,30000,70000};
    LZ4F_blockSizeID_t bsids[]={LZ4F_max64KB,LZ4F_max4MB};
    size_t bigcap=LZ4F_compressFrameBound(200000,NULL)+128;
    unsigned char*src=malloc(200000),*f=malloc(bigcap);
    unsigned x=99;
    for(size_t i=0;i<200000;i++){x=x*1103515245u+12345u;src[i]=(i<100000)?(unsigned char)(x>>16):(unsigned char)(x>>13);}
    LZ4F_CustomMem cm={a_alloc,a_calloc,a_free,NULL};
    unsigned long before=g_lz4f_scratch_promotions;
    long combos=0;
    for(size_t si=0;si<sizeof sizes/sizeof sizes[0];si++)
    for(size_t bi=0;bi<2;bi++)
    for(int linked=0;linked<2;linked++)
    for(int cs=0;cs<2;cs++)
    for(int bc=0;bc<2;bc++)
    for(int cc=0;cc<2;cc++){
        size_t n=build(f,bigcap,src,sizes[si],bsids[bi],linked,cs,bc,cc);
        LZ4F_dctx*d=LZ4F_createDecompressionContext_advanced(cm,LZ4F_VERSION);
        static const size_t caps[]={1024,65536};
        static const size_t segs[]={0,(size_t)-1};
        for(size_t k=0;k<2;k++) dec(d,f,n,caps[k],segs[k]);
        LZ4F_freeDecompressionContext(d);
        combos++;
        if((combos%16)==0) fprintf(stderr,"combo %ld\n",combos);
    }
    printf("ran %ld valid-frame combos\n", combos);
    printf("promotions on valid frames: %lu (expect 0)\n", g_lz4f_scratch_promotions-before);

    /* memory for the required case : 4 MiB block frame, 1 KiB content, full lifecycle peak */
    unsigned char msg[1024]; x=7; for(size_t i=0;i<1024;i++){x=x*1103515245u+12345u;msg[i]=(unsigned char)(x>>16);}
    LZ4F_preferences_t p;memset(&p,0,sizeof p);p.frameInfo.blockSizeID=LZ4F_max4MB;p.frameInfo.contentSize=1024;
    size_t cap=LZ4F_compressFrameBound(1024,&p)+64;unsigned char*fr=malloc(cap);
    size_t fn=build(fr,cap,msg,1024,LZ4F_max4MB,1,1,0,0);
    g_live=g_peak=0;
    LZ4F_dctx*d=LZ4F_createDecompressionContext_advanced(cm,LZ4F_VERSION);
    dec(d,fr,fn,65536,0);
    LZ4F_freeDecompressionContext(d);
    printf("1 KiB in 4 MiB-block frame peak = %zu bytes (limit 1048576), live after free=%zu\n", g_peak, g_live);
    return (g_lz4f_scratch_promotions!=before || g_peak>1048576 || g_live!=0);
}
