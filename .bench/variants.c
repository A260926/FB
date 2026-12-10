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
   int *idx=malloc((mask+1)*sizeof(int));
   int head=0,count=0;
   double t=now();
   for(int i=0;i<N;i++){
      int limit = i<300?0:i-300;
      /* unbounded back is allowed to run below head: store only when the queue
       * survives, using head+count for position */
      long long back = (long long)head + count - 1;
      while(count>0 && idx[back & mask] < limit){head++;count--;back--;}
      while(count>0 && h[idx[back & mask]] <= h[i]){count--;back--;}
      /* don't need idx at all for the max test above? we do, so store idx */
      idx[(head+count)&mask]=i; count++;
      /* value compare requires h[] and idx[] -> two dependent loads */
   }
   printf("deque idx-only: %.2f ns/bar\n",(now()-t)*1e9/N);
   /* variant: store values in val[] only; ties via bar index not needed */
   double *val=malloc((mask+1)*sizeof(double));
   head=0;count=0; t=now();
   for(int i=0;i<N;i++){
      while(count>0 && val[(head+count-1)&mask] <= h[i]) count--;
      val[(head+count)&mask]=h[i]; count++;
      (void)(head);
   }
   printf("val-only (no expiry): %.2f ns/bar\n",(now()-t)*1e9/N);
   return 0;
}
