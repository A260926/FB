/* Work-bench: period in the hundreds-to-near-1000 range, a long tape mixing
 * up/down/sideways regimes, same AROON/AROONOSC batch and stream work. Times
 * batch and stream separately so the ratio to the original build is readable.
 */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include "ta_libc.h"

static unsigned long long rs = 0xDEADBEEFCAFEF00DULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double nrand(void){ double u=urand(), v=urand(); if(u<1e-300)u=1e-300; return sqrt(-2*log(u))*cos(6.283185307179586*v); }
static double now(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return ts.tv_sec + 1e-9*ts.tv_nsec; }

static void tape(double *h, double *l, int n, double px, double tick, double vol)
{
   int mode = 0;
   for(int i=0;i<n;i++){
      if( i % 400 == 0 ) mode = (int)(urand()*3.0);
      if(mode==0) px += vol*nrand();
      else if(mode==1) px += 0.004;
      else px -= 0.004;
      if(px < 100*tick) px = 100*tick;
      double c = round(px/tick)*tick;
      h[i] = c + round(fabs(vol*nrand())/tick)*tick;
      l[i] = c - round(fabs(vol*nrand())/tick)*tick;
   }
}

int main(void)
{
   enum { BARS = 120000, REPS = 6 };
   double *h = malloc(BARS*sizeof(double)), *l = malloc(BARS*sizeof(double));
   double *dn = malloc(BARS*sizeof(double)), *up = malloc(BARS*sizeof(double)), *osc = malloc(BARS*sizeof(double));
   int periods[4] = { 250, 400, 700, 950 };
   double t, *out;
   int beg,nb,rep;
   volatile double sink = 0;

   TA_Initialize();
   tape(h,l,BARS,700.0,0.01,0.015);
   for(int pi=0;pi<4;pi++){
      int p = periods[pi];
      /* Batch AROON + AROONOSC */
      t = now();
      for(rep=0;rep<REPS;rep++){
         TA_AROON(0,BARS-1,h,l,p,&beg,&nb,dn,up);
         TA_AROONOSC(0,BARS-1,h,l,p,&beg,&nb,osc);
         sink += up[nb-1] + dn[nb-1] + osc[nb-1];
      }
      double tb = (now()-t)*1e9/(REPS*(BARS-p)*2);
      /* Streaming AROON + AROONOSC */
      TA_AROON_Stream *st; TA_AROONOSC_Stream *so;
      TA_AROON_Open(&st,h,l,p+1,p,&out,&sink); (void)out;
      TA_AROONOSC_Open(&so,h,l,p+1,p,&sink);
      /* restarted below with a real warm-up */
      TA_AROON_Close(st); TA_AROONOSC_Close(so);
      t = now();
      {
         double d,u,x;
         TA_AROON_Open(&st,h,l,p*2,p,&d,&u);
         TA_AROONOSC_Open(&so,h,l,p*2,p,&x);
         for(rep=0;rep<REPS;rep++)
            for(int i=p*2;i<BARS;i++){
               TA_AROON_Update(st,h[i],l[i],&d,&u);
               TA_AROONOSC_Update(so,h[i],l[i],&x);
            }
         sink += d+u+x;
         TA_AROON_Close(st); TA_AROONOSC_Close(so);
      }
      double tsx = (now()-t)*1e9/(REPS*(BARS-p*2)*2);
      printf("period %3d : batch %7.2f ns/bar   stream %7.2f ns/bar\n", p, tb, tsx);
   }
   printf("sink %.3f\n", (double)sink);
   free(h); free(l); free(dn); free(up); free(osc);
   return 0;
}
