#include "tommath.h"
#include <stdio.h>
#define CHECK(x) do { if(!(x)){fprintf(stderr,"baseline line=%d %s\n",__LINE__,#x);return 1;} }while(0)
int main(void){
 mp_int n,p,r,tmp;CHECK(mp_init_multi(&n,&p,&r,&tmp,NULL)==MP_OKAY);
 const unsigned primes[]={17,65537,23};unsigned count=0;
 for(size_t i=0;i<3;i++){
  const unsigned values[]={0,1,4,9,81};mp_set_u32(&p,primes[i]);
  for(size_t j=0;j<5;j++){
   unsigned x=values[j]%primes[i];mp_set_u32(&n,x);
   CHECK(mp_sqrtmod_prime(&n,&p,&r)==MP_OKAY);CHECK(mp_sqrmod(&r,&p,&tmp)==MP_OKAY);CHECK(mp_cmp(&n,&tmp)==MP_EQ);
   printf("sqrt p=%u n=%u square_verified=1 root=%u\n",primes[i],x,mp_get_u32(&r));count++;
  }
 }
 mp_set_u32(&p,17);mp_set_u32(&n,3);CHECK(mp_sqrtmod_prime(&n,&p,&r)==MP_VAL);
 mp_set_u32(&n,4);CHECK(mp_sqrtmod_prime(&n,&p,&r)==MP_OKAY);CHECK(mp_sqrmod(&r,&p,&tmp)==MP_OKAY&&mp_cmp(&n,&tmp)==MP_EQ);
 printf("BASELINE_COMPLETE residues=%u nonresidue_rejected=1 reuse=1 digit=%d\n",count,MP_DIGIT_BIT);
 mp_clear_multi(&n,&p,&r,&tmp,NULL);return 0;
}
