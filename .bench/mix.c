/* A/B ratio across tape mixes. frac = fraction of bars in a trending regime. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include "ta_libc.h"

struct TA_OLD_AROON_Stream;
struct TA_OLD_AROONOSC_Stream;
extern TA_RetCode TA_OLD_AROON(int,int,const double[],const double[],int,int*,int*,double[],double[]);
extern TA_RetCode TA_OLD_AROONOSC(int,int,const double[],const double[],int,int*,int*,double[]);
extern TA_RetCode TA_OLD_AROON_Open(struct TA_OLD_AROON_Stream**,const double[],const double[],int,int,double*,double*);
extern TA_RetCode TA_OLD_AROON_Update(struct TA_OLD_AROON_Stream*,double,double,double*,double*);
extern TA_RetCode TA_OLD_AROON_Close(struct TA_OLD_AROON_Stream*);
extern TA_RetCode TA_OLD_AROONOSC_Open(struct TA_OLD_AROONOSC_Stream**,const double[],const double[],int,int,double*);
extern TA_RetCode TA_OLD_AROONOSC_Update(struct TA_OLD_AROONOSC_Stream*,double,double,double*);
extern TA_RetCode TA_OLD_AROONOSC_Close(struct TA_OLD_AROONOSC_Stream*);

static unsigned long long rs = 0xFEEDFACE12345678ULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double nrand(void){ double u=urand(), v=urand(); if(u<1e-300)u=1e-300; return sqrt(-2*log(u))*cos(6.283185307179586*v); }
static double now(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return ts.tv_sec + 1e-9*ts.tv_nsec; }

/* Regimes of `win` bars: one-sided up (price +drift every bar), one-sided
 * down, or sideways (price pinned). frac = share split evenly between the two
 * one-sided regimes; the rest is sideways. */
static void tape(double *h, double *l, int n, double tick, double vol, double frac, int win, double sidevol)
{
   double px = 700.0, c = px;
   int seg = -1, mode = 2;
   for(int i=0;i<n;i++){
      if( (i % win) == 0 ){
         seg++;
         double q = (seg % 100) / 100.0;
         if(q < frac/2.0) mode = 1;
         else if(q < frac) mode = 0;
         else mode = 2;
      }
      if(mode==1){ px += 0.004; if(px<100*tick) px=100*tick; c = round(px/tick)*tick; }
      else if(mode==0){ px -= 0.004; if(px<100*tick) px=100*tick; c = round(px/tick)*tick; }
      else { px += sidevol*nrand(); if(px<100*tick) px=100*tick; c = round(px/tick)*tick; }
      h[i] = c + round(fabs(vol*nrand())/tick)*tick;
      l[i] = c - round(fabs(vol*nrand())/tick)*tick;
   }
}

int main(void)
{
   enum { BARS = 100000, REPS = 5 };
   double *h = malloc(BARS*sizeof(double)), *l = malloc(BARS*sizeof(double));
   double *dn = malloc(BARS*sizeof(double)), *up = malloc(BARS*sizeof(double)), *osc = malloc(BARS*sizeof(double));
   double sink=0;
   double fracs[5] = { 0.0, 0.1, 0.33, 0.5, 0.8 };
   int periods[4] = { 300, 400, 500, 700 };

   TA_Initialize();
   printf("%-6s %-5s %-6s %8s %8s %7s | %8s %8s %7s\n", "period","frac","win","batchOld","batchNew","ratio","strOld","strNew","ratio");
   for(int pi=0;pi<4;pi++){
      int p = periods[pi];
      for(int fi=0;fi<5;fi++){
         int win = 2*p;
         double frac = fracs[fi];
         tape(h,l,BARS,0.01,0.015,frac,win,0.0015);
         double tb_old=0,tb_new=0,ts_old=0,ts_new=0;
         for(int round=0;round<2;round++){
            int beg,nb;
            double t0=now();
            for(int rep=0;rep<REPS;rep++){
               if(!round){ TA_OLD_AROON(0,BARS-1,h,l,p,&beg,&nb,dn,up); TA_OLD_AROONOSC(0,BARS-1,h,l,p,&beg,&nb,osc); }
               else { TA_AROON(0,BARS-1,h,l,p,&beg,&nb,dn,up); TA_AROONOSC(0,BARS-1,h,l,p,&beg,&nb,osc); }
               sink += up[nb-1]+dn[nb-1]+osc[nb-1];
            }
            if(!round) tb_old=now()-t0; else tb_new=now()-t0;
            t0=now();
            {
               struct TA_OLD_AROON_Stream *st; struct TA_OLD_AROONOSC_Stream *so;
               TA_AROON_Stream *st2; TA_AROONOSC_Stream *so2; double d,u,x;
               if(!round){
                  TA_OLD_AROON_Open(&st,h,l,p*2,p,&d,&u); TA_OLD_AROONOSC_Open(&so,h,l,p*2,p,&x);
                  for(int rep=0;rep<REPS;rep++) for(int i=p*2;i<BARS;i++){ TA_OLD_AROON_Update(st,h[i],l[i],&d,&u); TA_OLD_AROONOSC_Update(so,h[i],l[i],&x); }
                  TA_OLD_AROON_Close(st); TA_OLD_AROONOSC_Close(so);
               } else {
                  TA_AROON_Open(&st2,h,l,p*2,p,&d,&u); TA_AROONOSC_Open(&so2,h,l,p*2,p,&x);
                  for(int rep=0;rep<REPS;rep++) for(int i=p*2;i<BARS;i++){ TA_AROON_Update(st2,h[i],l[i],&d,&u); TA_AROONOSC_Update(so2,h[i],l[i],&x); }
                  TA_AROON_Close(st2); TA_AROONOSC_Close(so2);
               }
               sink += d+u+x;
            }
            if(!round) ts_old=now()-t0; else ts_new=now()-t0;
         }
         printf("%-6d %-5.2f %-6d %8.1f %8.1f %6.1f%% | %8.1f %8.1f %6.1f%%\n",
            p, frac, win, tb_old*1e3, tb_new*1e3, 100*tb_new/tb_old, ts_old*1e3, ts_new*1e3, 100*ts_new/ts_old);
      }
   }
   printf("sink %.3f\n", sink);
   return 0;
}
