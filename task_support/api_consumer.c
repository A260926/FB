#include <stdio.h>
#include "fixture.h"
#include "src/ctpoly.h"
static void event(void* p,uint32_t site,uint32_t region,size_t index,enum NtruCtOp op){(void)site;(void)region;(void)index;(void)op;++*(unsigned long*)p;}
int main(void){
 NtruPrivPoly p;NtruIntPoly e,c,before;NtruEncPrivKey k;unsigned long events=0;
 NtruCtObserver o={event,&events};fixture_input(&e);before=e;fixture_plain(&p);ntru_set_optimized_impl();
 if(!ntru_mult_priv_ct(&p,&e,&c,2047,&o)||c.N!=11||memcmp(&e,&before,sizeof(e)))return 2;
 for(unsigned i=0;i<11;i++)if(c.coeffs[i]!=plain_expected[i])return 3;
 if(!events)return 4;
 memset(&k,0,sizeof(k));k.t=p;k.q=2048;
 if(!ntru_decrypt_poly_ct(&e,&k,2048,&c,&o)||c.N!=11)return 5;
 for(unsigned i=0;i<11;i++)if(c.coeffs[i]!=decrypt_expected[i])return 6;
 printf("CTPOLY_API coefficients=11 decrypt=11 observed=yes\n");return 0;
}
