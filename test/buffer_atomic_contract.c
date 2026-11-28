/*
 * Failure-atomicity contract tests for evbuffer_add_buffer_reference()
 * and evbuffer_remove_buffer().
 *
 * Registered groups (consumed by task_support/driver.c):
 *   reference  - evbuffer_add_buffer_reference(): success semantics,
 *                per-allocation failure points, rejections, lifecycles.
 *   transfer   - evbuffer_remove_buffer(): partial/full transfers with
 *                empty/plain/immutable destinations, zero-copy proofs,
 *                shared sources, endpoint frees, rejections.
 *   callbacks  - change-callback accounting in synchronous and
 *                deferred (evbuffer_defer_callbacks) modes.
 *   model      - bounded randomized model regression over fixed seeds
 *                (shares its engine with test/buffer_atomic_fuzz.c).
 *
 * Every case installs the controlled allocator from
 * test/buffer_atomic_model.h before any libevent object exists, measures
 * the allocations of a successful operation, and then fails the 1st,
 * 2nd, ... last allocation each from a fresh equivalent state.  No
 * allocation count is hardcoded; counts are measured per run.
 */

#include "task_support/check.h"

#include "buffer_atomic_model.h"

#include <event2/buffer.h>
#include <event2/event.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Shared deterministic-side helpers.                                  */
/* ------------------------------------------------------------------ */

static int det_failed;

static int
det_check(int value, const char *expr, const char *file, int line)
{
	if (!task_check(value, expr, file, line))
		det_failed = 1;
	return value;
}
#define DET_CHECK(x) det_check(!!(x), #x, __FILE__, __LINE__)

static int det_warmed;
static void
det_init(void)
{
	struct evbuffer *warm;
	bat_install_allocator();
	if (det_warmed)
		return;
	det_warmed = 1;
	/* settle any one-time library allocations before ledgers snap */
	warm = evbuffer_new();
	if (warm) {
		evbuffer_add(warm, "warm", 4);
		evbuffer_free(warm);
	}
}

/* Snapshot of visible bytes and view (iovec) addresses of a buffer. */
#define SNAP_VECS 24
struct buf_snap {
	size_t len;
	unsigned char bytes[BAT_CONTENT_CAP];
	int nvec;
	struct evbuffer_iovec vec[SNAP_VECS];
};

static void
snap_take(struct buf_snap *s, struct evbuffer *b)
{
	int i;
	size_t off = 0;
	memset(s, 0, sizeof *s);
	s->len = evbuffer_get_length(b);
	if (s->len > BAT_CONTENT_CAP) {
		DET_CHECK(s->len <= BAT_CONTENT_CAP);
		s->len = BAT_CONTENT_CAP;
	}
	/* read through the view: works on frozen buffers, and validates
	 * the chain layout against the visible length */
	s->nvec = evbuffer_peek(b, -1, NULL, s->vec, SNAP_VECS);
	for (i = 0; i < s->nvec && off < s->len; ++i) {
		size_t n = s->vec[i].iov_len;
		if (n > s->len - off)
			n = s->len - off;
		memcpy(s->bytes + off, s->vec[i].iov_base, n);
		off += n;
	}
	DET_CHECK(off == s->len);
}

static int
snap_eq(const struct buf_snap *a, const struct buf_snap *b)
{
	int i;
	if (a->len != b->len || a->nvec != b->nvec)
		return 0;
	if (a->len && memcmp(a->bytes, b->bytes, a->len) != 0)
		return 0;
	for (i = 0; i < a->nvec; ++i) {
		if (a->vec[i].iov_base != b->vec[i].iov_base ||
		    a->vec[i].iov_len != b->vec[i].iov_len)
			return 0;
	}
	return 1;
}

/* Recording change callback: only records what it sees. */
struct cb_rec {
	unsigned calls;
	size_t total_added;
	size_t total_deleted;
	size_t last_orig;
	size_t last_added;
	size_t last_deleted;
};

static void
rec_cb(struct evbuffer *buf, const struct evbuffer_cb_info *info, void *arg)
{
	struct cb_rec *r = arg;
	(void)buf;
	++r->calls;
	r->total_added += info->n_added;
	r->total_deleted += info->n_deleted;
	r->last_orig = info->orig_size;
	r->last_added = info->n_added;
	r->last_deleted = info->n_deleted;
}

/* ------------------------------------------------------------------ */
/* reference group: a source of three independent reference blocks,    */
/* two pre-existing shared targets, and a destination with a prefix.   */
/* ------------------------------------------------------------------ */

#define REF_NBLOCKS 3

struct ref_state {
	struct evbuffer *src;
	struct evbuffer *t1;
	struct evbuffer *t2;
	struct evbuffer *dst;
	struct bat_block blk[REF_NBLOCKS];
	size_t blk_len[REF_NBLOCKS];
	size_t total;
	struct cb_rec dst_cb;
	struct cb_rec src_cb;
};

static const unsigned char ref_content[REF_NBLOCKS][8] = {
	"ALPHA", "BETABET", "GAMMA!"
};
static const size_t ref_content_len[REF_NBLOCKS] = { 5, 7, 6 };

static int
ref_state_setup(struct ref_state *st, int with_cbs)
{
	int i;
	memset(st, 0, sizeof *st);
	st->src = evbuffer_new();
	st->t1 = evbuffer_new();
	st->t2 = evbuffer_new();
	st->dst = evbuffer_new();
	if (!DET_CHECK(st->src && st->t1 && st->t2 && st->dst))
		return -1;
	st->total = 0;
	for (i = 0; i < REF_NBLOCKS; ++i) {
		size_t n = ref_content_len[i];
		bat_block_setup(&st->blk[i], ref_content[i], n);
		st->blk_len[i] = n;
		st->total += n;
		if (!DET_CHECK(evbuffer_add_reference(st->src, st->blk[i].data,
			n, bat_cleanup, &st->blk[i]) == 0))
			return -1;
		st->blk[i].used = 1;
		st->blk[i].home_alive = 1;
	}
	/* two targets already sharing the source */
	if (!DET_CHECK(evbuffer_add_buffer_reference(st->t1, st->src) == 0))
		return -1;
	if (!DET_CHECK(evbuffer_add_buffer_reference(st->t2, st->src) == 0))
		return -1;
	/* the destination carries a prefix of its own */
	if (!DET_CHECK(evbuffer_add(st->dst, "PFX", 3) == 0))
		return -1;
	if (with_cbs) {
		evbuffer_add_cb(st->dst, rec_cb, &st->dst_cb);
		evbuffer_add_cb(st->src, rec_cb, &st->src_cb);
	}
	return 0;
}

/* Expected full contents of dst after a successful reference. */
static void
ref_expect_dst(const struct ref_state *st, unsigned char *out, size_t *n)
{
	int i;
	(void)st;
	memcpy(out, "PFX", 3);
	*n = 3;
	for (i = 0; i < REF_NBLOCKS; ++i) {
		memcpy(out + *n, ref_content[i], ref_content_len[i]);
		*n += ref_content_len[i];
	}
}

static int
ref_check_shared_views(const struct ref_state *st, struct evbuffer *who,
    size_t base_off)
{
	/* The shared chains must point at the original block storage. */
	struct evbuffer_iovec vec[SNAP_VECS];
	int nvec, i;
	size_t off = 0;
	nvec = evbuffer_peek(who, -1, NULL, vec, SNAP_VECS);
	for (i = 0; i < nvec; ++i) {
		int b;
		for (b = 0; b < REF_NBLOCKS; ++b) {
			if (vec[i].iov_base == st->blk[b].data &&
			    vec[i].iov_len == st->blk_len[b])
				break;
		}
		if (off >= base_off && b == REF_NBLOCKS)
			return 0;
		off += vec[i].iov_len;
	}
	return 1;
}

static void
ref_state_teardown(struct ref_state *st)
{
	/* Interleaved frees: targets and source in mixed order. */
	if (st->t2)
		evbuffer_free(st->t2);
	if (st->dst)
		evbuffer_free(st->dst);
	if (st->src)
		evbuffer_free(st->src);
	if (st->t1)
		evbuffer_free(st->t1);
	st->src = st->t1 = st->t2 = st->dst = NULL;
}

static int
ref_blocks_cleaned_once(const struct ref_state *st)
{
	int i;
	for (i = 0; i < REF_NBLOCKS; ++i) {
		if (st->blk[i].cleanups != 1 || st->blk[i].bad)
			return 0;
	}
	return 1;
}

static int
ref_blocks_not_cleaned(const struct ref_state *st)
{
	int i;
	for (i = 0; i < REF_NBLOCKS; ++i) {
		if (st->blk[i].cleanups != 0 || st->blk[i].bad)
			return 0;
	}
	return 1;
}

/* reference: success semantics of a shared snapshot. */
static int
case_ref_success(void)
{
	struct ref_state st;
	unsigned char expect[64];
	size_t expect_len = 0;
	unsigned long ledger;
	unsigned char tmp[64];
	int i;

	det_init();
	det_failed = 0;
	ledger = bat_alloc_live;
	if (ref_state_setup(&st, 1) < 0)
		return 1;

	TASK_CHECK(evbuffer_add_buffer_reference(st.dst, st.src) == 0);
	ref_expect_dst(&st, expect, &expect_len);

	/* dst now holds prefix + snapshot; src is untouched. */
	TASK_CHECK(evbuffer_get_length(st.dst) == expect_len);
	TASK_CHECK(evbuffer_get_length(st.src) == st.total);
	TASK_CHECK(evbuffer_copyout(st.dst, tmp, expect_len) ==
	    (ev_ssize_t)expect_len);
	TASK_CHECK(memcmp(tmp, expect, expect_len) == 0);
	/* shared chains point at the original block storage */
	TASK_CHECK(ref_check_shared_views(&st, st.dst, 3));
	TASK_CHECK(ref_check_shared_views(&st, st.t1, 0));
	TASK_CHECK(ref_check_shared_views(&st, st.t2, 0));
	/* only dst got a change event, for the full source length */
	TASK_CHECK(st.dst_cb.calls == 1);
	TASK_CHECK(st.dst_cb.last_added == st.total);
	TASK_CHECK(st.dst_cb.last_deleted == 0);
	TASK_CHECK(st.dst_cb.last_orig == 3);
	TASK_CHECK(st.src_cb.calls == 0);

	/* The caller frees the source first; every established target
	 * must still read the original bytes. */
	evbuffer_free(st.src);
	st.src = NULL;
	TASK_CHECK(evbuffer_copyout(st.t1, tmp, st.total) ==
	    (ev_ssize_t)st.total);
	TASK_CHECK(memcmp(tmp, expect + 3, st.total) == 0);
	TASK_CHECK(evbuffer_copyout(st.t2, tmp, st.total) ==
	    (ev_ssize_t)st.total);
	TASK_CHECK(memcmp(tmp, expect + 3, st.total) == 0);
	TASK_CHECK(evbuffer_copyout(st.dst, tmp, expect_len) ==
	    (ev_ssize_t)expect_len);
	TASK_CHECK(memcmp(tmp, expect, expect_len) == 0);
	/* targets remain usable */
	TASK_CHECK(evbuffer_drain(st.t1, 1) == 0);
	TASK_CHECK(evbuffer_pullup(st.t2, -1) != NULL);
	TASK_CHECK(evbuffer_add(st.dst, "more", 4) == 0);
	/* the source's chains live on as long as targets reference them */
	TASK_CHECK(ref_blocks_not_cleaned(&st));

	/* Interleaved release of everything; each block cleaned once. */
	evbuffer_free(st.t2);
	evbuffer_free(st.dst);
	evbuffer_free(st.t1);
	st.t1 = st.t2 = st.dst = NULL;
	TASK_CHECK(ref_blocks_cleaned_once(&st));
	TASK_CHECK(bat_alloc_live == ledger);
	for (i = 0; i < REF_NBLOCKS; ++i)
		TASK_CHECK(st.blk[i].data == NULL);
	return det_failed;
}

/* reference: every allocation failure point is atomic. */
static int
case_ref_fault_points(void)
{
	struct ref_state st;
	struct buf_snap s_src, s_t1, s_t2, s_dst;
	struct buf_snap a_src, a_t1, a_t2, a_dst;
	unsigned long n_alloc, k, attempts, ledger;
	unsigned char expect[64];
	size_t expect_len = 0;
	int r;

	det_init();
	det_failed = 0;

	/* First measure how many allocations one successful
	 * add_buffer_reference performs on an equivalent state. */
	if (ref_state_setup(&st, 1) < 0)
		return 1;
	bat_window_begin();
	r = evbuffer_add_buffer_reference(st.dst, st.src);
	n_alloc = bat_window_end();
	TASK_CHECK(r == 0);
	TASK_CHECK(n_alloc >= 1);
	ref_expect_dst(&st, expect, &expect_len);
	TASK_CHECK(evbuffer_get_length(st.dst) == expect_len);
	ref_state_teardown(&st);
	TASK_CHECK(ref_blocks_cleaned_once(&st));

	/* Then fail the 1st..last allocation, each from a fresh state. */
	for (k = 1; k <= n_alloc; ++k) {
		ledger = bat_alloc_live;
		if (ref_state_setup(&st, 1) < 0)
			return 1;
		snap_take(&s_src, st.src);
		snap_take(&s_t1, st.t1);
		snap_take(&s_t2, st.t2);
		snap_take(&s_dst, st.dst);

		bat_window_begin();
		bat_arm_fault(k);
		r = evbuffer_add_buffer_reference(st.dst, st.src);
		attempts = bat_window_end();

		TASK_CHECK(r == -1);
		TASK_CHECK(bat_fault_hit);
		TASK_CHECK(attempts == k);

		/* Everything is as before the call: bytes, lengths, view
		 * addresses, callback records and the cleanup ledger. */
		snap_take(&a_src, st.src);
		snap_take(&a_t1, st.t1);
		snap_take(&a_t2, st.t2);
		snap_take(&a_dst, st.dst);
		TASK_CHECK(snap_eq(&s_src, &a_src));
		TASK_CHECK(snap_eq(&s_t1, &a_t1));
		TASK_CHECK(snap_eq(&s_t2, &a_t2));
		TASK_CHECK(snap_eq(&s_dst, &a_dst));
		TASK_CHECK(st.dst_cb.calls == 0);
		TASK_CHECK(st.src_cb.calls == 0);
		TASK_CHECK(ref_blocks_not_cleaned(&st));

		/* Fault off: the normal operation now succeeds. */
		bat_window_begin();
		r = evbuffer_add_buffer_reference(st.dst, st.src);
		bat_window_end();
		TASK_CHECK(r == 0);
		TASK_CHECK(evbuffer_get_length(st.dst) == expect_len);
		TASK_CHECK(ref_check_shared_views(&st, st.dst, 3));
		TASK_CHECK(st.dst_cb.calls == 1);
		TASK_CHECK(st.dst_cb.last_added == st.total);
		TASK_CHECK(st.src_cb.calls == 0);

		/* The objects are still usable afterwards. */
		TASK_CHECK(evbuffer_add(st.src, "Z", 1) == 0);
		TASK_CHECK(evbuffer_drain(st.dst, 1) == 0);
		TASK_CHECK(evbuffer_pullup(st.t1, -1) != NULL);
		TASK_CHECK(evbuffer_remove_buffer(st.dst, st.t2, 2) == 2);

		ref_state_teardown(&st);
		TASK_CHECK(ref_blocks_cleaned_once(&st));
		TASK_CHECK(bat_alloc_live == ledger);
		if (det_failed)
			return 1;
	}
	return det_failed;
}

/* reference: pre-existing rejections keep working and change nothing. */
static int
case_ref_rejections(void)
{
	struct ref_state st;
	struct buf_snap before, after;
	struct evbuffer *empty = NULL, *nested = NULL, *filebuf = NULL;
	struct evbuffer_file_segment *seg = NULL;
	unsigned long ledger;
	FILE *tmp = NULL;
	int r, fd = -1;

	det_init();
	det_failed = 0;
	ledger = bat_alloc_live;
	if (ref_state_setup(&st, 1) < 0)
		return 1;

	/* self reference is rejected */
	snap_take(&before, st.src);
	r = evbuffer_add_buffer_reference(st.src, st.src);
	snap_take(&after, st.src);
	TASK_CHECK(r == -1);
	TASK_CHECK(snap_eq(&before, &after));

	/* a buffer that is itself a reference target cannot be sourced */
	nested = evbuffer_new();
	TASK_CHECK(nested != NULL);
	snap_take(&before, st.t1);
	r = evbuffer_add_buffer_reference(nested, st.t1);
	snap_take(&after, st.t1);
	TASK_CHECK(r == -1);
	TASK_CHECK(snap_eq(&before, &after));
	TASK_CHECK(evbuffer_get_length(nested) == 0);
	TASK_CHECK(evbuffer_add_buffer_reference(st.t1, st.t1) == -1);

	/* frozen end rejects and stays frozen */
	TASK_CHECK(evbuffer_freeze(st.dst, 0) == 0);
	snap_take(&before, st.dst);
	r = evbuffer_add_buffer_reference(st.dst, st.src);
	snap_take(&after, st.dst);
	TASK_CHECK(r == -1);
	TASK_CHECK(snap_eq(&before, &after));
	TASK_CHECK(evbuffer_unfreeze(st.dst, 0) == 0);
	TASK_CHECK(evbuffer_add_buffer_reference(st.dst, st.src) == 0);

	/* an empty source is a successful no-op */
	empty = evbuffer_new();
	TASK_CHECK(empty != NULL);
	snap_take(&before, st.t1);
	r = evbuffer_add_buffer_reference(st.t1, empty);
	snap_take(&after, st.t1);
	TASK_CHECK(r == 0);
	TASK_CHECK(snap_eq(&before, &after));

	/* a source holding a file segment chain is rejected */
	tmp = tmpfile();
	TASK_CHECK(tmp != NULL);
	if (tmp) {
		TASK_CHECK(fwrite("FILEDATA", 1, 8, tmp) == 8);
		TASK_CHECK(fflush(tmp) == 0);
		fd = fileno(tmp);
		seg = evbuffer_file_segment_new(fd, 0, 8, 0);
		TASK_CHECK(seg != NULL);
		filebuf = evbuffer_new();
		TASK_CHECK(filebuf != NULL);
		TASK_CHECK(evbuffer_add_file_segment(filebuf, seg, 0, 8) == 0);
		snap_take(&before, st.t2);
		r = evbuffer_add_buffer_reference(st.t2, filebuf);
		snap_take(&after, st.t2);
		TASK_CHECK(r == -1);
		TASK_CHECK(snap_eq(&before, &after));
	}

	/* nothing was cleaned up by the rejections */
	TASK_CHECK(ref_blocks_not_cleaned(&st));

	if (filebuf)
		evbuffer_free(filebuf);
	if (seg)
		evbuffer_file_segment_free(seg);
	if (tmp)
		fclose(tmp);
	if (nested)
		evbuffer_free(nested);
	if (empty)
		evbuffer_free(empty);
	ref_state_teardown(&st);
	TASK_CHECK(ref_blocks_cleaned_once(&st));
	TASK_CHECK(bat_alloc_live == ledger);
	return det_failed;
}

/* reference: interleaved frees after a failure leave no references. */
static int
case_ref_interleaved_free(void)
{
	struct ref_state st;
	unsigned long ledger;
	int r;

	det_init();
	det_failed = 0;
	ledger = bat_alloc_live;
	if (ref_state_setup(&st, 1) < 0)
		return 1;

	/* Fail the operation, then release the buffers in an
	 * interleaved order without ever completing it. */
	bat_window_begin();
	bat_arm_fault(1);
	r = evbuffer_add_buffer_reference(st.dst, st.src);
	bat_window_end();
	TASK_CHECK(r == -1);
	TASK_CHECK(bat_fault_hit);
	TASK_CHECK(evbuffer_get_length(st.dst) == 3);

	evbuffer_free(st.t2);
	st.t2 = NULL;
	TASK_CHECK(ref_blocks_not_cleaned(&st));
	evbuffer_free(st.src);
	st.src = NULL;
	TASK_CHECK(ref_blocks_not_cleaned(&st));
	evbuffer_free(st.t1);
	st.t1 = NULL;
	TASK_CHECK(ref_blocks_cleaned_once(&st));
	evbuffer_free(st.dst);
	st.dst = NULL;
	TASK_CHECK(ref_blocks_cleaned_once(&st));
	TASK_CHECK(bat_alloc_live == ledger);
	return det_failed;
}

/* ------------------------------------------------------------------ */
/* transfer group.                                                     */
/* ------------------------------------------------------------------ */

#define TR_NBLOCKS 3

struct tr_state {
	struct evbuffer *src;
	struct evbuffer *dst;
	struct bat_block blk[TR_NBLOCKS];
	struct cb_rec src_cb;
	struct cb_rec dst_cb;
};

static const unsigned char tr_content[TR_NBLOCKS][8] = {
	"WXYZ", "wxyz", "1234"
};

static int
tr_state_setup(struct tr_state *st)
{
	int i;
	memset(st, 0, sizeof *st);
	st->src = evbuffer_new();
	st->dst = evbuffer_new();
	if (!DET_CHECK(st->src && st->dst))
		return -1;
	for (i = 0; i < TR_NBLOCKS; ++i) {
		bat_block_setup(&st->blk[i], tr_content[i], 4);
		if (!DET_CHECK(evbuffer_add_reference(st->src,
			st->blk[i].data, 4, bat_cleanup, &st->blk[i]) == 0))
			return -1;
		st->blk[i].used = 1;
		st->blk[i].home_alive = 1;
	}
	evbuffer_add_cb(st->src, rec_cb, &st->src_cb);
	evbuffer_add_cb(st->dst, rec_cb, &st->dst_cb);
	return 0;
}

static void
tr_state_teardown(struct tr_state *st)
{
	if (st->dst)
		evbuffer_free(st->dst);
	if (st->src)
		evbuffer_free(st->src);
	st->src = st->dst = NULL;
}

static int
tr_blocks_cleaned_once(const struct tr_state *st, int n)
{
	int i;
	for (i = 0; i < n; ++i) {
		if (st->blk[i].cleanups != 1 || st->blk[i].bad)
			return 0;
	}
	return 1;
}

static int
tr_blocks_not_cleaned(const struct tr_state *st)
{
	int i;
	for (i = 0; i < TR_NBLOCKS; ++i) {
		if (st->blk[i].cleanups != 0 || st->blk[i].bad)
			return 0;
	}
	return 1;
}

/* One fault-point run over the partial transfer (shared by the three
 * destination variants).  dst_kind: 0 empty, 1 plain tail, 2 immutable
 * reference tail. */
static int
tr_partial_case(int dst_kind)
{
	struct tr_state st;
	struct bat_block tail_blk;
	struct buf_snap s_src, s_dst, a_src, a_dst;
	unsigned long n_alloc, k, attempts, ledger;
	size_t prefix_len = 0;
	int r, i;

	det_init();
	det_failed = 0;
	memset(&tail_blk, 0, sizeof tail_blk);

	/* measure the allocations of one successful partial transfer */
	ledger = bat_alloc_live;
	if (tr_state_setup(&st) < 0)
		return 1;
	if (dst_kind == 1) {
		TASK_CHECK(evbuffer_add(st.dst, "ZZ", 2) == 0);
		prefix_len = 2;
	} else if (dst_kind == 2) {
		bat_block_setup(&tail_blk, (const unsigned char *)"QQ", 2);
		tail_blk.used = 1;
		tail_blk.home_alive = 1;
		TASK_CHECK(evbuffer_add_reference(st.dst, tail_blk.data, 2,
			bat_cleanup, &tail_blk) == 0);
		prefix_len = 2;
	}
	bat_window_begin();
	r = evbuffer_remove_buffer(st.src, st.dst, 9);
	n_alloc = bat_window_end();
	TASK_CHECK(r == 9);
	TASK_CHECK(n_alloc >= 1);
	TASK_CHECK(evbuffer_get_length(st.dst) == 9 + prefix_len);
	TASK_CHECK(evbuffer_get_length(st.src) == 3);
	tr_state_teardown(&st);
	TASK_CHECK(tr_blocks_cleaned_once(&st, TR_NBLOCKS));
	if (dst_kind == 2)
		TASK_CHECK(tail_blk.cleanups == 1 && !tail_blk.bad);
	TASK_CHECK(bat_alloc_live == ledger);

	for (k = 1; k <= n_alloc; ++k) {
		ledger = bat_alloc_live;
		if (tr_state_setup(&st) < 0)
			return 1;
		if (dst_kind == 1) {
			TASK_CHECK(evbuffer_add(st.dst, "ZZ", 2) == 0);
		} else if (dst_kind == 2) {
			bat_block_setup(&tail_blk,
			    (const unsigned char *)"QQ", 2);
			tail_blk.used = 1;
			tail_blk.home_alive = 1;
			TASK_CHECK(evbuffer_add_reference(st.dst,
				tail_blk.data, 2, bat_cleanup, &tail_blk) == 0);
		}
		snap_take(&s_src, st.src);
		snap_take(&s_dst, st.dst);
		/* clear events produced by the destination setup */
		memset(&st.src_cb, 0, sizeof st.src_cb);
		memset(&st.dst_cb, 0, sizeof st.dst_cb);

		bat_window_begin();
		bat_arm_fault(k);
		r = evbuffer_remove_buffer(st.src, st.dst, 9);
		attempts = bat_window_end();

		/* the fault actually hit the tail-copy allocation */
		TASK_CHECK(r == -1);
		TASK_CHECK(bat_fault_hit);
		TASK_CHECK(attempts == k);

		/* complete prior state preserved, views included */
		snap_take(&a_src, st.src);
		snap_take(&a_dst, st.dst);
		TASK_CHECK(snap_eq(&s_src, &a_src));
		TASK_CHECK(snap_eq(&s_dst, &a_dst));
		TASK_CHECK(st.src_cb.calls == 0);
		TASK_CHECK(st.dst_cb.calls == 0);
		TASK_CHECK(tr_blocks_not_cleaned(&st));

		/* fault off: the transfer completes normally */
		bat_window_begin();
		r = evbuffer_remove_buffer(st.src, st.dst, 9);
		bat_window_end();
		TASK_CHECK(r == 9);
		TASK_CHECK(evbuffer_get_length(st.dst) == 9 + prefix_len);
		TASK_CHECK(evbuffer_get_length(st.src) == 3);

		/* whole chains moved, they were not copied wholesale */
		{
			struct evbuffer_iovec dv[SNAP_VECS], sv[SNAP_VECS];
			int dn = evbuffer_peek(st.dst, -1, NULL, dv,
				SNAP_VECS);
			int sn = evbuffer_peek(st.src, -1, NULL, sv,
				SNAP_VECS);
			int base = (dst_kind == 0) ? 0 : 1;
			TASK_CHECK(dn >= base + 3);
			TASK_CHECK(dv[base].iov_base == st.blk[0].data);
			TASK_CHECK(dv[base].iov_len == 4);
			TASK_CHECK(dv[base + 1].iov_base == st.blk[1].data);
			TASK_CHECK(dv[base + 1].iov_len == 4);
			/* the tail fragment is the only copied piece */
			TASK_CHECK(dv[base + 2].iov_len == 1);
			TASK_CHECK(dv[base + 2].iov_base != st.blk[2].data);
			TASK_CHECK(sn == 1);
			TASK_CHECK(sv[0].iov_base == st.blk[2].data + 1);
			TASK_CHECK(sv[0].iov_len == 3);
		}
		{
			unsigned char want[16];
			unsigned char got[16];
			const char *prefix = dst_kind == 2 ? "QQ" : "ZZ";
			memcpy(want, prefix, prefix_len);
			memcpy(want + prefix_len, "WXYZwxyz1", 9);
			TASK_CHECK(evbuffer_copyout(st.dst, got,
				9 + prefix_len) == (ev_ssize_t)(9 + prefix_len));
			TASK_CHECK(memcmp(got, want, 9 + prefix_len) == 0);
			TASK_CHECK(evbuffer_copyout(st.src, got, 3) == 3);
			TASK_CHECK(memcmp(got, "234", 3) == 0);
		}
		/* change accounting matches the real length changes */
		TASK_CHECK(st.dst_cb.calls == 1);
		TASK_CHECK(st.dst_cb.last_added == 9);
		TASK_CHECK(st.dst_cb.last_deleted == 0);
		TASK_CHECK(st.src_cb.calls == 1);
		TASK_CHECK(st.src_cb.last_added == 0);
		TASK_CHECK(st.src_cb.last_deleted == 9);

		/* still usable */
		TASK_CHECK(evbuffer_add(st.dst, "!", 1) == 0);
		TASK_CHECK(evbuffer_drain(st.src, 1) == 0);
		TASK_CHECK(evbuffer_pullup(st.dst, -1) != NULL);

		tr_state_teardown(&st);
		TASK_CHECK(tr_blocks_cleaned_once(&st, TR_NBLOCKS));
		if (dst_kind == 2)
			TASK_CHECK(tail_blk.cleanups == 1 && !tail_blk.bad);
		TASK_CHECK(bat_alloc_live == ledger);
		if (det_failed)
			return 1;
	}
	(void)i;
	return det_failed;
}

static int
case_tr_partial_empty(void)
{
	return tr_partial_case(0);
}

static int
case_tr_partial_normal_tail(void)
{
	return tr_partial_case(1);
}

static int
case_tr_partial_immutable_tail(void)
{
	return tr_partial_case(2);
}

/* transfer: a full-buffer move performs no data allocation at all. */
static int
case_tr_full_move(void)
{
	struct tr_state st;
	struct evbuffer_iovec dv[SNAP_VECS];
	unsigned long n_alloc, ledger;
	int dn, i;

	det_init();
	det_failed = 0;
	ledger = bat_alloc_live;
	if (tr_state_setup(&st) < 0)
		return 1;
	TASK_CHECK(evbuffer_add(st.dst, "PFX", 3) == 0);

	bat_window_begin();
	i = evbuffer_remove_buffer(st.src, st.dst, 100);
	n_alloc = bat_window_end();
	TASK_CHECK(i == 12);
	/* moving whole chains never copies: zero allocations happened */
	TASK_CHECK(n_alloc == 0);
	TASK_CHECK(evbuffer_get_length(st.dst) == 15);
	TASK_CHECK(evbuffer_get_length(st.src) == 0);

	dn = evbuffer_peek(st.dst, -1, NULL, dv, SNAP_VECS);
	TASK_CHECK(dn == 4);
	TASK_CHECK(dv[1].iov_base == st.blk[0].data);
	TASK_CHECK(dv[2].iov_base == st.blk[1].data);
	TASK_CHECK(dv[3].iov_base == st.blk[2].data);
	TASK_CHECK(st.dst_cb.last_added == 12);
	TASK_CHECK(st.src_cb.last_deleted == 12);

	tr_state_teardown(&st);
	TASK_CHECK(tr_blocks_cleaned_once(&st, TR_NBLOCKS));
	TASK_CHECK(bat_alloc_live == ledger);
	return det_failed;
}

/* transfer: a source that is already shared can still be transferred. */
static int
case_tr_shared_source(void)
{
	struct tr_state st;
	struct evbuffer *t1;
	struct evbuffer_iovec dv[SNAP_VECS];
	unsigned long ledger;
	unsigned char tmp[16];
	int r, dn;

	det_init();
	det_failed = 0;
	ledger = bat_alloc_live;
	if (tr_state_setup(&st) < 0)
		return 1;
	t1 = evbuffer_new();
	TASK_CHECK(t1 != NULL);

	/* establish a share, then transfer out of the shared source */
	TASK_CHECK(evbuffer_add_buffer_reference(t1, st.src) == 0);
	bat_window_begin();
	r = evbuffer_remove_buffer(st.src, st.dst, 9);
	bat_window_end();
	TASK_CHECK(r == 9);
	TASK_CHECK(evbuffer_get_length(st.dst) == 9);
	TASK_CHECK(evbuffer_get_length(st.src) == 3);

	/* the share still reads the original bytes */
	TASK_CHECK(evbuffer_copyout(t1, tmp, 12) == 12);
	TASK_CHECK(memcmp(tmp, "WXYZwxyz1234", 12) == 0);
	/* the moved chains are the original storage, shared with t1 */
	dn = evbuffer_peek(st.dst, -1, NULL, dv, SNAP_VECS);
	TASK_CHECK(dn == 3);
	TASK_CHECK(dv[0].iov_base == st.blk[0].data);
	TASK_CHECK(dv[1].iov_base == st.blk[1].data);

	/* freeing the source first leaves both readers intact */
	evbuffer_free(st.src);
	st.src = NULL;
	TASK_CHECK(evbuffer_copyout(t1, tmp, 12) == 12);
	TASK_CHECK(memcmp(tmp, "WXYZwxyz1234", 12) == 0);
	TASK_CHECK(evbuffer_copyout(st.dst, tmp, 9) == 9);
	TASK_CHECK(memcmp(tmp, "WXYZwxyz1", 9) == 0);
	TASK_CHECK(tr_blocks_not_cleaned(&st));

	evbuffer_free(t1);
	TASK_CHECK(st.blk[2].cleanups == 1); /* src remainder released */
	TASK_CHECK(st.blk[0].cleanups == 0);
	TASK_CHECK(st.blk[1].cleanups == 0);
	tr_state_teardown(&st);
	TASK_CHECK(tr_blocks_cleaned_once(&st, TR_NBLOCKS));
	TASK_CHECK(bat_alloc_live == ledger);
	return det_failed;
}

/* transfer: source freed first and target freed first both work. */
static int
case_tr_endpoint_frees(void)
{
	struct tr_state st;
	unsigned long ledger;
	unsigned char tmp[16];
	int r;

	det_init();
	det_failed = 0;

	/* (a) source freed first: the destination keeps its bytes. */
	ledger = bat_alloc_live;
	if (tr_state_setup(&st) < 0)
		return 1;
	r = evbuffer_remove_buffer(st.src, st.dst, 9);
	TASK_CHECK(r == 9);
	evbuffer_free(st.src);
	st.src = NULL;
	TASK_CHECK(evbuffer_get_length(st.dst) == 9);
	TASK_CHECK(evbuffer_copyout(st.dst, tmp, 9) == 9);
	TASK_CHECK(memcmp(tmp, "WXYZwxyz1", 9) == 0);
	TASK_CHECK(st.blk[2].cleanups == 1); /* remainder chain released */
	TASK_CHECK(st.blk[0].cleanups == 0); /* moved chains live in dst */
	TASK_CHECK(st.blk[1].cleanups == 0);
	/* pullup copies the shared bytes out and releases the chains */
	TASK_CHECK(evbuffer_pullup(st.dst, -1) != NULL);
	TASK_CHECK(st.blk[0].cleanups == 1);
	TASK_CHECK(st.blk[1].cleanups == 1);
	TASK_CHECK(evbuffer_add(st.dst, "tail", 4) == 0);
	evbuffer_free(st.dst);
	st.dst = NULL;
	TASK_CHECK(tr_blocks_cleaned_once(&st, TR_NBLOCKS));
	TASK_CHECK(bat_alloc_live == ledger);

	/* (b) target freed first: the source keeps its remainder. */
	ledger = bat_alloc_live;
	if (tr_state_setup(&st) < 0)
		return 1;
	r = evbuffer_remove_buffer(st.src, st.dst, 9);
	TASK_CHECK(r == 9);
	evbuffer_free(st.dst);
	st.dst = NULL;
	TASK_CHECK(st.blk[0].cleanups == 1);
	TASK_CHECK(st.blk[1].cleanups == 1);
	TASK_CHECK(st.blk[2].cleanups == 0);
	TASK_CHECK(evbuffer_get_length(st.src) == 3);
	TASK_CHECK(evbuffer_copyout(st.src, tmp, 3) == 3);
	TASK_CHECK(memcmp(tmp, "234", 3) == 0);
	TASK_CHECK(evbuffer_drain(st.src, 1) == 0);
	TASK_CHECK(evbuffer_add(st.src, "x", 1) == 0);
	evbuffer_free(st.src);
	st.src = NULL;
	TASK_CHECK(tr_blocks_cleaned_once(&st, TR_NBLOCKS));
	TASK_CHECK(bat_alloc_live == ledger);
	return det_failed;
}

/* transfer: existing no-op and rejection behavior is preserved. */
static int
case_tr_rejections(void)
{
	struct tr_state st;
	struct buf_snap s_src, s_dst, a_src, a_dst;
	unsigned long ledger;
	int r;

	det_init();
	det_failed = 0;
	ledger = bat_alloc_live;
	if (tr_state_setup(&st) < 0)
		return 1;

	/* self transfer is a no-op */
	snap_take(&s_src, st.src);
	r = evbuffer_remove_buffer(st.src, st.src, 5);
	snap_take(&a_src, st.src);
	TASK_CHECK(r == 0);
	TASK_CHECK(snap_eq(&s_src, &a_src));

	/* zero length is a no-op */
	r = evbuffer_remove_buffer(st.src, st.dst, 0);
	TASK_CHECK(r == 0);
	snap_take(&a_src, st.src);
	TASK_CHECK(snap_eq(&s_src, &a_src));
	TASK_CHECK(evbuffer_get_length(st.dst) == 0);

	/* frozen source start rejects and changes nothing */
	TASK_CHECK(evbuffer_freeze(st.src, 1) == 0);
	snap_take(&s_src, st.src);
	snap_take(&s_dst, st.dst);
	r = evbuffer_remove_buffer(st.src, st.dst, 5);
	snap_take(&a_src, st.src);
	snap_take(&a_dst, st.dst);
	TASK_CHECK(r == -1);
	TASK_CHECK(snap_eq(&s_src, &a_src));
	TASK_CHECK(snap_eq(&s_dst, &a_dst));
	TASK_CHECK(evbuffer_unfreeze(st.src, 1) == 0);

	/* frozen destination end rejects and changes nothing */
	TASK_CHECK(evbuffer_freeze(st.dst, 0) == 0);
	r = evbuffer_remove_buffer(st.src, st.dst, 5);
	snap_take(&a_src, st.src);
	snap_take(&a_dst, st.dst);
	TASK_CHECK(r == -1);
	TASK_CHECK(snap_eq(&s_src, &a_src));
	TASK_CHECK(snap_eq(&s_dst, &a_dst));
	TASK_CHECK(evbuffer_unfreeze(st.dst, 0) == 0);

	/* afterwards the normal operation works again */
	r = evbuffer_remove_buffer(st.src, st.dst, 5);
	TASK_CHECK(r == 5);
	TASK_CHECK(evbuffer_get_length(st.dst) == 5);
	TASK_CHECK(evbuffer_get_length(st.src) == 7);

	TASK_CHECK(tr_blocks_not_cleaned(&st));
	tr_state_teardown(&st);
	TASK_CHECK(tr_blocks_cleaned_once(&st, TR_NBLOCKS));
	TASK_CHECK(bat_alloc_live == ledger);
	return det_failed;
}

/* ------------------------------------------------------------------ */
/* callbacks group.                                                    */
/* ------------------------------------------------------------------ */

/* callbacks, synchronous mode: failures produce zero new events. */
static int
case_cb_sync_reference(void)
{
	struct ref_state st;
	unsigned long ledger;
	int r;

	det_init();
	det_failed = 0;
	ledger = bat_alloc_live;
	if (ref_state_setup(&st, 1) < 0)
		return 1;

	/* generate and then clear old events */
	TASK_CHECK(evbuffer_add(st.dst, "Q", 1) == 0);
	TASK_CHECK(st.dst_cb.calls == 1);
	TASK_CHECK(st.dst_cb.last_added == 1);
	memset(&st.dst_cb, 0, sizeof st.dst_cb);
	memset(&st.src_cb, 0, sizeof st.src_cb);

	/* the failing operation produces no content-change events */
	bat_window_begin();
	bat_arm_fault(1);
	r = evbuffer_add_buffer_reference(st.dst, st.src);
	bat_window_end();
	TASK_CHECK(r == -1);
	TASK_CHECK(st.dst_cb.calls == 0);
	TASK_CHECK(st.src_cb.calls == 0);
	TASK_CHECK(st.dst_cb.total_added == 0);
	TASK_CHECK(st.dst_cb.total_deleted == 0);

	/* the succeeding one reports exactly the real change */
	TASK_CHECK(evbuffer_add_buffer_reference(st.dst, st.src) == 0);
	TASK_CHECK(st.dst_cb.calls == 1);
	TASK_CHECK(st.dst_cb.last_added == st.total);
	TASK_CHECK(st.dst_cb.last_deleted == 0);
	TASK_CHECK(st.dst_cb.last_orig == 4);
	TASK_CHECK(st.src_cb.calls == 0);

	ref_state_teardown(&st);
	TASK_CHECK(ref_blocks_cleaned_once(&st));
	TASK_CHECK(bat_alloc_live == ledger);
	return det_failed;
}

/* callbacks, synchronous mode: transfer reports delete/add exactly. */
static int
case_cb_sync_transfer(void)
{
	struct tr_state st;
	unsigned long ledger;
	int r;

	det_init();
	det_failed = 0;
	ledger = bat_alloc_live;
	if (tr_state_setup(&st) < 0)
		return 1;

	/* old events, then cleared */
	TASK_CHECK(evbuffer_add(st.dst, "Q", 1) == 0);
	TASK_CHECK(st.dst_cb.calls == 1);
	memset(&st.dst_cb, 0, sizeof st.dst_cb);
	memset(&st.src_cb, 0, sizeof st.src_cb);

	bat_window_begin();
	bat_arm_fault(1);
	r = evbuffer_remove_buffer(st.src, st.dst, 9);
	bat_window_end();
	TASK_CHECK(r == -1);
	TASK_CHECK(st.dst_cb.calls == 0);
	TASK_CHECK(st.src_cb.calls == 0);

	TASK_CHECK(evbuffer_remove_buffer(st.src, st.dst, 9) == 9);
	TASK_CHECK(st.dst_cb.calls == 1);
	TASK_CHECK(st.dst_cb.last_added == 9);
	TASK_CHECK(st.dst_cb.last_deleted == 0);
	TASK_CHECK(st.dst_cb.last_orig == 1);
	TASK_CHECK(st.src_cb.calls == 1);
	TASK_CHECK(st.src_cb.last_added == 0);
	TASK_CHECK(st.src_cb.last_deleted == 9);
	TASK_CHECK(st.src_cb.last_orig == 12);

	tr_state_teardown(&st);
	TASK_CHECK(tr_blocks_cleaned_once(&st, TR_NBLOCKS));
	TASK_CHECK(bat_alloc_live == ledger);
	return det_failed;
}

/* callbacks, deferred mode: a queued notification is neither extended
 * nor dropped by a failing operation. */
static int
case_cb_deferred_pending(void)
{
	struct ref_state st;
	struct event_base *base;
	struct evbuffer *tmpbuf;
	struct cb_rec rec;
	unsigned long ledger;
	int r;

	det_init();
	det_failed = 0;
	ledger = bat_alloc_live;
	memset(&st, 0, sizeof st);
	memset(&rec, 0, sizeof rec);

	base = event_base_new();
	TASK_CHECK(base != NULL);
	if (ref_state_setup(&st, 0) < 0)
		return 1;
	tmpbuf = evbuffer_new();
	TASK_CHECK(tmpbuf != NULL);
	TASK_CHECK(evbuffer_defer_callbacks(st.dst, base) == 0);
	evbuffer_add_cb(st.dst, rec_cb, &rec);

	/* queue a deferred notification with a successful reference */
	TASK_CHECK(evbuffer_add_buffer_reference(st.dst, st.src) == 0);
	TASK_CHECK(rec.calls == 0);	/* deferred: not yet delivered */

	/* fail an operation while the notification is pending */
	bat_window_begin();
	bat_arm_fault(1);
	r = evbuffer_remove_buffer(st.dst, tmpbuf, 5);
	bat_window_end();
	TASK_CHECK(r == -1);
	TASK_CHECK(bat_fault_hit);
	TASK_CHECK(rec.calls == 0);
	TASK_CHECK(evbuffer_get_length(tmpbuf) == 0);

	/* pump non-blocking: exactly the queued notification arrives */
	TASK_CHECK(event_base_loop(base, EVLOOP_NONBLOCK) >= 0);
	TASK_CHECK(rec.calls == 1);
	TASK_CHECK(rec.last_added == st.total);
	TASK_CHECK(rec.last_deleted == 0);
	TASK_CHECK(rec.last_orig == 3);

	/* a later success is reported separately and exactly */
	TASK_CHECK(evbuffer_remove_buffer(st.dst, tmpbuf, 5) == 5);
	TASK_CHECK(event_base_loop(base, EVLOOP_NONBLOCK) >= 0);
	TASK_CHECK(rec.calls == 2);
	TASK_CHECK(rec.last_added == 0);
	TASK_CHECK(rec.last_deleted == 5);
	TASK_CHECK(evbuffer_get_length(tmpbuf) == 5);

	evbuffer_free(tmpbuf);
	ref_state_teardown(&st);
	event_base_free(base);
	TASK_CHECK(ref_blocks_cleaned_once(&st));
	TASK_CHECK(bat_alloc_live == ledger);
	return det_failed;
}

/* callbacks, deferred mode: successes accumulate, failures add nothing. */
static int
case_cb_deferred_accumulate(void)
{
	struct ref_state st;
	struct event_base *base;
	struct evbuffer *tmpbuf;
	struct cb_rec rec;
	unsigned long ledger;

	det_init();
	det_failed = 0;
	ledger = bat_alloc_live;
	memset(&st, 0, sizeof st);
	memset(&rec, 0, sizeof rec);

	base = event_base_new();
	TASK_CHECK(base != NULL);
	if (ref_state_setup(&st, 0) < 0)
		return 1;
	tmpbuf = evbuffer_new();
	TASK_CHECK(tmpbuf != NULL);
	TASK_CHECK(evbuffer_defer_callbacks(st.dst, base) == 0);
	evbuffer_add_cb(st.dst, rec_cb, &rec);

	/* two successful operations before the pump accumulate */
	TASK_CHECK(evbuffer_add_buffer_reference(st.dst, st.src) == 0);
	TASK_CHECK(evbuffer_remove_buffer(st.dst, tmpbuf, 4) == 4);
	/* a failing operation in between adds nothing */
	bat_window_begin();
	bat_arm_fault(1);
	TASK_CHECK(evbuffer_remove_buffer(st.dst, tmpbuf, 3) == -1);
	bat_window_end();
	TASK_CHECK(bat_fault_hit);

	TASK_CHECK(event_base_loop(base, EVLOOP_NONBLOCK) >= 0);
	TASK_CHECK(rec.calls == 1);
	TASK_CHECK(rec.last_added == st.total);
	TASK_CHECK(rec.last_deleted == 4);
	TASK_CHECK(rec.last_orig == 3);
	TASK_CHECK(evbuffer_get_length(tmpbuf) == 4);
	TASK_CHECK(evbuffer_get_length(st.dst) == 3 + st.total - 4);

	evbuffer_free(tmpbuf);
	ref_state_teardown(&st);
	event_base_free(base);
	TASK_CHECK(ref_blocks_cleaned_once(&st));
	TASK_CHECK(bat_alloc_live == ledger);
	return det_failed;
}

/* ------------------------------------------------------------------ */
/* model group.                                                        */
/* ------------------------------------------------------------------ */

static void
contract_report(void *ctx, const char *msg)
{
	(void)ctx;
	task_check(0, msg, __FILE__, __LINE__);
}

#define MODEL_NOPS 100

static int
model_seed_range(unsigned lo, unsigned hi)
{
	unsigned s;
	det_init();
	for (s = lo; s < hi && !det_failed; ++s) {
		struct bat_model m;
		bat_model_init(&m, MODEL_NOPS, contract_report, NULL);
		bat_model_run(&m, 0xC0FFEEULL + 0x9E3779B9ULL * (s + 1),
		    MODEL_NOPS);
		bat_model_free(&m);
		TASK_CHECK(!m.failed);
		if (m.failed)
			return 1;
	}
	return det_failed;
}

static int case_model_seeds_000_031(void) { return model_seed_range(0, 32); }
static int case_model_seeds_032_063(void) { return model_seed_range(32, 64); }
static int case_model_seeds_064_095(void) { return model_seed_range(64, 96); }
static int case_model_seeds_096_127(void) { return model_seed_range(96, 128); }

/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
	{ "reference", "success_shared_lifecycle", case_ref_success },
	{ "reference", "fault_points_atomic", case_ref_fault_points },
	{ "reference", "rejections_preserve_state", case_ref_rejections },
	{ "reference", "interleaved_free_after_failure",
	    case_ref_interleaved_free },
	{ "transfer", "partial_into_empty_dst", case_tr_partial_empty },
	{ "transfer", "partial_into_normal_tail",
	    case_tr_partial_normal_tail },
	{ "transfer", "partial_into_immutable_tail",
	    case_tr_partial_immutable_tail },
	{ "transfer", "full_move_is_zero_copy", case_tr_full_move },
	{ "transfer", "shared_source_then_transfer", case_tr_shared_source },
	{ "transfer", "endpoint_frees", case_tr_endpoint_frees },
	{ "transfer", "rejections_preserve_state", case_tr_rejections },
	{ "callbacks", "sync_reference_events", case_cb_sync_reference },
	{ "callbacks", "sync_transfer_events", case_cb_sync_transfer },
	{ "callbacks", "deferred_pending_preserved",
	    case_cb_deferred_pending },
	{ "callbacks", "deferred_accumulation", case_cb_deferred_accumulate },
	{ "model", "seeds_000_031", case_model_seeds_000_031 },
	{ "model", "seeds_032_063", case_model_seeds_032_063 },
	{ "model", "seeds_064_095", case_model_seeds_064_095 },
	{ "model", "seeds_096_127", case_model_seeds_096_127 },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
