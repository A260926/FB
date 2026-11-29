#include "src/riscv-disas.c"
#include "fixtures/patch_image.h"
#include <assert.h>
static rv_decode canonical(uint32_t word,uint64_t pc){
 rv_decode d={0};d.pc=pc;d.inst=word;
 decode_inst_opcode(&d,rv64);decode_inst_operands(&d);decode_inst_decompress(&d,rv64);return d;
}
int main(void){
 uint8_t image[32],copy[32],synced[32];fixture_patch_image(image,0);fixture_patch_image(synced,1);memcpy(copy,image,32);
 rv_decode st=canonical(0x0062ac23u,0x100c),fi=canonical(0x0000100fu,0x1010),f=canonical(0x0ff0000fu,0x1010);
 assert(st.op==rv_op_sw&&st.rs1==5&&st.rs2==6&&st.imm==24);
 assert(fi.op==rv_op_fence_i&&f.op==rv_op_fence);
 rv_decode lu=canonical(0x90020337u,0x1004);assert(lu.op==rv_op_lui&&lu.rd==6&&lu.imm==(int32_t)0x90020000u);
 rv_inst raw=0;size_t width=0;inst_fetch(image+24,&raw,&width);assert(width==4&&raw==0x13);
 char text[128];disasm_inst(text,sizeof text,rv64,0x1018,raw);assert(strstr(text,"nop"));
 uint8_t patched[4]={1,0,2,0x90};inst_fetch(patched,&raw,&width);assert(width==2&&raw==1);
 rv_decode cn=canonical((uint32_t)raw,0x1018);assert(cn.op==rv_op_addi&&cn.rd==0&&cn.imm==0);
 rv_decode cb=canonical(0x9002u,0x101a);assert(cb.op==rv_op_ebreak);
 printf("BASELINE sw_offset=%d fence_i=1 old_width=4 patched_width=%zu\n",st.imm,width);
 puts("PATCH_VIEW nop_at=24 ebreak_at=26");
 FILE *out=fopen(".task-build/unsynced.bin","wb");assert(out);assert(fwrite(image,1,32,out)==32);assert(fclose(out)==0);
 out=fopen(".task-build/synced.bin","wb");assert(out);assert(fwrite(synced,1,32,out)==32);assert(fclose(out)==0);
 assert(!memcmp(copy,image,32));puts("BASELINE_OK image_bytes=32 unmodified=1");return 0;
}
