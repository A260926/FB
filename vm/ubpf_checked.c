// Copyright (c) 2026 uBPF contributors
// SPDX-License-Identifier: Apache-2.0

/*
 * Shared runtime support for the CheckedJitMode AArch64 emitter.
 *
 * The generated checked entry binds its six arguments on every invocation and
 * calls ubpf_checked_validate_args() from its prologue (through an embedded
 * absolute pointer and BLR, so the generated code itself stays position
 * independent within its JIT page). All per-access bounds, overflow and
 * alignment checks are emitted inline in the AArch64 code; this file only
 * hosts the entry-parameter contract validation that is awkward and
 * error-prone to emit in assembly.
 */

#include "ubpf.h"

#include <stdint.h>
#include <stddef.h>

/* The caller-supplied eBPF stack may be at most 64 KiB (and must be at least
 * UBPF_EBPF_STACK_SIZE, which is a multiple of 16). */
#define UBPF_CHECKED_STACK_MAX_SIZE UINT64_C(65536)
#define UBPF_CHECKED_OBJECT_ALIGN   UINT64_C(16)

static int
checked_intervals_overlap(uintptr_t a_start, uintptr_t a_end, uintptr_t b_start, uintptr_t b_end)
{
    /* Half-open intervals [start, end); endpoints are already known not to
     * wrap because the callers check the additions. Adjacent intervals
     * (a_end == b_start) do not overlap. */
    return a_start < b_end && b_start < a_end;
}

int
ubpf_checked_validate_args(
    void* mem,
    size_t mem_len,
    uint8_t* stack,
    size_t stack_len,
    uint64_t* result,
    struct ubpf_jit_fault* fault)
{
    /* A fault sink is part of the contract; if it is missing we can only
     * refuse. When it is present, every invalid-parameter outcome is recorded
     * as INVALID with pc = UINT32_MAX and all other fields zeroed. */
    if (fault != NULL) {
        fault->kind = UBPF_JIT_FAULT_INVALID;
        fault->pc = UINT32_MAX;
        fault->address = 0;
        fault->width = 0;
    }

    if (result == NULL || fault == NULL) {
        return -1;
    }

    /* Stack: 16-byte aligned, length a multiple of 16 within the supported
     * range. UBPF_EBPF_STACK_SIZE is itself a multiple of 16. */
    if (((uintptr_t)stack & (UBPF_CHECKED_OBJECT_ALIGN - 1)) != 0) {
        return -1;
    }
    if (stack_len < (size_t)UBPF_EBPF_STACK_SIZE || stack_len > (size_t)UBPF_CHECKED_STACK_MAX_SIZE) {
        return -1;
    }
    if ((stack_len & (size_t)(UBPF_CHECKED_OBJECT_ALIGN - 1)) != 0) {
        return -1;
    }

    /* A zero-length input region may have a NULL base; a non-empty one needs
     * a real pointer. */
    if (mem_len != 0 && mem == NULL) {
        return -1;
    }

    uintptr_t mem_base = (uintptr_t)mem;
    uintptr_t stack_base = (uintptr_t)stack;

    /* Region endpoint arithmetic must not wrap the address space. */
    if ((uint64_t)mem_len > UINT64_MAX - (uint64_t)mem_base) {
        return -1;
    }
    if ((uint64_t)stack_len > UINT64_MAX - (uint64_t)stack_base) {
        return -1;
    }

    uintptr_t mem_end = mem_base + (uintptr_t)mem_len;
    uintptr_t stack_end = stack_base + (uintptr_t)stack_len;

    /* The two guest regions must be disjoint. Adjacency is permitted: the
     * per-access checks test each region independently, so an access spanning
     * the boundary is rejected by both. */
    if (checked_intervals_overlap(mem_base, mem_end, stack_base, stack_end)) {
        return -1;
    }

    /* The result and fault objects are caller-provided host objects. They must
     * be non-NULL (checked above), non-overlapping with each other and placed
     * outside both guest regions. */
    uintptr_t result_base = (uintptr_t)result;
    uintptr_t fault_base = (uintptr_t)fault;
    size_t result_size = sizeof(uint64_t);
    size_t fault_size = sizeof(struct ubpf_jit_fault);

    if ((uint64_t)result_size > UINT64_MAX - (uint64_t)result_base ||
        (uint64_t)fault_size > UINT64_MAX - (uint64_t)fault_base) {
        return -1;
    }

    uintptr_t result_end = result_base + result_size;
    uintptr_t fault_end = fault_base + fault_size;

    if (checked_intervals_overlap(result_base, result_end, fault_base, fault_end)) {
        return -1;
    }
    if (checked_intervals_overlap(result_base, result_end, mem_base, mem_end) ||
        checked_intervals_overlap(result_base, result_end, stack_base, stack_end)) {
        return -1;
    }
    if (checked_intervals_overlap(fault_base, fault_end, mem_base, mem_end) ||
        checked_intervals_overlap(fault_base, fault_end, stack_base, stack_end)) {
        return -1;
    }

    return 0;
}
