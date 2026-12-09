/* Replay of simulated intraday tapes through the AROON / AROONOSC streams,
 * the way the live signal service consumes them: open on a warm-up history,
 * then one Update per bar.
 *
 * Tapes are random walks quoted on a price grid, with no drift, so over many
 * sessions the oscillator has no reason to lean either way.
 */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include "ta_libc.h"

static unsigned long long rs = 0x9E3779B97F4A7C15ULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double nrand(void){ double u=urand(), v=urand(); if(u<1e-300)u=1e-300; return sqrt(-2*log(u))*cos(6.283185307179586*v); }

static void tape(double *h, double *l, int n, double px, double tick, double vol, double drift)
{
   for(int i=0;i<n;i++){
      px += drift + vol*nrand();
      if(px < 100*tick) px = 100*tick;
      double c = round(px/tick)*tick;
      h[i] = c + round(fabs(vol*nrand())/tick)*tick;
      l[i] = c - round(fabs(vol*nrand())/tick)*tick;
   }
}

static double now(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return ts.tv_sec + 1e-9*ts.tv_nsec; }

int main(void)
{
   enum { BARS = 4000, SESSIONS = 400, PERIOD = 25 };
   double *h = malloc(BARS*sizeof(double)), *l = malloc(BARS*sizeof(double));
   TA_Initialize();

   printf("== driftless sessions: %d x %d bars, AROONOSC(%d), 1-cent grid\n", SESSIONS, BARS, PERIOD);
   double sum = 0; long cnt = 0; int above = 0;
   for(int s=0;s<SESSIONS;s++){
      tape(h,l,BARS,25.0,0.01,0.012,0.0);
      TA_AROONOSC_Stream *st; double v, ss = 0; int k = 0;
      if(TA_AROONOSC_Open(&st,h,l,PERIOD+1,PERIOD,&v)!=TA_SUCCESS) return 1;
      for(int t=PERIOD+1;t<BARS;t++){ TA_AROONOSC_Update(st,h[t],l[t],&v); ss += v; k++; }
      TA_AROONOSC_Close(st);
      sum += ss; cnt += k; if(ss > 0) above++;
   }
   printf("   mean AROONOSC        %+8.3f\n", sum/cnt);
   printf("   sessions mean > 0    %d / %d\n", above, SESSIONS);

   printf("== streaming cost, AROON(250), 1-cent grid\n");
   const char *name[3] = { "sideways", "selling ", "rally   " };
   const double drift[3] = { 0.0, -0.004, 0.004 };
   for(int m=0;m<3;m++){
      tape(h,l,BARS,500.0,0.01,0.015,drift[m]);
      TA_AROON_Stream *st; double d,u; double t0;
      if(TA_AROON_Open(&st,h,l,251,250,&d,&u)!=TA_SUCCESS) return 1;
      t0 = now();
      for(int rep=0;rep<20;rep++)
         for(int t=251;t<BARS;t++) TA_AROON_Update(st,h[t],l[t],&d,&u);
      printf("   %s  %7.1f ns/update\n", name[m], (now()-t0)*1e9/(20.0*(BARS-251)));
      TA_AROON_Close(st);
   }
   free(h); free(l);
   return 0;
}
