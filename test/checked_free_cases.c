/* ----------------------------------------------------------------------------
  Checked-free test cases.

  Registered through `task_support/check.h` in three groups: `addresses`,
  `lifecycle`, and `threads`. Each case does real content assertions through
  `TASK_CHECK`. The file must not define `main` (the task driver provides it).

  Illegal candidates are only ever handed to `mi_free_checked` as integers; we
  never perform an actual invalid read/write on them. Live objects that are
  rejected stay usable and are checked (content) and freed normally.

  Uses only C11, the system thread library, and the bundled sources.
-----------------------------------------------------------------------------*/
#include "mimalloc.h"
#include "../task_support/check.h"

#include <stdint.h>
#include <string.h>
#include <pthread.h>

#if !MI_CHECKED_FREE
#error "test/checked_free_cases.c requires MI_CHECKED_FREE=1"
#endif

#if defined(__unix__) || defined(__APPLE__)
#include <sys/mman.h>
#include <unistd.h>
#define MI_CF_HAVE_MMAP 1
#endif

#define CF_ALIGN 64

// ------------------------------------------------------------------
// Helpers
// ------------------------------------------------------------------

static size_t page_bytes(void) {
#ifdef MI_CF_HAVE_MMAP
  long p = sysconf(_SC_PAGESIZE);
  if (p > 0) return (size_t)p;
#endif
  return 4096;
}

// A synthetic but plausible address that is not owned by this allocator.
static uintptr_t stack_address(void) {
  volatile unsigned char on_stack[64];
  on_stack[0] = 1;
  volatile uintptr_t addr = (uintptr_t)&on_stack[0];
  return (uintptr_t)addr;
}

// Small portable barrier (condition variable based; avoids pthread_barrier_t
// availability issues on some platforms, e.g. older macOS).
typedef struct {
  pthread_mutex_t mutex;
  pthread_cond_t  cond;
  unsigned        count;
  unsigned        waiting;
  unsigned        generation;
} cf_barrier_t;

static int cf_barrier_init(cf_barrier_t* b, unsigned count) {
  if (pthread_mutex_init(&b->mutex, NULL) != 0) return -1;
  if (pthread_cond_init(&b->cond, NULL) != 0) { pthread_mutex_destroy(&b->mutex); return -1; }
  b->count = count; b->waiting = 0; b->generation = 0;
  return 0;
}
static void cf_barrier_destroy(cf_barrier_t* b) {
  pthread_cond_destroy(&b->cond);
  pthread_mutex_destroy(&b->mutex);
}
static void cf_barrier_wait(cf_barrier_t* b) {
  pthread_mutex_lock(&b->mutex);
  const unsigned gen = b->generation;
  b->waiting++;
  if (b->waiting == b->count) {
    b->waiting = 0;
    b->generation++;
    pthread_cond_broadcast(&b->cond);
  }
  else {
    while (gen == b->generation) { pthread_cond_wait(&b->cond, &b->mutex); }
  }
  pthread_mutex_unlock(&b->mutex);
}

// Fill a region with a deterministic pattern and verify it is unchanged.
static void fill_pattern(unsigned char* p, size_t n, unsigned char seed) {
  for (size_t i = 0; i < n; i++) { p[i] = (unsigned char)(seed + (unsigned char)i); }
}
static int pattern_ok(const unsigned char* p, size_t n, unsigned char seed) {
  for (size_t i = 0; i < n; i++) {
    if (p[i] != (unsigned char)(seed + (unsigned char)i)) return 0;
  }
  return 1;
}

// ------------------------------------------------------------------
// Group: addresses
// ------------------------------------------------------------------

// Interior / alignment-slack / synthetic candidates are rejected without
// touching the live object.
static int case_reject_candidates(void) {
  unsigned char* p = (unsigned char*)mi_malloc(256);
  TASK_CHECK(p != NULL);
  if (p == NULL) return 1;
  fill_pattern(p, 256, 0x11);

  // Offset inside a live object (also pointer-sized aligned interior address).
  TASK_CHECK(mi_free_checked((uintptr_t)p + sizeof(void*)) == MI_CHECKED_REJECTED);
  TASK_CHECK(mi_free_checked((uintptr_t)p + 64) == MI_CHECKED_REJECTED);
  TASK_CHECK(pattern_ok(p, 256, 0x11));

  // Zero, near-zero, and the maximal integer.
  TASK_CHECK(mi_free_checked(0) == MI_CHECKED_NULL);
  TASK_CHECK(mi_free_checked(1) == MI_CHECKED_REJECTED);
  TASK_CHECK(mi_free_checked(UINTPTR_MAX) == MI_CHECKED_REJECTED);

  // A stack address and a heap handle are integers only here.
  TASK_CHECK(mi_free_checked(stack_address()) == MI_CHECKED_REJECTED);
  mi_heap_t* h = mi_heap_new();
  TASK_CHECK(h != NULL);
  TASK_CHECK(mi_free_checked((uintptr_t)h) == MI_CHECKED_REJECTED);
  mi_heap_delete(h);

#ifdef MI_CF_HAVE_MMAP
  // A live PROT_NONE mapping is unmapped/not a mimalloc page -> rejected.
  size_t psz = page_bytes();
  void* region = mmap(NULL, psz, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  TASK_CHECK(region != MAP_FAILED);
  if (region != MAP_FAILED) {
    TASK_CHECK(mi_free_checked((uintptr_t)region) == MI_CHECKED_REJECTED);
    munmap(region, psz);
  }
#endif

  // The live object was never disturbed and can still be freed normally.
  TASK_CHECK(pattern_ok(p, 256, 0x11));
  TASK_CHECK(mi_free_checked((uintptr_t)p) == MI_CHECKED_FREED);
  TASK_CHECK(mi_free_checked((uintptr_t)p) == MI_CHECKED_REJECTED);
  return 0;
}

// Aligned allocation with a non-zero offset: only the returned pointer is a
// freeable object; the temporary base and interior slack are rejected.
static int case_aligned_offset(void) {
  const size_t size = 96;
  unsigned char* a = (unsigned char*)mi_malloc_aligned_at(size, CF_ALIGN, 3);
  TASK_CHECK(a != NULL);
  if (a == NULL) return 1;
  TASK_CHECK((((uintptr_t)a + 3) & (CF_ALIGN - 1)) == 0);
  fill_pattern(a, size, 0x22);

  // Interior of the returned object and the alignment slack before it.
  TASK_CHECK(mi_free_checked((uintptr_t)a + sizeof(void*)) == MI_CHECKED_REJECTED);
  TASK_CHECK(pattern_ok(a, size, 0x22));

  // The final returned pointer is the registered user start address.
  TASK_CHECK(mi_free_checked((uintptr_t)a) == MI_CHECKED_FREED);
  TASK_CHECK(mi_free_checked((uintptr_t)a) == MI_CHECKED_REJECTED);

  // Zero-initialized aligned-at variant behaves the same.
  unsigned char* z = (unsigned char*)mi_zalloc_aligned_at(48, 128, 7);
  TASK_CHECK(z != NULL);
  if (z == NULL) return 1;
  TASK_CHECK((((uintptr_t)z + 7) & 127) == 0);
  for (size_t i = 0; i < 48; i++) { TASK_CHECK(z[i] == 0); }
  TASK_CHECK(mi_free_checked((uintptr_t)z + 8) == MI_CHECKED_REJECTED);
  TASK_CHECK(mi_free_checked((uintptr_t)z) == MI_CHECKED_FREED);
  return 0;
}

// A freed object's old integer address is rejected; a later reuse of the same
// address is a *new* object the entry works against (no stale detection).
static int case_freed_and_reused(void) {
  unsigned char* p = (unsigned char*)mi_malloc(200);
  TASK_CHECK(p != NULL);
  if (p == NULL) return 1;
  fill_pattern(p, 200, 0x33);
  const uintptr_t old = (uintptr_t)p;
  TASK_CHECK(mi_free_checked(old) == MI_CHECKED_FREED);

  // Allocate until something (likely the same address) is handed out again.
  unsigned char* again = NULL;
  for (int i = 0; i < 1000 && again == NULL; i++) {
    unsigned char* q = (unsigned char*)mi_malloc(200);
    TASK_CHECK(q != NULL);
    if (q == NULL) return 1;
    if ((uintptr_t)q == old) { again = q; break; }
    fill_pattern(q, 200, 0x34);
    mi_free(q);
  }
  // The stale integer may or may not alias; if it does, it applies to the
  // current object (the test does not require aliasing, only safe behavior).
  if (again != NULL) {
    fill_pattern(again, 200, 0x35);
    TASK_CHECK(mi_free_checked(old) == MI_CHECKED_FREED);   // operates on current object
    TASK_CHECK(mi_free_checked(old) == MI_CHECKED_REJECTED);
  }
  return 0;
}

// ------------------------------------------------------------------
// Group: lifecycle
// ------------------------------------------------------------------

// A directed registration-preparation failure returns NULL for a new
// allocation, and keeps the old content/registration for a failing move.
static int case_registration_failure(void) {
  unsigned char* keep = (unsigned char*)mi_malloc(64);
  TASK_CHECK(keep != NULL);
  if (keep == NULL) return 1;
  fill_pattern(keep, 64, 0x41);

  // New allocation: metadata preparation fails -> NULL (block recovered).
  mi_checked_free_fail_next(1);
  void* fail = mi_malloc(64);
  TASK_CHECK(fail == NULL);

  // The old object is intact and still registered.
  TASK_CHECK(pattern_ok(keep, 64, 0x41));
  TASK_CHECK(mi_free_checked((uintptr_t)keep) == MI_CHECKED_FREED);

  // A moving realloc whose new registration cannot be prepared must keep the
  // old object (content and registration) and return NULL.
  unsigned char* old = (unsigned char*)mi_malloc(128);
  TASK_CHECK(old != NULL);
  if (old == NULL) return 1;
  fill_pattern(old, 128, 0x42);
  mi_checked_free_fail_next(1);
  void* moved = mi_realloc(old, 8192);   // forces a move
  TASK_CHECK(moved == NULL);
  TASK_CHECK(pattern_ok(old, 128, 0x42));                 // old content preserved
  TASK_CHECK(mi_free_checked((uintptr_t)old) == MI_CHECKED_FREED);  // and still live
  return 0;
}

// In-place realloc keeps exactly one registration; a moving realloc ends the
// old pointer and publishes the final new pointer.
static int case_realloc(void) {
  // In-place success: same pointer, single live registration.
  // `mi_usable_size` reports the usable block size; asking for at most that
  // keeps the reallocation in place.
  unsigned char* p = (unsigned char*)mi_malloc(256);
  TASK_CHECK(p != NULL);
  if (p == NULL) return 1;
  fill_pattern(p, 256, 0x51);
  const size_t usable = mi_usable_size(p);
  TASK_CHECK(usable >= 256);
  unsigned char* q = (unsigned char*)mi_realloc(p, usable);  // fits -> in place
  TASK_CHECK(q != NULL);
  if (q == NULL) return 1;
  TASK_CHECK(q == p);                      // in-place
  TASK_CHECK(pattern_ok(q, 256, 0x51));
  TASK_CHECK(mi_free_checked((uintptr_t)q) == MI_CHECKED_FREED);
  TASK_CHECK(mi_free_checked((uintptr_t)p) == MI_CHECKED_REJECTED);

  // Moving success: old pointer ended, new pointer live.
  unsigned char* a = (unsigned char*)mi_malloc(96);
  TASK_CHECK(a != NULL);
  if (a == NULL) return 1;
  fill_pattern(a, 96, 0x52);
  const uintptr_t olda = (uintptr_t)a;
  unsigned char* b = (unsigned char*)mi_realloc(a, 16384);  // forces a move
  TASK_CHECK(b != NULL);
  if (b == NULL) return 1;
  TASK_CHECK((uintptr_t)b != olda);
  TASK_CHECK(pattern_ok(b, 96, 0x52));
  TASK_CHECK(mi_free_checked(olda) == MI_CHECKED_REJECTED);   // old ended
  TASK_CHECK(mi_free_checked((uintptr_t)b) == MI_CHECKED_FREED);  // new published

  // Aligned realloc moving success.
  unsigned char* c = (unsigned char*)mi_malloc_aligned(64, 256);
  TASK_CHECK(c != NULL);
  if (c == NULL) return 1;
  fill_pattern(c, 64, 0x53);
  const uintptr_t oldc = (uintptr_t)c;
  unsigned char* d = (unsigned char*)mi_realloc_aligned(c, 32768, 256);
  TASK_CHECK(d != NULL);
  if (d == NULL) return 1;
  TASK_CHECK(pattern_ok(d, 64, 0x53));
  TASK_CHECK(mi_free_checked(oldc) == MI_CHECKED_REJECTED);
  TASK_CHECK(mi_free_checked((uintptr_t)d) == MI_CHECKED_FREED);
  return 0;
}

// Normal free, sized/aligned free variants, and expand end the registration.
static int case_plain_free_variants(void) {
  unsigned char* a = (unsigned char*)mi_malloc(80);
  TASK_CHECK(a != NULL);
  if (a == NULL) return 1;
  fill_pattern(a, 80, 0x61);
  const uintptr_t addra = (uintptr_t)a;
  mi_free_size(a, 80);
  TASK_CHECK(mi_free_checked(addra) == MI_CHECKED_REJECTED);

  unsigned char* b = (unsigned char*)mi_malloc_aligned(80, 128);
  TASK_CHECK(b != NULL);
  if (b == NULL) return 1;
  const uintptr_t addrb = (uintptr_t)b;
  mi_free_aligned(b, 128);
  TASK_CHECK(mi_free_checked(addrb) == MI_CHECKED_REJECTED);

  unsigned char* c = (unsigned char*)mi_malloc_aligned(80, 64);
  TASK_CHECK(c != NULL);
  if (c == NULL) return 1;
  const uintptr_t addrc = (uintptr_t)c;
  mi_free_size_aligned(c, 80, 64);
  TASK_CHECK(mi_free_checked(addrc) == MI_CHECKED_REJECTED);

  // mi_expand succeeds in place: the single registration stays valid.
  unsigned char* e = (unsigned char*)mi_malloc(128);
  TASK_CHECK(e != NULL);
  if (e == NULL) return 1;
  fill_pattern(e, 128, 0x62);
  void* ex = mi_expand(e, 64);   // shrink in place
  TASK_CHECK(ex == (void*)e);
  TASK_CHECK(pattern_ok(e, 64, 0x62));
  TASK_CHECK(mi_free_checked((uintptr_t)e) == MI_CHECKED_FREED);
  return 0;
}

// heap delete leaves live objects usable; heap destroy ends the whole heap.
static int case_delete_destroy(void) {
  // delete: pages abandoned, but live objects stay registered and releasable.
  mi_heap_t* h = mi_heap_new();
  TASK_CHECK(h != NULL);
  if (h == NULL) return 1;
  unsigned char* p = (unsigned char*)mi_heap_malloc(h, 128);
  TASK_CHECK(p != NULL);
  if (p == NULL) return 1;
  fill_pattern(p, 128, 0x71);
  mi_heap_delete(h);
  TASK_CHECK(pattern_ok(p, 128, 0x71));
  TASK_CHECK(mi_free_checked((uintptr_t)p) == MI_CHECKED_FREED);   // still accepted

  // destroy: whole-heap lifetime ends; old integer addresses rejected.
  mi_heap_t* h2 = mi_heap_new();
  TASK_CHECK(h2 != NULL);
  if (h2 == NULL) return 1;
  unsigned char* q = (unsigned char*)mi_heap_malloc(h2, 192);
  TASK_CHECK(q != NULL);
  if (q == NULL) return 1;
  fill_pattern(q, 192, 0x72);
  const uintptr_t oldq = (uintptr_t)q;
  mi_heap_destroy(h2);
  TASK_CHECK(mi_free_checked(oldq) == MI_CHECKED_REJECTED);
  TASK_CHECK(mi_free_checked(oldq) == MI_CHECKED_REJECTED);   // stays rejected
  return 0;
}

// Repeated create/allocate/free/destroy cycles reuse the index management
// space instead of accumulating history.
static int case_metadata_reuse(void) {
  // Warm up so the initial capacity is established.
  for (int round = 0; round < 4; round++) {
    for (int i = 0; i < 64; i++) {
      void* p = mi_malloc(48);
      TASK_CHECK(p != NULL);
      if (p == NULL) return 1;
      mi_free(p);
    }
  }
  const size_t cap_after_warmup = mi_checked_free_metadata_capacity();
  TASK_CHECK(cap_after_warmup > 0);

  // Lots of churn, including heaps created and destroyed each iteration.
  for (int round = 0; round < 200; round++) {
    mi_heap_t* h = mi_heap_new();
    TASK_CHECK(h != NULL);
    if (h == NULL) return 1;
    unsigned char* a = (unsigned char*)mi_heap_malloc(h, 80);
    unsigned char* b = (unsigned char*)mi_heap_malloc(h, 80);
    TASK_CHECK(a != NULL && b != NULL);
    if (a == NULL || b == NULL) return 1;
    mi_free(a);
    mi_heap_destroy(h);       // b dies with the heap
    void* c = mi_malloc(96);
    TASK_CHECK(c != NULL);
    if (c == NULL) return 1;
    mi_free(c);
  }
  const size_t cap_after_churn = mi_checked_free_metadata_capacity();
  // Management space is bounded (reused high-water mark, not per-operation growth).
  TASK_CHECK(cap_after_churn <= cap_after_warmup * 2);
  TASK_CHECK(mi_checked_free_live_count() == 0);
  return 0;
}

// ------------------------------------------------------------------
// Group: threads
// ------------------------------------------------------------------

// Freeing from a different thread after the owner thread exited and was joined.
typedef struct { uintptr_t addr; int did_free; } remote_arg_t;

static void* remote_release_thread(void* varg) {
  remote_arg_t* a = (remote_arg_t*)varg;
  // The object was allocated by another (now joined) thread, then abandoned.
  a->did_free = (mi_free_checked(a->addr) == MI_CHECKED_FREED);
  return NULL;
}

// A worker allocates, fills, records the address, and exits; the main thread
// then checked-frees it from a *different* thread after both are joined.
typedef struct { unsigned char* p; size_t n; unsigned char seed; } worker_out_t;
static void* alloc_worker(void* vout) {
  worker_out_t* o = (worker_out_t*)vout;
  unsigned char* p = (unsigned char*)mi_malloc(o->n);
  o->p = p;
  if (p != NULL) { fill_pattern(p, o->n, o->seed); }
  return NULL;
}

static int case_remote_free(void) {
  worker_out_t o = { NULL, 320, 0x82 };
  pthread_t t;
  TASK_CHECK(pthread_create(&t, NULL, alloc_worker, &o) == 0);
  TASK_CHECK(pthread_join(t, NULL) == 0);
  TASK_CHECK(o.p != NULL);
  if (o.p == NULL) return 1;
  TASK_CHECK(pattern_ok(o.p, o.n, o.seed));

  // Owner thread has exited and been joined; free from yet another thread.
  remote_arg_t r = { (uintptr_t)o.p, 0 };
  pthread_t t2;
  TASK_CHECK(pthread_create(&t2, NULL, remote_release_thread, &r) == 0);
  TASK_CHECK(pthread_join(t2, NULL) == 0);
  TASK_CHECK(r.did_free == 1);    // freed from the receiving thread
  TASK_CHECK(mi_free_checked((uintptr_t)o.p) == MI_CHECKED_REJECTED);
  return 0;
}

// Two threads race to checked-free the same address; exactly one FREED and one
// REJECTED. The address must have no new allocation until both complete.
typedef struct {
  uintptr_t addr;
  cf_barrier_t* barrier;
  mi_checked_free_result_t result;
} race_arg_t;

static void* race_thread(void* varg) {
  race_arg_t* a = (race_arg_t*)varg;
  cf_barrier_wait(a->barrier);
  a->result = mi_free_checked(a->addr);
  return NULL;
}

static int case_concurrent_same_address(void) {
  // Use a large (singleton-page) object so the freed page is not shared with
  // unrelated small objects and the race below is exact.
  const size_t n = 128 * 1024;
  unsigned char* p = (unsigned char*)mi_malloc(n);
  TASK_CHECK(p != NULL);
  if (p == NULL) return 1;
  fill_pattern(p, n, 0x83);

  cf_barrier_t barrier;
  TASK_CHECK(cf_barrier_init(&barrier, 2) == 0);
  race_arg_t a = { (uintptr_t)p, &barrier, MI_CHECKED_REJECTED };
  race_arg_t b = { (uintptr_t)p, &barrier, MI_CHECKED_REJECTED };
  pthread_t t1, t2;
  TASK_CHECK(pthread_create(&t1, NULL, race_thread, &a) == 0);
  TASK_CHECK(pthread_create(&t2, NULL, race_thread, &b) == 0);
  TASK_CHECK(pthread_join(t1, NULL) == 0);
  TASK_CHECK(pthread_join(t2, NULL) == 0);
  cf_barrier_destroy(&barrier);

  unsigned freed = (a.result == MI_CHECKED_FREED) + (b.result == MI_CHECKED_FREED);
  unsigned rejected = (a.result == MI_CHECKED_REJECTED) + (b.result == MI_CHECKED_REJECTED);
  TASK_CHECK(freed == 1);
  TASK_CHECK(rejected == 1);
  // No new allocation happened in between; the address stays rejected.
  TASK_CHECK(mi_free_checked((uintptr_t)p) == MI_CHECKED_REJECTED);
  return 0;
}

// ------------------------------------------------------------------
// Registration table
// ------------------------------------------------------------------

const struct task_case task_cases[] = {
  { "addresses", "reject-candidates",         case_reject_candidates },
  { "addresses", "aligned-offset",            case_aligned_offset },
  { "addresses", "freed-and-reused",          case_freed_and_reused },
  { "lifecycle", "registration-failure",      case_registration_failure },
  { "lifecycle", "realloc",                   case_realloc },
  { "lifecycle", "plain-free-variants",       case_plain_free_variants },
  { "lifecycle", "delete-destroy",            case_delete_destroy },
  { "lifecycle", "metadata-reuse",            case_metadata_reuse },
  { "threads",   "remote-free-after-join",    case_remote_free },
  { "threads",   "concurrent-same-address",   case_concurrent_same_address },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
