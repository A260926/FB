#include <assert.h>
#include <stdio.h>
long task_normal(void);
int main(void) { long n=task_normal(); assert(n==44); printf("BASELINE cross_frame_sum_struct=%ld\n",n); return 0; }
