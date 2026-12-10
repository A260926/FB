/* Mirror test: measure AROONOSC on a driftless grid tape and on its mirror
 * (up<->down). The two means must cancel.
 */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "ta_libc.h"

static unsigned long long rs = 0xC0FFEE123456789ULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double nrand(void){ double u=urand(), v=urand(); if(u<1e-300)u=1e-300; return sqrt(-2*log(u))*cos(6.283185307179586*v); }

static void tape(double *h, double *l, int n, double px, double tick, double vol)
{
   for(int i=0;i<n;i++){
      px += vol*nrand();
      if(px < 100*tick) px = 100*tick;
      double c = round(px/tick)*tick;
      h[i] = c + round(fabs(vol*nrand())/tick)*tick;
      l[i] = c - round(fabs(vol*nrand())/tick)*tick;
   }
}

int main(void)
{
   enum { BARS = 4000, SESSIONS = 400, PERIOD = 25 };
   double *h = malloc(BARS*sizeof(double)), *l = malloc(BARS*sizeof(double));
   double *mh = malloc(BARS*sizeof(double)), *ml = malloc(BARS*sizeof(double));
   double sum = 0, msum = 0; long cnt = 0;

   TA_Initialize();
   for(int s=0;s<SESSIONS;s++){
      tape(h,l,BARS,25.0,0.01,0.012);
      /* Mirror about a constant: prices p -> 2C - p, high<->low swap roles. */
      double C = 25.0;
      for(int i=0;i<BARS;i++){ mh[i] = 2*C - l[i]; ml[i] = 2*C - h[i]; }
      for(int k=0;k<2;k++){
         double *H = k ? mh : h, *L = k ? ml : l;
         TA_AROONOSC_Stream *st; double v, ss=0;
         if(TA_AROONOSC_Open(&st,H,L,PERIOD+1,PERIOD,&v)!=TA_SUCCESS) return 1;
         for(int t=PERIOD+1;t<BARS;t++){ TA_AROONOSC_Update(st,H[t],L[t],&v); ss += v; }
         TA_AROONOSC_Close(st);
         if(k) msum += ss; else sum += ss;
         if(!k) cnt += BARS-(PERIOD+1);
      }
   }
   printf("mean         %+8.4f\n", sum/cnt);
   printf("mirror mean  %+8.4f\n", msum/cnt);
   printf("sum          %+8.4f\n", (sum+msum)/cnt);
   free(h); free(l); free(mh); free(ml);
   return 0;
}
