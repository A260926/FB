#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "distorm.h"
#include "mnemonics.h"
static unsigned decode(const unsigned char *p, int n, _DInst *out, unsigned cap) {
    _CodeInfo ci={0}; unsigned used=0; ci.code=p; ci.codeLen=n; ci.codeOffset=0x1000; ci.dt=Decode64Bits;
    _DecodeResult r=distorm_decompose(&ci,out,cap,&used);
    assert(r==DECRES_SUCCESS || r==DECRES_MEMORYERR); return used;
}
int main(void) {
    const unsigned char pivot[]={0x48,0x89,0xc4,0xc3};
    _DInst d[16]; unsigned n=decode(pivot,sizeof(pivot),d,16); assert(n==2);
    assert(d[0].opcode==I_MOV && d[0].size==3 && d[0].ops[0].type==O_REG);
    assert(d[0].ops[0].index==R_RSP && d[0].ops[1].index==R_RAX && d[0].ops[0].size==64);
    assert(d[1].opcode==I_RET && META_GET_FC(d[1].meta)==FC_RET);
    printf("PIVOT_DECODE mov-size=%u ret-offset=%llu\n",d[0].size,(unsigned long long)(d[1].addr-0x1000));
    const unsigned char narrow[]={0xc6,0x40,0x01,0x41,0x48,0x89,0xc4,0xc3};
    n=decode(narrow,sizeof(narrow),d,16); assert(n==3);
    assert(d[0].opcode==I_MOV && d[0].ops[0].type==O_SMEM && d[0].ops[0].index==R_RAX);
    assert(d[0].ops[0].size==8 && d[0].disp==1 && d[0].imm.byte==0x41);
    printf("NARROW_STORE size=%u displacement=%llu value=%u\n",d[0].ops[0].size,(unsigned long long)d[0].disp,d[0].imm.byte);
    const unsigned char branch[]={0xeb,0x02,0x58,0xc3,0xc3};
    n=decode(branch,sizeof(branch),d,16); assert(n==4);
    assert(d[0].opcode==I_JMP && INSTRUCTION_GET_TARGET(&d[0])==0x1004);
    printf("LINEAR_DECODE includes-skipped=%u target=%llu\n",n,(unsigned long long)(INSTRUCTION_GET_TARGET(&d[0])-0x1000));
    const unsigned char incomplete[]={0x48,0x89};
    n=decode(incomplete,sizeof(incomplete),d,16); assert(n>0 && d[0].flags==FLAG_NOT_DECODABLE);
    n=decode(pivot,sizeof(pivot),d,1); assert(n==1 && d[0].opcode==I_MOV);
    puts("DISTORM_DECODE_BASELINE_OK"); return 0;
}
