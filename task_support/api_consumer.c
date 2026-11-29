#include "vm.h"
#include "fixture.h"
#include <string.h>
#include <stdio.h>
extern intptr_t task_syscall(vm_t *,intptr_t *);
extern int host_allocations,host_syscalls;
int main(void){
 unsigned char b[64],copy[64];size_t n;vm_t vm={0},before;vmVerifyReport report;int allocs=host_allocations;
 n=qfixture(b,1);memcpy(copy,b,64);before=vm;
 if(VM_VerifyQVM(b,n,&report)!=VM_VERIFY_INVALID||report.instruction!=1||!report.reason[0])return 1;
 if(VM_CreateVerified(&vm,"bad",b,n,task_syscall,&report)!=VM_VERIFY_INVALID)return 2;
 if(memcmp(&vm,&before,sizeof vm)||memcmp(b,copy,64)||host_allocations!=allocs||host_syscalls)return 3;
 n=qfixture(b,0);memcpy(copy,b,64);
 if(VM_VerifyQVM(b,n,&report)!=VM_VERIFY_OK||report.operand_peak!=1||report.procedures!=1)return 4;
 if(VM_CreateVerified(&vm,"good",b,n,task_syscall,&report)!=VM_VERIFY_OK)return 5;
 if(memcmp(b,copy,64)||VM_Call(&vm,0,0,0,0,0,0,0,0,0,0,0,0,0)!=42)return 6;
 VM_Free(&vm);puts("QVM_API_CONSUMER_OK");return 0;
}
