#include "distorm.h"
#include "mnemonics.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void){
 const unsigned char b[]={0x48,0x8b,0x07,0xff,0x50,0x08,0x48,0x83,0xef,0x10,0xe9,0,0,0,0,0x48,0x8b,0x40,0xe8,0x48,0x01,0xc7,0xc3};
 _CodeInfo ci={0};_DInst d[8];unsigned n=0;ci.code=b;ci.codeLen=sizeof(b);ci.codeOffset=0x1000;ci.dt=Decode64Bits;
 assert(distorm_decompose(&ci,d,8,&n)==DECRES_SUCCESS);assert(n==7);assert(ci.nextOffset==0x1000+sizeof(b));
 assert(d[0].opcode==I_MOV&&d[0].ops[1].type==O_SMEM&&d[0].ops[1].index==R_RDI);
 assert(META_GET_FC(d[1].meta)==FC_CALL&&d[1].ops[0].type==O_SMEM&&d[1].disp==8);
 assert(d[2].opcode==I_SUB&&d[2].ops[0].index==R_RDI&&d[2].imm.sqword==16);
 assert(META_GET_FC(d[3].meta)==FC_UNC_BRANCH&&d[3].ops[0].type==O_PC&&INSTRUCTION_GET_TARGET(&d[3])==0x100f);
 assert(d[4].opcode==I_MOV&&d[4].dispSize==8&&(signed char)d[4].disp==-24);
 assert(d[5].opcode==I_ADD&&d[6].opcode==I_RET);
 {unsigned char bad[]={0x48,0x8b}; _DInst x[2];_CodeInfo e={0};unsigned k=0;e.code=bad;e.codeLen=2;e.dt=Decode64Bits;assert(distorm_decompose(&e,x,2,&k)!=DECRES_INPUTERR);assert(k>0&&x[0].flags==FLAG_NOT_DECODABLE);}
 printf("VCALL_DECODE_OK instructions=%u call_disp=%llu adjust=%lld prefix_disp=%d\n",n,(unsigned long long)d[1].disp,(long long)d[2].imm.sqword,(int)(signed char)d[4].disp);return 0;
}
