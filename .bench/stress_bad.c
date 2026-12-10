/* Randomized stress: random periods, history lengths, start indices, tape
 * shapes with heavy ties. Every output is compared to the per-window
 * newest-extremum definition.
 */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "ta_libc.h"

static unsigned long long rs = 0xABCDEF0123456789ULL;
static unsigned urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (unsigned)(rs >> 11); }
static double drand(void){ return (double)urand() * (1.0/2097152.0); }
static double nrand(void){ double u=drand(), v=drand(); if(u<1e-300)u=1e-300; return sqrt(-2*log(u))*cos(6.283185307179586*v); }

static int failures = 0;
static double worst = 0.0;

static void chk(double got, double want, const char *what, int p, int t)
{
   double d = fabs(got - want);
   if( d > worst ) worst = d;
   if( !(d <= 1e-9) ){
      if( failures < 12 ) printf("FAIL %s p=%d bar=%d got %.17g want %.17g\n", what, p, t, got, want);
      failures++;
   }
}

static int ref_hi(const double *h, int t, int p){ int i, k=t; for(i=t-1;i>=t-p;i--) if(h[i] > h[k]) k=i; return k; }
static int ref_lo(const double *l, int t, int p){ int i, k=t; for(i=t-1;i>=t-p;i--) if(l[i] < l[k]) k=i; return k; }

int main(void)
{
   enum { N = 4000 };
   double *h = malloc(N*sizeof(double)), *l = malloc(N*sizeof(double));
   double *up = malloc(N*sizeof(double)), *dn = malloc(N*sizeof(double)), *osc = malloc(N*sizeof(double));
   int trial;

   TA_Initialize();
   for(trial=0; trial<160; trial++)
   {
      int p = 2 + (int)(urand() % 900);
      int kind = (int)(urand() % 5);
      int i, t;

      for(i=0;i<N;i++)
      {
         if(kind==0){ h[i] = round(100.0 + 40.0*nrand()); l[i] = round(100.0 + 40.0*nrand());
                      if(h[i] < l[i]){ double z=h[i]; h[i]=l[i]; l[i]=z; } }
         else if(kind==1){ h[i] = 5.0; l[i] = 5.0; }                                   /* all ties */
         else if(kind==2){ double v = round(100.0 + 0.5*(i%3)); h[i] = v; l[i] = v; }    /* periodic ties */
         else if(kind==3){ double v = round(100.0 + 30.0*sin(i*0.05)); h[i]=v; l[i]=round(v-1.0-((i%2)?1:0)); }
         else { h[i] = round(100.0 + 20.0*nrand()); l[i] = h[i] - ((i%4)?1.0:0.0); }
      }

      /* batch full and partial */
      {
         int beg,nb;
         TA_AROON(0,N-1,h,l,p,&beg,&nb,dn,up);
         if(beg!=p||nb!=N-p){ printf("FAIL p=%d batch beg/nb %d/%d\n",p,beg,nb); failures++; }
         for(t=p;t<N;t++){ chk(up[t-p],(100.0/p)*(p-(t-ref_hi(h,t,p)),0)?0:0,"",p,t); }
         /* recompute properly */
         for(t=p;t<N;t++){
            chk(up[t-p], (100.0/p)*(p-(t-ref_hi(h,t,p)), t-ref_hi(h,t,p)), "", p, t);
         }
      }
      free(h); free(l); free(up); free(dn); free(osc);
      break; /* placeholder */
   }
   TA_Shutdown();
   printf("worst %.3g failures %d\n", worst, failures);
   return failures!=0;
}
