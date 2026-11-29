#include "libdeflate.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) {fprintf(stderr,"baseline failure line %d: %s\n",__LINE__,#x);return 1;} } while(0)
static int fixture(struct libdeflate_decompressor*d,const char*name,const char*expected){
 unsigned char in[100],out[100];size_t ni,no=0,used=0;char p[100];
 snprintf(p,sizeof p,"fixtures/%s.deflate",name);FILE*f=fopen(p,"rb");CHECK(f);ni=fread(in,1,sizeof in,f);fclose(f);
 CHECK(libdeflate_deflate_decompress_ex(d,in,ni,out,sizeof out,&used,&no)==LIBDEFLATE_SUCCESS);
 CHECK(used==ni && no==strlen(expected) && !memcmp(out,expected,no));
 printf("fixture=%s in=%zu out=%zu value=%.*s\n",name,ni,no,(int)no,out);
 CHECK(libdeflate_deflate_decompress_ex(d,in,ni-1,out,sizeof out,&used,&no)==LIBDEFLATE_BAD_DATA);
 return 0;
}
int main(void){
 struct libdeflate_compressor*c=libdeflate_alloc_compressor(6);struct libdeflate_decompressor*d=libdeflate_alloc_decompressor();
 unsigned char input[8192],packed[16384],output[8192];size_t n,used=0,no=0;
 CHECK(c&&d);CHECK(!fixture(d,"stored","hello"));CHECK(!fixture(d,"periodic","ABCABCABC"));CHECK(!fixture(d,"noisy","XYZABCABCABCQRS"));
 for(size_t i=0;i<sizeof input;i++)input[i]=(unsigned char)((i/7)%23+'A');
 n=libdeflate_deflate_compress(c,input,sizeof input,packed,sizeof packed);CHECK(n>0);
 CHECK(libdeflate_deflate_decompress_ex(d,packed,n,output,sizeof output,&used,&no)==LIBDEFLATE_SUCCESS);
 CHECK(used==n && no==sizeof input && !memcmp(input,output,no));
 printf("roundtrip bytes=%zu compressed=%zu consumed=%zu exact=1\n",no,n,used);
 libdeflate_free_compressor(c);libdeflate_free_decompressor(d);puts("BASELINE_COMPLETE fixtures=3 roundtrip=1 truncated_rejected=3");return 0;
}
