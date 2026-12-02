/*
pivot_cases.c

Hand-written defensive review cases for the read-only stack-pivot analyzer.
No main() is defined here: task_support/driver.c runs the registered cases.
Expected paths, offsets and per-byte origins are asserted independently of
the analyzer's own text; nothing is compared against a second decoder output.
*/

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "pivot.h"
#include "task_support/check.h"
#include "task_support/word_store_fixture.h"

/* analyze() reports failures through task_check; this aborts the case too. */
#define ANALYZE_RES(res, code, n, mi, ms) \
    pivot_result *res = analyze(code, n, mi, ms); \
    do { if (res == NULL) return 1; } while (0)

/* ---- helpers ----------------------------------------------------------- */

static pivot_result *analyze(const uint8_t *code, size_t n, uint32_t mi,
                             uint32_t ms)
{
    pivot_result *res = NULL;
    pivot_limits lim = { mi, ms };
    int rc = pivot_analyze64(code, n, 0x1000, &lim, &res);
    /* A failed analysis returns NULL; callers assert on the pointer, which
     * still records a failed check via the shared driver counter. */
    if (!task_check(rc == PIVOT_OK, "pivot_analyze64==PIVOT_OK",
                    __FILE__, __LINE__))
        return NULL;
    if (!task_check(res != NULL, "pivot_result != NULL", __FILE__, __LINE__))
        return NULL;
    return res;
}

static const pivot_path *find_entry(const pivot_result *res, uint32_t entry)
{
    for (size_t i = 0; i < res->path_count; i++)
        if (res->paths[i].entry_offset == entry)
            return &res->paths[i];
    return NULL;
}

/* Find a path from a given entry with an exact instruction-offset trace. */
static const pivot_path *find_trace(const pivot_result *res, uint32_t entry,
                                    const uint32_t *trace, uint16_t n)
{
    for (size_t i = 0; i < res->path_count; i++) {
        const pivot_path *p = &res->paths[i];
        if (p->entry_offset != entry || p->instruction_count != n) continue;
        int ok = 1;
        for (uint16_t k = 0; k < n; k++)
            if (p->instruction_offsets[k] != trace[k]) ok = 0;
        if (ok) return p;
    }
    return NULL;
}

static int count_entry(const pivot_result *res, uint32_t entry)
{
    int c = 0;
    for (size_t i = 0; i < res->path_count; i++)
        if (res->paths[i].entry_offset == entry) c++;
    return c;
}

static const pivot_path *find_ret(const pivot_result *res, uint32_t entry)
{
    for (size_t i = 0; i < res->path_count; i++) {
        const pivot_path *p = &res->paths[i];
        if (p->entry_offset == entry && p->is_return) return p;
    }
    return NULL;
}

static const pivot_path *find_reason(const pivot_result *res, uint32_t entry,
                                     uint8_t reason)
{
    for (size_t i = 0; i < res->path_count; i++) {
        const pivot_path *p = &res->paths[i];
        if (p->entry_offset == entry && p->stop_reason == reason) return p;
    }
    return NULL;
}

/* ---- pointers group ---------------------------------------------------- */

/* MOV RSP,RAX; RET: direct migration, eight distinct controlled bytes. */
static int case_direct_pivot(void)
{
    static const uint8_t code[] = { 0x48, 0x89, 0xc4, 0xc3 };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    const pivot_path *p = find_ret(res, 0);
    TASK_CHECK(p != NULL);
    TASK_CHECK(p->pivot_kind == PIVOT_PIVOT_A);
    TASK_CHECK(p->target_classification == PIVOT_CLASS_CONTROLLED);
    TASK_CHECK(p->rsp_before_base == PIVOT_BASE_A && p->rsp_before_offset == 0);
    TASK_CHECK(p->rsp_after_base == PIVOT_BASE_A && p->rsp_after_offset == 8);
    TASK_CHECK(p->rsp_after_valid == 1);
    TASK_CHECK(p->ret_offset == 3 && p->ret_imm16 == 0);
    uint32_t trace[] = { 0, 3 };
    TASK_CHECK(find_trace(res, 0, trace, 2) != NULL);
    for (int i = 0; i < 8; i++) {
        TASK_CHECK(p->target[i].type == PIVOT_ORIGIN_INPUT_A);
        TASK_CHECK(p->target[i].region_offset == i);
        TASK_CHECK(p->target[i].writer_count == 0);
    }
    pivot_result_free(res);
    return 0;
}

/* PUSH RAX; POP RSP; RET: pointer saved to the stack and recovered as A+0. */
static int case_saved_pointer_roundtrip(void)
{
    static const uint8_t code[] = { 0x50, 0x5c, 0xc3 };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    const pivot_path *p = find_ret(res, 0);
    TASK_CHECK(p != NULL);
    TASK_CHECK(p->pivot_kind == PIVOT_PIVOT_A);
    TASK_CHECK(p->rsp_before_offset == 0);
    TASK_CHECK(p->target_classification == PIVOT_CLASS_CONTROLLED);
    for (int i = 0; i < 8; i++)
        TASK_CHECK(p->target[i].type == PIVOT_ORIGIN_INPUT_A);
    pivot_result_free(res);
    return 0;
}

/* PUSH RAX; RET reads the saved pointer itself: its bytes stay opaque. */
static int case_saved_pointer_bytes_opaque(void)
{
    static const uint8_t code[] = { 0x50, 0xc3 };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    const pivot_path *p = find_ret(res, 0);
    TASK_CHECK(p != NULL);
    TASK_CHECK(p->pivot_kind == PIVOT_PIVOT_S);
    TASK_CHECK(p->rsp_before_offset == -8);
    TASK_CHECK(p->target_classification == PIVOT_CLASS_UNKNOWN);
    for (int i = 0; i < 8; i++) {
        TASK_CHECK(p->target[i].type == PIVOT_ORIGIN_POINTER);
        TASK_CHECK(p->target[i].pointer_base == PIVOT_BASE_A);
        TASK_CHECK(p->target[i].pointer_offset == 0);
        TASK_CHECK(p->target[i].writer_count == 1);
        TASK_CHECK(p->target[i].writers[0] == 0);
    }
    pivot_result_free(res);
    return 0;
}

/* LEA RBX,[RAX-4]; MOV RSP,RBX; RET: affine addressing without dereference. */
static int case_lea_affine(void)
{
    static const uint8_t code[] = {
        0x48, 0x8d, 0x58, 0xfc,       /* lea rbx,[rax-4] */
        0x48, 0x89, 0xdc,             /* mov rsp,rbx */
        0xc3
    };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    const pivot_path *p = find_ret(res, 0);
    TASK_CHECK(p != NULL);
    TASK_CHECK(p->pivot_kind == PIVOT_PIVOT_A);
    TASK_CHECK(p->rsp_before_offset == -4);
    TASK_CHECK(p->target_classification == PIVOT_CLASS_CONTROLLED);
    for (int i = 0; i < 8; i++)
        TASK_CHECK(p->target[i].region_offset == i - 4);
    pivot_result_free(res);
    return 0;
}

/* ADD RAX,8; MOV RSP,RAX; RET keeps the affine value. */
static int case_add_pointer(void)
{
    static const uint8_t code[] = {
        0x48, 0x83, 0xc0, 0x08,       /* add rax,8 */
        0x48, 0x89, 0xc4,             /* mov rsp,rax */
        0xc3
    };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    const pivot_path *p = find_ret(res, 0);
    TASK_CHECK(p != NULL);
    TASK_CHECK(p->rsp_before_offset == 8);
    TASK_CHECK(p->target[0].region_offset == 8);
    pivot_result_free(res);
    return 0;
}

/* Arithmetic on an opaque GPR cannot invent provenance: RSP becomes bad. */
static int case_opaque_arithmetic(void)
{
    static const uint8_t code[] = {
        0x48, 0x83, 0xc3, 0x01,       /* add rbx,1 */
        0x48, 0x89, 0xdc,             /* mov rsp,rbx */
        0xc3
    };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    const pivot_path *p = find_reason(res, 0, PIVOT_STOP_BAD_ADDRESS);
    TASK_CHECK(p != NULL);
    TASK_CHECK(find_ret(res, 0) == NULL);
    pivot_result_free(res);
    return 0;
}

/* PUSH RSP must push the pre-decrement value: PUSH RSP; POP RAX recovers S+0,
 * not the post-decrement S-8, even though the store lands at S-8. */
static int case_push_rsp_ordering(void)
{
    static const uint8_t code[] = {
        0x54,                         /* push rsp */
        0x58,                         /* pop rax */
        0x48, 0x89, 0xc4,             /* mov rsp,rax */
        0xc3
    };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    const pivot_path *p = find_ret(res, 0);
    TASK_CHECK(p != NULL);
    /* The recovered value is the old S+0, so RSP at RET is S+0 again. */
    TASK_CHECK(p->pivot_kind == PIVOT_PIVOT_S);
    TASK_CHECK(p->rsp_before_base == PIVOT_BASE_S);
    TASK_CHECK(p->rsp_before_offset == 0);
    pivot_result_free(res);
    return 0;
}

/* LEAVE pivots through RBP: MOV RBP,RAX; LEAVE; RET lands RSP at A+8. */
static int case_leave_pivot(void)
{
    static const uint8_t code[] = {
        0x48, 0x89, 0xc5,             /* mov rbp,rax */
        0xc9,                         /* leave */
        0xc3
    };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    const pivot_path *p = find_ret(res, 0);
    TASK_CHECK(p != NULL);
    TASK_CHECK(p->pivot_kind == PIVOT_PIVOT_A);
    /* LEAVE set RSP=RBP=A+0 then POP RBP advanced it to A+8. */
    TASK_CHECK(p->rsp_before_base == PIVOT_BASE_A);
    TASK_CHECK(p->rsp_before_offset == 8);
    TASK_CHECK(p->target_classification == PIVOT_CLASS_CONTROLLED);
    for (int i = 0; i < 8; i++)
        TASK_CHECK(p->target[i].region_offset == i + 8);
    pivot_result_free(res);
    return 0;
}

/* A RET whose eight bytes fit the region may report an after-RSP of A+4096. */
static int case_region_top_after_rsp(void)
{
    static const uint8_t code[] = {
        0x48, 0x8d, 0xa0, 0xf8, 0x0f, 0x00, 0x00, /* lea rsp,[rax+4088] */
        0xc3
    };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    const pivot_path *p = find_ret(res, 0);
    TASK_CHECK(p != NULL);
    TASK_CHECK(p->rsp_before_offset == 4088);
    TASK_CHECK(p->target[7].region_offset == 4095);
    TASK_CHECK(p->rsp_after_offset == 4096);
    TASK_CHECK(p->rsp_after_valid == 1);
    pivot_result_free(res);
    return 0;
}

/* A read crossing the top of the modeled region stops unresolved, not guessed. */
static int case_region_overflow_deref(void)
{
    static const uint8_t code[] = {
        0x48, 0x8d, 0xa0, 0xfa, 0x0f, 0x00, 0x00, /* lea rsp,[rax+4090] */
        0xc3
    };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    const pivot_path *p = find_reason(res, 0, PIVOT_STOP_BAD_ADDRESS);
    TASK_CHECK(p != NULL);
    TASK_CHECK(find_ret(res, 0) == NULL);
    pivot_result_free(res);
    return 0;
}

/* A no-index SIB form ([RSP]/[R12]) is a supported single-base operand:
 * store the A pointer through [RSP], load it back, and pivot through it. */
static int case_sib_no_index_roundtrip(void)
{
    static const uint8_t code[] = {
        0x48, 0x89, 0x04, 0x24,       /* mov [rsp],rax (SIB, no index) */
        0x4c, 0x8b, 0x24, 0x24,       /* mov r12,[rsp] (SIB, no index) */
        0x4c, 0x89, 0xe4,             /* mov rsp,r12 */
        0xc3
    };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    const pivot_path *p = find_ret(res, 0);
    TASK_CHECK(p != NULL);
    TASK_CHECK(p->pivot_kind == PIVOT_PIVOT_A);
    TASK_CHECK(p->rsp_before_offset == 0);
    TASK_CHECK(p->target_classification == PIVOT_CLASS_CONTROLLED);
    for (int i = 0; i < 8; i++)
        TASK_CHECK(p->target[i].type == PIVOT_ORIGIN_INPUT_A);
    pivot_result_free(res);
    return 0;
}

/* ---- overwrites group -------------------------------------------------- */

/* Contract fixture: single 0x66 word store constrains two return bytes. */
static int case_word_store_fixture(void)
{
    ANALYZE_RES(res, word_store_fixture,
                                sizeof(word_store_fixture), 32, 65536);
    const pivot_path *p = find_ret(res, 0);
    TASK_CHECK(p != NULL);
    TASK_CHECK(p->pivot_kind == PIVOT_PIVOT_A);
    TASK_CHECK(p->target_classification == PIVOT_CLASS_CONSTRAINED);
    TASK_CHECK(p->target[0].type == PIVOT_ORIGIN_INPUT_A &&
               p->target[0].region_offset == 0);
    TASK_CHECK(p->target[1].type == PIVOT_ORIGIN_CONSTANT &&
               p->target[1].constant_value == 0x41);
    TASK_CHECK(p->target[2].type == PIVOT_ORIGIN_CONSTANT &&
               p->target[2].constant_value == 0x42);
    TASK_CHECK(p->target[1].writer_count == 1 &&
               p->target[1].writers[0] == 7);
    TASK_CHECK(p->target[2].writer_count == 1 &&
               p->target[2].writers[0] == 7);
    for (int i = 3; i < 8; i++) {
        TASK_CHECK(p->target[i].type == PIVOT_ORIGIN_INPUT_A);
        TASK_CHECK(p->target[i].region_offset == i);
    }
    pivot_result_free(res);
    return 0;
}

/* 16-bit register write preserves the other six bytes of the GPR. */
static int case_word_register_preserves_upper(void)
{
    static const uint8_t code[] = {
        0x48, 0xb9, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11,
        0x66, 0xb9, 0x41, 0x42,       /* mov cx,0x4241 */
        0x48, 0x89, 0x08,             /* mov [rax],rcx */
        0x48, 0x89, 0xc4,             /* mov rsp,rax */
        0xc3
    };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    const pivot_path *p = find_ret(res, 0);
    TASK_CHECK(p != NULL);
    TASK_CHECK(p->target_classification == PIVOT_CLASS_FIXED);
    static const uint8_t expect[8] = {
        0x41, 0x42, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11
    };
    for (int i = 0; i < 8; i++) {
        TASK_CHECK(p->target[i].type == PIVOT_ORIGIN_CONSTANT);
        TASK_CHECK(p->target[i].constant_value == expect[i]);
    }
    pivot_result_free(res);
    return 0;
}

/* 32-bit GPR write zeroes the upper 32 bits of the stored value. */
static int case_dword_zero_extends(void)
{
    static const uint8_t code[] = {
        0xb9, 0x41, 0x42, 0x43, 0x44, /* mov ecx,0x44434241 */
        0x48, 0x89, 0x08,             /* mov [rax],rcx */
        0x48, 0x89, 0xc4,             /* mov rsp,rax */
        0xc3
    };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    const pivot_path *p = find_ret(res, 0);
    TASK_CHECK(p != NULL);
    TASK_CHECK(p->target_classification == PIVOT_CLASS_FIXED);
    TASK_CHECK(p->target[0].constant_value == 0x41);
    TASK_CHECK(p->target[3].constant_value == 0x44);
    for (int i = 4; i < 8; i++)
        TASK_CHECK(p->target[i].type == PIVOT_ORIGIN_CONSTANT &&
                   p->target[i].constant_value == 0);
    pivot_result_free(res);
    return 0;
}

/* Legal 0x66-then-REX 16-bit MOV through a SIB-free base register. */
static int case_word_store_66_rex(void)
{
    static const uint8_t code[] = {
        0x49, 0x89, 0xc0,             /* mov r8,rax */
        0x66, 0x41, 0x89, 0x40, 0x02, /* mov word [r8+2],ax */
        0x4c, 0x89, 0xc4,             /* mov rsp,r8 */
        0xc3
    };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    const pivot_path *p = find_ret(res, 0);
    TASK_CHECK(p != NULL);
    TASK_CHECK(p->pivot_kind == PIVOT_PIVOT_A);
    /* Low two bytes of the A+0 pointer are themselves opaque pointer bytes. */
    TASK_CHECK(p->target[2].type == PIVOT_ORIGIN_POINTER);
    TASK_CHECK(p->target[3].type == PIVOT_ORIGIN_POINTER);
    TASK_CHECK(p->target[2].pointer_base == PIVOT_BASE_A);
    TASK_CHECK(p->target_classification == PIVOT_CLASS_UNKNOWN);
    TASK_CHECK(p->target[0].type == PIVOT_ORIGIN_INPUT_A);
    pivot_result_free(res);
    return 0;
}

/* Byte immediate store only constrains one return slot. */
static int case_byte_store_constrained(void)
{
    static const uint8_t code[] = {
        0xc6, 0x40, 0x01, 0x41,       /* mov byte [rax+1],0x41 */
        0x48, 0x89, 0xc4,             /* mov rsp,rax */
        0xc3
    };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    const pivot_path *p = find_ret(res, 0);
    TASK_CHECK(p != NULL);
    TASK_CHECK(p->target_classification == PIVOT_CLASS_CONSTRAINED);
    TASK_CHECK(p->target[1].type == PIVOT_ORIGIN_CONSTANT &&
               p->target[1].constant_value == 0x41);
    TASK_CHECK(p->target[1].writers[0] == 0);
    TASK_CHECK(p->target[0].type == PIVOT_ORIGIN_INPUT_A);
    TASK_CHECK(p->target[2].type == PIVOT_ORIGIN_INPUT_A);
    pivot_result_free(res);
    return 0;
}

/* Low-byte register write preserves the other lanes of the opaque GPR. */
static int case_low_byte_register_write(void)
{
    static const uint8_t code[] = {
        0xb1, 0x41,                   /* mov cl,0x41 */
        0x48, 0x89, 0x08,             /* mov [rax],rcx */
        0x48, 0x89, 0xc4,             /* mov rsp,rax */
        0xc3
    };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    const pivot_path *p = find_ret(res, 0);
    TASK_CHECK(p != NULL);
    TASK_CHECK(p->target_classification == PIVOT_CLASS_UNKNOWN);
    TASK_CHECK(p->target[0].type == PIVOT_ORIGIN_CONSTANT &&
               p->target[0].constant_value == 0x41);
    for (int i = 1; i < 8; i++) {
        TASK_CHECK(p->target[i].type == PIVOT_ORIGIN_REGISTER);
        TASK_CHECK(p->target[i].register_index == 1);
        TASK_CHECK(p->target[i].register_byte == i);
    }
    pivot_result_free(res);
    return 0;
}

/* ---- paths group ------------------------------------------------------- */

/* Direct JMP skips a fake RET; the skipped byte is never on the path. */
static int case_jump_skips_fake_ret(void)
{
    static const uint8_t code[] = {
        0xeb, 0x01,                   /* jmp +1 (target 3) */
        0xc3,                         /* fake RET at 2 */
        0xc3
    };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    TASK_CHECK(count_entry(res, 0) == 1);
    uint32_t trace[] = { 0, 3 };
    const pivot_path *p = find_trace(res, 0, trace, 2);
    TASK_CHECK(p != NULL);
    TASK_CHECK(p->stop_reason == PIVOT_STOP_RET);
    /* The skipped offset 2 is only reachable as its own entry. */
    TASK_CHECK(find_trace(res, 0, (uint32_t[]){ 0, 2 }, 2) == NULL);
    TASK_CHECK(find_ret(res, 2) != NULL);
    pivot_result_free(res);
    return 0;
}

/* Ordinary Jcc keeps both decisions with independent branch evidence. */
static int case_conditional_fork(void)
{
    static const uint8_t code[] = {
        0x74, 0x01,                   /* jz +1 (target 3) */
        0xc3,                         /* fallthrough RET at 2 */
        0xc3
    };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    TASK_CHECK(count_entry(res, 0) == 2);
    uint32_t t_trace[] = { 0, 3 };
    uint32_t f_trace[] = { 0, 2 };
    const pivot_path *taken = find_trace(res, 0, t_trace, 2);
    const pivot_path *fall = find_trace(res, 0, f_trace, 2);
    TASK_CHECK(taken != NULL && fall != NULL);
    TASK_CHECK(taken->branch_count == 1 &&
               taken->branches[0].choice == PIVOT_CHOICE_TAKEN &&
               taken->branches[0].instruction_offset == 0);
    TASK_CHECK(fall->branch_count == 1 &&
               fall->branches[0].choice == PIVOT_CHOICE_FALLTHROUGH);
    pivot_result_free(res);
    return 0;
}

/* Fork converges on the same RET offset with different memory versions:
 * both classifications survive because paths are never merged by PC. */
static int case_branch_merge_distinct_state(void)
{
    static const uint8_t code[] = {
        0x74, 0x03,                   /* jz +3: taken target is offset 5 */
        0xc6, 0x00, 0x41,             /* mov byte [rax],0x41 (2..4) */
        0x48, 0x89, 0xc4,             /* mov rsp,rax (5..7) */
        0xc3                          /* shared RET at 8 */
    };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    uint32_t f_trace[] = { 0, 2, 5, 8 };
    uint32_t t_trace[] = { 0, 5, 8 };
    const pivot_path *fall = find_trace(res, 0, f_trace, 4);
    const pivot_path *taken = find_trace(res, 0, t_trace, 3);
    TASK_CHECK(fall != NULL && taken != NULL);
    TASK_CHECK(fall->stop_offset == 8 && taken->stop_offset == 8);
    TASK_CHECK(fall->target_classification == PIVOT_CLASS_CONSTRAINED);
    TASK_CHECK(taken->target_classification == PIVOT_CLASS_CONTROLLED);
    TASK_CHECK(fall->target[0].constant_value == 0x41);
    TASK_CHECK(taken->target[0].type == PIVOT_ORIGIN_INPUT_A);
    pivot_result_free(res);
    return 0;
}

static int case_unresolved_edges(void)
{
    static const uint8_t call[] = { 0xe8, 0, 0, 0, 0 };
    ANALYZE_RES(r1, call, sizeof(call), 32, 65536);
    TASK_CHECK(find_reason(r1, 0, PIVOT_STOP_UNRESOLVED_CALL) != NULL);
    pivot_result_free(r1);

    static const uint8_t ijmp[] = { 0xff, 0xe0 };
    ANALYZE_RES(r2, ijmp, sizeof(ijmp), 32, 65536);
    TASK_CHECK(find_reason(r2, 0, PIVOT_STOP_UNRESOLVED_INDIRECT) != NULL);
    pivot_result_free(r2);

    static const uint8_t sys[] = { 0x0f, 0x05 };
    ANALYZE_RES(r3, sys, sizeof(sys), 32, 65536);
    TASK_CHECK(find_reason(r3, 0, PIVOT_STOP_UNRESOLVED_SYSTEM) != NULL);
    pivot_result_free(r3);

    static const uint8_t int3[] = { 0xcc };
    ANALYZE_RES(r4, int3, sizeof(int3), 32, 65536);
    TASK_CHECK(find_reason(r4, 0, PIVOT_STOP_UNRESOLVED_SYSTEM) != NULL);
    pivot_result_free(r4);
    return 0;
}

static int case_decode_and_bounds_stops(void)
{
    static const uint8_t truncated[] = { 0x48, 0x89 };
    ANALYZE_RES(r1, truncated, sizeof(truncated), 32, 65536);
    TASK_CHECK(find_reason(r1, 0, PIVOT_STOP_UNDECODABLE) != NULL);
    pivot_result_free(r1);

    static const uint8_t ext[] = { 0xeb, 0xfd };
    ANALYZE_RES(r2, ext, sizeof(ext), 32, 65536);
    TASK_CHECK(find_reason(r2, 0, PIVOT_STOP_EXTERNAL_TARGET) != NULL);
    pivot_result_free(r2);

    static const uint8_t only_nop[] = { 0x90 };
    ANALYZE_RES(r3, only_nop, sizeof(only_nop), 32, 65536);
    const pivot_path *p = find_reason(r3, 0, PIVOT_STOP_OUT_OF_BOUNDS);
    TASK_CHECK(p != NULL);
    TASK_CHECK(p->stop_offset == 1);
    pivot_result_free(r3);

    static const uint8_t retimm[] = { 0xc2, 0x10, 0x00 };
    ANALYZE_RES(r4, retimm, sizeof(retimm), 32, 65536);
    const pivot_path *p4 = find_ret(r4, 0);
    TASK_CHECK(p4 != NULL && p4->ret_imm16 == 0x10);
    TASK_CHECK(p4->rsp_after_offset == 24);
    pivot_result_free(r4);
    return 0;
}

/* ---- limits group ------------------------------------------------------ */

static int case_invalid_limits_and_inputs(void)
{
    static const uint8_t code[] = { 0xc3 };
    pivot_result *res = NULL;
    pivot_limits bad;

    bad = (pivot_limits){ 0, 64 };
    TASK_CHECK(pivot_analyze64(code, 1, 0x1000, &bad, &res) ==
               PIVOT_ERR_LIMITS);
    bad = (pivot_limits){ 33, 64 };
    TASK_CHECK(pivot_analyze64(code, 1, 0x1000, &bad, &res) ==
               PIVOT_ERR_LIMITS);
    bad = (pivot_limits){ 4, 0 };
    TASK_CHECK(pivot_analyze64(code, 1, 0x1000, &bad, &res) ==
               PIVOT_ERR_LIMITS);
    bad = (pivot_limits){ 4, 65537 };
    TASK_CHECK(pivot_analyze64(code, 1, 0x1000, &bad, &res) ==
               PIVOT_ERR_LIMITS);

    pivot_limits ok = { 4, 64 };
    TASK_CHECK(pivot_analyze64(NULL, 1, 0x1000, &ok, &res) ==
               PIVOT_ERR_NULL_POINTER);
    TASK_CHECK(pivot_analyze64(code, 1, 0x1000, NULL, &res) ==
               PIVOT_ERR_NULL_POINTER);
    TASK_CHECK(pivot_analyze64(code, 0, 0x1000, &ok, &res) ==
               PIVOT_ERR_LENGTH);
    TASK_CHECK(pivot_analyze64(code, 1, UINT64_MAX, &ok, &res) ==
               PIVOT_ERR_ADDRESS_OVERFLOW);
    TASK_CHECK(pivot_analyze64(code, 1, 0x1000, &ok, NULL) ==
               PIVOT_ERR_NULL_POINTER);
    pivot_result_free(NULL);
    return 0;
}

/* Instruction cap: NOP with a successor is cut; RET exactly at the cap runs. */
static int case_instruction_cap(void)
{
    static const uint8_t code[] = { 0x90, 0x90, 0xc3 };

    ANALYZE_RES(r1, code, sizeof(code), 1, 65536);
    const pivot_path *cut = find_reason(r1, 0,
                                        PIVOT_STOP_LIMIT_INSTRUCTIONS);
    TASK_CHECK(cut != NULL);
    TASK_CHECK(find_ret(r1, 0) == NULL);
    pivot_result_free(r1);

    ANALYZE_RES(r2, code, sizeof(code), 2, 65536);
    TASK_CHECK(find_reason(r2, 0, PIVOT_STOP_LIMIT_INSTRUCTIONS) != NULL);
    TASK_CHECK(find_ret(r2, 0) == NULL);
    pivot_result_free(r2);

    ANALYZE_RES(r3, code, sizeof(code), 3, 65536);
    const pivot_path *done = find_ret(r3, 0);
    TASK_CHECK(done != NULL);
    TASK_CHECK(done->instruction_count == 3);
    pivot_result_free(r3);

    static const uint8_t just_ret[] = { 0xc3 };
    ANALYZE_RES(r4, just_ret, 1, 1, 65536);
    TASK_CHECK(find_ret(r4, 0) != NULL);
    pivot_result_free(r4);
    return 0;
}

/* In-buffer conditional loop exercises both cumulative caps. */
static int case_state_and_loop_caps(void)
{
    static const uint8_t code[] = { 0x74, 0xfe, 0xc3 }; /* jz 0; ret */

    /* DFS explores the taken self-loop first, so it consumes the state
     * budget; every further edge (including the root fallthrough) becomes
     * an explicit LIMIT_STATES terminal instead of being silently dropped. */
    ANALYZE_RES(r1, code, sizeof(code), 32, 2);
    TASK_CHECK(find_reason(r1, 0, PIVOT_STOP_LIMIT_STATES) != NULL);
    int limited = 0, saw_fallthrough_edge = 0;
    for (size_t i = 0; i < r1->path_count; i++) {
        const pivot_path *p = &r1->paths[i];
        if (p->entry_offset != 0) continue;
        if (p->stop_reason == PIVOT_STOP_LIMIT_STATES) {
            limited++;
            for (uint16_t b = 0; b < p->branch_count; b++)
                if (p->branches[b].choice == PIVOT_CHOICE_FALLTHROUGH)
                    saw_fallthrough_edge = 1;
        }
    }
    TASK_CHECK(limited >= 2);
    TASK_CHECK(saw_fallthrough_edge);
    pivot_result_free(r1);

    /* A generous state budget lets the fallthrough RET survive while the
     * looping taken edge still hits the per-path instruction cap. */
    ANALYZE_RES(r2, code, sizeof(code), 2, 65536);
    const pivot_path *cap = find_reason(r2, 0,
                                        PIVOT_STOP_LIMIT_INSTRUCTIONS);
    TASK_CHECK(cap != NULL);
    TASK_CHECK(find_ret(r2, 0) != NULL);
    pivot_result_free(r2);
    return 0;
}

/* Each byte entry gets a fresh budget; work counters restart at one. */
static int case_fresh_budget_per_entry(void)
{
    static const uint8_t code[] = { 0xc3, 0xc3 };
    ANALYZE_RES(res, code, sizeof(code), 32, 65536);
    const pivot_path *p0 = find_entry(res, 0);
    const pivot_path *p1 = find_entry(res, 1);
    TASK_CHECK(p0 != NULL && p1 != NULL);
    TASK_CHECK(p0->states_used == 1 && p1->states_used == 1);
    TASK_CHECK(p0->states_remaining == 65535);
    pivot_result_free(res);
    return 0;
}

/* The result owns its evidence; releasing the input keeps paths readable. */
static int case_result_owns_data(void)
{
    static const uint8_t seed[] = { 0x48, 0x89, 0xc4, 0xc3 };
    uint8_t *copy = (uint8_t *)malloc(sizeof(seed));
    TASK_CHECK(copy != NULL);
    memcpy(copy, seed, sizeof(seed));
    pivot_result *res = NULL;
    pivot_limits lim = { 32, 65536 };
    TASK_CHECK(pivot_analyze64(copy, sizeof(seed), 0x1000, &lim, &res) ==
               PIVOT_OK);
    free(copy);
    const pivot_path *p = find_ret(res, 0);
    TASK_CHECK(p != NULL);
    TASK_CHECK(p->target_classification == PIVOT_CLASS_CONTROLLED);
    TASK_CHECK(p->instruction_offsets[1] == 3);
    pivot_result_free(res);
    return 0;
}

/* ---- registration ------------------------------------------------------ */

const struct task_case task_cases[] = {
    { "pointers", "direct_pivot", case_direct_pivot },
    { "pointers", "saved_pointer_roundtrip", case_saved_pointer_roundtrip },
    { "pointers", "saved_pointer_bytes_opaque", case_saved_pointer_bytes_opaque },
    { "pointers", "lea_affine", case_lea_affine },
    { "pointers", "add_pointer", case_add_pointer },
    { "pointers", "opaque_arithmetic", case_opaque_arithmetic },
    { "pointers", "push_rsp_ordering", case_push_rsp_ordering },
    { "pointers", "leave_pivot", case_leave_pivot },
    { "pointers", "region_top_after_rsp", case_region_top_after_rsp },
    { "pointers", "region_overflow_deref", case_region_overflow_deref },
    { "pointers", "sib_no_index_roundtrip", case_sib_no_index_roundtrip },

    { "overwrites", "word_store_fixture", case_word_store_fixture },
    { "overwrites", "word_register_preserves_upper",
      case_word_register_preserves_upper },
    { "overwrites", "dword_zero_extends", case_dword_zero_extends },
    { "overwrites", "word_store_66_rex", case_word_store_66_rex },
    { "overwrites", "byte_store_constrained", case_byte_store_constrained },
    { "overwrites", "low_byte_register_write", case_low_byte_register_write },

    { "paths", "jump_skips_fake_ret", case_jump_skips_fake_ret },
    { "paths", "conditional_fork", case_conditional_fork },
    { "paths", "branch_merge_distinct_state",
      case_branch_merge_distinct_state },
    { "paths", "unresolved_edges", case_unresolved_edges },
    { "paths", "decode_and_bounds_stops", case_decode_and_bounds_stops },

    { "limits", "invalid_limits_and_inputs", case_invalid_limits_and_inputs },
    { "limits", "instruction_cap", case_instruction_cap },
    { "limits", "state_and_loop_caps", case_state_and_loop_caps },
    { "limits", "fresh_budget_per_entry", case_fresh_budget_per_entry },
    { "limits", "result_owns_data", case_result_owns_data },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
