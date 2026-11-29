#include "hashmap.h"
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
struct item { int key, value; };
static size_t comparisons;
static int cmp(const void *a,const void *b,void *u){(void)u; comparisons++;int x=((const struct item*)a)->key,y=((const struct item*)b)->key;return (x>y)-(x<y);}
static uint64_t hash(const void *a,uint64_t x,uint64_t y){(void)x;(void)y;return (uint64_t)((const struct item*)a)->key*UINT64_C(11400714819323198485);}
static uint64_t flood(const void*a,uint64_t x,uint64_t y){(void)a;(void)x;(void)y;return 0;}
int main(void){
 struct hashmap*m=hashmap_new(sizeof(struct item),1024,0,0,hash,cmp,0,0);assert(m);
 for(int i=0;i<128;i++){struct item v={i,i*3};assert(!hashmap_set(m,&v));assert(!hashmap_oom(m));}
 struct item k={17,0};const struct item*r=hashmap_get(m,&k);assert(r&&r->value==51);
 struct item replacement={17,91};r=hashmap_set(m,&replacement);assert(r&&r->value==51);r=hashmap_delete(m,&k);assert(r&&r->value==91);assert(!hashmap_get(m,&k));assert(hashmap_count(m)==127);hashmap_free(m);
 puts("normal=ok count=127 replacement=51 delete=91");
 m=hashmap_new(sizeof(struct item),1024,0,0,flood,cmp,0,0);assert(m);
 for(int i=0;i<512;i++){struct item v={i,i};assert(!hashmap_set(m,&v));assert(!hashmap_oom(m));}
 k.key=999;comparisons=0;assert(!hashmap_get(m,&k));assert(comparisons==512);
 printf("gap=unbounded-collision-scan miss_comparisons=%zu count=%zu\n",comparisons,hashmap_count(m));
 k.key=300;r=hashmap_delete(m,&k);assert(r&&r->value==300);assert(hashmap_count(m)==511);k.key=511;r=hashmap_get(m,&k);assert(r&&r->value==511);hashmap_clear(m,1);assert(hashmap_count(m)==0);hashmap_free(m);puts("collision-normal-values=ok clear=ok");return 0;
}
