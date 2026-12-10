/* Heap measurement by wrapping the default malloc zone's entry points.
   No symbol interposition / dlsym bootstrap needed; works on two-level
   namespaces. Load with DYLD_INSERT_LIBRARIES. */
#include <stdio.h>
#include <stdlib.h>
#include <malloc/malloc.h>
#include <pthread.h>

static unsigned long long n_alloc = 0;
static unsigned long long cur_bytes = 0;
static unsigned long long peak_bytes = 0;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static void *(*orig_malloc)(malloc_zone_t *, size_t);
static void *(*orig_calloc)(malloc_zone_t *, size_t, size_t);
static void *(*orig_realloc)(malloc_zone_t *, void *, size_t);
static void  (*orig_free)(malloc_zone_t *, void *);

static void *wrap_malloc(malloc_zone_t *z, size_t size) {
    void *p = orig_malloc(z, size);
    if (p) {
        size_t real = malloc_size(p);
        pthread_mutex_lock(&lock);
        n_alloc++;
        cur_bytes += real;
        if (cur_bytes > peak_bytes) peak_bytes = cur_bytes;
        pthread_mutex_unlock(&lock);
    }
    return p;
}

static void *wrap_calloc(malloc_zone_t *z, size_t n, size_t size) {
    void *p = orig_calloc(z, n, size);
    if (p) {
        size_t real = malloc_size(p);
        pthread_mutex_lock(&lock);
        n_alloc++;
        cur_bytes += real;
        if (cur_bytes > peak_bytes) peak_bytes = cur_bytes;
        pthread_mutex_unlock(&lock);
    }
    return p;
}

static void *wrap_realloc(malloc_zone_t *z, void *p, size_t size) {
    size_t before = p ? malloc_size(p) : 0;
    void *np = orig_realloc(z, p, size);
    if (np) {
        size_t after = malloc_size(np);
        pthread_mutex_lock(&lock);
        n_alloc++;
        cur_bytes += (after - before);
        if (cur_bytes > peak_bytes) peak_bytes = cur_bytes;
        pthread_mutex_unlock(&lock);
    }
    return np;
}

static void wrap_free(malloc_zone_t *z, void *p) {
    if (p) {
        size_t real = malloc_size(p);
        pthread_mutex_lock(&lock);
        cur_bytes -= real;
        pthread_mutex_unlock(&lock);
    }
    orig_free(z, p);
}

__attribute__((constructor))
static void install(void) {
    malloc_zone_t *z = malloc_default_zone();
    orig_malloc = z->malloc;
    orig_calloc = z->calloc;
    orig_realloc = z->realloc;
    orig_free   = z->free;
    z->malloc   = wrap_malloc;
    z->calloc   = wrap_calloc;
    z->realloc  = wrap_realloc;
    z->free     = wrap_free;
    const char *p = getenv("HEAP_STAT_OUT");
    if (p) { FILE *f = fopen(p, "w"); if (f) { fprintf(f, "ctor ran zone=%p malloc_fn=%p\n", (void*)z, (void*)orig_malloc); fclose(f); } }
}

__attribute__((destructor))
static void report(void) {
    const char *p = getenv("HEAP_STAT_OUT");
    FILE *f = p ? fopen(p, "a") : stderr;
    if (f) {
        fprintf(f, "alloc_events=%llu peak_live_bytes=%llu end_live_bytes=%llu\n",
                n_alloc, peak_bytes, cur_bytes);
        if (p) fclose(f);
    }
}
