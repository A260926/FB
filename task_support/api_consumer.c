#include "ubpf.h"
#include "ubpf_int.h"
#include "ebpf.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdalign.h>
int main(void) {
 struct ebpf_inst p[]={ {.opcode=EBPF_OP_LDXDW,.dst=0,.src=1}, {.opcode=EBPF_OP_ADD64_IMM,.dst=0,.imm=1}, {.opcode=EBPF_OP_EXIT}};
 struct ubpf_vm *v=ubpf_create(); char *error=NULL; alignas(16) uint8_t stack[UBPF_EBPF_STACK_SIZE]={0};
 struct ubpf_jit_fault fault={0}; uint64_t mem=41,result=999;
 if(!v || ubpf_load(v,p,sizeof(p),&error))return 1;
 ubpf_jit_checked_fn fn=ubpf_compile_checked(v,&error);
 if(!fn || (void*)fn!=(void*)v->jitted || !v->jitted_size || v->jitted_result.jit_mode!=CheckedJitMode)return 2;
 if(fn(&mem,sizeof(mem),stack,sizeof(stack),&result,&fault) || result!=42 || fault.kind!=UBPF_JIT_FAULT_NONE)return 3;
 printf("API_NATIVE_OK result=42 bytes=%zu\n",v->jitted_size);
 ubpf_destroy(v);free(error);return 0;
}
