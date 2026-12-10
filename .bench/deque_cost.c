/* Microbench: cost of one deque slide vs one plain rolling min/max step. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>

static unsigned long long rs = 0x1234ULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double now(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return ts.tv_sec + 1e-9*ts.tv_nsec; }

static int mask_, *hidx, *lidx; static double *hval, *lval;
static int hH,hC,lH,lC;

static inline void slideMax( int limit, int bar, double v ){
   while( hC > 0 && hidx[hH & mask_] < limit ){ hH++; hC--; }
   while( hC > 0 && hval[(hH+hC-1) & mask_] <= v ) hC--;
   hidx[(hH+hC) & mask_] = bar; hval[(hH+hC) & mask_] = v; hC++;
}
static inline void slideMin( int limit, int bar, double v ){
   while( lC > 0 && lidx[lH & mask_] < limit ){ lH++; lC--; }
   while( lC > 0 && lval[(lH+lC-1) & mask_] >= v ) lC--;
   lidx[(lH+lC) & mask_] = bar; lval[(lH+lC) & mask_] = v; lC++;
}

int main(void){
   enum { N=4000000, P=300 };
   double *h=malloc(N*sizeof(double)), *l=malloc(N*sizeof(double));
   double sink=0;
   mask_=2; while(mask_<P+2) mask_<<=1; mask_--;
   hidx=malloc((mask_+1)*sizeof(int)); lidx=malloc((mask_+1)*sizeof(int));
   hval=malloc((mask_+1)*sizeof(double)); lval=malloc((mask_+1)*sizeof(double));
   /* trending tape: strictly increasing -> deque depth 1, cost ~ minimum */
   for(int i=0;i<N;i++){ h[i]=100.0+i*0.01; l[i]=h[i]-1.0; }
   hH=hC=lH=lC=0;
   double t=now();
   for(int rep=0;rep<3;rep++){
      int trailing=0;
      for(int i=P;i<N;i++){
         slideMax(trailing,i,h[i]); slideMin(trailing,i,l[i]);
         sink+=hval[hH&mask_]+lval[lH&mask_];
         trailing++;
      }
      hH=hC=lH=lC=0;
   }
   double tw=(now()-t)*1e9/(3.0*(N-P));
   printf("deque trending: %6.2f ns/bar (sink %.1f)\n", tw, sink);

   /* sideways: random walk on 1-cent grid -> deep deque, many pops */
   double px=700.0;
   for(int i=0;i<N;i++){ px += 0.015*((urand()<0.5)?-1:1); h[i]=round(px); l[i]=h[i]-round(fabs(0.1*(urand()-0.5))); }
   hH=hC=lH=lC=0; sink=0;
   t=now();
   for(int rep=0;rep<3;rep++){
      int trailing=0;
      for(int i=P;i<N;i++){
         slideMax(trailing,i,h[i]); slideMin(trailing,i,l[i]);
         sink+=hval[hH&mask_]+lval[lH&mask_];
         trailing++;
      }
      hH=hC=lH=lC=0;
   }
   tw=(now()-t)*1e9/(3.0*(N-P));
   printf("deque random  : %6.2f ns/bar (sink %.1f)\n", tw, sink);
   return 0;
}
