#include "runtime/stack_guard.h"
#include <assert.h>
#include <stdio.h>
int task_guard_probe(void);
int main(void) {
 unsigned long before=chibi_stack_guard_checks();
 assert(task_guard_probe()==42);
 unsigned long after=chibi_stack_guard_checks();
 assert(after>before);
 assert(chibi_stack_guard_active_frames()==0);
 printf("API_PROBE instrumented=42 checks=%lu frames=0\n",after-before);
 return 0;
}
