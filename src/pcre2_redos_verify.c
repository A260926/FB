/*************************************************
*       PCRE2 ReDoS certificate analysis        *
*************************************************/

/* Independent certificate verification.  Everything is re-derived from the
compiled byte code: the graph is rebuilt, the recorded q->q paths are walked
edge by edge, their consumed bytes are compared with the pump, their
distinctness is checked on consuming edge identities, and the universal
"prefix + pump^k + suffix rejects for every k >= 1" statement is established
by a finite subset-construction closure.  The matcher is never used. */

#define PCRE2_REDOS_INTERNAL
#define PCRE2_CODE_UNIT_WIDTH 8

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "pcre2_redos.h"

#include <string.h>

/* One consuming transition recorded while walking a proof path.  It is
expressed entirely in byte-code offsets and the edge predicate, so it can be
re-derived from a freshly rebuilt graph without relying on internal edge ids. */

typedef struct redos_cons_transition {
  uint32_t from_off;
  uint32_t to_off;
  uint8_t  label[REDOS_LABEL_BYTES];
} redos_cons_transition;

/* Walk one recorded step path.  Every step stores a byte-code offset; the
connecting edge is re-located in the rebuilt graph.  Consuming transitions
are collected, and each must accept the corresponding pump byte. */

static int check_step_path(redos_graph *g, const redos_proof *proof,
  const redos_path_step *path, uint32_t plen,
  const unsigned char *pump, uint32_t pump_len,
  redos_cons_transition *out, uint32_t *out_count)
{
  uint32_t i;
  uint32_t nbyte = 0;

  if (plen < 2) return 0;
  if (path[0].state != proof->q) return 0;
  if (path[plen - 1].state != proof->q) return 0;

  for (i = 0; i + 1 < plen; i++)
    {
    int from_idx = redos_state_index(g, path[i].state);
    int to_idx = redos_state_index(g, path[i + 1].state);
    redos_edge *e;
    redos_edge *chosen = NULL;
    if (from_idx < 0 || to_idx < 0) return 0;

    /* Several edges may share one (from,to) pair (for example an epsilon edge
    and a consuming self-loop).  Prefer a consuming edge whose predicate
    accepts the next pump byte; otherwise accept an epsilon edge. */
    for (e = g->heads[from_idx]; e != NULL; e = e->next)
      {
      if (e->to != (uint32_t)to_idx) continue;
      if (e->epsilon)
        {
        if (chosen == NULL) chosen = e;
        }
      else
        {
        unsigned b;
        if (nbyte >= pump_len) return 0;
        b = pump[nbyte];
        if ((e->label[b >> 3] & (1u << (b & 7))) != 0) { chosen = e; break; }
        if (chosen == NULL || chosen->epsilon) chosen = e;
        }
      }
    if (chosen == NULL) return 0;
    e = chosen;

    if (!e->epsilon)
      {
      unsigned b;
      int any = 0;
      if (nbyte >= pump_len) return 0;
      b = pump[nbyte];
      if ((e->label[b >> 3] & (1u << (b & 7))) == 0) return 0;
      for (b = 0; b < 256; b++)
        if (e->label[b >> 3] & (1u << (b & 7))) { any = 1; break; }
      if (!any) return 0;
      if (nbyte < pump_len)
        {
        out[nbyte].from_off = path[i].state;
        out[nbyte].to_off = path[i + 1].state;
        memcpy(out[nbyte].label, e->label, REDOS_LABEL_BYTES);
        }
      nbyte++;
      }
    }

  if (nbyte != pump_len) return 0;
  *out_count = nbyte;
  return 1;
}

/* Two paths are genuinely different only if their consuming transition
sequences differ (an epsilon-only re-scheduling does not count). */

static int transitions_differ(const redos_cons_transition *a,
  const redos_cons_transition *b, uint32_t n)
{
  uint32_t i;
  if (n == 0) return 0;
  for (i = 0; i < n; i++)
    {
    if (a[i].from_off != b[i].from_off || a[i].to_off != b[i].to_off)
      return 1;
    if (memcmp(a[i].label, b[i].label, REDOS_LABEL_BYTES) != 0)
      return 1;
    }
  return 0;
}

/* Finite closure proof that, for every k >= 1, prefix + pump^k + suffix is
rejected.  A0 is the epsilon-closed subset after reading the prefix. */

static int check_universal_rejection(redos_graph *g,
  redos_budget *budget,
  const uint32_t *a0, uint32_t a0_count,
  const unsigned char *pump, uint32_t pump_len,
  const unsigned char *suffix, uint32_t suffix_len)
{
  const pcre2_memctl *m = &g->memctl;
  uint32_t **seen_sets = NULL;
  uint32_t *seen_counts = NULL;
  uint32_t seen_n = 0, seen_cap = 0;
  uint32_t *cur, ccount;
  int accept_idx;
  int rc = 1;
  uint32_t i;

  accept_idx = redos_state_index(g, g->accept_off);
  if (accept_idx < 0) return 0;

  cur = redos_malloc(m, (a0_count ? a0_count : 1) * sizeof(uint32_t));
  if (cur == NULL) return PCRE2_REDOS_ERROR;
  memcpy(cur, a0, a0_count * sizeof(uint32_t));
  ccount = a0_count;

  for (;;)
    {
    uint32_t j, repeated = 0, idx = 0;
    uint32_t *after_suffix = NULL;
    uint32_t as_count = 0;
    int r;

    if (redos_charge(budget, 1) == PCRE2_REDOS_LIMIT)
      { rc = PCRE2_REDOS_LIMIT; goto out; }

    for (j = 0; j < seen_n; j++)
      if (redos_set_equal(seen_sets[j], seen_counts[j], cur, ccount))
        { repeated = 1; idx = j; break; }
    if (repeated)
      {
      /* the suffix rejection of this set was checked when first seen */
      (void)idx;
      break;
      }

    if (seen_n == seen_cap)
      {
      uint32_t nc = seen_cap ? seen_cap * 2 : 8;
      uint32_t **ps = redos_realloc(m, seen_sets, nc * sizeof(uint32_t *));
      uint32_t *pc = redos_realloc(m, seen_counts, nc * sizeof(uint32_t));
      if (ps == NULL || pc == NULL)
        {
        if (ps != NULL) seen_sets = ps;
        if (pc != NULL) seen_counts = pc;
        rc = PCRE2_REDOS_ERROR; goto out;
        }
      seen_sets = ps;
      seen_counts = pc;
      seen_cap = nc;
      }
    seen_sets[seen_n] = redos_malloc(m, (ccount ? ccount : 1) * sizeof(uint32_t));
    if (seen_sets[seen_n] == NULL) { rc = PCRE2_REDOS_ERROR; goto out; }
    memcpy(seen_sets[seen_n], cur, ccount * sizeof(uint32_t));
    seen_counts[seen_n] = ccount;
    seen_n++;

    /* this subset (reachable for some k >= 1) must reject the suffix */
    r = redos_subset_apply_string(g, budget, cur, ccount,
      suffix, suffix_len, &after_suffix, &as_count);
    if (r != 0) { rc = r; goto out; }
    if (redos_set_contains(after_suffix, as_count, (uint32_t)accept_idx))
      {
      redos_free_mem(m, after_suffix);
      rc = 0;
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

  /* re-check every recorded set once more, independently of insertion order */
  for (i = 0; i < seen_n; i++)
    {
    uint32_t *after_suffix = NULL;
    uint32_t as_count = 0;
    int r = redos_subset_apply_string(g, budget, seen_sets[i], seen_counts[i],
      suffix, suffix_len, &after_suffix, &as_count);
    if (r != 0) { rc = r; goto out; }
    if (redos_set_contains(after_suffix, as_count, (uint32_t)accept_idx))
      {
      redos_free_mem(m, after_suffix);
      rc = 0;
      goto out;
      }
    redos_free_mem(m, after_suffix);
    }

out:
  if (seen_sets != NULL)
    for (i = 0; i < seen_n; i++) redos_free_mem(m, seen_sets[i]);
  redos_free_mem(m, seen_sets);
  redos_free_mem(m, seen_counts);
  redos_free_mem(m, cur);
  return rc;
}

int redos_verify_graph(redos_graph *g, redos_budget *budget,
  const pcre2_redos_certificate *cert)
{
  const redos_proof *proof;
  redos_cons_transition t1[PCRE2_REDOS_MAX_PART + 1];
  redos_cons_transition t2[PCRE2_REDOS_MAX_PART + 1];
  uint32_t n1 = 0, n2 = 0;
  uint32_t *a0 = NULL;
  uint32_t a0_count = 0;
  int q_idx;
  int r;

  if (cert == NULL) return 0;
  if (cert->prefix == NULL || cert->pump == NULL || cert->suffix == NULL)
    return 0;
  if (cert->prefix_len > PCRE2_REDOS_MAX_PART ||
      cert->pump_len > PCRE2_REDOS_MAX_PART ||
      cert->suffix_len > PCRE2_REDOS_MAX_PART)
    return 0;
  if (cert->pump_len == 0) return 0;
  proof = (const redos_proof *)cert->proof;
  if (proof == NULL) return 0;

  q_idx = redos_state_index(g, proof->q);
  if (q_idx < 0) return 0;

  /* the two recorded paths, re-derived purely from byte-code offsets */
  if (!check_step_path(g, proof, proof->path1, proof->path1_len,
      cert->pump, (uint32_t)cert->pump_len, t1, &n1)) return 0;
  if (!check_step_path(g, proof, proof->path2, proof->path2_len,
      cert->pump, (uint32_t)cert->pump_len, t2, &n2)) return 0;
  if (n1 != n2 || n1 == 0) return 0;
  if (!transitions_differ(t1, t2, n1)) return 0;

  /* prefix: start closure -> prefix subset, which must contain q */
  {
  uint32_t *c0 = NULL;
  uint32_t c0_count = 0;
  r = redos_closure_state(g, budget, 0, &c0, &c0_count);
  if (r != 0) return 0;
  r = redos_subset_apply_string(g, budget, c0, c0_count,
    cert->prefix, (uint32_t)cert->prefix_len, &a0, &a0_count);
  redos_free_mem(&g->memctl, c0);
  if (r != 0) return 0;
  }
  if (!redos_set_contains(a0, a0_count, (uint32_t)q_idx)) return 0;

  /* universal rejection for every k >= 1 */
  r = check_universal_rejection(g, budget, a0, a0_count,
    cert->pump, (uint32_t)cert->pump_len,
    cert->suffix, (uint32_t)cert->suffix_len);
  redos_free_mem(&g->memctl, a0);
  if (r != 1) return 0;
  return 1;
}

/* Public entry point: rebuild the graph from the same compiled object and
re-check every part of the certificate from scratch. */

int pcre2_redos_verify(const pcre2_code *code,
  const pcre2_redos_certificate *cert)
{
  redos_graph *g = NULL;
  redos_budget budget;
  int gr, result = 0;

  if (code == NULL || cert == NULL) return 0;
  budget.remaining = UINT64_MAX;
  budget.exhausted = 0;
  gr = redos_graph_build(code, &budget, &g);
  if (gr != 0) return 0;
  result = redos_verify_graph(g, &budget, cert);
  redos_graph_free(g);
  return result;
}

/* Read-only proof inspection for external contract tests.  The path step
states are byte-code offsets, so they are copied verbatim. */

int pcre2_redos_cert_proof(const pcre2_redos_certificate *cert,
  uint32_t *ring_offset,
  uint32_t *path1, uint32_t *path1_len,
  uint32_t *path2, uint32_t *path2_len)
{
  const redos_proof *proof;
  uint32_t i;

  if (cert == NULL) return 0;
  proof = (const redos_proof *)cert->proof;
  if (proof == NULL || proof->path1 == NULL || proof->path2 == NULL)
    return 0;
  if (proof->path1_len < 2 || proof->path2_len < 2)
    return 0;
  if (proof->path1_len > PCRE2_REDOS_MAX_PATH ||
      proof->path2_len > PCRE2_REDOS_MAX_PATH)
    return 0;
  if (proof->path1[0].state != proof->q ||
      proof->path1[proof->path1_len - 1].state != proof->q ||
      proof->path2[0].state != proof->q ||
      proof->path2[proof->path2_len - 1].state != proof->q)
    return 0;

  if (ring_offset != NULL) *ring_offset = proof->q;
  if (path1_len != NULL) *path1_len = proof->path1_len;
  if (path2_len != NULL) *path2_len = proof->path2_len;
  if (path1 != NULL)
    for (i = 0; i < proof->path1_len; i++)
      path1[i] = proof->path1[i].state;
  if (path2 != NULL)
    for (i = 0; i < proof->path2_len; i++)
      path2[i] = proof->path2[i].state;
  return 1;
}
