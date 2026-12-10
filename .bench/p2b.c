#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "ta_libc.h"

static unsigned long long rs = 0x123456789ABCDEFULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double nrand(void){ double u=urand(), v=urand(); if(u<1e-300)u<1e-300, u=1e-300; return sqrt(-2*log(u))*cos(6.283185307179586*v); }

static void tape(double *h, double *l, int n, double px, double tick, double vol)
{
   int i, mode = 0;
   for(i=0;i<n;i++)
   {
      if( i % 250 == 0 ) mode = (int)(urand()*3.0);
      if( mode == 0 ) px += vol*nrand();
      else if( mode == 1 ) px += fabs(vol)*0.3;
      else if( mode == 2 ) px -= fabs(vol)*0.3;
      if( px < 100*tick ) px = 100*tick;
      h[i] = round(px/tick)*tick + round(fabs(vol*nrand())/tick)*tick;
      l[i] = round(px/tick)*tick - round(fabs(vol*nrand())/tick)*tick;
   }
}

int main(void){
   enum { N=2200 };
   static double h[N], l[N], up[N], dn[N];
   int p=2, beg,nb,t,i,k;
   TA_Initialize();
   tape(h,l,N,1000.0,0.01,0.03);
   printf("first bars:\n");
   for(i=0;i<8;i++) printf(" i=%d h=%.4f l=%.4f\n", i, h[i], l[i]);
   TA_AROON(0,N-1,h,l,p,&beg,&nb,dn,up);
   for(t=p;t<12;t++){
      int rh=t, rl=t;
      for(k=t-1;k>=t-p;k--) if(h[k]>h[rh]) rh=k;
      for(k=t-1;k>=t-p;k--) if(l[k]<l[rl]) rl=k;
      printf("t=%2d up=%7.2f want %7.2f | dn=%7.2f want %7.2f | win", t, up[t-p], (100.0/p)*(p-(t-rh)), dn[t-p], (100.0/p)*(p-(t-rl)));
      for(k=t-p;k<=t;k++) printf(" [%d %.3f/%.3f]", k, h[k], l[k]);
      printf("\n");
   }
   TA_Shutdown();
   return 0;
}
