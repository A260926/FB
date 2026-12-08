/* generate a corpus of valid, mutated and truncated frames for the ossfuzz standalone engine */
#define LZ4F_STATIC_LINKING_ONLY
#include "lz4frame.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned rng = 0x12345678u;
static unsigned rnd(void){ rng ^= rng<<13; rng ^= rng>>17; rng ^= rng<<5; return rng; }

static size_t build(unsigned char* out, size_t cap, const unsigned char* src, size_t n,
                    LZ4F_blockSizeID_t bsid, int linked, int cs, int bc, int cc, int level) {
    LZ4F_preferences_t p; memset(&p,0,sizeof p);
    p.frameInfo.blockSizeID=bsid; p.frameInfo.blockMode=linked?LZ4F_blockLinked:LZ4F_blockIndependent;
    p.frameInfo.contentSize=cs?n:0; p.frameInfo.blockChecksumFlag=bc;
    p.frameInfo.contentChecksumFlag=cc; p.compressionLevel=level;
    LZ4F_cctx* c; LZ4F_createCompressionContext(&c,LZ4F_VERSION);
    size_t h=LZ4F_compressBegin(c,out,cap,&p);
    size_t u=LZ4F_compressUpdate(c,out+h,cap-h,src,n,NULL);
    size_t e=LZ4F_compressEnd(c,out+h+u,cap-h-u,NULL);
    LZ4F_freeCompressionContext(c);
    return h+u+e;
}

static void dump(const char* dir, int id, const unsigned char* f, size_t n) {
    char path[256]; snprintf(path,sizeof path,"%s/corpus_%05d.lz4",dir,id);
    FILE* fh=fopen(path,"wb"); if(!fh){perror(path);exit(1);}
    fwrite(f,1,n,fh); fclose(fh);
}

int main(int argc, char** argv) {
    if (argc<2){fprintf(stderr,"need out dir\n");return 2;}
    const char* dir=argv[1];
    static unsigned char src[200000];
    for(size_t i=0;i<sizeof src;i++){
        unsigned x=(unsigned)i;
        src[i]=(unsigned)((i%97==0)?(x*13+1):(i>sizeof src/2?(x*7+3)&0xff:(x^x>>3)&0xff));
    }
    size_t cap=LZ4F_compressFrameBound(sizeof src,NULL)+128;
    unsigned char* f=malloc(cap);
    unsigned char* g=malloc(2*cap+64);
    int id=0;
    LZ4F_blockSizeID_t bsids[4]={LZ4F_max64KB,LZ4F_max256KB,LZ4F_max1MB,LZ4F_max4MB};
    for(int t=0;t<3000;t++){
        size_t n = 1 + (rnd()% sizeof src);
        int bsi=bsids[rnd()%4];
        size_t m=build(f,cap,src,n,bsi,rnd()&1,rnd()&1,rnd()&1,rnd()&1,(rnd()%12==0)?9:1);
        dump(dir,id++,f,m);
        int kind=rnd()%8;
        if(kind==0 && m>1){ /* truncate */
            size_t cut=1+rnd()%(m-1); dump(dir,id++,f,cut);
        } else if(kind==1){ /* byte flips */
            memcpy(g,f,m); size_t nfl=1+rnd()%5;
            for(size_t k=0;k<nfl;k++) g[rnd()%m]^=(unsigned char)(1u<<(rnd()%8));
            dump(dir,id++,g,m);
        } else if(kind==2 && m>4){ /* insert random */
            size_t at=rnd()%m, ins=1+rnd()%8;
            memcpy(g,f,at); for(size_t k=0;k<ins;k++)g[at+k]=(unsigned char)rnd();
            memcpy(g+at+ins,f+at,m-at); dump(dir,id++,g,m+ins);
        } else if(kind==3 && m>2){ /* delete */
            size_t at=rnd()%(m-1), dl=1+rnd()%4; if(dl>m-at)dl=m-at;
            memcpy(g,f,at); memcpy(g+at,f+at+dl,m-at-dl); dump(dir,id++,g,m-dl);
        } else if(kind==4){ /* random garbage, sometimes with frame magic */
            size_t L=rnd()%200; for(size_t k=0;k<L;k++)g[k]=(unsigned char)rnd();
            if(rnd()&1){ g[0]=0x04;g[1]=0x22;g[2]=0x4d;g[3]=0x18; }
            dump(dir,id++,g,L);
        } else if(kind==5){ /* two frames concatenated, second truncated */
            size_t m2=build(g,cap,src,1+rnd()%5000,bsids[0],1,1,1,1,1);
            memcpy(g+m2,f,m);
            if(rnd()&1) dump(dir,id++,g,m2+m);
            else dump(dir,id++,g,m2+(m2?rnd()%m2:0));
        } else if(kind==6){ /* skippable frame then frame */
            size_t sk=rnd()%40;
            g[0]=0x50;g[1]=0x2a;g[2]=0x4d;g[3]=0x18;
            g[4]=(unsigned char)sk;g[5]=g[6]=g[7]=0;
            for(size_t k=0;k<sk;k++)g[8+k]=(unsigned char)rnd();
            memcpy(g+8+sk,f,m);
            if(rnd()%3==0) dump(dir,id++,g,8+sk+(rnd()%m)); /* truncated */
            else dump(dir,id++,g,8+sk+m);
        } else { /* valid multi-block content to exercise linked/independent history */
            dump(dir,id++,f,m);
        }
    }
    printf("%d files\n",id);
    return 0;
}
