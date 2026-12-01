/*
 * tests/rtm_cases.c -- task_support/check.h registered cases for the RTM
 * static analyzer and the x86-64 RTM decoder additions.
 *
 * Every expected offset, register value and snapshot literal below was
 * derived independently from the instruction encodings (and cross-checked
 * with an independent x86-64 assembler/disassembler); nothing is read back
 * from the implementation under test to produce the expectations.
 *
 * Groups: decode / rollback / visibility / limits (consumed by
 * task_support/driver.c).
 */
#include "task_support/check.h"
#include "libudis86/rtm.h"
#include <udis86.h>

#include <string.h>

/* -------------------------------------------------------------------------
 * Helpers (pure lookup; assertions stay in the case functions so that
 * TASK_CHECK's early return exits the registering case).
 * ------------------------------------------------------------------------- */
static int analyze_bytes(const uint8_t *code, size_t n, uint64_t base,
                          struct ud_rtm_cell *cells, size_t nc,
                          const uint64_t gpr[16], unsigned max_depth,
                          size_t max_states, struct ud_rtm_report **out)
{
    struct ud_rtm_input in;
    memset(&in, 0, sizeof(in));
    in.code = code;
    in.size = n;
    in.entry = 0;
    in.base = base;
    in.cells = cells;
    in.cell_count = nc;
    in.max_depth = max_depth;
    in.max_states = max_states;
    if (gpr != NULL) {
        memcpy(in.gpr, gpr, sizeof(in.gpr));
    }
    return ud_rtm_analyze(&in, out);
}

static const struct ud_rtm_terminal *term_find(const struct ud_rtm_report *r,
                                                size_t pc, uint64_t rax)
{
    size_t i;
    for (i = 0; i < r->terminal_count; ++i) {
        if (r->terminals[i].pc == pc && r->terminals[i].gpr[0] == rax) {
            return &r->terminals[i];
        }
    }
    return NULL;
}

static size_t diag_count(const struct ud_rtm_report *r,
                         enum ud_rtm_reason reason)
{
    size_t i, n = 0;
    for (i = 0; i < r->diagnostic_count; ++i) {
        if (r->diagnostics[i].reason == reason) {
            ++n;
        }
    }
    return n;
}

static const struct ud_rtm_diagnostic *diag_find(const struct ud_rtm_report *r,
                                                 size_t pc,
                                                 enum ud_rtm_reason reason)
{
    size_t i;
    for (i = 0; i < r->diagnostic_count; ++i) {
        if (r->diagnostics[i].pc == pc && r->diagnostics[i].reason == reason) {
            return &r->diagnostics[i];
        }
    }
    return NULL;
}

static const struct ud_rtm_event *event_find(const struct ud_rtm_report *r,
                                             size_t pc,
                                             enum ud_rtm_event_kind kind)
{
    size_t i;
    for (i = 0; i < r->event_count; ++i) {
        if (r->events[i].pc == pc && r->events[i].kind == kind) {
            return &r->events[i];
        }
    }
    return NULL;
}

static int trace_eq(const size_t *got, size_t got_n,
                    const size_t *exp, size_t exp_n)
{
    return got_n == exp_n &&
           (exp_n == 0 || memcmp(got, exp, exp_n * sizeof(size_t)) == 0);
}

/* =========================================================================
 * GROUP decode -- RTM decoding through ud_disassemble / operands / syntax,
 * plus the RIP/segment boundary and the mixed RET@2 / UD2@3 fixture.
 * ========================================================================= */
static int test_decode_rtm_table(void)
{
    ud_t u;

    /* XBEGIN rel32: c7 f8 14 00 00 00 at base 0x1000.
     * length 6; next ip 0x1006; rel 0x14 -> target 0x101a (offset 0x1a). */
    {
        const uint8_t b[] = { 0xc7, 0xf8, 0x14, 0x00, 0x00, 0x00 };
        const struct ud_operand *o;
        ud_init(&u);
        ud_set_mode(&u, 64);
        ud_set_pc(&u, 0x1000);
        ud_set_input_buffer(&u, b, sizeof b);
        ud_set_syntax(&u, UD_SYN_INTEL);
        TASK_CHECK(ud_disassemble(&u) == 6);
        TASK_CHECK(ud_insn_mnemonic(&u) == UD_Ixbegin);
        TASK_CHECK(strcmp(ud_lookup_mnemonic(UD_Ixbegin), "xbegin") == 0);
        o = ud_insn_opr(&u, 0);
        TASK_CHECK(o != NULL);
        TASK_CHECK(o->type == UD_OP_JIMM && o->size == 32);
        TASK_CHECK(o->lval.udword == 0x14u);
        TASK_CHECK(ud_insn_opr(&u, 1) == NULL);
        TASK_CHECK(strstr(ud_insn_asm(&u), "xbegin") != NULL);
        TASK_CHECK(strstr(ud_insn_asm(&u), "0x101a") != NULL);
    }

    /* XBEGIN with negative rel32 in AT&T syntax:
     * c7 f8 f0 ff ff ff at pc 0x2000; rel = -16; target 0x2006-16 = 0x1ff6. */
    {
        const uint8_t b[] = { 0xc7, 0xf8, 0xf0, 0xff, 0xff, 0xff };
        const struct ud_operand *o;
        ud_init(&u);
        ud_set_mode(&u, 64);
        ud_set_pc(&u, 0x2000);
        ud_set_input_buffer(&u, b, sizeof b);
        ud_set_syntax(&u, UD_SYN_ATT);
        TASK_CHECK(ud_disassemble(&u) == 6);
        TASK_CHECK(ud_insn_mnemonic(&u) == UD_Ixbegin);
        o = ud_insn_opr(&u, 0);
        TASK_CHECK(o != NULL && o->type == UD_OP_JIMM);
        TASK_CHECK(o->lval.sdword == -16);
        TASK_CHECK(strstr(ud_insn_asm(&u), "xbegin") != NULL);
        TASK_CHECK(strstr(ud_insn_asm(&u), "0x1ff6") != NULL);
    }

    /* XEND: 0f 01 d5, length 3, no operands, both syntaxes. */
    {
        const uint8_t b[] = { 0x0f, 0x01, 0xd5 };
        ud_init(&u);
        ud_set_mode(&u, 64);
        ud_set_pc(&u, 0);
        ud_set_input_buffer(&u, b, sizeof b);
        ud_set_syntax(&u, UD_SYN_INTEL);
        TASK_CHECK(ud_disassemble(&u) == 3);
        TASK_CHECK(ud_insn_mnemonic(&u) == UD_Ixend);
        TASK_CHECK(strcmp(ud_lookup_mnemonic(UD_Ixend), "xend") == 0);
        TASK_CHECK(ud_insn_opr(&u, 0) == NULL);
        TASK_CHECK(strstr(ud_insn_asm(&u), "xend") != NULL);

        ud_init(&u);
        ud_set_mode(&u, 64);
        ud_set_pc(&u, 0);
        ud_set_input_buffer(&u, b, sizeof b);
        ud_set_syntax(&u, UD_SYN_ATT);
        TASK_CHECK(ud_disassemble(&u) == 3);
        TASK_CHECK(ud_insn_mnemonic(&u) == UD_Ixend);
        TASK_CHECK(strstr(ud_insn_asm(&u), "xend") != NULL);
    }

    /* XABORT imm8: c6 f8 2a, length 3, one 8-bit immediate. */
    {
        const uint8_t b[] = { 0xc6, 0xf8, 0x2a };
        const struct ud_operand *o;
        ud_init(&u);
        ud_set_mode(&u, 64);
        ud_set_pc(&u, 0x1000);
        ud_set_input_buffer(&u, b, sizeof b);
        ud_set_syntax(&u, UD_SYN_INTEL);
        TASK_CHECK(ud_disassemble(&u) == 3);
        TASK_CHECK(ud_insn_mnemonic(&u) == UD_Ixabort);
        TASK_CHECK(strcmp(ud_lookup_mnemonic(UD_Ixabort), "xabort") == 0);
        o = ud_insn_opr(&u, 0);
        TASK_CHECK(o != NULL && o->type == UD_OP_IMM && o->size == 8);
        TASK_CHECK(o->lval.ubyte == 0x2a);
        TASK_CHECK(strstr(ud_insn_asm(&u), "xabort") != NULL);
        TASK_CHECK(strstr(ud_insn_asm(&u), "0x2a") != NULL);

        ud_init(&u);
        ud_set_mode(&u, 64);
        ud_set_pc(&u, 0x1000);
        ud_set_input_buffer(&u, b, sizeof b);
        ud_set_syntax(&u, UD_SYN_ATT);
        TASK_CHECK(ud_disassemble(&u) == 3);
        TASK_CHECK(strstr(ud_insn_asm(&u), "xabort") != NULL);
        TASK_CHECK(strstr(ud_insn_asm(&u), "$0x2a") != NULL);
    }
    return 0;
}

static int test_decode_rip_prefixes_and_mixed(void)
{
    struct ud_rtm_report *r = NULL;
    struct ud_rtm_cell cell = { 0x3007ULL, 0x1122334455667788ULL };

    /* Unprefixed RIP-relative qword read:
     * 48 8b 05 00 20 00 00 c3 ; mov rax,[rip+0x2000]; ret @7.
     * next ip = 7; EA = 0x1000 + 7 + 0x2000 = 0x3007. */
    {
        const uint8_t c[] = { 0x48, 0x8b, 0x05, 0x00, 0x20, 0x00, 0x00, 0xc3 };
        TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 4, 64, &r) == 0);
        TASK_CHECK(r != NULL);
        TASK_CHECK(r->complete == 1);
        TASK_CHECK(r->diagnostic_count == 0);
        TASK_CHECK(r->terminal_count == 1);
        TASK_CHECK(r->terminals[0].pc == 7);
        TASK_CHECK(r->terminals[0].gpr[0] == 0x1122334455667788ULL);
        TASK_CHECK(r->terminals[0].memory[0] == 0x1122334455667788ULL);
        ud_rtm_free(r);
        r = NULL;
    }

    /* FS-prefixed same read: 64 48 8b 05 00 20 00 00 c3 -> UNSUPPORTED @0. */
    {
        const uint8_t c[] = { 0x64, 0x48, 0x8b, 0x05, 0x00, 0x20, 0x00, 0x00, 0xc3 };
        TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 4, 64, &r) == 0);
        TASK_CHECK(r != NULL && r->complete == 0);
        TASK_CHECK(r->terminal_count == 0);
        TASK_CHECK(r->diagnostic_count == 1);
        TASK_CHECK(diag_find(r, 0, UD_RTM_UNSUPPORTED) != NULL);
        ud_rtm_free(r);
        r = NULL;
    }

    /* GS-prefixed same read: 65 ... -> UNSUPPORTED @0. */
    {
        const uint8_t c[] = { 0x65, 0x48, 0x8b, 0x05, 0x00, 0x20, 0x00, 0x00, 0xc3 };
        TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 4, 64, &r) == 0);
        TASK_CHECK(r != NULL && r->complete == 0);
        TASK_CHECK(r->terminal_count == 0);
        TASK_CHECK(r->diagnostic_count == 1);
        TASK_CHECK(diag_find(r, 0, UD_RTM_UNSUPPORTED) != NULL);
        ud_rtm_free(r);
        r = NULL;
    }

    /* 74 01 C3 0F 0B : JZ +1 @0 (target 3); fall-through RET @2 is a
     * terminal; taken side decodes UD2 @3 and stops UNSUPPORTED there. */
    {
        const uint8_t c[] = { 0x74, 0x01, 0xc3, 0x0f, 0x0b };
        struct ud_rtm_cell mcell = { 0x2001ULL, 3ULL };
        TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &mcell, 1, NULL, 4, 64, &r) == 0);
        TASK_CHECK(r != NULL && r->complete == 0);
        TASK_CHECK(r->diagnostic_count == 1);
        TASK_CHECK(diag_find(r, 3, UD_RTM_UNSUPPORTED) != NULL);
        TASK_CHECK(r->terminal_count == 1);
        TASK_CHECK(r->terminals[0].pc == 2);
        TASK_CHECK(r->terminals[0].gpr[0] == 0);
        TASK_CHECK(r->terminals[0].memory[0] == 3);
        ud_rtm_free(r);
    }
    return 0;
}

static int test_decode_truncated_and_invalid(void)
{
    struct ud_rtm_report *r = NULL;
    struct ud_rtm_cell cell = { 0x2001ULL, 3ULL };

    /* Truncated RIP MOV: only 5 of the 7 bytes of
     * 48 8b 05 0a 00 00 00 are present. */
    {
        const uint8_t c[] = { 0x48, 0x8b, 0x05, 0x0a, 0x00 };
        TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 4, 64, &r) == 0);
        TASK_CHECK(r != NULL && r->complete == 0);
        TASK_CHECK(r->terminal_count == 0);
        TASK_CHECK(r->diagnostic_count == 1);
        TASK_CHECK(diag_find(r, 0, UD_RTM_DECODE) != NULL);
        ud_rtm_free(r);
        r = NULL;
    }

    /* Undefined opcode pair 0F 0A routes to the invalid entry. */
    {
        const uint8_t c[] = { 0x0f, 0x0a, 0xc3 };
        TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 4, 64, &r) == 0);
        TASK_CHECK(r != NULL && r->complete == 0);
        TASK_CHECK(r->diagnostic_count == 1);
        TASK_CHECK(diag_find(r, 0, UD_RTM_DECODE) != NULL);
        ud_rtm_free(r);
    }
    return 0;
}

static int test_decode_api_validation(void)
{
    struct ud_rtm_report *r = NULL;
    struct ud_rtm_input in;
    struct ud_rtm_cell cell = { 0x2001ULL, 3ULL };
    const uint8_t code[] = { 0x90, 0xc3 };

    /* NULL out is a hard error. */
    TASK_CHECK(ud_rtm_analyze(NULL, NULL) != 0);

    /* NULL input / code leave *out NULL and return nonzero. */
    TASK_CHECK(ud_rtm_analyze(NULL, &r) != 0);
    TASK_CHECK(r == NULL);

    memset(&in, 0, sizeof in);
    in.code = code;
    in.size = sizeof code;
    in.base = 0x1000;
    in.cells = &cell;
    in.cell_count = 1;
    in.max_states = 64;
    in.max_depth = 4;

    in.cell_count = 17; /* beyond the fixed [16] result arrays */
    TASK_CHECK(ud_rtm_analyze(&in, &r) != 0);
    TASK_CHECK(r == NULL);
    in.cell_count = 1;

    in.max_states = 0;
    TASK_CHECK(ud_rtm_analyze(&in, &r) != 0);
    TASK_CHECK(r == NULL);
    in.max_states = 64;

    in.cells = NULL;
    TASK_CHECK(ud_rtm_analyze(&in, &r) != 0);
    TASK_CHECK(r == NULL);
    in.cells = &cell;

    /* A valid run still works after the rejected parameters. */
    TASK_CHECK(ud_rtm_analyze(&in, &r) == 0);
    TASK_CHECK(r != NULL && r->complete == 1);
    TASK_CHECK(r->terminal_count == 1 && r->terminals[0].pc == 1);
    ud_rtm_free(r);
    ud_rtm_free(NULL); /* Free(NULL) must be safe. */

    /* The input cell image is never mutated through the const pointer. */
    TASK_CHECK(cell.address == 0x2001 && cell.value == 3);
    return 0;
}

static int test_decode_ud_reuse(void)
{
    ud_t u;
    ud_init(&u);
    ud_set_mode(&u, 64);
    ud_set_syntax(&u, UD_SYN_INTEL);

    /* Reuse one ud_t across RTM, normal MOV, RET and UD2 buffers. */
    {
        const uint8_t rtm[] = { 0xc7, 0xf8, 0x00, 0x00, 0x00, 0x00 };
        ud_set_pc(&u, 0x1000);
        ud_set_input_buffer(&u, rtm, sizeof rtm);
        TASK_CHECK(ud_disassemble(&u) == 6);
        TASK_CHECK(ud_insn_mnemonic(&u) == UD_Ixbegin);
    }
    {
        const uint8_t mov[] = { 0x48, 0xb8, 0x78, 0x56, 0x34, 0x12,
                                0x00, 0x00, 0x00, 0x00 };
        ud_set_pc(&u, 0x1000);
        ud_set_input_buffer(&u, mov, sizeof mov);
        TASK_CHECK(ud_disassemble(&u) == 10);
        TASK_CHECK(ud_insn_mnemonic(&u) == UD_Imov);
        TASK_CHECK(ud_insn_opr(&u, 1)->lval.uqword == 0x12345678ULL);
    }
    {
        const uint8_t ret[] = { 0xc3 };
        ud_set_pc(&u, 0x100a);
        ud_set_input_buffer(&u, ret, sizeof ret);
        TASK_CHECK(ud_disassemble(&u) == 1);
        TASK_CHECK(ud_insn_mnemonic(&u) == UD_Iret);
    }
    {
        const uint8_t ud2[] = { 0x0f, 0x0b };
        ud_set_pc(&u, 0x100b);
        ud_set_input_buffer(&u, ud2, sizeof ud2);
        TASK_CHECK(ud_disassemble(&u) == 2);
        TASK_CHECK(ud_insn_mnemonic(&u) == UD_Iud2);
    }
    return 0;
}

/* =========================================================================
 * GROUP rollback -- explicit/nested aborts, checkpoint restoration and the
 * abort status encoding; reuse after a failed report.
 * ========================================================================= */
static int test_rollback_nested_restore_continue(void)
{
    /* Layout (decimal offsets):
     *  0  xbegin rel=0x11 -> fallback 6+17 = 23
     *  6  mov rcx,0x1111            (7 bytes) -> 13
     * 13  xbegin (inner)            (6)        -> 19
     * 19  xabort 7                  (3)        -> 22
     * 22  ret (unreachable dead byte)
     * 23  mov rdi,rbx               (3)        -> 26
     * 26  mov [rip+0x0fe0],rbx      (7)        -> 33 ; EA=0x1000+33+0x0fe0=0x2001
     * 33  ret
     */
    const uint8_t c[] = {
        0xc7, 0xf8, 0x11, 0x00, 0x00, 0x00,
        0x48, 0xc7, 0xc1, 0x11, 0x11, 0x00, 0x00,
        0xc7, 0xf8, 0x00, 0x00, 0x00, 0x00,
        0xc6, 0xf8, 0x07,
        0xc3,
        0x48, 0x89, 0xdf,
        0x48, 0x89, 0x1d, 0xe0, 0x0f, 0x00, 0x00,
        0xc3
    };
    struct ud_rtm_report *r = NULL;
    struct ud_rtm_cell cell = { 0x2001ULL, 0x12345678ULL };
    uint64_t gpr[16];
    const struct ud_rtm_terminal *tf, *ta;
    const struct ud_rtm_event *e;
    static const size_t ev_trace[] = { 0, 6, 13, 19 };
    static const size_t fork_trace[] = { 0, 23, 26, 33 };
    static const size_t abort_trace[] = { 0, 6, 13, 19, 23, 26, 33 };

    memset(gpr, 0, sizeof gpr);
    gpr[1] = 0xBBBB; /* RCX checkpoint marker */
    gpr[3] = 0xCCCC; /* RBX restored after the nested abort */

    TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, gpr, 8, 64, &r) == 0);
    TASK_CHECK(r != NULL);
    TASK_CHECK(r->complete == 1);
    TASK_CHECK(r->diagnostic_count == 0);
    TASK_CHECK(r->terminal_count == 2);
    TASK_CHECK(r->event_count == 1);

    e = &r->events[0];
    TASK_CHECK(e->pc == 19);
    TASK_CHECK(e->kind == UD_RTM_ABORT);
    TASK_CHECK(e->depth == 2); /* outer + inner */
    TASK_CHECK(e->committed_before[0] == 0x12345678ULL);
    TASK_CHECK(e->tentative_before[0] == 0x12345678ULL); /* only GPR was staged */
    TASK_CHECK(e->committed_after[0] == 0x12345678ULL);
    TASK_CHECK(trace_eq(e->trace, e->trace_count, ev_trace, 4));

    tf = term_find(r, 33, 0); /* immediate fallback, RAX zero */
    TASK_CHECK(tf != NULL);
    TASK_CHECK(tf->gpr[1] == 0xBBBB);
    TASK_CHECK(tf->gpr[3] == 0xCCCC);
    TASK_CHECK(tf->gpr[7] == 0xCCCC); /* RDI = restored RBX */
    TASK_CHECK(tf->memory[0] == 0xCCCC); /* ordinary store at fallback */
    TASK_CHECK(trace_eq(tf->trace, tf->trace_count, fork_trace, 4));

    /* status for imm 7 at depth 2: (7<<24)|1|32 = 0x07000021 */
    TASK_CHECK(((0x7u << 24) | 1u | 0x20u) == 0x07000021u);
    ta = term_find(r, 33, 0x07000021ULL);
    TASK_CHECK(ta != NULL);
    TASK_CHECK(ta->gpr[0] == 0x07000021ULL);
    TASK_CHECK(ta->gpr[1] == 0xBBBB); /* RCX restored, undoing mov rcx,0x1111 */
    TASK_CHECK(ta->gpr[3] == 0xCCCC);
    TASK_CHECK(ta->gpr[7] == 0xCCCC);
    TASK_CHECK(ta->memory[0] == 0xCCCC); /* write continued from restored RBX */
    TASK_CHECK(trace_eq(ta->trace, ta->trace_count, abort_trace, 7));

    TASK_CHECK(cell.value == 0x12345678ULL); /* input untouched */
    ud_rtm_free(r);
    return 0;
}

static int test_rollback_snapshots_status(void)
{
    /* base 0x4000, cell {0x4200, 0xDEADBEEF};
     *  0 xbegin rel=14 -> fallback 20
     *  6 mov [rip+0x01ef],0x42 (11) -> 17 ; EA=0x4000+17+0x01ef=0x4200
     * 17 xabort 0x55 (3) -> 20
     * 20 mov rbx,rax (3) -> 23
     * 23 ret
     */
    const uint8_t c[] = {
        0xc7, 0xf8, 0x0e, 0x00, 0x00, 0x00,
        0x48, 0xc7, 0x05, 0xef, 0x01, 0x00, 0x00,
        0x42, 0x00, 0x00, 0x00,
        0xc6, 0xf8, 0x55,
        0x48, 0x89, 0xc3,
        0xc3
    };
    struct ud_rtm_report *r = NULL;
    struct ud_rtm_cell cell = { 0x4200ULL, 0xDEADBEEFULL };
    const struct ud_rtm_terminal *tf, *ta;
    const struct ud_rtm_event *e;
    static const size_t ev_trace[] = { 0, 6, 17 };
    static const size_t fork_trace[] = { 0, 20, 23 };
    static const size_t abort_trace[] = { 0, 6, 17, 20, 23 };

    TASK_CHECK(analyze_bytes(c, sizeof c, 0x4000, &cell, 1, NULL, 8, 64, &r) == 0);
    TASK_CHECK(r != NULL && r->complete == 1);
    TASK_CHECK(r->diagnostic_count == 0);
    TASK_CHECK(r->terminal_count == 2);
    TASK_CHECK(r->event_count == 1);

    e = &r->events[0];
    TASK_CHECK(e->pc == 17 && e->kind == UD_RTM_ABORT && e->depth == 1);
    TASK_CHECK(e->committed_before[0] == 0xDEADBEEFULL);
    TASK_CHECK(e->tentative_before[0] == 0x42ULL);
    TASK_CHECK(e->committed_after[0] == 0xDEADBEEFULL);
    TASK_CHECK(trace_eq(e->trace, e->trace_count, ev_trace, 3));

    tf = term_find(r, 23, 0);
    TASK_CHECK(tf != NULL);
    TASK_CHECK(tf->gpr[3] == 0); /* mov rbx,rax with RAX=0 */
    TASK_CHECK(tf->memory[0] == 0xDEADBEEFULL);
    TASK_CHECK(trace_eq(tf->trace, tf->trace_count, fork_trace, 3));

    /* depth 1: status = (0x55<<24)|1 = 0x55000001, zero extended. */
    TASK_CHECK(((0x55u << 24) | 1u) == 0x55000001u);
    ta = term_find(r, 23, 0x55000001ULL);
    TASK_CHECK(ta != NULL);
    TASK_CHECK(ta->gpr[3] == 0x55000001ULL); /* mov rbx,rax */
    TASK_CHECK(ta->memory[0] == 0xDEADBEEFULL); /* staged 0x42 rolled back */
    TASK_CHECK(trace_eq(ta->trace, ta->trace_count, abort_trace, 5));

    ud_rtm_free(r);
    return 0;
}

static int test_rollback_xabort_outside_noop(void)
{
    /* c6 f8 55 c3 : XABORT outside any transaction continues to RET @3. */
    const uint8_t c[] = { 0xc6, 0xf8, 0x55, 0xc3 };
    struct ud_rtm_report *r = NULL;
    struct ud_rtm_cell cell = { 0x2001ULL, 3ULL };
    const struct ud_rtm_terminal *t;
    static const size_t tr[] = { 0, 3 };

    TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 8, 64, &r) == 0);
    TASK_CHECK(r != NULL && r->complete == 1);
    TASK_CHECK(r->diagnostic_count == 0 && r->event_count == 0);
    TASK_CHECK(r->terminal_count == 1);
    t = &r->terminals[0];
    TASK_CHECK(t->pc == 3 && t->gpr[0] == 0 && t->memory[0] == 3);
    TASK_CHECK(trace_eq(t->trace, t->trace_count, tr, 2));
    ud_rtm_free(r);
    return 0;
}

static int test_rollback_reuse_after_failure(void)
{
    struct ud_rtm_report *r = NULL;
    struct ud_rtm_cell fs_cell = { 0x3007ULL, 1ULL };
    struct ud_rtm_cell ok_cell = { 0x2001ULL, 3ULL };

    /* A failing (FS override) analysis ... */
    {
        const uint8_t fs[] = { 0x64, 0x48, 0x8b, 0x05, 0x00, 0x20,
                               0x00, 0x00, 0xc3 };
        TASK_CHECK(analyze_bytes(fs, sizeof fs, 0x1000, &fs_cell, 1,
                                 NULL, 4, 64, &r) == 0);
        TASK_CHECK(r != NULL && r->complete == 0);
        TASK_CHECK(diag_find(r, 0, UD_RTM_UNSUPPORTED) != NULL);
        ud_rtm_free(r);
        r = NULL;
    }
    /* ... must not poison the next analysis on the same library. */
    {
        const uint8_t demo[] = { 0x90, 0xc3 };
        TASK_CHECK(analyze_bytes(demo, sizeof demo, 0x1000, &ok_cell, 1,
                                 NULL, 8, 4096, &r) == 0);
        TASK_CHECK(r != NULL && r->complete == 1);
        TASK_CHECK(r->diagnostic_count == 0 && r->terminal_count == 1);
        TASK_CHECK(r->terminals[0].pc == 1);
        TASK_CHECK(r->terminals[0].gpr[0] == 0);
        TASK_CHECK(r->terminals[0].memory[0] == 3);
        ud_rtm_free(r);
    }
    return 0;
}

/* =========================================================================
 * GROUP visibility -- commit vs rollback visibility, nested XEND, staged
 * overwrite/read ordering and checkpoint-preserving path association.
 * ========================================================================= */
static int test_visibility_outer_commit(void)
{
    /*  0 xbegin rel=0x15 -> fallback 27 (the final RET)
     *  6 mov [rip+0x0ff0],7 (11) -> 17 ; EA=0x1000+17+0xff0=0x2001
     * 17 xend -> 20 (COMMIT)
     * 20 mov rax,[rip+0x0fe6] (7) -> 27 ; EA=0x1000+27+0xfe6=0x2001
     * 27 ret
     */
    const uint8_t c[] = {
        0xc7, 0xf8, 0x15, 0x00, 0x00, 0x00,
        0x48, 0xc7, 0x05, 0xf0, 0x0f, 0x00, 0x00,
        0x07, 0x00, 0x00, 0x00,
        0x0f, 0x01, 0xd5,
        0x48, 0x8b, 0x05, 0xe6, 0x0f, 0x00, 0x00,
        0xc3
    };
    struct ud_rtm_report *r = NULL;
    struct ud_rtm_cell cell = { 0x2001ULL, 100ULL };
    const struct ud_rtm_terminal *tf, *tc;
    const struct ud_rtm_event *e;
    static const size_t ev_trace[] = { 0, 6, 17 };
    static const size_t fork_trace[] = { 0, 27 };
    static const size_t commit_trace[] = { 0, 6, 17, 20, 27 };

    TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 8, 64, &r) == 0);
    TASK_CHECK(r != NULL && r->complete == 1);
    TASK_CHECK(r->diagnostic_count == 0);
    TASK_CHECK(r->terminal_count == 2);
    TASK_CHECK(r->event_count == 1);

    e = &r->events[0];
    TASK_CHECK(e->pc == 17 && e->kind == UD_RTM_COMMIT && e->depth == 1);
    TASK_CHECK(e->committed_before[0] == 100ULL);
    TASK_CHECK(e->tentative_before[0] == 7ULL);
    TASK_CHECK(e->committed_after[0] == 7ULL);
    TASK_CHECK(trace_eq(e->trace, e->trace_count, ev_trace, 3));

    tf = term_find(r, 27, 0); /* immediate fork never ran the store */
    TASK_CHECK(tf != NULL && tf->memory[0] == 100ULL);
    TASK_CHECK(trace_eq(tf->trace, tf->trace_count, fork_trace, 2));

    tc = term_find(r, 27, 7); /* success path read committed 7 after XEND */
    TASK_CHECK(tc != NULL);
    TASK_CHECK(tc->gpr[0] == 7 && tc->memory[0] == 7);
    TASK_CHECK(trace_eq(tc->trace, tc->trace_count, commit_trace, 5));

    ud_rtm_free(r);
    return 0;
}

static int test_visibility_inner_end_no_commit(void)
{
    /*  0 outer xbegin rel=0x29 -> fallback 47 (final RET)
     *  6 store 11 @[rip+0x0ff0] (11) -> 17
     * 17 inner xbegin (6) -> 23
     * 23 store 22 @[rip+0x0fdf] (11) -> 34 ; EA=0x1000+34+0xfdf=0x2001
     * 34 inner xend (3) -> 37   (depth 2->1, NO commit/event)
     * 37 mov rax,[rip+0x0fd5] (7) -> 44 ; EA=0x1000+44+0xfd5=0x2001
     * 44 outer xend (3) -> 47   (COMMIT)
     * 47 ret
     */
    const uint8_t c[] = {
        0xc7, 0xf8, 0x29, 0x00, 0x00, 0x00,
        0x48, 0xc7, 0x05, 0xf0, 0x0f, 0x00, 0x00,
        0x0b, 0x00, 0x00, 0x00,
        0xc7, 0xf8, 0x00, 0x00, 0x00, 0x00,
        0x48, 0xc7, 0x05, 0xdf, 0x0f, 0x00, 0x00,
        0x16, 0x00, 0x00, 0x00,
        0x0f, 0x01, 0xd5,
        0x48, 0x8b, 0x05, 0xd5, 0x0f, 0x00, 0x00,
        0x0f, 0x01, 0xd5,
        0xc3
    };
    struct ud_rtm_report *r = NULL;
    struct ud_rtm_cell cell = { 0x2001ULL, 1ULL };
    const struct ud_rtm_terminal *tf, *ts;
    const struct ud_rtm_event *e;
    static const size_t ev_trace[] = { 0, 6, 17, 23, 34, 37, 44 };
    static const size_t fork_trace[] = { 0, 47 };
    static const size_t success_trace[] = { 0, 6, 17, 23, 34, 37, 44, 47 };

    TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 8, 64, &r) == 0);
    TASK_CHECK(r != NULL && r->complete == 1);
    TASK_CHECK(r->diagnostic_count == 0);
    TASK_CHECK(r->terminal_count == 2);
    TASK_CHECK(r->event_count == 1); /* only the outermost XEND commits */
    TASK_CHECK(event_find(r, 34, UD_RTM_COMMIT) == NULL); /* inner XEND silent */

    e = &r->events[0];
    TASK_CHECK(e->pc == 44 && e->kind == UD_RTM_COMMIT && e->depth == 1);
    TASK_CHECK(e->committed_before[0] == 1ULL);
    TASK_CHECK(e->tentative_before[0] == 0x16ULL); /* last staged value 22 */
    TASK_CHECK(e->committed_after[0] == 0x16ULL);
    TASK_CHECK(trace_eq(e->trace, e->trace_count, ev_trace, 7));

    tf = term_find(r, 47, 0);
    TASK_CHECK(tf != NULL && tf->memory[0] == 1ULL);
    TASK_CHECK(trace_eq(tf->trace, tf->trace_count, fork_trace, 2));

    ts = term_find(r, 47, 0x16);
    TASK_CHECK(ts != NULL);
    TASK_CHECK(ts->gpr[0] == 0x16 && ts->memory[0] == 0x16);
    TASK_CHECK(trace_eq(ts->trace, ts->trace_count, success_trace, 8));

    ud_rtm_free(r);
    return 0;
}

static int test_visibility_staged_overwrite_read(void)
{
    /*  0 xbegin rel=0x2e -> fallback 52 (RET)
     *  6 store 0x11 @[rip+0x0ff0] (11) -> 17
     * 17 mov rax,[rip+0x0fe9] (7) -> 24 ; sees staged 0x11
     * 24 store 0x22 @[rip+0x0fde] (11) -> 35
     * 35 mov rcx,[rip+0x0fd7] (7) -> 42 ; sees overwritten staged 0x22
     * 42 xend (3) -> 45 (COMMIT)
     * 45 mov rdx,[rip+0x0fcd] (7) -> 52 ; sees committed 0x22
     * 52 ret
     */
    const uint8_t c[] = {
        0xc7, 0xf8, 0x2e, 0x00, 0x00, 0x00,
        0x48, 0xc7, 0x05, 0xf0, 0x0f, 0x00, 0x00,
        0x11, 0x00, 0x00, 0x00,
        0x48, 0x8b, 0x05, 0xe9, 0x0f, 0x00, 0x00,
        0x48, 0xc7, 0x05, 0xde, 0x0f, 0x00, 0x00,
        0x22, 0x00, 0x00, 0x00,
        0x48, 0x8b, 0x0d, 0xd7, 0x0f, 0x00, 0x00,
        0x0f, 0x01, 0xd5,
        0x48, 0x8b, 0x15, 0xcd, 0x0f, 0x00, 0x00,
        0xc3
    };
    struct ud_rtm_report *r = NULL;
    struct ud_rtm_cell cell = { 0x2001ULL, 0x77ULL };
    const struct ud_rtm_terminal *tf, *ts;
    const struct ud_rtm_event *e;
    static const size_t ev_trace[] = { 0, 6, 17, 24, 35, 42 };
    static const size_t fork_trace[] = { 0, 52 };
    static const size_t success_trace[] = { 0, 6, 17, 24, 35, 42, 45, 52 };

    TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 8, 64, &r) == 0);
    TASK_CHECK(r != NULL && r->complete == 1);
    TASK_CHECK(r->diagnostic_count == 0);
    TASK_CHECK(r->terminal_count == 2);
    TASK_CHECK(r->event_count == 1);

    e = &r->events[0];
    TASK_CHECK(e->pc == 42 && e->kind == UD_RTM_COMMIT);
    TASK_CHECK(e->committed_before[0] == 0x77ULL);
    TASK_CHECK(e->tentative_before[0] == 0x22ULL);
    TASK_CHECK(e->committed_after[0] == 0x22ULL);
    TASK_CHECK(trace_eq(e->trace, e->trace_count, ev_trace, 6));

    tf = term_find(r, 52, 0);
    TASK_CHECK(tf != NULL && tf->memory[0] == 0x77ULL);
    TASK_CHECK(trace_eq(tf->trace, tf->trace_count, fork_trace, 2));

    ts = term_find(r, 52, 0x11); /* RAX holds the first staged read */
    TASK_CHECK(ts != NULL);
    TASK_CHECK(ts->gpr[0] == 0x11ULL);
    TASK_CHECK(ts->gpr[1] == 0x22ULL); /* RCX read after the overwrite */
    TASK_CHECK(ts->gpr[2] == 0x22ULL); /* RDX read after outer commit */
    TASK_CHECK(ts->memory[0] == 0x22ULL);
    TASK_CHECK(trace_eq(ts->trace, ts->trace_count, success_trace, 8));

    ud_rtm_free(r);
    return 0;
}

static int test_visibility_same_pc_checkpoints(void)
{
    /* Entry JZ @0 rel=0x10 -> taken B @18; fall-through A @2.
     * A: mov rbx,0x1111 @2 (7) ; xbegin A @9 rel=0x13 -> tail T @34
     *    ; xabort 0x11 @15
     * B: mov rbx,0x2222 @18 (7) ; xbegin B @25 rel=0x03 -> T @34
     *    ; xabort 0x22 @31
     * T @34: mov rdi,rbx (3) ; ret @37.
     * Four paths reach the SAME ret pc 37 but carry two distinct
     * checkpoints (RBX 0x1111 vs 0x2222); their state must never be unioned.
     */
    const uint8_t c[] = {
        0x74, 0x10,
        0x48, 0xc7, 0xc3, 0x11, 0x11, 0x00, 0x00,
        0xc7, 0xf8, 0x13, 0x00, 0x00, 0x00,
        0xc6, 0xf8, 0x11,
        0x48, 0xc7, 0xc3, 0x22, 0x22, 0x00, 0x00,
        0xc7, 0xf8, 0x03, 0x00, 0x00, 0x00,
        0xc6, 0xf8, 0x22,
        0x48, 0x89, 0xdf,
        0xc3
    };
    struct ud_rtm_report *r = NULL;
    const struct ud_rtm_terminal *t;
    const struct ud_rtm_event *ea, *eb;
    static const size_t tf_a[] = { 0, 2, 9, 34, 37 };
    static const size_t tf_b[] = { 0, 18, 25, 34, 37 };
    static const size_t ta_a[] = { 0, 2, 9, 15, 34, 37 };
    static const size_t ta_b[] = { 0, 18, 25, 31, 34, 37 };
    static const size_t ev_a[] = { 0, 2, 9, 15 };
    static const size_t ev_b[] = { 0, 18, 25, 31 };

    TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, NULL, 0, NULL, 8, 256, &r) == 0);
    TASK_CHECK(r != NULL && r->complete == 1);
    TASK_CHECK(r->diagnostic_count == 0);
    TASK_CHECK(r->terminal_count == 4);
    TASK_CHECK(r->event_count == 2);

    /* Every terminal lands on the shared RET offset 37. */
    {
        size_t i;
        for (i = 0; i < r->terminal_count; ++i) {
            TASK_CHECK(r->terminals[i].pc == 37);
        }
    }

    t = term_find(r, 37, 0); /* A immediate fork (first RAX=0 terminal) */
    TASK_CHECK(t != NULL);
    TASK_CHECK(t->gpr[3] == 0x1111ULL && t->gpr[7] == 0x1111ULL);
    TASK_CHECK(trace_eq(t->trace, t->trace_count, tf_a, 5));

    /* B immediate fork shares pc 37 and RAX=0 but carries B's checkpoint;
     * locate it by its distinct RBX marker. */
    {
        const struct ud_rtm_terminal *tb = NULL;
        size_t i;
        for (i = 0; i < r->terminal_count; ++i) {
            if (r->terminals[i].pc == 37 && r->terminals[i].gpr[0] == 0 &&
                r->terminals[i].gpr[3] == 0x2222ULL) {
                tb = &r->terminals[i];
            }
        }
        TASK_CHECK(tb != NULL);
        TASK_CHECK(tb->gpr[7] == 0x2222ULL);
        TASK_CHECK(trace_eq(tb->trace, tb->trace_count, tf_b, 5));
    }

    t = term_find(r, 37, 0x11000001ULL); /* A explicit abort status */
    TASK_CHECK(t != NULL);
    TASK_CHECK(t->gpr[3] == 0x1111ULL); /* A checkpoint, not B's 0x2222 */
    TASK_CHECK(t->gpr[7] == 0x1111ULL);
    TASK_CHECK(trace_eq(t->trace, t->trace_count, ta_a, 6));

    t = term_find(r, 37, 0x22000001ULL); /* B explicit abort status */
    TASK_CHECK(t != NULL);
    TASK_CHECK(t->gpr[3] == 0x2222ULL); /* B checkpoint, not A's 0x1111 */
    TASK_CHECK(t->gpr[7] == 0x2222ULL);
    TASK_CHECK(trace_eq(t->trace, t->trace_count, ta_b, 6));

    ea = event_find(r, 15, UD_RTM_ABORT);
    eb = event_find(r, 31, UD_RTM_ABORT);
    TASK_CHECK(ea != NULL && eb != NULL);
    TASK_CHECK(ea->depth == 1 && eb->depth == 1);
    TASK_CHECK(trace_eq(ea->trace, ea->trace_count, ev_a, 4));
    TASK_CHECK(trace_eq(eb->trace, eb->trace_count, ev_b, 4));

    ud_rtm_free(r);
    return 0;
}

static int test_visibility_immediates_and_ordinary(void)
{
    struct ud_rtm_report *r = NULL;
    struct ud_rtm_cell cell = { 0x2001ULL, 0ULL };

    /* Negative memory immediate is sign-extended from imm32:
     * 48 c7 05 f6 0f 00 00 ff ff ff ff ; store -1 @[0x2001] @0 (len11,next11)
     * 48 8b 05 ef 0f 00 00             ; load @11 (len7,next18)
     * c3                                ; ret @18
     */
    {
        const uint8_t c[] = {
            0x48, 0xc7, 0x05, 0xf6, 0x0f, 0x00, 0x00,
            0xff, 0xff, 0xff, 0xff,
            0x48, 0x8b, 0x05, 0xef, 0x0f, 0x00, 0x00,
            0xc3
        };
        const struct ud_rtm_terminal *t;
        static const size_t tr[] = { 0, 11, 18 };
        TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 8, 64, &r) == 0);
        TASK_CHECK(r != NULL && r->complete == 1);
        TASK_CHECK(r->terminal_count == 1);
        t = &r->terminals[0];
        TASK_CHECK(t->pc == 18);
        TASK_CHECK(t->gpr[0] == 0xffffffffffffffffULL);
        TASK_CHECK(t->memory[0] == 0xffffffffffffffffULL);
        TASK_CHECK(trace_eq(t->trace, t->trace_count, tr, 3));
        ud_rtm_free(r);
        r = NULL;
    }

    /* Ordinary (non-transactional) write is immediately visible:
     * 48 c7 05 f6 0f 00 00 5a 00 00 00 ; store 0x5a @0
     * 48 8b 05 ef 0f 00 00             ; load @11
     * c3 @18
     */
    {
        const uint8_t c[] = {
            0x48, 0xc7, 0x05, 0xf6, 0x0f, 0x00, 0x00,
            0x5a, 0x00, 0x00, 0x00,
            0x48, 0x8b, 0x05, 0xef, 0x0f, 0x00, 0x00,
            0xc3
        };
        const struct ud_rtm_terminal *t;
        static const size_t tr[] = { 0, 11, 18 };
        cell.value = 0;
        TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 8, 64, &r) == 0);
        TASK_CHECK(r != NULL && r->complete == 1);
        TASK_CHECK(r->terminal_count == 1);
        t = &r->terminals[0];
        TASK_CHECK(t->pc == 18 && t->gpr[0] == 0x5aULL && t->memory[0] == 0x5aULL);
        TASK_CHECK(trace_eq(t->trace, t->trace_count, tr, 3));
        ud_rtm_free(r);
        r = NULL;
    }

    /* 64-bit register immediate with sign-extended imm32:
     * 48 c7 c0 ff ff ff ff ; mov rax,-1 (7 bytes) ; c3 @7. */
    {
        const uint8_t c[] = { 0x48, 0xc7, 0xc0, 0xff, 0xff, 0xff, 0xff, 0xc3 };
        static const size_t tr[] = { 0, 7 };
        TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 8, 64, &r) == 0);
        TASK_CHECK(r != NULL && r->complete == 1);
        TASK_CHECK(r->terminal_count == 1);
        TASK_CHECK(r->terminals[0].pc == 7);
        TASK_CHECK(r->terminals[0].gpr[0] == 0xffffffffffffffffULL);
        TASK_CHECK(trace_eq(r->terminals[0].trace, r->terminals[0].trace_count, tr, 2));
        ud_rtm_free(r);
    }
    return 0;
}

/* =========================================================================
 * GROUP limits -- back-edge merging, state budget, depth budget and the
 * target/memory diagnostics that keep sibling paths alive.
 * ========================================================================= */
static int test_limits_backedge_merge(void)
{
    struct ud_rtm_report *r = NULL;
    struct ud_rtm_cell cell = { 0x2001ULL, 3ULL };

    /* mov rax,5 @0 (7); jz rel=-9 @7 (74 f7) -> target 9-9 = 0; ret @9.
     * The taken edge revisits pc0 with RAX=5 and converges on the already
     * explored pc7 state, so the loop merges and terminates. */
    {
        const uint8_t c[] = {
            0x48, 0xc7, 0xc0, 0x05, 0x00, 0x00, 0x00,
            0x74, 0xf7,
            0xc3
        };
        static const size_t tr[] = { 0, 7, 9 };
        TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 8, 64, &r) == 0);
        TASK_CHECK(r != NULL && r->complete == 1);
        TASK_CHECK(r->diagnostic_count == 0);
        TASK_CHECK(r->terminal_count == 1);
        TASK_CHECK(r->terminals[0].pc == 9);
        TASK_CHECK(r->terminals[0].gpr[0] == 5);
        TASK_CHECK(trace_eq(r->terminals[0].trace, r->terminals[0].trace_count, tr, 3));
        ud_rtm_free(r);
        r = NULL;
    }

    /* Tight self loop: 74 fe @0 -> target 2-2 = 0; fall-through ret @2.
     * The taken state is byte-identical to the root and merges immediately. */
    {
        const uint8_t c[] = { 0x74, 0xfe, 0xc3 };
        static const size_t tr[] = { 0, 2 };
        TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 8, 64, &r) == 0);
        TASK_CHECK(r != NULL && r->complete == 1);
        TASK_CHECK(r->terminal_count == 1);
        TASK_CHECK(r->terminals[0].pc == 2);
        TASK_CHECK(trace_eq(r->terminals[0].trace, r->terminals[0].trace_count, tr, 2));
        ud_rtm_free(r);
    }
    return 0;
}

static int test_limits_state_budget(void)
{
    /* Diamond: 74 01 @0 (taken ->3); ret @2 (fall); ret @3 (taken). */
    const uint8_t c[] = { 0x74, 0x01, 0xc3, 0xc3 };
    struct ud_rtm_report *r = NULL;
    struct ud_rtm_cell cell = { 0x2001ULL, 3ULL };

    /* max_states=2: root + the fall-through successor fit; the taken
     * successor exhausts the budget -> one LIMIT at pc0, the pc2 terminal
     * is retained. */
    TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 8, 2, &r) == 0);
    TASK_CHECK(r != NULL && r->complete == 0);
    TASK_CHECK(r->terminal_count == 1);
    TASK_CHECK(r->terminals[0].pc == 2);
    TASK_CHECK(r->diagnostic_count == 1);
    TASK_CHECK(diag_find(r, 0, UD_RTM_LIMIT) != NULL);
    ud_rtm_free(r);
    r = NULL;

    /* max_states=1: only the root is budgeted; both successors are refused,
     * producing two LIMIT diagnostics and no terminals. */
    TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 8, 1, &r) == 0);
    TASK_CHECK(r != NULL && r->complete == 0);
    TASK_CHECK(r->terminal_count == 0);
    TASK_CHECK(diag_count(r, UD_RTM_LIMIT) == 2);
    TASK_CHECK(diag_find(r, 0, UD_RTM_LIMIT) != NULL);
    ud_rtm_free(r);
    r = NULL;

    /* Generous budget explores both RETs and is complete. */
    TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 8, 64, &r) == 0);
    TASK_CHECK(r != NULL && r->complete == 1);
    TASK_CHECK(r->diagnostic_count == 0);
    TASK_CHECK(r->terminal_count == 2);
    TASK_CHECK(term_find(r, 2, 0) != NULL);
    TASK_CHECK(term_find(r, 3, 0) != NULL);
    ud_rtm_free(r);
    return 0;
}

static int test_limits_depth_budget(void)
{
    /*  0 outer xbegin rel=6 -> fallback 12 (the RET)
     *  6 inner xbegin (6) -> 12
     * 12 ret
     */
    const uint8_t c[] = {
        0xc7, 0xf8, 0x06, 0x00, 0x00, 0x00,
        0xc7, 0xf8, 0x00, 0x00, 0x00, 0x00,
        0xc3
    };
    struct ud_rtm_report *r = NULL;
    struct ud_rtm_cell cell = { 0x2001ULL, 3ULL };
    static const size_t fork_trace[] = { 0, 12 };

    /* max_depth=1: the inner XBEGIN would enter depth 2 -> DEPTH @6; the
     * outer immediate-fallback path still reaches the RET @12. */
    TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 1, 64, &r) == 0);
    TASK_CHECK(r != NULL && r->complete == 0);
    TASK_CHECK(r->diagnostic_count == 1);
    TASK_CHECK(diag_find(r, 6, UD_RTM_DEPTH) != NULL);
    TASK_CHECK(r->terminal_count == 1);
    TASK_CHECK(r->terminals[0].pc == 12 && r->terminals[0].gpr[0] == 0);
    TASK_CHECK(trace_eq(r->terminals[0].trace, r->terminals[0].trace_count,
                        fork_trace, 2));
    ud_rtm_free(r);
    r = NULL;

    /* max_depth=8 permits the nesting; the success path then hits RET while
     * depth=2 -> CONTEXT @12, while the outer fork terminal is retained. */
    TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 8, 64, &r) == 0);
    TASK_CHECK(r != NULL && r->complete == 0);
    TASK_CHECK(r->diagnostic_count == 1);
    TASK_CHECK(diag_find(r, 12, UD_RTM_CONTEXT) != NULL);
    TASK_CHECK(r->terminal_count == 1);
    TASK_CHECK(r->terminals[0].pc == 12);
    ud_rtm_free(r);
    return 0;
}

static int test_limits_target_memory_wrap(void)
{
    struct ud_rtm_report *r = NULL;
    struct ud_rtm_cell cell = { 0x2001ULL, 3ULL };

    /* JZ @0 rel=5: next=2, taken target=7 beyond the 3-byte buffer;
     * fall-through RET @2 survives. */
    {
        const uint8_t c[] = { 0x74, 0x05, 0xc3 };
        TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 8, 64, &r) == 0);
        TASK_CHECK(r != NULL && r->complete == 0);
        TASK_CHECK(r->diagnostic_count == 1);
        TASK_CHECK(diag_find(r, 0, UD_RTM_TARGET) != NULL);
        TASK_CHECK(r->terminal_count == 1);
        TASK_CHECK(r->terminals[0].pc == 2);
        ud_rtm_free(r);
        r = NULL;
    }

    /* Unconditional JMP @0 rel=4 -> target 6 beyond the 3-byte buffer:
     * TARGET @0 and no terminal. */
    {
        const uint8_t c[] = { 0xeb, 0x04, 0xc3 };
        TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 8, 64, &r) == 0);
        TASK_CHECK(r != NULL && r->complete == 0);
        TASK_CHECK(r->terminal_count == 0);
        TASK_CHECK(diag_find(r, 0, UD_RTM_TARGET) != NULL);
        ud_rtm_free(r);
        r = NULL;
    }

    /* RIP read whose EA 0x2007 misses the single cell at 0x2001 (and is a
     * partial/non-unit access): MEMORY @0. */
    {
        const uint8_t c[] = { 0x48, 0x8b, 0x05, 0x00, 0x10, 0x00, 0x00, 0xc3 };
        TASK_CHECK(analyze_bytes(c, sizeof c, 0x1000, &cell, 1, NULL, 8, 64, &r) == 0);
        TASK_CHECK(r != NULL && r->complete == 0);
        TASK_CHECK(r->terminal_count == 0);
        TASK_CHECK(diag_find(r, 0, UD_RTM_MEMORY) != NULL);
        ud_rtm_free(r);
        r = NULL;
    }

    /* RIP effective address arithmetic that would wrap 64 bits is rejected
     * as MEMORY instead of wrapping onto a cell address. */
    {
        const uint8_t c[] = { 0x48, 0x8b, 0x05, 0x00, 0x00, 0x00, 0x00, 0xc3 };
        struct ud_rtm_cell hi = { 0x1000ULL, 1ULL };
        TASK_CHECK(analyze_bytes(c, sizeof c, UINT64_MAX - 3, &hi, 1,
                                 NULL, 8, 64, &r) == 0);
        TASK_CHECK(r != NULL && r->complete == 0);
        TASK_CHECK(r->terminal_count == 0);
        TASK_CHECK(diag_find(r, 0, UD_RTM_MEMORY) != NULL);
        ud_rtm_free(r);
    }
    return 0;
}

/* -------------------------------------------------------------------------
 * Registration consumed by task_support/driver.c.
 * ------------------------------------------------------------------------- */
const struct task_case task_cases[] = {
    { "decode", "rtm_table",                 test_decode_rtm_table },
    { "decode", "rip_prefixes_and_mixed",   test_decode_rip_prefixes_and_mixed },
    { "decode", "truncated_and_invalid",     test_decode_truncated_and_invalid },
    { "decode", "api_validation",           test_decode_api_validation },
    { "decode", "ud_reuse",                 test_decode_ud_reuse },

    { "rollback", "nested_restore_continue", test_rollback_nested_restore_continue },
    { "rollback", "snapshots_status",       test_rollback_snapshots_status },
    { "rollback", "xabort_outside_noop",    test_rollback_xabort_outside_noop },
    { "rollback", "reuse_after_failure",     test_rollback_reuse_after_failure },

    { "visibility", "outer_commit",                  test_visibility_outer_commit },
    { "visibility", "inner_end_no_commit",          test_visibility_inner_end_no_commit },
    { "visibility", "staged_overwrite_read",       test_visibility_staged_overwrite_read },
    { "visibility", "same_pc_checkpoints",          test_visibility_same_pc_checkpoints },
    { "visibility", "immediates_and_ordinary",     test_visibility_immediates_and_ordinary },

    { "limits", "backedge_merge",          test_limits_backedge_merge },
    { "limits", "state_budget",            test_limits_state_budget },
    { "limits", "depth_budget",            test_limits_depth_budget },
    { "limits", "target_memory_wrap",      test_limits_target_memory_wrap },
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
