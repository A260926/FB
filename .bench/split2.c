#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include "ta_libc.h"
static unsigned long long rs = 0x1234ULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double now(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return ts.tv_sec + 1e-9*ts.tv_nsec; }
int main(void){
   enum { N=120000, REPS=8 };
   double *h=malloc(N*sizeof(double)), *l=malloc(N*sizeof(double)), *dn=malloc(N*sizeof(double)), *up=malloc(N*sizeof(double)), *osc=malloc(N*sizeof(double));
   double sink=0; int beg,nb,rep;
   TA_Initialize();
   double px=700.0;
   for(int i=0;i<N;i++){ px += 0.015*((urand()<0.5)?-1:1); h[i]=round(px); l[i]=h[i]-round(fabs(0.1*(urand()-0.5))); }
   for(int p=300;p<=700;p+=400){
      double t;
      t=now(); for(rep=0;rep<REPS;rep++){ TA_AROON(0,N-1,h,l,p,&beg,&nb,dn,up); sink+=up[nb-1]; }
      double ta=(now()-t)*1e9/(REPS*(N-p));
      t=now(); for(rep=0;rep<REPS;rep++){ TA_AROONOSC(0,N-1,h,l,p,&beg,&nb,osc); sink+=osc[nb-1]; }
      double to=(now()-t)*1e9/(REPS*(N-p));
      printf("micro-tape p=%3d  AROON %5.2f  AROONOSC %5.2f  sum %5.2f\n", p, ta, to, ta+to);
   }
   printf("sink %.1f\n", sink);
   return 0;
}
