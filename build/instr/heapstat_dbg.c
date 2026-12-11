/*
 * Heap allocation interposer for serial LULESH measurements.
 * Tracks malloc/calloc/realloc/free call counts and live-byte peak.
 * macOS: interpose via DYLD_INTERPOSE, resolve real symbols with RTLD_NEXT.
 * A small static bump zone services any allocation made during dlsym
 * bootstrap (before the real allocator pointers are resolved); those are
 * rare, tiny, and never freed, so they do not affect steady-state numbers.
 */
#define _DARWIN_C_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <errno.h>
#include <unistd.h>
#include <dlfcn.h>
#include <pthread.h>
#include <malloc/malloc.h>

/* dyld interposition ABI (equivalent of mach-o/dyld-interposing.h,
 * which is not shipped in this SDK's exposed headers). */
typedef struct interpose_s {
   const void *replacement;
   const void *replacee;
} interpose_t;

#define DYLD_INTERPOSE(_replacement, _replacee)                              \
   __attribute__((used)) static interpose_t _interpose_##_replacee           \
      __attribute__((section("__DATA,__interpose"))) = {                     \
         (const void *)(unsigned long)&_replacement,                         \
         (const void *)(unsigned long)&_replacee };

#define BOOT_ZONE (1u << 20)
static char bootbuf[BOOT_ZONE];
static size_t bootused = 0;

static void *(*real_malloc)(size_t);
static void *(*real_calloc)(size_t, size_t);
static void *(*real_realloc)(void *, size_t);
static void  (*real_free)(void *);
static void *(*real_valloc)(size_t);
static int   (*real_posix_memalign)(void **, size_t, size_t);

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static long n_malloc = 0, n_calloc = 0, n_realloc = 0, n_free = 0;
static long long live_bytes = 0, peak_bytes = 0;
static int resolving = 0;

static int in_boot_zone(void *p)
{
   return p >= (void *)bootbuf && p < (void *)(bootbuf + BOOT_ZONE);
}

static void *boot_alloc(size_t size)
{
   size_t aligned = (size + 63u) & ~(size_t)63u;
   if (bootused + aligned > BOOT_ZONE) return NULL;
   void *p = bootbuf + bootused;
   bootused += aligned;
   return p;
}

static void resolve(void)
{
   if (real_malloc || resolving) return;
   resolving = 1;
   write(2, "[R0]\n", 5);
   real_malloc = (void *(*)(size_t))dlsym(RTLD_NEXT, "malloc");
   write(2, "[R1]\n", 5);
   real_calloc = (void *(*)(size_t, size_t))dlsym(RTLD_NEXT, "calloc");
   real_realloc = (void *(*)(void *, size_t))dlsym(RTLD_NEXT, "realloc");
   real_free = (void (*)(void *))dlsym(RTLD_NEXT, "free");
   real_valloc = (void *(*)(size_t))dlsym(RTLD_NEXT, "valloc");
   real_posix_memalign = (int (*)(void **, size_t, size_t))
                         dlsym(RTLD_NEXT, "posix_memalign");
   resolving = 0;
   write(2, "[R9]\n", 5);
}

static void account_alloc(size_t size)
{
   pthread_mutex_lock(&lock);
   live_bytes += (long long)size;
   if (live_bytes > peak_bytes) peak_bytes = live_bytes;
   pthread_mutex_unlock(&lock);
}

static void account_free(void *ptr)
{
   if (ptr == NULL || in_boot_zone(ptr)) return;
   size_t sz = malloc_size(ptr);
   pthread_mutex_lock(&lock);
   live_bytes -= (long long)sz;
   pthread_mutex_unlock(&lock);
}

void *my_malloc(size_t size)
{
   write(2, "[M]\n", 4);
   if (!real_malloc) {
      if (resolving) return boot_alloc(size);
      resolve();
      if (!real_malloc) return boot_alloc(size);
   }
   void *p = real_malloc(size);
   write(2, "[m]\n", 4);
   if (!p) return p;
   ++n_malloc;
   account_alloc(size);
   return p;
}

void *my_calloc(size_t n, size_t size)
{
   if (!real_calloc) {
      void *p = boot_alloc(n * size);
      if (p) memset(p, 0, n * size);
      return p;
   }
   void *p = real_calloc(n, size);
   if (!p) return p;
   ++n_calloc;
   account_alloc(n * size);
   return p;
}

void *my_realloc(void *ptr, size_t size)
{
   if (!real_realloc) {
      void *p = boot_alloc(size);
      if (p && ptr && !in_boot_zone(ptr)) {
         size_t old = malloc_size(ptr);
         memcpy(p, ptr, old < size ? old : size);
      }
      return p;
   }
   if (ptr && !in_boot_zone(ptr)) account_free(ptr);
   void *p = real_realloc(ptr, size);
   if (!p) return p;
   ++n_realloc;
   account_alloc(size);
   return p;
}

void my_free(void *ptr)
{
   if (!ptr || in_boot_zone(ptr)) return;
   if (!real_free) return;
   ++n_free;
   account_free(ptr);
   real_free(ptr);
}

void *my_valloc(size_t size)
{
   if (!real_valloc) return boot_alloc(size);
   void *p = real_valloc(size);
   if (!p) return p;
   ++n_malloc;
   account_alloc(size);
   return p;
}

int my_posix_memalign(void **memptr, size_t alignment, size_t size)
{
   if (!real_posix_memalign) {
      *memptr = boot_alloc(size);
      return *memptr ? 0 : ENOMEM;
   }
   int rc = real_posix_memalign(memptr, alignment, size);
   if (rc == 0) {
      ++n_malloc;
      account_alloc(size);
   }
   return rc;
}

DYLD_INTERPOSE(my_malloc, malloc)
DYLD_INTERPOSE(my_calloc, calloc)
DYLD_INTERPOSE(my_realloc, realloc)
DYLD_INTERPOSE(my_free, free)
DYLD_INTERPOSE(my_valloc, valloc)
DYLD_INTERPOSE(my_posix_memalign, posix_memalign)

static void report(void)
{
   fprintf(stderr,
      "HEAPSTAT malloc=%ld calloc=%ld realloc=%ld free=%ld "
      "alloc_total=%ld live=%lld peak=%lld\n",
      n_malloc, n_calloc, n_realloc, n_free,
      n_malloc + n_calloc + n_realloc, live_bytes, peak_bytes);
}

__attribute__((destructor))
static void fini(void)
{
   report();
}
