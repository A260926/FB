#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "ta_libc.h"

static unsigned long long rs = 0x123456789ABCDEFULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double nrand(void){ double u=urand(), v=urand(); if(u<1e-300)u=1e-300; return sqrt(-2*log(u))*cos(6.283185307179586*v); }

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
static void tape_saw(double *h, double *l, int n)
{
   int i;
   for(i=0;i<n;i++)
   {
      h[i] = round(50.0 + 3.0*sin(i*0.3));
      l[i] = round(44.0 + 3.0*sin(i*0.3 + 0.9));
   }
}
static int ref_hi(const double *h, int t, int p){ int i, k=t; for(i=t-1;i>=t-p;i--) if(h[i] > h[k]) k=i; return k; }
static int ref_lo(const double *l, int t, int p){ int i, k=t; for(i=t-1;i>=t-p;i--) if(l[i] < l[k]) k=i; return k; }

int main(void){
   enum { N=2200 };
   static double h[N], l[N], up[N], dn[N], osc[N];
   int p=2, beg,nb,t,i;
   TA_Initialize();
   for(int kind=0;kind<3;kind++){
      if(kind==0) tape(h,l,N,1000.0,0.01,0.03);
      else if(kind==1) tape_saw(h,l,N);
      else for(i=0;i<N;i++){ h[i]=5.0; l[i]=5.0; }
      TA_AROON(0,N-1,h,l,p,&beg,&nb,dn,up);
      TA_AROONOSC(0,N-1,h,l,p,&beg,&nb,osc);
      int s = p + (N-p)/3;
      for(int mode=0;mode<3;mode++){
         if(mode==0) TA_AROON(0,N-1,h,l,p,&beg,&nb,dn,up);
         else if(mode==1) TA_AROON(s,N-1,h,l,p,&beg,&nb,dn,up);
         else { float *fh=malloc(N*sizeof(float)),*fl=malloc(N*sizeof(float)); for(i=0;i<N;i++){fh[i]=(float)h[i];fl[i]=(float)l[i];}
                TA_S_AROON(0,N-1,fh,fl,p,&beg,&nb,dn,up); free(fh); free(fl); }
         for(t=p;t<N;t++){
            int tt = (mode==1)? s+(t-p) : t;
            if(tt>=N) break;
            int rh=ref_hi(h,tt,p);
            double want=(100.0/p)*(p-(tt-rh));
            if(fabs(up[t-p]-want)>1e-9){
               printf("kind=%d mode=%d first fail t=%d got %.17g want %.17g win:",kind,mode,tt,up[t-p],want);
               for(int k=tt-p;k<=tt;k++) printf(" %.4f",h[k]);
               printf("\n"); break;
            }
         }
      }
   }
   printf("done\n");
   TA_Shutdown();
   return 0;
}
