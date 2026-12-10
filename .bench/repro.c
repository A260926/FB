#include <stdio.h>
#include <math.h>
#include "ta_libc.h"
int main(void){
  enum { N=4000 };
  static double h[N], l[N], up[N], dn[N], osc[N];
  int p=835, beg,nb, t, i;
  TA_Initialize();
  for(i=0;i<N;i++){ h[i]=5.0; l[i]=5.0; }
  TA_AROON(0,N-1,h,l,p,&beg,&nb,dn,up);
  TA_AROONOSC(0,N-1,h,l,p,&beg,&nb,osc);
  printf("beg %d nb %d  up[0]=%g up[1]=%g up[last]=%g osc[0]=%g osc[last]=%g\n", beg,nb, up[0],up[1],up[nb-1],osc[0],osc[nb-1]);
  for(t=p;t<N;t+=100) printf(" t=%d up=%g dn=%g osc=%g\n", t, up[t-p], dn[t-p], osc[t-p]);
  /* mixed periodic ties */
  for(i=0;i<N;i++){ double v = round(100.0 + (double)(i%3)); h[i]=v; l[i]=v; }
  TA_AROON(0,N-1,h,l,p,&beg,&nb,dn,up);
  printf("periodic ties: up[0]=%g up[last]=%g dn[0]=%g\n", up[0],up[nb-1],dn[0]);
  TA_Shutdown();
  return 0;
}
