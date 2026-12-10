#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "ta_libc.h"
static unsigned long long rs = 0x123456789ABCDEFULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double nrand(void){ double u=urand(), v=urand(); if(u<1e-300)u=1e-300; return sqrt(-2*log(u))*cos(6.283185307179586*v); }
int main(void){
   enum { N=300 };
   static double h[N], l[N], up[N], dn[N];
   static float fh[N], fl[N];
   int p=2, beg,nb,t,i,k;
   TA_Initialize();
   double px=1000.0;
   for(i=0;i<N;i++){ px += 0.03*nrand(); h[i]=round(px/0.01)*0.01 + round(fabs(0.03*nrand())/0.01)*0.01;
                     l[i]=round(px/0.01)*0.01 - round(fabs(0.03*nrand())/0.01)*0.01;
                     fh[i]=(float)h[i]; fl[i]=(float)l[i]; }
   TA_S_AROON(0,N-1,fh,fl,p,&beg,&nb,dn,up);
   for(t=p;t<N;t++){
      int rh=t; for(k=t-1;k>=t-p;k--) if((double)fh[k] > (double)fh[rh]) rh=k;
      double want=(100.0/p)*(p-(t-rh));
      if(fabs(up[t-p]-want)>1e-9){
         printf("fail t=%d got %.17g want %.17g win:",t,up[t-p],want);
         for(k=t-p;k<=t;k++) printf(" f%.9g",(double)fh[k]);
         printf("\n");
      }
   }
   printf("done\n");
   return 0;
}
