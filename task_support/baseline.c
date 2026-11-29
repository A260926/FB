#define PCRE2_CODE_UNIT_WIDTH 8
#include "pcre2.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"baseline check failed: %s\n",#x);exit(1);}}while(0)
static int run(pcre2_code *re,const unsigned char *s,size_t n,unsigned limit){
 pcre2_match_data *md=pcre2_match_data_create_from_pattern(re,NULL);
 pcre2_match_context *ctx=pcre2_match_context_create(NULL);CHECK(md&&ctx);
 CHECK(pcre2_set_match_limit(ctx,limit)==0);
 int rc=pcre2_match(re,s,n,0,0,md,ctx);
 if(rc>0){PCRE2_SIZE *v=pcre2_get_ovector_pointer(md);CHECK(v[0]==0&&v[1]==n);}
 pcre2_match_context_free(ctx);pcre2_match_data_free(md);return rc;
}
static unsigned threshold(pcre2_code *re,int k){
 unsigned char s[40];memset(s,'a',(size_t)(2*k));s[2*k]='b';
 unsigned lo=1,hi=1U<<20;CHECK(run(re,s,(size_t)(2*k+1),hi)==PCRE2_ERROR_NOMATCH);
 while(lo<hi){unsigned mid=lo+(hi-lo)/2;int rc=run(re,s,(size_t)(2*k+1),mid);
  CHECK(rc==PCRE2_ERROR_MATCHLIMIT||rc==PCRE2_ERROR_NOMATCH);
  if(rc==PCRE2_ERROR_MATCHLIMIT)lo=mid+1;else hi=mid;}
 CHECK(run(re,s,(size_t)(2*k+1),lo)==PCRE2_ERROR_NOMATCH);
 if(lo>1)CHECK(run(re,s,(size_t)(2*k+1),lo-1)==PCRE2_ERROR_MATCHLIMIT);
 return lo;
}
int main(void){
 int error;PCRE2_SIZE off;const char *pat="\\A(a|aa)+\\z";
 pcre2_code *re=pcre2_compile((PCRE2_SPTR)pat,PCRE2_ZERO_TERMINATED,PCRE2_NO_AUTO_POSSESS|PCRE2_NO_START_OPTIMIZE|PCRE2_DOTALL,&error,&off,NULL);CHECK(re);
 uint32_t caps=0;CHECK(pcre2_pattern_info(re,PCRE2_INFO_CAPTURECOUNT,&caps)==0&&caps==1);
 CHECK(run(re,(const unsigned char *)"aaaa",4,1U<<20)==2);
 unsigned k4=threshold(re,4),k8=threshold(re,8);CHECK(k8>4*k4);
 printf("PCRE2_BASELINE normal=2 span=0:4 min_limit_k4=%u min_limit_k8=%u\n",k4,k8);
 pcre2_code_free(re);printf("BASELINE_COMPLETE reject_growth=verified checks=%u\n",checks);return 0;
}
