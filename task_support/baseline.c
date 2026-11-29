#include "vm.h"
#include "fixture.h"
#include <assert.h>
#include <stdio.h>
extern intptr_t task_syscall(vm_t *,intptr_t *);
extern int host_errors;
int main(void){
 unsigned char bytes[64];vm_t vm={0};size_t n=qfixture(bytes,0);int result;
 assert(VM_Create(&vm,"normal",bytes,(int)n,task_syscall)==0);
 result=(int)VM_Call(&vm,0,0,0,0,0,0,0,0,0,0,0,0,0);
 assert(result==42&&vm.lastError==VM_NO_ERROR&&vm.callLevel==0&&!vm.currentlyInterpreting);VM_Free(&vm);
 printf("NORMAL result=%d errors=%d\n",result,host_errors);
 n=qfixture(bytes,1);memset(&vm,0,sizeof vm);
 assert(VM_Create(&vm,"load-only-underflow",bytes,(int)n,task_syscall)==0);VM_Free(&vm);
 puts("LEGACY_UNDERFLOW_LOAD accepted=1 executed=0");assert(host_errors==0);return 0;
}
