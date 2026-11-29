#include "mimalloc.h"
#include <assert.h>
#include <stdio.h>
extern mi_checked_free_result_t mi_free_checked_impl(uintptr_t);
extern int task_example_main(void);
static unsigned freed, rejected;
mi_checked_free_result_t mi_free_checked(uintptr_t address) {
  mi_checked_free_result_t r=mi_free_checked_impl(address);
  if(r==MI_CHECKED_FREED)++freed;
  if(r==MI_CHECKED_REJECTED)++rejected;
  return r;
}
int main(void) {
  int r=task_example_main();assert(r==0);
  assert(freed>0 && rejected>0);
  puts("CHECKED_FREE_EXAMPLE_CALLS_OK");return 0;
}
