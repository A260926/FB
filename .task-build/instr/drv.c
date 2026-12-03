#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <tre/tre.h>
extern unsigned long long g_visits;
extern unsigned long long g_final;
int main(int argc,char**argv){
  const char*pat=argv[1]; int n=atoi(argv[2]); const char*in=argv[3];
  regex_t re; regmatch_t m[8];
  if(tre_regcomp(&re,pat,REG_EXTENDED)!=0){puts("compfail");return 1;}
  g_visits=0; g_final=0;
  int rc=tre_regnexecb(&re,in,n,8,m,REG_BACKTRACKING_MATCHER);
  printf("rc=%d visits=%llu finals=%llu\n",rc,g_visits,g_final);
  if(rc==0) printf("m0=[%ld,%ld) m1=[%ld,%ld) m2=[%ld,%ld)\n",(long)m[0].rm_so,(long)m[0].rm_eo,(long)m[1].rm_so,(long)m[1].rm_eo,(long)m[2].rm_so,(long)m[2].rm_eo);
  tre_regfree(&re); return 0;
}
