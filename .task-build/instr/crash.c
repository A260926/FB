#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <tre/tre.h>
#include <tre/memo.h>

static const char *pats[] = {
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

static void one(const char *pat, const unsigned char *in, size_t n, size_t cap) {
  regex_t re; regmatch_t m[12]; tre_memo_stats st;
  fprintf(stderr, "  compile cap=%zu pat=%s\n", cap, pat); fflush(stderr);
  if (tre_regcomp(&re, pat, REG_EXTENDED) != REG_OK) { fprintf(stderr, "    compile fail (skip)\n"); return; }
  fprintf(stderr, "  memo run n=%zu\n", n); fflush(stderr);
  int rc = tre_regnexec_memo(&re, (const char*)in, n, 12, m, 0, cap, &st);
  fprintf(stderr, "  done rc=%d vis=%llu hits=%llu peak=%zu\n", rc,
    (unsigned long long)st.state_visits, (unsigned long long)st.cache_hits, st.peak_entries);
  fflush(stderr);
  tre_regfree(&re);
}

int main(int argc, char**argv) {
  int mode = argc > 1 ? atoi(argv[1]) : 0;
  unsigned char rej[18]; memset(rej,'a',16); rej[16]='!';
  int np = (int)(sizeof pats/sizeof pats[0]);
  if (mode == 0) {
    for (int i = 0; i < np; i++) {
      fprintf(stderr, "PAT %d/%d %s\n", i, np, pats[i]); fflush(stderr);
      one(pats[i], rej, 17, 0);
      one(pats[i], rej, 17, 262144);
    }
  } else if (mode == 1) {
    /* exhaustive short strings for one pattern index from argv[2] */
    int pi = atoi(argv[2]);
    const char *alpha="ab!";
    for (int len=0;len<=4;len++){
      int total=1; for(int z=0;z<len;z++) total*=3;
      for (int x=0;x<total;x++){ unsigned char buf[8]; int y=x;
        for(int z=0;z<len;z++){buf[z]=(unsigned char)alpha[y%3]; y/=3;}
        one(pats[pi], buf, (size_t)len, 262144);
      }
    }
  }
  fprintf(stderr, "CRASH-RUN OK\n");
  return 0;
}
