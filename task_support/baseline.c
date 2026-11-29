#include "tommath.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
int main(void){mp_int a,b,r;assert(mp_init_multi(&a,&b,&r,NULL)==MP_OKAY);
 mp_set_i64(&a,1073741825);mp_set_i32(&b,3);assert(mp_add(&a,&b,&a)==MP_OKAY);assert(mp_get_i64(&a)==1073741828);
 printf("BASELINE alias_add=1073741828 digit_bits=%d\n",MP_DIGIT_BIT);
 int64_t x=-((INT64_C(1)<<61)+3);mp_set_i64(&a,x);mp_set_i32(&b,7);
 assert(mp_div(&a,&b,&a,&r)==MP_OKAY);assert(mp_get_i64(&a)==x/7 && mp_get_i64(&r)==x%7);
 printf("BASELINE alias_div_q=%lld remainder=%lld\n",(long long)mp_get_i64(&a),(long long)mp_get_i64(&r));
 mp_set_i32(&a,-123);mp_set_i32(&b,456);assert(mp_mul(&a,&b,&b)==MP_OKAY);assert(mp_get_i64(&b)==-56088);puts("BASELINE alias_mul=-56088");mp_clear_multi(&a,&b,&r,NULL);return 0;}
