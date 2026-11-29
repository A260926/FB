#include "tlsf.h"
#include <sanitizer/asan_interface.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do {++checks; assert(x);} while(0)
int main(void) {
    void *arena=malloc(262144); CHECK(arena);
    tlsf_t t=tlsf_create_with_pool(arena,262144); CHECK(t);
    unsigned char *p=tlsf_malloc(t,9), *hold=tlsf_malloc(t,128); CHECK(p&&hold);
    for(size_t i=0;i<9;i++)p[i]=(unsigned char)(17+i);
    for(size_t i=0;i<9;i++)CHECK(p[i]==17+i);
    int tail=__asan_address_is_poisoned(p+9);
    tlsf_free(t,p);
    int dead=__asan_address_is_poisoned(p);
    unsigned char *a=tlsf_memalign(t,64,33); CHECK(a&&((uintptr_t)a%64)==0);
    memset(a,0x63,33); unsigned char *b=tlsf_realloc(t,a,257);CHECK(b);
    for(size_t i=0;i<33;i++)CHECK(b[i]==0x63);
    CHECK(tlsf_check(t)==0&&tlsf_check_pool(tlsf_get_pool(t))==0);
    printf("TLSF_BASELINE bytes=9 alignment=64 preserved=33 tail_poison=%d freed_poison=%d\n",tail,dead);
    CHECK(tail==0&&dead==0);
    tlsf_free(t,b);tlsf_free(t,hold);tlsf_destroy(t);free(arena);
    printf("BASELINE_COMPLETE checks=%u\n",checks); return 0;
}
