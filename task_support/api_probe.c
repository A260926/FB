#include "regressions/ck_hp/explore.h"
#include <assert.h>
#include <stdio.h>
extern int LLVMFuzzerTestOneInput(const uint8_t *, size_t);
int main(void) {
  hc_config c={1,1,0,HC_CORRECT,32,100000};
  hc_report r,again;
  assert(hc_explore(&c,&r)==HC_CLEAN && r.prefixes>0 && r.states>0 && r.terminals>0 && r.complete);
  c.mode=HC_SKIP_RECHECK;
  assert(hc_explore(&c,&r)==HC_VIOLATION && r.witness_len>0 && r.witness_len<=32);
  assert(hc_replay(&c,r.witness,r.witness_len,&again)==HC_VIOLATION);
  assert(again.violation==r.violation && again.slot==r.slot && again.expected_generation==r.expected_generation && again.actual_generation==r.actual_generation);
  const uint8_t plan[]={0,0,0,0,0,0};
  assert(LLVMFuzzerTestOneInput(plan,sizeof plan)==0);
  puts("HP_EXPLORE_API_OK");return 0;
}
