/* Compiler feasibility counter only: no regions, write policies or diagnostics. */
#include <stdint.h>
#include <stddef.h>
static unsigned long long stores, pcs;
void qa_reset(void) { stores = pcs = 0; }
void qa_counts(unsigned long long *s, unsigned long long *p) { *s=stores; *p=pcs; }
#define HOOK(N,T) void __sanitizer_cov_store##N(T *p) { (void)p; stores++; }
HOOK(1,uint8_t)
HOOK(2,uint16_t)
HOOK(4,uint32_t)
HOOK(8,uint64_t)
HOOK(16,__uint128_t)
void __sanitizer_cov_trace_pc_guard(uint32_t *g) { if (*g) pcs++; }
void __sanitizer_cov_trace_pc_guard_init(uint32_t *a,uint32_t *b) {
 static uint32_t next;
 if(a==b||*a)return;
 while(a!=b)*a++=++next;
}
