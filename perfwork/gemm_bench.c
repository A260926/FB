/* Full-encode kernel comparison at realistic (k,m,sz). */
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

static gf modnn(int x){ while(x>=255){x-=255;x=(x>>8)+(x&255);} return x; }
static void init_tables(void){
    const char*Pp="101110001"; int i; gf mask=1; gf_exp[8]=0;
    for(i=0;i<8;i++,mask<<=1){gf_exp[i]=mask;gf_log[gf_exp[i]]=i;if(Pp[i]=='1')gf_exp[8]^=mask;}
    gf_log[gf_exp[8]]=8; mask=1<<7;
    for(i=9;i<255;i++){ if(gf_exp[i-1]>=mask) gf_exp[i]=gf_exp[8]^((gf_exp[i-1]^mask)<<1); else gf_exp[i]=gf_exp[i-1]<<1; gf_log[gf_exp[i]]=i;}
    gf_log[0]=255; for(i=0;i<255;i++) gf_exp[i+255]=gf_exp[i];
    int a,b; for(a=0;a<256;a++)for(b=0;b<256;b++) gf_mul_table[a][b]=gf_exp[modnn(gf_log[a]+gf_log[b])];
    for(b=0;b<256;b++) gf_mul_table[0][b]=gf_mul_table[b][0]=0;
    for(a=0;a<256;a++)for(b=0;b<16;b++){nib_lo[a][b]=gf_mul_table[a][b];nib_hi[a][b]=gf_mul_table[a][b<<4];}
}

/* current approach: one output block, coeff-inner, 64B tiles */
static void enc_perblock(gf**outs, const gf**src, const gf*const*rows, int R, int k, size_t sz){
    const uint8x16_t mask16=vdupq_n_u8(0x0f);
    for(int r=0;r<R;r++){
        const gf*p=rows[r]; gf*dst=outs[r]; size_t off=0;
        for(;off+64<=sz;off+=64){
            uint8x16_t a0=vdupq_n_u8(0),a1=vdupq_n_u8(0),a2=vdupq_n_u8(0),a3=vdupq_n_u8(0);
            for(int j=0;j<k;j++){ gf c=p[j]; if(!c)continue;
                uint8x16_t lo=vld1q_u8(nib_lo[c]),hi=vld1q_u8(nib_hi[c]);
                const gf*s=src[j]+off;
                uint8x16_t v0=vld1q_u8(s),v1=vld1q_u8(s+16),v2=vld1q_u8(s+32),v3=vld1q_u8(s+48);
                a0=veorq_u8(a0,veorq_u8(vqtbl1q_u8(lo,vandq_u8(v0,mask16)),vqtbl1q_u8(hi,vshrq_n_u8(v0,4))));
                a1=veorq_u8(a1,veorq_u8(vqtbl1q_u8(lo,vandq_u8(v1,mask16)),vqtbl1q_u8(hi,vshrq_n_u8(v1,4))));
                a2=veorq_u8(a2,veorq_u8(vqtbl1q_u8(lo,vandq_u8(v2,mask16)),vqtbl1q_u8(hi,vshrq_n_u8(v2,4))));
                a3=veorq_u8(a3,veorq_u8(vqtbl1q_u8(lo,vandq_u8(v3,mask16)),vqtbl1q_u8(hi,vshrq_n_u8(v3,4))));
            }
            vst1q_u8(dst+off,a0);vst1q_u8(dst+off+16,a1);vst1q_u8(dst+off+32,a2);vst1q_u8(dst+off+48,a3);
        }
        for(;off+16<=sz;off+=16){ uint8x16_t acc=vdupq_n_u8(0);
            for(int j=0;j<k;j++){gf c=p[j];if(!c)continue;uint8x16_t v=vld1q_u8(src[j]+off);
                acc=veorq_u8(acc,veorq_u8(vqtbl1q_u8(vld1q_u8(nib_lo[c]),vandq_u8(v,mask16)),vqtbl1q_u8(vld1q_u8(nib_hi[c]),vshrq_n_u8(v,4))));}
            vst1q_u8(dst+off,acc);}
        if(off<sz){ size_t tail=sz-off; memset(dst+off,0,tail);
            for(int j=0;j<k;j++){const gf*t=gf_mul_table[p[j]];for(size_t z=off;z<sz;z++)dst[z]^=t[src[j][z]];}}
    }
}

/* source-outer, G=2 output blocks share each source load */
static void enc_gemm2(gf**outs,const gf**src,const gf*const*rows,int R,int k,size_t sz){
    const uint8x16_t mask16=vdupq_n_u8(0x0f);
    for(int r0=0;r0<R;r0+=2){
        int g = (r0+1<R)?2:1;
        gf*d0=outs[r0]; gf*d1=g==2?outs[r0+1]:NULL;
        const gf*p0=rows[r0]; const gf*p1=g==2?rows[r0+1]:NULL;
        size_t off=0;
        for(;off+64<=sz;off+=64){
            uint8x16_t a00=vdupq_n_u8(0),a01=vdupq_n_u8(0),a02=vdupq_n_u8(0),a03=vdupq_n_u8(0);
            uint8x16_t b00=vdupq_n_u8(0),b01=vdupq_n_u8(0),b02=vdupq_n_u8(0),b03=vdupq_n_u8(0);
            for(int j=0;j<k;j++){
                const gf*s=src[j]+off;
                uint8x16_t v0=vld1q_u8(s),v1=vld1q_u8(s+16),v2=vld1q_u8(s+32),v3=vld1q_u8(s+48);
                gf c=p0[j];
                if(c){ uint8x16_t lo=vld1q_u8(nib_lo[c]),hi=vld1q_u8(nib_hi[c]);
                    a00=veorq_u8(a00,veorq_u8(vqtbl1q_u8(lo,vandq_u8(v0,mask16)),vqtbl1q_u8(hi,vshrq_n_u8(v0,4))));
                    a01=veorq_u8(a01,veorq_u8(vqtbl1q_u8(lo,vandq_u8(v1,mask16)),vqtbl1q_u8(hi,vshrq_n_u8(v1,4))));
                    a02=veorq_u8(a02,veorq_u8(vqtbl1q_u8(lo,vandq_u8(v2,mask16)),vqtbl1q_u8(hi,vshrq_n_u8(v2,4))));
                    a03=veorq_u8(a03,veorq_u8(vqtbl1q_u8(lo,vandq_u8(v3,mask16)),vqtbl1q_u8(hi,vshrq_n_u8(v3,4))));}
                if(g==2){ gf e=p1[j];
                    if(e){ uint8x16_t lo=vld1q_u8(nib_lo[e]),hi=vld1q_u8(nib_hi[e]);
                        b00=veorq_u8(b00,veorq_u8(vqtbl1q_u8(lo,vandq_u8(v0,mask16)),vqtbl1q_u8(hi,vshrq_n_u8(v0,4))));
                        b01=veorq_u8(b01,veorq_u8(vqtbl1q_u8(lo,vandq_u8(v1,mask16)),vqtbl1q_u8(hi,vshrq_n_u8(v1,4))));
                        b02=veorq_u8(b02,veorq_u8(vqtbl1q_u8(lo,vandq_u8(v2,mask16)),vqtbl1q_u8(hi,vshrq_n_u8(v2,4))));
                        b03=veorq_u8(b03,veorq_u8(vqtbl1q_u8(lo,vandq_u8(v3,mask16)),vqtbl1q_u8(hi,vshrq_n_u8(v3,4))));}}
            }
            vst1q_u8(d0+off,a00);vst1q_u8(d0+off+16,a01);vst1q_u8(d0+off+32,a02);vst1q_u8(d0+off+48,a03);
            if(g==2){vst1q_u8(d1+off,b00);vst1q_u8(d1+off+16,b01);vst1q_u8(d1+off+32,b02);vst1q_u8(d1+off+48,b03);}
        }
        for(;off+16<=sz;off+=16){ uint8x16_t acc=vdupq_n_u8(0),acc2=vdupq_n_u8(0);
            for(int j=0;j<k;j++){uint8x16_t v=vld1q_u8(src[j]+off);
                gf c=p0[j]; if(c) acc=veorq_u8(acc,veorq_u8(vqtbl1q_u8(vld1q_u8(nib_lo[c]),vandq_u8(v,mask16)),vqtbl1q_u8(vld1q_u8(nib_hi[c]),vshrq_n_u8(v,4))));
                if(g==2){gf e=p1[j]; if(e) acc2=veorq_u8(acc2,veorq_u8(vqtbl1q_u8(vld1q_u8(nib_lo[e]),vandq_u8(v,mask16)),vqtbl1q_u8(vld1q_u8(nib_hi[e]),vshrq_n_u8(v,4))));}}
            vst1q_u8(d0+off,acc); if(g==2)vst1q_u8(d1+off,acc2);}
        if(off<sz){ for(int gg=0;gg<g;gg++){gf*dst=outs[r0+gg];const gf*p=rows[r0+gg];size_t tail=sz-off;memset(dst+off,0,tail);
            for(int j=0;j<k;j++){const gf*t=gf_mul_table[p[j]];for(size_t z=off;z<sz;z++)dst[z]^=t[src[j][z]];}}}
    }
}

static double now_s(void){struct timespec ts;clock_gettime(CLOCK_UPTIME_RAW,&ts);return ts.tv_sec+ts.tv_nsec*1e-9;}

static void run_case(int k,int m,size_t sz,int reps){
    gf**src=calloc(k,sizeof(gf*));
    for(int j=0;j<k;j++){src[j]=malloc(sz);for(size_t z=0;z<sz;z++)src[j][z]=(gf)(z*13+j*7+1);}
    int R=m-k;
    gf**rows=calloc(R,sizeof(gf*));
    gf**outA=calloc(R,sizeof(gf*)),**outB=calloc(R,sizeof(gf*));
    /* build random systematic-ish coefficient rows from the mul table */
    srand(42);
    for(int r=0;r<R;r++){rows[r]=malloc(k);for(int j=0;j<k;j++)rows[r][j]=gf_mul_table[(r*31+5)&255][(j*17+9)&255];
        outA[r]=calloc(sz,1);outB[r]=calloc(sz,1);}
    /* correctness */
    enc_perblock(outA,(const gf**)src,(const gf*const*)rows,R,k,sz);
    enc_gemm2(outB,(const gf**)src,(const gf*const*)rows,R,k,sz);
    for(int r=0;r<R;r++) if(memcmp(outA[r],outB[r],sz)){printf("MISMATCH k=%d m=%d r=%d\n",k,m,r);return;}
    double bestA=1e9,bestB=1e9;
    for(int t=0;t<7;t++){double t0=now_s();for(int q=0;q<reps;q++)enc_perblock(outA,(const gf**)src,(const gf*const*)rows,R,k,sz);double d=now_s()-t0;if(d<bestA)bestA=d;
        t0=now_s();for(int q=0;q<reps;q++)enc_gemm2(outB,(const gf**)src,(const gf*const*)rows,R,k,sz);d=now_s()-t0;if(d<bestB)bestB=d;}
    double bytes=(double)reps*R*k*sz;
    printf("k=%3d m=%3d sz=%4zu R=%3d  perblock %6.1f GB/s  gemm2 %6.1f GB/s  speedup %.2fx\n",
           k,m,sz,R,bytes/bestA/1e9,bytes/bestB/1e9,bestA/bestB);
    for(int r=0;r<R;r++){free(rows[r]);free(outA[r]);free(outB[r]);}
    free(rows);free(outA);free(outB);for(int j=0;j<k;j++)free(src[j]);free(src);
}

int main(void){
    init_tables();
    run_case(100,255,300,300);
    run_case(64,160,282,400);
    run_case(16,48,1500,1500);
    run_case(6,9,2667,3000);
    run_case(3,10,2000,3000);
    return 0;
}
