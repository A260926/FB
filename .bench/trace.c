#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "ta_libc.h"
static unsigned long long rs = 0x123456789ABCDEFULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double nrand(void){ double u=urand(), v=urand(); if(u<1e-300)u=1e-300; return sqrt(-2*log(u))*cos(6.283185307179586*v); }
static void tape(double *h, double *l, int n, double px, double tick, double vol){
   int i, mode=0;
   for(i=0;i<n;i++){ if(i%250==0) mode=(int)(urand()*3.0);
      if(mode==0) px+=vol*nrand(); else if(mode==1) px+=fabs(vol)*0.3; else if(mode==2) px-=fabs(vol)*0.3;
      if(px<100*tick)px=100*tick;
      h[i]=round(px/tick)*tick+round(fabs(vol*nrand())/tick)*tick;
      l[i]=round(px/tick)*tick-round(fabs(vol*nrand())/tick)*tick; }
}
static int rhi(const double*h,int t,int p){int i,k=t;for(i=t-1;i>=t-p;i--)if(h[i]>h[k])k=i;return k;}
int main(void){
   enum { N=40 };
   double h[N], l[N], up[N], dn[N];
   int p=2, beg,nb,t,i,k;
   TA_Initialize();
   double px=1000.0, tick=0.01, vol=0.03;
   for(i=0;i<N;i++){ if(i%250==0){} px+=vol*nrand();
      h[i]=round(px/tick)*tick+round(fabs(vol*nrand())/tick)*tick;
      l[i]=round(px/tick)*tick-round(fabs(vol*nrand())/tick)*tick; }
   TA_AROON(0,N-1,h,l,p,&beg,&nb,dn,up);
   for(t=p;t<N;t++){
      int rh=rhi(h,t,p); double want=(100.0/p)*(p-(t-rh));
      printf("t=%2d up=%6.2f want=%6.2f %s  ",t,up[t-p],want,fabs(up[t-p]-want)>1e-9?"<<<":"");
      for(k=t-p;k<=t;k++) printf("[%d %.3f]",k,h[k]);
      printf("\n");
   }
   return 0;
}
