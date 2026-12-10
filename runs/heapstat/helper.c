/* Helper image: its references to malloc/calloc/realloc/free bind directly to
   libmalloc (this image has no interpose section), so calling these from the
   interposer image cannot recurse into the interposed wrappers. */
#include <stdlib.h>

void *hs_malloc(size_t s)            { return malloc(s); }
void *hs_calloc(size_t n, size_t s)  { return calloc(n, s); }
void *hs_realloc(void *p, size_t s)  { return realloc(p, s); }
void  hs_free(void *p)               { free(p); }
