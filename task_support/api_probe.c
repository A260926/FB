#include "libdeflate.h"
#include <stdio.h>
#include <string.h>
int main(void){
 const unsigned char in[]={1,3,0,252,255,'a','b','c'};unsigned char out[3];
 struct libdeflate_token t[3];size_t nt=99,ni=99,no=99;
 struct libdeflate_decompressor*d=libdeflate_alloc_decompressor();if(!d)return 1;
 int r=libdeflate_deflate_trace(d,in,sizeof in,out,sizeof out,t,3,&nt,&ni,&no);
 libdeflate_free_decompressor(d);
 if(r!=LIBDEFLATE_SUCCESS||nt!=3||ni!=sizeof in||no!=3||memcmp(out,"abc",3))return 2;
 for(size_t i=0;i<3;i++)if(t[i].out_offset!=i||t[i].length!=1||t[i].distance||t[i].literal!=(unsigned)('a'+i))return 3;
 puts("TRACE_API_CONSUMER stored=3 exact=1");return 0;
}
