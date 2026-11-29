#define PCRE2_CODE_UNIT_WIDTH 8
#include "pcre2.h"
#include "pcre2_redos.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void){
 int e;PCRE2_SIZE o;const char *pat="\\A(a|aa)+\\z";
 pcre2_code *re=pcre2_compile((PCRE2_SPTR)pat,PCRE2_ZERO_TERMINATED,PCRE2_NO_AUTO_POSSESS|PCRE2_NO_START_OPTIMIZE|PCRE2_DOTALL,&e,&o,NULL);assert(re);
 pcre2_redos_certificate *cert=NULL;
 assert(pcre2_redos_find(re,1000000,&cert)==PCRE2_REDOS_WITNESS&&cert);
 assert(cert->pump_len>0&&cert->prefix_len+8*cert->pump_len+cert->suffix_len<1024);
 assert(pcre2_redos_verify(re,cert)==1);
 unsigned char subject[1024];size_t n=0;
 memcpy(subject+n,cert->prefix,cert->prefix_len);n+=cert->prefix_len;
 for(int i=0;i<4;i++){memcpy(subject+n,cert->pump,cert->pump_len);n+=cert->pump_len;}
 memcpy(subject+n,cert->suffix,cert->suffix_len);n+=cert->suffix_len;
 pcre2_match_data *md=pcre2_match_data_create_from_pattern(re,NULL);pcre2_match_context *ctx=pcre2_match_context_create(NULL);assert(md&&ctx);
 assert(pcre2_set_match_limit(ctx,1000000)==0);
 assert(pcre2_match(re,subject,n,0,0,md,ctx)==PCRE2_ERROR_NOMATCH);
 pcre2_redos_free(cert);pcre2_match_context_free(ctx);pcre2_match_data_free(md);pcre2_code_free(re);
 puts("REDOS_PROBE_COMPLETE certified=1 repeat4=nomatch");return 0;
}
