/* Heap instrumentation by wrapping every malloc zone's entry points.
   Modern macOS routes small allocations through a separate nano zone, so
   wrapping only malloc_default_zone() misses nearly everything; this wraps
   all zones reported by malloc_get_all_zones(). No symbol interposition or
   dlsym needed. Load with DYLD_INSERT_LIBRARIES. */
#include <stdio.h>
#include <stdlib.h>
#include <malloc/malloc.h>
#include <mach/mach.h>
#include <pthread.h>

static unsigned long long n_alloc = 0;
static unsigned long long cur_bytes = 0;
static unsigned long long peak_bytes = 0;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

typedef void *(*malloc_fn)(malloc_zone_t *, size_t);
typedef void *(*calloc_fn)(malloc_zone_t *, size_t, size_t);
typedef void *(*realloc_fn)(malloc_zone_t *, void *, size_t);
typedef void  (*free_fn)(malloc_zone_t *, void *);

#define MAX_ZONES 64
static malloc_zone_t *wrapped[MAX_ZONES];
static int n_wrapped = 0;

/* per-zone originals, indexed parallel to wrapped[] */
static malloc_fn  orig_malloc[MAX_ZONES];
static calloc_fn  orig_calloc[MAX_ZONES];
static realloc_fn orig_realloc[MAX_ZONES];
static free_fn    orig_free[MAX_ZONES];

static int zone_index(malloc_zone_t *z) {
    for (int i = 0; i < n_wrapped; i++) if (wrapped[i] == z) return i;
    return -1;
}

static void *w_malloc(malloc_zone_t *z, size_t size) {
    int i = zone_index(z);
    void *p = orig_malloc[i](z, size);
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

static void *w_calloc(malloc_zone_t *z, size_t n, size_t size) {
    int i = zone_index(z);
    void *p = orig_calloc[i](z, n, size);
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

static void *w_realloc(malloc_zone_t *z, void *p, size_t size) {
    int i = zone_index(z);
    size_t before = p ? malloc_size(p) : 0;
    void *np = orig_realloc[i](z, p, size);
    if (np) {
        size_t after = malloc_size(np);
        pthread_mutex_lock(&lock);
        n_alloc++;
        cur_bytes += (long)after - (long)before;
        if (cur_bytes > peak_bytes) peak_bytes = cur_bytes;
        pthread_mutex_unlock(&lock);
    }
    return np;
}

static void w_free(malloc_zone_t *z, void *p) {
    int i = zone_index(z);
    if (p) {
        size_t real = malloc_size(p);
        pthread_mutex_lock(&lock);
        cur_bytes -= real;
        pthread_mutex_unlock(&lock);
    }
    orig_free[i](z, p);
}

__attribute__((constructor))
static void install(void) {
    unsigned int nz = 0;
    malloc_zone_t **zones = NULL;
    malloc_get_all_zones(0, NULL, (vm_address_t **)&zones, &nz);
    for (unsigned int k = 0; k < nz && n_wrapped < MAX_ZONES; k++) {
        malloc_zone_t *z = zones[k];
        wrapped[n_wrapped] = z;
        orig_malloc[n_wrapped]  = z->malloc;
        orig_calloc[n_wrapped]  = z->calloc;
        orig_realloc[n_wrapped] = z->realloc;
        orig_free[n_wrapped]    = z->free;
        z->malloc  = w_malloc;
        z->calloc  = w_calloc;
        z->realloc = w_realloc;
        z->free    = w_free;
        n_wrapped++;
    }
}

__attribute__((destructor))
static void report(void) {
    const char *p = getenv("HEAP_STAT_OUT");
    FILE *f = p ? fopen(p, "w") : stderr;
    if (f) {
        fprintf(f, "zones_wrapped=%d alloc_events=%llu peak_live_bytes=%llu end_live_bytes=%llu\n",
                n_wrapped, n_alloc, peak_bytes, cur_bytes);
        if (p) fclose(f);
    }
}
