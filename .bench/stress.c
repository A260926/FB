/* Randomized stress: random periods, history lengths, start indices, tape
 * shapes with heavy ties. Every output is compared to the per-window
 * newest-extremum definition.
 */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "ta_libc.h"

static unsigned long long rs = 0xABCDEF0123456789ULL;
static unsigned urand(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (unsigned)((rs >> 11) & 0xFFFFFFFFULL); }
static double nrand(void){ double u = ((double)urand()+1.0)/4294967297.0, v = ((double)urand())/4294967296.0; return sqrt(-2*log(u))*cos(6.283185307179586*v); }

static int failures = 0;
static double worst = 0.0;
static int cur_trial, cur_p, cur_kind;

static void chk(double got, double want, const char *what, int p, int t)
{
   double d = fabs(got - want);
   if( d > worst ) worst = d;
   if( !(d <= 1e-9) ){
      if( failures < 12 ) printf("FAIL trial=%d kind=%d %s p=%d bar=%d got %.17g want %.17g\n", cur_trial, cur_kind, what, p, t, got, want);
      failures++;
   }
}

static int ref_hi(const double *h, int t, int p){ int i, k=t; for(i=t-1;i>=t-p;i--) if(h[i] > h[k]) k=i; return k; }
static int ref_lo(const double *l, int t, int p){ int i, k=t; for(i=t-1;i>=t-p;i--) if(l[i] < l[k]) k=i; return k; }
static double ref_up(const double *h, int t, int p){ return (100.0/p)*(p-(t-ref_hi(h,t,p))); }
static double ref_dn(const double *l, int t, int p){ return (100.0/p)*(p-(t-ref_lo(l,t,p))); }
static double ref_osc(const double *h, const double *l, int t, int p){ return (100.0/p)*(double)(ref_hi(h,t,p)-ref_lo(l,t,p)); }

int main(void)
{
   enum { N = 4000 };
   double *h = malloc(N*sizeof(double)), *l = malloc(N*sizeof(double));
   double *up = malloc(N*sizeof(double)), *dn = malloc(N*sizeof(double)), *osc = malloc(N*sizeof(double));
   int trial;

   TA_Initialize();
   for(trial=0; trial<240; trial++)
   {
      int p = 2 + (int)(urand() % 900);
      int kind = (int)(urand() % 5);
      int i, t;
      cur_trial = trial; cur_p = p; cur_kind = kind;

      for(i=0;i<N;i++)
      {
         if(kind==0){ h[i]=round(100.0+40.0*nrand()); l[i]=round(100.0+40.0*nrand()); if(h[i]<l[i]){ double z=h[i];h[i]=l[i];l[i]=z; } }
         else if(kind==1){ h[i]=5.0; l[i]=5.0; }
         else if(kind==2){ double v=round(100.0+(double)(i%3)); h[i]=v; l[i]=v; }
         else if(kind==3){ double v=round(100.0+30.0*sin(i*0.05)); h[i]=v; l[i]=round(v-1.0-((i%2)?1.0:0.0)); }
         else { h[i]=round(100.0+20.0*nrand()); l[i]=h[i]-((i%4)?1.0:0.0); }
      }

      /* Batch full range. */
      {
         int beg,nb;
         TA_AROON(0,N-1,h,l,p,&beg,&nb,dn,up);
         TA_AROONOSC(0,N-1,h,l,p,&beg,&nb,osc);
         if(beg!=p||nb!=N-p){ printf("FAIL p=%d batch beg/nb %d/%d\n",p,beg,nb); failures++; }
         for(t=p;t<N;t++){ chk(up[t-p],ref_up(h,t,p),"up",p,t); chk(dn[t-p],ref_dn(l,t,p),"dn",p,t); chk(osc[t-p],ref_osc(h,l,t,p),"osc",p,t); }
      }
      /* Random partial range. */
      {
         int s = (int)(urand() % (unsigned)N), e = s + (int)(urand() % (unsigned)(N-s)), beg,nb;
         if(s < p) s = p;
         if(e < s) e = s;
         TA_AROON(s,e,h,l,p,&beg,&nb,dn,up);
         TA_AROONOSC(s,e,h,l,p,&beg,&nb,osc);
         if((s<=e && e>=p)) {
            if(beg!=s||nb!=e-s+1){ printf("FAIL p=%d partial [%d,%d] beg/nb %d/%d\n",p,s,e,beg,nb); failures++; }
            for(t=s;t<=e;t++){ chk(up[t-s],ref_up(h,t,p),"pup",p,t); chk(dn[t-s],ref_dn(l,t,p),"pdn",p,t); chk(osc[t-s],ref_osc(h,l,t,p),"posc",p,t); }
         }
      }
      /* OpenAndFill with random warm length then stream to the end. */
      {
         int warm = p + 1 + (int)(urand() % (unsigned)(N-p-1)), beg,nb;
         TA_AROON_Stream *st; TA_AROONOSC_Stream *so; double d,u,x;
         TA_AROON_OpenAndFill(&st,h,l,warm,p,&beg,&nb,dn,up);
         TA_AROONOSC_OpenAndFill(&so,h,l,warm,p,&beg,&nb,osc);
         if(beg!=p||nb!=warm-p){ printf("FAIL p=%d OpenAndFill beg/nb %d/%d\n",p,beg,nb); failures++; }
         for(t=p;t<warm;t++){ chk(up[t-p],ref_up(h,t,p),"fup",p,t); chk(dn[t-p],ref_dn(l,t,p),"fdn",p,t); chk(osc[t-p],ref_osc(h,l,t,p),"fosc",p,t); }
         for(t=warm;t<N;t++){
            /* Peek must agree and leave state alone; Update must agree. */
            TA_AROON_Peek(st,h[t],l[t],&d,&u); chk(u,ref_up(h,t,p),"pkup",p,t); chk(d,ref_dn(l,t,p),"pkdn",p,t);
            TA_AROONOSC_Peek(so,h[t],l[t],&x); chk(x,ref_osc(h,l,t,p),"pkosc",p,t);
            if(t==warm){ TA_AROON_Value(st,&d,&u); chk(u,ref_up(h,warm-1,p),"valup",p,warm-1); TA_AROONOSC_Value(so,&x); chk(x,ref_osc(h,l,warm-1,p),"valosc",p,warm-1); }
            TA_AROON_Update(st,h[t],l[t],&d,&u); TA_AROONOSC_Update(so,h[t],l[t],&x);
            chk(u,ref_up(h,t,p),"sup",p,t); chk(d,ref_dn(l,t,p),"sdn",p,t); chk(x,ref_osc(h,l,t,p),"sosc",p,t);
            /* occasional clone-and-continue-one-bar check */
            if((urand()%97)==0 && t+1<N){
               TA_AROON_Stream *cs; TA_AROONOSC_Stream *co; double cd,cu,cx;
               TA_AROON_Clone(st,&cs); TA_AROONOSC_Clone(so,&co);
               TA_AROON_Peek(cs,h[t+1],l[t+1],&cd,&cu); chk(cu,ref_up(h,t+1,p),"clkup",p,t+1); chk(cd,ref_dn(l,t+1,p),"clkdn",p,t+1);
               TA_AROON_Update(cs,h[t+1],l[t+1],&cd,&cu); chk(cu,ref_up(h,t+1,p),"clup",p,t+1);
               TA_AROONOSC_Update(co,h[t+1],l[t+1],&cx); chk(cx,ref_osc(h,l,t+1,p),"closc",p,t+1);
               TA_AROON_Close(cs); TA_AROONOSC_Close(co);
            }
         }
         TA_AROON_Close(st); TA_AROONOSC_Close(so);
      }
      /* Open on a prefix (sink path), then stream the rest. */
      {
         int t0 = p + (int)(urand() % (unsigned)(N-p)), beg2,nb2;
         TA_AROON_Stream *st; TA_AROONOSC_Stream *so; double d,u,x;
         TA_AROON_Open(&st,h,l,t0,p,&d,&u);
         TA_AROONOSC_Open(&so,h,l,t0,p,&x);
         TA_AROON_OutRange(st,&beg2,&nb2);
         if(beg2!=p||nb2!=t0-p){ printf("FAIL p=%d Open prefix range %d/%d want %d/%d\n",p,beg2,nb2,p,t0-p); failures++; }
         TA_AROONOSC_OutRange(so,&beg2,&nb2);
         if(beg2!=p||nb2!=t0-p){ printf("FAIL p=%d OSC Open prefix range %d/%d\n",p,beg2,nb2); failures++; }
         chk(u,ref_up(h,t0-1,p),"ou",p,t0-1); chk(d,ref_dn(l,t0-1,p),"od",p,t0-1); chk(x,ref_osc(h,l,t0-1,p),"ox",p,t0-1);
         for(t=t0;t<N;t++){ TA_AROON_Update(st,h[t],l[t],&d,&u); TA_AROONOSC_Update(so,h[t],l[t],&x);
            chk(u,ref_up(h,t,p),"oup",p,t); chk(d,ref_dn(l,t,p),"odp",p,t); chk(x,ref_osc(h,l,t,p),"oxp",p,t); }
         TA_AROON_Close(st); TA_AROONOSC_Close(so);
      }
   }
   TA_Shutdown();
   printf("worst |diff| = %.3g, failures = %d\n", worst, failures);
   free(h); free(l); free(up); free(dn); free(osc);
   return failures!=0;
}
