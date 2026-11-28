/*
 * Bounded model-checking core for the failure atomicity of
 * evbuffer_add_buffer_reference() and evbuffer_remove_buffer().
 *
 * This header is included by test/buffer_atomic_contract.c (which runs
 * fixed seeds under the deterministic driver in task_support/) and by
 * test/buffer_atomic_fuzz.c (the LLVMFuzzerTestOneInput entry point).
 * It contains no main() and no test case registrations of its own.
 *
 * How it works:
 *
 *  - A controlled allocator is installed with event_set_mem_functions()
 *    before any libevent object exists.  It keeps a live-allocation
 *    ledger and can be armed to fail the Nth allocation inside a
 *    counting window.  The allocator itself never calls libevent.
 *
 *  - The model keeps, per evbuffer, an exact chain-level image: one
 *    model segment per real chain.  This is possible because every
 *    chain-creating operation used here has a deterministic chain
 *    layout (buffer contents are capped far below MIN_BUFFER_SIZE, so
 *    evbuffer_add() always merges into a mutable last chain, reference
 *    chains are never merged or split, and multicast/reference chains
 *    are immutable).  Per reference block the model tracks whether the
 *    home chain is alive and how many multicast children exist, which
 *    exactly determines when the block's cleanup callback may fire.
 *
 *  - Allocation faults are only armed around the two entry points
 *    covered by the fix (add_buffer_reference and remove_buffer).
 *    Every other operation follows the normal public contract.
 *
 *  - After every operation the real buffers are compared against the
 *    model: visible bytes, length, chain count, per-chain lengths, the
 *    addresses of block-backed chains, and the cleanup ledger.  On any
 *    mismatch the reporter is invoked with the seed, the operation
 *    index and the first differing field; the whole buffer contents
 *    are never dumped.
 */
#ifndef BUFFER_ATOMIC_MODEL_H_INCLUDED
#define BUFFER_ATOMIC_MODEL_H_INCLUDED

#include <event2/buffer.h>
#include <event2/buffer_compat.h>
#include <event2/event.h>

#include "evbuffer-internal.h"	/* MIN_BUFFER_SIZE, EVBUFFER_CHAIN_SIZE */

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

#define BAT_MAX_BUFS 5
#define BAT_MAX_BLOCKS 12
#define BAT_CONTENT_CAP 512
#define BAT_SEG_CAP 96
#define BAT_MAX_VECS (BAT_SEG_CAP + 2)
#define BAT_MAX_POOL 320

/* Payload capacity of a chain allocated by evbuffer_chain_new(). */
static size_t
bat_chain_cap(size_t size)
{
	size_t to_alloc;
	size += EVBUFFER_CHAIN_SIZE;
	if (size < EVBUFFER_CHAIN_MAX / 2) {
		to_alloc = MIN_BUFFER_SIZE;
		while (to_alloc < size)
			to_alloc <<= 1;
	} else {
		to_alloc = size;
	}
	return to_alloc - EVBUFFER_CHAIN_SIZE;
}

/* evbuffer_add()'s sizing for a chain that must be allocated. */
static size_t
bat_add_chain_cap(size_t last_capacity, size_t datlen)
{
	size_t to_alloc = last_capacity;
	if (to_alloc <= 2048 /* EVBUFFER_CHAIN_MAX_AUTO_SIZE/2 */)
		to_alloc <<= 1;
	if (datlen > to_alloc)
		to_alloc = datlen;
	return bat_chain_cap(to_alloc);
}

/* ------------------------------------------------------------------ */
/* Controlled allocator: ledger + bounded fault injector.              */
/* ------------------------------------------------------------------ */

static unsigned long bat_alloc_live;	/* currently live allocations */
static int bat_window_open;		/* counting window is open */
static unsigned long bat_window_allocs;	/* allocations inside window */
static unsigned long bat_fail_at;	/* 1-based index to fail, 0 = off */
static int bat_fault_hit;		/* set when a fault was injected */

static void *bat_malloc(size_t n)
{
	void *p;
	if (bat_window_open) {
		++bat_window_allocs;
		if (bat_fail_at && bat_window_allocs == bat_fail_at) {
			bat_fault_hit = 1;
			return NULL;
		}
	}
	p = malloc(n ? n : 1);
	if (p)
		++bat_alloc_live;
	return p;
}

static void *bat_realloc(void *old, size_t n)
{
	if (!old)
		return bat_malloc(n);
	if (bat_window_open) {
		++bat_window_allocs;
		if (bat_fail_at && bat_window_allocs == bat_fail_at) {
			bat_fault_hit = 1;
			return NULL;	/* old pointer stays valid */
		}
	}
	return realloc(old, n ? n : 1);
}

static void bat_free(void *p)
{
	if (p) {
		--bat_alloc_live;
		free(p);
	}
}

/* Model-side allocations that must also be accounted for (reference
 * blocks are freed by the cleanup callback, not by the model). */
static void *bat_tracked_malloc(size_t n)
{
	void *p = malloc(n ? n : 1);
	if (p)
		++bat_alloc_live;
	return p;
}

static void bat_tracked_free(void *p)
{
	if (p) {
		--bat_alloc_live;
		free(p);
	}
}

static int bat_allocator_installed;
static void bat_install_allocator(void)
{
	if (bat_allocator_installed)
		return;
	event_set_mem_functions(bat_malloc, bat_realloc, bat_free);
	bat_allocator_installed = 1;
}

static void bat_window_begin(void)
{
	bat_window_open = 1;
	bat_window_allocs = 0;
	bat_fault_hit = 0;
	bat_fail_at = 0;
}

static unsigned long bat_window_end(void)
{
	unsigned long n = bat_window_allocs;
	bat_window_open = 0;
	bat_fail_at = 0;
	return n;
}

static void bat_arm_fault(unsigned long n)
{
	bat_fail_at = n;
}

/* ------------------------------------------------------------------ */
/* Reference blocks with a checking cleanup callback.                  */
/* ------------------------------------------------------------------ */

struct bat_block {
	int used;
	unsigned char *data;	/* live referenced memory, NULL after cleanup */
	size_t len;
	int home_alive;		/* the home chain still exists somewhere */
	unsigned children;	/* live multicast chains referencing it */
	unsigned cleanups;	/* times the cleanup callback fired */
	unsigned bad;		/* cleanup saw a wrong pointer/length/identity */
};

static void bat_cleanup(const void *data, size_t len, void *arg)
{
	struct bat_block *b = arg;
	if (!b || data != (const void *)b->data || len != b->len || !b->data) {
		if (b)
			++b->bad;
		return;
	}
	++b->cleanups;
	bat_tracked_free(b->data);
	b->data = NULL;
}

static void bat_block_setup(struct bat_block *b, const unsigned char *bytes,
    size_t len)
{
	memset(b, 0, sizeof *b);
	b->data = bat_tracked_malloc(len);
	memcpy(b->data, bytes, len);
	b->len = len;
}

/* ------------------------------------------------------------------ */
/* The model.                                                          */
/* ------------------------------------------------------------------ */

enum bat_seg_kind { BAT_OWNED = 0, BAT_BLOCK = 1, BAT_MC_OWNED = 2,
	BAT_MC_BLOCK = 3 };

struct bat_seg {
	int kind;	/* enum bat_seg_kind */
	int block;	/* block id for BAT_BLOCK / BAT_MC_BLOCK, else -1 */
	int source;	/* source pool index for BAT_MC_*, else -1 */
	size_t len;	/* visible bytes (chain->off) */
	size_t capacity;	/* chain->buffer_len */
	size_t misalign;	/* chain->misalign (BAT_OWNED only) */
	int immutable;	/* EVBUFFER_IMMUTABLE (BAT_OWNED only) */
};

struct bat_buf {
	struct evbuffer *real;
	int in_use;	/* pool slot occupied */
	int zombie;	/* user-freed, kept alive by multicast children */
	unsigned mc_children;	/* live multicast chains sourced from here */
	struct bat_seg segs[BAT_SEG_CAP];
	int nsegs;
	size_t len;
	unsigned char bytes[BAT_CONTENT_CAP];
};

typedef void (*bat_report_fn)(void *ctx, const char *msg);

struct bat_model {
	bat_report_fn report;
	void *report_ctx;
	unsigned long long seed;
	unsigned long long rng;
	unsigned op_index;
	int last_op;	/* op class of the last step, for tracing */
	int failed;
	char err[384];

	struct bat_buf *pool;
	unsigned pool_size;
	unsigned pool_used;
	int cur[BAT_MAX_BUFS];

	struct bat_block blocks[BAT_MAX_BLOCKS];

	unsigned long ledger_base;
};

static void bat_fail(struct bat_model *m, const char *fmt, ...)
{
	va_list ap;
	int off;
	if (m->failed)
		return;
	m->failed = 1;
	off = snprintf(m->err, sizeof m->err, "seed=%llu op=%u ",
	    m->seed, m->op_index);
	if (off < 0)
		off = 0;
	if ((size_t)off < sizeof m->err) {
		va_start(ap, fmt);
		vsnprintf(m->err + off, sizeof m->err - (size_t)off, fmt, ap);
		va_end(ap);
	}
	m->err[sizeof m->err - 1] = '\0';
	if (m->report)
		m->report(m->report_ctx, m->err);
}

static unsigned long long bat_rand(struct bat_model *m)
{
	unsigned long long x = m->rng;
	x ^= x >> 12;
	x ^= x << 25;
	x ^= x >> 27;
	m->rng = x;
	return x * 0x2545F4914F6CDD1DULL;
}

static unsigned long bat_below(struct bat_model *m, unsigned long n)
{
	return n ? (unsigned long)(bat_rand(m) % n) : 0;
}

/* ---- pool management ---- */

static int bat_pool_alloc(struct bat_model *m)
{
	unsigned i;
	for (i = 0; i < m->pool_used; ++i) {
		if (!m->pool[i].in_use) {
			memset(&m->pool[i], 0, sizeof m->pool[i]);
			m->pool[i].in_use = 1;
			return (int)i;
		}
	}
	if (m->pool_used >= m->pool_size) {
		bat_fail(m, "pool exhausted");
		return -1;
	}
	i = m->pool_used++;
	memset(&m->pool[i], 0, sizeof m->pool[i]);
	m->pool[i].in_use = 1;
	return (int)i;
}

static void bat_destroy_buf(struct bat_model *m, int idx);

static void bat_source_decref(struct bat_model *m, int idx)
{
	struct bat_buf *s = &m->pool[idx];
	if (s->mc_children)
		--s->mc_children;
	if (s->zombie && s->mc_children == 0)
		bat_destroy_buf(m, idx);
}

static void bat_seg_died(struct bat_model *m, struct bat_seg *seg)
{
	if (seg->kind == BAT_BLOCK) {
		m->blocks[seg->block].home_alive = 0;
	} else if (seg->kind == BAT_MC_BLOCK) {
		struct bat_block *blk = &m->blocks[seg->block];
		if (blk->children)
			--blk->children;
		bat_source_decref(m, seg->source);
	} else if (seg->kind == BAT_MC_OWNED) {
		bat_source_decref(m, seg->source);
	}
}

static void bat_destroy_buf(struct bat_model *m, int idx)
{
	struct bat_buf *b = &m->pool[idx];
	int i;
	for (i = 0; i < b->nsegs; ++i)
		bat_seg_died(m, &b->segs[i]);
	b->nsegs = 0;
	b->len = 0;
	b->in_use = 0;
	b->zombie = 0;
	b->real = NULL;
}

/* The user freed the buffer: it either dies now or becomes a zombie
 * kept alive by the multicast chains referencing its chains. */
static void bat_model_buf_freed(struct bat_model *m, int idx)
{
	struct bat_buf *b = &m->pool[idx];
	if (b->mc_children == 0)
		bat_destroy_buf(m, idx);
	else
		b->zombie = 1;
}

/* ---- model state helpers ---- */

static int bat_has_mc(const struct bat_buf *b)
{
	int i;
	for (i = 0; i < b->nsegs; ++i) {
		if (b->segs[i].kind == BAT_MC_OWNED ||
		    b->segs[i].kind == BAT_MC_BLOCK)
			return 1;
	}
	return 0;
}

/* Would buffer 'from' reach buffer 'to' following holder->source
 * multicast edges?  Moving a multicast chain sourced at 'from' into
 * 'to' would then close a reference cycle that can never be released,
 * which is outside the supported contract; the model avoids it. */
static int bat_reaches(struct bat_model *m, int from, int to)
{
	unsigned char visited[BAT_MAX_POOL];
	int stack[BAT_MAX_POOL];
	int top = 0, i;
	if (from == to)
		return 1;
	memset(visited, 0, sizeof visited);
	visited[from] = 1;
	stack[top++] = from;
	while (top > 0) {
		int cur = stack[--top];
		struct bat_buf *b;
		if (cur < 0 || cur >= (int)m->pool_used)
			continue;
		b = &m->pool[cur];
		if (!b->in_use)
			continue;
		for (i = 0; i < b->nsegs; ++i) {
			int s;
			if (b->segs[i].kind != BAT_MC_OWNED &&
			    b->segs[i].kind != BAT_MC_BLOCK)
				continue;
			s = b->segs[i].source;
			if (s == to)
				return 1;
			if (s >= 0 && s < (int)m->pool_used && !visited[s]) {
				visited[s] = 1;
				stack[top++] = s;
			}
		}
	}
	return 0;
}

static int bat_seg_push(struct bat_model *m, struct bat_buf *b, int kind,
    int block, int source, size_t len, size_t capacity)
{
	struct bat_seg *s;
	if (b->nsegs >= BAT_SEG_CAP) {
		bat_fail(m, "segment overflow");
		return -1;
	}
	s = &b->segs[b->nsegs++];
	s->kind = kind;
	s->block = block;
	s->source = source;
	s->len = len;
	s->capacity = capacity;
	s->misalign = 0;
	s->immutable = 0;
	return 0;
}

/* Append an exact copy of an existing segment (a moved chain keeps its
 * kind, misalignment and immutability). */
static int bat_seg_push_copy(struct bat_model *m, struct bat_buf *b,
    const struct bat_seg *seg)
{
	struct bat_seg *s;
	if (b->nsegs >= BAT_SEG_CAP) {
		bat_fail(m, "segment overflow");
		return -1;
	}
	s = &b->segs[b->nsegs++];
	*s = *seg;
	return 0;
}

static void bat_seg_pop_front(struct bat_buf *b)
{
	if (b->nsegs > 0) {
		memmove(&b->segs[0], &b->segs[1],
		    (size_t)(b->nsegs - 1) * sizeof b->segs[0]);
		--b->nsegs;
	}
}

static void bat_bytes_remove_front(struct bat_buf *b, size_t n)
{
	if (n >= b->len) {
		b->len = 0;
		return;
	}
	memmove(b->bytes, b->bytes + n, b->len - n);
	b->len -= n;
}

/* Kill the model segments covering the first 'n' bytes of 'b',
 * shrinking a boundary segment.  Caller handles the bytes. */
static void bat_kill_front_segs(struct bat_model *m, struct bat_buf *b,
    size_t n)
{
	size_t rem = n;
	while (rem > 0 && b->nsegs > 0) {
		struct bat_seg *s = &b->segs[0];
		if (s->len <= rem) {
			rem -= s->len;
			bat_seg_died(m, s);
			bat_seg_pop_front(b);
		} else {
			s->len -= rem;
			s->misalign += rem;
			rem = 0;
		}
	}
}

/* ---- verification ---- */

static void bat_verify_all(struct bat_model *m)
{
	int i, j, k;
	for (i = 0; i < BAT_MAX_BUFS; ++i) {
		struct bat_buf *b = &m->pool[m->cur[i]];
		struct evbuffer_iovec vecs[BAT_MAX_VECS];
		unsigned char tmp[BAT_CONTENT_CAP];
		size_t len;
		int nvec;
		if (m->failed)
			return;
		len = evbuffer_get_length(b->real);
		if (len != b->len) {
			bat_fail(m, "buf %d length: got %lu want %lu", i,
			    (unsigned long)len, (unsigned long)b->len);
			return;
		}
		if (b->len) {
			if (evbuffer_copyout(b->real, tmp, b->len) !=
			    (ev_ssize_t)b->len) {
				bat_fail(m, "buf %d copyout failed", i);
				return;
			}
			if (memcmp(tmp, b->bytes, b->len) != 0) {
				size_t at;
				for (at = 0; at < b->len; ++at)
					if (tmp[at] != b->bytes[at])
						break;
				bat_fail(m,
				    "buf %d byte %u: got 0x%02x want 0x%02x",
				    i, (unsigned)at, tmp[at], b->bytes[at]);
				return;
			}
		}
		nvec = evbuffer_peek(b->real, -1, NULL, vecs, BAT_MAX_VECS);
		if (nvec != b->nsegs) {
			bat_fail(m, "buf %d chain count: got %d want %d", i,
			    nvec, b->nsegs);
			return;
		}
		for (j = 0; j < b->nsegs; ++j) {
			struct bat_seg *s = &b->segs[j];
			if (vecs[j].iov_len != s->len) {
				bat_fail(m,
				    "buf %d chain %d len: got %lu want %lu",
				    i, j, (unsigned long)vecs[j].iov_len,
				    (unsigned long)s->len);
				return;
			}
			if (s->kind == BAT_BLOCK || s->kind == BAT_MC_BLOCK) {
				struct bat_block *blk = &m->blocks[s->block];
				const void *want =
				    blk->data + (blk->len - s->len);
				if (vecs[j].iov_base != want) {
					bat_fail(m,
					    "buf %d chain %d address mismatch",
					    i, j);
					return;
				}
			}
		}
	}
	for (k = 0; k < BAT_MAX_BLOCKS; ++k) {
		struct bat_block *blk = &m->blocks[k];
		unsigned want;
		if (!blk->used)
			continue;
		want = (!blk->home_alive && blk->children == 0) ? 1 : 0;
		if (blk->cleanups != want) {
			bat_fail(m,
			    "block %d cleanups: got %u want %u "
			    "(home_alive=%d children=%u)",
			    k, blk->cleanups, want, blk->home_alive,
			    blk->children);
			return;
		}
		if (blk->bad) {
			bat_fail(m, "block %d cleanup arguments wrong", k);
			return;
		}
	}
}

/* ---- operations ---- */

static void bat_op_drain_slot(struct bat_model *m, int slot);

static void bat_op_add(struct bat_model *m)
{
	int slot = (int)bat_below(m, BAT_MAX_BUFS);
	struct bat_buf *b = &m->pool[m->cur[slot]];
	size_t n = 1 + bat_below(m, 32);
	unsigned char tmp[32];
	size_t i;
	struct bat_seg *last;
	if (b->len + n > BAT_CONTENT_CAP) {
		if (b->len == BAT_CONTENT_CAP) {
			bat_op_drain_slot(m, slot);
			return;
		}
		n = BAT_CONTENT_CAP - b->len;
	}
	if (b->nsegs >= BAT_SEG_CAP &&
	    b->segs[b->nsegs - 1].kind != BAT_OWNED) {
		bat_op_drain_slot(m, slot);
		return;
	}
	for (i = 0; i < n; ++i)
		tmp[i] = (unsigned char)bat_rand(m);
	if (evbuffer_add(b->real, tmp, n) != 0) {
		bat_fail(m, "evbuffer_add failed");
		return;
	}
	/* Mirror evbuffer_add()'s chain decisions exactly. */
	if (b->nsegs == 0) {
		if (bat_seg_push(m, b, BAT_OWNED, -1, -1, n,
			bat_chain_cap(n)) < 0)
			return;
	} else if ((last = &b->segs[b->nsegs - 1])->kind != BAT_OWNED ||
	    last->immutable) {
		/* the last chain is immutable: a new chain is allocated */
		if (bat_seg_push(m, b, BAT_OWNED, -1, -1, n,
			bat_add_chain_cap(last->capacity, n)) < 0)
			return;
	} else {
		size_t remain = last->capacity - last->misalign - last->len;
		if (remain >= n) {
			last->len += n;
		} else if (last->capacity - last->len >= n &&
		    last->len < last->capacity / 2 &&
		    last->len <= 2048 /* MAX_TO_REALIGN_IN_EXPAND */) {
			/* the chain is realigned to make room */
			last->misalign = 0;
			last->len += n;
		} else {
			/* the old chain is filled and a new one allocated */
			size_t rest;
			last->len += remain;
			rest = n - remain;
			if (bat_seg_push(m, b, BAT_OWNED, -1, -1, rest,
				bat_add_chain_cap(last->capacity, n)) < 0)
				return;
		}
	}
	memcpy(b->bytes + b->len, tmp, n);
	b->len += n;
}

static void bat_op_addref(struct bat_model *m)
{
	int k, slot;
	struct bat_buf *b;
	struct bat_block *blk;
	size_t blen, i;
	unsigned char tmp[24];
	for (k = 0; k < BAT_MAX_BLOCKS; ++k)
		if (!m->blocks[k].used)
			break;
	if (k == BAT_MAX_BLOCKS) {
		bat_op_add(m);
		return;
	}
	slot = (int)bat_below(m, BAT_MAX_BUFS);
	b = &m->pool[m->cur[slot]];
	blen = 1 + bat_below(m, 24);
	if (b->len + blen > BAT_CONTENT_CAP || b->nsegs >= BAT_SEG_CAP) {
		bat_op_add(m);
		return;
	}
	blk = &m->blocks[k];
	for (i = 0; i < blen; ++i)
		tmp[i] = (unsigned char)bat_rand(m);
	bat_block_setup(blk, tmp, blen);
	if (evbuffer_add_reference(b->real, blk->data, blen, bat_cleanup,
		blk) != 0) {
		bat_fail(m, "evbuffer_add_reference failed");
		return;
	}
	blk->used = 1;
	blk->home_alive = 1;
	if (bat_seg_push(m, b, BAT_BLOCK, k, -1, blen, blen) < 0)
		return;
	memcpy(b->bytes + b->len, tmp, blen);
	b->len += blen;
}

static void bat_op_addbufref(struct bat_model *m)
{
	int s_slot = (int)bat_below(m, BAT_MAX_BUFS);
	int d_slot = (int)bat_below(m, BAT_MAX_BUFS);
	int s_idx, d_idx, j, r, supported, expect_reject;
	struct bat_buf *src, *dst;
	if (bat_below(m, 10) == 0)
		d_slot = s_slot;	/* self reference: rejected */
	s_idx = m->cur[s_slot];
	d_idx = m->cur[d_slot];
	src = &m->pool[s_idx];
	dst = &m->pool[d_idx];
	expect_reject = (s_slot == d_slot) || bat_has_mc(src);
	supported = !expect_reject && src->len > 0;
	if (supported && (dst->nsegs + src->nsegs > BAT_SEG_CAP ||
		dst->len + src->len > BAT_CONTENT_CAP)) {
		bat_op_add(m);
		return;
	}
	if (supported && bat_below(m, 100) < 35)
		bat_arm_fault(1 + bat_below(m, 8));
	bat_window_begin();
	r = evbuffer_add_buffer_reference(dst->real, src->real);
	bat_window_end();
	if (src->len == 0) {
		/* the empty-source no-op is checked before any rejection */
		if (r != 0)
			bat_fail(m, "add_buffer_reference empty: got %d", r);
		if (bat_fault_hit)
			bat_fail(m, "add_buffer_reference empty hit fault");
		return;
	}
	if (expect_reject) {
		if (r != -1)
			bat_fail(m, "add_buffer_reference reject: got %d", r);
		if (bat_fault_hit)
			bat_fail(m, "add_buffer_reference reject hit fault");
		return;
	}
	if (r == 0) {
		if (bat_fault_hit) {
			bat_fail(m, "add_buffer_reference succeeded "
			    "despite injected fault");
			return;
		}
		for (j = 0; j < src->nsegs; ++j) {
			struct bat_seg *s = &src->segs[j];
			if (s->kind == BAT_OWNED) {
				if (bat_seg_push(m, dst, BAT_MC_OWNED, -1,
					s_idx, s->len, s->capacity) < 0)
					return;
			} else if (s->kind == BAT_BLOCK) {
				if (bat_seg_push(m, dst, BAT_MC_BLOCK,
					s->block, s_idx, s->len, s->capacity) < 0)
					return;
				++m->blocks[s->block].children;
			} else {
				bat_fail(m, "multicast segment in source");
				return;
			}
			/* every source chain becomes immutable */
			s->immutable = 1;
		}
		src->mc_children += (unsigned)src->nsegs;
		memcpy(dst->bytes + dst->len, src->bytes, src->len);
		dst->len += src->len;
	} else if (r == -1) {
		if (!bat_fault_hit)
			bat_fail(m, "add_buffer_reference failed "
			    "without injected fault");
		/* failure: nothing may have changed, verified by the sweep */
	} else {
		bat_fail(m, "add_buffer_reference returned %d", r);
	}
}

static void bat_op_remove(struct bat_model *m)
{
	int s_slot = (int)bat_below(m, BAT_MAX_BUFS);
	int d_slot = (int)bat_below(m, BAT_MAX_BUFS);
	int r;
	size_t datlen, expected, rem, n;
	struct bat_buf *src, *dst;
	if (bat_below(m, 10) == 0)
		d_slot = s_slot;	/* self transfer: a no-op */
	src = &m->pool[m->cur[s_slot]];
	dst = &m->pool[m->cur[d_slot]];
	datlen = bat_below(m, src->len + 9);
	expected = datlen < src->len ? datlen : src->len;
	if (s_slot != d_slot && datlen > 0 &&
	    (dst->nsegs + src->nsegs + 1 > BAT_SEG_CAP ||
		dst->len + expected > BAT_CONTENT_CAP)) {
		bat_op_add(m);
		return;
	}
	if (s_slot != d_slot && expected > 0) {
		/* Moving a multicast chain into a buffer that it
		 * (transitively) references would close a reference cycle
		 * that can never be released; do not form one. */
		size_t walk = 0;
		int j, cycle = 0;
		for (j = 0; j < src->nsegs && walk < expected; ++j) {
			struct bat_seg *s = &src->segs[j];
			if (walk + s->len > expected)
				break;	/* the boundary segment stays */
			walk += s->len;
			if ((s->kind == BAT_MC_OWNED ||
				s->kind == BAT_MC_BLOCK) &&
			    bat_reaches(m, s->source, m->cur[d_slot])) {
				cycle = 1;
				break;
			}
		}
		if (cycle) {
			bat_op_add(m);
			return;
		}
	}
	if (s_slot != d_slot && datlen > 0 && bat_below(m, 100) < 35)
		bat_arm_fault(1 + bat_below(m, 8));
	bat_window_begin();
	r = evbuffer_remove_buffer(src->real, dst->real, datlen);
	bat_window_end();
	if (s_slot == d_slot || datlen == 0) {
		if (r != 0)
			bat_fail(m, "remove_buffer no-op: got %d", r);
		if (bat_fault_hit)
			bat_fail(m, "remove_buffer no-op hit fault");
		return;
	}
	if (r == -1) {
		if (!bat_fault_hit)
			bat_fail(m, "remove_buffer failed without "
			    "injected fault");
		return;	/* nothing may have changed */
	}
	if (r != (int)expected) {
		bat_fail(m, "remove_buffer returned %d want %lu", r,
		    (unsigned long)expected);
		return;
	}
	if (bat_fault_hit) {
		bat_fail(m, "remove_buffer succeeded despite injected fault");
		return;
	}
	if (expected == 0)
		return;
	/* move whole segments, copy the boundary fragment */
	rem = expected;
	while (rem > 0) {
		struct bat_seg *s = &src->segs[0];
		if (s->len <= rem) {
			struct bat_seg moved = *s;
			if (bat_seg_push_copy(m, dst, &moved) < 0)
				return;
			rem -= s->len;
			bat_seg_pop_front(src);
		} else {
			if (bat_seg_push(m, dst, BAT_OWNED, -1, -1, rem,
				bat_chain_cap(rem)) < 0)
				return;
			s->len -= rem;
			s->misalign += rem;
			rem = 0;
		}
	}
	n = expected;
	memcpy(dst->bytes + dst->len, src->bytes, n);
	dst->len += n;
	bat_bytes_remove_front(src, n);
}

static void bat_op_drain_slot(struct bat_model *m, int slot)
{
	struct bat_buf *b = &m->pool[m->cur[slot]];
	size_t n = bat_below(m, b->len + 9);
	size_t kill = n < b->len ? n : b->len;
	if (evbuffer_drain(b->real, n) != 0) {
		bat_fail(m, "evbuffer_drain failed");
		return;
	}
	if (kill) {
		bat_kill_front_segs(m, b, kill);
		bat_bytes_remove_front(b, kill);
	}
}

static void bat_op_drain(struct bat_model *m)
{
	bat_op_drain_slot(m, (int)bat_below(m, BAT_MAX_BUFS));
}

static void bat_op_pullup(struct bat_model *m)
{
	int slot = (int)bat_below(m, BAT_MAX_BUFS);
	struct bat_buf *b = &m->pool[m->cur[slot]];
	size_t maxn, n;
	unsigned char *p;
	if (b->len == 0) {
		bat_op_add(m);
		return;
	}
	/* Multicast chains over owned parents have an unpredictable amount
	 * of free space, so only no-op pullups are modelled there. */
	maxn = bat_has_mc(b) ? b->segs[0].len : b->len;
	n = 1 + bat_below(m, maxn);
	p = evbuffer_pullup(b->real, (ev_ssize_t)n);
	if (!p) {
		bat_fail(m, "evbuffer_pullup(%lu) failed",
		    (unsigned long)n);
		return;
	}
	if (memcmp(p, b->bytes, n) != 0) {
		size_t at;
		for (at = 0; at < n; ++at)
			if (p[at] != b->bytes[at])
				break;
		bat_fail(m, "pullup byte %u: got 0x%02x want 0x%02x",
		    (unsigned)at, p[at], b->bytes[at]);
		return;
	}
	if (n <= b->segs[0].len)
		return;	/* no chain work needed */
	if (b->segs[0].kind == BAT_OWNED &&
	    b->segs[0].capacity - b->segs[0].misalign >= n) {
		/* the first chain has room and absorbs the pullup */
		struct bat_seg first = b->segs[0];
		size_t old = first.len;
		first.len = n;
		bat_seg_pop_front(b);
		bat_kill_front_segs(m, b, n - old);
		if (b->nsegs >= BAT_SEG_CAP) {
			bat_fail(m, "segment overflow");
			return;
		}
		++b->nsegs;
		memmove(&b->segs[1], &b->segs[0],
		    (size_t)(b->nsegs - 1) * sizeof b->segs[0]);
		b->segs[0] = first;
		return;
	}
	bat_kill_front_segs(m, b, n);
	if (b->nsegs >= BAT_SEG_CAP) {
		bat_fail(m, "segment overflow");
		return;
	}
	/* the pulled-up chain belongs at the front */
	++b->nsegs;
	memmove(&b->segs[1], &b->segs[0],
	    (size_t)(b->nsegs - 1) * sizeof b->segs[0]);
	b->segs[0].kind = BAT_OWNED;
	b->segs[0].block = -1;
	b->segs[0].source = -1;
	b->segs[0].len = n;
	b->segs[0].capacity = bat_chain_cap(n);
	b->segs[0].misalign = 0;
	b->segs[0].immutable = 0;
}

static void bat_op_freenew(struct bat_model *m)
{
	int slot = (int)bat_below(m, BAT_MAX_BUFS);
	int idx = m->cur[slot];
	int nidx;
	struct bat_buf *b = &m->pool[idx];
	evbuffer_free(b->real);
	b->real = NULL;
	bat_model_buf_freed(m, idx);
	nidx = bat_pool_alloc(m);
	if (nidx < 0)
		return;
	m->cur[slot] = nidx;
	b = &m->pool[nidx];
	b->real = evbuffer_new();
	if (!b->real) {
		bat_fail(m, "evbuffer_new failed");
		return;
	}
}

static void bat_step(struct bat_model *m)
{
	unsigned long roll = bat_below(m, 100);
	m->last_op = (int)(roll / 4);	/* rough op class for tracing */
	if (roll < 24)
		bat_op_add(m);
	else if (roll < 36)
		bat_op_addref(m);
	else if (roll < 52)
		bat_op_addbufref(m);
	else if (roll < 72)
		bat_op_remove(m);
	else if (roll < 84)
		bat_op_drain(m);
	else if (roll < 92)
		bat_op_pullup(m);
	else
		bat_op_freenew(m);
	if (!m->failed)
		bat_verify_all(m);
}

/* ---- driver ---- */

static void bat_model_init(struct bat_model *m, unsigned pool_extra,
    bat_report_fn rep, void *ctx)
{
	memset(m, 0, sizeof *m);
	m->report = rep;
	m->report_ctx = ctx;
	m->pool_size = BAT_MAX_BUFS + pool_extra + 1;
	if (m->pool_size > BAT_MAX_POOL)
		m->pool_size = BAT_MAX_POOL;
	m->pool = calloc(m->pool_size, sizeof(struct bat_buf));
	if (!m->pool) {
		fprintf(stderr, "buffer_atomic_model: out of memory\n");
		abort();
	}
	bat_install_allocator();
}

static void bat_model_finish(struct bat_model *m)
{
	int i, k;
	for (i = 0; i < BAT_MAX_BUFS; ++i) {
		int idx = m->cur[i];
		struct bat_buf *b = &m->pool[idx];
		if (!b->in_use || b->zombie)
			continue;
		evbuffer_free(b->real);
		b->real = NULL;
		bat_model_buf_freed(m, idx);
	}
	if (m->failed)
		return;
	for (k = 0; k < BAT_MAX_BLOCKS; ++k) {
		struct bat_block *blk = &m->blocks[k];
		if (!blk->used)
			continue;
		if (blk->cleanups != 1 || blk->bad) {
			bat_fail(m, "block %d final cleanups=%u bad=%u", k,
			    blk->cleanups, blk->bad);
			return;
		}
	}
	for (i = 0; i < (int)m->pool_used; ++i) {
		if (m->pool[i].in_use) {
			bat_fail(m, "pool entry %d still live", i);
			return;
		}
	}
	if (bat_alloc_live != m->ledger_base)
		bat_fail(m, "allocation ledger: %lu live, want %lu",
		    bat_alloc_live, m->ledger_base);
}

static void bat_model_run(struct bat_model *m, unsigned long long seed,
    unsigned nops)
{
	int i;
	m->seed = seed;
	m->rng = seed ? seed : 0x9e3779b97f4a7c15ULL;
	m->op_index = 0;
	m->ledger_base = bat_alloc_live;
	for (i = 0; i < BAT_MAX_BUFS; ++i) {
		int idx = bat_pool_alloc(m);
		struct bat_buf *b;
		if (idx < 0)
			return;
		m->cur[i] = idx;
		b = &m->pool[idx];
		b->real = evbuffer_new();
		if (!b->real) {
			bat_fail(m, "evbuffer_new failed");
			return;
		}
	}
	for (m->op_index = 0; m->op_index < nops && !m->failed;
	     ++m->op_index)
		bat_step(m);
	bat_model_finish(m);
}

static void bat_model_free(struct bat_model *m)
{
	free(m->pool);
	m->pool = NULL;
}

#endif /* BUFFER_ATOMIC_MODEL_H_INCLUDED */
