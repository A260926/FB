#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "ta_libc.h"

static unsigned long long rs = 0x123456789ABCDEFULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double nrand(void){ double u=urand(), v=urand(); if(u<1e-300)u=1e-300; return sqrt(-2*log(u))*cos(6.283185307179586*v); }

int main(void){
   enum { N=60 };
   double h[N], l[N], up[N], dn[N];
   int p=2, beg, nb, i, t;
   double px=1000.0, tick=0.01, vol=0.03;
   TA_Initialize();
   for(i=0;i<N;i++){
      px += vol*nrand();
      if(px<100*tick) px=100*tick;
      double c = round(px/tick)*tick;
      h[i] = c + round(fabs(vol*nrand())/tick)*tick;
      l[i] = c - round(fabs(vol*nrand())/tick)*tick;
   }
   TA_AROON(0,N-1,h,l,p,&beg,&nb,dn,up);
   for(t=p;t<12;t++){
      int rh=t, rl=t, k;
      for(k=t-1;k>=t-p;k--) if(h[k]>h[rh]) rh=k;
      for(k=t-1;k>=t-p;k--) if(l[k]<l[rl]) rl=k;
      printf("t=%2d up=%7.2f want %7.2f | dn=%7.2f want %7.2f |  bars", t, up[t-p], (100.0/p)*(p-(t-rh)), dn[t-p], (100.0/p)*(p-(t-rl)));
      for(k=t-p;k<=t;k++) printf(" [%d h=%.2f l=%.2f]", k, h[k], l[k]);
      printf("\n");
   }
   TA_Shutdown();
   return 0;
}
