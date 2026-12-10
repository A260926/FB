/* Conformance check for AROON / AROONOSC against a per-window definition.
 * Reference rule: within window [t-period, t], the extremum index is the
 * NEWEST bar attaining it; AroonUp/Down = 100*(period - (t - idx))/period,
 * AroonOsc = AroonUp - AroonDown (computed as the index difference).
 */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "ta_libc.h"

static unsigned long long rs = 0x123456789ABCDEFULL;
static double urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (double)(rs >> 11) * (1.0/9007199254740992.0); }
static double nrand(void){ double u=urand(), v=urand(); if(u<1e-300)u=1e-300; return sqrt(-2*log(u))*cos(6.283185307179586*v); }

static int failures = 0;
static double worst = 0.0;

static void chk(double got, double want, const char *what, int t)
{
   double d = fabs(got - want);
   if( d > worst ) worst = d;
   if( !(d <= 1e-9) )
   {
      if( failures < 20 )
         printf("FAIL %s bar %d got %.17g want %.17g diff %.3g (%s)\n", what, t, got, want, d, __FILE__);
      failures++;
   }
}

/* Newest-extremum reference. */
static int ref_hi(const double *h, int t, int p){ int i, k=t; for(i=t-1;i>=t-p;i--) if(h[i] > h[k]) k=i; return k; }
static int ref_lo(const double *l, int t, int p){ int i, k=t; for(i=t-1;i>=t-p;i--) if(l[i] < l[k]) k=i; return k; }
static double ref_up(const double *h, int t, int p){ return (100.0/p) * (p - (t - ref_hi(h,t,p))); }
static double ref_dn(const double *l, int t, int p){ return (100.0/p) * (p - (t - ref_lo(l,t,p))); }
static double ref_osc(const double *h, const double *l, int t, int p){ return (100.0/p) * (double)(ref_hi(h,t,p) - ref_lo(l,t,p)); }

/* random tape on a 1-cent grid: lots of ties, mixed trends, flat runs */
static void tape(double *h, double *l, int n, double px, double tick, double vol)
{
   int i, mode = 0;
   for(i=0;i<n;i++)
   {
      if( i % 250 == 0 ) mode = (int)(urand()*3.0);
      if( mode == 0 ) px += vol*nrand();
      else if( mode == 1 ) px += fabs(vol)*0.3;   /* up run */
      else if( mode == 2 ) px -= fabs(vol)*0.3;   /* down run */
      if( px < 100*tick ) px = 100*tick;
      h[i] = round(px/tick)*tick + round(fabs(vol*nrand())/tick)*tick;
      l[i] = round(px/tick)*tick - round(fabs(vol*nrand())/tick)*tick;
   }
}

/* flat/degenerate tapes: every bar identical, or ties everywhere */
static void tape_flat(double *h, double *l, int n, double v){ int i; for(i=0;i<n;i++){ h[i]=v; l[i]=v; } }
static void tape_saw(double *h, double *l, int n, double tick)
{
   int i;
   for(i=0;i<n;i++)
   {
      h[i] = round(50.0 + 3.0*sin(i*0.3));
      l[i] = round(44.0 + 3.0*sin(i*0.3 + 0.9));
   }
}

static void test_batch(const double *h, const double *l, int n, int p, const char *tag)
{
   double *up = malloc(n*sizeof(double)), *dn = malloc(n*sizeof(double)), *osc = malloc(n*sizeof(double));
   int beg=0, nb=0, t, i;

   memset(up, 0xAA, n*sizeof(double)); memset(dn, 0xAA, n*sizeof(double)); memset(osc, 0xAA, n*sizeof(double));
   if( TA_AROON(0, n-1, h, l, p, &beg, &nb, dn, up) != TA_SUCCESS ){ printf("FAIL %s TA_AROON rc\n", tag); failures++; return; }
   if( beg != p || nb != n-p ){ printf("FAIL %s TA_AROON beg/nb %d/%d\n", tag, beg, nb); failures++; }
   for(t=p;t<n;t++){
      if(fabs(up[t-p]-ref_up(h,t,p))>1e-9){ int k; printf("WIN t=%d got %.17g want %.17g\n",t,up[t-p],ref_up(h,t,p)); for(k=t-p;k<=t;k++) printf("  [%d h=%.17g l=%.17g]\n",k,h[k],l[k]); }
      chk(up[t-p], ref_up(h,t,p), tag, t);
      chk(dn[t-p], ref_dn(l,t,p), tag, t);
   }
   if( TA_AROONOSC(0, n-1, h, l, p, &beg, &nb, osc) != TA_SUCCESS ){ printf("FAIL %s TA_AROONOSC rc\n", tag); failures++; return; }
   if( beg != p || nb != n-p ){ printf("FAIL %s TA_AROONOSC beg/nb %d/%d\n", tag, beg, nb); failures++; }
   for(t=p;t<n;t++) chk(osc[t-p], ref_osc(h,l,t,p), tag, t);

   /* Partial segment: outputs must be the same definition at those bars. */
   {
      int s = p + (n-p)/3;
      double *pup = malloc(n*sizeof(double)), *pdn = malloc(n*sizeof(double)), *posc = malloc(n*sizeof(double));
      TA_AROON(s, n-1, h, l, p, &beg, &nb, pdn, pup);
      if( beg != s || nb != n-s ){ printf("FAIL %s partial AROON beg/nb %d/%d\n", tag, beg, nb); failures++; }
      TA_AROONOSC(s, n-1, h, l, p, &beg, &nb, posc);
      if( beg != s || nb != n-s ){ printf("FAIL %s partial OSC beg/nb %d/%d\n", tag, beg, nb); failures++; }
      for(i=0;i<n-s;i++){
         chk(pup[i], ref_up(h,s+i,p), tag, s+i);
         chk(pdn[i], ref_dn(l,s+i,p), tag, s+i);
         chk(posc[i], ref_osc(h,l,s+i,p), tag, s+i);
      }
      free(pup); free(pdn); free(posc);
   }

   /* Single precision input: same definition on the rounded-to-float values. */
   {
      float *fh = malloc(n*sizeof(float)), *fl = malloc(n*sizeof(float));
      double *fup = malloc(n*sizeof(double)), *fdn = malloc(n*sizeof(double)), *fosc = malloc(n*sizeof(double));
      for(i=0;i<n;i++){ fh[i]=(float)h[i]; fl[i]=(float)l[i]; }
      TA_S_AROON(0, n-1, fh, fl, p, &beg, &nb, fdn, fup);
      TA_S_AROONOSC(0, n-1, fh, fl, p, &beg, &nb, fosc);
      for(t=p;t<n;t++){
         int hi = ref_hi(h,t,p), lo = ref_lo(l,t,p);
         /* reference on float-rounded values */
         int k;
         hi = t; for(k=t-1;k>=t-p;k--) if((double)fh[k] > (double)fh[hi]) hi=k;
         lo = t; for(k=t-1;k>=t-p;k--) if((double)fl[k] < (double)fl[lo]) lo=k;
         chk(fup[t-p], (100.0/p)*(p-(t-hi)), tag, t);
         chk(fdn[t-p], (100.0/p)*(p-(t-lo)), tag, t);
         chk(fosc[t-p], (100.0/p)*(double)(hi-lo), tag, t);
      }
      free(fh); free(fl); free(fup); free(fdn); free(fosc);
   }
   free(up); free(dn); free(osc);
}

/* OpenAndFill: the fill must equal the batch series; updates must match too. */
static void test_openfill(const double *h, const double *l, int n, int p, const char *tag)
{
   TA_AROON_Stream *st; TA_AROONOSC_Stream *so;
   double *up = malloc(n*sizeof(double)), *dn = malloc(n*sizeof(double)), *osc = malloc(n*sizeof(double));
   double d,u,x; int beg=0,nb=0,warm = p*3, t;

   if( TA_AROON_OpenAndFill(&st, h, l, warm, p, &beg, &nb, dn, up) != TA_SUCCESS ) { printf("FAIL %s OpenAndFill rc\n", tag); failures++; return; }
   if( TA_AROONOSC_OpenAndFill(&so, h, l, warm, p, &beg, &nb, osc) != TA_SUCCESS ) { printf("FAIL %s OSC OpenAndFill rc\n", tag); failures++; return; }
   if( beg != p || nb != warm-p ){ printf("FAIL %s OpenAndFill beg/nb %d/%d\n", tag, beg, nb); failures++; }
   for(t=p;t<warm;t++){
      chk(up[t-p], ref_up(h,t,p), tag, t);
      chk(dn[t-p], ref_dn(l,t,p), tag, t);
      chk(osc[t-p], ref_osc(h,l,t,p), tag, t);
   }
   for(t=warm;t<n;t++){
      TA_AROON_Update(st, h[t], l[t], &d, &u);
      TA_AROONOSC_Update(so, h[t], l[t], &x);
      chk(u, ref_up(h,t,p), tag, t);
      chk(d, ref_dn(h?l:l,t,p), tag, t);
      chk(x, ref_osc(h,l,t,p), tag, t);
   }
   TA_AROON_Value(st, &d, &u);
   chk(u, ref_up(h,n-1,p), tag, n-1);
   chk(d, ref_dn(l,n-1,p), tag, n-1);
   TA_AROONOSC_Value(so, &x);
   chk(x, ref_osc(h,l,n-1,p), tag, n-1);
   TA_AROON_Close(st); TA_AROONOSC_Close(so);
   free(up); free(dn); free(osc);
}

/* Open on history (no fill): value must be the last bar's definition; then
 * updates must match. Peek must equal the next Update and commit nothing. */
static void test_open_update_peek_clone(const double *h, const double *l, int n, int p, const char *tag)
{
   TA_AROON_Stream *st; TA_AROONOSC_Stream *so;
   double d,u,x; int t, t0 = p*2;

   if( TA_AROON_Open(&st, h, l, t0, p, &d, &u) != TA_SUCCESS ){ printf("FAIL %s Open rc\n", tag); failures++; return; }
   if( TA_AROONOSC_Open(&so, h, l, t0, p, &x) != TA_SUCCESS ){ printf("FAIL %s OSC Open rc\n", tag); failures++; return; }
   chk(u, ref_up(h,t0-1,p), tag, t0-1);
   chk(d, ref_dn(l,t0-1,p), tag, t0-1);
   chk(x, ref_osc(h,l,t0-1,p), tag, t0-1);
   for(t=t0;t<n;t++)
   {
      double vu,vd,vx; int bx,bn;
      /* Peek the bar, then reject a peek that would change state. */
      TA_AROON_Peek(st, h[t], l[t], &vd, &vu);
      TA_AROONOSC_Peek(so, h[t], l[t], &vx);
      chk(vu, ref_up(h,t,p), tag, t);
      chk(vd, ref_dn(l,t,p), tag, t);
      chk(vx, ref_osc(h,l,t,p), tag, t);
      TA_AROON_Value(st, &vd, &vu); chk(vu, ref_up(h,t-1,p), tag, t-1);
      TA_AROONOSC_Value(so, &vx);  chk(vx, ref_osc(h,l,t-1,p), tag, t-1);
      TA_AROON_OutRange(st, &bx, &bn); if( bx+bn != t ){ printf("FAIL %s peek changed range\n", tag); failures++; }
      TA_AROONOSC_OutRange(so, &bx, &bn); if( bx+bn != t ){ printf("FAIL %s osc peek changed range\n", tag); failures++; }

      TA_AROON_Update(st, h[t], l[t], &d, &u);
      TA_AROONOSC_Update(so, h[t], l[t], &x);
      chk(u, ref_up(h,t,p), tag, t);
      chk(d, ref_dn(l,t,p), tag, t);
      chk(x, ref_osc(h,l,t,p), tag, t);

      /* At a few points, fork and walk the fork independently. */
      if( t % 37 == 0 && t+1 < n )
      {
         TA_AROON_Stream *cs; TA_AROONOSC_Stream *co;
         double cd,cu,cx; int k;
         if( TA_AROON_Clone(st, &cs) != TA_SUCCESS || TA_AROONOSC_Clone(so, &co) != TA_SUCCESS )
         { printf("FAIL %s clone rc\n", tag); failures++; break; }
         for(k=t+1;k<n;k++){
            TA_AROON_Update(cs, h[k], l[k], &cd, &cu);
            TA_AROONOSC_Update(co, h[k], l[k], &cx);
            chk(cu, ref_up(h,k,p), tag, k);
            chk(cd, ref_dn(l,k,p), tag, k);
            chk(cx, ref_osc(h,l,k,p), tag, k);
         }
         TA_AROON_Close(cs); TA_AROONOSC_Close(co);
         /* the original keeps going below; break out to avoid O(n^2) */
         break;
      }
   }
   TA_AROON_Close(st); TA_AROONOSC_Close(so);
}

int main(int argc, char **argv)
{
   int p, i;
   enum { N = 2200 };
   double h[N], l[N];
   int periods[8] = { 2, 3, 5, 14, 25, 97, 250, 640 };
   int np = (int)(sizeof(periods)/sizeof(periods[0]));

   TA_Initialize();
   for(i=0;i<1;i++)
   {
      char tag[64];
      p = periods[i];
      /* grid tape with ties and mixed regimes */
      tape(h,l,N,(double)(1000 + i*17),0.01,0.03);
      sprintf(tag,"grid p=%d",p); test_batch(h,l,N,p,tag); test_openfill(h,l,N,p,tag); test_open_update_peek_clone(h,l,N,p,tag);
      /* saw tape: many equal highs/lows */
      tape_saw(h,l,N,0.01);
      sprintf(tag,"saw p=%d",p); test_batch(h,l,N,p,tag); test_openfill(h,l,N,p,tag); test_open_update_peek_clone(h,l,N,p,tag);
      /* constant tape: every bar ties */
      tape_flat(h,l,N,1234.0);
      sprintf(tag,"flat p=%d",p); test_batch(h,l,N,p,tag); test_openfill(h,l,N,p,tag); test_open_update_peek_clone(h,l,N,p,tag);
   }
   TA_Shutdown();
   printf("worst |diff| = %.3g, failures = %d\n", worst, failures);
   return failures != 0;
}
