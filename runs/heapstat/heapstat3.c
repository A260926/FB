/* Heap instrumentation via the dyld __DATA_CONST,__interpose section.
   - allocation event counting: wrap malloc/calloc/realloc (pointers are
     forwarded unchanged, so foreign blocks are handled safely)
   - peak live bytes: read libmalloc's own high-water mark at shutdown via
     malloc_zone_statistics() (covers every zone, including the nano zone)
   Before the constructor resolves the real symbols, dlsym's own allocations
   are served from mmap and tracked in a small bootstrap registry.
   Load with DYLD_INSERT_LIBRARIES. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <dlfcn.h>
#include <malloc/malloc.h>
#include <sys/mman.h>

static void *(*real_malloc)(size_t) = NULL;
static void *(*real_calloc)(size_t, size_t) = NULL;
static void *(*real_realloc)(void *, size_t) = NULL;
static void  (*real_free)(void *) = NULL;
static int ready = 0;

static unsigned long long n_alloc = 0;

#define BOOT_MAX 512
static struct { void *ptr; size_t size; } boot[BOOT_MAX];
static int nboot = 0;

static int boot_find(void *p) {
    for (int i = 0; i < nboot; i++) if (boot[i].ptr == p) return i;
    return -1;
}

__attribute__((constructor))
static void resolve(void) {
    real_malloc  = (void *(*)(size_t))dlsym(RTLD_NEXT, "malloc");
    real_calloc  = (void *(*)(size_t, size_t))dlsym(RTLD_NEXT, "calloc");
    real_realloc = (void *(*)(void *, size_t))dlsym(RTLD_NEXT, "realloc");
    real_free    = (void (*)(void *))dlsym(RTLD_NEXT, "free");
    ready = (real_malloc && real_calloc && real_realloc && real_free);
}

static void *boot_alloc(size_t size) {
    size_t page = (size + 4095) & ~(size_t)4095;
    void *raw = mmap(NULL, page, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (raw == MAP_FAILED || nboot >= BOOT_MAX) return NULL;
    boot[nboot].ptr = raw;
    boot[nboot].size = page;
    nboot++;
    return raw;
}

static void *my_malloc(size_t size) {
    if (!ready) return boot_alloc(size);
    n_alloc++;
    return real_malloc(size);
}

static void *my_calloc(size_t nmemb, size_t size) {
    if (!ready) return boot_alloc(nmemb * size);   /* mmap pages are zeroed */
    n_alloc++;
    return real_calloc(nmemb, size);
}

static void *my_realloc(void *ptr, size_t size) {
    if (!ready) {
        int idx = boot_find(ptr);
        void *np = boot_alloc(size);
        if (np && idx >= 0) {
            memcpy(np, ptr, boot[idx].size < size ? boot[idx].size : size);
            munmap(boot[idx].ptr, boot[idx].size);
            boot[idx] = boot[--nboot];
        }
        return np;
    }
    if (!ptr) { n_alloc++; return real_malloc(size); }
    n_alloc++;
    return real_realloc(ptr, size);
}

static void my_free(void *ptr) {
    if (!ptr) return;
    if (!ready) {
        int idx = boot_find(ptr);
        if (idx >= 0) {
            munmap(boot[idx].ptr, boot[idx].size);
            boot[idx] = boot[--nboot];
        }
        return;
    }
    real_free(ptr);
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
    malloc_statistics_t stats;
    malloc_zone_statistics(NULL, &stats);
    const char *p = getenv("HEAP_STAT_OUT");
    FILE *f = p ? fopen(p, "w") : stderr;
    if (f) {
        fprintf(f, "alloc_events=%llu blocks_in_use=%zu peak_live_bytes=%zu\n",
                n_alloc, stats.blocks_in_use, stats.max_size_in_use);
        if (p) fclose(f);
    }
}
