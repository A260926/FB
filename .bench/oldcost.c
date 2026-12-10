#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include "ta_libc.h"
struct TA_OLD_AROON_Stream;
extern TA_RetCode TA_OLD_AROON(int,int,const double[],const double[],int,int*,int*,double[],double[]);
static unsigned long long rs = 0x1234ULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double now(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return ts.tv_sec + 1e-9*ts.tv_nsec; }
int main(void){
   enum { N=120000, REPS=8 };
   double *h=malloc(N*sizeof(double)), *l=malloc(N*sizeof(double)), *dn=malloc(N*sizeof(double)), *up=malloc(N*sizeof(double)), *osc=malloc(N*sizeof(double));
   double sink=0; int beg,nb,rep;
   TA_Initialize();
   for(int kind=0;kind<2;kind++){
      for(int i=0;i<N;i++){
         double v;
         if(kind==0) v = 100.0 + i*0.004;
         else v = round(100.0 + 2.0*((urand()<0.5)?-1.0:1.0)*(urand()*3.0));
         h[i]=v; l[i]=v-1.0;
      }
      for(int p=300;p<=700;p+=400){
         double t;
         t=now(); for(rep=0;rep<REPS;rep++){ TA_OLD_AROON(0,N-1,h,l,p,&beg,&nb,dn,up); sink+=up[nb-1]; }
         double ta=(now()-t)*1e9/(REPS*(N-p));
         t=now(); for(rep=0;rep<REPS;rep++){ TA_AROON(0,N-1,h,l,p,&beg,&nb,dn,up); sink+=up[nb-1]; }
         double tn=(now()-t)*1e9/(REPS*(N-p));
         printf("kind=%d p=%3d  old AROON %5.2f  new %5.2f  ratio %5.1f%%\n", kind, p, ta, tn, 100*tn/ta);
      }
   }
   printf("sink %.1f\n", sink);
   return 0;
}
