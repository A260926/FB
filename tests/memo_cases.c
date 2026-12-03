/*
 * memo_cases.c - Task regression cases for tre_regnexec_memo().
 *
 * Registered with task_support/check.h's TASK_CHECK into the three task
 * groups "equivalence", "capture_keys" and "work".  This file defines no
 * main(); task_support/driver.c provides it.
 *
 * The reference oracle throughout is the production byte entry
 * tre_regnexecb(..., REG_BACKTRACKING_MATCHER); expected hand captures are
 * derived from the regex semantics below, never from the memo entry.
 */

#include "task_support/check.h"

#include <tre/tre.h>
#include <tre/memo.h>

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>

#define TC_NM 16

/* The canonical short ReDoS rejection string: sixteen 'a' followed by '!'. */
static void
tc_make_reject(char *buf)
{
  memset(buf, 'a', 16);
  buf[16] = '!';
  buf[17] = '\0';
}

/* Builds the nested irrelevant-history variant:
 *   ^( <8 nested groups> (a|aa) <8 closes> * ) \1 b$
 * The referenced group is the outermost one (id 1); the other nine
 * capturing groups are never read by any back reference and sit inside
 * the repeated body, so their endpoint tags take many different histories
 * across the 1/2-char chunk partitions. */
static void
tc_build_w3(char *out, size_t cap)
{
  size_t n = 0;
  int k;
  n += (size_t)snprintf(out + n, cap - n, "^(");
  for (k = 0; k < 8; k++)
    n += (size_t)snprintf(out + n, cap - n, "(");
  n += (size_t)snprintf(out + n, cap - n, "(a|aa)");
  for (k = 0; k < 8; k++)
    n += (size_t)snprintf(out + n, cap - n, ")");
  (void)snprintf(out + n, cap - n, "*)\\1b$");
}

/* Builds the branch variant: two anchored cores joined by '|', each with
 * K=4 wrapper groups around (a|aa).  Branch one references group 1;
 * branch two's outer group is id K+3 = 7 and is referenced by \7.
 * Total explicit groups: 2 * (1 + K + 1) = 12, ten of which are
 * irrelevant to any back reference. */
static void
tc_build_w4(char *out, size_t cap)
{
  size_t n = 0;
  int k, b;
  for (b = 0; b < 2; b++)
    {
      int ref = (b == 0) ? 1 : 7;
      if (b)
	n += (size_t)snprintf(out + n, cap - n, "|");
      n += (size_t)snprintf(out + n, cap - n, "^(");
      for (k = 0; k < 4; k++)
	n += (size_t)snprintf(out + n, cap - n, "(");
      n += (size_t)snprintf(out + n, cap - n, "(a|aa)");
      for (k = 0; k < 4; k++)
	n += (size_t)snprintf(out + n, cap - n, ")");
      n += (size_t)snprintf(out + n, cap - n, "*)\\%db$", ref);
    }
}

/* Runs the memo entry on a freshly compiled pattern. */
static int
tc_memo_once(const char *pat, int cflags, const unsigned char *in, size_t n,
	     int eflags, size_t nmatch, size_t capacity,
	     regmatch_t *m, tre_memo_stats *st, int *rc_out)
{
  regex_t re;
  int rc;
  if (tre_regcomp(&re, pat, cflags) != REG_OK)
    return -1;
  memset(st, 0, sizeof(*st));
  rc = tre_regnexec_memo(&re, (const char *)in, n, nmatch, m, eflags,
			 capacity, st);
  tre_regfree(&re);
  if (rc_out)
    *rc_out = rc;
  return 0;
}

/* Compares the memo entry against the old forced-backtrack byte entry on
   the SAME live regex.  Returns the number of mismatches (rc or any
   requested capture offset); prints diagnostics. */
static int
tc_compare_re(const regex_t *re, const unsigned char *in, size_t n,
	      int eflags, size_t nmatch, size_t cap,
	      regmatch_t *mo, regmatch_t *mm, tre_memo_stats *st)
{
  int rco, rcm, i, bad = 0;
  memset(mo, 0xA5, nmatch * sizeof(*mo));
  memset(mm, 0x5A, nmatch * sizeof(*mm));
  rco = tre_regnexecb(re, (const char *)in, n, nmatch, mo,
		      REG_BACKTRACKING_MATCHER | eflags);
  memset(st, 0, sizeof(*st));
  rcm = tre_regnexec_memo(re, (const char *)in, n, nmatch, mm, eflags,
			  cap, st);
  if (rco != rcm)
    {
      fprintf(stderr, "    rc mismatch old=%d memo=%d cap=%zu\n",
	      rco, rcm, cap);
      bad++;
    }
  if (rco == REG_OK)
    for (i = 0; i < (int)nmatch; i++)
      if (mo[i].rm_so != mm[i].rm_so || mo[i].rm_eo != mm[i].rm_eo)
	{
	  fprintf(stderr, "    pm[%d] old=[%ld,%ld) memo=[%ld,%ld) cap=%zu\n",
		  i, (long)mo[i].rm_so, (long)mo[i].rm_eo,
		  (long)mm[i].rm_so, (long)mm[i].rm_eo, cap);
	  bad++;
	}
  if (st->peak_entries > cap)
    {
      fprintf(stderr, "    peak %zu exceeds cap %zu\n",
	      st->peak_entries, cap);
      bad++;
    }
  return bad;
}

/* ------------------------------------------------------------------ */
/* equivalence group                                                   */
/* ------------------------------------------------------------------ */

static int
tc_eq_hand_captures(void)
{
  struct hand_case {
    const char *pat;
    const char *in;
    size_t n;
    int nm;
    int want_rc;
    struct { int so, eo; } want[TC_NM];
  };
  static const struct hand_case cases[] = {
    /* Single back reference duplicates the one captured 'a'. */
    { "^(a)\\1$", "aa", 2, 2, REG_OK,
      { {0,2}, {0,1} } },
    /* Two-char literal capture duplicated. */
    { "^(ab)\\1$", "abab", 4, 2, REG_OK,
      { {0,4}, {0,2} } },
    /* g1 wraps the (a|aa) choice; four a's force the two-char capture
       twice: g1=[0,2), inner g2=[0,2), backref consumes [2,4). */
    { "^((a|aa))\\1$", "aaaa", 4, 3, REG_OK,
      { {0,4}, {0,2}, {0,2} } },
    /* Same capture followed by the literal b. */
    { "^((a|aa))\\1b$", "aaaab", 5, 3, REG_OK,
      { {0,5}, {0,2}, {0,2} } },
    /* (a*) chooses "aa"; the backref repeats it for the second pair. */
    { "^(a*)\\1$", "aaaa", 4, 2, REG_OK,
      { {0,4}, {0,2} } },
    /* Participated EMPTY group: () captures [0,0) and the empty backref
       is accepted once; the whole match is empty. */
    { "^()\\1$", "", 0, 2, REG_OK,
      { {0,0}, {0,0} } },
    /* Optional group does NOT participate on the empty input: its
       offsets stay -1 (distinct from a participated empty capture). */
    { "^(a)?\\1$", "", 0, 2, REG_OK,
      { {0,0}, {-1,-1} } },
    /* The backref is repeated by +: g1 stays the first 'a' [0,1). */
    { "^([ab])\\1+$", "aaa", 3, 2, REG_OK,
      { {0,3}, {0,1} } },
    /* The canonical work pattern on its successful short input.  The
       tag-order winner uses the last one-char chunk [2,3) as group 1
       and the duplicated chunk [3,4), then b at [4,5). */
    { "^(a|aa)*\\1b$", "aaaab", 5, 2, REG_OK,
      { {0,5}, {2,3} } },
    /* Rejection string has no b after the duplicated suffix. */
    { "^(a|aa)*\\1b$", "aaaaaaaaaaaaaaaa!", 17, 2, REG_NOMATCH,
      { {-1,-1} } },
  };
  unsigned ci;
  for (ci = 0; ci < sizeof(cases) / sizeof(cases[0]); ci++)
    {
      const struct hand_case *hc = &cases[ci];
      regmatch_t m[TC_NM];
      tre_memo_stats st;
      int rc = -99;
      TASK_CHECK(tc_memo_once(hc->pat, REG_EXTENDED,
			      (const unsigned char *)hc->in, hc->n,
			      0, (size_t)hc->nm, 262144, m, &st, &rc) == 0);
      TASK_CHECK(rc == hc->want_rc);
      if (rc == REG_OK)
	{
	  int i;
	  for (i = 0; i < hc->nm; i++)
	    TASK_CHECK(m[i].rm_so == hc->want[i].so
		       && m[i].rm_eo == hc->want[i].eo);
	}
      /* Capacity 0 must reproduce the same hand result through the same
	 countable executor. */
      TASK_CHECK(tc_memo_once(hc->pat, REG_EXTENDED,
			      (const unsigned char *)hc->in, hc->n,
			      0, (size_t)hc->nm, 0, m, &st, &rc) == 0);
      TASK_CHECK(rc == hc->want_rc);
      if (rc == REG_OK)
	{
	  int i;
	  for (i = 0; i < hc->nm; i++)
	    TASK_CHECK(m[i].rm_so == hc->want[i].so
		       && m[i].rm_eo == hc->want[i].eo);
	}
    }
  return 0;
}

static int
tc_eq_exhaustive_short(void)
{
  static const char *pats[] = {
    "a", "abc", "^a", "a$", "^a$", "a.b", "a.*b", "a+", "a*",
    "(a|aa)+", "(a|aa)*", "^(a|aa)*$", "^(a|aa)+$",
    "^(a)\\1$", "^(ab)\\1$", "^((a|aa))\\1$", "^((a|aa))\\1b$",
    "^()\\1$", "^(a*)\\1$", "^(a)?\\1$", "^([ab])\\1+$",
    "(a)\\1", "(a|b)\\1", "^(.)\\1$", "^(..)\\1$",
    "(a*)(b*)\\2", "^(a+)+$", "^(a|a)*$", "((a*)*)\\1",
    "^(a*)\\1\\1$", "^[ab]+$", "[abc]+", "a{2,3}", "(a{2})\\1",
    "^(a|b)*\\1$", "^(a|aa)*\\1b$", "^((a|aa)*)\\1b$"
  };
  static const size_t caps[] = { 0, 1, 2, 64, 262144 };
  const char alpha[] = "ab!";
  int pi, capi, len, x, ci;
  int total_bad = 0;
  const char *fixed_in[] = { "", "a", "aa", "aaa", "aaaa", "aaaab",
			     "abab", "zaa", "z", "a!b", "ab", "aaa" };
  size_t fixed_n[] = { 0, 1, 2, 3, 4, 5, 4, 3, 1, 3, 2, 3 };

  for (pi = 0; pi < (int)(sizeof(pats) / sizeof(pats[0])); pi++)
    {
      regex_t re;
      regmatch_t mo[TC_NM], mm[TC_NM];
      tre_memo_stats st;
      if (tre_regcomp(&re, pats[pi], REG_EXTENDED) != REG_OK)
	continue; /* Pattern needs features outside this byte build. */

      /* Generated strings over {a,b,!}, lengths 0..4. */
      for (len = 0; len <= 4; len++)
	{
	  int total = 1, z;
	  unsigned char buf[8];
	  for (z = 0; z < len; z++)
	    total *= 3;
	  for (x = 0; x < total; x++)
	    {
	      int y = x;
	      for (z = 0; z < len; z++)
		{
		  buf[z] = (unsigned char)alpha[y % 3];
		  y /= 3;
		}
	      for (capi = 0; capi < (int)(sizeof(caps) / sizeof(caps[0]));
		   capi++)
		total_bad += tc_compare_re(&re, buf, (size_t)len, 0,
					   8, caps[capi], mo, mm, &st);
	    }
	}
      /* A few fixed short strings with non-anchor prefixes. */
      for (ci = 0; ci < (int)(sizeof(fixed_in) / sizeof(fixed_in[0])); ci++)
	for (capi = 0; capi < (int)(sizeof(caps) / sizeof(caps[0])); capi++)
	  total_bad += tc_compare_re(&re, (const unsigned char *)fixed_in[ci],
				     fixed_n[ci], 0, 8, caps[capi],
				     mo, mm, &st);
      tre_regfree(&re);
    }
  TASK_CHECK(total_bad == 0);
  return 0;
}

static int
tc_eq_nul_bytes(void)
{
  static const unsigned char n1[5] = { 'a', 0, 'b', 'c', 0 };
  static const unsigned char n2[4] = { 'a', 0, 'a', 0 };
  static const unsigned char n3[3] = { 0, 'a', 0 };
  regmatch_t m[TC_NM], mo[TC_NM], mm[TC_NM];
  tre_memo_stats st;
  regex_t re;
  int bad = 0;

  /* '.' and '*' in byte mode span embedded NULs; explicit lengths keep
     the NULs significant. */
  TASK_CHECK(tre_regcomp(&re, "^a.b$", REG_EXTENDED) == REG_OK);
  bad += tc_compare_re(&re, (const unsigned char *)"a\000b", 3, 0, 4,
		       262144, mo, mm, &st);
  TASK_CHECK(mm[0].rm_so == 0 && mm[0].rm_eo == 3);
  tre_regfree(&re);

  TASK_CHECK(tre_regcomp(&re, "^a.*$", REG_EXTENDED) == REG_OK);
  bad += tc_compare_re(&re, n2, 4, 0, 4, 64, mo, mm, &st);
  TASK_CHECK(mm[0].rm_so == 0 && mm[0].rm_eo == 4);
  tre_regfree(&re);

  TASK_CHECK(tre_regcomp(&re, "^.*$", REG_EXTENDED) == REG_OK);
  bad += tc_compare_re(&re, n1, 5, 0, 4, 0, mo, mm, &st);
  bad += tc_compare_re(&re, n3, 3, 0, 4, 8, mo, mm, &st);
  tre_regfree(&re);

  /* A pattern containing an embedded NUL byte compiled with the
     length-aware byte compiler. */
  {
    const char pat[3] = { 'a', 0, 'b' };
    TASK_CHECK(tre_regncompb(&re, pat, 3, REG_EXTENDED) == REG_OK);
    bad += tc_compare_re(&re, (const unsigned char *)"a\000b", 3, 0, 4,
			 16, mo, mm, &st);
    TASK_CHECK(mm[0].rm_so == 0 && mm[0].rm_eo == 3);
    tre_regfree(&re);
  }
  TASK_CHECK(bad == 0);
  return 0;
}

static int
tc_eq_start_positions(void)
{
  regmatch_t m[TC_NM], mo[TC_NM], mm[TC_NM];
  tre_memo_stats st;
  regex_t re;
  int bad = 0;

  /* Unanchored repetition finds the match at the later start position. */
  TASK_CHECK(tre_regcomp(&re, "(a|aa)+", REG_EXTENDED) == REG_OK);
  bad += tc_compare_re(&re, (const unsigned char *)"zaaaa", 5, 0, 3,
		       262144, mo, mm, &st);
  TASK_CHECK(mm[0].rm_so == 1 && mm[0].rm_eo == 5);
  TASK_CHECK(mm[1].rm_so >= 1 && mm[1].rm_eo <= 5);
  bad += tc_compare_re(&re, (const unsigned char *)"zaa", 3, 0, 3,
		       0, mo, mm, &st);
  TASK_CHECK(mm[0].rm_so == 1 && mm[0].rm_eo == 3);
  tre_regfree(&re);

  /* Back reference match starts after the prefix character. */
  TASK_CHECK(tre_regcomp(&re, "(a)\\1", REG_EXTENDED) == REG_OK);
  bad += tc_compare_re(&re, (const unsigned char *)"xaaa", 4, 0, 2,
		       64, mo, mm, &st);
  TASK_CHECK(mm[0].rm_so == 1 && mm[0].rm_eo == 3);
  TASK_CHECK(mm[1].rm_so == 1 && mm[1].rm_eo == 2);
  /* REG_NOTBOL changes the BOL assertion context; still equivalent. */
  bad += tc_compare_re(&re, (const unsigned char *)"aa", 2, REG_NOTBOL, 2,
		       8, mo, mm, &st);
  tre_regfree(&re);

  /* Anchored pattern matches at byte 0 of a fitting prefix. */
  TASK_CHECK(tre_regcomp(&re, "^a", REG_EXTENDED) == REG_OK);
  bad += tc_compare_re(&re, (const unsigned char *)"ab", 2, 0, 2,
		       16, mo, mm, &st);
  TASK_CHECK(mm[0].rm_so == 0 && mm[0].rm_eo == 1);
  /* A leading prefix prevents the anchored match; the memo entry must
     agree with the old entry (both NOMATCH). */
  bad += tc_compare_re(&re, (const unsigned char *)"ba", 2, 0, 2,
		       16, mo, mm, &st);
  {
    tre_memo_stats st2;
    regmatch_t mm2[2];
    int rc_m = tre_regnexec_memo(&re, "ba", 2, 2, mm2, 0, 16, &st2);
    int rc_o = tre_regnexecb(&re, "ba", 2, 2, mm2,
			     REG_BACKTRACKING_MATCHER);
    TASK_CHECK(rc_m == REG_NOMATCH && rc_o == REG_NOMATCH);
  }
  /* REG_NOTBOL removes the string-start anchor; behavior stays identical
     to the old entry across the flag. */
  bad += tc_compare_re(&re, (const unsigned char *)"ab", 2, REG_NOTBOL, 2,
		       16, mo, mm, &st);
  tre_regfree(&re);

  TASK_CHECK(bad == 0);
  return 0;
}

static int
tc_eq_flags_interleave(void)
{
  char reject[18], ok[6];
  static const int eflags_list[] = {
    0, REG_NOTBOL, REG_NOTEOL, REG_NOTBOL | REG_NOTEOL,
    REG_BACKTRACKING_MATCHER,
    REG_NOTBOL | REG_BACKTRACKING_MATCHER
  };
  static const int cflags_list[] = { REG_EXTENDED,
				     REG_EXTENDED | REG_ICASE,
				     REG_EXTENDED | REG_NEWLINE };
  const char *patterns[] = { "^(a|aa)*\\1b$", "^(a)\\1$", "^a$",
			    "^[a-z]+$", "^(a|aa)*\\1" };
  const unsigned char *inputs[] = {
    (const unsigned char *)"aaaaaaaaaaaaaaaa!",
    (const unsigned char *)"aa",
    (const unsigned char *)"A",
    (const unsigned char *)"a\nb",
    (const unsigned char *)"aaaab"
  };
  const size_t lens[] = { 17, 2, 1, 3, 5 };
  int pi, ci, ei, capi;
  int bad = 0;
  tc_make_reject(reject);
  strcpy(ok, "aaaab");

  /* One long-lived regex exercised with alternating texts, flags and
     capacities: the per-call memo must never leak between calls. */
  {
    regex_t re;
    regmatch_t mo[TC_NM], mm[TC_NM];
    tre_memo_stats st;
    TASK_CHECK(tre_regcomp(&re, patterns[0], REG_EXTENDED) == REG_OK);
    for (capi = 0; capi < 4; capi++)
      {
	size_t cap = capi == 0 ? 0 : capi == 1 ? 1 : capi == 2 ? 64 : 262144;
	bad += tc_compare_re(&re, (const unsigned char *)reject, 17, 0, 3,
			     cap, mo, mm, &st);
	bad += tc_compare_re(&re, (const unsigned char *)ok, 5, 0, 3,
			     cap, mo, mm, &st);
	TASK_CHECK(mm[0].rm_so == 0 && mm[0].rm_eo == 5);
	bad += tc_compare_re(&re, (const unsigned char *)reject, 17,
			     REG_NOTBOL, 3, cap, mo, mm, &st);
      }
    tre_regfree(&re);
  }

  /* Compile-flag / execution-flag cross product on a small subset. */
  for (pi = 0; pi < (int)(sizeof(patterns) / sizeof(patterns[0])); pi++)
    for (ci = 0; ci < (int)(sizeof(inputs) / sizeof(inputs[0])); ci++)
      for (ei = 0; ei < (int)(sizeof(eflags_list) / sizeof(eflags_list[0]));
	   ei++)
	for (capi = 0; capi < 3; capi++)
	  {
	    regex_t re;
	    regmatch_t mo[TC_NM], mm[TC_NM];
	    tre_memo_stats st;
	    size_t cap = capi == 0 ? 0 : capi == 1 ? 2 : 262144;
	    if (tre_regcomp(&re, patterns[pi], cflags_list[pi % 3])
		!= REG_OK)
	      continue;
	    bad += tc_compare_re(&re, inputs[ci], lens[ci], eflags_list[ei],
				 6, cap, mo, mm, &st);
	    tre_regfree(&re);
	  }
  TASK_CHECK(bad == 0);
  return 0;
}

static int
tc_eq_nosub(void)
{
  regex_t re;
  regmatch_t m[TC_NM], mo[TC_NM], mm[TC_NM];
  tre_memo_stats st;
  int rco, rcm;

  TASK_CHECK(tre_regcomp(&re, "^(a)\\1$", REG_EXTENDED | REG_NOSUB)
	     == REG_OK);
  /* nmatch == 0 with a NULL pmatch is the REG_NOSUB-style call. */
  rco = tre_regnexecb(&re, "aa", 2, 0, NULL, REG_BACKTRACKING_MATCHER);
  memset(&st, 0, sizeof(st));
  rcm = tre_regnexec_memo(&re, "aa", 2, 0, NULL, 0, 16, &st);
  TASK_CHECK(rco == REG_OK && rcm == REG_OK);
  TASK_CHECK(st.state_visits > 0);

  /* Even with a pmatch array, REG_NOSUB compile semantics reset it. */
  memset(m, 0x77, sizeof(m));
  rcm = tre_regnexec_memo(&re, "aa", 2, 2, m, 0, 16, &st);
  TASK_CHECK(rcm == REG_OK);
  TASK_CHECK(m[0].rm_so == -1 && m[0].rm_eo == -1);
  tre_regfree(&re);
  (void)mo; (void)mm;
  return 0;
}

static int
tc_eq_invalid_args(void)
{
  regex_t re;
  regmatch_t m[2];
  tre_memo_stats st;
  int i;

  TASK_CHECK(tre_regcomp(&re, "^(a)\\1$", REG_EXTENDED) == REG_OK);

  /* NULL stats is rejected; with a valid stats pointer the block is
     zeroed even for parameter errors. */
  TASK_CHECK(tre_regnexec_memo(NULL, "a", 1, 0, NULL, 0, 8, NULL)
	     == REG_BADPAT);

  memset(&st, 0x77, sizeof(st));
  TASK_CHECK(tre_regnexec_memo(NULL, "aa", 2, 0, NULL, 0, 8, &st)
	     == REG_BADPAT);
  TASK_CHECK(st.state_visits == 0 && st.cache_hits == 0
	     && st.cache_inserts == 0 && st.evictions == 0
	     && st.peak_entries == 0);

  memset(&st, 0x77, sizeof(st));
  TASK_CHECK(tre_regnexec_memo(&re, NULL, 2, 0, NULL, 0, 8, &st)
	     == REG_BADPAT);
  TASK_CHECK(st.state_visits == 0 && st.peak_entries == 0);

  /* nmatch != 0 requires pmatch != NULL. */
  memset(&st, 0x77, sizeof(st));
  TASK_CHECK(tre_regnexec_memo(&re, "aa", 2, 2, NULL, 0, 8, &st)
	     == REG_BADPAT);
  TASK_CHECK(st.cache_hits == 0);

  /* Unknown eflag bits are rejected; pmatch must be untouched. */
  for (i = 0; i < 2; i++)
    {
      m[i].rm_so = (regoff_t)0x1234;
      m[i].rm_eo = (regoff_t)0x5678;
    }
  memset(&st, 0x77, sizeof(st));
  TASK_CHECK(tre_regnexec_memo(&re, "aa", 2, 2, m, REG_APPROX_MATCHER,
			       8, &st) == REG_BADPAT);
  TASK_CHECK(m[0].rm_so == (regoff_t)0x1234
	     && m[0].rm_eo == (regoff_t)0x5678
	     && m[1].rm_so == (regoff_t)0x1234
	     && m[1].rm_eo == (regoff_t)0x5678);
  TASK_CHECK(st.peak_entries == 0);

  /* Length outside the supported 0..INT_MAX domain. */
  memset(&st, 0, sizeof(st));
  TASK_CHECK(tre_regnexec_memo(&re, "aa", (size_t)INT_MAX + 1, 0, NULL,
			       0, 8, &st) == REG_BADPAT);

  /* capacity == 0 is a valid disabled cache with real counting. */
  {
    char reject[18];
    tc_make_reject(reject);
    memset(&st, 0, sizeof(st));
    TASK_CHECK(tre_regnexec_memo(&re, reject, 17, 2, m, 0, 0, &st)
	       == REG_NOMATCH);
    TASK_CHECK(st.state_visits > 0);
    TASK_CHECK(st.cache_hits == 0 && st.cache_inserts == 0
	       && st.evictions == 0 && st.peak_entries == 0);
  }
  tre_regfree(&re);
  return 0;
}

/* ------------------------------------------------------------------ */
/* capture_keys group                                                  */
/* ------------------------------------------------------------------ */

static int
tc_ck_ref_capture_sensitivity(void)
{
  static const char *pats[] = {
    "^(a|aa)*\\1b$", "^((a|aa)*)\\1b$", "^((a|aa))\\1$",
    "^(a*)\\1$", "^(a)?\\1$", "^([ab])\\1+$", "(a*)(b*)\\2",
    "^(a|b)*\\1$", "^(..)\\1$", "^((a|aa)*)\\1"
  };
  static const unsigned char *ins[] = {
    (const unsigned char *)"aaaaaaaaaaaaaaaa!",
    (const unsigned char *)"aaaab", (const unsigned char *)"aaaa",
    (const unsigned char *)"aa", (const unsigned char *)"a",
    (const unsigned char *)"abab", (const unsigned char *)"aaa",
    (const unsigned char *)"ab", (const unsigned char *)"bbbb",
    (const unsigned char *)"aaaaaaaaaaaaaaaa"
  };
  static const size_t lens[] = { 17, 5, 4, 2, 1, 4, 3, 2, 4, 16 };
  static const size_t caps[] = { 0, 1, 2, 3, 64, 262144 };
  int pi, ii, ci;
  int bad = 0;

  for (pi = 0; pi < (int)(sizeof(pats) / sizeof(pats[0])); pi++)
    for (ii = 0; ii < (int)(sizeof(ins) / sizeof(ins[0])); ii++)
      for (ci = 0; ci < (int)(sizeof(caps) / sizeof(caps[0])); ci++)
	{
	  regex_t re;
	  regmatch_t mo[TC_NM], mm[TC_NM];
	  tre_memo_stats st;
	  if (tre_regcomp(&re, pats[pi], REG_EXTENDED) != REG_OK)
	    continue;
	  bad += tc_compare_re(&re, ins[ii], lens[ii], 0, 6, caps[ci],
				mo, mm, &st);
	  tre_regfree(&re);
	}

  /* The canonical ambiguous rejection must actually reuse completed
     failures: real hits with a large capacity. */
  {
    char reject[18];
    regex_t re;
    regmatch_t m[3];
    tre_memo_stats st;
    tc_make_reject(reject);
    TASK_CHECK(tre_regcomp(&re, "^(a|aa)*\\1b$", REG_EXTENDED) == REG_OK);
    TASK_CHECK(tre_regnexec_memo(&re, reject, 17, 3, m, 0, 262144, &st)
	       == REG_NOMATCH);
    TASK_CHECK(st.cache_hits > 0);
    TASK_CHECK(st.cache_inserts > 0);
    tre_regfree(&re);
  }
  TASK_CHECK(bad == 0);
  return 0;
}

static int
tc_ck_irrelevant_history_merge(void)
{
  char w3[256], w4[512], reject[18];
  regex_t r3, r4;
  regmatch_t m[TC_NM];
  tre_memo_stats s0, s1;
  int rc_old;

  tc_build_w3(w3, sizeof(w3));
  tc_build_w4(w4, sizeof(w4));
  tc_make_reject(reject);

  TASK_CHECK(tre_regcomp(&r3, w3, REG_EXTENDED) == REG_OK);
  TASK_CHECK(tre_regcomp(&r4, w4, REG_EXTENDED) == REG_OK);
  /* The builders must really provide at least eight irrelevant groups
     beyond the referenced target (10 and 12 explicit groups). */
  TASK_CHECK(r3.re_nsub >= 9);
  TASK_CHECK(r4.re_nsub >= 9);
  TASK_CHECK(tre_have_backrefs(&r3) && tre_have_backrefs(&r4));

  /* W3: cap=0 baseline work vs large memo. */
  memset(&s0, 0, sizeof(s0));
  TASK_CHECK(tre_regnexec_memo(&r3, reject, 17, 12, m, 0, 0, &s0)
	     == REG_NOMATCH);
  memset(&s1, 0, sizeof(s1));
  TASK_CHECK(tre_regnexec_memo(&r3, reject, 17, 12, m, 0, 262144, &s1)
	     == REG_NOMATCH);
  rc_old = tre_regnexecb(&r3, reject, 17, 12, m, REG_BACKTRACKING_MATCHER);
  TASK_CHECK(rc_old == REG_NOMATCH);
  TASK_CHECK(s1.cache_hits > 0);
  TASK_CHECK((uint64_t)s1.state_visits * 4 <= s0.state_visits);
  TASK_CHECK(s1.peak_entries <= 262144);

  /* W4 branch variant. */
  memset(&s0, 0, sizeof(s0));
  TASK_CHECK(tre_regnexec_memo(&r4, reject, 17, 14, m, 0, 0, &s0)
	     == REG_NOMATCH);
  memset(&s1, 0, sizeof(s1));
  TASK_CHECK(tre_regnexec_memo(&r4, reject, 17, 14, m, 0, 262144, &s1)
	     == REG_NOMATCH);
  rc_old = tre_regnexecb(&r4, reject, 17, 14, m, REG_BACKTRACKING_MATCHER);
  TASK_CHECK(rc_old == REG_NOMATCH);
  TASK_CHECK(s1.cache_hits > 0);
  TASK_CHECK((uint64_t)s1.state_visits * 4 <= s0.state_visits);
  TASK_CHECK(s1.peak_entries <= 262144);

  tre_regfree(&r3);
  tre_regfree(&r4);
  return 0;
}

static int
tc_ck_parent_empty_guard(void)
{
  struct pc { const char *pat; const char *in; size_t n; int nm;
	      int rc; int so0, eo0, so1, eo1; };
  static const struct pc cases[] = {
    /* Participated empty group vs unparticipated optional group. */
    { "^()\\1$", "", 0, 2, REG_OK, 0, 0, 0, 0 },
    { "^(a)?\\1$", "", 0, 2, REG_OK, 0, 0, -1, -1 },
    /* Empty back-reference loop guard must terminate and agree. */
    { "^(a*)\\1$", "", 0, 2, REG_OK, 0, 0, 0, 0 },
    { "^(a*)\\1$", "aaaa", 4, 2, REG_OK, 0, 4, 0, 2 },
    { "^(a*)\\1\\1$", "aaaaaa", 6, 2, REG_OK, 0, 6, 0, 2 },
    /* Parent-range invalidation: child group outside parent is reset. */
    { "^((a|aa))\\1$", "aaaa", 4, 3, REG_OK, 0, 4, 0, 2 },
    /* The quirky shared guard case that pins old-engine semantics. */
    { "(a*)(b*)\\2", "aaaa", 4, 1, REG_OK, 0, 0, -1, -1 }
  };
  unsigned ci;
  static const size_t gcaps[] = { 0, 1, 2, 64, 262144 };
  int bad = 0;
  for (ci = 0; ci < sizeof(cases) / sizeof(cases[0]); ci++)
    {
      const struct pc *c = &cases[ci];
      regex_t re;
      regmatch_t mo[TC_NM], mm[TC_NM];
      tre_memo_stats st;
      int gci;
      if (tre_regcomp(&re, c->pat, REG_EXTENDED) != REG_OK)
	{
	  TASK_CHECK(0);
	  continue;
	}
      for (gci = 0; gci < (int)(sizeof(gcaps) / sizeof(gcaps[0])); gci++)
	{
	  size_t cap = gcaps[gci];
	  bad += tc_compare_re(&re, (const unsigned char *)c->in, c->n, 0,
			       (size_t)c->nm, cap, mo, mm, &st);
	  if (cap == 262144 && c->rc == REG_OK)
	    {
	      TASK_CHECK(mm[0].rm_so == c->so0 && mm[0].rm_eo == c->eo0);
	      if (c->nm > 1)
		TASK_CHECK(mm[1].rm_so == c->so1 && mm[1].rm_eo == c->eo1);
	    }
	  TASK_CHECK(st.state_visits > 0);
	}
      tre_regfree(&re);
    }
  TASK_CHECK(bad == 0);
  return 0;
}

static int
tc_ck_small_capacity(void)
{
  char reject[18], w3[256], w4[512];
  const char *pats[] = { "^(a|aa)*\\1b$", "^((a|aa)*)\\1b$",
			 "^()\\1$", "^(a*)\\1$", "(a*)(b*)\\2" };
  const unsigned char *ins[] = {
    (const unsigned char *)reject, (const unsigned char *)reject,
    (const unsigned char *)"", (const unsigned char *)"aaaa",
    (const unsigned char *)"aaaa"
  };
  const size_t lens[] = { 17, 17, 0, 4, 4 };
  const size_t caps[] = { 1, 2, 3 };
  int pi, ci;
  int bad = 0;
  tc_make_reject(reject);
  tc_build_w3(w3, sizeof(w3));
  tc_build_w4(w4, sizeof(w4));

  for (pi = 0; pi < (int)(sizeof(pats) / sizeof(pats[0])); pi++)
    for (ci = 0; ci < (int)(sizeof(caps) / sizeof(caps[0])); ci++)
      {
	regex_t re;
	regmatch_t mo[TC_NM], mm[TC_NM];
	tre_memo_stats st;
	if (tre_regcomp(&re, pats[pi], REG_EXTENDED) != REG_OK)
	  continue;
	bad += tc_compare_re(&re, ins[pi], lens[pi], 0, 6, caps[ci],
			      mo, mm, &st);
	TASK_CHECK(st.peak_entries <= caps[ci]);
	tre_regfree(&re);
      }

  /* The large variants at capacity 1/2 must stay correct and bounded;
     no performance promise is made at tiny capacities. */
  {
    const char *vp[2] = { w3, w4 };
    int vi;
    for (vi = 0; vi < 2; vi++)
      for (ci = 0; ci < 2; ci++)
	{
	  regex_t re;
	  regmatch_t m[TC_NM];
	  tre_memo_stats st;
	  size_t cap = ci == 0 ? 1 : 2;
	  TASK_CHECK(tre_regcomp(&re, vp[vi], REG_EXTENDED) == REG_OK);
	  memset(&st, 0, sizeof(st));
	  TASK_CHECK(tre_regnexec_memo(&re, reject, 17, 14, m, 0, cap, &st)
		     == REG_NOMATCH);
	  TASK_CHECK(st.peak_entries <= cap);
	  TASK_CHECK(st.state_visits > 0);
	  tre_regfree(&re);
	}
  }
  TASK_CHECK(bad == 0);
  return 0;
}

/* ------------------------------------------------------------------ */
/* work group                                                          */
/* ------------------------------------------------------------------ */

static int
tc_work_two_required(void)
{
  const char *pats[] = { "^(a|aa)*\\1b$", "^((a|aa)*)\\1b$" };
  char reject[18];
  int pi;
  tc_make_reject(reject);

  for (pi = 0; pi < 2; pi++)
    {
      regex_t re;
      regmatch_t m[TC_NM], mo[TC_NM], mm[TC_NM];
      tre_memo_stats v0, v1;
      int rc_old;

      TASK_CHECK(tre_regcomp(&re, pats[pi], REG_EXTENDED) == REG_OK);
      TASK_CHECK(tre_have_backrefs(&re));

      memset(&v0, 0, sizeof(v0));
      TASK_CHECK(tre_regnexec_memo(&re, reject, 17, 4, m, 0, 0, &v0)
		 == REG_NOMATCH);
      TASK_CHECK(v0.state_visits > 0);
      TASK_CHECK(v0.cache_hits == 0 && v0.cache_inserts == 0);

      memset(&v1, 0, sizeof(v1));
      TASK_CHECK(tre_regnexec_memo(&re, reject, 17, 4, m, 0, 262144, &v1)
		 == REG_NOMATCH);
      rc_old = tre_regnexecb(&re, reject, 17, 4, mo,
			     REG_BACKTRACKING_MATCHER);
      TASK_CHECK(rc_old == REG_NOMATCH);

      TASK_CHECK(v1.cache_hits > 0);
      TASK_CHECK(v1.cache_inserts > 0);
      TASK_CHECK(v1.evictions == 0);
      TASK_CHECK(v1.peak_entries <= 262144);
      /* At least four times fewer real state visits. */
      TASK_CHECK((uint64_t)v1.state_visits * 4 <= v0.state_visits);

      /* Successful short input: full captures match the old entry and
         the hand-computed whole span. */
      {
	tre_memo_stats vs;
	memset(&vs, 0, sizeof(vs));
	TASK_CHECK(tre_regnexec_memo(&re, "aaaab", 5, 4, mm, 0, 262144, &vs)
		   == REG_OK);
	rc_old = tre_regnexecb(&re, "aaaab", 5, 4, mo,
			       REG_BACKTRACKING_MATCHER);
	TASK_CHECK(rc_old == REG_OK);
	TASK_CHECK(mo[0].rm_so == mm[0].rm_so && mo[0].rm_eo == mm[0].rm_eo);
	TASK_CHECK(mo[1].rm_so == mm[1].rm_so && mo[1].rm_eo == mm[1].rm_eo);
	TASK_CHECK(mm[0].rm_so == 0 && mm[0].rm_eo == 5);
	TASK_CHECK(vs.cache_hits >= 0);
      }
      tre_regfree(&re);
    }
  return 0;
}

static int
tc_work_irrelevant_variants(void)
{
  char w3[256], w4[512], reject[18];
  const char *wp[2];
  int vi;
  tc_build_w3(w3, sizeof(w3));
  tc_build_w4(w4, sizeof(w4));
  tc_make_reject(reject);
  wp[0] = w3;
  wp[1] = w4;

  for (vi = 0; vi < 2; vi++)
    {
      regex_t re;
      regmatch_t m[TC_NM];
      tre_memo_stats v0, v1;
      int rc_old;
      TASK_CHECK(tre_regcomp(&re, wp[vi], REG_EXTENDED) == REG_OK);
      TASK_CHECK(re.re_nsub >= 9);

      memset(&v0, 0, sizeof(v0));
      TASK_CHECK(tre_regnexec_memo(&re, reject, 17, 14, m, 0, 0, &v0)
		 == REG_NOMATCH);
      memset(&v1, 0, sizeof(v1));
      TASK_CHECK(tre_regnexec_memo(&re, reject, 17, 14, m, 0, 262144, &v1)
		 == REG_NOMATCH);
      rc_old = tre_regnexecb(&re, reject, 17, 14, m,
			     REG_BACKTRACKING_MATCHER);
      TASK_CHECK(rc_old == REG_NOMATCH);
      TASK_CHECK(v0.state_visits > 1000); /* Old engine really explores. */
      TASK_CHECK(v1.cache_hits > 0);
      TASK_CHECK((uint64_t)v1.state_visits * 4 <= v0.state_visits);
      TASK_CHECK(v1.peak_entries <= 262144);
      tre_regfree(&re);
    }
  return 0;
}

static int
tc_work_long_success(void)
{
  const char *pats[] = { "^(a|aa)*\\1b$", "^((a|aa)*)\\1b$" };
  char ok16[18];
  int pi;
  memset(ok16, 'a', 16);
  ok16[16] = 'b';
  ok16[17] = '\0';

  for (pi = 0; pi < 2; pi++)
    {
      regex_t re;
      regmatch_t mo[TC_NM], mm[TC_NM];
      tre_memo_stats st;
      int rc_old;
      TASK_CHECK(tre_regcomp(&re, pats[pi], REG_EXTENDED) == REG_OK);
      memset(&st, 0, sizeof(st));
      TASK_CHECK(tre_regnexec_memo(&re, ok16, 17, 4, mm, 0, 262144, &st)
		 == REG_OK);
      rc_old = tre_regnexecb(&re, ok16, 17, 4, mo,
			     REG_BACKTRACKING_MATCHER);
      TASK_CHECK(rc_old == REG_OK);
      TASK_CHECK(mo[0].rm_so == mm[0].rm_so && mo[0].rm_eo == mm[0].rm_eo);
      TASK_CHECK(mo[1].rm_so == mm[1].rm_so && mo[1].rm_eo == mm[1].rm_eo);
      TASK_CHECK(mm[0].rm_so == 0 && mm[0].rm_eo == 17);
      TASK_CHECK(st.state_visits > 0);
      tre_regfree(&re);
    }
  return 0;
}

static int
tc_work_stats_are_real(void)
{
  char reject[18];
  regex_t re;
  regmatch_t m[4];
  tre_memo_stats st;
  tc_make_reject(reject);
  TASK_CHECK(tre_regcomp(&re, "^(a|aa)*\\1b$", REG_EXTENDED) == REG_OK);

  /* With a tiny capacity the table stays bounded and counters stay
     internally consistent; results remain correct. */
  memset(&st, 0, sizeof(st));
  TASK_CHECK(tre_regnexec_memo(&re, reject, 17, 4, m, 0, 4, &st)
	     == REG_NOMATCH);
  TASK_CHECK(st.peak_entries <= 4);
  TASK_CHECK(st.cache_inserts <= (uint64_t)4 + st.evictions);
  TASK_CHECK(st.evictions == 0 || st.evictions <= st.cache_inserts);
  TASK_CHECK(st.state_visits >= st.cache_hits);

  /* Repeated interleaved calls on the same regex keep independent stats
     and identical outcomes. */
  {
    tre_memo_stats a, b;
    memset(&a, 0, sizeof(a));
    memset(&b, 0, sizeof(b));
    TASK_CHECK(tre_regnexec_memo(&re, reject, 17, 4, m, 0, 64, &a)
	       == REG_NOMATCH);
    TASK_CHECK(tre_regnexec_memo(&re, "aaaab", 5, 4, m, 0, 64, &b)
	       == REG_OK);
    TASK_CHECK(a.state_visits > 0 && b.state_visits > 0);
    TASK_CHECK(b.cache_hits >= 0);
  }
  tre_regfree(&re);
  return 0;
}

/* ------------------------------------------------------------------ */
/* Registered cases                                                    */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
  { "equivalence", "eq_hand_captures", tc_eq_hand_captures },
  { "equivalence", "eq_exhaustive_short", tc_eq_exhaustive_short },
  { "equivalence", "eq_nul_bytes", tc_eq_nul_bytes },
  { "equivalence", "eq_start_positions", tc_eq_start_positions },
  { "equivalence", "eq_flags_interleave", tc_eq_flags_interleave },
  { "equivalence", "eq_nosub", tc_eq_nosub },
  { "equivalence", "eq_invalid_args", tc_eq_invalid_args },

  { "capture_keys", "ck_ref_capture_sensitivity",
    tc_ck_ref_capture_sensitivity },
  { "capture_keys", "ck_irrelevant_history_merge",
    tc_ck_irrelevant_history_merge },
  { "capture_keys", "ck_parent_empty_guard", tc_ck_parent_empty_guard },
  { "capture_keys", "ck_small_capacity", tc_ck_small_capacity },

  { "work", "work_two_required", tc_work_two_required },
  { "work", "work_irrelevant_variants", tc_work_irrelevant_variants },
  { "work", "work_long_success", tc_work_long_success },
  { "work", "work_stats_are_real", tc_work_stats_are_real }
};

const size_t task_case_count =
  sizeof(task_cases) / sizeof(task_cases[0]);
