/*
 * examples/checked_jit.c
 *
 * Demonstrates the CheckedJitMode API (ubpf_compile_checked):
 *
 *   1. A benign program computes 42 through the native checked entry.
 *   2. A controlled three-slot program writes 42 to slot 0's memory, then
 *      performs an out-of-bounds 8-byte write at slot 1, then exits at slot 2.
 *      The checked JIT rejects slot 1 before any byte of that write is
 *      performed; the slot-0 write is preserved and the caller's result
 *      sentinel is untouched.
 *
 * The out-of-bounds case only touches a real, canary-padded allocation: the
 * logical length passed to the checked entry is 8 while the allocation is 64
 * bytes, so the new bounds checks (not the allocator or a crash) enforce the
 * limit. Wrap-around addresses are rejected by the generated checks and are
 * never dereferenced.
 *
 * Build (from the repository root, via task_support/finish.sh):
 *   cc -std=c11 -Ivm -Ivm/inc examples/checked_jit.c \
 *      .task-build/libproduction.a -o .task-build/example
 */

#include "ubpf.h"
#include "ebpf.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdalign.h>
#include <string.h>

#define EXAMPLE_STACK_SIZE UBPF_EBPF_STACK_SIZE
#define EXAMPLE_REAL_MEM_SIZE 64
#define EXAMPLE_LOGICAL_MEM_LEN 8
#define EXAMPLE_CANARY 0xCC

static int
fail(const char* message)
{
    fprintf(stderr, "CHECKED_JIT_EXAMPLE_FAIL: %s\n", message);
    return 1;
}

int
main(void)
{
    alignas(16) uint8_t stack[EXAMPLE_STACK_SIZE];
    memset(stack, 0, sizeof(stack));

    /* ---------------------------------------------------------------- */
    /* 1. Benign program: r0 = (*(uint64_t*)r1) + 1; write it back.      */
    /*    Input is 41, so the program returns and stores 42.             */
    /* ---------------------------------------------------------------- */
    struct ebpf_inst good_program[] = {
        {.opcode = EBPF_OP_LDXDW, .dst = 0, .src = 1, .offset = 0},
        {.opcode = EBPF_OP_ADD64_IMM, .dst = 0, .src = 0, .offset = 0, .imm = 1},
        {.opcode = EBPF_OP_STXDW, .dst = 1, .src = 0, .offset = 0},
        {.opcode = EBPF_OP_EXIT, .dst = 0, .src = 0, .offset = 0, .imm = 0},
    };

    struct ubpf_vm* vm_ok = ubpf_create();
    char* err = NULL;
    if (vm_ok == NULL) {
        return fail("ubpf_create failed");
    }
    if (ubpf_load(vm_ok, good_program, sizeof(good_program), &err) != 0) {
        fprintf(stderr, "load good program: %s\n", err ? err : "(null)");
        free(err);
        ubpf_destroy(vm_ok);
        return 1;
    }
    ubpf_jit_checked_fn ok_fn = ubpf_compile_checked(vm_ok, &err);
    if (ok_fn == NULL) {
        fprintf(stderr, "compile good program: %s\n", err ? err : "(null)");
        free(err);
        ubpf_destroy(vm_ok);
        return 1;
    }

    uint64_t good_mem = 41;
    uint64_t good_result = 0;
    struct ubpf_jit_fault good_fault;
    memset(&good_fault, 0, sizeof(good_fault));
    int good_rc = ok_fn(&good_mem, sizeof(good_mem), stack, sizeof(stack),
                        &good_result, &good_fault);
    if (good_rc != 0 || good_result != 42 || good_mem != 42 ||
        good_fault.kind != UBPF_JIT_FAULT_NONE) {
        fprintf(stderr,
                "good run failed: rc=%d result=%llu mem=%llu fault kind=%d pc=%u\n",
                good_rc, (unsigned long long)good_result, (unsigned long long)good_mem,
                (int)good_fault.kind, good_fault.pc);
        ubpf_destroy(vm_ok);
        free(err);
        return 1;
    }
    ubpf_destroy(vm_ok);
    free(err);
    err = NULL;

    /* ---------------------------------------------------------------- */
    /* 2. Controlled program:                                            */
    /*      slot 0: STDW [r1 + 0] = 42        (the preserved write)     */
    /*      slot 1: STDW [r1 + 8] = 7         (out of the logical 8 B)  */
    /*      slot 2: EXIT                                                 */
    /*    The real allocation is 64 bytes with a canary; only the first  */
    /*    8 bytes are the logical input region passed to the checked fn. */
    /* ---------------------------------------------------------------- */
    struct ebpf_inst controlled_program[] = {
        {.opcode = EBPF_OP_STDW, .dst = 1, .src = 0, .offset = 0, .imm = 42},
        {.opcode = EBPF_OP_STDW, .dst = 1, .src = 0, .offset = 8, .imm = 7},
        {.opcode = EBPF_OP_EXIT, .dst = 0, .src = 0, .offset = 0, .imm = 0},
    };

    struct ubpf_vm* vm_bad = ubpf_create();
    if (vm_bad == NULL) {
        return fail("ubpf_create failed for controlled program");
    }
    if (ubpf_load(vm_bad, controlled_program, sizeof(controlled_program), &err) != 0) {
        fprintf(stderr, "load controlled program: %s\n", err ? err : "(null)");
        free(err);
        ubpf_destroy(vm_bad);
        return 1;
    }
    ubpf_jit_checked_fn bad_fn = ubpf_compile_checked(vm_bad, &err);
    if (bad_fn == NULL) {
        fprintf(stderr, "compile controlled program: %s\n", err ? err : "(null)");
        free(err);
        ubpf_destroy(vm_bad);
        return 1;
    }

    uint8_t* buf = (uint8_t*)malloc(EXAMPLE_REAL_MEM_SIZE);
    if (buf == NULL) {
        ubpf_destroy(vm_bad);
        free(err);
        return fail("malloc canary buffer failed");
    }
    memset(buf, EXAMPLE_CANARY, EXAMPLE_REAL_MEM_SIZE);

    const uint64_t result_sentinel = UINT64_C(0x0123456789abcdef);
    uint64_t controlled_result = result_sentinel;
    struct ubpf_jit_fault fault;
    memset(&fault, 0, sizeof(fault));

    int bad_rc = bad_fn(buf, EXAMPLE_LOGICAL_MEM_LEN, stack, sizeof(stack),
                        &controlled_result, &fault);

    /* The controlled run must be rejected at slot 1 as a write fault. */
    if (bad_rc != -1) {
        fprintf(stderr, "expected rejection rc=-1, got rc=%d\n", bad_rc);
        free(buf);
        ubpf_destroy(vm_bad);
        free(err);
        return 1;
    }
    if (fault.kind != UBPF_JIT_FAULT_WRITE || fault.pc != 1 ||
        fault.width != 8 || fault.address != (uint64_t)(uintptr_t)buf + 8) {
        fprintf(stderr,
                "unexpected fault: kind=%d pc=%u address=0x%llx width=%u\n",
                (int)fault.kind, fault.pc, (unsigned long long)fault.address, fault.width);
        free(buf);
        ubpf_destroy(vm_bad);
        free(err);
        return 1;
    }

    /* The slot-0 write (42) is retained in the first 8 logical bytes. */
    uint64_t preserved = 0;
    memcpy(&preserved, buf, sizeof(preserved));
    if (preserved != 42) {
        fprintf(stderr, "slot-0 write not preserved: got %llu\n",
                (unsigned long long)preserved);
        free(buf);
        ubpf_destroy(vm_bad);
        free(err);
        return 1;
    }

    /* The rejected slot-1 write must not have touched its target or the
     * canary beyond the logical region. */
    for (size_t i = EXAMPLE_LOGICAL_MEM_LEN; i < EXAMPLE_REAL_MEM_SIZE; ++i) {
        if (buf[i] != EXAMPLE_CANARY) {
            fprintf(stderr, "canary byte at %zu was modified (0x%02x)\n", i, buf[i]);
            free(buf);
            ubpf_destroy(vm_bad);
            free(err);
            return 1;
        }
    }

    /* The result sink was not written on the failed invocation. */
    if (controlled_result != result_sentinel) {
        fprintf(stderr, "result sentinel changed: 0x%llx\n",
                (unsigned long long)controlled_result);
        free(buf);
        ubpf_destroy(vm_bad);
        free(err);
        return 1;
    }

    printf("CHECKED_JIT_OK result=42 rejected_pc=%u preserved=%llu\n",
           fault.pc, (unsigned long long)preserved);

    free(buf);
    ubpf_destroy(vm_bad);
    free(err);
    return 0;
}
