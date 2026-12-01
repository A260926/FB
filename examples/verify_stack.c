/*
 * examples/verify_stack.c
 *
 * Prove a known-good QVM image, create it through VM_CreateVerified, invoke
 * the guest entry point once and report the proof and execution result to the
 * output file given on the command line.
 */

#include "vm.h"
#include "fixture.h"

#include <stdio.h>
#include <string.h>

extern intptr_t task_syscall(vm_t*, intptr_t*);

int main(int argc, char** argv)
{
    unsigned char   image[64];
    vm_t            vm;
    vmVerifyReport  report;
    size_t          len;
    intptr_t        result;
    FILE*           out;

    if (argc != 2 || !argv[1])
    {
        return 1;
    }

    len = qfixture(image, 0);
    memset(&vm, 0, sizeof(vm));

    if (VM_VerifyQVM(image, len, &report) != VM_VERIFY_OK)
    {
        return 2;
    }
    if (report.operand_peak != 1 || report.procedures != 1)
    {
        return 3;
    }
    if (VM_CreateVerified(&vm, "proof", image, len, task_syscall, &report) !=
        VM_VERIFY_OK)
    {
        return 4;
    }

    result = VM_Call(&vm, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    if (result != 42)
    {
        VM_Free(&vm);
        return 5;
    }
    VM_Free(&vm);

    out = fopen(argv[1], "w");
    if (!out)
    {
        return 6;
    }
    if (fprintf(out, "QVM_PROOF_OK peak=%u result=%d\n", report.operand_peak,
                (int)result) < 0)
    {
        fclose(out);
        return 7;
    }
    if (fclose(out) != 0)
    {
        return 8;
    }
    return 0;
}
