#include "src/mjs_core.h"
#include "src/mjs_bcode.h"
#include "src/mjs_exec.h"
#include "src/mjs_primitive_public.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
 struct mjs *compiler=mjs_create(), *m=mjs_create(); mjs_val_t r;
 size_t bad=0; struct mjs_bcode_part *p;
 assert(mjs_exec(compiler,"6*7;",&r)==MJS_OK);
 p=mjs_bcode_part_get(compiler,0);
 assert(mjs_validate_bcode(p->data.p,p->data.len,&bad)==MJS_OK);
 assert(bad==SIZE_MAX);
 assert(mjs_exec_bcode(m,p->data.p,p->data.len,&r)==MJS_OK);
 assert(mjs_get_double(m,r)==42);
 assert(mjs_validate_bcode(p->data.p,0,&bad)!=MJS_OK);
 assert(bad==0);
 mjs_destroy(compiler);
 assert(mjs_exec(m,"1+2;",&r)==MJS_OK && mjs_get_double(m,r)==3);
 mjs_destroy(m); puts("API_PROBE verified=42 continued=3"); return 0;
}
