#include <stdio.h>
#include <math.h>
#include "ta_libc.h"

static unsigned long long rs = 0x123456789ABCDEFULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double nrand(void){ double u=urand(), v=urand(); if(u<1e-300)u=1e-300; return sqrt(-2*log(u))*cos(6.283185307179586*v); }

int main(void){
   enum { N=2200 };
   static double h[N], l[N], up[N], dn[N];
   int p=2, beg,nb,t,i,k, mode=0;
   double px=1000.0, tick=0.01, vol=0.03;
   TA_Initialize();
   for(i=0;i<N;i++){
      if( i % 250 == 0 ) mode = (int)(urand()*3.0);
      if(mode==0) px += vol*nrand();
      else if(mode==1) px += fabs(vol)*0.3;
      else if(mode==2) px -= fabs(vol)*0.3;
      h[i] = round(px/tick)*tick + round(fabs(vol*nrand())/tick)*tick;
      l[i] = round(px/tick)*tick - round(fabs(vol*nrand())/tick)*tick;
   }
   TA_AROON(0,N-1,h,l,p,&beg,&nb,dn,up);
   for(t=p;t<N;t++){
      int rh=t;
      for(k=t-1;k>=t-p;k--) if(h[k]>h[rh]) rh=k;
      double want=(100.0/p)*(p-(t-rh));
      if(fabs(up[t-p]-want)>1e-9){ printf("FIRST FAIL t=%d got %.17g want %.17g\n",t,up[t-p],want);
         for(k=t-p;k<=t;k++) printf("  [%d %.4f]",k,h[k]); printf("\n"); break; }
   }
   printf("done\n");
   TA_Shutdown();
   return 0;
}
