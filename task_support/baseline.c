#include "honggfuzz.h"
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
extern feedback_t *globalCovFeedback;
extern __thread uintptr_t hfuzz_prev_cmp_pc;
extern void __sanitizer_cov_trace_cmp1(uint8_t,uint8_t);
__attribute__((noinline)) static void feed(uint8_t a,uint8_t b) {
    hfuzz_prev_cmp_pc=0;
    __sanitizer_cov_trace_cmp1(a,b);
    __asm__ __volatile__("" ::: "memory");
}
int main(void) {
    uint64_t start=globalCovFeedback->pidNewCmp[0].val;
    feed(0,15);
    uint64_t first=globalCovFeedback->pidNewCmp[0].val-start;
    feed(0,3);
    uint64_t second=globalCovFeedback->pidNewCmp[0].val-start-first;
    feed(0,3);
    uint64_t repeat=globalCovFeedback->pidNewCmp[0].val-start-first-second;
    assert(first==4 && second==2 && repeat==0);
    printf("BASELINE scalar_first=%llu scalar_improvement=%llu replay=%llu\n",(unsigned long long)first,(unsigned long long)second,(unsigned long long)repeat);
    return 0;
}
