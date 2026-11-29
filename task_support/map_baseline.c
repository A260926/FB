#include "src/mjs_core.h"
#include "src/mjs_bcode.h"
#include "src/mjs_exec.h"
#include "src/mjs_primitive_public.h"
#include "src/common/cs_varint.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void check(const char *label,const char *source,int expected_inc) {
 struct mjs *m=mjs_create(); mjs_val_t r; struct mjs_bcode_part *p;
 mjs_header_item_t co,mo; size_t n,at,end; uint64_t bytes,o,l,prev=0; int first=1,inc=1;
 assert(mjs_exec(m,source,&r)==MJS_OK); assert(mjs_get_double(m,r)==3);
 p=mjs_bcode_part_get(m,0);
 memcpy(&co,p->data.p+1+sizeof(co)*MJS_HDR_ITEM_BCODE_OFFSET,sizeof(co));
 memcpy(&mo,p->data.p+1+sizeof(mo)*MJS_HDR_ITEM_MAP_OFFSET,sizeof(mo));
 at=1+mo; assert(cs_varint_decode((const uint8_t*)p->data.p+at,p->data.len-at,&bytes,&n)); at+=n; end=at+bytes;
 printf("%s result=%.0f code_start=%u map_start=%u map_bytes=%llu\n",label,mjs_get_double(m,r),1+co,1+mo,(unsigned long long)bytes);
 while(at<end) { assert(cs_varint_decode((const uint8_t*)p->data.p+at,end-at,&o,&n)); at+=n; assert(cs_varint_decode((const uint8_t*)p->data.p+at,end-at,&l,&n)); at+=n;
 printf("map offset=%llu line=%llu%s\n",(unsigned long long)o,(unsigned long long)l,(!first&&o<=prev)?" NON_INCREASING":""); if(!first&&o<=prev)inc=0;prev=o;first=0; }
 printf("%s map_strictly_increasing=%d\n",label,inc); assert(inc==expected_inc); mjs_destroy(m);
}
int main(void) {
 check("single_line","let sum=0;for(let i=0;i<3;i++){sum+=i;}sum;",1);
 check("multiline","let sum=0;\nfor (\nlet i=0;\ni<(1+1+1);\ni++\n) {sum+=i;}\nsum;\n",1);
 check("multiline_condition","let sum=0;\nfor (\nlet i=0;\ni < (1+\n1+\n1);\ni++\n) {sum+=i;}\nsum;\n",0);
 return 0;
}
