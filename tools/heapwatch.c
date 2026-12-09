/* heapwatch: DYLD_INSERT_LIBRARIES shim that tracks how many malloc'd bytes a
 * process holds at once.  At exit it appends "peak_heap=<bytes> calls=<n>" to
 * the file named by $HEAPWATCH_OUT (nothing is written if the process dies
 * from a signal). */
#include <malloc/malloc.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

static _Atomic long long live, peak, calls;

static void track(void *p) {
    if(!p) return;
    long long l = atomic_fetch_add(&live, (long long)malloc_size(p)) + (long long)malloc_size(p);
    long long pk = atomic_load(&peak);
    while(l > pk && !atomic_compare_exchange_weak(&peak, &pk, l)) {}
    atomic_fetch_add(&calls, 1);
}
static void untrack(void *p) { if(p) atomic_fetch_sub(&live, (long long)malloc_size(p)); }

static void *hw_malloc(size_t n) { void *p = malloc(n); track(p); return p; }
static void *hw_calloc(size_t a, size_t b) { void *p = calloc(a, b); track(p); return p; }
static void hw_free(void *p) { untrack(p); free(p); }
static void *hw_realloc(void *o, size_t n) {
    long long os = o ? (long long)malloc_size(o) : 0;
    void *p = realloc(o, n);
    if(p || n == 0) { atomic_fetch_sub(&live, os); track(p); }
    return p;
}
static int hw_posix_memalign(void **r, size_t al, size_t n) {
    int e = posix_memalign(r, al, n);
    if(!e) track(*r);
    return e;
}

__attribute__((used)) static struct { const void *repl, *orig; } interposers[]
    __attribute__((section("__DATA,__interpose"))) = {
    {(void *)hw_malloc, (void *)malloc},   {(void *)hw_calloc, (void *)calloc},
    {(void *)hw_free, (void *)free},       {(void *)hw_realloc, (void *)realloc},
    {(void *)hw_posix_memalign, (void *)posix_memalign},
};

__attribute__((destructor)) static void report(void) {
    const char *path = getenv("HEAPWATCH_OUT");
    if(!path) return;
    FILE *f = fopen(path, "a");
    if(!f) return;
    fprintf(f, "peak_heap=%lld calls=%lld\n", (long long)peak, (long long)calls);
    fclose(f);
}
