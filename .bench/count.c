#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
static unsigned long long rs = 0x1234ULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double now(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return ts.tv_sec + 1e-9*ts.tv_nsec; }
int main(void){
   enum { N=120000 };
   static double h[N];
   for(int i=0;i<N;i++) h[i] = round(100.0 + 2.0*((urand()<0.5)?-1.0:1.0)*(urand()*3.0));
   int mask=2; while(mask<302) mask<<=1; mask--;
   int *idx=malloc((mask+1)*sizeof(int)); double *val=malloc((mask+1)*sizeof(double));
   int head=0,count=0; long pops=0; long maxdepth=0;
   double t=now();
   for(int i=0;i<N;i++){
      int limit = i<300?0:i-300;
      while(count>0 && idx[head&mask]<limit){head++;count--;}
      while(count>0 && val[(head+count-1)&mask]<=h[i]){count--;pops++;}
      idx[(head+count)&mask]=i; val[(head+count)&mask]=h[i]; count++;
      if(count>maxdepth)maxdepth=count;
   }
   printf("deque: %.2f ns/bar, pops/bar %.2f, maxdepth %ld\n",(now()-t)*1e9/N,(double)pops/N,maxdepth);
   /* scalar cache like the old code, count rescans */
   int hiIdx=0; double hi=0; long rescans=0; double t2=now();
   for(int i=0;i<N;i++){
      int limit=i<300?0:i-300;
      if(i<300){ if(h[i]>=hi){hi=h[i];hiIdx=i;} }
      else {
         if(hiIdx<limit){ rescans++; hi=h[limit]; hiIdx=limit; for(int k=limit+1;k<=i;k++) if(h[k]>=hi){hi=h[k];hiIdx=k;} }
         else if(h[i]>=hi){ hi=h[i]; hiIdx=i; }
      }
   }
   printf("scalar: %.2f ns/bar, rescans/bar %.3f\n",(now()-t2)*1e9/N,(double)rescans/N);
   return 0;
}
