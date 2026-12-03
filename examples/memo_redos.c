/*
 * memo_redos.c - Demonstration of the capacity-bounded failure memo for
 * TRE's backtracking matcher.
 *
 * Part 1: a normal successful back-reference match; every ordinary
 *         capture produced by tre_regnexec_memo() is compared against the
 *         production old byte entry tre_regnexecb(...,
 *         REG_BACKTRACKING_MATCHER).
 * Part 2: the synthesized ambiguous rejection string
 *         ^(a|aa)*\1b$  on sixteen 'a' bytes followed by '!' makes the
 *         unmemoized backtracker re-explore many identical failed
 *         suffixes.  We compare real TNFA state-visit counters with the
 *         cache disabled (capacity 0, same countable executor) and with a
 *         large bounded cache, and assert genuine cache hits and at least
 *         a four-fold reduction in state visits.
 *
 * The memo is per call only; nothing here persists across regexes or
 * calls.  Build/run is driven by task_support/run.sh target.
 */

#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include <tre/tre.h>
#include <tre/memo.h>

#define DEMO_CHECK(cond)                                                      \
  do {                                                                        \
    if (!(cond))                                                              \
      {                                                                       \
	fprintf(stderr, "MEMO_DEMO FAIL %s:%d: %s\n", __FILE__, __LINE__,   \
		#cond);                                                       \
	return 1;                                                             \
      }                                                                       \
  } while (0)

int
main(void)
{
  regex_t re;
  regmatch_t old_m[8], memo_m[8];
  tre_memo_stats off_stats, on_stats;
  const char *pattern = "^(a|aa)*\\1b$";
  const char *normal_input = "aaaab"; /* four 'a', then 'b' */
  char reject[18];
  int rc_old, rc_memo;
  unsigned i;

  memset(reject, 'a', 16);
  reject[16] = '!';
  reject[17] = '\0';

  DEMO_CHECK(tre_regcomp(&re, pattern, REG_EXTENDED) == REG_OK);
  DEMO_CHECK(tre_have_backrefs(&re) != 0);

  /* ---- Part 1: normal back-reference captures match the old entry ---- */
  memset(old_m, 0, sizeof(old_m));
  memset(memo_m, 0, sizeof(memo_m));
  memset(&on_stats, 0, sizeof(on_stats));

  rc_old = tre_regnexecb(&re, normal_input, strlen(normal_input), 8,
			 old_m, REG_BACKTRACKING_MATCHER);
  rc_memo = tre_regnexec_memo(&re, normal_input, strlen(normal_input), 8,
			      memo_m, 0, 65536, &on_stats);
  DEMO_CHECK(rc_old == REG_OK);
  DEMO_CHECK(rc_memo == REG_OK);
  for (i = 0; i < 8; i++)
    DEMO_CHECK(old_m[i].rm_so == memo_m[i].rm_so
	       && old_m[i].rm_eo == memo_m[i].rm_eo);

  /* Hand-computed winner for "aaaab": whole span [0,5); the tag-order
     winner keeps the last one-char repetition of (a|aa) at [2,3), and
     \1 duplicates it at [3,4) before 'b' at [4,5). */
  DEMO_CHECK(memo_m[0].rm_so == 0 && memo_m[0].rm_eo == 5);
  DEMO_CHECK(memo_m[1].rm_so == 2 && memo_m[1].rm_eo == 3);

  printf("normal backref match '%s' on \"%s\":\n", pattern, normal_input);
  printf("  old  m0=[%ld,%ld) m1=[%ld,%ld) m2=[%ld,%ld)\n",
	 (long)old_m[0].rm_so, (long)old_m[0].rm_eo,
	 (long)old_m[1].rm_so, (long)old_m[1].rm_eo,
	 (long)old_m[2].rm_so, (long)old_m[2].rm_eo);
  printf("  memo m0=[%ld,%ld) m1=[%ld,%ld) m2=[%ld,%ld)\n",
	 (long)memo_m[0].rm_so, (long)memo_m[0].rm_eo,
	 (long)memo_m[1].rm_so, (long)memo_m[1].rm_eo,
	 (long)memo_m[2].rm_so, (long)memo_m[2].rm_eo);
  printf("  memo stats: visits=%llu hits=%llu inserts=%llu\n",
	 (unsigned long long)on_stats.state_visits,
	 (unsigned long long)on_stats.cache_hits,
	 (unsigned long long)on_stats.cache_inserts);

  /* ---- Part 2: ambiguous rejection, cache off vs on ------------------ */
  memset(memo_m, 0, sizeof(memo_m));
  memset(&off_stats, 0, sizeof(off_stats));
  memset(&on_stats, 0, sizeof(on_stats));

  rc_memo = tre_regnexec_memo(&re, reject, 17, 4, memo_m, 0, 0,
			      &off_stats);
  DEMO_CHECK(rc_memo == REG_NOMATCH);
  DEMO_CHECK(off_stats.state_visits > 0);
  DEMO_CHECK(off_stats.cache_hits == 0);

  rc_memo = tre_regnexec_memo(&re, reject, 17, 4, memo_m, 0, 262144,
			      &on_stats);
  DEMO_CHECK(rc_memo == REG_NOMATCH);

  rc_old = tre_regnexecb(&re, reject, 17, 4, old_m,
			 REG_BACKTRACKING_MATCHER);
  DEMO_CHECK(rc_old == REG_NOMATCH);

  printf("rejection input: 16*'a' + '!' (17 bytes)\n");
  printf("  cache off (capacity=0): visits=%llu hits=%llu "
	 "inserts=%llu peak=%zu\n",
	 (unsigned long long)off_stats.state_visits,
	 (unsigned long long)off_stats.cache_hits,
	 (unsigned long long)off_stats.cache_inserts,
	 off_stats.peak_entries);
  printf("  cache on  (capacity=262144): visits=%llu hits=%llu "
	 "inserts=%llu evictions=%llu peak=%zu\n",
	 (unsigned long long)on_stats.state_visits,
	 (unsigned long long)on_stats.cache_hits,
	 (unsigned long long)on_stats.cache_inserts,
	 (unsigned long long)on_stats.evictions,
	 on_stats.peak_entries);

  DEMO_CHECK(on_stats.cache_hits > 0);
  DEMO_CHECK(on_stats.cache_inserts > 0);
  DEMO_CHECK(on_stats.peak_entries <= 262144);
  DEMO_CHECK((uint64_t)on_stats.state_visits * 4
	     <= off_stats.state_visits);

  printf("  measured state-visit reduction: %.1fx "
	 "(%llu -> %llu visits, %llu hits)\n",
	 (double)off_stats.state_visits / (double)on_stats.state_visits,
	 (unsigned long long)off_stats.state_visits,
	 (unsigned long long)on_stats.state_visits,
	 (unsigned long long)on_stats.cache_hits);

  tre_regfree(&re);
  puts("MEMO_DEMO_OK");
  return 0;
}
