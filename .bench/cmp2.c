#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
static unsigned long long rs=0x1234;
static double urand(void){ rs^=rs<<13; rs^=rs>>7; rs^=rs<<17; return (double)(rs>>11)*(1.0/9007199254740992.0); }
static double nrand(void){ double u=urand(),v=urand(); if(u<1e-300)u=1e-300; return sqrt(-2*log(u))*cos(6.283185307179586*v); }
static double now(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return ts.tv_sec+1e-9*ts.tv_nsec; }
/* write through a double ring, do NOT read it for h/l; only max via inHigh */
int main(void){
   enum {N=200000,P=300};
   static double h[N],l[N];
   double px=700.0, tick=0.01, vol=0.015;
   for(int i=0;i<N;i++){ px+=vol*nrand(); if(px<100*tick)px=100*tick; double c=round(px/tick)*tick;
      h[i]=c+round(fabs(vol*nrand())/tick)*tick; l[i]=c-round(fabs(vol*nrand())/tick)*tick; }
   /* baseline: scalar on plain arrays, exactly like old batch */
   int hb=-1,lb=-1; double hm=0,lm=0; long res=0; double t=now();
   for(int i=0;i<N;i++){
      int tr=i<P?0:i-P;
      if(hb<tr){res++; hb=i;hm=h[i];for(int k=i-1;k>=tr;k--)if(h[k]>hm){hm=h[k];hb=k;}} else if(h[i]>=hm){hm=h[i];hb=i;}
      if(lb<tr){res++; lb=i;lm=l[i];for(int k=i-1;k>=tr;k--)if(l[k]<lm){lm=l[k];lb=k;}} else if(l[i]<=lm){lm=l[i];lb=i;}
   }
   printf("scalar plain arrays: %.2f ns/bar res/bar %.5f\n",(now()-t)*1e9/N,(double)res/N);
   /* variant: monotone deques always (per side min+max), arrays */
   int mask=2; while(mask<P+2) mask<<=1; mask--;
   int *hx=malloc((mask+1)*sizeof(int)),*lx=malloc((mask+1)*sizeof(int));
   double *hv=malloc((mask+1)*sizeof(double)),*lv=malloc((mask+1)*sizeof(double));
   int hh=0,hc=0,lh=0,lc=0; t=now();
   for(int i=0;i<N;i++){
      int tr=i<P?0:i-P;
      while(hc>0 && hx[hh&mask]<tr){hh++;hc--;}
      while(hc>0 && hv[(hh+hc-1)&mask]<=h[i])hc--;
      hx[(hh+hc)&mask]=i; hv[(hh+hc)&mask]=h[i]; hc++;
      while(lc>0 && lx[lh&mask]<tr){lh++;lc--;}
      while(lc>0 && lv[(lh+lc-1)&mask]>=l[i])lc--;
      lx[(lh+lc)&mask]=i; lv[(lh+lc)&mask]=l[i]; lc++;
   }
   printf("deques always:      %.2f ns/bar\n",(now()-t)*1e9/N);
   return 0;
}
