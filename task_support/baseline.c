#include <udis86.h>
#include <stdio.h>
#include <string.h>
#define CK(x) do { if (!(x)) return __LINE__; } while(0)
int main(void) {
 const uint8_t b[]={0x48,0xb8,0x78,0x56,0x34,0x12,0,0,0,0,0x48,0x89,0xc3,0xc3};
 const uint8_t rtm[]={0xc7,0xf8,0,0,0,0};
 ud_t u; const struct ud_operand *o;
 ud_init(&u); ud_set_mode(&u,64); ud_set_pc(&u,0x1000);
 ud_set_input_buffer(&u,b,sizeof b); ud_set_syntax(&u,UD_SYN_INTEL);
 CK(ud_disassemble(&u)==10 && ud_insn_mnemonic(&u)==UD_Imov);
 o=ud_insn_opr(&u,1); CK(o && o->lval.uqword==0x12345678);
 CK(ud_disassemble(&u)==3 && ud_insn_off(&u)==0x100a);
 o=ud_insn_opr(&u,0); CK(o && o->base==UD_R_RBX);
 CK(ud_disassemble(&u)==1 && ud_insn_mnemonic(&u)==UD_Iret);
 CK(ud_disassemble(&u)==0);
 printf("NORMAL immediate=305419896 destination=RBX ret_offset=13\n");
 ud_set_input_buffer(&u,rtm,sizeof rtm); CK(ud_disassemble(&u)>0);
 printf("RTM_OBSERVATION mnemonic=%s length=%u\n",ud_lookup_mnemonic(ud_insn_mnemonic(&u)),ud_insn_len(&u));
 return 0;
}
