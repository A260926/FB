// dyld interposition library: counts heap allocations and tracks peak live
// bytes for the whole process. Every public entry point routes through the
// padded header so free() always finds its bookkeeping.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <stdint.h>
#include <mach-o/dyld.h>

#define DYLD_INTERPOSE(_replacement, _replacee) \
  __attribute__((used)) static struct { const void* replacement; const void* replacee; } \
  _interpose_##_replacee \
  __attribute__((section("__DATA,__interpose"))) = { \
    (const void*)(unsigned long)&_replacement, \
    (const void*)(unsigned long)&_replacee };


static _Atomic long g_malloc_calls = 0;
static _Atomic long g_calloc_calls = 0;
static _Atomic long g_realloc_calls = 0;
static _Atomic long g_memalign_calls = 0;
static _Atomic long long g_live_bytes = 0;
static _Atomic long long g_peak_bytes = 0;

#define ALIGN 16
#define PAD ((sizeof(hdr_t) + ALIGN - 1) & ~(ALIGN - 1))
typedef struct { size_t size; void* raw; } hdr_t;

static inline void bump_peak(long long live) {
  long long peak = atomic_load_explicit(&g_peak_bytes, memory_order_relaxed);
  while (live > peak) {
    if (atomic_compare_exchange_weak_explicit(&g_peak_bytes, &peak, live,
            memory_order_relaxed, memory_order_relaxed)) break;
  }
}

static inline void track(void* p, size_t size, void* raw) {
  hdr_t* h = (hdr_t*)((char*)p - PAD);
  h->size = size;
  h->raw = raw;
  long long live = atomic_fetch_add_explicit(&g_live_bytes,
                    (long long)size, memory_order_relaxed) + (long long)size;
  bump_peak(live);
}

static inline void untrack(void* p) {
  hdr_t* h = (hdr_t*)((char*)p - PAD);
  atomic_fetch_sub_explicit(&g_live_bytes, (long long)h->size,
                            memory_order_relaxed);
}

static void* my_malloc(size_t size) {
  atomic_fetch_add_explicit(&g_malloc_calls, 1, memory_order_relaxed);
  if (getenv("MALLOC_TRACE_SIZES")) fprintf(stderr, "ALLOC malloc %zu\n", size);
  void* raw = malloc(size + PAD);
  if (!raw) return NULL;
  void* p = (char*)raw + PAD;
  track(p, size, raw);
  return p;
}

static void* my_calloc(size_t n, size_t s) {
  atomic_fetch_add_explicit(&g_calloc_calls, 1, memory_order_relaxed);
  size_t total = n * s;
  void* raw = malloc(total + PAD);
  if (!raw) return NULL;
  memset(raw, 0, total + PAD);
  void* p = (char*)raw + PAD;
  track(p, total, raw);
  return p;
}

static void my_free(void* p) {
  if (!p) return;
  hdr_t* h = (hdr_t*)((char*)p - PAD);
  void* raw = h->raw;
  untrack(p);
  free(raw);
}

static void* my_realloc(void* p, size_t size) {
  atomic_fetch_add_explicit(&g_realloc_calls, 1, memory_order_relaxed);
  if (!p) return my_malloc(size);
  hdr_t* h = (hdr_t*)((char*)p - PAD);
  size_t oldsize = h->size;
  void* oldraw = h->raw;
  void* raw = realloc(oldraw, size + PAD);
  if (!raw) return NULL;
  void* np = (char*)raw + PAD;
  if (np != p) {
    untrack(p);
    track(np, size, raw);
  } else {
    long long delta = (long long)size - (long long)oldsize;
    h->size = size;
    long long live = atomic_fetch_add_explicit(&g_live_bytes, delta,
                          memory_order_relaxed) + delta;
    if (delta > 0) bump_peak(live);
  }
  return np;
}

static void* my_aligned(size_t alignment, size_t size) {
  atomic_fetch_add_explicit(&g_memalign_calls, 1, memory_order_relaxed);
  if (alignment < ALIGN) alignment = ALIGN;
  void* raw = malloc(size + PAD + alignment);
  if (!raw) return NULL;
  uintptr_t p = (((uintptr_t)raw + PAD + alignment - 1) & ~(alignment - 1));
  track((void*)p, size, raw);
  return (void*)p;
}

static int my_posix_memalign(void** memptr, size_t alignment, size_t size) {
  void* p = my_aligned(alignment, size);
  if (!p) return 12; // ENOMEM
  *memptr = p;
  return 0;
}

DYLD_INTERPOSE(my_malloc, malloc)
DYLD_INTERPOSE(my_calloc, calloc)
DYLD_INTERPOSE(my_free, free)
DYLD_INTERPOSE(my_realloc, realloc)
DYLD_INTERPOSE(my_aligned, aligned_alloc)
DYLD_INTERPOSE(my_aligned, valloc)
DYLD_INTERPOSE(my_posix_memalign, posix_memalign)

__attribute__((destructor))
static void report(void) {
  const char* path = getenv("MALLOC_TRACE_OUT");
  FILE* f = path ? fopen(path, "w") : stderr;
  if (!f) f = stderr;
  fprintf(f, "MTRACE malloc=%ld calloc=%ld realloc=%ld memalign=%ld peakLive=%lld endLive=%lld\n",
          atomic_load(&g_malloc_calls), atomic_load(&g_calloc_calls),
          atomic_load(&g_realloc_calls), atomic_load(&g_memalign_calls),
          atomic_load(&g_peak_bytes), atomic_load(&g_live_bytes));
  if (path && f != stderr) fclose(f);
}

// Stage marker callable from the instrumented application.
void mtrace_mark(const char* name) {
  if (!getenv("MALLOC_TRACE_MARK")) return;
  fprintf(stderr, "MARK %-10s live=%lld peak=%lld\n", name,
          atomic_load(&g_live_bytes), atomic_load(&g_peak_bytes));
}
