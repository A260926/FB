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
   static double h[N], l[N];
   int p=2, t, i;
   TA_Initialize();
   tape(h,l,N,1000.0,0.01,0.03);
   /* B: OpenAndFill warm=p*3 then update */
   TA_AROON_Stream *st; TA_AROONOSC_Stream *so; double d,u,x; int beg,nb,warm=p*3;
   static double up[N], dn[N], osc[N];
   TA_AROON_OpenAndFill(&st,h,l,warm,p,&beg,&nb,dn,up);
   TA_AROONOSC_OpenAndFill(&so,h,l,warm,p,&beg,&nb,osc);
   printf("OpenAndFill beg=%d nb=%d (want %d %d)\n",beg,nb,p,warm-p);
   for(t=p;t<warm;t++){
      double ru=(100.0/p)*(p-(t-rhi(h,t,p)));
      if(fabs(up[t-p]-ru)>1e-9){ printf("FILL fail t=%d got %.17g want %.17g win:",t,up[t-p],ru); for(int k=t-p;k<=t;k++) printf(" %.4f",h[k]); printf("\n"); break; }
   }
   for(t=warm;t<N;t++){
      TA_AROON_Update(st,h[t],l[t],&d,&u);
      double ru=(100.0/p)*(p-(t-rhi(h,t,p)));
      if(fabs(u-ru)>1e-9){ printf("UPD fail t=%d got %.17g want %.17g win:",t,u,ru); for(int k=t-p;k<=t;k++) printf(" %.4f",h[k]); printf("\n"); break; }
   }
   { int t0=p*2, tt; TA_AROON_Stream *s2; TA_AROONOSC_Stream *o2; double dd,uu,xx; TA_AROON_Open(&s2,h,l,t0,p,&dd,&uu); TA_AROONOSC_Open(&o2,h,l,t0,p,&xx);
     for(tt=t0;tt<N;tt++){ 
        TA_AROON_Peek(s2,h[tt],l[tt],&dd,&uu); TA_AROONOSC_Peek(o2,h[tt],l[tt],&xx);
        double ru=(100.0/p)*(p-(tt-rhi(h,tt,p)));
        if(fabs(uu-ru)>1e-9){ printf("PEEK fail t=%d got %.17g want %.17g win:",tt,uu,ru); for(int k=tt-p;k<=tt;k++) printf(" %.4f",h[k]); printf("\n"); break; }
        TA_AROON_Update(s2,h[tt],l[tt],&dd,&uu); TA_AROONOSC_Update(o2,h[tt],l[tt],&xx); }
     TA_AROON_Close(s2); TA_AROONOSC_Close(o2); }
   TA_AROON_Close(st); TA_AROONOSC_Close(so);
   /* C: Open on prefix then update */
   { int t0=p*2; TA_AROON_Stream *s2; double dd,uu; TA_AROON_Open(&s2,h,l,t0,p,&dd,&uu);
     for(t=t0;t<N;t++){ TA_AROON_Update(s2,h[t],l[t],&dd,&uu);
        double ru=(100.0/p)*(p-(t-rhi(h,t,p)));
        if(fabs(uu-ru)>1e-9){ printf("OPEN-UPD fail t=%d got %.17g want %.17g win:",t,uu,ru); for(int k=t-p;k<=t;k++) printf(" %.4f",h[k]); printf("\n"); break; } }
     TA_AROON_Close(s2); }
   printf("done\n");
   return 0;
}
