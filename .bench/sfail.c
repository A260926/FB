#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "ta_libc.h"
static unsigned long long rs = 0x9E3779B97F4A7C15ULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double nrand(void){ double u=urand(), v=urand(); if(u<1e-300)u=1e-300; return sqrt(-2*log(u))*cos(6.283185307179586*v); }
static int rhi(const double*h,int t,int p){int i,k=t;for(i=t-1;i>=t-p;i--)if(h[i]>h[k])k=i;return k;}
static int rlo(const double*l,int t,int p){int i,k=t;for(i=t-1;i>=t-p;i--)if(l[i]<l[k])k=i;return k;}
int main(void){
   enum { BARS=4000, P=25, WARM=P+1 };
   static double h[BARS], l[BARS];
   double px=25.0, tick=0.01, vol=0.012;
   TA_Initialize();
   for(int i=0;i<BARS;i++){ px+=vol*nrand(); if(px<100*tick)px=100*tick; double c=round(px/tick)*tick;
      h[i]=c+round(fabs(vol*nrand())/tick)*tick; l[i]=c-round(fabs(vol*nrand())/tick)*tick; }
   TA_AROONOSC_Stream *st; double v;
   TA_AROONOSC_Open(&st,h,l,WARM,P,&v);
   for(int t=WARM;t<BARS;t++){
      TA_AROONOSC_Update(st,h[t],l[t],&v);
      double want=(100.0/P)*(double)(rhi(h,t,P)-rlo(l,t,P));
      if(fabs(v-want)>1e-9){
         printf("first fail t=%d got %.17g want %.17g\n",t,v,want);
         for(int k=t-P;k<=t;k++) printf("  [%d h=%.4f l=%.4f]%s%s\n",k,h[k],l[k],
            k==rhi(h,t,P)?" <=hi":"", k==rlo(l,t,P)?" <=lo":"");
         break;
      }
   }
   printf("batch check:\n"); for(int t=P;t<BARS;t++){ double w=(100.0/P)*(double)(rhi(h,t,P)-rlo(l,t,P)); double got; int beg,nb; TA_AROONOSC(t,t,h,l,P,&beg,&nb,&got); if(fabs(got-w)>1e-9){ printf("B batch t=%d got %.17g want %.17g\n",t,got,w); break; } }
printf("done\n");
   return 0;
}
