/*
 * tests/checked_jit.c
 *
 * Task registration for the CheckedJitMode ARM64 emitter. The runner
 * (task_support/driver.c) supplies main() and invokes every case registered
 * here in the memory / native / lifecycle groups.
 *
 * All programs below are finite eBPF instruction arrays exercised against
 * real allocated (canary-padded) host memory. The checked entry is called
 * directly and its structured fault contract is verified exactly.
 */

#include "task_support/check.h"

#include "ubpf.h"
#include "ubpf_int.h"
#include "ebpf.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdalign.h>
#include <string.h>
#include <sys/mman.h>

/* ------------------------------------------------------------------ */
/* Small construction / setup helpers                                  */
/* ------------------------------------------------------------------ */

static struct ebpf_inst
ck_inst(uint8_t opcode, uint8_t dst, uint8_t src, int16_t offset, int32_t imm)
{
    struct ebpf_inst inst;
    memset(&inst, 0, sizeof(inst));
    inst.opcode = opcode;
    inst.dst = dst;
    inst.src = src;
    inst.offset = offset;
    inst.imm = imm;
    return inst;
}

static uint8_t*
ck_stack_alloc(size_t len)
{
    void* p = aligned_alloc(16, len);
    if (p == NULL) {
        return NULL;
    }
    memset(p, 0, len);
    return (uint8_t*)p;
}

static uint8_t*
ck_mem_alloc(size_t real_len, uint8_t fill)
{
    uint8_t* p = (uint8_t*)malloc(real_len);
    if (p != NULL) {
        memset(p, fill, real_len);
    }
    return p;
}

struct ck_compiled
{
    struct ubpf_vm* vm;
    ubpf_jit_checked_fn fn;
    char* err;
};

static int
ck_compile(const struct ebpf_inst* prog, uint32_t n, struct ck_compiled* c)
{
    memset(c, 0, sizeof(*c));
    c->vm = ubpf_create();
    if (c->vm == NULL) {
        return -1;
    }
    if (ubpf_load(c->vm, prog, (size_t)n * sizeof(struct ebpf_inst), &c->err) != 0) {
        return -1;
    }
    c->fn = ubpf_compile_checked(c->vm, &c->err);
    if (c->fn == NULL) {
        return -1;
    }
    return 0;
}

static void
ck_compiled_free(struct ck_compiled* c)
{
    if (c->vm != NULL) {
        ubpf_destroy(c->vm);
    }
    free(c->err);
    c->vm = NULL;
    c->fn = NULL;
    c->err = NULL;
}

/* Run a checked entry with a pre-zeroed fault and a sentinel result. */
static int
ck_call(struct ck_compiled* c, void* mem, size_t mem_len, uint8_t* stack, size_t stack_len,
        uint64_t* result, struct ubpf_jit_fault* fault)
{
    memset(fault, 0, sizeof(*fault));
    *result = UINT64_C(0x123456789abcdef0);
    return c->fn(mem, mem_len, stack, stack_len, result, fault);
}

#define CK_STACK_LEN UBPF_EBPF_STACK_SIZE

/* ================================================================== */
/* memory group                                                        */
/* ================================================================== */

/* Exact end-of-region accesses for every width and for mem/stack. */
static int
case_memory_exact_end(void)
{
    uint8_t* stack = ck_stack_alloc(CK_STACK_LEN);
    TASK_CHECK(stack != NULL);

    /* 8-byte load ending exactly at the mem end. */
    {
        uint64_t mem = UINT64_C(0x1122334455667788);
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_LDXDW, 0, 1, 0, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 2, &c) == 0);
        int rc = ck_call(&c, &mem, sizeof(mem), stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(result == UINT64_C(0x1122334455667788));
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        TASK_CHECK(fault.pc == 0 && fault.address == 0 && fault.width == 0);
        ck_compiled_free(&c);
    }

    /* 4-byte load at offset 4 ending exactly at the mem end (len 8). */
    {
        uint8_t mem[8] = {0x01, 0x02, 0x03, 0x04, 0xa5, 0xb6, 0xc7, 0xd8};
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_LDXW, 0, 1, 4, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 2, &c) == 0);
        int rc = ck_call(&c, mem, sizeof(mem), stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(result == UINT64_C(0xd8c7b6a5));
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        ck_compiled_free(&c);
    }

    /* 8-byte load at [r10-8] ending exactly at the stack end (r10 = end). */
    {
        uint64_t magic = UINT64_C(0xdeadbeefcafebabe);
        memcpy(stack + CK_STACK_LEN - 8, &magic, sizeof(magic));
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_LDXDW, 0, 10, -8, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 2, &c) == 0);
        int rc = ck_call(&c, NULL, 0, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(result == magic);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        ck_compiled_free(&c);
    }

    /* 1-byte signed load at [r10-1] (last stack byte). */
    {
        stack[CK_STACK_LEN - 1] = 0x80;
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_LDXBSX, 0, 10, -1, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 2, &c) == 0);
        int rc = ck_call(&c, NULL, 0, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK((int64_t)result == (int64_t)(int8_t)0x80);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        ck_compiled_free(&c);
    }

    free(stack);
    return 0;
}

/* Accesses that cross a region boundary by one byte. */
static int
case_memory_cross_one(void)
{
    uint8_t* stack = ck_stack_alloc(CK_STACK_LEN);
    TASK_CHECK(stack != NULL);

    /* 8-byte read at mem+1 with mem_len=8: [mem+1, mem+9) crosses by 1. */
    {
        uint8_t* mem = ck_mem_alloc(64, 0xa5);
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_LDXDW, 0, 1, 1, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 2, &c) == 0);
        int rc = ck_call(&c, mem, 8, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == -1);
        TASK_CHECK(result == UINT64_C(0x123456789abcdef0)); /* untouched */
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_READ);
        TASK_CHECK(fault.pc == 0);
        TASK_CHECK(fault.address == (uint64_t)(uintptr_t)mem + 1);
        TASK_CHECK(fault.width == 8);
        ck_compiled_free(&c);
        free(mem);
    }

    /* 2-byte immediate store at mem+3 with mem_len=4: crosses by 1 and must
     * not write a single byte (canary at offset 4 stays intact). */
    {
        uint8_t* mem = ck_mem_alloc(64, 0xcc);
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_STH, 1, 0, 3, 0x1234),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 2, &c) == 0);
        int rc = ck_call(&c, mem, 4, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == -1);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_WRITE);
        TASK_CHECK(fault.pc == 0);
        TASK_CHECK(fault.address == (uint64_t)(uintptr_t)mem + 3);
        TASK_CHECK(fault.width == 2);
        TASK_CHECK(mem[4] == 0xcc && mem[5] == 0xcc);
        ck_compiled_free(&c);
        free(mem);
    }

    /* 8-byte store at [r10] (r10 is one-past stack end): crosses the stack
     * end; the preceding MOV makes the fault slot number 1. */
    {
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_MOV64_IMM, 2, 0, 0, 0x5a),
            ck_inst(EBPF_OP_STXDW, 10, 2, 0, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 3, &c) == 0);
        int rc = ck_call(&c, NULL, 0, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == -1);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_WRITE);
        TASK_CHECK(fault.pc == 1);
        TASK_CHECK(fault.address == (uint64_t)(uintptr_t)stack + CK_STACK_LEN);
        TASK_CHECK(fault.width == 8);
        ck_compiled_free(&c);
    }

    /* Negative offset that lands one byte before the stack base. */
    {
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_LDXB, 0, 10, -4097, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 2, &c) == 0);
        int rc = ck_call(&c, NULL, 0, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == -1);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_READ);
        TASK_CHECK(fault.pc == 0);
        TASK_CHECK(fault.address == (uint64_t)(uintptr_t)stack - 1);
        TASK_CHECK(fault.width == 1);
        ck_compiled_free(&c);
    }

    free(stack);
    return 0;
}

/* Negative/large offsets and address-arithmetic wrap, including LDDW slot
 * accounting (the fault PC must be the real slot after the double-slot LDDW). */
static int
case_memory_negative_and_wrap(void)
{
    uint8_t* stack = ck_stack_alloc(CK_STACK_LEN);
    TASK_CHECK(stack != NULL);

    /* Large negative offset reaching exactly the stack base. */
    {
        uint64_t magic = UINT64_C(0x0123456789abcdef);
        memcpy(stack, &magic, sizeof(magic));
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_LDXDW, 0, 10, -4096, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 2, &c) == 0);
        int rc = ck_call(&c, NULL, 0, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(result == magic);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        ck_compiled_free(&c);
    }

    /* Negative large offset (abs 32768, shifted immediate path) far below a
     * 4096-byte stack: rejected with the wrapped-but-valid modular address. */
    {
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_LDXB, 0, 10, -32768, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 2, &c) == 0);
        int rc = ck_call(&c, NULL, 0, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == -1);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_READ);
        TASK_CHECK(fault.pc == 0);
        TASK_CHECK(fault.address == (uint64_t)(uintptr_t)stack + CK_STACK_LEN - 32768);
        TASK_CHECK(fault.width == 1);
        ck_compiled_free(&c);
    }

    /* Base 0 + signed -1 wraps to UINT64_MAX: overflow rejected, address
     * recorded modulo 2^64, and the wrapped address is never dereferenced. */
    {
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_MOV64_IMM, 1, 0, 0, 0),
            ck_inst(EBPF_OP_LDXDW, 0, 1, -1, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 3, &c) == 0);
        int rc = ck_call(&c, NULL, 0, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == -1);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_READ);
        TASK_CHECK(fault.pc == 1);
        TASK_CHECK(fault.address == UINT64_MAX);
        TASK_CHECK(fault.width == 8);
        ck_compiled_free(&c);
    }

    /* LDDW consumes slots 0 and 1; the faulting load is slot 2 and a
     * positive overflow (UINT64_MAX + 1 -> 0) must report pc == 2. */
    {
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_LDDW, 1, 0, 0, (int32_t)0xffffffffu),
            ck_inst(0x00, 0, 0, 0, (int32_t)0xffffffffu),
            ck_inst(EBPF_OP_LDXDW, 0, 1, 1, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 4, &c) == 0);
        int rc = ck_call(&c, NULL, 0, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == -1);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_READ);
        TASK_CHECK(fault.pc == 2);
        TASK_CHECK(fault.address == 0);
        TASK_CHECK(fault.width == 8);
        ck_compiled_free(&c);
    }

    /* A 65536-byte stack accepts the -32768 large offset inside the region. */
    {
        uint8_t* big = ck_stack_alloc(65536);
        TASK_CHECK(big != NULL);
        big[32768] = 0x77;
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_LDXB, 0, 10, -32768, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 2, &c) == 0);
        int rc = ck_call(&c, NULL, 0, big, 65536, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(result == 0x77);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        ck_compiled_free(&c);
        free(big);
    }

    free(stack);
    return 0;
}

/* A large real allocation backs a small logical length; only the logical
 * interval is actionable and the canary beyond it must survive. */
static int
case_memory_logical_short_length(void)
{
    uint8_t* stack = ck_stack_alloc(CK_STACK_LEN);
    TASK_CHECK(stack != NULL);

    /* Successful 8-byte write at logical offset 8 with mem_len == 16 (exact
     * end of the logical region) inside a 128-byte canary allocation. */
    {
        uint8_t* mem = ck_mem_alloc(128, 0xa5);
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_MOV64_IMM, 2, 0, 0, 0x42),
            ck_inst(EBPF_OP_STXDW, 1, 2, 8, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 3, &c) == 0);
        int rc = ck_call(&c, mem, 16, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        TASK_CHECK(mem[8] == 0x42 && mem[9] == 0x00);
        TASK_CHECK(mem[16] == 0xa5 && mem[127] == 0xa5);
        ck_compiled_free(&c);
        free(mem);
    }

    /* Immediate 8-byte store at logical offset 16 is rejected even though the
     * real allocation has 112 more bytes; no byte is written. */
    {
        uint8_t* mem = ck_mem_alloc(128, 0xbb);
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_STDW, 1, 0, 16, 0x07),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 2, &c) == 0);
        int rc = ck_call(&c, mem, 16, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == -1);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_WRITE);
        TASK_CHECK(fault.pc == 0);
        TASK_CHECK(fault.address == (uint64_t)(uintptr_t)mem + 16);
        TASK_CHECK(fault.width == 8);
        for (unsigned i = 16; i < 24; ++i) {
            TASK_CHECK(mem[i] == 0xbb);
        }
        ck_compiled_free(&c);
        free(mem);
    }

    free(stack);
    return 0;
}

/* Adjacent input/stack regions are both usable but never merge into one
 * span: an access straddling the boundary is rejected. */
static int
case_memory_adjacent_regions(void)
{
    size_t block_len = 64 + CK_STACK_LEN;
    uint8_t* block = (uint8_t*)aligned_alloc(16, block_len);
    TASK_CHECK(block != NULL);
    memset(block, 0xcc, block_len);
    uint8_t* mem = block;
    uint8_t* stack = block + 64; /* 64 is 16-aligned; stack is 4096 bytes */

    /* Access [mem+60, mem+68) straddles the mem/stack boundary. */
    {
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_MOV64_IMM, 2, 0, 0, 0x1),
            ck_inst(EBPF_OP_STXDW, 1, 2, 60, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 3, &c) == 0);
        int rc = ck_call(&c, mem, 64, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == -1);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_WRITE);
        TASK_CHECK(fault.pc == 1);
        TASK_CHECK(fault.address == (uint64_t)(uintptr_t)mem + 60);
        TASK_CHECK(fault.width == 8);
        /* Nothing in the straddled range was modified. */
        TASK_CHECK(block[60] == 0xcc && block[67] == 0xcc);
        ck_compiled_free(&c);
    }

    /* Exact-end write inside the input region. */
    {
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_MOV64_IMM, 2, 0, 0, 0x42),
            ck_inst(EBPF_OP_STXDW, 1, 2, 56, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 3, &c) == 0);
        int rc = ck_call(&c, mem, 64, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        uint64_t written = 0;
        memcpy(&written, block + 56, sizeof(written));
        TASK_CHECK(written == 0x42);
        ck_compiled_free(&c);
    }

    /* Read from the first 8 bytes of the adjacent stack via r10-4096. */
    {
        uint64_t magic = UINT64_C(0x55aa55aa55aa55aa);
        memcpy(stack, &magic, sizeof(magic));
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_LDXDW, 0, 10, -4096, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 2, &c) == 0);
        int rc = ck_call(&c, mem, 64, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(result == magic);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        ck_compiled_free(&c);
    }

    free(block);
    return 0;
}

/* A successful earlier write is retained when a later instruction faults; the
 * faulting operation writes nothing and the result sink is untouched. */
static int
case_memory_write_then_fault(void)
{
    uint8_t* stack = ck_stack_alloc(CK_STACK_LEN);
    TASK_CHECK(stack != NULL);
    uint8_t* mem = ck_mem_alloc(64, 0xa5);

    uint64_t result = 0;
    struct ubpf_jit_fault fault;
    struct ebpf_inst prog[] = {
        ck_inst(EBPF_OP_STDW, 1, 0, 0, 42), /* slot 0: write 42 at [0,8) */
        ck_inst(EBPF_OP_STDW, 1, 0, 8, 7),  /* slot 1: write 7 at [8,16) -- OOB len 8 */
        ck_inst(EBPF_OP_MOV64_IMM, 0, 0, 0, 123),
        ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
    };
    struct ck_compiled c;
    TASK_CHECK(ck_compile(prog, 4, &c) == 0);

    memset(&fault, 0x77, sizeof(fault));
    result = UINT64_C(0x0bad000000000001);
    int rc = c.fn(mem, 8, stack, CK_STACK_LEN, &result, &fault);
    TASK_CHECK(rc == -1);
    TASK_CHECK(fault.kind == UBPF_JIT_FAULT_WRITE);
    TASK_CHECK(fault.pc == 1);
    TASK_CHECK(fault.address == (uint64_t)(uintptr_t)mem + 8);
    TASK_CHECK(fault.width == 8);
    TASK_CHECK(result == UINT64_C(0x0bad000000000001)); /* result preserved */
    uint64_t preserved = 0;
    memcpy(&preserved, mem, sizeof(preserved));
    TASK_CHECK(preserved == 42); /* earlier completed write retained */
    TASK_CHECK(mem[8] == 0xa5 && mem[15] == 0xa5); /* failing op wrote nothing */

    ck_compiled_free(&c);
    free(mem);
    free(stack);
    return 0;
}

/* ================================================================== */
/* native group                                                        */
/* ================================================================== */

/* The runner's API contract: the returned pointer is the VM's saved checked
 * native entry and the program computes 42, repeatably across data. */
static int
case_native_pointer_and_42(void)
{
    alignas(16) uint8_t stack[CK_STACK_LEN];
    memset(stack, 0, sizeof(stack));

    struct ebpf_inst prog[] = {
        ck_inst(EBPF_OP_LDXDW, 0, 1, 0, 0),
        ck_inst(EBPF_OP_ADD64_IMM, 0, 0, 0, 1),
        ck_inst(EBPF_OP_STXDW, 1, 0, 0, 0),
        ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
    };
    struct ubpf_vm* v = ubpf_create();
    char* err = NULL;
    TASK_CHECK(v != NULL);
    TASK_CHECK(ubpf_load(v, prog, sizeof(prog), &err) == 0);
    ubpf_jit_checked_fn fn = ubpf_compile_checked(v, &err);
    TASK_CHECK(fn != NULL);
    TASK_CHECK((void*)fn == (void*)v->jitted);
    TASK_CHECK(v->jitted_size > 0);
    TASK_CHECK(v->jitted_result.jit_mode == CheckedJitMode);

    uint64_t mem = 41;
    uint64_t result = 0;
    struct ubpf_jit_fault fault;
    memset(&fault, 0x5a, sizeof(fault));
    int rc = fn(&mem, sizeof(mem), stack, sizeof(stack), &result, &fault);
    TASK_CHECK(rc == 0);
    TASK_CHECK(result == 42);
    TASK_CHECK(mem == 42);
    TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
    TASK_CHECK(fault.pc == 0 && fault.address == 0 && fault.width == 0);

    /* Same entry, different input address/value and a fresh fault sink. */
    uint64_t mem2 = 100;
    result = 0;
    memset(&fault, 0x5a, sizeof(fault));
    rc = fn(&mem2, sizeof(mem2), stack, sizeof(stack), &result, &fault);
    TASK_CHECK(rc == 0);
    TASK_CHECK(result == 101);
    TASK_CHECK(mem2 == 101);
    TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);

    ubpf_destroy(v);
    free(err);
    return 0;
}

/* Helper observation state for the register-preservation case. */
static void* g_native_helper_ctx;
static uint64_t g_native_helper_a;
static uint64_t g_native_helper_b;

static uint64_t
native_helper_with_ctx(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, void* ctx)
{
    (void)c; (void)d; (void)e;
    g_native_helper_ctx = ctx;
    g_native_helper_a = a;
    g_native_helper_b = b;
    return a + b + UINT64_C(1000);
}

/* Registered helpers (with the implicit sixth context argument) work under
 * checked code and eBPF callee-saved registers survive the call. */
static int
case_native_helper_preserves_regs(void)
{
    uint8_t* stack = ck_stack_alloc(CK_STACK_LEN);
    TASK_CHECK(stack != NULL);

    struct ubpf_vm* v = ubpf_create();
    char* err = NULL;
    TASK_CHECK(v != NULL);
    TASK_CHECK(ubpf_register(v, 0, "native_helper",
                             (external_function_t)native_helper_with_ctx) == 0);

    uint64_t mem = 7;
    struct ebpf_inst prog[] = {
        ck_inst(EBPF_OP_MOV64_IMM, 6, 0, 0, (int32_t)0x1111),
        ck_inst(EBPF_OP_MOV64_IMM, 7, 0, 0, (int32_t)0x2222),
        ck_inst(EBPF_OP_MOV64_IMM, 1, 0, 0, 10),
        ck_inst(EBPF_OP_MOV64_IMM, 2, 0, 0, 20),
        ck_inst(EBPF_OP_CALL, 0, 0, 0, 0), /* CALL helper index 0 */
        ck_inst(EBPF_OP_MOV64_REG, 0, 6, 0, 0),
        ck_inst(EBPF_OP_ADD64_REG, 0, 7, 0, 0),
        ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
    };
    TASK_CHECK(ubpf_load(v, prog, sizeof(prog), &err) == 0);
    ubpf_jit_checked_fn fn = ubpf_compile_checked(v, &err);
    TASK_CHECK(fn != NULL);

    uint64_t result = 0;
    struct ubpf_jit_fault fault;
    int rc = fn(&mem, sizeof(mem), stack, CK_STACK_LEN, &result, &fault);
    TASK_CHECK(rc == 0);
    TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
    TASK_CHECK(result == UINT64_C(0x3333)); /* r6/r7 preserved across helper */
    TASK_CHECK(g_native_helper_a == 10);
    TASK_CHECK(g_native_helper_b == 20);
    TASK_CHECK(g_native_helper_ctx == (void*)&mem); /* implicit 6th arg = mem */

    ubpf_destroy(v);
    free(err);
    free(stack);
    return 0;
}

static uint64_t
checked_dispatcher(uint64_t p0, uint64_t p1, uint64_t p2, uint64_t p3, uint64_t p4,
                   unsigned int index, void* cookie)
{
    (void)p0; (void)p1; (void)p2; (void)p3; (void)p4; (void)cookie;
    return (uint64_t)index * 100 + 3;
}

static bool
checked_dispatcher_validate(unsigned int index, const struct ubpf_vm* vm)
{
    (void)vm;
    return index == 7;
}

static uint64_t
unwind_helper_return_zero(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e)
{
    (void)a; (void)b; (void)c; (void)d; (void)e;
    return 0;
}

/* Dispatcher calls and unwind-on-success helper semantics. */
static int
case_native_dispatcher_and_unwind(void)
{
    uint8_t* stack = ck_stack_alloc(CK_STACK_LEN);
    TASK_CHECK(stack != NULL);

    /* Dispatcher path, registered before compile. */
    {
        struct ubpf_vm* v = ubpf_create();
        char* err = NULL;
        TASK_CHECK(v != NULL);
        TASK_CHECK(ubpf_register_external_dispatcher(
                       v, checked_dispatcher, checked_dispatcher_validate) == 0);
        uint64_t mem = 1;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_CALL, 0, 0, 0, 7),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        TASK_CHECK(ubpf_load(v, prog, sizeof(prog), &err) == 0);
        ubpf_jit_checked_fn fn = ubpf_compile_checked(v, &err);
        TASK_CHECK(fn != NULL);
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        int rc = fn(&mem, sizeof(mem), stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        TASK_CHECK(result == 703);
        ubpf_destroy(v);
        free(err);
    }

    /* Unwind helper: returns 0 at the configured index -> program exits with
     * r0 == 0 and the following MOV 999 never executes. */
    {
        struct ubpf_vm* v = ubpf_create();
        char* err = NULL;
        TASK_CHECK(v != NULL);
        TASK_CHECK(ubpf_register(v, 0, "unwind",
                                 (external_function_t)unwind_helper_return_zero) == 0);
        TASK_CHECK(ubpf_set_unwind_function_index(v, 0) == 0);
        uint64_t mem = 1;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_CALL, 0, 0, 0, 0),
            ck_inst(EBPF_OP_MOV64_IMM, 0, 0, 0, 999),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        TASK_CHECK(ubpf_load(v, prog, sizeof(prog), &err) == 0);
        ubpf_jit_checked_fn fn = ubpf_compile_checked(v, &err);
        TASK_CHECK(fn != NULL);
        uint64_t result = 0xdead;
        struct ubpf_jit_fault fault;
        int rc = fn(&mem, sizeof(mem), stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        TASK_CHECK(result == 0);
        ubpf_destroy(v);
        free(err);
    }

    free(stack);
    return 0;
}

/* Atomic FETCH / XCHG / CMPXCHG semantics plus natural-alignment faults. */
static int
case_native_atomics(void)
{
    uint8_t* stack = ck_stack_alloc(CK_STACK_LEN);
    TASK_CHECK(stack != NULL);

    /* 64-bit ADD fetch: memory becomes 7, fetched old value (0) lands in r2
     * and is returned via r0. */
    {
        uint64_t atom = 0;
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_MOV64_IMM, 2, 0, 0, 7),
            ck_inst(EBPF_OP_ATOMIC_STORE, 1, 2, 0, EBPF_ALU_OP_ADD | EBPF_ATOMIC_OP_FETCH),
            ck_inst(EBPF_OP_MOV64_REG, 0, 2, 0, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 4, &c) == 0);
        int rc = ck_call(&c, &atom, sizeof(atom), stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        TASK_CHECK(result == 0);            /* old value fetched */
        TASK_CHECK(atom == 7);              /* add applied */
        ck_compiled_free(&c);
    }

    /* 64-bit CMPXCHG success: expected r0=42, new r2=77; old 42 returns in
     * r0 and memory becomes 77. */
    {
        uint64_t atom = 42;
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_MOV64_IMM, 0, 0, 0, 42),
            ck_inst(EBPF_OP_MOV64_IMM, 2, 0, 0, 77),
            ck_inst(EBPF_OP_ATOMIC_STORE, 1, 2, 0, EBPF_ATOMIC_OP_CMPXCHG),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 4, &c) == 0);
        int rc = ck_call(&c, &atom, sizeof(atom), stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        TASK_CHECK(result == 42);
        TASK_CHECK(atom == 77);
        ck_compiled_free(&c);
    }

    /* 64-bit CMPXCHG mismatch: no store; old value 42 returned. */
    {
        uint64_t atom = 42;
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_MOV64_IMM, 0, 0, 0, 99),
            ck_inst(EBPF_OP_MOV64_IMM, 2, 0, 0, 77),
            ck_inst(EBPF_OP_ATOMIC_STORE, 1, 2, 0, EBPF_ATOMIC_OP_CMPXCHG),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 4, &c) == 0);
        int rc = ck_call(&c, &atom, sizeof(atom), stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(result == 42);
        TASK_CHECK(atom == 42);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        ck_compiled_free(&c);
    }

    /* 32-bit ADD fetch aligned. */
    {
        uint32_t atom32 = 0;
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_MOV64_IMM, 2, 0, 0, 5),
            ck_inst(EBPF_OP_ATOMIC32_STORE, 1, 2, 0, EBPF_ALU_OP_ADD | EBPF_ATOMIC_OP_FETCH),
            ck_inst(EBPF_OP_MOV64_REG, 0, 2, 0, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 4, &c) == 0);
        int rc = ck_call(&c, &atom32, sizeof(atom32), stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(result == 0);
        TASK_CHECK(atom32 == 5);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        ck_compiled_free(&c);
    }

    /* 64-bit XCHG: old 11 returned, memory becomes 22. */
    {
        uint64_t atom = 11;
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_MOV64_IMM, 2, 0, 0, 22),
            ck_inst(EBPF_OP_ATOMIC_STORE, 1, 2, 0, EBPF_ATOMIC_OP_XCHG),
            ck_inst(EBPF_OP_MOV64_REG, 0, 2, 0, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 4, &c) == 0);
        int rc = ck_call(&c, &atom, sizeof(atom), stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(result == 11);
        TASK_CHECK(atom == 22);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        ck_compiled_free(&c);
    }

    /* Misaligned 32-bit atomic at mem+2: ATOMIC fault, no host exception. */
    {
        uint8_t* mem = ck_mem_alloc(64, 0xa5);
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_MOV64_IMM, 2, 0, 0, 1),
            ck_inst(EBPF_OP_ATOMIC32_STORE, 1, 2, 2, EBPF_ALU_OP_ADD | EBPF_ATOMIC_OP_FETCH),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 3, &c) == 0);
        int rc = ck_call(&c, mem, 64, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == -1);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_ATOMIC);
        TASK_CHECK(fault.pc == 1);
        TASK_CHECK(fault.address == (uint64_t)(uintptr_t)mem + 2);
        TASK_CHECK(fault.width == 4);
        TASK_CHECK(mem[2] == 0xa5 && mem[5] == 0xa5);
        ck_compiled_free(&c);
        free(mem);
    }

    /* Misaligned 64-bit atomic at mem+4. */
    {
        uint8_t* mem = ck_mem_alloc(64, 0xa5);
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_MOV64_IMM, 2, 0, 0, 1),
            ck_inst(EBPF_OP_ATOMIC_STORE, 1, 2, 4, EBPF_ALU_OP_ADD | EBPF_ATOMIC_OP_FETCH),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 3, &c) == 0);
        int rc = ck_call(&c, mem, 64, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == -1);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_ATOMIC);
        TASK_CHECK(fault.pc == 1);
        TASK_CHECK(fault.address == (uint64_t)(uintptr_t)mem + 4);
        TASK_CHECK(fault.width == 8);
        ck_compiled_free(&c);
        free(mem);
    }

    free(stack);
    return 0;
}

/* Instrumented backward branch: a four-iteration write loop whose check
 * sequences and patched back edge must preserve exact original slots. */
static int
case_native_back_edge_loop(void)
{
    uint8_t* stack = ck_stack_alloc(CK_STACK_LEN);
    TASK_CHECK(stack != NULL);
    uint8_t* mem = (uint8_t*)aligned_alloc(16, 64);
    TASK_CHECK(mem != NULL);
    memset(mem, 0, 64);

    struct ebpf_inst prog[] = {
        ck_inst(EBPF_OP_MOV64_IMM, 6, 0, 0, 4),      /* 0: r6 = 4 (counter) */
        ck_inst(EBPF_OP_MOV64_REG, 2, 1, 0, 0),      /* 1: r2 = r1 (ptr) */
        ck_inst(EBPF_OP_MOV64_IMM, 3, 0, 0, 0),       /* 2: r3 = 0 (value) */
        ck_inst(EBPF_OP_STXDW, 2, 3, 0, 0),          /* 3: [r2] = r3 */
        ck_inst(EBPF_OP_ADD64_IMM, 2, 0, 0, 8),      /* 4: r2 += 8 */
        ck_inst(EBPF_OP_ADD64_IMM, 3, 0, 0, 10),     /* 5: r3 += 10 */
        ck_inst(EBPF_OP_ADD64_IMM, 6, 0, 0, -1),      /* 6: r6-- */
        ck_inst(EBPF_OP_JNE_IMM, 6, 0, -5, 0),        /* 7: if r6 != 0 goto slot 3 */
        ck_inst(EBPF_OP_MOV64_REG, 0, 3, 0, 0),      /* 8: r0 = r3 (40) */
        ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),           /* 9 */
    };
    struct ck_compiled c;
    TASK_CHECK(ck_compile(prog, 10, &c) == 0);

    uint64_t result = 0;
    struct ubpf_jit_fault fault;
    int rc = ck_call(&c, mem, 64, stack, CK_STACK_LEN, &result, &fault);
    TASK_CHECK(rc == 0);
    TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
    TASK_CHECK(result == 40);
    uint64_t expected[4] = {0, 10, 20, 30};
    for (unsigned i = 0; i < 4; ++i) {
        uint64_t got = 0;
        memcpy(&got, mem + i * 8, sizeof(got));
        TASK_CHECK(got == expected[i]);
    }

    ck_compiled_free(&c);
    free(mem);
    free(stack);
    return 0;
}

/* Forward conditional branch skipping an EXIT, plus large positive offset
 * emission paths under checked instrumentation. */
static int
case_native_forward_branch_and_large_offsets(void)
{
    uint8_t* stack = ck_stack_alloc(CK_STACK_LEN);
    TASK_CHECK(stack != NULL);

    /* Forward JEQ taken over a MOV+EXIT pair to the real load. */
    {
        uint64_t mem = UINT64_C(777);
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_MOV64_IMM, 0, 0, 0, 0),   /* 0: r0 = 0 */
            ck_inst(EBPF_OP_JEQ_IMM, 0, 0, 2, 0),     /* 1: r0==0 -> slot 4 */
            ck_inst(EBPF_OP_MOV64_IMM, 0, 0, 0, 99),  /* 2: skipped */
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),        /* 3: skipped */
            ck_inst(EBPF_OP_LDXDW, 0, 1, 0, 0),       /* 4: r0 = mem[0] */
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),        /* 5 */
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 6, &c) == 0);
        int rc = ck_call(&c, &mem, sizeof(mem), stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(result == 777);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        ck_compiled_free(&c);
    }

    /* Large positive offset exactly at the end of a 4096-byte region. */
    {
        uint8_t* mem = ck_mem_alloc(4096, 0x00);
        uint64_t magic = UINT64_C(0xfeedface12345678);
        memcpy(mem + 4088, &magic, sizeof(magic));
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_LDXDW, 0, 1, 4088, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 2, &c) == 0);
        int rc = ck_call(&c, mem, 4096, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(result == magic);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        ck_compiled_free(&c);
        free(mem);
    }

    /* Large positive offset one past the end (4096 + width). */
    {
        uint8_t* mem = ck_mem_alloc(4096, 0x00);
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_LDXDW, 0, 1, 4096, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 2, &c) == 0);
        int rc = ck_call(&c, mem, 4096, stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == -1);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_READ);
        TASK_CHECK(fault.pc == 0);
        TASK_CHECK(fault.address == (uint64_t)(uintptr_t)mem + 4096);
        TASK_CHECK(fault.width == 8);
        ck_compiled_free(&c);
        free(mem);
    }

    free(stack);
    return 0;
}

/* The checked instrumentation is independent of the legacy interpreter
 * bounds-check toggle: ubpf_toggle_bounds_check(false) must not disable it. */
static int
case_native_bounds_toggle_ignored(void)
{
    uint8_t* stack = ck_stack_alloc(CK_STACK_LEN);
    TASK_CHECK(stack != NULL);

    /* Out-of-bounds read program; flip the legacy toggle off after compile
     * and still expect the checked native entry to reject the access. */
    {
        uint8_t mem[8] = {1, 2, 3, 4, 5, 6, 7, 8};
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_LDXDW, 0, 1, 1, 0), /* [mem+1, mem+9) crosses */
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 2, &c) == 0);
        TASK_CHECK(ubpf_toggle_bounds_check(c.vm, false) == true);
        int rc = ck_call(&c, mem, sizeof(mem), stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == -1);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_READ);
        TASK_CHECK(fault.pc == 0);
        TASK_CHECK(fault.address == (uint64_t)(uintptr_t)mem + 1);
        TASK_CHECK(fault.width == 8);
        ck_compiled_free(&c);
    }

    /* A benign program still runs correctly with the toggle off. */
    {
        uint64_t mem = 41;
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_LDXDW, 0, 1, 0, 0),
            ck_inst(EBPF_OP_ADD64_IMM, 0, 0, 0, 1),
            ck_inst(EBPF_OP_STXDW, 1, 0, 0, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        struct ck_compiled c;
        TASK_CHECK(ck_compile(prog, 4, &c) == 0);
        TASK_CHECK(ubpf_toggle_bounds_check(c.vm, false) == true);
        int rc = ck_call(&c, &mem, sizeof(mem), stack, CK_STACK_LEN, &result, &fault);
        TASK_CHECK(rc == 0);
        TASK_CHECK(result == 42 && mem == 42);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        ck_compiled_free(&c);
    }

    free(stack);
    return 0;
}

/* ================================================================== */
/* lifecycle group                                                     */
/* ================================================================== */

/* A trusted helper synchronously invokes a checked function of a different
 * VM; the outer invocation keeps its own regions and fault state. */
struct nested_b_state
{
    struct ubpf_vm* vm;
    ubpf_jit_checked_fn fn;
    uint64_t mem;
    uint8_t* stack;
    uint64_t result;
    struct ubpf_jit_fault fault;
    int rc;
};

struct outer_mem
{
    uint64_t value;
    struct nested_b_state* inner;
};

static struct nested_b_state g_nested_b;

static uint64_t
nested_outer_helper(uint64_t p0, uint64_t p1, uint64_t p2, uint64_t p3, uint64_t p4, void* ctx)
{
    (void)p0; (void)p1; (void)p2; (void)p3; (void)p4;
    struct outer_mem* outer = (struct outer_mem*)ctx;
    struct nested_b_state* b = outer->inner;
    b->rc = b->fn(&b->mem, sizeof(b->mem), b->stack, CK_STACK_LEN, &b->result, &b->fault);
    return 0;
}

static int
case_lifecycle_nested_different_vms(void)
{
    /* Inner VM: the canonical 42 program with its own buffers. */
    uint8_t* bstack = ck_stack_alloc(CK_STACK_LEN);
    TASK_CHECK(bstack != NULL);
    memset(&g_nested_b, 0, sizeof(g_nested_b));
    g_nested_b.stack = bstack;
    g_nested_b.mem = 41;
    {
        struct ebpf_inst bprog[] = {
            ck_inst(EBPF_OP_LDXDW, 0, 1, 0, 0),
            ck_inst(EBPF_OP_ADD64_IMM, 0, 0, 0, 1),
            ck_inst(EBPF_OP_STXDW, 1, 0, 0, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        char* berr = NULL;
        g_nested_b.vm = ubpf_create();
        TASK_CHECK(g_nested_b.vm != NULL);
        TASK_CHECK(ubpf_load(g_nested_b.vm, bprog, sizeof(bprog), &berr) == 0);
        g_nested_b.fn = ubpf_compile_checked(g_nested_b.vm, &berr);
        TASK_CHECK(g_nested_b.fn != NULL);
        free(berr);
    }

    /* Outer VM: reads its own mem value, calls the helper (which runs B),
     * then re-reads and returns value+1. */
    uint8_t* ostack = ck_stack_alloc(CK_STACK_LEN);
    TASK_CHECK(ostack != NULL);
    struct outer_mem outer;
    outer.value = 41;
    outer.inner = &g_nested_b;

    struct ubpf_vm* ov = ubpf_create();
    char* oerr = NULL;
    TASK_CHECK(ov != NULL);
    TASK_CHECK(ubpf_register(ov, 0, "nested_outer",
                               (external_function_t)nested_outer_helper) == 0);
    struct ebpf_inst oprog[] = {
        ck_inst(EBPF_OP_MOV64_REG, 6, 1, 0, 0),          /* 0: r6 = r1 = &outer (callee-saved) */
        ck_inst(EBPF_OP_LDXDW, 0, 6, 0, 0),              /* 1: r0 = outer.value */
        ck_inst(EBPF_OP_CALL, 0, 0, 0, 0),               /* 2: helper runs inner VM */
        ck_inst(EBPF_OP_LDXDW, 0, 6, 0, 0),              /* 3: re-read outer.value via r6 */
        ck_inst(EBPF_OP_ADD64_IMM, 0, 0, 0, 1),          /* 4: r0 = 42 */
        ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),               /* 5 */
    };
    TASK_CHECK(ubpf_load(ov, oprog, sizeof(oprog), &oerr) == 0);
    ubpf_jit_checked_fn ofn = ubpf_compile_checked(ov, &oerr);
    TASK_CHECK(ofn != NULL);

    uint64_t oresult = 0;
    struct ubpf_jit_fault ofault;
    int orc = ofn(&outer, sizeof(outer), ostack, CK_STACK_LEN, &oresult, &ofault);
    TASK_CHECK(orc == 0);
    TASK_CHECK(ofault.kind == UBPF_JIT_FAULT_NONE);
    TASK_CHECK(oresult == 42);

    /* The nested VM observed its own independent result/fault state. */
    TASK_CHECK(g_nested_b.rc == 0);
    TASK_CHECK(g_nested_b.result == 42);
    TASK_CHECK(g_nested_b.mem == 42);
    TASK_CHECK(g_nested_b.fault.kind == UBPF_JIT_FAULT_NONE);

    ubpf_destroy(ov);
    free(oerr);
    ubpf_destroy(g_nested_b.vm);
    free(bstack);
    free(ostack);
    return 0;
}

/* Mode switching invalidates the previous native cache according to the
 * existing cache lifetime; basic/extended/checked never hit each other. */
static int
case_lifecycle_mode_switch(void)
{
    alignas(16) uint8_t stack[CK_STACK_LEN];
    memset(stack, 0, sizeof(stack));
    struct ebpf_inst prog[] = {
        ck_inst(EBPF_OP_LDXDW, 0, 1, 0, 0),
        ck_inst(EBPF_OP_ADD64_IMM, 0, 0, 0, 1),
        ck_inst(EBPF_OP_STXDW, 1, 0, 0, 0),
        ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
    };
    struct ubpf_vm* v = ubpf_create();
    char* err = NULL;
    TASK_CHECK(v != NULL);
    TASK_CHECK(ubpf_load(v, prog, sizeof(prog), &err) == 0);

    uint64_t mem = 41;

    ubpf_jit_checked_fn fc = ubpf_compile_checked(v, &err);
    TASK_CHECK(fc != NULL);
    TASK_CHECK((void*)fc == (void*)v->jitted);
    TASK_CHECK(v->jitted_result.jit_mode == CheckedJitMode);
    uint64_t result = 0;
    struct ubpf_jit_fault fault;
    TASK_CHECK(fc(&mem, sizeof(mem), stack, sizeof(stack), &result, &fault) == 0);
    TASK_CHECK(result == 42 && mem == 42 && fault.kind == UBPF_JIT_FAULT_NONE);

    /* Switch to basic ABI: the checked mapping is evicted by the mode-keyed
     * cache and the VM saves the basic entry. (The kernel may reuse the
     * munmapped address for the new mapping, so pointer inequality is not a
     * valid invariant; the mode metadata and the basic ABI call below are.) */
    mem = 41;
    ubpf_jit_fn fb = ubpf_compile(v, &err);
    TASK_CHECK(fb != NULL);
    TASK_CHECK((void*)fb == (void*)v->jitted);
    TASK_CHECK(v->jitted_result.jit_mode == BasicJitMode);
    TASK_CHECK(v->jitted_size > 0);
    TASK_CHECK(fb(&mem, sizeof(mem)) == 42);
    TASK_CHECK(mem == 42);

    /* Switch to extended ABI with a caller stack. */
    mem = 41;
    ubpf_jit_ex_fn fe = ubpf_compile_ex(v, &err, ExtendedJitMode);
    TASK_CHECK(fe != NULL);
    TASK_CHECK(v->jitted_result.jit_mode == ExtendedJitMode);
    TASK_CHECK(fe(&mem, sizeof(mem), stack, sizeof(stack)) == 42);
    TASK_CHECK(mem == 42);

    /* Back to checked: a fresh checked entry is installed and works. */
    mem = 41;
    fc = ubpf_compile_checked(v, &err);
    TASK_CHECK(fc != NULL);
    TASK_CHECK((void*)fc == (void*)v->jitted);
    TASK_CHECK(v->jitted_result.jit_mode == CheckedJitMode);
    result = 0;
    memset(&fault, 0x33, sizeof(fault));
    TASK_CHECK(fc(&mem, sizeof(mem), stack, sizeof(stack), &result, &fault) == 0);
    TASK_CHECK(result == 42 && mem == 42 && fault.kind == UBPF_JIT_FAULT_NONE);

    /* Same mode re-compile is a cache hit (same saved pointer). */
    ubpf_jit_checked_fn fc_again = ubpf_compile_checked(v, &err);
    TASK_CHECK(fc_again == fc);

    ubpf_destroy(v);
    free(err);
    return 0;
}

/* The same checked entry recovers after a runtime fault: a later legal call
 * succeeds and the previous fault does not persist. */
static int
case_lifecycle_failure_recovery(void)
{
    uint8_t* stack = ck_stack_alloc(CK_STACK_LEN);
    TASK_CHECK(stack != NULL);
    uint8_t* mem = ck_mem_alloc(64, 0xa5);

    struct ebpf_inst prog[] = {
        ck_inst(EBPF_OP_STDW, 1, 0, 0, 42),
        ck_inst(EBPF_OP_STDW, 1, 0, 8, 7),
        ck_inst(EBPF_OP_MOV64_IMM, 0, 0, 0, 123),
        ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
    };
    struct ck_compiled c;
    TASK_CHECK(ck_compile(prog, 4, &c) == 0);

    /* First call: logical length 8 -> slot 1 faults. */
    uint64_t result = 0;
    struct ubpf_jit_fault fault;
    memset(&fault, 0x66, sizeof(fault));
    TASK_CHECK(c.fn(mem, 8, stack, CK_STACK_LEN, &result, &fault) == -1);
    TASK_CHECK(fault.kind == UBPF_JIT_FAULT_WRITE && fault.pc == 1);

    /* Second call on the SAME entry with a legal longer logical length and a
     * different address regime: succeeds, result 123, fault fully cleared. */
    memset(&fault, 0x66, sizeof(fault));
    result = UINT64_C(0x999);
    int rc = c.fn(mem, 16, stack, CK_STACK_LEN, &result, &fault);
    TASK_CHECK(rc == 0);
    TASK_CHECK(result == 123);
    TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
    TASK_CHECK(fault.pc == 0 && fault.address == 0 && fault.width == 0);
    uint64_t w0 = 0, w1 = 0;
    memcpy(&w0, mem, 8);
    memcpy(&w1, mem + 8, 8);
    TASK_CHECK(w0 == 42 && w1 == 7);

    ck_compiled_free(&c);
    free(mem);
    free(stack);
    return 0;
}

static bool
reject_helper_cb(void* context, uint64_t addr, uint64_t size)
{
    (void)context; (void)addr; (void)size;
    return false;
}

/* Compile-time rejection matrix: unsupported host config / profile / options /
 * callback / local CALL / unknown opcode must fail with a reason and slot and
 * leave no callable checked product. */
static int
case_lifecycle_compile_rejections(void)
{
    struct ebpf_inst good[] = {
        ck_inst(EBPF_OP_LDXDW, 0, 1, 0, 0),
        ck_inst(EBPF_OP_ADD64_IMM, 0, 0, 0, 1),
        ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
    };

    /* Safe profile. */
    {
        struct ubpf_vm* v = ubpf_create();
        char* err = NULL;
        TASK_CHECK(v != NULL);
        TASK_CHECK(ubpf_set_execution_profile(v, UBPF_EXECUTION_PROFILE_SAFE) == 0);
        TASK_CHECK(ubpf_load(v, good, sizeof(good), &err) == 0);
        TASK_CHECK(ubpf_compile_checked(v, &err) == NULL);
        TASK_CHECK(err != NULL && err[0] != '\0');
        TASK_CHECK(v->jitted == NULL);
        ubpf_destroy(v);
        free(err);
    }

    /* Undefined behavior checks enabled. */
    {
        struct ubpf_vm* v = ubpf_create();
        char* err = NULL;
        TASK_CHECK(v != NULL);
        ubpf_toggle_undefined_behavior_check(v, true);
        TASK_CHECK(ubpf_load(v, good, sizeof(good), &err) == 0);
        TASK_CHECK(ubpf_compile_checked(v, &err) == NULL);
        TASK_CHECK(err != NULL && err[0] != '\0');
        ubpf_destroy(v);
        free(err);
    }

    /* Constant blinding enabled. */
    {
        struct ubpf_vm* v = ubpf_create();
        char* err = NULL;
        TASK_CHECK(v != NULL);
        ubpf_toggle_constant_blinding(v, true);
        TASK_CHECK(ubpf_load(v, good, sizeof(good), &err) == 0);
        TASK_CHECK(ubpf_compile_checked(v, &err) == NULL);
        TASK_CHECK(err != NULL && err[0] != '\0');
        ubpf_destroy(v);
        free(err);
    }

    /* Custom data bounds callback. */
    {
        struct ubpf_vm* v = ubpf_create();
        char* err = NULL;
        TASK_CHECK(v != NULL);
        TASK_CHECK(ubpf_register_data_bounds_check(v, NULL, reject_helper_cb) == 0);
        TASK_CHECK(ubpf_load(v, good, sizeof(good), &err) == 0);
        TASK_CHECK(ubpf_compile_checked(v, &err) == NULL);
        TASK_CHECK(err != NULL && err[0] != '\0');
        ubpf_destroy(v);
        free(err);
    }

    /* Local eBPF CALL at slot 1: error names the original slot. */
    {
        struct ebpf_inst local_call_prog[] = {
            ck_inst(EBPF_OP_MOV64_IMM, 0, 0, 0, 0), /* 0 */
            ck_inst(EBPF_OP_CALL, 0, 1, 0, 1),      /* 1: call target 1+1+1 = 3 */
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),      /* 2: return from main */
            ck_inst(EBPF_OP_MOV64_IMM, 0, 0, 0, 42),/* 3: local function */
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),      /* 4 */
        };
        struct ubpf_vm* v = ubpf_create();
        char* err = NULL;
        TASK_CHECK(v != NULL);
        TASK_CHECK(ubpf_load(v, local_call_prog, sizeof(local_call_prog), &err) == 0);
        TASK_CHECK(ubpf_compile_checked(v, &err) == NULL);
        TASK_CHECK(err != NULL);
        TASK_CHECK(strstr(err, "slot 1") != NULL);
        TASK_CHECK(v->jitted == NULL);
        ubpf_destroy(v);
        free(err);
    }

    /* Unknown opcode injected directly into VM bytecode storage (bypassing
     * the load validator): the checked translator fails with the PC/slot. */
    {
        struct ubpf_vm* v = ubpf_create();
        char* err = NULL;
        TASK_CHECK(v != NULL);
        v->insts = (struct ebpf_inst*)mmap(NULL, 4096, PROT_READ | PROT_WRITE,
                                            MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        TASK_CHECK(v->insts != MAP_FAILED);
        v->insts_alloc_size = 4096;
        v->num_insts = 2;
        ubpf_store_instruction(v, 0, ck_inst(0xff, 0, 0, 0, 0));
        ubpf_store_instruction(v, 1, ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0));
        /* ubpf_load() normally computes this for slot 0 before translation. */
        TASK_CHECK(ubpf_calculate_stack_usage_for_local_func(v, 0, &err));
        TASK_CHECK(ubpf_compile_checked(v, &err) == NULL);
        TASK_CHECK(err != NULL);
        TASK_CHECK(strstr(err, "PC 0") != NULL || strstr(err, "slot 0") != NULL);
        TASK_CHECK(v->jitted == NULL);
        ubpf_destroy(v);
        free(err);
    }

    return 0;
}

static uint64_t
lifecycle_helper_old(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e)
{
    (void)a; (void)b; (void)c; (void)d; (void)e;
    return 111;
}

static uint64_t
lifecycle_helper_new(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e)
{
    (void)a; (void)b; (void)c; (void)d; (void)e;
    return 222;
}

static uint64_t
lifecycle_helper_three(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e)
{
    (void)a; (void)b; (void)c; (void)d; (void)e;
    return 333;
}

static uint64_t
lifecycle_dispatcher(uint64_t p0, uint64_t p1, uint64_t p2, uint64_t p3, uint64_t p4,
                       unsigned int index, void* cookie)
{
    (void)p0; (void)p1; (void)p2; (void)p3; (void)p4; (void)index; (void)cookie;
    return 444;
}

static bool
lifecycle_dispatcher_validate(unsigned int index, const struct ubpf_vm* vm)
{
    (void)vm;
    return index == 3;
}

/* Post-compile helper/dispatcher patching on checked code, plus unload and
 * reload with a fresh checked compilation and clean destroy. */
static int
case_lifecycle_updates_unload_destroy(void)
{
    alignas(16) uint8_t stack[CK_STACK_LEN];
    memset(stack, 0, sizeof(stack));

    /* Helper table update after checked compilation. */
    {
        struct ubpf_vm* v = ubpf_create();
        char* err = NULL;
        TASK_CHECK(v != NULL);
        TASK_CHECK(ubpf_register(v, 0, "old", (external_function_t)lifecycle_helper_old) == 0);
        uint64_t mem = 1;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_CALL, 0, 0, 0, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        TASK_CHECK(ubpf_load(v, prog, sizeof(prog), &err) == 0);
        ubpf_jit_checked_fn fn = ubpf_compile_checked(v, &err);
        TASK_CHECK(fn != NULL);
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        TASK_CHECK(fn(&mem, sizeof(mem), stack, sizeof(stack), &result, &fault) == 0);
        TASK_CHECK(result == 111);

        /* Replace the helper in the VM and patch the checked code's table. */
        TASK_CHECK(ubpf_register(v, 0, "new", (external_function_t)lifecycle_helper_new) == 0);
        result = 0;
        memset(&fault, 0, sizeof(fault));
        TASK_CHECK(fn(&mem, sizeof(mem), stack, sizeof(stack), &result, &fault) == 0);
        TASK_CHECK(result == 222);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);
        ubpf_destroy(v);
        free(err);
    }

    /* Dispatcher slot update after checked compilation (direct helper path
     * at compile time, dispatcher path after the in-place patch). */
    {
        struct ubpf_vm* v = ubpf_create();
        char* err = NULL;
        TASK_CHECK(v != NULL);
        TASK_CHECK(ubpf_register(v, 3, "h3", (external_function_t)lifecycle_helper_three) == 0);
        uint64_t mem = 1;
        struct ebpf_inst prog[] = {
            ck_inst(EBPF_OP_CALL, 0, 0, 0, 3),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        TASK_CHECK(ubpf_load(v, prog, sizeof(prog), &err) == 0);
        ubpf_jit_checked_fn fn = ubpf_compile_checked(v, &err);
        TASK_CHECK(fn != NULL);
        uint64_t result = 0;
        struct ubpf_jit_fault fault;
        TASK_CHECK(fn(&mem, sizeof(mem), stack, sizeof(stack), &result, &fault) == 0);
        TASK_CHECK(result == 333); /* direct registered helper */

        TASK_CHECK(ubpf_register_external_dispatcher(
                       v, lifecycle_dispatcher, lifecycle_dispatcher_validate) == 0);
        result = 0;
        memset(&fault, 0, sizeof(fault));
        TASK_CHECK(fn(&mem, sizeof(mem), stack, sizeof(stack), &result, &fault) == 0);
        TASK_CHECK(result == 444); /* patched dispatcher */
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);

        /* Unload invalidates the saved code; reload a different program and
         * compile checked again into a fresh native allocation. */
        ubpf_unload_code(v);
        struct ebpf_inst good[] = {
            ck_inst(EBPF_OP_LDXDW, 0, 1, 0, 0),
            ck_inst(EBPF_OP_ADD64_IMM, 0, 0, 0, 1),
            ck_inst(EBPF_OP_STXDW, 1, 0, 0, 0),
            ck_inst(EBPF_OP_EXIT, 0, 0, 0, 0),
        };
        TASK_CHECK(ubpf_load(v, good, sizeof(good), &err) == 0);
        ubpf_jit_checked_fn fn2 = ubpf_compile_checked(v, &err);
        TASK_CHECK(fn2 != NULL);
        TASK_CHECK((void*)fn2 == (void*)v->jitted);
        uint64_t mem2 = 41;
        result = 0;
        memset(&fault, 0, sizeof(fault));
        TASK_CHECK(fn2(&mem2, sizeof(mem2), stack, sizeof(stack), &result, &fault) == 0);
        TASK_CHECK(result == 42 && mem2 == 42);
        TASK_CHECK(fault.kind == UBPF_JIT_FAULT_NONE);

        ubpf_destroy(v);
        free(err);
    }

    return 0;
}

/* ------------------------------------------------------------------ */
/* Registration                                                        */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
    /* memory */
    {"memory", "exact_end", case_memory_exact_end},
    {"memory", "cross_one_byte", case_memory_cross_one},
    {"memory", "negative_offset_wrap_lddw_pc", case_memory_negative_and_wrap},
    {"memory", "logical_short_length", case_memory_logical_short_length},
    {"memory", "adjacent_input_stack", case_memory_adjacent_regions},
    {"memory", "write_then_fault_preserves", case_memory_write_then_fault},

    /* native */
    {"native", "pointer_is_vm_code_and_42", case_native_pointer_and_42},
    {"native", "helper_preserves_regs_context", case_native_helper_preserves_regs},
    {"native", "dispatcher_and_unwind", case_native_dispatcher_and_unwind},
    {"native", "atomics_fetch_cmpxchg_align", case_native_atomics},
    {"native", "instrumented_back_edge_loop", case_native_back_edge_loop},
    {"native", "forward_branch_large_offsets", case_native_forward_branch_and_large_offsets},
    {"native", "bounds_toggle_still_checked", case_native_bounds_toggle_ignored},

    /* lifecycle */
    {"lifecycle", "nested_different_vms", case_lifecycle_nested_different_vms},
    {"lifecycle", "mode_switch_cache", case_lifecycle_mode_switch},
    {"lifecycle", "failure_recovery", case_lifecycle_failure_recovery},
    {"lifecycle", "compile_rejections_with_slots", case_lifecycle_compile_rejections},
    {"lifecycle", "updates_unload_destroy", case_lifecycle_updates_unload_destroy},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
