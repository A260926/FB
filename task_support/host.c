#include "vm.h"
#include <stdlib.h>
#include <stdio.h>
int host_allocations,host_errors,host_syscalls;
void *Com_malloc(size_t n,vm_t *v,vmMallocType_t t){(void)v;(void)t;host_allocations++;return malloc(n);}
void Com_free(void *p,vm_t *v,vmMallocType_t t){(void)v;(void)t;free(p);}
void Com_Error(vmErrorCode_t n,const char *s){host_errors++;fprintf(stderr,"VM_ERROR %d %s\n",n,s);}
intptr_t task_syscall(vm_t *v,intptr_t *args){(void)v;(void)args;host_syscalls++;return 7;}
