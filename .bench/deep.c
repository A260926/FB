#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include "ta_libc.h"
static unsigned long long rs = 0x1234ULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double now(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return ts.tv_sec + 1e-9*ts.tv_nsec; }
struct TA_OLD_AROON_Stream;
extern TA_RetCode TA_OLD_AROON(int,int,const double[],const double[],int,int*,int*,double[],double[]);
int main(void){
   enum { N=1000, REPS=200000 };
   double h[N], l[N], dn[N], up[N]; double sink=0; int beg,nb;
   TA_Initialize();
   /* deep deque: slow oscillation with small jitter so ties are broken quickly
    * and the max sits mid-window */
   for(int i=0;i<N;i++){ double v=100.0+10.0*sin(i*0.05)+0.01*((urand()<0.5)?-1:1); h[i]=v; l[i]=v-1.0; }
   double t=now();
   for(int rep=0;rep<REPS;rep++){ TA_OLD_AROON(0,N-1,h,l,300,&beg,&nb,dn,up); sink+=up[nb-1]; }
   printf("old : %6.2f ns/bar\n",(now()-t)*1e9/(REPS*(N-300)));
   t=now();
   for(int rep=0;rep<REPS;rep++){ TA_AROON(0,N-1,h,l,300,&beg,&nb,dn,up); sink+=up[nb-1]; }
   printf("new : %6.2f ns/bar\n",(now()-t)*1e9/(REPS*(N-300)));
   printf("sink %.1f\n", sink);
   return 0;
}
