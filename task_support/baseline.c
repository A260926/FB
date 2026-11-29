#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "libregexp.h"
typedef struct { unsigned polls; int stop; } Host;
int lre_check_stack_overflow(void *opaque, size_t size) { (void)opaque; (void)size; return 0; }
int lre_check_timeout(void *opaque) { Host *h = opaque; h->polls++; return h->stop; }
void *lre_realloc(void *opaque, void *p, size_t n) { (void)opaque; if (!n) { free(p); return NULL; } return realloc(p,n); }
static void match(const char *pattern, const char *input, int start, int end, int cstart, int cend) {
    Host h = {0,0}; int len; char err[256];
    uint8_t *bc=lre_compile(&len,err,sizeof(err),pattern,strlen(pattern),0,&h);
    if (!bc) { fprintf(stderr,"compile: %s\n",err); abort(); }
    uint8_t **cap=calloc((size_t)lre_get_alloc_count(bc),sizeof(*cap)); assert(cap);
    assert(lre_exec(cap,bc,(const uint8_t*)input,0,(int)strlen(input),0,&h)==1);
    assert(cap[0]-(const uint8_t*)input==start && cap[1]-(const uint8_t*)input==end);
    if(cstart>=0) { assert(cap[2]-(const uint8_t*)input==cstart); assert(cap[3]-(const uint8_t*)input==cend); }
    printf("SYNC pattern=%s whole=%d:%d capture=%d:%d\n",pattern,start,end,cstart,cend);
    free(cap); free(bc);
}
int main(void) {
    match("(a|aa)+", "aaaa",0,4,3,4);
    match("(a+?)(a*)", "aaaa",0,4,0,1);
    match("(ab|a)b", "ab",0,2,0,1);
    match("(a+)+$", "aaaa",0,4,0,4);
    Host h={0,1}; int n; char err[256]; const char *p="^(a+)+$";
    uint8_t *bc=lre_compile(&n,err,sizeof(err),p,strlen(p),0,&h); assert(bc);
    uint8_t **cap=calloc((size_t)lre_get_alloc_count(bc),sizeof(*cap)); assert(cap);
    const char input[]="aaaaaaaaaaaaaaaaaaaa!";
    int ret=lre_exec(cap,bc,(const uint8_t*)input,0,(int)strlen(input),0,&h);
    assert(ret==LRE_RET_TIMEOUT && h.polls>0);
    printf("EXISTING_TIMEOUT ret=%d polls=%u\n",ret,h.polls);
    free(cap); free(bc);
    puts("REGEXP_SYNC_BASELINE_OK"); return 0;
}
