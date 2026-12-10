/* Heap instrumentation via dyld __DATA_CONST,__interpose.
   The interposers forward to the public malloc-zone APIs, which dispatch
   straight into a zone's function table (never back through the interposed
   top-level malloc), so there is no recursion and no dlsym/bootstrap needed.
   Peak live bytes come from libmalloc's own high-water mark.
   Load with DYLD_INSERT_LIBRARIES. */
#include <stdio.h>
#include <stdlib.h>
#include <malloc/malloc.h>
#include <mach/mach.h>
#include <pthread.h>

static unsigned long long n_alloc = 0;
static unsigned long long cur_bytes = 0;
static unsigned long long peak_bytes = 0;
static pthread_mutex_t hlock = PTHREAD_MUTEX_INITIALIZER;

static void account_add(size_t requested) {
    size_t real = malloc_good_size(requested);
    pthread_mutex_lock(&hlock);
    n_alloc++;
    cur_bytes += real;
    if (cur_bytes > peak_bytes) peak_bytes = cur_bytes;
    pthread_mutex_unlock(&hlock);
}

static void *my_malloc(size_t size) {
    void *p = malloc_zone_malloc(malloc_default_zone(), size);
    if (p) account_add(size);
    return p;
}

static void *my_calloc(size_t nmemb, size_t size) {
    size_t total = nmemb * size;
    void *p = malloc_zone_calloc(malloc_default_zone(), nmemb, size);
    if (p) account_add(total);
    return p;
}

static void *my_realloc(void *ptr, size_t size) {
    if (!ptr) {
        void *p = malloc_zone_malloc(malloc_default_zone(), size);
        if (p) account_add(size);
        return p;
    }
    size_t old_real = malloc_size(ptr);
    malloc_zone_t *z = malloc_zone_from_ptr(ptr);
    if (!z) z = malloc_default_zone();
    void *np = malloc_zone_realloc(z, ptr, size);
    if (np) {
        size_t new_real = malloc_size(np);
        pthread_mutex_lock(&hlock);
        n_alloc++;
        cur_bytes += (long)new_real - (long)old_real;
        if (cur_bytes > peak_bytes) peak_bytes = cur_bytes;
        pthread_mutex_unlock(&hlock);
    }
    return np;
}

static void my_free(void *ptr) {
    if (!ptr) return;
    size_t real = malloc_size(ptr);
    malloc_zone_t *z = malloc_zone_from_ptr(ptr);
    if (z) {
        malloc_zone_free(z, ptr);
        pthread_mutex_lock(&hlock);
        if (cur_bytes >= real) cur_bytes -= real; else cur_bytes = 0;
        pthread_mutex_unlock(&hlock);
    } else {
        free(ptr);
    }
}

typedef struct { const void *replacement; const void *replacee; } interpose_tuple_t;
#define DYLD_INTERPOSE(_repl, _orig) \
  __attribute__((used)) static interpose_tuple_t \
  _interpose_##_orig __attribute__((section("__DATA_CONST,__interpose"))) = \
  { (const void *)(unsigned long)&_repl, (const void *)(unsigned long)&_orig }

DYLD_INTERPOSE(my_malloc, malloc);
DYLD_INTERPOSE(my_calloc, calloc);
DYLD_INTERPOSE(my_realloc, realloc);
DYLD_INTERPOSE(my_free, free);

__attribute__((destructor))
static void report(void) {
    const char *p = getenv("HEAP_STAT_OUT");
    FILE *f = p ? fopen(p, "w") : stderr;
    if (f) {
        fprintf(f, "alloc_events=%llu peak_live_bytes=%llu end_live_bytes=%llu\n",
                n_alloc, peak_bytes, cur_bytes);
        if (p) fclose(f);
    }
}
