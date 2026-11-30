#include "../task_support/check.h"
#include "tlsf.h"

#include <sanitizer/asan_interface.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/wait.h>

#define ARENA_BYTES (1u << 16)

/*
** Keep the AddressSanitizer reports self-contained (numeric stack frames)
** so the faulting child processes never depend on an external symbolizer
** being spawnable. Detection and the report banner are unaffected. The
** ASAN_OPTIONS environment variable, where present, still overrides this.
*/
const char* __asan_default_options(void)
{
	return "symbolize=0:abort_on_error=1:detect_leaks=0";
}

/* A backing arena plus the TLSF instance built inside it. */
struct fixture
{
	void* arena;
	tlsf_t tlsf;
};

static struct fixture make_fixture(void)
{
	struct fixture f;
	f.arena = malloc(ARENA_BYTES);
	f.tlsf = tlsf_create_with_pool(f.arena, ARENA_BYTES);
	return f;
}

static void destroy_fixture(struct fixture* f)
{
	tlsf_destroy(f->tlsf);
	/* Pools restore their storage on destroy; make the whole arena plain
	** again before handing it back to the system allocator. */
	__asan_unpoison_memory_region(f->arena, ARENA_BYTES);
	free(f->arena);
}

/* Every requested byte is reachable and everything after it is poisoned. */
static void fill_live(unsigned char* p, size_t n)
{
	size_t i;
	for (i = 0; i < n; ++i)
	{
		p[i] = (unsigned char)(i * 7 + 3);
	}
}

static int check_live_bounds(unsigned char* p, size_t n)
{
	size_t i;
	for (i = 0; i < n; ++i)
	{
		TASK_CHECK(!__asan_address_is_poisoned(p + i));
		TASK_CHECK(p[i] == (unsigned char)(i * 7 + 3));
	}
	/* At least an 8-byte poisoned redzone follows the request. */
	TASK_CHECK(__asan_address_is_poisoned(p + n));
	TASK_CHECK(__asan_address_is_poisoned(p + n + 7));
	return 0;
}

/* ------------------------------------------------------------------ */
/* bounds group                                                        */
/* ------------------------------------------------------------------ */

static int bounds_sizes(void)
{
	static const size_t sizes[] = {1, 7, 8, 9, 31};
	unsigned k;
	struct fixture f = make_fixture();
	TASK_CHECK(f.arena && f.tlsf);

	for (k = 0; k < sizeof(sizes) / sizeof(sizes[0]); ++k)
	{
		const size_t n = sizes[k];
		unsigned char* p = tlsf_malloc(f.tlsf, n);
		TASK_CHECK(p != 0);
		TASK_CHECK(tlsf_requested_size(p) == n);
		fill_live(p, n);
		TASK_CHECK(check_live_bounds(p, n) == 0);
		tlsf_free(f.tlsf, p);
		/* The whole former request area, including the borrowed link
		** words at the start, is inaccessible after free. */
		TASK_CHECK(__asan_address_is_poisoned(p));
		TASK_CHECK(__asan_address_is_poisoned(p + (n > 1 ? n / 2 : 0)));
	}

	destroy_fixture(&f);
	return 0;
}

static int bounds_alignments(void)
{
	static const size_t aligns[] = {64, 256};
	unsigned k;
	struct fixture f = make_fixture();
	TASK_CHECK(f.arena && f.tlsf);

	for (k = 0; k < sizeof(aligns) / sizeof(aligns[0]); ++k)
	{
		const size_t align = aligns[k];
		/* A small live neighbour forces the free block to begin away from
		** the alignment boundary, exercising the leading-prefix split. */
		unsigned char* neighbour = tlsf_malloc(f.tlsf, 1);
		unsigned char* p;
		TASK_CHECK(neighbour != 0);
		neighbour[0] = 0x5a;

		p = tlsf_memalign(f.tlsf, align, 33);
		TASK_CHECK(p != 0);
		TASK_CHECK(((uintptr_t)p % align) == 0);
		TASK_CHECK(tlsf_requested_size(p) == 33);
		fill_live(p, 33);
		TASK_CHECK(check_live_bounds(p, 33) == 0);
		/* The alignment gap (the freed leading prefix) must not have been
		** left fully addressable: somewhere in the aligned span before the
		** user pointer there must be a poisoned byte. */
		{
			int gap_poison = 0;
			size_t off;
			for (off = 1; off <= align; ++off)
			{
				if (__asan_address_is_poisoned(p - off)) { gap_poison = 1; break; }
			}
			TASK_CHECK(gap_poison);
		}
		TASK_CHECK(neighbour[0] == 0x5a);
		tlsf_free(f.tlsf, p);
		TASK_CHECK(__asan_address_is_poisoned(p));
		tlsf_free(f.tlsf, neighbour);
	}

	destroy_fixture(&f);
	return 0;
}

static int bounds_null_query(void)
{
	struct fixture f = make_fixture();
	TASK_CHECK(f.arena && f.tlsf);
	TASK_CHECK(tlsf_requested_size(NULL) == 0);
	destroy_fixture(&f);
	return 0;
}

/* ------------------------------------------------------------------ */
/* realloc group                                                       */
/* ------------------------------------------------------------------ */

static int realloc_shrink_grow(void)
{
	struct fixture f = make_fixture();
	unsigned char* p;
	unsigned char* q;
	int i;
	TASK_CHECK(f.arena && f.tlsf);

	p = tlsf_malloc(f.tlsf, 64);
	TASK_CHECK(p != 0);
	memset(p, 0xAB, 64);

	/* Shrink in place: request boundary moves, tail becomes poisoned. */
	p = tlsf_realloc(f.tlsf, p, 16);
	TASK_CHECK(p != 0);
	TASK_CHECK(tlsf_requested_size(p) == 16);
	for (i = 0; i < 16; ++i) TASK_CHECK(p[i] == 0xAB);
	TASK_CHECK(!__asan_address_is_poisoned(p + 15));
	TASK_CHECK(__asan_address_is_poisoned(p + 16));

	/* Grow: only the smaller request length is copied. */
	q = tlsf_malloc(f.tlsf, 20);
	TASK_CHECK(q != 0);
	memset(q, 0x77, 20);
	q = tlsf_realloc(f.tlsf, q, 200);
	TASK_CHECK(q != 0);
	TASK_CHECK(tlsf_requested_size(q) == 200);
	for (i = 0; i < 20; ++i) TASK_CHECK(q[i] == 0x77);
	TASK_CHECK(!__asan_address_is_poisoned(q + 199));
	TASK_CHECK(__asan_address_is_poisoned(q + 200));

	destroy_fixture(&f);
	return 0;
}

static int realloc_failure_preserve(void)
{
	struct fixture f = make_fixture();
	unsigned char* p;
	unsigned char* failed;
	int i;
	TASK_CHECK(f.arena && f.tlsf);

	p = tlsf_malloc(f.tlsf, 40);
	TASK_CHECK(p != 0);
	memset(p, 0x3C, 40);
	p = tlsf_realloc(f.tlsf, p, 200);
	TASK_CHECK(p != 0);
	TASK_CHECK(tlsf_requested_size(p) == 200);

	/* A request larger than the whole pool must fail and leave the old
	** object's content, request length and accessibility untouched. */
	failed = tlsf_realloc(f.tlsf, p, ARENA_BYTES * 2);
	TASK_CHECK(failed == 0);
	TASK_CHECK(tlsf_requested_size(p) == 200);
	for (i = 0; i < 40; ++i) TASK_CHECK(p[i] == 0x3C);
	TASK_CHECK(!__asan_address_is_poisoned(p + 199));
	TASK_CHECK(__asan_address_is_poisoned(p + 200));

	destroy_fixture(&f);
	return 0;
}

static int realloc_zero_contract(void)
{
	struct fixture f = make_fixture();
	unsigned char* p;
	TASK_CHECK(f.arena && f.tlsf);

	/* NULL pointer behaves like malloc. */
	p = tlsf_realloc(f.tlsf, NULL, 30);
	TASK_CHECK(p != 0);
	TASK_CHECK(tlsf_requested_size(p) == 30);
	fill_live(p, 30);
	TASK_CHECK(check_live_bounds(p, 30) == 0);

	/* Zero size behaves like free. */
	TASK_CHECK(tlsf_realloc(f.tlsf, p, 0) == 0);
	TASK_CHECK(__asan_address_is_poisoned(p));
	TASK_CHECK(tlsf_requested_size(p) == 0);

	destroy_fixture(&f);
	return 0;
}

/* ------------------------------------------------------------------ */
/* freelist group                                                      */
/* ------------------------------------------------------------------ */

static int freelist_merge_and_diag(void)
{
	struct fixture f = make_fixture();
	unsigned char* x;
	unsigned char* y;
	unsigned char* z;
	TASK_CHECK(f.arena && f.tlsf);

	/* Free the middle first, then both neighbours: exercises merge-next
	** and merge-prev plus list removal/insertion. */
	x = tlsf_malloc(f.tlsf, 50);
	y = tlsf_malloc(f.tlsf, 50);
	z = tlsf_malloc(f.tlsf, 50);
	TASK_CHECK(x && y && z);
	tlsf_free(f.tlsf, y);
	tlsf_free(f.tlsf, x);
	tlsf_free(f.tlsf, z);

	/* Diagnostics must report no inconsistency. */
	TASK_CHECK(tlsf_check(f.tlsf) == 0);
	TASK_CHECK(tlsf_check_pool(tlsf_get_pool(f.tlsf)) == 0);

	/* The merged space must still be usable through the normal path. */
	x = tlsf_malloc(f.tlsf, 120);
	TASK_CHECK(x != 0);
	TASK_CHECK(tlsf_requested_size(x) == 120);
	fill_live(x, 120);
	TASK_CHECK(check_live_bounds(x, 120) == 0);
	tlsf_free(f.tlsf, x);

	destroy_fixture(&f);
	return 0;
}

struct walk_state
{
	int used;
	int free;
};

static void walk_counter(void* ptr, size_t size, int used, void* user)
{
	struct walk_state* s = (struct walk_state*)user;
	(void)ptr;
	(void)size;
	if (used) ++s->used; else ++s->free;
}

static int freelist_walker_shadow(void)
{
	struct fixture f = make_fixture();
	unsigned char* live;
	unsigned char* dead;
	struct walk_state s;
	TASK_CHECK(f.arena && f.tlsf);

	live = tlsf_malloc(f.tlsf, 48);
	dead = tlsf_malloc(f.tlsf, 48);
	TASK_CHECK(live && dead);
	TASK_CHECK(tlsf_block_size(live) >= 48);
	tlsf_free(f.tlsf, dead);

	s.used = 0;
	s.free = 0;
	tlsf_walk_pool(tlsf_get_pool(f.tlsf), walk_counter, &s);
	TASK_CHECK(s.used >= 1);
	TASK_CHECK(s.free >= 1);

	/* Walking must not leave a free block's body accessible, and the live
	** object stays fully addressable. */
	TASK_CHECK(__asan_address_is_poisoned(dead));
	TASK_CHECK(__asan_address_is_poisoned(dead + 24));
	TASK_CHECK(!__asan_address_is_poisoned(live + 47));
	TASK_CHECK(tlsf_block_size(live) >= 48);

	tlsf_free(f.tlsf, live);
	destroy_fixture(&f);
	return 0;
}

static int freelist_memalign_prefix(void)
{
	struct fixture f = make_fixture();
	unsigned char* neighbour;
	unsigned char* aligned;
	int i;
	TASK_CHECK(f.arena && f.tlsf);

	neighbour = tlsf_malloc(f.tlsf, 24);
	TASK_CHECK(neighbour != 0);
	memset(neighbour, 0x33, 24);

	aligned = tlsf_memalign(f.tlsf, 128, 60);
	TASK_CHECK(aligned != 0);
	TASK_CHECK(((uintptr_t)aligned % 128) == 0);
	TASK_CHECK(tlsf_requested_size(aligned) == 60);
	memset(aligned, 0x44, 60);

	/* Neighbour content survives the prefix split, and the diagnostics
	** see a well-formed heap. */
	for (i = 0; i < 24; ++i) TASK_CHECK(neighbour[i] == 0x33);
	TASK_CHECK(tlsf_check(f.tlsf) == 0);
	TASK_CHECK(tlsf_check_pool(tlsf_get_pool(f.tlsf)) == 0);

	tlsf_free(f.tlsf, aligned);
	tlsf_free(f.tlsf, neighbour);
	destroy_fixture(&f);
	return 0;
}

static int freelist_exhaustion(void)
{
	struct fixture f = make_fixture();
	unsigned char* p;
	TASK_CHECK(f.arena && f.tlsf);

	p = tlsf_malloc(f.tlsf, ARENA_BYTES * 2);
	TASK_CHECK(p == 0);

	/* A feasible allocation still succeeds after the failed request. */
	p = tlsf_malloc(f.tlsf, 16);
	TASK_CHECK(p != 0);
	TASK_CHECK(tlsf_requested_size(p) == 16);
	p[15] = 1;
	TASK_CHECK(__asan_address_is_poisoned(p + 16));
	tlsf_free(f.tlsf, p);
	TASK_CHECK(tlsf_check(f.tlsf) == 0);

	destroy_fixture(&f);
	return 0;
}

static int freelist_pool_readd(void)
{
	void* arena = malloc(ARENA_BYTES);
	tlsf_t tlsf;
	pool_t pool;
	unsigned char* p;
	TASK_CHECK(arena != 0);

	tlsf = tlsf_create(arena);
	TASK_CHECK(tlsf != 0);
	pool = tlsf_add_pool(tlsf, (char*)arena + tlsf_size(),
		ARENA_BYTES - tlsf_size());
	TASK_CHECK(pool != 0);

	p = tlsf_malloc(tlsf, 12);
	TASK_CHECK(p != 0);
	p[11] = 7;
	tlsf_free(tlsf, p);

	/* The pool must be empty (single free block) before removal. */
	TASK_CHECK(tlsf_check(tlsf) == 0);
	tlsf_remove_pool(tlsf, pool);

	/* Removal restores accessibility of the managed storage. */
	TASK_CHECK(!__asan_address_is_poisoned((char*)pool + 64));

	/* Re-add the same region and allocate from it again. */
	pool = tlsf_add_pool(tlsf, pool, ARENA_BYTES - tlsf_size());
	TASK_CHECK(pool != 0);
	p = tlsf_malloc(tlsf, 12);
	TASK_CHECK(p != 0);
	TASK_CHECK(tlsf_requested_size(p) == 12);
	p[11] = 1;
	TASK_CHECK(__asan_address_is_poisoned(p + 12));
	tlsf_free(tlsf, p);

	tlsf_destroy(tlsf);
	__asan_unpoison_memory_region(arena, ARENA_BYTES);
	free(arena);
	return 0;
}

/* ------------------------------------------------------------------ */
/* reports group: real faults in separate child processes              */
/* ------------------------------------------------------------------ */

enum fault_mode
{
	FAULT_TAIL = 0,
	FAULT_FREED_FIRST = 1,
	FAULT_FREED_MIDDLE = 2
};

static void fault_child(int mode)
{
	void* arena = malloc(ARENA_BYTES);
	tlsf_t tlsf = tlsf_create_with_pool(arena, ARENA_BYTES);
	unsigned char* p;
	unsigned char* target;
	char line[64];
	int n;

	if (!arena || !tlsf) _exit(10);

	if (mode == FAULT_TAIL)
	{
		n = 9;
		p = tlsf_malloc(tlsf, (size_t)n);
		if (!p) _exit(11);
		fill_live(p, (size_t)n);
		target = p + n;                 /* one byte past the request */
	}
	else if (mode == FAULT_FREED_FIRST)
	{
		n = 9;
		p = tlsf_malloc(tlsf, (size_t)n);
		if (!p) _exit(11);
		fill_live(p, (size_t)n);
		tlsf_free(tlsf, p);
		target = p;                     /* first byte of freed body */
	}
	else
	{
		n = 31;
		p = tlsf_malloc(tlsf, (size_t)n);
		if (!p) _exit(11);
		fill_live(p, (size_t)n);
		tlsf_free(tlsf, p);
		target = p + n / 2;             /* middle of freed body */
	}

	n = snprintf(line, sizeof(line), "TARGET 0x%llx\n",
		(unsigned long long)(uintptr_t)target);
	if (write(STDERR_FILENO, line, (size_t)n) != n) _exit(12);

	/* This write must be intercepted by ASan. */
	*target = (unsigned char)0xD7;
	_exit(0); /* unreachable when the check works */
}

/*
** Runs fault_child in its own process and requires a genuine AddressSanitizer
** report whose faulting address equals the child's target. A plain crash
** (no ASan banner) fails the case.
*/
static int expect_asan_report(int mode)
{
	int fds[2];
	pid_t pid;
	int status;
	char buf[4096];
	size_t len = 0;
	ssize_t r;
	unsigned long long reported = 0;
	unsigned long long expected = 0;
	int saw_banner = 0;
	int saw_write = 0;
	char* banner;
	char* write_line;

	setenv("ASAN_OPTIONS", "detect_leaks=0:symbolize=0:abort_on_error=1", 1);
	TASK_CHECK(pipe(fds) == 0);

	pid = fork();
	TASK_CHECK(pid >= 0);
	if (pid == 0)
	{
		/* The child inherits the parent's buffered stdout; redirect it away
		** so the (aborting) child never replays that buffer into the test
		** log. Only stderr carries the ASan report we inspect. */
		int devnull = open("/dev/null", O_WRONLY);
		if (devnull >= 0)
		{
			dup2(devnull, STDOUT_FILENO);
			close(devnull);
		}
		close(fds[0]);
		dup2(fds[1], STDERR_FILENO);
		close(fds[1]);
		fault_child(mode);
		_exit(0);
	}

	close(fds[1]);
	while (len < sizeof(buf) - 1 && (r = read(fds[0], buf + len, sizeof(buf) - 1 - len)) > 0)
	{
		len += (size_t)r;
	}
	buf[len] = '\0';
	close(fds[0]);

	TASK_CHECK(waitpid(pid, &status, 0) == pid);
	/* The child must have terminated abnormally, not exited cleanly. */
	TASK_CHECK(!WIFEXITED(status) || WEXITSTATUS(status) != 0);

	banner = strstr(buf, "ERROR: AddressSanitizer");
	saw_banner = banner != 0;
	write_line = strstr(buf, "WRITE of size 1 at 0x");
	saw_write = write_line != 0 &&
		sscanf(write_line, "WRITE of size 1 at 0x%llx", &reported) == 1;
	TASK_CHECK(saw_banner);
	TASK_CHECK(saw_write);
	TASK_CHECK(strstr(buf, "TARGET 0x") != 0 &&
		sscanf(strstr(buf, "TARGET 0x"), "TARGET 0x%llx", &expected) == 1);
	TASK_CHECK(expected != 0 && reported == expected);

	return 0;
}

static int reports_tail_write(void)
{
	TASK_CHECK(expect_asan_report(FAULT_TAIL) == 0);
	return 0;
}

static int reports_freed_first(void)
{
	TASK_CHECK(expect_asan_report(FAULT_FREED_FIRST) == 0);
	return 0;
}

static int reports_freed_middle(void)
{
	TASK_CHECK(expect_asan_report(FAULT_FREED_MIDDLE) == 0);
	return 0;
}

/* ------------------------------------------------------------------ */

const struct task_case task_cases[] =
{
	{"bounds", "sizes", bounds_sizes},
	{"bounds", "alignments", bounds_alignments},
	{"bounds", "null_query", bounds_null_query},

	{"realloc", "shrink_grow", realloc_shrink_grow},
	{"realloc", "failure_preserve", realloc_failure_preserve},
	{"realloc", "zero_contract", realloc_zero_contract},

	{"freelist", "merge_and_diag", freelist_merge_and_diag},
	{"freelist", "walker_shadow", freelist_walker_shadow},
	{"freelist", "memalign_prefix", freelist_memalign_prefix},
	{"freelist", "exhaustion", freelist_exhaustion},
	{"freelist", "pool_readd", freelist_pool_readd},

	{"reports", "tail_write", reports_tail_write},
	{"reports", "freed_first", reports_freed_first},
	{"reports", "freed_middle", reports_freed_middle},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
