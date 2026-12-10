#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
static unsigned long long rs = 0x1234ULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double now(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return ts.tv_sec + 1e-9*ts.tv_nsec; }
static int cmpdesc(const void*a,const void*b){ double x=*(const double*)a,y=*(const double*)b; return (x<y)?1:(x>y)?-1:0; }
int main(void){
   enum { N=120000, P=300 };
   static double h[N];
   for(int i=0;i<N;i++) h[i] = round(100.0 + 2.0*((urand()<0.5)?-1.0:1.0)*(urand()*3.0));
   int mask=2; while(mask<P+2) mask<<=1; mask--;
   double *val=malloc((mask+1)*sizeof(double));
   long pops=0;
   /* A: vanilla */
   int head=0,count=0; double t=now();
   for(int i=0;i<N;i++){
      int limit=i<P?0:i-P;
      while(count>0 && val[head&mask]<0 && 0) {} /* noop */
      (void)limit;
      while(count>0 && val[(head+count-1)&mask]<=h[i]){count--;pops++;}
      val[(head+count)&mask]=h[i]; count++;
      if(count>(int)(P/2)) { /* force expiry-like removal to mimic ring reuse: not here */ }
   }
   printf("A vanilla(noexpiry): %.2f ns/bar pops/bar %.2f\n",(now()-t)*1e9/N,(double)pops/N);
   /* B: branchless pop using a fixed-width backward scan with predicated compacts */
   head=0;count=0;pops=0; t=now();
   for(int i=0;i<N;i++){
      int b=(head+count-1)&mask, k=0; double cut=h[i];
      /* find run length of tail values <= cut by stepping until first > */
      int steps=0;
      while(k<count && val[b]<cut+1.0){ if(val[b]>cut) break; b=(b-1)&mask; k++; steps++; }
      count-=k;
      val[(head+count)&mask]=h[i]; count++;
      pops+=k;
   }
   printf("B masked scan: %.2f ns/bar pops/bar %.2f\n",(now()-t)*1e9/N,(double)pops/N);
   return 0;
}
