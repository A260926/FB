#include "tools/alias_fuzz/af.h"
#include <assert.h>
#include <string.h>
int main(void){const char*t="set 1 0 3\nset 2 1 4\nadd 3 0 1.v 2.v\n";af_options o={64,100,1000,NULL,NULL};af_result r;
 assert(af_replay(t,strlen(t),&o,&r)==0 && r.status==AF_CLEAN && r.checked_nodes==3);
 char*out=NULL;size_t n=0;assert(af_minimize(t,strlen(t),&o,&out,&n,&r)==0 && r.status==AF_CLEAN && out && n>0);af_free(out);
 assert(af_generate(7,8,&out,&n)==0 && out && n>0);assert(af_replay(out,n,&o,&r)==0 && r.status==AF_CLEAN && r.checked_nodes==8);af_free(out);return 0;}
