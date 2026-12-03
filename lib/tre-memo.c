/*
  tre-memo.c - Liveness plan and capacity-bounded negative failure cache
  for the memoized TRE backtracking matcher.

  This software is released under a BSD-style license.
  See the file LICENSE for details and copyright.

  Ownership
  ---------
  A tre_memo_plan_t is derived from one compiled tre_tnfa_t and owned by
  the tre_memo_ctx_t created for one tre_regnexec_memo() call.  The cache
  nodes and all key storage are allocated with the standard allocator and
  released by tre_memo_ctx_destroy(); nothing here outlives the call, so
  a regex_t or its input can be reused concurrently/interleaved without
  leaking memo state between calls.
*/

#ifdef HAVE_CONFIG_H
#include <config.h>
#endif /* HAVE_CONFIG_H */

#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "tre-memo.h"
#include "xmalloc.h"

#define TRE_MEMO_FNV_OFFSET UINT64_C(1469598103934665603)
#define TRE_MEMO_FNV_PRIME  UINT64_C(1099511628211)

static uint64_t
memo_fnv_bytes(uint64_t h, const void *p, size_t n)
{
  const unsigned char *b = (const unsigned char *)p;
  size_t i;
  for (i = 0; i < n; i++)
    {
      h ^= (uint64_t)b[i];
      h *= TRE_MEMO_FNV_PRIME;
    }
  return h;
}

/* ------------------------------------------------------------------ */
/* Liveness plan                                                      */
/* ------------------------------------------------------------------ */

struct tre_memo_plan {
  const tre_tnfa_t *tnfa;
  int num_runs;		/* Number of TNFA states (transition runs). */
  int *run_start;	/* [num_runs] flat slot where the run starts. */
  int *row_run;	/* [num_transitions] run owning each row. */
  int *run_of_start;	/* [num_transitions+1] run id of a run start. */
  int *live_n;		/* [num_transitions+1] live tag count at slot. */
  int **live_tags;	/* [num_transitions+1] ascending tag ids or NULL. */
};

static void
plan_add_tag(uint64_t *mask, int words, int tag, int num_tags, int end_tag)
{
  (void)words;
  if (tag < 0 || tag == end_tag || tag >= num_tags)
    return;
  mask[tag >> 6] |= (UINT64_C(1) << (tag & 63));
}

tre_memo_plan_t *
tre_memo_plan_create(const tre_tnfa_t *tnfa)
{
  tre_memo_plan_t *plan;
  int nt = (int)tnfa->num_transitions;
  int num_tags = tnfa->num_tags;
  int words = (num_tags + 63) / 64;
  int slot, run, i;

  plan = xcalloc(1, sizeof(*plan));
  if (plan == NULL)
    return NULL;
  plan->tnfa = tnfa;
  plan->run_start = xmalloc(sizeof(*plan->run_start) * (nt + 1));
  plan->row_run = xmalloc(sizeof(*plan->row_run) * (nt + 1));
  plan->run_of_start = xmalloc(sizeof(*plan->run_of_start) * (nt + 1));
  plan->live_n = xcalloc(nt + 1, sizeof(*plan->live_n));
  plan->live_tags = xcalloc(nt + 1, sizeof(*plan->live_tags));
  if (plan->run_start == NULL || plan->row_run == NULL
      || plan->run_of_start == NULL || plan->live_n == NULL
      || plan->live_tags == NULL)
    {
      tre_memo_plan_destroy(plan);
      return NULL;
    }
  for (i = 0; i <= nt; i++)
    plan->run_of_start[i] = -1;

  /* Split the flat transition array into runs.  Each run is the outgoing
     transition array of one TNFA state, terminated by a row with NULL
     `state`.  Runs are laid out in state-id order by the compiler. */
  slot = 0;
  run = 0;
  while (slot < nt)
    {
      plan->run_start[run] = slot;
      plan->run_of_start[slot] = run;
      while (slot < nt && tnfa->transitions[slot].state != NULL)
	{
	  plan->row_run[slot] = run;
	  slot++;
	}
      if (slot < nt)
	{
	  /* Sentinel terminator row. */
	  plan->row_run[slot] = run;
	  slot++;
	}
      run++;
    }
  plan->num_runs = run;

  if (num_tags > 0 && words > 0 && plan->num_runs > 0)
    {
      uint64_t *live = xcalloc((size_t)plan->num_runs * (size_t)words,
			       sizeof(*live));
      int *edge_src = xmalloc(sizeof(*edge_src) * (size_t)nt);
      int *edge_dst = xmalloc(sizeof(*edge_dst) * (size_t)nt);
      int *edge_row = xmalloc(sizeof(*edge_row) * (size_t)nt);
      int *pred_head = xmalloc(sizeof(*pred_head) * (size_t)plan->num_runs);
      int *pred_next = xmalloc(sizeof(*pred_next) * (size_t)nt);
      /* Circular work queue with one spare slot; in_queue guarantees each
         run is queued at most once, so the live queue length never exceeds
         num_runs even if a run is re-enqueued after being popped. */
      int qcap = plan->num_runs + 1;
      int *work = xmalloc(sizeof(*work) * (size_t)qcap);
      int *in_queue = xcalloc(plan->num_runs, sizeof(*in_queue));
      uint64_t *tmp = xmalloc(sizeof(*tmp) * (size_t)words);
      int nedge = 0, qh = 0, qt = 0;

      if (live == NULL || edge_src == NULL || edge_dst == NULL
	  || edge_row == NULL || pred_head == NULL || pred_next == NULL
	  || work == NULL || in_queue == NULL || tmp == NULL)
	{
	  xfree(live); xfree(edge_src); xfree(edge_dst); xfree(edge_row);
	  xfree(pred_head); xfree(pred_next); xfree(work);
	  xfree(in_queue); xfree(tmp);
	  tre_memo_plan_destroy(plan);
	  return NULL;
	}
      for (i = 0; i < plan->num_runs; i++)
	pred_head[i] = -1;

      /* Read sets: tags that a back reference at the first row of a run
         can actually read, including the parent-group validity closure
         used by tre_fill_pmatch(). */
      for (run = 0; run < plan->num_runs; run++)
	{
	  const tre_tnfa_transition_t *first =
	    &tnfa->transitions[plan->run_start[run]];
	  int bt, p;
	  if (!(first->state && (first->assertions & ASSERT_BACKREF)))
	    continue;
	  bt = first->u.backref;	/* 1-based regex group = submatch id */
	  if (bt < 0 || (unsigned)bt >= tnfa->num_submatches)
	    continue;
	  plan_add_tag(live + (size_t)run * words, words,
			tnfa->submatch_data[bt].so_tag, num_tags,
			tnfa->end_tag);
	  plan_add_tag(live + (size_t)run * words, words,
			tnfa->submatch_data[bt].eo_tag, num_tags,
			tnfa->end_tag);
	  if (tnfa->submatch_data[bt].parents != NULL)
	    for (p = 0; tnfa->submatch_data[bt].parents[p] >= 0; p++)
	      {
		int par = tnfa->submatch_data[bt].parents[p];
		if (par < 0 || (unsigned)par >= tnfa->num_submatches)
		  continue;
		plan_add_tag(live + (size_t)run * words, words,
			     tnfa->submatch_data[par].so_tag, num_tags,
			     tnfa->end_tag);
		plan_add_tag(live + (size_t)run * words, words,
			     tnfa->submatch_data[par].eo_tag, num_tags,
			     tnfa->end_tag);
	      }
	}

      /* Build the edge graph and predecessor lists. */
      for (i = 0; i < nt; i++)
	{
	  const tre_tnfa_transition_t *tr = &tnfa->transitions[i];
	  int dslot, drun, e;
	  if (tr->state == NULL)
	    continue;
	  dslot = (int)(tr->state - tnfa->transitions);
	  if (dslot < 0 || dslot > nt || plan->run_of_start[dslot] < 0)
	    continue;
	  drun = plan->run_of_start[dslot];
	  e = nedge++;
	  edge_src[e] = plan->row_run[i];
	  edge_dst[e] = drun;
	  edge_row[e] = i;
	  pred_next[e] = pred_head[drun];
	  pred_head[drun] = e;
	}

      /* Worklist fixed point for
	     L[r] = R[r] U Union_{e:r->d} (L[d] \\ Write(e)).
         A tag absent from L[r] is overwritten before any future read on
         every path from r (or never read), so its old value must not be
         part of the key. */
      for (run = 0; run < plan->num_runs; run++)
	{
	  work[qt] = run;
	  qt = (qt + 1) % qcap;
	  in_queue[run] = 1;
	}
      while (qh != qt)
	{
	  int d = work[qh];
	  qh = (qh + 1) % qcap;
	  int e;
	  in_queue[d] = 0;
	  for (e = pred_head[d]; e >= 0; e = pred_next[e])
	    {
	      int r = edge_src[e];
	      const tre_tnfa_transition_t *tr =
		&tnfa->transitions[edge_row[e]];
	      int w;
	      int changed = 0;
	      memcpy(tmp, live + (size_t)d * words,
		     sizeof(*tmp) * (size_t)words);
	      if (tr->tags != NULL)
		for (i = 0; tr->tags[i] >= 0; i++)
		  {
		    int t = tr->tags[i];
		    if (t >= 0 && t < num_tags)
		      tmp[t >> 6] &= ~(UINT64_C(1) << (t & 63));
		  }
	      for (w = 0; w < words; w++)
		{
		  uint64_t add = tmp[w] & ~live[(size_t)r * words + w];
		  if (add)
		    {
		      live[(size_t)r * words + w] |= add;
		      changed = 1;
		    }
		}
	      if (changed && !in_queue[r])
		{
		  work[qt] = r;
		  qt = (qt + 1) % qcap;
		  in_queue[r] = 1;
		}
	    }
	}

      /* Materialize ascending tag id lists per run-start slot. */
      for (run = 0; run < plan->num_runs; run++)
	{
	  int slot0 = plan->run_start[run];
	  int cnt = 0, t;
	  for (t = 0; t < num_tags; t++)
	    if (live[(size_t)run * words + (t >> 6)]
		& (UINT64_C(1) << (t & 63)))
	      cnt++;
	  plan->live_n[slot0] = cnt;
	  if (cnt > 0)
	    {
	      int *ids = xmalloc(sizeof(*ids) * (size_t)cnt);
	      int j = 0;
	      if (ids == NULL)
		{
		  xfree(live); xfree(edge_src); xfree(edge_dst);
		  xfree(edge_row); xfree(pred_head); xfree(pred_next);
		  xfree(work); xfree(in_queue); xfree(tmp);
		  tre_memo_plan_destroy(plan);
		  return NULL;
		}
	      for (t = 0; t < num_tags; t++)
		if (live[(size_t)run * words + (t >> 6)]
		    & (UINT64_C(1) << (t & 63)))
		  ids[j++] = t;
	      plan->live_tags[slot0] = ids;
	    }
	}

      xfree(live); xfree(edge_src); xfree(edge_dst); xfree(edge_row);
      xfree(pred_head); xfree(pred_next); xfree(work);
      xfree(in_queue); xfree(tmp);
    }

  return plan;
}

void
tre_memo_plan_destroy(tre_memo_plan_t *plan)
{
  int i;
  if (plan == NULL)
    return;
  if (plan->live_tags != NULL)
    {
      for (i = 0; i < (int)plan->tnfa->num_transitions + 1; i++)
	if (plan->live_tags[i] != NULL)
	  xfree(plan->live_tags[i]);
      xfree(plan->live_tags);
    }
  xfree(plan->live_n);
  xfree(plan->run_of_start);
  xfree(plan->row_run);
  xfree(plan->run_start);
  xfree(plan);
}

const int *
tre_memo_plan_live_tags(const tre_memo_plan_t *plan, int state_slot,
			int *live_n)
{
  if (plan == NULL || state_slot < 0
      || state_slot > (int)plan->tnfa->num_transitions)
    {
      if (live_n) *live_n = 0;
      return NULL;
    }
  if (live_n)
    *live_n = plan->live_n[state_slot];
  return plan->live_tags[state_slot];
}

/* ------------------------------------------------------------------ */
/* Key snapshot                                                       */
/* ------------------------------------------------------------------ */

struct tre_memo_key {
  int root_start;
  int state_slot;
  int pos;
  int live_n;
  int guard_n;
  uint64_t hash;
  int words[1]; /* live_n tag values followed by guard_n guard values */
};

/* Defined here so tre_memo_key_build() can read the plan/TNFA through
   the context; the node type is completed in the cache section. */
struct tre_memo_node;
struct tre_memo_ctx {
  const tre_tnfa_t *tnfa;
  tre_memo_plan_t *plan;
  tre_memo_stats *stats;
  size_t capacity;
  size_t bucket_count;
  struct tre_memo_node **buckets;
  struct tre_memo_node *fifo_head;
  struct tre_memo_node *fifo_tail;
  size_t size;
  size_t inflight;
};

static int *
key_tag_words(tre_memo_key_t *key)
{
  return key->words;
}

static int *
key_guard_words(tre_memo_key_t *key)
{
  return key->words + key->live_n;
}

static const int *
key_tag_words_c(const tre_memo_key_t *key)
{
  return key->words;
}

static const int *
key_guard_words_c(const tre_memo_key_t *key)
{
  return key->words + key->live_n;
}

tre_memo_key_t *
tre_memo_key_build(tre_memo_ctx_t *ctx, int root_start,
		   const tre_tnfa_transition_t *state, int pos,
		   const int *tags, const int *guard)
{
  const tre_tnfa_t *tnfa = ctx->tnfa;
  int state_slot = (int)(state - tnfa->transitions);
  int live_n = 0;
  const int *live = tre_memo_plan_live_tags(ctx->plan, state_slot, &live_n);
  int guard_n = tnfa->num_states;
  tre_memo_key_t *key;
  size_t bytes;
  int j;
  uint64_t h = TRE_MEMO_FNV_OFFSET;
  int hdr[3];

  bytes = sizeof(*key) + (size_t)(live_n + guard_n - 1) * sizeof(int);
  key = xmalloc(bytes);
  if (key == NULL)
    return NULL;
  key->root_start = root_start;
  key->state_slot = state_slot;
  key->pos = pos;
  key->live_n = live_n;
  key->guard_n = guard_n;

  hdr[0] = root_start; hdr[1] = state_slot; hdr[2] = pos;
  h = memo_fnv_bytes(h, hdr, sizeof(hdr));
  h = memo_fnv_bytes(h, &live_n, sizeof(live_n));
  for (j = 0; j < live_n; j++)
    {
      int v = tags[live[j]];
      key_tag_words(key)[j] = v;
      h = memo_fnv_bytes(h, &v, sizeof(v));
    }
  if (guard_n > 0)
    {
      memcpy(key_guard_words(key), guard, (size_t)guard_n * sizeof(int));
      h = memo_fnv_bytes(h, guard, (size_t)guard_n * sizeof(int));
    }
  key->hash = h;
  return key;
}

void
tre_memo_key_free(tre_memo_key_t *key)
{
  if (key != NULL)
    xfree(key);
}

/* ------------------------------------------------------------------ */
/* Cache                                                              */
/* ------------------------------------------------------------------ */

typedef struct tre_memo_node {
  struct tre_memo_node *hash_next;
  struct tre_memo_node *fifo_next;
  tre_memo_key_t *key;
} tre_memo_node;

tre_memo_ctx_t *
tre_memo_ctx_create(const tre_tnfa_t *tnfa, size_t capacity,
		     tre_memo_stats *stats, tre_memo_plan_t *plan)
{
  tre_memo_ctx_t *ctx;
  size_t bc = 1;

  ctx = xcalloc(1, sizeof(*ctx));
  if (ctx == NULL)
    return NULL;
  ctx->tnfa = tnfa;
  ctx->plan = plan;
  ctx->stats = stats;
  ctx->capacity = capacity;

  if (capacity > 0)
    {
      /* Power-of-two bucket count, bounded so a huge requested capacity
         cannot force an enormous index allocation; chaining keeps every
         key correct regardless of the bucket count. */
      while (bc < capacity && bc < (size_t)1 << 20)
	bc <<= 1;
      ctx->bucket_count = bc;
      ctx->buckets = xcalloc(bc, sizeof(*ctx->buckets));
      if (ctx->buckets == NULL)
	{
	  xfree(ctx);
	  return NULL;
	}
    }
  return ctx;
}

void
tre_memo_ctx_destroy(tre_memo_ctx_t *ctx)
{
  tre_memo_node *n, *next;
  size_t b;
  if (ctx == NULL)
    return;
  for (b = 0; b < ctx->bucket_count; b++)
    for (n = ctx->buckets[b]; n != NULL; n = next)
      {
	next = n->hash_next;
	tre_memo_key_free(n->key);
	xfree(n);
      }
  xfree(ctx->buckets);
  if (ctx->plan != NULL)
    tre_memo_plan_destroy(ctx->plan);
  xfree(ctx);
}

int
tre_memo_enabled(const tre_memo_ctx_t *ctx)
{
  return ctx != NULL && ctx->capacity > 0;
}

void
tre_memo_count_visit(tre_memo_ctx_t *ctx)
{
  if (ctx != NULL && ctx->stats != NULL)
    ctx->stats->state_visits++;
}

static int
key_equal(const tre_memo_key_t *a, const tre_memo_key_t *b)
{
  int j;
  if (a->root_start != b->root_start
      || a->state_slot != b->state_slot
      || a->pos != b->pos
      || a->live_n != b->live_n
      || a->guard_n != b->guard_n)
    return 0;
  for (j = 0; j < a->live_n; j++)
    if (key_tag_words_c(a)[j] != key_tag_words_c(b)[j])
      return 0;
  for (j = 0; j < a->guard_n; j++)
    if (key_guard_words_c(a)[j] != key_guard_words_c(b)[j])
      return 0;
  return 1;
}

int
tre_memo_lookup(tre_memo_ctx_t *ctx, const tre_memo_key_t *key)
{
  tre_memo_node *n;
  size_t idx;
  if (!tre_memo_enabled(ctx) || key == NULL)
    return 0;
  idx = (size_t)(key->hash & (uint64_t)(ctx->bucket_count - 1));
  for (n = ctx->buckets[idx]; n != NULL; n = n->hash_next)
    {
      if (n->key->hash == key->hash && key_equal(n->key, key))
	{
	  if (ctx->stats != NULL)
	    ctx->stats->cache_hits++;
	  return 1;
	}
    }
  return 0;
}

int
tre_memo_reserve(tre_memo_ctx_t *ctx)
{
  size_t peak;
  if (!tre_memo_enabled(ctx))
    return 0;
  /* Resident completed entries plus candidates currently being proved
     must not exceed the configured entry capacity. */
  if (ctx->size + ctx->inflight >= ctx->capacity)
    return 0;
  ctx->inflight++;
  peak = ctx->size + ctx->inflight;
  if (ctx->stats != NULL && peak > ctx->stats->peak_entries)
    ctx->stats->peak_entries = peak;
  return 1;
}

void
tre_memo_release(tre_memo_ctx_t *ctx)
{
  if (ctx != NULL && ctx->inflight > 0)
    ctx->inflight--;
}

static void
fifo_unlink_evict(tre_memo_ctx_t *ctx)
{
  tre_memo_node *victim = ctx->fifo_head;
  size_t idx;
  tre_memo_node *prev = NULL, *n;
  if (victim == NULL)
    return;
  ctx->fifo_head = victim->fifo_next;
  if (ctx->fifo_head == NULL)
    ctx->fifo_tail = NULL;
  idx = (size_t)(victim->key->hash & (uint64_t)(ctx->bucket_count - 1));
  for (n = ctx->buckets[idx]; n != NULL; prev = n, n = n->hash_next)
    if (n == victim)
      {
	if (prev == NULL)
	  ctx->buckets[idx] = n->hash_next;
	else
	  prev->hash_next = n->hash_next;
	break;
      }
  tre_memo_key_free(victim->key);
  xfree(victim);
  ctx->size--;
  if (ctx->stats != NULL)
    ctx->stats->evictions++;
}

void
tre_memo_commit_failure(tre_memo_ctx_t *ctx, const tre_memo_key_t *key)
{
  tre_memo_node *node;
  size_t idx;
  size_t peak;

  if (ctx == NULL || key == NULL)
    return;
  /* The candidate reservation becomes a resident entry.  Release the
     in-flight count first so the resident+in-flight invariant stays
     exact across the transition. */
  if (ctx->inflight > 0)
    ctx->inflight--;
  if (!tre_memo_enabled(ctx))
    return;

  /* Defensive duplicate check: the same complete key is committed at
     most once per call. */
  idx = (size_t)(key->hash & (uint64_t)(ctx->bucket_count - 1));
  for (node = ctx->buckets[idx]; node != NULL; node = node->hash_next)
    if (node->key->hash == key->hash && key_equal(node->key, key))
      return;

  if (ctx->size >= ctx->capacity)
    fifo_unlink_evict(ctx);

  node = xcalloc(1, sizeof(*node));
  if (node == NULL)
    return; /* Out of memory for the record: skip caching, result stays correct. */
  node->key = NULL;
  /* Copy the snapshot key into the node. */
  {
    size_t kbytes = sizeof(*key)
      + (size_t)(key->live_n + key->guard_n - 1) * sizeof(int);
    tre_memo_key_t *kc = xmalloc(kbytes);
    if (kc == NULL)
      {
	xfree(node);
	return;
      }
    memcpy(kc, key, kbytes);
    node->key = kc;
  }

  node->hash_next = ctx->buckets[idx];
  ctx->buckets[idx] = node;

  node->fifo_next = NULL;
  if (ctx->fifo_tail != NULL)
    ctx->fifo_tail->fifo_next = node;
  else
    ctx->fifo_head = node;
  ctx->fifo_tail = node;
  ctx->size++;

  if (ctx->stats != NULL)
    {
      ctx->stats->cache_inserts++;
      peak = ctx->size + ctx->inflight;
      if (peak > ctx->stats->peak_entries)
	ctx->stats->peak_entries = peak;
    }
}

/* EOF */
