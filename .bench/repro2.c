#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "ta_libc.h"

static unsigned long long rs = 0xABCDEF0123456789ULL;
static unsigned urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (unsigned)(rs >> 11); }
static double nrand(void){ double u=(double)urand()*(1.0/2097152.0), v=(double)urand()*(1.0/2097152.0); if(u<1e-300)u=1e-300; return sqrt(-2*log(u))*cos(6.283185307179586*v); }

int main(void){
  enum { N=4000 };
  static double h[N], l[N], up[N], dn[N];
  int p=2+(int)(urand()%900), kind=(int)(urand()%5), i, t, beg, nb;
  TA_Initialize();
  printf("p=%d kind=%d\n", p, kind);
  for(i=0;i<N;i++){
     h[i]=round(100.0+40.0*nrand()); l[i]=round(100.0+40.0*nrand());
     if(h[i]<l[i]){ double z=h[i];h[i]=l[i];l[i]=z; }
  }
  printf("h[835]=%g l[835]=%g h[0]=%g\n", h[835], l[835], h[0]);
  /* reference newest extremum over [835-835, 835] */
  { int k=t=835; for(i=834;i>=0;i--) if(h[i]>h[k]) k=i; printf("ref hi idx=%d val=%g\n", k, h[k]); }
  TA_AROON(0,N-1,h,l,p,&beg,&nb,dn,up);
  printf("beg=%d nb=%d up[0]=%g dn[0]=%g should up=%g dn=%g\n", beg,nb,up[0],dn[0], (100.0/p)*(p-0), (100.0/p)*(p-0));
  for(t=835;t<845;t++) printf(" bar %d up=%g dn=%g\n", t, up[t-p], dn[t-p]);

  /* simpler: plateau-free random doubles */
  for(i=0;i<N;i++){ h[i]=100.0 + i*0.001 + nrand()*0.0001; l[i]=h[i]-1.0; }
  TA_AROON(0,N-1,h,l,p,&beg,&nb,dn,up);
  printf("monotone-ish: up[0]=%g dn[0]=%g up[last]=%g\n", up[0], dn[0], up[nb-1]);
  TA_Shutdown();
  return 0;
}
