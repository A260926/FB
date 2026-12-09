/* Tiny malloc-family interposer: prints the peak number of live heap bytes
 * to stderr when the process exits.  macOS only (dyld __interpose).
 *   cc -O2 -dynamiclib -o heappeak.dylib heappeak.c
 *   DYLD_INSERT_LIBRARIES=$PWD/heappeak.dylib ../squashfs-tools/unsquashfs -lln image.sqfs
 */
#include <stdlib.h>
#include <stdio.h>
#include <stdatomic.h>
#include <malloc/malloc.h>

static _Atomic long long live_b, peak_b;

static void bump(long long d)
{
	long long v = atomic_fetch_add(&live_b, d) + d;
	long long p = atomic_load(&peak_b);
	while (v > p && !atomic_compare_exchange_weak(&peak_b, &p, v));
}
static void *hp_malloc(size_t n) { void *p = malloc(n); if (p) bump(malloc_size(p)); return p; }
static void *hp_calloc(size_t a, size_t b) { void *p = calloc(a, b); if (p) bump(malloc_size(p)); return p; }
static void hp_free(void *p) { if (p) bump(-(long long)malloc_size(p)); free(p); }
static void *hp_realloc(void *p, size_t n)
{
	long long old = p ? (long long)malloc_size(p) : 0;
	void *q = realloc(p, n);
	if (q) bump((long long)malloc_size(q) - old);
	else if (p && n == 0) bump(-old);
	return q;
}

__attribute__((used, section("__DATA,__interpose"))) static const struct { const void *n, *o; } interposers[] = {
	{ (const void *)hp_malloc, (const void *)malloc },
	{ (const void *)hp_calloc, (const void *)calloc },
	{ (const void *)hp_free, (const void *)free },
	{ (const void *)hp_realloc, (const void *)realloc },
};

static void report(void) { fprintf(stderr, "heappeak: %.2f MiB\n", atomic_load(&peak_b) / 1048576.0); }
__attribute__((constructor)) static void init(void) { atexit(report); }
