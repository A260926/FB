#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
static unsigned long long rs=0x1234;
static double urand(void){ rs^=rs<<13; rs^=rs>>7; rs^=rs<<17; return (double)(rs>>11)*(1.0/9007199254740992.0); }
static double nrand(void){ double u=urand(),v=urand(); if(u<1e-300)u=1e-300; return sqrt(-2*log(u))*cos(6.283185307179586*v); }
static double now(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return ts.tv_sec+1e-9*ts.tv_nsec; }
int main(void){
   enum {N=200000,P=300};
   static double h[N],l[N];
   /* ndrw tape like aroon_feed: px random walk, hi=c+up, lo=c-up */
   double px=700.0, tick=0.01, vol=0.015;
   for(int i=0;i<N;i++){ px+=vol*nrand(); if(px<100*tick)px=100*tick; double c=round(px/tick)*tick;
      h[i]=c+round(fabs(vol*nrand())/tick)*tick; l[i]=c-round(fabs(vol*nrand())/tick)*tick; }
   /* scalar: count rescans */
   long rescans=0; int hb=-1,lb=-1; double hm=0,lm=0; double t=now();
   for(int i=0;i<N;i++){
      int tr = i<P?0:i-P;
      if(hb<tr){ rescans++; hb=i; hm=h[i]; for(int k=i-1;k>=tr;k--) if(h[k]>hm){hm=h[k];hb=k;} } else if(h[i]>=hm){hm=h[i];hb=i;}
      if(lb<tr){ rescans++; lb=i; lm=l[i]; for(int k=i-1;k>=tr;k--) if(l[k]<lm){lm=l[k];lb=k;} } else if(l[i]<=lm){lm=l[i];lb=i;}
   }
   printf("scalar: %.2f ns/bar, rescans/bar %.4f\n",(now()-t)*1e9/N,(double)rescans/N);
   /* deque depth + steps */
   int mask=2; while(mask<P+2) mask<<=1; mask--;
   int *ix=malloc((mask+1)*sizeof(int)); double *vx=malloc((mask+1)*sizeof(double));
   int head=0,count=0; long pops=0, steps=0; t=now();
   for(int i=0;i<N;i++){
      int tr=i<P?0:i-P;
      while(count>0 && ix[head&mask]<tr){head++;count--;steps++;}
      while(count>0 && vx[(head+count-1)&mask]<=h[i]){count--;pops++;}
      ix[(head+count)&mask]=i; vx[(head+count)&mask]=h[i]; count++;
   }
   printf("dequeMax: %.2f ns/bar, pops/bar %.3f\n",(now()-t)*1e9/N,(double)pops/N);
   return 0;
}
