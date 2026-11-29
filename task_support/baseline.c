#include <Zydis/Zydis.h>
#include <stdio.h>
#include <assert.h>
int main(void) {
 const unsigned char code[]={0x31,0xc0,0x75,0x02,0x8a,0x03,0x90,0xc3};
 const ZydisMnemonic want[]={ZYDIS_MNEMONIC_XOR,ZYDIS_MNEMONIC_JNZ,ZYDIS_MNEMONIC_MOV,ZYDIS_MNEMONIC_NOP,ZYDIS_MNEMONIC_RET};
 const unsigned lens[]={2,2,2,1,1};
 ZydisDecoder d; ZydisDecodedInstruction i; ZydisDecodedOperand o[ZYDIS_MAX_OPERAND_COUNT];
 size_t at=0,k;
 assert(ZYAN_SUCCESS(ZydisDecoderInit(&d,ZYDIS_MACHINE_MODE_LONG_64,ZYDIS_STACK_WIDTH_64)));
 for(k=0;k<5;k++) {
  assert(ZYAN_SUCCESS(ZydisDecoderDecodeFull(&d,code+at,sizeof(code)-at,&i,o)));
  assert(i.mnemonic==want[k] && i.length==lens[k]);
  if(k==0) assert(i.cpu_flags && (i.cpu_flags->set_0 & ZYDIS_CPUFLAG_CF));
  if(k==1) assert(i.cpu_flags && (i.cpu_flags->tested & ZYDIS_CPUFLAG_ZF));
  if(k==2) assert(o[0].reg.value==ZYDIS_REGISTER_AL && o[1].type==ZYDIS_OPERAND_TYPE_MEMORY && o[1].mem.base==ZYDIS_REGISTER_RBX && o[1].size==8);
  at+=i.length;
 }
 assert(at==sizeof(code));
 assert(ZydisRegisterGetLargestEnclosing(ZYDIS_MACHINE_MODE_LONG_64,ZYDIS_REGISTER_AH)==ZYDIS_REGISTER_RAX);
 printf("BASELINE_OK instructions=5 bytes=8 flags=ZF memory=RBX alias=AH:RAX\n");
 return 0;
}
