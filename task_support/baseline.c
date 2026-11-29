#include "udis86.h"
#include <stdio.h>
#include <stdlib.h>
#define NEED(x) do { if(!(x)) { fprintf(stderr,"baseline failed line %d\n",__LINE__); exit(1); } } while(0)
static void decode(const unsigned char *p,size_t n,unsigned len,enum ud_mnemonic_code mnemonic) {
 ud_t u; ud_init(&u);ud_set_mode(&u,64);ud_set_input_buffer(&u,p,n);
 NEED(ud_disassemble(&u)==len);NEED(ud_insn_mnemonic(&u)==mnemonic);
}
int main(void) {
 const unsigned char image[]={0xb8,0x90,0xc3,0x90,0xc3,0xc3};
 const unsigned char branch[]={0x75,0xfe};ud_t u;
 decode(image,sizeof image,5,UD_Imov);decode(image+1,sizeof image-1,1,UD_Inop);
 decode(image+2,sizeof image-2,1,UD_Iret);decode(image+3,sizeof image-3,1,UD_Inop);
 decode(image+4,sizeof image-4,1,UD_Iret);decode(image+5,1,1,UD_Iret);
 puts("ENTRY_BASELINE overlapping starts=0,1,3 lengths=5,1,1");
 ud_init(&u);ud_set_mode(&u,64);ud_set_input_buffer(&u,branch,sizeof branch);
 NEED(ud_disassemble(&u)==2);NEED(ud_insn_opr(&u,0)->type==UD_OP_JIMM);
 NEED(ud_insn_opr(&u,0)->size==8);NEED(ud_insn_opr(&u,0)->lval.sbyte==-2);
 decode(image,2,2,UD_Iinvalid);
 puts("ENTRY_BASELINE signed_rel8=-2 truncated_mov=invalid");return 0;
}
