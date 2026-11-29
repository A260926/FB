#include "ubpf.h"
#include "ebpf.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
static struct ebpf_inst good[]={
 {.opcode=EBPF_OP_LDXDW,.dst=0,.src=1,.offset=0},
 {.opcode=EBPF_OP_ADD64_IMM,.dst=0,.imm=1},
 {.opcode=EBPF_OP_STXDW,.dst=1,.src=0,.offset=0},
 {.opcode=EBPF_OP_EXIT}};
int main(void){
 struct ubpf_vm *v=ubpf_create();char *error=NULL;uint64_t mem=41,out=999;
 if(!v || ubpf_load(v,good,sizeof(good),&error)) {fprintf(stderr,"load: %s\n",error?error:"");return 1;}
 int rc=ubpf_exec(v,&mem,sizeof(mem),&out);
 if(rc || out!=42 || mem!=42)return 2;
 printf("BASELINE_INTERPRETER rc=0 result=42 memory=42\n");
 ubpf_jit_fn fn=ubpf_compile(v,&error); if(!fn){fprintf(stderr,"compile: %s\n",error?error:"");return 3;}
 mem=41;out=fn(&mem,sizeof(mem));if(out!=42 || mem!=42)return 4;
 printf("BASELINE_NATIVE rc=0 result=42 memory=42\n");
 ubpf_destroy(v);free(error);error=NULL;
 struct ebpf_inst bad[]={ {.opcode=EBPF_OP_LDXDW,.dst=0,.src=1,.offset=1},{.opcode=EBPF_OP_EXIT}};
 v=ubpf_create();if(!v || ubpf_load(v,bad,sizeof(bad),&error))return 5;
 out=999;rc=ubpf_exec(v,&mem,sizeof(mem),&out);
 if(rc!=-1 || out!=999)return 6;
 fn=ubpf_compile(v,&error);if(!fn)return 7;
 puts("BASELINE_GAP interpreter_rejects=1 native_compiles=1 unsafe_native_not_run=1");
 ubpf_destroy(v);free(error);return 0;
}
