#include <stdio.h>
#include <stdlib.h>
#include "fixture.h"
#define REQUIRE(x) do{if(!(x)){fprintf(stderr,"baseline failed: %s\n",#x);exit(2);}}while(0)
int main(void){
 NtruIntPoly e,c,d;NtruPrivPoly t;NtruEncPrivKey priv;unsigned sum=0;
 ntru_set_optimized_impl();fixture_input(&e);fixture_plain(&t);
 REQUIRE(ntru_mult_priv(&t,&e,&c,2047));REQUIRE(c.N==11);
 for(unsigned i=0;i<11;i++){REQUIRE(c.coeffs[i]==plain_expected[i]);sum+=c.coeffs[i];}
 fixture_input(&e);fixture_product(&t);REQUIRE(ntru_mult_priv(&t,&e,&c,2047));REQUIRE(c.N==11);
 for(unsigned i=0;i<11;i++){REQUIRE(c.coeffs[i]==product_expected[i]);sum+=c.coeffs[i];}
 memset(&priv,0,sizeof(priv));fixture_plain(&priv.t);priv.q=2048;fixture_input(&e);
 ntru_decrypt_poly(&e,&priv,2048,&d);REQUIRE(d.N==11);
 for(unsigned i=0;i<11;i++){REQUIRE(d.coeffs[i]==decrypt_expected[i]);sum+=d.coeffs[i];}
 printf("BASELINE ternary=11 product=11 decrypt=11 checksum=%u\n",sum);
 return 0;
}
