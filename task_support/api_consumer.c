#include "honggfuzz.h"
#include "libhfuzz/instrument.h"
#include "libhfuzz/cmpfeedback.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
extern feedback_t *globalCovFeedback, *localCovFeedback;
int main(void) {
    feedback_t *g=calloc(1,sizeof(*g)),*l=calloc(1,sizeof(*l));
    assert(g && l);
    globalCovFeedback=g;localCovFeedback=l;
    g->cmpProfileEnabled=l->cmpProfileEnabled=true;
    hfCmpInit(&g->cmpProfile);hfCmpInit(&l->cmpProfile);
    hfuzz_trace_cmp1(0x1234,0,15);
    assert(hfCmpHas(&l->cmpProfile,0x1234,1,4,4));
    assert(!hfCmpHas(&g->cmpProfile,0x1234,1,4,4));
    assert(hfCmpFeedbackMerge(g,l)==1);
    assert(hfCmpFeedbackMerge(g,l)==0);
    assert(hfCmpHas(&g->cmpProfile,0x1234,1,4,4));
    instrumentResetLocalCovFeedback();
    assert(l->cmpProfileEnabled && !hfCmpHas(&l->cmpProfile,0x1234,1,0,0));
    assert(!hfCmpOverflow(&l->cmpProfile));
    puts("API_CONSUMER runtime_merge_reset=ok");
    return 0;
}
