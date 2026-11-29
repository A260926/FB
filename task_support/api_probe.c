#include "tommath.h"
#include <stdio.h>
int main(void){
 mp_int p,z;mp_sqrtmod_ct_ctx*ctx=NULL;unsigned char in[2]={0,4},out[2]={255,255};unsigned valid=99;
 if(mp_init_multi(&p,&z,NULL)!=MP_OKAY)return 1;mp_set_u32(&p,17);mp_set_u32(&z,3);
 if(mp_sqrtmod_ct_create(&p,&z,2,&ctx)!=MP_OKAY)return 2;
 if(mp_sqrtmod_ct_run(ctx,in,2,out,&valid)!=MP_OKAY||valid!=1||out[0]||out[1]!=2)return 3;
 in[1]=3;if(mp_sqrtmod_ct_run(ctx,in,2,out,&valid)!=MP_OKAY||valid!=0||out[0]||out[1])return 4;
 mp_sqrtmod_ct_destroy(ctx);mp_clear_multi(&p,&z,NULL);
 puts("SQRT_CT_API_CONSUMER p=17 root=2 nonresidue_mask=0");return 0;
}
