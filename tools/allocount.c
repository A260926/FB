// Counts heap allocations made through the malloc family (interposed).
#include <malloc/malloc.h>
#include <stdlib.h>
#include <stdatomic.h>

static _Atomic long long g_allocs;
static _Atomic long long g_live;

long long allocount_allocs(void) { return atomic_load_explicit(&g_allocs, memory_order_relaxed); }
long long allocount_live(void) { return atomic_load_explicit(&g_live, memory_order_relaxed); }

static inline void on_alloc(void* p) {
  if (p) {
    atomic_fetch_add_explicit(&g_allocs, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&g_live, (long long)malloc_size(p), memory_order_relaxed);
  }
}
static inline void on_free(void* p) {
  if (p) atomic_fetch_sub_explicit(&g_live, (long long)malloc_size(p), memory_order_relaxed);
}

static void* ac_malloc(size_t n) { void* p = malloc(n); on_alloc(p); return p; }
static void* ac_calloc(size_t a, size_t b) { void* p = calloc(a, b); on_alloc(p); return p; }
static void* ac_valloc(size_t n) { void* p = valloc(n); on_alloc(p); return p; }
static void* ac_aligned_alloc(size_t a, size_t n) { void* p = aligned_alloc(a, n); on_alloc(p); return p; }
static int ac_posix_memalign(void** r, size_t a, size_t n) {
  int e = posix_memalign(r, a, n); if (e == 0) on_alloc(*r); return e;
}
static void* ac_realloc(void* old, size_t n) {
  size_t os = old ? malloc_size(old) : 0;
  void* p = realloc(old, n);
  if (p || n == 0) {
    atomic_fetch_sub_explicit(&g_live, (long long)os, memory_order_relaxed);
    on_alloc(p);
  }
  return p;
}
static void ac_free(void* p) { on_free(p); free(p); }

#define INTERPOSE(r, o) \
  __attribute__((used)) static struct { const void* a; const void* b; } \
  interpose_##o __attribute__((section("__DATA,__interpose"))) = { (const void*)&r, (const void*)&o }
INTERPOSE(ac_malloc, malloc);
INTERPOSE(ac_calloc, calloc);
INTERPOSE(ac_valloc, valloc);
INTERPOSE(ac_aligned_alloc, aligned_alloc);
INTERPOSE(ac_posix_memalign, posix_memalign);
INTERPOSE(ac_realloc, realloc);
INTERPOSE(ac_free, free);
