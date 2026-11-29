#include <stddef.h>
#include <tre/tre.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void check(const char *pattern,const char *input,int want,int begin,int end) {
 regex_t re; regmatch_t m[4]; int rc;
 assert(tre_regcomp(&re,pattern,REG_EXTENDED)==REG_OK);
 rc=tre_regnexecb(&re,input,strlen(input),4,m,REG_BACKTRACKING_MATCHER);
 assert(rc==want);
 if(rc==REG_OK){assert(m[0].rm_so==begin && m[0].rm_eo==end);}
 tre_regfree(&re);
}
int main(void) {
 regex_t re; regmatch_t m[3]; char reject[18];
 check("^(a|aa)+$","aaaa",REG_OK,0,4);
 check("^(a|aa)+$","aaaa!",REG_NOMATCH,0,0);
 assert(tre_regcomp(&re,"^(a|aa)*\\1b$",REG_EXTENDED)==REG_OK);
 assert(tre_have_backrefs(&re));
 assert(tre_regnexecb(&re,"aaaab",5,3,m,0)==REG_OK);
 assert(m[0].rm_so==0 && m[0].rm_eo==5 && m[1].rm_so>=0 && m[1].rm_eo>m[1].rm_so);
 memset(reject,'a',16);reject[16]='!';reject[17]=0;
 assert(tre_regnexecb(&re,reject,17,3,m,0)==REG_NOMATCH);
 tre_regfree(&re);
 check("(a|aa)","zaa",REG_OK,1,3);
 puts("BASELINE_OK backref=1 reject_bytes=17 longest=[1,3) normal_cases=5");
 return 0;
}
