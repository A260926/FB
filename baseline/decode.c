#include "src/hde/hde64.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static hde64s dec(const unsigned char *p,size_t n){ unsigned char b[15]={0};hde64s h;assert(n<=15);memcpy(b,p,n);assert(hde64_disasm(b,&h)>0);assert(!(h.flags&F_ERROR));assert(h.len<=n);return h; }
int main(void){
 const unsigned char store[]={0xc6,0x44,0x24,0x07,0x00};
 const unsigned char alias[]={0x48,0x89,0xe0};
 const unsigned char call[]={0xe8,0x01,0,0,0};
 const unsigned char ret[]={0xc3};
 hde64s h=dec(store,sizeof store);assert(h.len==5&&h.opcode==0xc6&&h.modrm_mod==1&&h.sib_base==4&&h.disp.disp8==7);
 h=dec(alias,sizeof alias);assert(h.len==3&&h.rex_w&&h.modrm_reg==4&&h.modrm_rm==0);
 h=dec(call,sizeof call);assert(h.len==5&&(h.flags&F_RELATIVE)&&h.imm.imm32==1);
 h=dec(ret,sizeof ret);assert(h.len==1&&h.opcode==0xc3);
 puts("HDE_BASELINE_OK store_len=5 alias_len=3 call_rel=1 ret_len=1");
 puts("GAP decoder_has_no_return_slot_or_call_context_analysis");return 0;
}
