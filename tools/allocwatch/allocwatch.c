/* Heap traffic counter for macOS, loaded with DYLD_INSERT_LIBRARIES.
 * Counts malloc/calloc/realloc/posix_memalign/strdup calls and the peak of live
 * heap bytes (malloc_size based); writes "calls/peak/bytes" to $ALLOCWATCH_OUT at exit. */
#include <stdlib.h>
#include <stdio.h>
#include <malloc/malloc.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
static size_t calls, live, peak, bytes;
static int active;
static void upd_add(void *p){ if(!p) return; size_t s=malloc_size(p); live+=s; if(live>peak) peak=live; }
static void upd_sub(void *p){ if(!p) return; size_t s=malloc_size(p); live = live>=s? live-s:0; }
static void *my_malloc(size_t n){ void *p=malloc(n); if(active){calls++;bytes+=n;upd_add(p);} return p; }
static void *my_calloc(size_t a,size_t b){ void *p=calloc(a,b); if(active){calls++;bytes+=a*b;upd_add(p);} return p; }
static void *my_realloc(void *o,size_t n){ size_t os=o?malloc_size(o):0; void *p=realloc(o,n); if(active){calls++;bytes+=n; if(p){ live = live>=os?live-os:0; upd_add(p);} } return p; }
static void my_free(void *p){ if(active) upd_sub(p); free(p); }
static int my_posix_memalign(void **r,size_t a,size_t n){ int e=posix_memalign(r,a,n); if(active&&!e){calls++;bytes+=n;upd_add(*r);} return e; }
static char *my_strdup(const char *s){ char *p=strdup(s); if(active){calls++;bytes+=strlen(s)+1;upd_add(p);} return p; }
#define I(n,o) __attribute__((used)) static struct{const void*r;const void*o;} _i_##o __attribute__((section("__DATA,__interpose")))={(const void*)n,(const void*)o};
I(my_malloc,malloc) I(my_calloc,calloc) I(my_realloc,realloc) I(my_free,free) I(my_posix_memalign,posix_memalign) I(my_strdup,strdup)
__attribute__((constructor)) static void st(void){ active=1; }
__attribute__((destructor)) static void fin(void){ active=0; const char *f=getenv("ALLOCWATCH_OUT"); if(!f) return; int fd=open(f,O_WRONLY|O_CREAT|O_TRUNC,0644); if(fd<0) return; char b[256]; int k=snprintf(b,sizeof b,"calls %zu\npeak %zu\nbytes %zu\n",calls,peak,bytes); write(fd,b,k); close(fd); }
