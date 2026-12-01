/*
 * checks/verify_stack.c
 *
 * TASK_CHECK cases for the read-only operand-stack proof API.
 *
 * All images are built in memory from small finite fixtures; no guest program
 * is executed except the two known-terminating programs used to confirm that
 * a verified creation still runs (result 42 and a single native call).
 */

#include "task_support/check.h"
#include "vm.h"

#include <stdint.h>
#include <stddef.h>
#include <string.h>

extern intptr_t task_syscall(vm_t*, intptr_t*);
extern int      host_allocations;
extern int      host_syscalls;
extern int      host_errors;

/* Opcode values must match src/vm/vm.c. */
enum {
    C_UNDEF = 0, C_IGNORE, C_BREAK, C_ENTER, C_LEAVE, C_CALL, C_PUSH, C_POP,
    C_CONST, C_LOCAL, C_JUMP, C_EQ, C_NE, C_LTI, C_LEI, C_GTI, C_GEI, C_LTU,
    C_LEU, C_GTU, C_GEU, C_EQF, C_NEF, C_LTF, C_LEF, C_GTF, C_GEF, C_LOAD1,
    C_LOAD2, C_LOAD4, C_STORE1, C_STORE2, C_STORE4, C_ARG, C_BLOCK_COPY,
    C_SEX8, C_SEX16, C_NEGI, C_ADD, C_SUB, C_DIVI, C_DIVU, C_MODI, C_MODU,
    C_MULI, C_MULU, C_BAND, C_BOR, C_BXOR, C_BCOM, C_LSH, C_RSHI, C_RSHU,
    C_NEGF, C_ADDF, C_SUBF, C_DIVF, C_MULF, C_CVIF, C_CVFI
};

#define BUF_CAP 16384

typedef struct {
    unsigned char code[BUF_CAP];
    int           n;   /* bytes emitted */
    int           ins; /* instructions emitted */
} Builder;

static void qvm_put32(unsigned char* p, uint32_t v)
{
    p[0] = (unsigned char)(v);
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

static void b_reset(Builder* b)
{
    memset(b->code, 0, sizeof(b->code));
    b->n   = 0;
    b->ins = 0;
}

/* Emit one opcode, counting an instruction. */
static void bi(Builder* b, int op)
{
    b->code[b->n++] = (unsigned char)op;
    b->ins++;
}

/* Emit an opcode with a 32-bit little-endian immediate. */
static void bi4(Builder* b, int op, int32_t v)
{
    bi(b, op);
    qvm_put32(b->code + b->n, (uint32_t)v);
    b->n += 4;
}

/* Emit a raw byte without counting it as an instruction (truncation tests). */
static void braw(Builder* b, unsigned char v)
{
    b->code[b->n++] = v;
}

/* Assemble a header + code + a 4-byte zero data segment.
 * Returns the total image length, or 0 when the output buffer is too small. */
static size_t b_build(const Builder* b, unsigned char* out, size_t cap)
{
    size_t total = 32u + (size_t)b->n + 4u;
    if (total > cap)
    {
        return 0;
    }
    memset(out, 0, total);
    qvm_put32(out + 0, 0x12721444u);
    qvm_put32(out + 4, (uint32_t)b->ins);
    qvm_put32(out + 8, 32u);
    qvm_put32(out + 12, (uint32_t)b->n);
    qvm_put32(out + 16, (uint32_t)(32u + (size_t)b->n));
    qvm_put32(out + 20, 4u);
    qvm_put32(out + 24, 0u);
    qvm_put32(out + 28, 65536u); /* program stack lives at the end of bss */
    memcpy(out + 32, b->code, (size_t)b->n);
    return total;
}

/* Two-path join producing a two-element set in the top slot.
 * Occupies ten instructions starting at index s; both paths arrive at the
 * join (index s+9) one slot higher than the base height. */
static void b_pair(Builder* b, int32_t v1, int32_t v2)
{
    int s = b->ins;
    bi4(b, C_CONST, 0);     /* s+0 */
    bi4(b, C_CONST, 0);     /* s+1 */
    bi4(b, C_EQ, s + 6);    /* s+2: branch to the second path */
    bi4(b, C_CONST, v1);    /* s+3 */
    bi4(b, C_CONST, s + 9); /* s+4: join target */
    bi(b, C_JUMP);          /* s+5 */
    bi4(b, C_CONST, v2);    /* s+6 */
    bi4(b, C_CONST, s + 9); /* s+7: join target */
    bi(b, C_JUMP);          /* s+8 */
}

/* ------------------------------------------------------------------------- */
/* flow group                                                                 */
/* ------------------------------------------------------------------------- */

static int case_flow_underflow(void)
{
    Builder b;
    unsigned char img[256];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 8);
    bi(&b, C_POP);
    bi4(&b, C_CONST, 42);
    bi4(&b, C_LEAVE, 8);
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_INVALID);
    TASK_CHECK(r.instruction == 1);
    TASK_CHECK(r.operand_peak == 0 && r.procedures == 0);
    TASK_CHECK(r.reason[0] != 0);
    return 0;
}

static int case_flow_height_conflict(void)
{
    Builder b;
    unsigned char img[256];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 8);
    bi4(&b, C_CONST, 1);
    bi4(&b, C_CONST, 2);
    bi4(&b, C_EQ, 6);
    bi4(&b, C_CONST, 3);
    bi(&b, C_IGNORE);
    bi4(&b, C_LEAVE, 8);
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_INVALID);
    TASK_CHECK(r.instruction == 6);
    TASK_CHECK(r.reason[0] != 0);
    return 0;
}

static int case_flow_indirect_call_finite(void)
{
    Builder b;
    unsigned char img[512];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 4);   /* 0 */
    bi4(&b, C_CONST, 0);   /* 1 */
    bi4(&b, C_CONST, 1);   /* 2 */
    bi4(&b, C_EQ, 9);      /* 3: taken path joins at 9 */
    bi4(&b, C_CONST, 14);  /* 4: fall path call target */
    bi(&b, C_CALL);        /* 5 */
    bi(&b, C_POP);         /* 6 */
    bi4(&b, C_CONST, 9);   /* 7: jump to 9 */
    bi(&b, C_JUMP);        /* 8 */
    bi4(&b, C_CONST, 17);  /* 9: taken path call target */
    bi(&b, C_CALL);        /* 10 */
    bi(&b, C_POP);         /* 11 */
    bi4(&b, C_CONST, 5);   /* 12 */
    bi4(&b, C_LEAVE, 4);   /* 13 */
    bi4(&b, C_ENTER, 0);   /* 14 */
    bi4(&b, C_CONST, 7);   /* 15 */
    bi4(&b, C_LEAVE, 0);   /* 16 */
    bi4(&b, C_ENTER, 0);   /* 17 */
    bi4(&b, C_CONST, 9);   /* 18 */
    bi4(&b, C_LEAVE, 0);   /* 19 */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_OK);
    TASK_CHECK(r.operand_peak == 2);
    TASK_CHECK(r.procedures == 3);
    TASK_CHECK(r.instruction == -1);
    TASK_CHECK(r.reason[0] == 0);
    return 0;
}

static int case_flow_unknown_call_target(void)
{
    Builder b;
    unsigned char img[128];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0);
    bi(&b, C_PUSH); /* unknown value */
    bi(&b, C_CALL);
    bi4(&b, C_LEAVE, 0);
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_UNPROVEN);
    TASK_CHECK(r.instruction == 2);
    TASK_CHECK(r.operand_peak == 0 && r.procedures == 0);
    TASK_CHECK(r.reason[0] != 0);
    return 0;
}

static int case_flow_indirect_jump_finite(void)
{
    Builder b;
    unsigned char img[128];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0);  /* 0 */
    bi4(&b, C_CONST, 0);  /* 1 */
    bi4(&b, C_CONST, 5);  /* 2: jump target (LEAVE) */
    bi(&b, C_JUMP);       /* 3: consumes the target */
    bi4(&b, C_CONST, 9);  /* 4: unreachable */
    bi4(&b, C_LEAVE, 0);  /* 5 */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_OK);
    TASK_CHECK(r.operand_peak == 2);
    TASK_CHECK(r.procedures == 1);
    return 0;
}

static int case_flow_unknown_jump_target(void)
{
    Builder b;
    unsigned char img[128];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0);
    bi(&b, C_PUSH);
    bi(&b, C_JUMP);
    bi4(&b, C_LEAVE, 0);
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_UNPROVEN);
    TASK_CHECK(r.instruction == 2);
    return 0;
}

static int case_flow_memory_value_not_target(void)
{
    Builder b;
    unsigned char img[128];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0);
    bi4(&b, C_CONST, 0);
    bi(&b, C_LOAD4); /* unknown value from memory */
    bi(&b, C_CALL);
    bi4(&b, C_LEAVE, 0);
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_UNPROVEN);
    TASK_CHECK(r.instruction == 3);
    return 0;
}

static int case_flow_zero_growth_recursion(void)
{
    Builder b;
    unsigned char img[128];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0); /* 0 */
    bi4(&b, C_CONST, 0); /* 1: target */
    bi(&b, C_CALL);      /* 2: weight 0 */
    bi4(&b, C_LEAVE, 0); /* 3 */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_OK);
    TASK_CHECK(r.operand_peak == 1);
    TASK_CHECK(r.procedures == 1);
    return 0;
}

static int case_flow_positive_growth_recursion(void)
{
    Builder b;
    unsigned char img[128];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0); /* 0 */
    bi4(&b, C_CONST, 1); /* 1: suspended value */
    bi4(&b, C_CONST, 0); /* 2: target */
    bi(&b, C_CALL);      /* 3: weight 1 */
    bi(&b, C_POP);       /* 4 */
    bi4(&b, C_LEAVE, 0); /* 5 */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_UNPROVEN);
    TASK_CHECK(r.instruction == 3);
    return 0;
}

static int case_flow_truncated_immediate(void)
{
    Builder b;
    unsigned char img[128];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 8);
    bi(&b, C_CONST); /* immediate missing */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_INVALID);
    TASK_CHECK(r.instruction == 1);
    return 0;
}

static int case_flow_extra_code_byte(void)
{
    Builder b;
    unsigned char img[128];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 8);
    bi4(&b, C_LEAVE, 8);
    braw(&b, 0xaa); /* not part of any instruction */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_INVALID);
    TASK_CHECK(r.instruction == -1);
    return 0;
}

static int case_flow_invalid_opcode(void)
{
    Builder b;
    unsigned char img[128];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    braw(&b, C_UNDEF);
    b.ins = 1;
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_INVALID);
    TASK_CHECK(r.instruction == 0);
    return 0;
}

static int case_flow_leave_frame_mismatch(void)
{
    Builder b;
    unsigned char img[128];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 8);
    bi4(&b, C_CONST, 1);
    bi4(&b, C_LEAVE, 4);
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_INVALID);
    TASK_CHECK(r.instruction == 2);
    return 0;
}

static int case_flow_fall_off_procedure(void)
{
    Builder b;
    unsigned char img[128];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0);
    bi4(&b, C_CONST, 5);
    bi4(&b, C_ENTER, 0);
    bi4(&b, C_LEAVE, 0);
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_INVALID);
    TASK_CHECK(r.instruction == 1);
    return 0;
}

static int case_flow_branch_into_other_procedure(void)
{
    Builder b;
    unsigned char img[128];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0); /* 0 */
    bi4(&b, C_CONST, 0); /* 1 */
    bi4(&b, C_CONST, 0); /* 2 */
    bi4(&b, C_EQ, 5);    /* 3: target is the next ENTER */
    bi4(&b, C_CONST, 1); /* 4 */
    bi4(&b, C_ENTER, 0); /* 5 */
    bi4(&b, C_LEAVE, 0); /* 6 */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_INVALID);
    TASK_CHECK(r.instruction == 3);
    return 0;
}

static int case_flow_direct_target_out_of_bounds(void)
{
    Builder b;
    unsigned char img[128];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0);
    bi4(&b, C_CONST, 0);
    bi4(&b, C_CONST, 0);
    bi4(&b, C_EQ, 4); /* target == instructionCount */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_INVALID);
    TASK_CHECK(r.instruction == 3);
    return 0;
}

/* N pushes, N-1 pops and a LEAVE; peak is exactly N. */
static int build_slots(int n, unsigned char* img, size_t cap, size_t* outn)
{
    Builder b;
    int     i;
    b_reset(&b);
    bi4(&b, C_ENTER, 0);
    for (i = 0; i < n; ++i)
    {
        bi(&b, C_PUSH);
    }
    for (i = 0; i < n - 1; ++i)
    {
        bi(&b, C_POP);
    }
    bi4(&b, C_LEAVE, 0);
    *outn = b_build(&b, img, cap);
    return *outn != 0;
}

static int case_flow_254_slots(void)
{
    unsigned char img[BUF_CAP + 64];
    vmVerifyReport r;
    size_t n;
    TASK_CHECK(build_slots(254, img, sizeof(img), &n));
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_OK);
    TASK_CHECK(r.operand_peak == 254);
    TASK_CHECK(r.procedures == 1);
    return 0;
}

static int case_flow_255_slots(void)
{
    unsigned char img[BUF_CAP + 64];
    vmVerifyReport r;
    size_t n;
    TASK_CHECK(build_slots(255, img, sizeof(img), &n));
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_OK);
    TASK_CHECK(r.operand_peak == 255);
    TASK_CHECK(r.procedures == 1);
    return 0;
}

static int case_flow_256_slots(void)
{
    unsigned char img[BUF_CAP + 64];
    vmVerifyReport r;
    size_t n;
    TASK_CHECK(build_slots(256, img, sizeof(img), &n));
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_INVALID);
    TASK_CHECK(r.instruction == 256); /* the 256th push */
    TASK_CHECK(r.operand_peak == 0 && r.procedures == 0);
    return 0;
}

static int case_flow_rshu_finite_target(void)
{
    Builder b;
    unsigned char img[256];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0);  /* 0 */
    bi4(&b, C_CONST, 12); /* 1 */
    bi4(&b, C_CONST, 1);  /* 2 */
    bi(&b, C_RSHU);       /* 3: 12 >> 1 = 6 */
    bi(&b, C_CALL);       /* 4: finite target 6 */
    bi4(&b, C_LEAVE, 0);  /* 5 */
    bi4(&b, C_ENTER, 0);  /* 6 */
    bi4(&b, C_CONST, 9);  /* 7 */
    bi4(&b, C_LEAVE, 0);  /* 8 */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_OK);
    TASK_CHECK(r.operand_peak == 2);
    TASK_CHECK(r.procedures == 2);
    return 0;
}

static int case_flow_rshi_binary_unknown(void)
{
    Builder b;
    unsigned char img[256];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0); /* 0 */
    bi4(&b, C_CONST, 7); /* 1 */
    bi4(&b, C_CONST, 1); /* 2 */
    bi(&b, C_RSHI);      /* 3: binary op, unknown result */
    bi4(&b, C_CONST, 8); /* 4: known call target */
    bi(&b, C_CALL);      /* 5 */
    bi(&b, C_POP);       /* 6: discard the result */
    bi4(&b, C_LEAVE, 0); /* 7 */
    bi4(&b, C_ENTER, 0); /* 8 */
    bi4(&b, C_CONST, 9); /* 9 */
    bi4(&b, C_LEAVE, 0); /* 10 */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_OK);
    TASK_CHECK(r.operand_peak == 2);
    TASK_CHECK(r.procedures == 2);
    return 0;
}

static int case_flow_set_overflow_unknown(void)
{
    Builder b;
    unsigned char img[512];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0); /* 0 */
    b_pair(&b, 1, 2);    /* 1..9   -> {1,2} */
    b_pair(&b, 4, 8);    /* 10..18 -> {4,8} */
    bi(&b, C_ADD);       /* 19 -> 4 values */
    b_pair(&b, 16, 32);  /* 20..28 -> {16,32} */
    bi(&b, C_ADD);       /* 29: 8 values, still finite */
    b_pair(&b, 64, 128); /* 30..38 -> {64,128} */
    bi(&b, C_ADD);       /* 39: 16 > 8 members -> unknown */
    bi(&b, C_CALL);      /* 40: unknown control target */
    bi4(&b, C_LEAVE, 0); /* 41 */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_UNPROVEN);
    TASK_CHECK(r.instruction == 40);
    return 0;
}

/* ------------------------------------------------------------------------- */
/* summaries group                                                            */
/* ------------------------------------------------------------------------- */

static int case_sum_call_peak(void)
{
    Builder b;
    unsigned char img[512];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0);  /* 0 */
    bi4(&b, C_CONST, 1);  /* 1 */
    bi4(&b, C_CONST, 2);  /* 2 */
    bi4(&b, C_CONST, 8);  /* 3 */
    bi(&b, C_CALL);       /* 4: weight 2 */
    bi(&b, C_POP);        /* 5 */
    bi(&b, C_POP);        /* 6 */
    bi4(&b, C_LEAVE, 0);  /* 7 */
    bi4(&b, C_ENTER, 0);  /* 8 */
    bi4(&b, C_CONST, 1);  /* 9 */
    bi4(&b, C_CONST, 2);  /* 10 */
    bi4(&b, C_CONST, 3);  /* 11 */
    bi(&b, C_POP);        /* 12 */
    bi(&b, C_POP);        /* 13 */
    bi4(&b, C_LEAVE, 0);  /* 14 */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_OK);
    TASK_CHECK(r.procedures == 2);
    TASK_CHECK(r.operand_peak == 5); /* 2 beneath + callee peak 3 */
    return 0;
}

static int case_sum_nested_chain_peak(void)
{
    Builder b;
    unsigned char img[512];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0); /* 0 */
    bi4(&b, C_CONST, 4); /* 1: proc1 */
    bi(&b, C_CALL);      /* 2 */
    bi4(&b, C_LEAVE, 0); /* 3 */
    bi4(&b, C_ENTER, 0); /* 4 */
    bi4(&b, C_CONST, 8); /* 5: proc2 */
    bi(&b, C_CALL);      /* 6 */
    bi4(&b, C_LEAVE, 0); /* 7 */
    bi4(&b, C_ENTER, 0); /* 8 */
    bi4(&b, C_CONST, 1); /* 9 */
    bi4(&b, C_CONST, 2); /* 10 */
    bi4(&b, C_CONST, 3); /* 11 */
    bi4(&b, C_CONST, 4); /* 12 */
    bi(&b, C_POP);       /* 13 */
    bi(&b, C_POP);       /* 14 */
    bi(&b, C_POP);       /* 15 */
    bi4(&b, C_LEAVE, 0); /* 16 */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_OK);
    TASK_CHECK(r.procedures == 3);
    TASK_CHECK(r.operand_peak == 4);
    return 0;
}

static int case_sum_local_small_call_exceeds(void)
{
    Builder          b;
    unsigned char    img[BUF_CAP + 64];
    vmVerifyReport   r;
    size_t           n;
    int              i;
    b_reset(&b);
    bi4(&b, C_ENTER, 0);  /* 0 */
    bi4(&b, C_CONST, 0);  /* 1: beneath */
    bi4(&b, C_CONST, 0);  /* 2: beneath */
    bi4(&b, C_CONST, 8);  /* 3: target of procedure at 8 */
    bi(&b, C_CALL);       /* 4: weight 2; 2 + 255 > 255 */
    bi(&b, C_POP);        /* 5 */
    bi(&b, C_POP);        /* 6 */
    bi4(&b, C_LEAVE, 0);  /* 7 */
    bi4(&b, C_ENTER, 0);  /* 8 */
    for (i = 0; i < 255; ++i)
    {
        bi4(&b, C_CONST, i); /* 9..263, local peak 255 */
    }
    for (i = 0; i < 254; ++i)
    {
        bi(&b, C_POP); /* 264..517 */
    }
    bi4(&b, C_LEAVE, 0);
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_INVALID);
    TASK_CHECK(r.instruction == 4);
    TASK_CHECK(r.reason[0] != 0);
    return 0;
}

static int case_sum_exact_255_across_call(void)
{
    Builder        b;
    unsigned char  img[BUF_CAP + 64];
    vmVerifyReport r;
    size_t         n;
    int            i;
    b_reset(&b);
    bi4(&b, C_ENTER, 0);      /* 0 */
    for (i = 0; i < 200; ++i)
    {
        bi4(&b, C_CONST, i);  /* 1..200: 200 suspended values */
    }
    bi4(&b, C_CONST, 404);    /* 201: target = ENTER of proc at 404 */
    bi(&b, C_CALL);           /* 202: weight 200 */
    for (i = 0; i < 200; ++i)
    {
        bi(&b, C_POP);        /* 203..402 */
    }
    bi4(&b, C_LEAVE, 0);      /* 403 */
    bi4(&b, C_ENTER, 0);      /* 404 */
    for (i = 0; i < 55; ++i)
    {
        bi4(&b, C_CONST, i);  /* 405..459: local peak 55 */
    }
    for (i = 0; i < 54; ++i)
    {
        bi(&b, C_POP);        /* 460..513 */
    }
    bi4(&b, C_LEAVE, 0);      /* 514 */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_OK);
    TASK_CHECK(r.procedures == 2);
    TASK_CHECK(r.operand_peak == 255);
    return 0;
}

static int case_sum_zero_growth_recursion_peak(void)
{
    Builder b;
    unsigned char img[256];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0); /* 0 */
    bi4(&b, C_CONST, 1); /* 1 */
    bi4(&b, C_CONST, 2); /* 2 */
    bi(&b, C_POP);       /* 3 */
    bi(&b, C_POP);       /* 4 */
    bi4(&b, C_CONST, 0); /* 5: target */
    bi(&b, C_CALL);      /* 6: weight 0 */
    bi4(&b, C_LEAVE, 0); /* 7 */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_OK);
    TASK_CHECK(r.operand_peak == 2);
    TASK_CHECK(r.procedures == 1);
    return 0;
}

static int case_sum_positive_growth_recursion(void)
{
    Builder b;
    unsigned char img[256];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0); /* 0 */
    bi4(&b, C_CONST, 1); /* 1 */
    bi4(&b, C_CONST, 2); /* 2 */
    bi4(&b, C_CONST, 0); /* 3: target */
    bi(&b, C_CALL);      /* 4: weight 2 */
    bi(&b, C_POP);       /* 5 */
    bi(&b, C_POP);       /* 6 */
    bi4(&b, C_LEAVE, 0); /* 7 */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_UNPROVEN);
    TASK_CHECK(r.instruction == 4);
    return 0;
}

static int case_sum_only_reachable_procedures(void)
{
    Builder b;
    unsigned char img[256];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0);  /* 0: proc0 */
    bi4(&b, C_CONST, 6);  /* 1: proc2 */
    bi(&b, C_CALL);       /* 2 */
    bi4(&b, C_LEAVE, 0);  /* 3 */
    bi4(&b, C_ENTER, 6);  /* 4: proc1, unreachable, bad frame size */
    bi4(&b, C_LEAVE, 4);  /* 5: frame mismatch, not checked */
    bi4(&b, C_ENTER, 0);  /* 6: proc2 */
    bi4(&b, C_CONST, 9);  /* 7 */
    bi4(&b, C_LEAVE, 0);  /* 8 */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_OK);
    TASK_CHECK(r.procedures == 2);
    TASK_CHECK(r.operand_peak == 1);
    return 0;
}

static int case_sum_syscall_not_a_callee(void)
{
    Builder b;
    unsigned char img[256];
    vmVerifyReport r;
    size_t n;
    b_reset(&b);
    bi4(&b, C_ENTER, 0);    /* 0 */
    bi4(&b, C_CONST, -7);   /* 1: negative id = system call */
    bi(&b, C_CALL);         /* 2 */
    bi(&b, C_POP);          /* 3: discard the unknown return */
    bi4(&b, C_CONST, -3);   /* 4 */
    bi(&b, C_CALL);         /* 5 */
    bi4(&b, C_LEAVE, 0);    /* 6 */
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_OK);
    TASK_CHECK(r.procedures == 1);
    TASK_CHECK(r.operand_peak == 1);
    return 0;
}

/* ------------------------------------------------------------------------- */
/* creation group                                                             */
/* ------------------------------------------------------------------------- */

/* The canonical good fixture: ENTER 8; CONST 42; LEAVE 8. */
static size_t good_image(unsigned char* img, size_t cap)
{
    Builder b;
    size_t  n;
    b_reset(&b);
    bi4(&b, C_ENTER, 8);
    bi4(&b, C_CONST, 42);
    bi4(&b, C_LEAVE, 8);
    n = b_build(&b, img, cap);
    return n;
}

static int case_create_reject_bad_input(void)
{
    Builder          b;
    unsigned char    img[256];
    unsigned char    before[sizeof(vm_t)];
    vm_t             vm;
    vmVerifyReport   r;
    size_t           n;
    int              allocs = host_allocations;
    int              calls  = host_syscalls;

    b_reset(&b);
    bi4(&b, C_ENTER, 8);
    bi(&b, C_POP); /* underflow */
    bi4(&b, C_CONST, 42);
    bi4(&b, C_LEAVE, 8);
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);

    memset(&vm, 0, sizeof(vm));
    memcpy(before, &vm, sizeof(vm));
    TASK_CHECK(VM_CreateVerified(&vm, "bad", img, n, task_syscall, &r) ==
               VM_VERIFY_INVALID);
    TASK_CHECK(memcmp(&vm, before, sizeof(vm)) == 0);
    TASK_CHECK(host_allocations == allocs);
    TASK_CHECK(host_syscalls == calls);
    TASK_CHECK(r.instruction == 1);
    TASK_CHECK(r.operand_peak == 0 && r.procedures == 0);
    TASK_CHECK(r.reason[0] != 0);
    return 0;
}

static int case_create_reject_unknown_target(void)
{
    Builder        b;
    unsigned char  img[256];
    unsigned char  before[sizeof(vm_t)];
    vm_t           vm;
    vmVerifyReport r;
    size_t         n;
    int            allocs = host_allocations;

    b_reset(&b);
    bi4(&b, C_ENTER, 0);
    bi(&b, C_PUSH);
    bi(&b, C_CALL);
    bi4(&b, C_LEAVE, 0);
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);

    memset(&vm, 0, sizeof(vm));
    memcpy(before, &vm, sizeof(vm));
    TASK_CHECK(VM_CreateVerified(&vm, "unknown", img, n, task_syscall, &r) ==
               VM_VERIFY_UNPROVEN);
    TASK_CHECK(memcmp(&vm, before, sizeof(vm)) == 0);
    TASK_CHECK(host_allocations == allocs);
    TASK_CHECK(r.instruction == 2);
    return 0;
}

static int case_create_good_execute(void)
{
    unsigned char  img[256];
    unsigned char  copy[256];
    vm_t           vm;
    vmVerifyReport r;
    size_t         n;
    intptr_t       result;
    int            i;

    n = good_image(img, sizeof(img));
    TASK_CHECK(n != 0);
    memcpy(copy, img, n);
    memset(&vm, 0, sizeof(vm));
    TASK_CHECK(VM_CreateVerified(&vm, "good", img, n, task_syscall, &r) ==
               VM_VERIFY_OK);
    TASK_CHECK(r.operand_peak == 1);
    TASK_CHECK(r.procedures == 1);
    TASK_CHECK(r.instruction == -1);
    TASK_CHECK(memcmp(img, copy, n) == 0); /* input bytes untouched */
    TASK_CHECK(vm.codeBase != NULL && vm.dataBase != NULL);
    result = VM_Call(&vm, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    TASK_CHECK(result == 42);
    TASK_CHECK(vm.lastError == VM_NO_ERROR);
    VM_Free(&vm);
    for (i = 0; i < (int)sizeof(vm); ++i)
    {
        TASK_CHECK(((unsigned char*)&vm)[i] == 0);
    }
    return 0;
}

static int case_create_after_reject_normal(void)
{
    Builder        b;
    unsigned char  bad[256];
    unsigned char  good[256];
    vm_t           vm;
    vmVerifyReport r;
    size_t         nbad, ngood;
    intptr_t       result;

    b_reset(&b);
    bi4(&b, C_ENTER, 8);
    bi(&b, C_POP);
    bi4(&b, C_CONST, 42);
    bi4(&b, C_LEAVE, 8);
    nbad = b_build(&b, bad, sizeof(bad));
    TASK_CHECK(nbad != 0);
    ngood = good_image(good, sizeof(good));
    TASK_CHECK(ngood != 0);

    memset(&vm, 0, sizeof(vm));
    TASK_CHECK(VM_CreateVerified(&vm, "bad", bad, nbad, task_syscall, &r) ==
               VM_VERIFY_INVALID);
    /* Same zero-initialized vm is still usable for a good creation. */
    TASK_CHECK(VM_CreateVerified(&vm, "good", good, ngood, task_syscall, &r) ==
               VM_VERIFY_OK);
    result = VM_Call(&vm, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    TASK_CHECK(result == 42);
    VM_Free(&vm);
    TASK_CHECK(vm.codeBase == NULL && vm.dataBase == NULL);
    return 0;
}

static int case_create_no_syscall_during_creation(void)
{
    Builder        b;
    unsigned char  img[256];
    vm_t           vm;
    vmVerifyReport r;
    size_t         n;
    int            allocs = host_allocations;
    int            calls  = host_syscalls;

    b_reset(&b);
    bi4(&b, C_ENTER, 0);
    bi4(&b, C_CONST, -5);
    bi(&b, C_CALL);      /* native call, returns 7 */
    bi4(&b, C_LEAVE, 0);
    n = b_build(&b, img, sizeof(img));
    TASK_CHECK(n != 0);

    memset(&vm, 0, sizeof(vm));
    TASK_CHECK(VM_VerifyQVM(img, n, &r) == VM_VERIFY_OK);
    TASK_CHECK(r.operand_peak == 1);
    TASK_CHECK(r.procedures == 1);

    TASK_CHECK(VM_CreateVerified(&vm, "syscall", img, n, task_syscall, &r) ==
               VM_VERIFY_OK);
    TASK_CHECK(host_syscalls == calls); /* creation runs no guest syscall */
    TASK_CHECK(host_allocations > allocs); /* but it did allocate buffers */
    TASK_CHECK(vm.systemCall == task_syscall);
    VM_Free(&vm);
    TASK_CHECK(host_syscalls == calls);
    return 0;
}

static int case_create_no_alloc_on_rejection(void)
{
    unsigned char  img[256];
    vm_t           vm;
    vmVerifyReport r;
    size_t         n;
    int            allocs;

    /* Header valid, code contains a truncated immediate. */
    n = good_image(img, sizeof(img));
    TASK_CHECK(n != 0);
    /* Decrement instructionCount to leave a dangling CONST immediate?  Keep
     * this simple: corrupt the code length so decoding is truncated. */
    qvm_put32(img + 12, 1u); /* codeLength -> ENTER opcode only */
    allocs = host_allocations;
    memset(&vm, 0, sizeof(vm));
    TASK_CHECK(VM_CreateVerified(&vm, "trunc", img, n, task_syscall, &r) ==
               VM_VERIFY_INVALID);
    TASK_CHECK(host_allocations == allocs);
    return 0;
}

static int case_create_null_report_safe(void)
{
    unsigned char img[256];
    size_t        n;
    vm_t          vm;
    vmVerifyReport r;

    n = good_image(img, sizeof(img));
    TASK_CHECK(n != 0);
    TASK_CHECK(VM_VerifyQVM(img, n, NULL) == VM_VERIFY_INVALID);
    memset(&vm, 0, sizeof(vm));
    TASK_CHECK(VM_CreateVerified(&vm, "good", img, n, task_syscall, NULL) ==
               VM_VERIFY_INVALID);
    TASK_CHECK(vm.codeBase == NULL && vm.dataBase == NULL);
    (void)r;
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Registration                                                               */
/* ------------------------------------------------------------------------- */

const struct task_case task_cases[] = {
    {"flow", "underflow", case_flow_underflow},
    {"flow", "height_conflict", case_flow_height_conflict},
    {"flow", "indirect_call_finite", case_flow_indirect_call_finite},
    {"flow", "unknown_call_target", case_flow_unknown_call_target},
    {"flow", "indirect_jump_finite", case_flow_indirect_jump_finite},
    {"flow", "unknown_jump_target", case_flow_unknown_jump_target},
    {"flow", "memory_value_not_target", case_flow_memory_value_not_target},
    {"flow", "zero_growth_recursion", case_flow_zero_growth_recursion},
    {"flow", "positive_growth_recursion", case_flow_positive_growth_recursion},
    {"flow", "truncated_immediate", case_flow_truncated_immediate},
    {"flow", "extra_code_byte", case_flow_extra_code_byte},
    {"flow", "invalid_opcode", case_flow_invalid_opcode},
    {"flow", "leave_frame_mismatch", case_flow_leave_frame_mismatch},
    {"flow", "fall_off_procedure", case_flow_fall_off_procedure},
    {"flow", "branch_into_other_procedure",
     case_flow_branch_into_other_procedure},
    {"flow", "direct_target_out_of_bounds",
     case_flow_direct_target_out_of_bounds},
    {"flow", "slots_254", case_flow_254_slots},
    {"flow", "slots_255", case_flow_255_slots},
    {"flow", "slots_256", case_flow_256_slots},
    {"flow", "rshu_finite_target", case_flow_rshu_finite_target},
    {"flow", "rshi_binary_unknown", case_flow_rshi_binary_unknown},
    {"flow", "set_overflow_unknown", case_flow_set_overflow_unknown},

    {"summaries", "call_peak", case_sum_call_peak},
    {"summaries", "nested_chain_peak", case_sum_nested_chain_peak},
    {"summaries", "local_small_call_exceeds",
     case_sum_local_small_call_exceeds},
    {"summaries", "exact_255_across_call", case_sum_exact_255_across_call},
    {"summaries", "zero_growth_recursion_peak",
     case_sum_zero_growth_recursion_peak},
    {"summaries", "positive_growth_recursion",
     case_sum_positive_growth_recursion},
    {"summaries", "only_reachable_procedures",
     case_sum_only_reachable_procedures},
    {"summaries", "syscall_not_a_callee", case_sum_syscall_not_a_callee},

    {"creation", "reject_bad_input", case_create_reject_bad_input},
    {"creation", "reject_unknown_target", case_create_reject_unknown_target},
    {"creation", "good_execute", case_create_good_execute},
    {"creation", "after_reject_normal", case_create_after_reject_normal},
    {"creation", "no_syscall_during_creation",
     case_create_no_syscall_during_creation},
    {"creation", "no_alloc_on_rejection", case_create_no_alloc_on_rejection},
    {"creation", "null_report_safe", case_create_null_report_safe},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
