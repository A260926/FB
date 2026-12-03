#include <stdio.h>
#include <string.h>
#include <tre/tre.h>
#include <tre/memo.h>
static void probe(const char*pat,const char*in,size_t n,size_t cap){
  regex_t re; regmatch_t m[8]; tre_memo_stats st;
  if(tre_regcomp(&re,pat,REG_EXTENDED)!=0){puts("compfail");return;}
  int rc=tre_regnexec_memo(&re,in,n,8,m,0,cap,&st);
  printf("pat=%s cap=%zu rc=%d visits=%llu hits=%llu inserts=%llu evict=%llu peak=%zu",
    pat,cap,rc,(unsigned long long)st.state_visits,(unsigned long long)st.cache_hits,
    (unsigned long long)st.cache_inserts,(unsigned long long)st.evictions,st.peak_entries);
  if(rc==0) printf(" m0=[%ld,%ld) m1=[%ld,%ld) m2=[%ld,%ld)",(long)m[0].rm_so,(long)m[0].rm_eo,(long)m[1].rm_so,(long)m[1].rm_eo,(long)m[2].rm_so,(long)m[2].rm_eo);
  putchar('\n');
  tre_regfree(&re);
}
int main(void){
  char rej[18]; memset(rej,'a',16); rej[16]='!'; rej[17]=0;
  const char*w1="^(a|aa)*\\1b$"; const char*w2="^((a|aa)*)\\1b$";
  probe(w1,rej,17,0); probe(w1,rej,17,262144);
  probe(w2,rej,17,0); probe(w2,rej,17,262144);
  probe(w1,"aaaab",5,262144);
  probe("^(a)\\1$","aa",2,8);
  probe("^()\\1$","",0,16);
  probe("^(a*)\\1$","aaaa",4,64);
  probe("^(a|aa)*\\1b$","aaaaaaaaaaaaaaaa b?",17,64);
  return 0;
}
