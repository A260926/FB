#include "tlsf.h"
#include <sanitizer/asan_interface.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
int main(void) {
    void *arena=malloc(262144);assert(arena);
    tlsf_t t=tlsf_create_with_pool(arena,262144);assert(t);
    unsigned char *p=tlsf_malloc(t,9),*hold=tlsf_malloc(t,80);assert(p&&hold);
    assert(tlsf_requested_size(p)==9);
    for(int i=0;i<9;i++){assert(!__asan_address_is_poisoned(p+i));p[i]=(unsigned char)i;}
    assert(__asan_address_is_poisoned(p+9));
    tlsf_free(t,p);assert(__asan_address_is_poisoned(p));
    tlsf_free(t,hold);tlsf_destroy(t);
    __asan_unpoison_memory_region(arena,262144);free(arena);
    puts("API_PROBE_COMPLETE requested=9 tail=poison freed_first_byte=poison");return 0;
}
