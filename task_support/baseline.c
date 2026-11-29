#include "mimalloc.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
int main(void) {
  mi_heap_t *h=mi_heap_new();assert(h);
  unsigned char *p=mi_heap_malloc(h,128);assert(p);
  memset(p,0x53,128);
  int exact=mi_heap_check_owned(h,p);
  int interior=mi_heap_check_owned(h,p+sizeof(void *));
  assert(exact && interior && mi_is_in_heap_region(p+sizeof(void *)));
  printf("MIMALLOC_BASELINE ownership exact=%d interior=%d bytes=128\n",exact,interior);
  unsigned char *a=mi_malloc_aligned_at(96,64,3);assert(a);
  assert((((uintptr_t)a+3)&63)==0);memset(a,0x27,96);
  for(size_t i=0;i<96;i++)assert(a[i]==0x27);
  printf("MIMALLOC_BASELINE aligned offset=3 alignment=64 bytes=96\n");
  mi_free(a);
  p=mi_heap_realloc(h,p,384);assert(p);
  for(size_t i=0;i<128;i++)assert(p[i]==0x53);
  mi_heap_delete(h);
  for(size_t i=0;i<128;i++)assert(p[i]==0x53);
  printf("MIMALLOC_BASELINE realloc preserved=128 delete_alive=1\n");
  mi_free(p);mi_collect(true);return 0;
}
