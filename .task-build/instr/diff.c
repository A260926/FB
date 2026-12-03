#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <tre/tre.h>
#include <tre/memo.h>

static int failures = 0;
static int checks = 0;

static void cmp_case(const char *pat, const unsigned char *in, size_t n,
                     int cflags, int eflags, size_t cap) {
  regex_t ro, rm;
  regmatch_t mo[12], mm[12];
  tre_memo_stats st;
  int rco, rcm, i;
  char label[256];
  snprintf(label, sizeof label, "pat=[%s] n=%zu cap=%zu cflags=%d eflags=%d",
           pat, n, cap, cflags, eflags);
  if (tre_regcomp(&ro, pat, cflags) != REG_OK) { printf("OLD COMPILE SKIP %s\n", label); return; }
  if (tre_regcomp(&rm, pat, cflags) != REG_OK) { printf("MEMO COMPILE FAIL %s\n", label); failures++; tre_regfree(&ro); return; }
  memset(mo, 0xCC, sizeof mo); memset(mm, 0xCC, sizeof mm);
  rco = tre_regnexecb(&ro, (const char*)in, n, 12, mo, REG_BACKTRACKING_MATCHER | eflags);
  memset(&st, 0, sizeof st);
  rcm = tre_regnexec_memo(&rm, (const char*)in, n, 12, mm, eflags, cap, &st);
  checks++;
  if (rco != rcm) {
    printf("RC MISMATCH %s old=%d memo=%d stats(vis=%llu hit=%llu)\n", label, rco, rcm,
      (unsigned long long)st.state_visits, (unsigned long long)st.cache_hits);
    failures++;
  }
  if (rco == REG_OK) {
    for (i = 0; i < 12; i++) {
      checks++;
      if (mo[i].rm_so != mm[i].rm_so || mo[i].rm_eo != mm[i].rm_eo) {
        printf("PM[%d] MISMATCH %s old=[%ld,%ld) memo=[%ld,%ld)\n", i, label,
          (long)mo[i].rm_so, (long)mo[i].rm_eo, (long)mm[i].rm_so, (long)mm[i].rm_eo);
        failures++;
        break;
      }
    }
  }
  if (st.peak_entries > cap) {
    printf("PEAK OVER CAP %s peak=%zu cap=%zu\n", label, st.peak_entries, cap); failures++;
  }
  tre_regfree(&ro); tre_regfree(&rm);
}

int main(void) {
  const char *pats[] = {
    "a", "abc", "^a", "a$", "^a$", "a.b", "a.*b", "a+", "a*", "(a|aa)+",
    "^(a|aa)*\\1b$", "^((a|aa)*)\\1b$", "^(a)\\1$", "^(ab)\\1$",
    "^((a|aa))\\1$", "^((a|aa))\\1b$", "^()\\1$", "^(a*)\\1$",
    "^(a)(b)?\\2$", "^(a)(b)\\2$", "(a)\\1", "(\\w+)\\1", "[abc]+",
    "^[a-z]+$", "a{2,3}", "(a{2})\\1", "^(a|b)*\\1$", "((a|aa)*)\\1",
    "^(((((((((a|aa)))))))))*)\\1b$",
    "^((((((a|aa)))))*)\\1b$|^((((((a|aa)))))*)\\7b$",
    "^(a|aa)*\\1$", "^(a|aa)*\\1", "x?(a)\\1", "(a|b)\\1",
    "^(.)\\1$", "^(..)\\1$", "^([ab])\\1+$", "(a*)(b*)\\2",
    "^(a+)+$", "^(a|a)*$", "((a*)*)\\1", "^(a)?\\1$", "^(a*)\\1\\1$",
    "a\\0b", "^a\\x00b$"
  };
  int np = (int)(sizeof pats/sizeof pats[0]);
  /* generated inputs over alphabet */
  const char *alpha = "ab!";
  size_t caps[] = {0,1,2,3,7,64,262144};
  int ci, pi, li, capi;
  /* fixed inputs */
  const unsigned char *fixed[] = {
    (const unsigned char*)"", (const unsigned char*)"a", (const unsigned char*)"aa",
    (const unsigned char*)"aaa", (const unsigned char*)"aaaa", (const unsigned char*)"aaaab",
    (const unsigned char*)"aaaaaaaaaaaaaaaa!", (const unsigned char*)"abab",
    (const unsigned char*)"zaa", (const unsigned char*)"abc", (const unsigned char*)"a!b",
    (const unsigned char*)"aaaaaaaaaaaaaaaa", (const unsigned char*)"ab",
    (const unsigned char*)"aaaaaaaaaaaaaaaa b"
  };
  size_t fn[] = {0,1,2,3,4,5,17,4,3,3,3,16,2,18};
  for (capi = 0; capi < 7; capi++)
    for (pi = 0; pi < np; pi++)
      for (li = 0; li < (int)(sizeof fixed/sizeof fixed[0]); li++)
        cmp_case(pats[pi], fixed[li], fn[li], REG_EXTENDED, 0, caps[capi]);
  /* exhaustive short strings over {a,b,!} lengths 0..4 */
  for (int len = 0; len <= 4; len++) {
    int total = 1; for (int z=0;z<len;z++) total*=3;
    for (int x = 0; x < total; x++) {
      unsigned char buf[8]; int y=x;
      for (int z=0;z<len;z++){ buf[z]=(unsigned char)alpha[y%3]; y/=3; }
      for (capi = 0; capi < 7; capi++)
        for (pi = 0; pi < np; pi++)
          cmp_case(pats[pi], buf, (size_t)len, REG_EXTENDED, 0, caps[capi]);
    }
  }
  /* NUL-containing inputs */
  {
    unsigned char nbuf1[5] = {'a',0,'b','c',0};
    unsigned char nbuf2[4] = {0,'a',0,0};
    unsigned char nbuf3[3] = {'a',0,'a'};
    const unsigned char *nb[] = {nbuf1,nbuf2,nbuf3}; size_t nn[]={5,4,3};
    for (capi=0;capi<7;capi++) for(pi=0;pi<np;pi++) for(li=0;li<3;li++)
      cmp_case(pats[pi], nb[li], nn[li], REG_EXTENDED, 0, caps[capi]);
  }
  /* flags and compile variants on a subset */
  int eflags_list[] = {0, REG_NOTBOL, REG_NOTEOL, REG_NOTBOL|REG_NOTEOL, REG_BACKTRACKING_MATCHER};
  int cflags_list[] = {REG_EXTENDED, REG_EXTENDED|REG_ICASE, REG_EXTENDED|REG_NEWLINE};
  const char *fpats[] = {"^(a|aa)*\\1b$","^(a)\\1$","^a$","a.b","^(a|aa)*\\1","^[a-z]+$","^a"};
  const unsigned char *fin[] = {(const unsigned char*)"aaaaaaaaaaaaaaaa!",(const unsigned char*)"aa",
    (const unsigned char*)"A",(const unsigned char*)"a\nb",(const unsigned char*)"zaaaab"};
  size_t flen[] = {17,2,1,3,5};
  for (int ei=0;ei<5;ei++) for (int cf=0;cf<3;cf++) for (pi=0;pi<7;pi++) for(li=0;li<5;li++)
    for (capi=0;capi<4;capi++)
      cmp_case(fpats[pi], fin[li], flen[li], cflags_list[cf], eflags_list[ei], caps[capi]);
  printf("DIFF DONE checks=%d failures=%d\n", checks, failures);
  return failures ? 1 : 0;
}
