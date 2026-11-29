#include "mimalloc.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
int main(void) {
  assert(mi_free_checked(0)==MI_CHECKED_NULL);
  unsigned char *p=mi_malloc(96);assert(p);p[0]=71;p[95]=17;
#if MI_CHECKED_FREE
  assert(mi_free_checked((uintptr_t)p+sizeof(void *))==MI_CHECKED_REJECTED);
  assert(p[0]==71 && p[95]==17);
  uintptr_t address=(uintptr_t)p;
  assert(mi_free_checked(address)==MI_CHECKED_FREED);
  assert(mi_free_checked(address)==MI_CHECKED_REJECTED);
  assert(mi_free_checked(UINTPTR_MAX)==MI_CHECKED_REJECTED);
  puts("CHECKED_FREE_API_ON_OK");
#else
  assert(mi_free_checked((uintptr_t)p)==MI_CHECKED_DISABLED);
  assert(p[0]==71 && p[95]==17);
  mi_free(p);puts("CHECKED_FREE_API_OFF_OK");
#endif
  return 0;
}
