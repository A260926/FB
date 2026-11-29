#ifndef TASK_FIXTURE_H
#define TASK_FIXTURE_H
#include <string.h>
#include "src/types.h"
#include "src/poly.h"
void ntru_set_optimized_impl(void);
void ntru_decrypt_poly(NtruIntPoly*,NtruEncPrivKey*,uint16_t,NtruIntPoly*);
static void fixture_input(NtruIntPoly* e){memset(e,0,sizeof(*e));e->N=11;for(unsigned i=0;i<11;i++)e->coeffs[i]=i;}
static void fixture_plain(NtruPrivPoly* p){memset(p,0,sizeof(*p));p->poly.tern.N=11;p->poly.tern.num_ones=2;p->poly.tern.num_neg_ones=1;p->poly.tern.ones[0]=1;p->poly.tern.ones[1]=7;p->poly.tern.neg_ones[0]=4;}
static void fixture_product(NtruPrivPoly* p){
 memset(p,0,sizeof(*p));p->prod_flag=1;p->poly.prod.N=11;
 NtruTernPoly* f[3]={&p->poly.prod.f1,&p->poly.prod.f2,&p->poly.prod.f3};
 for(unsigned i=0;i<3;i++){f[i]->N=11;f[i]->num_ones=1;f[i]->num_neg_ones=1;}
 f[0]->ones[0]=1;f[0]->neg_ones[0]=4;
 f[1]->num_ones=2;f[1]->ones[0]=0;f[1]->ones[1]=6;f[1]->neg_ones[0]=2;
 f[2]->ones[0]=3;f[2]->neg_ones[0]=8;
}
static const int16_t plain_expected[11]={7,2045,2046,2047,11,12,13,3,4,5,6};
static const int16_t product_expected[11]={8,2045,2045,2045,8,8,2045,2034,2045,2045,8};
static const int16_t decrypt_expected[11]={0,1,2,0,1,2,0,1,2,0,1};
#endif
