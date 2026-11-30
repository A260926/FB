/*************************************************
*       PCRE2 ReDoS certificate analysis        *
*************************************************/

/* Witness search.  The graph built by pcre2_redos_graph.c is an epsilon NFA
that over-approximates the interpreter's control flow (greedy and lazy
repeats share the same edge set).  A witness is accepted only when:

  1. a ring entry q is reachable from the start through the prefix;
  2. two genuinely different q->q paths consume one identical, non-empty pump
     (different consuming edges, not merely re-ordered epsilon steps); and
  3. a finite subset-construction closure proves that prefix + pump^k + suffix
     is rejected for EVERY k >= 1, not just for sampled values.

Everything is bounded by the shared work budget and by the 16 byte limit on
each witness part. */

#define PCRE2_REDOS_INTERNAL
#define PCRE2_CODE_UNIT_WIDTH 8

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "pcre2_redos.h"

#include <string.h>

#define REDOS_MAX_DEPTH PCRE2_REDOS_MAX_PART

/* ----------------------- small dynamic helpers --------------------------- */

typedef struct redos_subset_list {
  uint32_t **sets;
  uint32_t *counts;
  uint32_t n, cap;
} redos_subset_list;

static void subset_list_free(const pcre2_memctl *m, redos_subset_list *l)
{
  uint32_t i;
  if (l->sets != NULL)
    for (i = 0; i < l->n; i++) redos_free_mem(m, l->sets[i]);
  redos_free_mem(m, l->sets);
  redos_free_mem(m, l->counts);
  l->sets = NULL;
  l->counts = NULL;
  l->n = l->cap = 0;
}

static int subset_list_push(const pcre2_memctl *m, redos_subset_list *l,
  const uint32_t *set, uint32_t count, uint32_t *index_out, int *is_new)
{
  uint32_t i;
  for (i = 0; i < l->n; i++)
    if (redos_set_equal(l->sets[i], l->counts[i], set, count))
      {
      *index_out = i;
      *is_new = 0;
      return 0;
      }
  if (l->n == l->cap)
    {
    uint32_t ncap = l->cap ? l->cap * 2 : 8;
    uint32_t **ps = redos_realloc(m, l->sets, ncap * sizeof(uint32_t *));
    uint32_t *pc = redos_realloc(m, l->counts, ncap * sizeof(uint32_t));
    if (ps == NULL || pc == NULL)
      {
      if (ps != NULL) l->sets = ps;
      if (pc != NULL) l->counts = pc;
      return PCRE2_REDOS_ERROR;
      }
    l->sets = ps;
    l->counts = pc;
    l->cap = ncap;
    }
  l->sets[l->n] = redos_malloc(m, (count ? count : 1) * sizeof(uint32_t));
  if (l->sets[l->n] == NULL) return PCRE2_REDOS_ERROR;
  memcpy(l->sets[l->n], set, count * sizeof(uint32_t));
  l->counts[l->n] = count;
  *index_out = l->n;
  *is_new = 1;
  l->n++;
  return 0;
}

/* ---------------- concrete NFA path to a state --------------------------- */

typedef struct redos_path_node {
  uint32_t state;
  uint32_t depth;
  uint32_t parent;      /* queue index, UINT32_MAX for roots */
  uint32_t edge_id;     /* edge taken from the parent (UINT32_MAX roots) */
  uint8_t  byte;
} redos_path_node;

/* BFS for a concrete path from any state in (start_set) to target, recording
a byte string no longer than max_depth.  Epsilon steps cost no depth. */

static int concrete_path(redos_graph *g, redos_budget *budget,
  const uint32_t *start_set, uint32_t start_count, uint32_t target,
  uint32_t max_depth,
  redos_path_node **nodes_out, uint32_t *n_out,
  unsigned char *bytes_out, uint32_t *len_out)
{
  const pcre2_memctl *m = &g->memctl;
  uint32_t stamp = ++g->ws_stamp;
  uint32_t *mark_depth = redos_calloc(m, g->n_states * sizeof(uint32_t));
  redos_path_node *nodes = NULL;
  uint32_t ncap = 0, ncount = 0, qh = 0;
  uint32_t i, found = UINT32_MAX;
  int rc = 0;                       /* 0 = inconclusive, 1 = success */

  if (mark_depth == NULL) return PCRE2_REDOS_ERROR;
  if (ncap == 0)
    {
    ncap = 32;
    nodes = redos_malloc(m, ncap * sizeof(redos_path_node));
    if (nodes == NULL) { redos_free_mem(m, mark_depth); return PCRE2_REDOS_ERROR; }
    }

  for (i = 0; i < start_count; i++)
    {
    uint32_t s = start_set[i];
    if (mark_depth[s] == stamp) continue;
    mark_depth[s] = stamp;
    if (ncount == ncap)
      {
      uint32_t nc = ncap * 2;
      redos_path_node *p = redos_realloc(m, nodes, nc * sizeof(redos_path_node));
      if (p == NULL) { rc = PCRE2_REDOS_ERROR; goto done; }
      nodes = p; ncap = nc;
      }
    nodes[ncount].state = s;
    nodes[ncount].depth = 0;
    nodes[ncount].parent = UINT32_MAX;
    nodes[ncount].edge_id = UINT32_MAX;
    nodes[ncount].byte = 0;
    ncount++;
    if (s == target) { found = ncount - 1; break; }
    }

  while (qh < ncount && found == UINT32_MAX)
    {
    redos_path_node *cur = &nodes[qh++];
    redos_edge *e;
    if (redos_charge(budget, 1) == PCRE2_REDOS_LIMIT)
      { rc = PCRE2_REDOS_LIMIT; goto done; }
    for (e = g->heads[cur->state]; e != NULL; e = e->next)
      {
      uint32_t ndepth = cur->depth + (e->epsilon ? 0u : 1u);
      uint32_t slot;
      if (ndepth > max_depth) continue;
      if (mark_depth[e->to] == stamp) continue;
      mark_depth[e->to] = stamp;
      if (ncount == ncap)
        {
        uint32_t nc = ncap * 2;
        redos_path_node *p = redos_realloc(m, nodes, nc * sizeof(redos_path_node));
        if (p == NULL) { rc = PCRE2_REDOS_ERROR; goto done; }
        nodes = p; ncap = nc;
        }
      slot = ncount++;
      nodes[slot].state = e->to;
      nodes[slot].depth = ndepth;
      nodes[slot].parent = qh - 1;
      nodes[slot].edge_id = e->id;
      if (!e->epsilon)
        {
        unsigned b;
        for (b = 0; b < 256; b++)
          if (e->label[b >> 3] & (1u << (b & 7))) break;
        nodes[slot].byte = (uint8_t)b;
        }
      if (e->to == target) { found = slot; break; }
      }
    }

  if (found == UINT32_MAX) { rc = 0; goto done; }

  {
  uint32_t len = nodes[found].depth;
  uint32_t k = len;
  uint32_t slot = found;
  if (len > max_depth) { rc = 0; goto done; }
  while (nodes[slot].parent != UINT32_MAX)
    {
    redos_path_node *nd = &nodes[slot];
    redos_edge *e = &g->edges[nd->edge_id];
    if (!e->epsilon) bytes_out[--k] = nd->byte;
    slot = nd->parent;
    }
  *len_out = len;
  }
  rc = 1;

done:
  if (rc != 1) redos_free_mem(m, nodes);
  else { *nodes_out = nodes; *n_out = ncount; }
  redos_free_mem(m, mark_depth);
  return rc;
}

/* ------------- product BFS for two distinct q->q pump paths -------------- */

/* A product node tracks one NFA state per side, the number of consuming steps
taken (identical on both sides because they share one pump byte), and whether
the sides have already used different consuming edges.  Epsilon moves are
expanded explicitly, so reconstructed paths are concrete NFA walks. */

#define REDOS_KIND_EPS1   0
#define REDOS_KIND_EPS2   1
#define REDOS_KIND_CONS   2

typedef struct redos_pump_node {
  uint32_t s1, s2;
  uint32_t depth;
  uint32_t parent;              /* queue index, UINT32_MAX for the root */
  uint32_t edge;                /* edge id used to enter this node */
  uint8_t  kind;                /* which side moved, or a paired consume */
  uint8_t  byte;                /* consumed byte (KIND_CONS only) */
  uint8_t  diverged;            /* sides used different consuming edges */
} redos_pump_node;

typedef struct redos_pump_result {
  redos_pump_node *nodes;
  uint32_t n;
  uint32_t root_index;
  uint32_t hit_index;
  unsigned char pump[REDOS_MAX_DEPTH];
  uint32_t pump_len;
} redos_pump_result;

static void pump_result_free(const pcre2_memctl *m, redos_pump_result *r)
{
  redos_free_mem(m, r->nodes);
  memset(r, 0, sizeof(*r));
}

static int pump_enqueue(redos_graph *g, redos_pump_node **nodes_p,
  uint32_t *ncap_p, uint32_t *ncount_p, uint32_t *seen, uint32_t n,
  uint32_t s1, uint32_t s2, uint32_t depth, uint32_t parent,
  uint32_t edge, uint8_t kind, uint8_t byte, uint8_t diverged,
  uint32_t *slot_out)
{
  const pcre2_memctl *m = &g->memctl;
  size_t key = ((size_t)(diverged ? 1u : 0u) * n + s1) * n + s2;
  uint32_t slot;
  if (seen[key]) { *slot_out = UINT32_MAX; return 0; }
  seen[key] = 1;
  if (*ncount_p == *ncap_p)
    {
    uint32_t ncap2 = *ncap_p * 2;
    redos_pump_node *p = redos_realloc(m, *nodes_p,
      ncap2 * sizeof(redos_pump_node));
    if (p == NULL) return PCRE2_REDOS_ERROR;
    *nodes_p = p;
    *ncap_p = ncap2;
    }
  slot = (*ncount_p)++;
  (*nodes_p)[slot].s1 = s1;
  (*nodes_p)[slot].s2 = s2;
  (*nodes_p)[slot].depth = depth;
  (*nodes_p)[slot].parent = parent;
  (*nodes_p)[slot].edge = edge;
  (*nodes_p)[slot].kind = kind;
  (*nodes_p)[slot].byte = byte;
  (*nodes_p)[slot].diverged = diverged;
  *slot_out = slot;
  return 0;
}

static int pump_search(redos_graph *g, redos_budget *budget,
  uint32_t q, redos_pump_result *res)
{
  const pcre2_memctl *m = &g->memctl;
  uint32_t n = g->n_states;
  uint32_t *seen;
  redos_pump_node *nodes = NULL;
  uint32_t ncap = 32, ncount = 0, qh = 0;
  int rc = 0;                       /* 0 = inconclusive, 1 = success */

  memset(res, 0, sizeof(*res));
  /* The product search keeps a 2*n*n visitation table.  Bound n so the table
  stays within a sane size; larger patterns are simply not certified rather
  than risking a huge allocation.  A failed allocation is also handled. */
  if (n > 2048) return 0;
  seen = redos_calloc(m, (size_t)2 * n * n * sizeof(uint32_t));
  if (seen == NULL) return PCRE2_REDOS_ERROR;
  nodes = redos_malloc(m, ncap * sizeof(redos_pump_node));
  if (nodes == NULL) { redos_free_mem(m, seen); return PCRE2_REDOS_ERROR; }

  {
  uint32_t slot;
  int r = pump_enqueue(g, &nodes, &ncap, &ncount, seen, n,
    q, q, 0, UINT32_MAX, UINT32_MAX, 0, 0, 0, &slot);
  if (r != 0) { redos_free_mem(m, seen); redos_free_mem(m, nodes); return r; }
  }

  while (qh < ncount)
    {
    redos_pump_node cur = nodes[qh++];
    redos_edge *e;
    if (redos_charge(budget, 1) == PCRE2_REDOS_LIMIT)
      { rc = PCRE2_REDOS_LIMIT; goto done; }

    /* epsilon moves on either side */
    for (e = g->heads[cur.s1]; e != NULL; e = e->next)
      {
      uint32_t slot;
      int r;
      if (!e->epsilon) continue;
      r = pump_enqueue(g, &nodes, &ncap, &ncount, seen, n,
        e->to, cur.s2, cur.depth, qh - 1, e->id,
        REDOS_KIND_EPS1, 0, cur.diverged, &slot);
      if (r != 0) { rc = r; goto done; }
      }
    for (e = g->heads[cur.s2]; e != NULL; e = e->next)
      {
      uint32_t slot;
      int r;
      if (!e->epsilon) continue;
      r = pump_enqueue(g, &nodes, &ncap, &ncount, seen, n,
        cur.s1, e->to, cur.depth, qh - 1, e->id,
        REDOS_KIND_EPS2, 0, cur.diverged, &slot);
      if (r != 0) { rc = r; goto done; }
      }

    if (cur.depth >= REDOS_MAX_DEPTH) continue;

    /* paired consuming moves on one shared byte */
    {
    redos_edge *e1;
    for (e1 = g->heads[cur.s1]; e1 != NULL; e1 = e1->next)
      {
      redos_edge *e2;
      unsigned b;
      if (e1->epsilon) continue;
      for (b = 0; b < 256; b++)
        {
        if ((e1->label[b >> 3] & (1u << (b & 7))) == 0) continue;
        for (e2 = g->heads[cur.s2]; e2 != NULL; e2 = e2->next)
          {
          uint32_t slot;
          int r;
          uint8_t diverged;
          if (e2->epsilon) continue;
          if ((e2->label[b >> 3] & (1u << (b & 7))) == 0) continue;
          diverged = (uint8_t)(cur.diverged || (e1->id != e2->id));
          r = pump_enqueue(g, &nodes, &ncap, &ncount, seen, n,
            e1->to, e2->to, cur.depth + 1, qh - 1, e1->id,
            REDOS_KIND_CONS, (uint8_t)b, diverged, &slot);
          if (r != 0) { rc = r; goto done; }
          if (slot != UINT32_MAX && e1->to == q && e2->to == q &&
              diverged && cur.depth + 1 >= 1)
            {
            res->nodes = nodes;
            res->n = ncount;
            res->root_index = 0;
            res->hit_index = slot;
            res->pump_len = nodes[slot].depth;
            {
            uint32_t k = res->pump_len, s = slot;
            while (k > 0)
              {
              if (nodes[s].kind == REDOS_KIND_CONS)
                res->pump[--k] = nodes[s].byte;
              s = nodes[s].parent;
              }
            }
            redos_free_mem(m, seen);
            return 1;
            }
          }
        }
      }
    }
    }

done:
  redos_free_mem(m, seen);
  if (rc != 1) redos_free_mem(m, nodes);
  return rc;
}

/* Reconstruct the two concrete q->q step paths and the shared pump directly
from the product BFS parent chain.  The final step has edge_id == UINT32_MAX.
A CONS node stores side 1's edge id; side 2's edge is recovered by locating
the edge that performs the recorded state transition. */

static int build_proof_paths(redos_graph *g,
  const redos_pump_result *pr,
  redos_path_step **p1_out, uint32_t *l1_out,
  redos_path_step **p2_out, uint32_t *l2_out)
{
  const pcre2_memctl *m = &g->memctl;
  redos_path_step *p1 = NULL, *p2 = NULL;
  uint32_t l1 = 0, c1 = 0, l2 = 0, c2 = 0;
  uint32_t chain[256];
  uint32_t clen = 0, slot, k;

  slot = pr->hit_index;
  while (slot != pr->root_index)
    {
    if (clen >= 256) return PCRE2_REDOS_LIMIT;
    chain[clen++] = slot;
    slot = pr->nodes[slot].parent;
    }
  for (k = 0; k < clen / 2; k++)
    {
    uint32_t t = chain[k];
    chain[k] = chain[clen - 1 - k];
    chain[clen - 1 - k] = t;
    }

  c1 = c2 = 8;
  p1 = redos_malloc(m, c1 * sizeof(redos_path_step));
  p2 = redos_malloc(m, c2 * sizeof(redos_path_step));
  if (p1 == NULL || p2 == NULL) goto fail;

  p1[l1++].state = pr->nodes[pr->root_index].s1;
  p2[l2++].state = pr->nodes[pr->root_index].s2;

  for (k = 0; k < clen; k++)
    {
    const redos_pump_node *pn = &pr->nodes[chain[k]];

    if (pn->kind == REDOS_KIND_EPS1 || pn->kind == REDOS_KIND_CONS)
      {
      redos_edge *edge = &g->edges[pn->edge];
      if (l1 == c1)
        {
        redos_path_step *p = redos_realloc(m, p1,
          (c1 * 2) * sizeof(redos_path_step));
        if (p == NULL) goto fail;
        p1 = p; c1 *= 2;
        }
      p1[l1 - 1].edge_id = pn->edge;
      p1[l1].state = edge->to;
      l1++;
      }

    if (pn->kind == REDOS_KIND_EPS2 || pn->kind == REDOS_KIND_CONS)
      {
      uint32_t from = p2[l2 - 1].state;
      uint32_t to = pn->s2;
      redos_edge *e;
      uint32_t found = UINT32_MAX;
      for (e = g->heads[from]; e != NULL; e = e->next)
        if (e->to == to && e->epsilon == (pn->kind == REDOS_KIND_EPS2))
          { found = e->id; break; }
      if (found == UINT32_MAX) goto fail;
      if (l2 == c2)
        {
        redos_path_step *p = redos_realloc(m, p2,
          (c2 * 2) * sizeof(redos_path_step));
        if (p == NULL) goto fail;
        p2 = p; c2 *= 2;
        }
      p2[l2 - 1].edge_id = found;
      p2[l2].state = to;
      l2++;
      }
    }

  if (l1 == c1)
    {
    redos_path_step *p = redos_realloc(m, p1,
      (c1 + 1) * sizeof(redos_path_step));
    if (p == NULL) goto fail;
    p1 = p;
    }
  if (l2 == c2)
    {
    redos_path_step *p = redos_realloc(m, p2,
      (c2 + 1) * sizeof(redos_path_step));
    if (p == NULL) goto fail;
    p2 = p;
    }
  p1[l1 - 1].edge_id = UINT32_MAX;
  p2[l2 - 1].edge_id = UINT32_MAX;

  *p1_out = p1; *l1_out = l1;
  *p2_out = p2; *l2_out = l2;
  return 0;

fail:
  redos_free_mem(m, p1);
  redos_free_mem(m, p2);
  return PCRE2_REDOS_ERROR;
}

/* Compare the consuming-edge id sequences of two step paths. */

static int paths_consuming_differ(redos_graph *g,
  const redos_path_step *p1, uint32_t l1,
  const redos_path_step *p2, uint32_t l2)
{
  uint32_t i, j;
  uint32_t n1 = 0, n2 = 0;
  for (i = 0; i < l1; i++)
    if (p1[i].edge_id != UINT32_MAX && !g->edges[p1[i].edge_id].epsilon) n1++;
  for (j = 0; j < l2; j++)
    if (p2[j].edge_id != UINT32_MAX && !g->edges[p2[j].edge_id].epsilon) n2++;
  if (n1 != n2 || n1 == 0) return 0;
  i = j = 0;
  while (i < l1 && j < l2)
    {
    redos_edge *e1, *e2;
    while (i < l1 && (p1[i].edge_id == UINT32_MAX ||
                      g->edges[p1[i].edge_id].epsilon)) i++;
    while (j < l2 && (p2[j].edge_id == UINT32_MAX ||
                      g->edges[p2[j].edge_id].epsilon)) j++;
    if (i == l1 || j == l2) break;
    e1 = &g->edges[p1[i].edge_id];
    e2 = &g->edges[p2[j].edge_id];
    if (e1->id != e2->id) return 1;
    i++; j++;
    }
  return 0;
}

/* ---- universal rejection via finite subset-construction closure --------- */

static int subset_contains_accept(redos_graph *g,
  const uint32_t *set, uint32_t count)
{
  int ai = redos_state_index(g, g->accept_off);
  if (ai < 0) return 0;
  return redos_set_contains(set, count, (uint32_t)ai);
}

/* Returns 1 when the closure proof establishes rejection for every k >= 1,
0 when some iteration can accept, negative on error/limit. */

static int universal_rejection(redos_graph *g, redos_budget *budget,
  const uint32_t *a0, uint32_t a0_count,
  const unsigned char *pump, uint32_t pump_len,
  const unsigned char *suffix, uint32_t suffix_len)
{
  const pcre2_memctl *m = &g->memctl;
  redos_subset_list seen;
  uint32_t *cur, ccount;
  uint32_t i;
  int rc = 1;

  memset(&seen, 0, sizeof(seen));
  cur = redos_malloc(m, (a0_count ? a0_count : 1) * sizeof(uint32_t));
  if (cur == NULL) return PCRE2_REDOS_ERROR;
  memcpy(cur, a0, a0_count * sizeof(uint32_t));
  ccount = a0_count;

  for (;;)
    {
    uint32_t idx;
    int is_new = 0;
    uint32_t *after_suffix = NULL;
    uint32_t as_count = 0;
    int r;
    if (redos_charge(budget, 1) == PCRE2_REDOS_LIMIT)
      { rc = PCRE2_REDOS_LIMIT; goto out; }

    r = subset_list_push(m, &seen, cur, ccount, &idx, &is_new);
    if (r != 0) { rc = r; goto out; }
    if (!is_new) break;   /* subset repeated: closure complete */

    r = redos_subset_apply_string(g, budget, cur, ccount,
      suffix, suffix_len, &after_suffix, &as_count);
    if (r != 0) { rc = r; goto out; }
    if (subset_contains_accept(g, after_suffix, as_count))
      {
      redos_free_mem(m, after_suffix);
      rc = 0;                     /* some k can accept the whole subject */
      goto out;
      }
    redos_free_mem(m, after_suffix);

    {
    uint32_t *nxt = NULL;
    uint32_t ncount = 0;
    r = redos_subset_apply_string(g, budget, cur, ccount,
      pump, pump_len, &nxt, &ncount);
    if (r != 0) { rc = r; goto out; }
    redos_free_mem(m, cur);
    cur = nxt;
    ccount = ncount;
    }
    }

  /* Every distinct subset in the pump closure rejects the suffix. */
  for (i = 0; i < seen.n; i++)
    {
    uint32_t *after_suffix = NULL;
    uint32_t as_count = 0;
    int r = redos_subset_apply_string(g, budget, seen.sets[i], seen.counts[i],
      suffix, suffix_len, &after_suffix, &as_count);
    if (r != 0) { rc = r; goto out; }
    if (subset_contains_accept(g, after_suffix, as_count))
      {
      redos_free_mem(m, after_suffix);
      rc = 0;
      goto out;
      }
    redos_free_mem(m, after_suffix);
    }

out:
  redos_free_mem(m, cur);
  subset_list_free(m, &seen);
  return rc;
}

/* ------------------------------ orchestration ----------------------------- */

static int make_certificate(redos_graph *g,
  uint32_t q,
  const unsigned char *prefix, uint32_t prefix_len,
  const unsigned char *pump, uint32_t pump_len,
  const unsigned char *suffix, uint32_t suffix_len,
  const redos_path_step *p1, uint32_t l1,
  const redos_path_step *p2, uint32_t l2,
  pcre2_redos_certificate **out)
{
  const pcre2_memctl *m = &g->memctl;
  pcre2_redos_certificate *cert;
  redos_proof *proof;
  redos_path_step *cp1, *cp2;

  cert = redos_calloc(m, sizeof(pcre2_redos_certificate));
  proof = redos_calloc(m, sizeof(redos_proof));
  cp1 = redos_malloc(m, (l1 ? l1 : 1) * sizeof(redos_path_step));
  cp2 = redos_malloc(m, (l2 ? l2 : 1) * sizeof(redos_path_step));
  if (cert == NULL || proof == NULL || cp1 == NULL || cp2 == NULL) goto fail;

  /* The certificate stores byte-code OFFSETS, not internal state ordinals,
  so it stays valid when the graph is rebuilt independently during verify.
  Edge identities are deliberately not persisted; verify re-derives every
  connecting edge from the offset pairs. */
  {
  uint32_t j;
  for (j = 0; j < l1; j++)
    {
    cp1[j].state = g->offsets[p1[j].state];
    cp1[j].edge_id = UINT32_MAX;
    }
  for (j = 0; j < l2; j++)
    {
    cp2[j].state = g->offsets[p2[j].state];
    cp2[j].edge_id = UINT32_MAX;
    }
  }

  cert->prefix = redos_mem_dup(m, prefix, prefix_len);
  cert->pump = redos_mem_dup(m, pump, pump_len);
  cert->suffix = redos_mem_dup(m, suffix, suffix_len);
  if ((prefix_len > 0 && cert->prefix == NULL) ||
      (pump_len > 0 && cert->pump == NULL) ||
      (suffix_len > 0 && cert->suffix == NULL))
    goto fail;
  cert->prefix_len = prefix_len;
  cert->pump_len = pump_len;
  cert->suffix_len = suffix_len;

  proof->memctl = g->memctl;
  proof->q = g->offsets[q];
  proof->path1 = cp1;
  proof->path2 = cp2;
  proof->path1_len = l1;
  proof->path2_len = l2;
  cert->proof = proof;
  *out = cert;
  return 0;

fail:
  if (cert != NULL)
    {
    redos_free_mem(m, cert->prefix);
    redos_free_mem(m, cert->pump);
    redos_free_mem(m, cert->suffix);
    redos_free_mem(m, cert);
    }
  redos_free_mem(m, proof);
  redos_free_mem(m, cp1);
  redos_free_mem(m, cp2);
  *out = NULL;
  return PCRE2_REDOS_ERROR;
}

int redos_search(redos_graph *g, redos_budget *budget,
  pcre2_redos_certificate **out)
{
  const pcre2_memctl *m = &g->memctl;
  uint32_t *c0 = NULL;
  uint32_t c0_count = 0;
  uint32_t qi;
  int rc = PCRE2_REDOS_INCONCLUSIVE;

  *out = NULL;

  {
  int r = redos_closure_state(g, budget, 0, &c0, &c0_count);
  if (r != 0) return r;
  }

  for (qi = 0; qi < g->n_states; qi++)
    {
    unsigned char prefix[REDOS_MAX_DEPTH];
    unsigned char suffix[REDOS_MAX_DEPTH];
    uint32_t prefix_len = 0;
    redos_path_node *pnodes = NULL;
    uint32_t pn = 0;
    redos_pump_result pr;
    redos_path_step *p1 = NULL, *p2 = NULL;
    uint32_t l1 = 0, l2 = 0;
    uint32_t *a0 = NULL;
    uint32_t a0_count = 0;
    int r;
    int fatal = 0;

    memset(&pr, 0, sizeof(pr));
    if (redos_charge(budget, 1) == PCRE2_REDOS_LIMIT)
      { rc = PCRE2_REDOS_LIMIT; break; }

    /* reachability of q and a short prefix.  A negative result (LIMIT/ERROR)
    is fatal; an inconclusive result moves on to the next q. */
    r = concrete_path(g, budget, c0, c0_count, qi, REDOS_MAX_DEPTH,
      &pnodes, &pn, prefix, &prefix_len);
    if (r < 0) { rc = r; fatal = 1; goto candidate_done; }
    if (r != 1) continue;

    /* two distinct q->q paths sharing one pump */
    memset(&pr, 0, sizeof(pr));
    r = pump_search(g, budget, qi, &pr);
    if (r < 0) { rc = r; fatal = 1; goto candidate_done; }
    if (r != 1) { redos_free_mem(m, pnodes); continue; }
    if (pr.pump_len == 0)
      { pump_result_free(m, &pr); redos_free_mem(m, pnodes); continue; }

    r = build_proof_paths(g, &pr, &p1, &l1, &p2, &l2);
    if (r < 0) { rc = r; fatal = 1; goto candidate_done; }
    if (!paths_consuming_differ(g, p1, l1, p2, l2))
      {
      redos_free_mem(m, p1); redos_free_mem(m, p2);
      pump_result_free(m, &pr); redos_free_mem(m, pnodes);
      continue;
      }

    /* subset after the prefix must contain q */
    r = redos_subset_apply_string(g, budget, c0, c0_count,
      prefix, prefix_len, &a0, &a0_count);
    if (r < 0) { rc = r; fatal = 1; goto candidate_done; }
    if (!redos_set_contains(a0, a0_count, qi))
      {
      redos_free_mem(m, a0); redos_free_mem(m, p1); redos_free_mem(m, p2);
      pump_result_free(m, &pr); redos_free_mem(m, pnodes);
      continue;
      }

    /* choose a suffix that makes the universal rejection proof close */
    {
    unsigned sb;
    int found_suffix = 0;
    uint32_t suffix_len = 0;

    r = universal_rejection(g, budget, a0, a0_count,
      pr.pump, pr.pump_len, suffix, 0);
    if (r < 0) { rc = r; fatal = 1; goto candidate_done; }
    if (r == 1) found_suffix = 1;

    for (sb = 0; !found_suffix && sb < 256; sb++)
      {
      suffix[0] = (uint8_t)sb;
      r = universal_rejection(g, budget, a0, a0_count,
        pr.pump, pr.pump_len, suffix, 1);
      if (r < 0) { rc = r; fatal = 1; goto candidate_done; }
      if (r == 1) { found_suffix = 1; suffix_len = 1; }
      }

    if (!found_suffix)
      {
      redos_free_mem(m, a0); redos_free_mem(m, p1); redos_free_mem(m, p2);
      pump_result_free(m, &pr); redos_free_mem(m, pnodes);
      continue;
      }

    r = make_certificate(g, qi, prefix, prefix_len, pr.pump, pr.pump_len,
      suffix, suffix_len, p1, l1, p2, l2, out);
    if (r < 0) { rc = r; fatal = 1; goto candidate_done; }
    rc = PCRE2_REDOS_WITNESS;
    redos_free_mem(m, a0); redos_free_mem(m, p1); redos_free_mem(m, p2);
    pump_result_free(m, &pr); redos_free_mem(m, pnodes);
    break;
    }

candidate_done:
    redos_free_mem(m, a0); redos_free_mem(m, p1); redos_free_mem(m, p2);
    pump_result_free(m, &pr); redos_free_mem(m, pnodes);
    if (fatal) break;
    }

  redos_free_mem(m, c0);
  return rc;
}

/* ------------------------------- public API ------------------------------- */

int pcre2_redos_find(const pcre2_code *code, uint64_t max_work,
  pcre2_redos_certificate **out)
{
  redos_graph *g = NULL;
  redos_budget budget;
  int gr, sr;

  if (out == NULL) return PCRE2_REDOS_ERROR;
  *out = NULL;
  if (code == NULL) return PCRE2_REDOS_ERROR;

  budget.remaining = max_work;
  budget.exhausted = 0;

  gr = redos_graph_build(code, &budget, &g);
  if (gr != 0) return gr;

  sr = redos_search(g, &budget, out);
  redos_graph_free(g);

  if (sr != PCRE2_REDOS_WITNESS)
    {
    *out = NULL;
    return sr;
    }
  return PCRE2_REDOS_WITNESS;
}

void pcre2_redos_free(pcre2_redos_certificate *cert)
{
  redos_proof *proof;
  pcre2_memctl m;

  if (cert == NULL) return;
  proof = (redos_proof *)cert->proof;
  if (proof != NULL)
    {
    m = proof->memctl;
    redos_free_mem(&m, proof->path1);
    redos_free_mem(&m, proof->path2);
    redos_free_mem(&m, proof);
    }
  else
    {
    /* defensive fallback: nothing else we can safely do without an allocator */
    return;
    }
  redos_free_mem(&m, cert->prefix);
  redos_free_mem(&m, cert->pump);
  redos_free_mem(&m, cert->suffix);
  redos_free_mem(&m, cert);
}
