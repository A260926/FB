#include "hashmap.h"
#include <stdio.h>
#include <stdint.h>
static int cmp(const void*a,const void*b,void*u){(void)u;int x=*(const int*)a,y=*(const int*)b;return (x>y)-(x<y);}
static uint64_t hash(const void*a,uint64_t x,uint64_t y){(void)a;(void)x;(void)y;return 0;}
int main(void){struct hashmap*m=hashmap_new(sizeof(int),16,0,0,hash,cmp,0,0);if(!m)return 1;if(!hashmap_set_flood_limit(m,32)||hashmap_flooded(m))return 2;int k=7;hashmap_set(m,&k);const int*p=hashmap_get(m,&k);if(!p||*p!=7||hashmap_count(m)!=1)return 3;hashmap_free(m);puts("CONTRACT_PROBE protected-normal=ok");return 0;}
