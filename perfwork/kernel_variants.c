/* More kernel variants for the dominant full-encode shapes. */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <arm_neon.h>

typedef unsigned char gf;
static gf gf_mul_table[256][256];
static gf gf_exp[510];
static int gf_log[256];
static gf nib_lo[256][16], nib_hi[256][16];
static gf modnn(int x){while(x>=255){x-=255;x=(x>>8)+(x&255);}return x;}
static void init_tables(void){
    const char*Pp="101110001";int i;gf mask=1;gf_exp[8]=0;
    for(i=0;i<8;i++,mask<<=1){gf_exp[i]=mask;gf_log[gf_exp[i]]=i;if(Pp[i]=='1')gf_exp[8]^=mask;}
    gf_log[gf_exp[8]]=8;mask=1<<7;
    for(i=9;i<255;i++){if(gf_exp[i-1]>=mask)gf_exp[i]=gf_exp[8]^((gf_exp[i-1]^mask)<<1);else gf_exp[i]=gf_exp[i-1]<<1;gf_log[gf_exp[i]]=i;}
    gf_log[0]=255;for(i=0;i<255;i++)gf_exp[i+255]=gf_exp[i];
    int a,b;for(a=0;a<256;a++)for(b=0;b<256;b++)gf_mul_table[a][b]=gf_exp[modnn(gf_log[a]+gf_log[b])];
    for(b=0;b<256;b++)gf_mul_table[0][b]=gf_mul_table[b][0]=0;
    for(a=0;a<256;a++)for(b=0;b<16;b++){nib_lo[a][b]=gf_mul_table[a][b];nib_hi[a][b]=gf_mul_table[a][b<<4];}
}
#define MUL(lo,hi,v,mask) veorq_u8(vqtbl1q_u8(lo,vandq_u8(v,mask)),vqtbl1q_u8(hi,vshrq_n_u8(v,4)))

/* V0: current per-block 64B tile */
static void v0(gf*dst,const gf**src,const gf*p,int k,size_t sz,const uint8x16_t mask){
    size_t off=0;
    for(;off+64<=sz;off+=64){
        uint8x16_t a0=vdupq_n_u8(0),a1=vdupq_n_u8(0),a2=vdupq_n_u8(0),a3=vdupq_n_u8(0);
        for(int j=0;j<k;j++){gf c=p[j];if(!c)continue;
            uint8x16_t lo=vld1q_u8(nib_lo[c]),hi=vld1q_u8(nib_hi[c]);const gf*s=src[j]+off;
            a0=veorq_u8(a0,MUL(lo,hi,vld1q_u8(s),mask));
            a1=veorq_u8(a1,MUL(lo,hi,vld1q_u8(s+16),mask));
            a2=veorq_u8(a2,MUL(lo,hi,vld1q_u8(s+32),mask));
            a3=veorq_u8(a3,MUL(lo,hi,vld1q_u8(s+48),mask));}
        vst1q_u8(dst+off,a0);vst1q_u8(dst+off+16,a1);vst1q_u8(dst+off+32,a2);vst1q_u8(dst+off+48,a3);}
    for(;off+16<=sz;off+=16){uint8x16_t acc=vdupq_n_u8(0);
        for(int j=0;j<k;j++){gf c=p[j];if(!c)continue;acc=veorq_u8(acc,MUL(vld1q_u8(nib_lo[c]),vld1q_u8(nib_hi[c]),vld1q_u8(src[j]+off),mask));}
        vst1q_u8(dst+off,acc);}
    if(off<sz){size_t tail=sz-off;memset(dst+off,0,tail);for(int j=0;j<k;j++){const gf*t=gf_mul_table[p[j]];for(size_t z=off;z<sz;z++)dst[z]^=t[src[j][z]];}}
}

/* V1: preload per-coefficient nibble vectors once, reuse across tiles */
static void v1(gf*dst,const gf**src,const gf*p,int k,size_t sz,const uint8x16_t mask){
    uint8x16_t *LOS=malloc(k*sizeof(uint8x16_t)),*HIS=malloc(k*sizeof(uint8x16_t));
    for(int j=0;j<k;j++){LOS[j]=vld1q_u8(nib_lo[p[j]]);HIS[j]=vld1q_u8(nib_hi[p[j]]);}
    size_t off=0;
    for(;off+64<=sz;off+=64){
        uint8x16_t a0=vdupq_n_u8(0),a1=vdupq_n_u8(0),a2=vdupq_n_u8(0),a3=vdupq_n_u8(0);
        for(int j=0;j<k;j++){if(!p[j])continue;const gf*s=src[j]+off;
            a0=veorq_u8(a0,MUL(LOS[j],HIS[j],vld1q_u8(s),mask));
            a1=veorq_u8(a1,MUL(LOS[j],HIS[j],vld1q_u8(s+16),mask));
            a2=veorq_u8(a2,MUL(LOS[j],HIS[j],vld1q_u8(s+32),mask));
            a3=veorq_u8(a3,MUL(LOS[j],HIS[j],vld1q_u8(s+48),mask));}
        vst1q_u8(dst+off,a0);vst1q_u8(dst+off+16,a1);vst1q_u8(dst+off+32,a2);vst1q_u8(dst+off+48,a3);}
    for(;off+16<=sz;off+=16){uint8x16_t acc=vdupq_n_u8(0);
        for(int j=0;j<k;j++){if(!p[j])continue;acc=veorq_u8(acc,MUL(LOS[j],HIS[j],vld1q_u8(src[j]+off),mask));}
        vst1q_u8(dst+off,acc);}
    free(LOS);free(HIS);
    if(off<sz){size_t tail=sz-off;memset(dst+off,0,tail);for(int j=0;j<k;j++){const gf*t=gf_mul_table[p[j]];for(size_t z=off;z<sz;z++)dst[z]^=t[src[j][z]];}}
}

/* V2: 4 output rows x 2 col-vectors GEMM tile */
static void v2(gf**outs,const gf**src,const gf*const*rows,int R,int k,size_t sz,const uint8x16_t mask){
    for(int r0=0;r0<R;r0+=4){
        int g=R-r0; if(g>4)g=4;
        size_t off=0;
        for(;off+32<=sz;off+=32){
            uint8x16_t a[4][2];
            for(int gx=0;gx<g;gx++){a[gx][0]=vdupq_n_u8(0);a[gx][1]=vdupq_n_u8(0);}
            for(int j=0;j<k;j++){
                const gf*s=src[j]+off;
                uint8x16_t w0=vld1q_u8(s),w1=vld1q_u8(s+16);
                for(int gx=0;gx<g;gx++){gf c=rows[r0+gx][j];if(!c)continue;
                    uint8x16_t lo=vld1q_u8(nib_lo[c]),hi=vld1q_u8(nib_hi[c]);
                    a[gx][0]=veorq_u8(a[gx][0],MUL(lo,hi,w0,mask));
                    a[gx][1]=veorq_u8(a[gx][1],MUL(lo,hi,w1,mask));}}
            for(int gx=0;gx<g;gx++){vst1q_u8(outs[r0+gx]+off,a[gx][0]);vst1q_u8(outs[r0+gx]+off+16,a[gx][1]);}}
        for(;off+16<=sz;off+=16){
            uint8x16_t acc[4];for(int gx=0;gx<g;gx++)acc[gx]=vdupq_n_u8(0);
            for(int j=0;j<k;j++){uint8x16_t w=vld1q_u8(src[j]+off);
                for(int gx=0;gx<g;gx++){gf c=rows[r0+gx][j];if(!c)continue;
                    acc[gx]=veorq_u8(acc[gx],MUL(vld1q_u8(nib_lo[c]),vld1q_u8(nib_hi[c]),w,mask));}}
            for(int gx=0;gx<g;gx++)vst1q_u8(outs[r0+gx]+off,acc[gx]);}
        if(off<sz){for(int gx=0;gx<g;gx++){gf*dst=outs[r0+gx];const gf*p=rows[r0+gx];size_t tail=sz-off;memset(dst+off,0,tail);
            for(int j=0;j<k;j++){const gf*t=gf_mul_table[p[j]];for(size_t z=off;z<sz;z++)dst[z]^=t[src[j][z]];}}}
    }
}

static double now_s(void){struct timespec ts;clock_gettime(CLOCK_UPTIME_RAW,&ts);return ts.tv_sec+ts.tv_nsec*1e-9;}

static void run_case(int k,int m,size_t sz,int reps){
    gf**src=calloc(k,sizeof(gf*));
    for(int j=0;j<k;j++){src[j]=malloc(sz);for(size_t z=0;z<sz;z++)src[j][z]=(gf)(z*13+j*7+1);}
    int R=m-k;
    gf**rows=calloc(R,sizeof(gf*));
    gf**o0=calloc(R,sizeof(gf*)),**o1=calloc(R,sizeof(gf*)),**o2=calloc(R,sizeof(gf*));
    srand(42);
    for(int r=0;r<R;r++){rows[r]=malloc(k);for(int j=0;j<k;j++)rows[r][j]=gf_mul_table[(r*31+5)&255][(j*17+9)&255];
        o0[r]=calloc(sz,1);o1[r]=calloc(sz,1);o2[r]=calloc(sz,1);}
    const uint8x16_t mask=vdupq_n_u8(0x0f);
    /* correctness vs v0 */
    for(int r=0;r<R;r++) v0(o0[r],(const gf**)src,rows[r],k,sz,mask);
    for(int r=0;r<R;r++){v1(o1[r],(const gf**)src,rows[r],k,sz,mask);if(memcmp(o0[r],o1[r],sz)){printf("V1 MISMATCH r=%d\n",r);return;}}
    v2(o2,(const gf**)src,(const gf*const*)rows,R,k,sz,mask);
    for(int r=0;r<R;r++) if(memcmp(o0[r],o2[r],sz)){printf("V2 MISMATCH r=%d\n",r);return;}
    double b0=1e9,b1=1e9,b2=1e9;
    for(int t=0;t<7;t++){
        double t0=now_s();for(int q=0;q<reps;q++)for(int r=0;r<R;r++)v0(o0[r],(const gf**)src,rows[r],k,sz,mask);double d=now_s()-t0;if(d<b0)b0=d;
        t0=now_s();for(int q=0;q<reps;q++)for(int r=0;r<R;r++)v1(o1[r],(const gf**)src,rows[r],k,sz,mask);d=now_s()-t0;if(d<b1)b1=d;
        t0=now_s();for(int q=0;q<reps;q++)v2(o2,(const gf**)src,(const gf*const*)rows,R,k,sz,mask);d=now_s()-t0;if(d<b2)b2=d;}
    double bytes=(double)reps*R*k*sz;
    printf("k=%3d m=%3d sz=%4zu  v0 %6.1f GB/s | v1(preload) %6.1f (%.2fx) | v2(gemm4) %6.1f (%.2fx)\n",
           k,m,sz,bytes/b0/1e9,bytes/b1/1e9,b0/b1,bytes/b2/1e9,b0/b2);
    for(int r=0;r<R;r++){free(rows[r]);free(o0[r]);free(o1[r]);free(o2[r]);}
    free(rows);free(o0);free(o1);free(o2);for(int j=0;j<k;j++)free(src[j]);free(src);
}

int main(void){init_tables();
    run_case(100,255,300,300);
    run_case(64,160,282,400);
    run_case(16,48,1500,1500);
    run_case(6,9,2667,3000);
    run_case(3,10,2000,3000);
    return 0;}
