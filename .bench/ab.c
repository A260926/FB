/* A/B work ratio: original vs new, same tape, same periods, batch+stream. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include "ta_libc.h"

struct TA_OLD_AROON_Stream;
struct TA_OLD_AROONOSC_Stream;
extern int TA_OLD_AROON_Lookback(int);
extern TA_RetCode TA_OLD_AROON(int,int,const double[],const double[],int,int*,int*,double[],double[]);
extern TA_RetCode TA_OLD_AROONOSC(int,int,const double[],const double[],int,int*,int*,double[]);
extern TA_RetCode TA_OLD_AROON_Open(struct TA_OLD_AROON_Stream**,const double[],const double[],int,int,double*,double*);
extern TA_RetCode TA_OLD_AROON_Update(struct TA_OLD_AROON_Stream*,double,double,double*,double*);
extern TA_RetCode TA_OLD_AROON_Close(struct TA_OLD_AROON_Stream*);
extern TA_RetCode TA_OLD_AROONOSC_Open(struct TA_OLD_AROONOSC_Stream**,const double[],const double[],int,int,double*);
extern TA_RetCode TA_OLD_AROONOSC_Update(struct TA_OLD_AROONOSC_Stream*,double,double,double*);
extern TA_RetCode TA_OLD_AROONOSC_Close(struct TA_OLD_AROONOSC_Stream*);

static unsigned long long rs = 0xDEADBEEFCAFEF00DULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double nrand(void){ double u=urand(), v=urand(); if(u<1e-300)u=1e-300; return sqrt(-2*log(u))*cos(6.283185307179586*v); }
static double now(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return ts.tv_sec + 1e-9*ts.tv_nsec; }

static void tape(double *h, double *l, int n, double px, double tick, double vol, int regime)
{
   int mode = 0;
   for(int i=0;i<n;i++){
      if( i % regime == 0 ) mode = (int)(urand()*3.0);
      if(mode==0) px += vol*nrand();
      else if(mode==1) px += 0.02;
      else px -= 0.02;
      if(px < 100*tick) px = 100*tick;
      double c = round(px/tick)*tick;
      h[i] = c + round(fabs(vol*nrand())/tick)*tick;
      l[i] = c - round(fabs(vol*nrand())/tick)*tick;
   }
}

int main(void)
{
   enum { BARS = 120000, REPS = 4 };
   double *h = malloc(BARS*sizeof(double)), *l = malloc(BARS*sizeof(double));
   double *dn = malloc(BARS*sizeof(double)), *up = malloc(BARS*sizeof(double)), *osc = malloc(BARS*sizeof(double));
   int periods[4] = { 250, 400, 700, 950 };
   double t, tb_old, tb_new, ts_old, ts_new;
   int beg,nb,rep;
   double sink = 0;

   TA_Initialize();
   tape(h,l,BARS,700.0,0.01,0.015,3000);
   for(int pi=0;pi<4;pi++){
      int p = periods[pi];
      tape(h,l,BARS,700.0,0.01,0.015,2*p);
      tb_old=tb_new=ts_old=ts_new=0.0;
      for(int round=0;round<2;round++){
         t=now();
         for(rep=0;rep<REPS;rep++){
            if(!round){
               TA_OLD_AROON(0,BARS-1,h,l,p,&beg,&nb,dn,up);
               TA_OLD_AROONOSC(0,BARS-1,h,l,p,&beg,&nb,osc);
            } else {
               TA_AROON(0,BARS-1,h,l,p,&beg,&nb,dn,up);
               TA_AROONOSC(0,BARS-1,h,l,p,&beg,&nb,osc);
            }
            sink += up[nb-1]+dn[nb-1]+osc[nb-1];
         }
         if(!round) tb_old=(now()-t); else tb_new=(now()-t);
         t=now();
         {
            struct TA_OLD_AROON_Stream *st;
            struct TA_OLD_AROONOSC_Stream *so;
            TA_AROON_Stream *st2;
            TA_AROONOSC_Stream *so2;
            double d,u,x;
            if(!round){
               TA_OLD_AROON_Open(&st,h,l,p*2,p,&d,&u); TA_OLD_AROONOSC_Open(&so,h,l,p*2,p,&x);
               for(rep=0;rep<REPS;rep++) for(int i=p*2;i<BARS;i++){ TA_OLD_AROON_Update(st,h[i],l[i],&d,&u); TA_OLD_AROONOSC_Update(so,h[i],l[i],&x); }
               TA_OLD_AROON_Close(st); TA_OLD_AROONOSC_Close(so);
            } else {
               TA_AROON_Open(&st2,h,l,p*2,p,&d,&u); TA_AROONOSC_Open(&so2,h,l,p*2,p,&x);
               for(rep=0;rep<REPS;rep++) for(int i=p*2;i<BARS;i++){ TA_AROON_Update(st2,h[i],l[i],&d,&u); TA_AROONOSC_Update(so2,h[i],l[i],&x); }
               TA_AROON_Close(st2); TA_AROONOSC_Close(so2);
            }
            sink += d+u+x;
         }
         if(!round) ts_old=(now()-t); else ts_new=(now()-t);
      }
      printf("p=%3d  batch old %8.1f  new %7.1f ms (%.1f%%) | stream old %8.1f  new %7.1f ms (%.1f%%)\n",
         p, tb_old*1e3, tb_new*1e3, 100*tb_new/tb_old, ts_old*1e3, ts_new*1e3, 100*ts_new/ts_old);
   }
   printf("sink %.3f\n", sink);
   free(h); free(l); free(dn); free(up); free(osc);
   return 0;
}
