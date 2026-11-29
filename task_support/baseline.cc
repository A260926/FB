#include <cstddef>
#include <cassert>
#include <cstdio>
#include <cstdint>
#include "host-endian.h"
#include "types.h"
#include "bits.h"
#include "meta.h"
#include "codec.h"
#define CK(x) do {if(!(x)) return __LINE__;} while(0)
int main() {
 riscv::decode d;
 riscv::decode_inst_rv32(d,0x3b0312f3u); // csrrw t0,pmpaddr0,t1
 CK(d.op==rv_op_csrrw && d.imm==0x3b0 && d.rd==5 && d.rs1==6);
 CK(riscv::encode_inst(d)==0x3b0312f3u);
 std::printf("CSR_DECODE csr=%d rd=%u rs1=%u roundtrip=0x3b0312f3\n",d.imm,d.rd,d.rs1);
 riscv::decode_inst_rv32(d,0xfff00293u); // addi t0,x0,-1
 CK(d.op==rv_op_addi && d.rd==5 && d.rs1==0 && d.imm==-1);
 CK(riscv::encode_inst(d)==0xfff00293u);
 std::printf("NORMAL_ADDI rd=%u immediate=%d word=0xfff00293\n",d.rd,d.imm);
 CK(riscv::inst_length(0x0001)==2 && riscv::inst_length(0x3b0312f3u)==4);
 return 0;
}
