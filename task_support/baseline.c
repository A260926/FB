#include "bddisasm.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
 const unsigned char code[]={0x53,0x48,0x83,0xec,0x20,0x48,0x89,0x74,0x24,0x18,0x48,0x83,0xc4,0x20,0x5b,0xc3};
 const unsigned len[]={1,4,5,4,1,1}; INSTRUX x; unsigned i,off=0; ND_ACCESS_MAP a;
 for(i=0;i<6;i++){assert(ND_SUCCESS(NdDecodeEx(&x,code+off,sizeof(code)-off,ND_CODE_64,ND_DATA_64)));assert(x.Length==len[i]);memset(&a,0,sizeof(a));assert(ND_SUCCESS(NdGetFullAccessMap(&x,&a)));if(i==0||i==4||i==5)assert(a.StackAccess!=0);off+=x.Length;}
 assert(off==sizeof(code)); assert(!ND_SUCCESS(NdDecodeEx(&x,code+1,2,ND_CODE_64,ND_DATA_64)));
 printf("DECODE_STACK_OK instructions=%u bytes=%u truncated=rejected\n",i,off);return 0;
}
