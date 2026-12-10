/* Heap allocation interposer via the dyld __DATA_CONST,__interpose section.
   All four libc entry points are resolved in a constructor; until every one of
   them is available, allocations use an mmap bootstrap so dlsym's own internal
   allocations cannot recurse into unresolved pointers.
   Load with DYLD_INSERT_LIBRARIES. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <dlfcn.h>
#include <pthread.h>
#include <sys/mman.h>

static void *(*real_malloc)(size_t) = NULL;
static void *(*real_calloc)(size_t, size_t) = NULL;
static void *(*real_realloc)(void *, size_t) = NULL;
static void  (*real_free)(void *) = NULL;
static int ready = 0;

static unsigned long long n_alloc = 0;
static unsigned long long cur_bytes = 0;
static unsigned long long peak_bytes = 0;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

/* header: requested size then a magic marker for mmap-backed bootstrap blocks */
#define HDR   (2 * sizeof(size_t))
#define MAGIC 0x5A5A1234DEADBEEFULL

__attribute__((constructor))
static void resolve(void) {
    void *m = dlsym(RTLD_NEXT, "malloc");
    void *c = dlsym(RTLD_NEXT, "calloc");
    void *r = dlsym(RTLD_NEXT, "realloc");
    void *f = dlsym(RTLD_NEXT, "free");
    real_malloc  = (void *(*)(size_t))m;
    real_calloc  = (void *(*)(size_t, size_t))c;
    real_realloc = (void *(*)(void *, size_t))r;
    real_free    = (void (*)(void *))f;
    ready = (m && c && r && f);
}

static void *boot_alloc(size_t size) {
    size_t page = (size + HDR + 4095) & ~(size_t)4095;
    void *raw = mmap(NULL, page, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (raw == MAP_FAILED) return NULL;
    size_t *h = (size_t *)raw;
    h[0] = size;
    h[1] = MAGIC;
    return (char *)raw + HDR;
}

static void account_add(size_t size) {
    if (!ready) return;   /* dyld bootstrap allocations are not counted */
    pthread_mutex_lock(&lock);
    n_alloc++;
    cur_bytes += size;
    if (cur_bytes > peak_bytes) peak_bytes = cur_bytes;
    pthread_mutex_unlock(&lock);
}

static void *my_malloc(size_t size) {
    if (!ready) return boot_alloc(size);
    void *raw = real_malloc(size + HDR);
    if (!raw) return NULL;
    size_t *h = (size_t *)raw;
    h[0] = size;
    h[1] = 0;
    account_add(size);
    return (char *)raw + HDR;
}

static void *my_calloc(size_t nmemb, size_t size) {
    size_t total = nmemb * size;
    if (!ready) return boot_alloc(total);   /* mmap pages are zero-filled */
    void *raw = real_calloc(1, total + HDR);
    if (!raw) return NULL;
    size_t *h = (size_t *)raw;
    h[0] = total;
    h[1] = 0;
    account_add(total);
    return (char *)raw + HDR;
}

static void *my_realloc(void *ptr, size_t size) {
    if (!ptr) return my_malloc(size);
    size_t *h = (size_t *)((char *)ptr - HDR);
    size_t old = h[0];
    if (h[1] == MAGIC) {
        void *np = my_malloc(size);
        if (!np) return NULL;
        memcpy(np, ptr, old < size ? old : size);
        my_free(ptr);
        return np;
    }
    void *raw = real_realloc((char *)ptr - HDR, size + HDR);
    if (!raw) return NULL;
    h = (size_t *)raw;
    h[0] = size;
    h[1] = 0;
    if (ready) {
        pthread_mutex_lock(&lock);
        n_alloc++;
        cur_bytes += (size - old);
        if (cur_bytes > peak_bytes) peak_bytes = cur_bytes;
        pthread_mutex_unlock(&lock);
    }
    return (char *)raw + HDR;
}

static void my_free(void *ptr) {
    if (!ptr) return;
    size_t *h = (size_t *)((char *)ptr - HDR);
    if (h[1] == MAGIC) {
        size_t page = (h[0] + HDR + 4095) & ~(size_t)4095;
        munmap((char *)ptr - HDR, page);
        return;
    }
    if (ready) {
        pthread_mutex_lock(&lock);
        cur_bytes -= h[0];
        pthread_mutex_unlock(&lock);
    }
    real_free((char *)ptr - HDR);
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
        fprintf(f, "alloc_events=%llu peak_live_requested_bytes=%llu end_live_bytes=%llu\n",
                n_alloc, peak_bytes, cur_bytes);
        if (p) fclose(f);
    }
}
