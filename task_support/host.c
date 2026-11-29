#include <stdlib.h>
#include "libregexp.h"
#include "host.h"
int lre_check_stack_overflow(void *opaque,size_t n) { (void)opaque; (void)n; return 0; }
int lre_check_timeout(void *opaque) { TaskHost *h=opaque; if(!h)return 0; h->timeout_polls++;return h->stop; }
void *lre_realloc(void *opaque,void *p,size_t n) { TaskHost *h=opaque; if(!n){free(p);return NULL;} if(h && ++h->alloc_attempts==h->fail_at)return NULL;return realloc(p,n); }
