#include "src/mjs_core.h"
#include "src/mjs_bcode.h"
#include "src/mjs_exec.h"
#include "src/mjs_primitive_public.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
 struct mjs *m=mjs_create(); mjs_val_t r;
 assert(m);
 assert(mjs_exec(m,"let sum=0; for(let i=0;i<7;i++){if(i===3)continue; sum+=i;} sum;",&r)==MJS_OK);
 assert(mjs_get_double(m,r)==18);
 printf("BASELINE loop_sum=%.0f\n",mjs_get_double(m,r));
 assert(mjs_exec(m,"let f=function(x){return x*2;}; f(21);",&r)==MJS_OK);
 assert(mjs_get_double(m,r)==42);
 printf("BASELINE function_value=%.0f\n",mjs_get_double(m,r));
 assert(mjs_bcode_parts_cnt(m)==2);
 assert(mjs_bcode_part_get(m,0)->data.len>16);
 assert(m->stack.len==0 && m->arg_stack.len==0 && m->loop_addresses.len==0);
 printf("BASELINE parts=%d stacks_clean=1\n",mjs_bcode_parts_cnt(m));
 mjs_destroy(m); return 0;
}
