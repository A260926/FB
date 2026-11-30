/*************************************************
*       PCRE2 ReDoS certificate analysis        *
*************************************************/

/* Contract tests for the ReDoS certificate library.  Only the public API in
pcre2_redos.h is used (the internal graph structures are never referenced),
and every pattern and subject is synthesized locally.  The four required
groups bytecode, pumps, suffix and verify are registered through the
task_support/check.h case interface. */

#define PCRE2_CODE_UNIT_WIDTH 8
#include "pcre2.h"
#include "pcre2_redos.h"
#include "task_support/check.h"

#include <stdlib.h>
#include <string.h>

#define REDOS_OPTIONS \
  (PCRE2_NO_AUTO_POSSESS | PCRE2_NO_START_OPTIMIZE | PCRE2_DOTALL)
#define REDOS_BUDGET 2000000u

/* ----------------------------- small helpers ----------------------------- */

static pcre2_code *compile_pat(const char *pat)
{
  int e;
  PCRE2_SIZE o;
  return pcre2_compile((PCRE2_SPTR)pat, PCRE2_ZERO_TERMINATED,
    REDOS_OPTIONS, &e, &o, NULL);
}

static pcre2_redos_certificate *must_find(const pcre2_code *re)
{
  pcre2_redos_certificate *cert = NULL;
  int rc = pcre2_redos_find(re, REDOS_BUDGET, &cert);
  if (rc != PCRE2_REDOS_WITNESS || cert == NULL) return NULL;
  if (!(cert->pump_len > 0 && cert->pump_len <= PCRE2_REDOS_MAX_PART))
    { pcre2_redos_free(cert); return NULL; }
  if (!(cert->prefix_len <= PCRE2_REDOS_MAX_PART &&
        cert->suffix_len <= PCRE2_REDOS_MAX_PART))
    { pcre2_redos_free(cert); return NULL; }
  return cert;
}

static void build_subject(const pcre2_redos_certificate *cert, unsigned k,
  unsigned char *buf, size_t *len_out)
{
  size_t n = 0;
  unsigned i, j;
  memcpy(buf, cert->prefix, cert->prefix_len);
  n += cert->prefix_len;
  for (i = 0; i < k; i++)
    for (j = 0; j < cert->pump_len; j++)
      buf[n++] = cert->pump[j];
  memcpy(buf + n, cert->suffix, cert->suffix_len);
  n += cert->suffix_len;
  *len_out = n;
}

/* Run one bounded match; returns the pcre2_match() result code. */

static int bounded_match(const pcre2_code *re, const unsigned char *s,
  size_t n, uint32_t limit)
{
  pcre2_match_data *md = pcre2_match_data_create_from_pattern(re, NULL);
  pcre2_match_context *ctx = pcre2_match_context_create(NULL);
  int rc;
  TASK_CHECK(md != NULL && ctx != NULL);
  TASK_CHECK(pcre2_set_match_limit(ctx, limit) == 0);
  rc = pcre2_match(re, s, n, 0, 0, md, ctx);
  pcre2_match_context_free(ctx);
  pcre2_match_data_free(md);
  return rc;
}

/* Smallest match_limit that still yields NOMATCH (binary search). */

static uint32_t min_match_limit(const pcre2_code *re,
  const unsigned char *s, size_t n)
{
  uint32_t lo = 1, hi = 1u << 22;
  TASK_CHECK(bounded_match(re, s, n, hi) == PCRE2_ERROR_NOMATCH);
  while (lo < hi)
    {
    uint32_t mid = lo + (hi - lo) / 2;
    int rc = bounded_match(re, s, n, mid);
    TASK_CHECK(rc == PCRE2_ERROR_MATCHLIMIT || rc == PCRE2_ERROR_NOMATCH);
    if (rc == PCRE2_ERROR_MATCHLIMIT) lo = mid + 1; else hi = mid;
    }
  TASK_CHECK(bounded_match(re, s, n, lo) == PCRE2_ERROR_NOMATCH);
  return lo;
}

/* Count consuming steps in a proof path by comparing successive offsets. */

static unsigned path_consuming_count(const pcre2_code *re,
  const uint32_t *path, uint32_t len)
{
  unsigned consuming = 0;
  uint32_t i;
  for (i = 0; i + 1 < len; i++)
    {
    pcre2_redos_opinfo info;
    TASK_CHECK(pcre2_redos_inspect(re, path[i], &info) == 1);
    if (info.consuming) consuming++;
    }
  return consuming;
}

/* ----------------------- bytecode group cases ---------------------------- */

static int bytecode_group_repeat(void)
{
  pcre2_code *re = compile_pat("\\A(a|aa)+\\z");
  pcre2_redos_certificate *cert;
  pcre2_redos_opinfo info;
  uint32_t ring, code_len, off;
  int saw_group_repeat = 0;

  TASK_CHECK(re != NULL);
  cert = must_find(re);
  TASK_CHECK(pcre2_redos_cert_proof(cert, &ring, NULL, NULL, NULL, NULL) == 1);
  TASK_CHECK(pcre2_redos_inspect(re, ring, &info) == 1);
  TASK_CHECK(pcre2_redos_code_length(re, &code_len) == 1);
  TASK_CHECK(code_len > ring);

  /* Scan the byte code: an unbounded group repeat must be a real back edge. */
  for (off = 0; off < code_len; off++)
    {
    pcre2_redos_opinfo oi;
    if (pcre2_redos_inspect(re, off, &oi) != 1) continue;
    if (oi.has_link)
      {
      pcre2_redos_opinfo target;
      TASK_CHECK(oi.link_target < code_len);
      TASK_CHECK(pcre2_redos_inspect(re, oi.link_target, &target) == 1);
      }
    if (oi.group_repeat)
      {
      /* an unbounded repeat KET jumps backwards to its bracket start */
      saw_group_repeat = 1;
      TASK_CHECK(oi.has_link == 1);
      TASK_CHECK(oi.link_target < off);
      }
    }
  TASK_CHECK(saw_group_repeat == 1);
  pcre2_redos_free(cert);
  pcre2_code_free(re);
  return 0;
}

static int bytecode_compact_repeat(void)
{
  /* The inner a+ is emitted as a compact OP_PLUS style repeat, not rejected. */
  pcre2_code *re = compile_pat("\\A(?:a+)+b\\z");
  pcre2_redos_certificate *cert;
  pcre2_redos_opinfo info;
  uint32_t code_len, off;
  int saw_compact = 0;

  TASK_CHECK(re != NULL);
  cert = must_find(re);
  TASK_CHECK(pcre2_redos_code_length(re, &code_len) == 1);
  for (off = 0; off < code_len; off++)
    {
    pcre2_redos_opinfo oi;
    if (pcre2_redos_inspect(re, off, &oi) != 1) continue;
    if (oi.repeating && oi.consuming && !oi.group_repeat) saw_compact = 1;
    }
  TASK_CHECK(saw_compact == 1);
  TASK_CHECK(pcre2_redos_inspect(re, 0, &info) == 1);
  pcre2_redos_free(cert);
  pcre2_code_free(re);
  return 0;
}

static int bytecode_class_repeat(void)
{
  /* Explicit bitmap class repeated inside an ambiguous group. */
  pcre2_code *re = compile_pat("\\A(?:[ab]|a[ab])+c\\z");
  pcre2_redos_certificate *cert;
  uint32_t code_len, off;
  int saw_class = 0, saw_repeat = 0;

  TASK_CHECK(re != NULL);
  cert = must_find(re);
  TASK_CHECK(pcre2_redos_code_length(re, &code_len) == 1);
  for (off = 0; off < code_len; off++)
    {
    pcre2_redos_opinfo oi;
    if (pcre2_redos_inspect(re, off, &oi) != 1) continue;
    if (oi.consuming && oi.length == 33) saw_class = 1;       /* bitmap class */
    if (oi.repeating) saw_repeat = 1;
    }
  TASK_CHECK(saw_class == 1);
  TASK_CHECK(saw_repeat == 1);
  pcre2_redos_free(cert);
  pcre2_code_free(re);
  return 0;
}

static int bytecode_jump_targets(void)
{
  pcre2_code *re = compile_pat("\\A(?:ab|abab)+c\\z");
  pcre2_redos_certificate *cert;
  uint32_t code_len, off;

  TASK_CHECK(re != NULL);
  cert = must_find(re);
  TASK_CHECK(pcre2_redos_code_length(re, &code_len) == 1);

  /* Every link target must land on a valid instruction boundary. */
  for (off = 0; off < code_len; off++)
    {
    pcre2_redos_opinfo oi, target;
    if (pcre2_redos_inspect(re, off, &oi) != 1) continue;
    if (oi.has_link)
      {
      TASK_CHECK(oi.link_target < code_len);
      TASK_CHECK(pcre2_redos_inspect(re, oi.link_target, &target) == 1);
      }
    }
  pcre2_redos_free(cert);
  pcre2_code_free(re);
  return 0;
}

/* ------------------------- pumps group cases ----------------------------- */

static const char *witness_patterns[] = {
  "\\A(a|aa)+\\z",
  "\\A(?:ab|abab)+c\\z",
  "\\A(?:a+)+b\\z",
  /* non-greedy variants share the same underlying edge semantics */
  "\\A(a|aa)+?\\z",
  "\\A(?:ab|abab)+?c\\z",
  "\\A(?:a+?)+?b\\z",
  /* character renames must not change the analysis */
  "\\A(x|xx)+\\z",
  "\\A(?:mn|mnmn)+q\\z",
  /* extra capturing/non-capturing grouping around the ambiguity */
  "\\A((a|aa)+)\\z",
  "\\A(?:(?:a|aa)+)b\\z",
  NULL
};

static int pumps_two_distinct_paths(void)
{
  int pi;
  for (pi = 0; witness_patterns[pi] != NULL; pi++)
    {
    pcre2_code *re = compile_pat(witness_patterns[pi]);
    pcre2_redos_certificate *cert;
    uint32_t ring, p1[PCRE2_REDOS_MAX_PATH], p2[PCRE2_REDOS_MAX_PATH];
    uint32_t l1 = 0, l2 = 0, c1, c2, i;
    int differ = 0;

    TASK_CHECK(re != NULL);
    cert = must_find(re);
    TASK_CHECK(pcre2_redos_cert_proof(cert, &ring, p1, &l1, p2, &l2) == 1);
    TASK_CHECK(l1 >= 2 && l2 >= 2);
    TASK_CHECK(p1[0] == ring && p1[l1 - 1] == ring);
    TASK_CHECK(p2[0] == ring && p2[l2 - 1] == ring);

    /* every recorded offset is a real instruction */
    for (i = 0; i < l1; i++)
      {
      pcre2_redos_opinfo info;
      TASK_CHECK(pcre2_redos_inspect(re, p1[i], &info) == 1);
      }
    for (i = 0; i < l2; i++)
      {
      pcre2_redos_opinfo info;
      TASK_CHECK(pcre2_redos_inspect(re, p2[i], &info) == 1);
      }

    c1 = path_consuming_count(re, p1, l1);
    c2 = path_consuming_count(re, p2, l2);
    TASK_CHECK(c1 > 0 && c2 > 0);
    TASK_CHECK(c1 == cert->pump_len && c2 == cert->pump_len);

    /* the two walks are genuinely different, not re-ordered epsilons */
    if (l1 != l2) differ = 1;
    else for (i = 0; i < l1; i++) if (p1[i] != p2[i]) { differ = 1; break; }
    TASK_CHECK(differ == 1);

    pcre2_redos_free(cert);
    pcre2_code_free(re);
    }
  return 0;
}

static int pumps_always_nonempty(void)
{
  int pi;
  for (pi = 0; witness_patterns[pi] != NULL; pi++)
    {
    pcre2_code *re = compile_pat(witness_patterns[pi]);
    pcre2_redos_certificate *cert = must_find(re);
    TASK_CHECK(cert->pump_len >= 1);
    pcre2_redos_free(cert);
    pcre2_code_free(re);
    }
  return 0;
}

static int pumps_no_zero_length_witness(void)
{
  pcre2_redos_certificate *cert = NULL;
  pcre2_code *re;
  int rc;

  /* finite ambiguity: no pumpable divergence, must not certify */
  re = compile_pat("\\A(?:a|aa)\\z");
  TASK_CHECK(re != NULL);
  rc = pcre2_redos_find(re, REDOS_BUDGET, &cert);
  TASK_CHECK(rc != PCRE2_REDOS_WITNESS);
  TASK_CHECK(cert == NULL);
  pcre2_code_free(re);

  /* nullable quantified operand: rejected as unsupported, never a witness */
  cert = NULL;
  re = compile_pat("\\A(?:a?)*b\\z");
  TASK_CHECK(re != NULL);
  rc = pcre2_redos_find(re, REDOS_BUDGET, &cert);
  TASK_CHECK(rc != PCRE2_REDOS_WITNESS);
  TASK_CHECK(cert == NULL);
  pcre2_code_free(re);
  return 0;
}

static int pumps_accepting_bypass_counterexample(void)
{
  pcre2_code *re = compile_pat("\\A(?:(a|aa)+|[\\x00-\\xff]*)\\z");
  pcre2_redos_certificate *cert = NULL;
  pcre2_match_data *md;
  unsigned char pumpish[16];
  int rc;

  TASK_CHECK(re != NULL);
  rc = pcre2_redos_find(re, REDOS_BUDGET, &cert);
  TASK_CHECK(rc != PCRE2_REDOS_WITNESS);   /* an all-byte accepting branch wins */
  TASK_CHECK(cert == NULL);

  /* demonstrate the bypass really accepts an all-a string (so no universal
  rejection claim could hold) */
  memset(pumpish, 'a', sizeof(pumpish));
  md = pcre2_match_data_create_from_pattern(re, NULL);
  TASK_CHECK(md != NULL);
  rc = pcre2_match(re, pumpish, sizeof(pumpish), 0, 0, md, NULL);
  TASK_CHECK(rc > 0);                        /* anchored \A...\z full match */
  {
  PCRE2_SIZE *ov = pcre2_get_ovector_pointer(md);
  TASK_CHECK(ov[0] == 0 && ov[1] == sizeof(pumpish));
  }
  pcre2_match_data_free(md);
  pcre2_code_free(re);
  return 0;
}

/* ------------------------- suffix group cases ---------------------------- */

static int suffix_empty_breaks_proof(void)
{
  pcre2_code *re = compile_pat("\\A(a|aa)+\\z");
  pcre2_redos_certificate *cert = must_find(re);
  pcre2_redos_certificate copy = *cert;     /* shallow copy, shared strings */
  size_t saved_len = copy.suffix_len;
  int v;

  /* with no suffix, some pump repetition is itself acceptable */
  copy.suffix_len = 0;
  v = pcre2_redos_verify(re, &copy);
  TASK_CHECK(v == 0);

  /* the untouched original still verifies */
  TASK_CHECK(cert->suffix_len == saved_len);
  TASK_CHECK(pcre2_redos_verify(re, cert) == 1);
  pcre2_redos_free(cert);
  pcre2_code_free(re);
  return 0;
}

static int suffix_mutated_pump_rejected(void)
{
  pcre2_code *re = compile_pat("\\A(?:ab|abab)+c\\z");
  pcre2_redos_certificate *cert = must_find(re);
  unsigned char *bad_pump;
  pcre2_redos_certificate copy = *cert;
  int v;

  bad_pump = malloc(cert->pump_len);
  TASK_CHECK(bad_pump != NULL);
  memcpy(bad_pump, cert->pump, cert->pump_len);
  bad_pump[0] = (unsigned char)(bad_pump[0] == 'a' ? 'z' : 'a');
  copy.pump = bad_pump;

  v = pcre2_redos_verify(re, &copy);
  TASK_CHECK(v == 0);
  TASK_CHECK(pcre2_redos_verify(re, cert) == 1);

  free(bad_pump);
  pcre2_redos_free(cert);
  pcre2_code_free(re);
  return 0;
}

static int suffix_corrupt_proof_defensive(void)
{
  pcre2_code *re = compile_pat("\\A(?:a+)+b\\z");
  pcre2_redos_certificate *cert = must_find(re);
  pcre2_redos_certificate copy = *cert;

  copy.proof = NULL;                         /* corrupted proof pointer */
  TASK_CHECK(pcre2_redos_verify(re, &copy) == 0);

  copy = *cert;
  copy.prefix = NULL;                        /* corrupted required string */
  TASK_CHECK(pcre2_redos_verify(re, &copy) == 0);

  TASK_CHECK(pcre2_redos_verify(re, cert) == 1);
  pcre2_redos_free(cert);
  pcre2_code_free(re);
  return 0;
}

static int suffix_oversized_parts_rejected(void)
{
  pcre2_code *re = compile_pat("\\A(a|aa)+\\z");
  pcre2_redos_certificate *cert = must_find(re);
  pcre2_redos_certificate copy = *cert;

  copy.pump_len = PCRE2_REDOS_MAX_PART + 1;
  TASK_CHECK(pcre2_redos_verify(re, &copy) == 0);
  TASK_CHECK(pcre2_redos_verify(re, cert) == 1);
  pcre2_redos_free(cert);
  pcre2_code_free(re);
  return 0;
}

static int suffix_mutated_prefix_and_suffix(void)
{
  pcre2_code *re = compile_pat("\\A(a|aa)+\\z");
  pcre2_redos_certificate *cert = must_find(re);
  unsigned char *bad_prefix;
  pcre2_redos_certificate copy;

  /* corrupted prefix copy: the ring entry can no longer be reached */
  bad_prefix = malloc(cert->prefix_len + 1);
  TASK_CHECK(bad_prefix != NULL);
  memcpy(bad_prefix, cert->prefix, cert->prefix_len);
  bad_prefix[cert->prefix_len] = (unsigned char)
    (cert->prefix_len ? (char)(cert->prefix[0] + 1) : 'z');
  copy = *cert;
  copy.prefix = bad_prefix;
  copy.prefix_len = cert->prefix_len + 1;
  TASK_CHECK(pcre2_redos_verify(re, &copy) == 0);
  free(bad_prefix);

  /* corrupted suffix copy: claim a suffix longer than the 16 byte contract
  limit; verify must reject without trusting the stored proof */
  copy = *cert;
  copy.suffix_len = PCRE2_REDOS_MAX_PART + 1;
  TASK_CHECK(pcre2_redos_verify(re, &copy) == 0);

  TASK_CHECK(pcre2_redos_verify(re, cert) == 1);
  pcre2_redos_free(cert);
  pcre2_code_free(re);
  return 0;
}

/* ------------------------- verify group cases ---------------------------- */

static int verify_certificates_and_nonwitnesses(void)
{
  int pi;
  for (pi = 0; witness_patterns[pi] != NULL; pi++)
    {
    pcre2_code *re = compile_pat(witness_patterns[pi]);
    pcre2_redos_certificate *cert = must_find(re);
    TASK_CHECK(pcre2_redos_verify(re, cert) == 1);
    pcre2_redos_free(cert);
    pcre2_code_free(re);
    }

  {
  pcre2_redos_certificate *cert = NULL;
  pcre2_code *re = compile_pat("\\A(?:a|aa)\\z");
  TASK_CHECK(re != NULL);
  TASK_CHECK(pcre2_redos_find(re, REDOS_BUDGET, &cert) !=
    PCRE2_REDOS_WITNESS);
  TASK_CHECK(cert == NULL);
  pcre2_code_free(re);
  }
  return 0;
}

static int verify_low_budget_then_retry(void)
{
  static const uint64_t tiny[] = { 0, 1, 2, 4, 8, 16, 32, 64 };
  size_t i;
  int saw_limit = 0;
  pcre2_code *re = compile_pat("\\A(a|aa)+\\z");
  TASK_CHECK(re != NULL);

  for (i = 0; i < sizeof(tiny) / sizeof(tiny[0]); i++)
    {
    pcre2_redos_certificate *cert = NULL;
    int rc = pcre2_redos_find(re, tiny[i], &cert);
    TASK_CHECK(rc != PCRE2_REDOS_WITNESS);
    TASK_CHECK(cert == NULL);                 /* no half certificate */
    if (rc == PCRE2_REDOS_LIMIT) saw_limit = 1;
    }
  TASK_CHECK(saw_limit == 1);                 /* LIMIT is actually reported */

  /* a generous budget on the same object succeeds */
  {
  pcre2_redos_certificate *cert = must_find(re);
  TASK_CHECK(cert != NULL);
  TASK_CHECK(pcre2_redos_verify(re, cert) == 1);
  pcre2_redos_free(cert);
  }
  pcre2_code_free(re);
  return 0;
}

/* Custom allocator with a controllable failure point. */

struct redos_alloc_state {
  unsigned long calls;
  unsigned long fail_after;   /* 0 means never fail */
};

static void *test_malloc(size_t size, void *data)
{
  struct redos_alloc_state *st = data;
  st->calls++;
  if (st->fail_after != 0 && st->calls >= st->fail_after) return NULL;
  return malloc(size);
}

static void test_free(void *ptr, void *data)
{
  (void)data;
  free(ptr);
}

static int verify_allocation_failure_retry(void)
{
  pcre2_general_context *gc;
  pcre2_compile_context *cc;
  struct redos_alloc_state st;
  pcre2_code *re;
  int e, saw_error = 0;
  unsigned long healthy_calls, threshold;
  PCRE2_SIZE o;

  st.calls = 0;
  st.fail_after = 0;
  gc = pcre2_general_context_create(test_malloc, test_free, &st);
  TASK_CHECK(gc != NULL);
  cc = pcre2_compile_context_create(gc);
  TASK_CHECK(cc != NULL);
  re = pcre2_compile((PCRE2_SPTR)"\\A(a|aa)+\\z", PCRE2_ZERO_TERMINATED,
    REDOS_OPTIONS, &e, &o, cc);
  TASK_CHECK(re != NULL);

  /* First measure how many allocations a healthy analysis actually performs. */
  {
  pcre2_redos_certificate *probe = NULL;
  int rc;
  st.calls = 0;
  st.fail_after = 0;
  rc = pcre2_redos_find(re, REDOS_BUDGET, &probe);
  TASK_CHECK(rc == PCRE2_REDOS_WITNESS && probe != NULL);
  healthy_calls = st.calls;
  pcre2_redos_free(probe);
  }
  TASK_CHECK(healthy_calls > 1);

  /* Inject a failure at every real allocation point 1..healthy_calls.  A run
  that cannot complete returns ERROR (or LIMIT) and never hands out a cert; a
  run that still succeeds yields a fully valid cert. */
  for (threshold = 1; threshold <= healthy_calls; threshold++)
    {
    pcre2_redos_certificate *cert = NULL;
    int rc;
    st.calls = 0;
    st.fail_after = threshold;
    rc = pcre2_redos_find(re, REDOS_BUDGET, &cert);
    if (rc == PCRE2_REDOS_WITNESS)
      {
      /* the failure landed on a redundant pre-grow allocation: the returned
      cert must still be complete, but verify with injection disabled */
      st.fail_after = 0;
      TASK_CHECK(cert != NULL);
      TASK_CHECK(pcre2_redos_verify(re, cert) == 1);
      pcre2_redos_free(cert);
      }
    else
      {
      TASK_CHECK(rc == PCRE2_REDOS_ERROR || rc == PCRE2_REDOS_LIMIT);
      TASK_CHECK(cert == NULL);
      saw_error = 1;
      }
    st.fail_after = 0;
    }
  TASK_CHECK(saw_error == 1);

  /* healthy allocator again: retry succeeds on the very same object, and the
  object still performs normal matching */
  st.fail_after = 0;
  {
  pcre2_redos_certificate *cert = NULL;
  pcre2_match_data *md;
  int rc = pcre2_redos_find(re, REDOS_BUDGET, &cert);
  TASK_CHECK(rc == PCRE2_REDOS_WITNESS && cert != NULL);
  TASK_CHECK(pcre2_redos_verify(re, cert) == 1);
  pcre2_redos_free(cert);

  md = pcre2_match_data_create_from_pattern(re, NULL);
  TASK_CHECK(md != NULL);
  TASK_CHECK(pcre2_match(re, (PCRE2_SPTR)"aaaa", 4, 0, 0, md, NULL) > 0);
  pcre2_match_data_free(md);
  }

  pcre2_code_free(re);
  pcre2_compile_context_free(cc);
  pcre2_general_context_free(gc);
  return 0;
}

static int verify_repeated_calls_and_isolation(void)
{
  pcre2_code *re1 = compile_pat("\\A(a|aa)+\\z");
  pcre2_code *re2 = compile_pat("\\A(?:a+)+b\\z");
  pcre2_redos_certificate *c1, *c2, *c3;
  unsigned char buf[256];
  size_t n;
  int i;

  TASK_CHECK(re1 != NULL && re2 != NULL);
  c1 = must_find(re1);
  c2 = must_find(re2);
  c3 = must_find(re1);
  TASK_CHECK(c1 != c2 && c1 != c3 && c2 != c3);

  /* independent owned storage */
  TASK_CHECK(c1->pump != c3->pump && c1->prefix != c3->prefix);
  TASK_CHECK(pcre2_redos_verify(re1, c1) == 1);
  TASK_CHECK(pcre2_redos_verify(re2, c2) == 1);
  TASK_CHECK(pcre2_redos_verify(re1, c3) == 1);

  /* freeing one does not affect the others */
  pcre2_redos_free(c1);
  pcre2_redos_free(NULL);               /* must be a safe no-op */
  TASK_CHECK(pcre2_redos_verify(re2, c2) == 1);
  TASK_CHECK(pcre2_redos_verify(re1, c3) == 1);

  /* repeated find/verify churn */
  for (i = 0; i < 8; i++)
    {
    pcre2_redos_certificate *t = must_find((i & 1) ? re2 : re1);
    TASK_CHECK(pcre2_redos_verify((i & 1) ? re2 : re1, t) == 1);
    build_subject(t, 3, buf, &n);
    TASK_CHECK(n < sizeof(buf));
    pcre2_redos_free(t);
    }

  pcre2_redos_free(c2);
  pcre2_redos_free(c3);
  pcre2_code_free(re1);
  pcre2_code_free(re2);
  return 0;
}

static int verify_match_replay_k1_to_k8(void)
{
  int pi;
  for (pi = 0; witness_patterns[pi] != NULL; pi++)
    {
    pcre2_code *re = compile_pat(witness_patterns[pi]);
    pcre2_redos_certificate *cert = must_find(re);
    unsigned k;
    for (k = 1; k <= 8; k++)
      {
      unsigned char buf[256];
      size_t n;
      int rc;
      build_subject(cert, k, buf, &n);
      TASK_CHECK(n < sizeof(buf));
      /* high limit: rejection must be a genuine NOMATCH, not a limit abort */
      rc = bounded_match(re, buf, n, 1u << 22);
      TASK_CHECK(rc == PCRE2_ERROR_NOMATCH);
      }
    pcre2_redos_free(cert);
    pcre2_code_free(re);
    }
  return 0;
}

static int verify_match_limit_growth(void)
{
  /* Runtime cross-check only: the minimal match_limit for the longer
  pumped subject must exceed the shorter one.  This does not replace the
  universal proof and uses no wall-clock timing. */
  pcre2_code *re = compile_pat("\\A(a|aa)+\\z");
  pcre2_redos_certificate *cert = must_find(re);
  unsigned char short_buf[256], long_buf[256];
  size_t sn, ln;
  uint32_t short_limit, long_limit;

  build_subject(cert, 2, short_buf, &sn);
  build_subject(cert, 4, long_buf, &ln);
  TASK_CHECK(ln > sn);
  short_limit = min_match_limit(re, short_buf, sn);
  long_limit = min_match_limit(re, long_buf, ln);
  TASK_CHECK(long_limit > short_limit);

  pcre2_redos_free(cert);
  pcre2_code_free(re);
  return 0;
}

/* ------------------------------- registry -------------------------------- */

const struct task_case task_cases[] = {
  { "bytecode", "group_repeat_back_edge", bytecode_group_repeat },
  { "bytecode", "compact_repeat_opcode",  bytecode_compact_repeat },
  { "bytecode", "bitmap_class_repeat",    bytecode_class_repeat },
  { "bytecode", "jump_targets_valid",     bytecode_jump_targets },

  { "pumps", "two_distinct_q_paths",      pumps_two_distinct_paths },
  { "pumps", "pump_always_nonempty",      pumps_always_nonempty },
  { "pumps", "no_zero_length_witness",    pumps_no_zero_length_witness },
  { "pumps", "accepting_bypass_rejected", pumps_accepting_bypass_counterexample },

  { "suffix", "empty_suffix_breaks",      suffix_empty_breaks_proof },
  { "suffix", "mutated_pump_rejected",    suffix_mutated_pump_rejected },
  { "suffix", "corrupt_proof_defensive",  suffix_corrupt_proof_defensive },
  { "suffix", "oversized_parts_rejected", suffix_oversized_parts_rejected },
  { "suffix", "mutated_prefix_suffix",    suffix_mutated_prefix_and_suffix },

  { "verify", "witnesses_and_nonwitnesses", verify_certificates_and_nonwitnesses },
  { "verify", "low_budget_then_retry",      verify_low_budget_then_retry },
  { "verify", "allocation_failure_retry",   verify_allocation_failure_retry },
  { "verify", "repeat_calls_and_isolation", verify_repeated_calls_and_isolation },
  { "verify", "match_replay_k1_to_k8",      verify_match_replay_k1_to_k8 },
  { "verify", "match_limit_growth",         verify_match_limit_growth },
};

const size_t task_case_count =
  sizeof(task_cases) / sizeof(task_cases[0]);
