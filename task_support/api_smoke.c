#include <stddef.h>
#include <tre/tre.h>
#include <tre/memo.h>
#include <assert.h>
#include <stdio.h>
int main(void) {
 regex_t re; regmatch_t m[2]; tre_memo_stats stats;
 assert(tre_regcomp(&re,"^(a)\\1$",REG_EXTENDED)==REG_OK);
 assert(tre_regnexec_memo(&re,"aa",2,2,m,0,8,&stats)==REG_OK);
 assert(m[0].rm_so==0 && m[0].rm_eo==2 && m[1].rm_so==0 && m[1].rm_eo==1);
 assert(stats.state_visits>0 && stats.peak_entries<=8);
 tre_regfree(&re);
 puts("API_SMOKE_OK backref_capture=[0,1)");return 0;
}
