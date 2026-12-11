/*
 * Heap allocation interposer for serial LULESH measurements.
 * Tracks malloc/calloc/realloc/free call counts and live-byte peak.
 *
 * The real allocator is reached through the default malloc zone rather
 * than dlsym(RTLD_NEXT): with DYLD interposition, dlsym would hand back
 * the interposed symbol and recurse forever. Zone function pointers are
 * the untouched system implementations.
 */
#define _DARWIN_C_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <errno.h>
#include <pthread.h>
#include <malloc/malloc.h>
#include <sys/resource.h>

/* dyld interposition ABI (mach-o/dyld-interposing.h is not exposed here). */
typedef struct interpose_s {
   const void *replacement;
   const void *replacee;
} interpose_t;

#define DYLD_INTERPOSE(_replacement, _replacee)                              \
   __attribute__((used)) static interpose_t _interpose_##_replacee           \
      __attribute__((section("__DATA,__interpose"))) = {                     \
         (const void *)(unsigned long)&_replacement,                         \
         (const void *)(unsigned long)&_replacee };

static malloc_zone_t *default_zone(void)
{
   static malloc_zone_t *z;
   if (!z) z = malloc_default_zone();
   return z;
}

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static long n_malloc = 0, n_calloc = 0, n_realloc = 0, n_free = 0;
static long long live_bytes = 0, peak_bytes = 0;

static void account_alloc(const void *ptr)
{
   /* malloc_size gives the real block size (with rounding), matching what
    * free() will later report, so live_bytes stays balanced. */
   size_t size = malloc_size(ptr);
   pthread_mutex_lock(&lock);
   live_bytes += (long long)size;
   if (live_bytes > peak_bytes) peak_bytes = live_bytes;
   pthread_mutex_unlock(&lock);
}

static void account_free(void *ptr)
{
   if (ptr == NULL) return;
   size_t sz = malloc_size(ptr);
   pthread_mutex_lock(&lock);
   live_bytes -= (long long)sz;
   pthread_mutex_unlock(&lock);
}

void *my_malloc(size_t size)
{
   malloc_zone_t *z = default_zone();
   void *p = z->malloc(z, size);
   if (!p) return p;
   ++n_malloc;
   account_alloc(p);
   return p;
}

void *my_calloc(size_t n, size_t size)
{
   malloc_zone_t *z = default_zone();
   void *p;
   if (z->calloc) {
      p = z->calloc(z, n, size);
   } else {
      p = z->malloc(z, n * size);
      if (p) memset(p, 0, n * size);
   }
   if (!p) return p;
   ++n_calloc;
   account_alloc(p);
   return p;
}

void *my_realloc(void *ptr, size_t size)
{
   malloc_zone_t *z = default_zone();
   if (ptr) account_free(ptr);
   void *p = z->realloc(z, ptr, size);
   if (!p) return p;
   ++n_realloc;
   account_alloc(p);
   return p;
}

void my_free(void *ptr)
{
   if (!ptr) return;
   ++n_free;
   account_free(ptr);
   malloc_zone_t *z = malloc_zone_from_ptr(ptr);
   if (z) z->free(z, ptr);
   else default_zone()->free(default_zone(), ptr);
}

void *my_valloc(size_t size)
{
   malloc_zone_t *z = default_zone();
   void *p = z->valloc ? z->valloc(z, size) : z->malloc(z, size);
   if (!p) return p;
   ++n_malloc;
   account_alloc(p);
   return p;
}

int my_posix_memalign(void **memptr, size_t alignment, size_t size)
{
   malloc_zone_t *z = default_zone();
   if (!z->memalign) {
      *memptr = NULL;
      return ENOMEM;
   }
   void *p = z->memalign(z, alignment, size);
   if (!p) return ENOMEM;
   *memptr = p;
   ++n_malloc;
   account_alloc(p);
   return 0;
}

DYLD_INTERPOSE(my_malloc, malloc)
DYLD_INTERPOSE(my_calloc, calloc)
DYLD_INTERPOSE(my_realloc, realloc)
DYLD_INTERPOSE(my_free, free)
DYLD_INTERPOSE(my_valloc, valloc)
DYLD_INTERPOSE(my_posix_memalign, posix_memalign)

static void report(void)
{
   struct rusage ru;
   long long rss = 0;
   if (getrusage(RUSAGE_SELF, &ru) == 0)
      rss = (long long)ru.ru_maxrss; /* bytes on macOS */
   fprintf(stderr,
      "HEAPSTAT malloc=%ld calloc=%ld realloc=%ld free=%ld "
      "alloc_total=%ld live=%lld peak=%lld maxrss=%lld\n",
      n_malloc, n_calloc, n_realloc, n_free,
      n_malloc + n_calloc + n_realloc, live_bytes, peak_bytes, rss);
}

__attribute__((destructor))
static void fini(void)
{
   report();
}
