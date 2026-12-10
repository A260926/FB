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
static int rlo(const double*l,int t,int p){int i,k=t;for(i=t-1;i>=t-p;i--)if(l[i]<l[k])k=i;return k;}
int main(void){
   enum { N=2200 };
   static double h[N], l[N], up[N], dn[N], osc[N], pup[N], pdn[N], posc[N];
   int p=2, beg,nb,t,i;
   TA_Initialize();
   tape(h,l,N,1000.0,0.01,0.03);
   int s = p + (N-p)/3;
   TA_AROON(0,N-1,h,l,p,&beg,&nb,dn,up);
   TA_AROONOSC(0,N-1,h,l,p,&beg,&nb,osc);
   for(t=p;t<N;t++){
      double ru=(100.0/p)*(p-(t-rhi(h,t,p)));
      double rd=(100.0/p)*(p-(t-rlo(l,t,p)));
      double ro=(100.0/p)*(double)(rhi(h,t,p)-rlo(l,t,p));
      if(fabs(up[t-p]-ru)>1e-9||fabs(dn[t-p]-rd)>1e-9||fabs(osc[t-p]-ro)>1e-9){
         printf("FULL t=%d up %.17g/%.17g dn %.17g/%.17g osc %.17g/%.17g\n",t,up[t-p],ru,dn[t-p],rd,osc[t-p],ro);
         for(int k=t-p;k<=t;k++) printf("  [%d h=%.4f l=%.4f]\n",k,h[k],l[k]);
         break;
      }
   }
   TA_AROON(s,N-1,h,l,p,&beg,&nb,pdn,pup);
   TA_AROONOSC(s,N-1,h,l,p,&beg,&nb,posc);
   for(i=0;i<N-s;i++){
      int t=s+i;
      double ru=(100.0/p)*(p-(t-rhi(h,t,p))), rd=(100.0/p)*(p-(t-rlo(l,t,p))), ro=(100.0/p)*(double)(rhi(h,t,p)-rlo(l,t,p));
      if(fabs(pup[i]-ru)>1e-9||fabs(pdn[i]-rd)>1e-9||fabs(posc[i]-ro)>1e-9){
         printf("PART t=%d up %.17g/%.17g dn %.17g/%.17g osc %.17g/%.17g\n",t,pup[i],ru,pdn[i],rd,posc[i],ro);
         for(int k=t-p;k<=t;k++) printf("  [%d h=%.4f l=%.4f]\n",k,h[k],l[k]);
         break;
      }
   }
   { float *fh=malloc(N*sizeof(float)), *fl=malloc(N*sizeof(float)); static double fup[N], fdn[N], fosc[N];
     for(i=0;i<N;i++){fh[i]=(float)h[i];fl[i]=(float)l[i];}
     TA_S_AROON(0,N-1,fh,fl,p,&beg,&nb,fdn,fup);
     TA_S_AROONOSC(0,N-1,fh,fl,p,&beg,&nb,fosc);
     for(t=p;t<N;t++){int hh=t,ll=t,k; for(k=t-1;k>=t-p;k--) if((double)fh[k]>(double)fh[hh]) hh=k; for(k=t-1;k>=t-p;k--) if((double)fl[k]<(double)fl[ll]) ll=k;
        double ru=(100.0/p)*(p-(t-hh)), rd=(100.0/p)*(p-(t-ll)), ro=(100.0/p)*(double)(hh-ll);
        if(fabs(fup[t-p]-ru)>1e-9||fabs(fdn[t-p]-rd)>1e-9||fabs(fosc[t-p]-ro)>1e-9){ printf("S t=%d up %.17g/%.17g dn %.17g/%.17g osc %.17g/%.17g\n",t,fup[t-p],ru,fdn[t-p],rd,fosc[t-p],ro);
           for(int k2=t-p;k2<=t;k2++) printf("  [%d fh=%.9g fl=%.9g]\n",k2,(double)fh[k2],(double)fl[k2]); break; } }
     free(fh); free(fl); }
   printf("done\n");
   return 0;
}
