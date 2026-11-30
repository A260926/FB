/* -*- indent-tabs-mode: nil -*-
 *
 * Liveness cases for the bounded AArch64 trampoline builder.
 *
 * Every case calls the production entry funchook_make_trampoline_checked() on
 * hand assembled machine-code fragments and decodes the generated words
 * independently (own field extraction, plus Capstone for the memory forms).
 */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <capstone/capstone.h>
#include "config.h"
#include "funchook_internal.h"
#include "check.h"

#define LIVE(x) (1u << (x))

static const insn_t NOP = 0xd503201fU;

/* --- independent instruction-field decoding --------------------------- */

static unsigned rd_of(uint32_t w) { return (unsigned)(w & 31u); }
static unsigned rn_of(uint32_t w) { return (unsigned)((w >> 5) & 31u); }

static int is_ldr_lit(uint32_t w)
{
    /* LDR (literal): opc=01, 0x58000000 family. */
    return (w & 0xFF000000u) == 0x58000000u;
}

/* LDR-literal immediate: signed 19-bit *byte* offset from the instruction. */
static int64_t ldr_lit_delta(uint32_t w)
{
    return (int64_t)((((int32_t)(w << 8)) >> 11) & ~(int32_t)3);
}

/* ldr <Rt>, [<Rn>] with a zero immediate (the post-relocation literal read). */
static int is_ldr_base(uint32_t w, unsigned rt, unsigned rn)
{
    return (w & 0xFFC00000u) == 0xF9400000u && (w & 0x3FFu) == (rt | (rn << 5));
}

static int is_br(uint32_t w)
{
    return (w & 0xFFFFFC1Fu) == 0xD61F0000u;
}

/* Returns the register a generated "ldr xN, <pool>" loads, or -1. */
static int gen_ldr_reg(uint32_t w)
{
    return is_ldr_lit(w) ? (int)rd_of(w) : -1;
}

/* True when the LDR-literal at `at` loads a pool slot holding `target`.  The
 * immediate is in bytes relative to the instruction's own address. */
static int loads_target(const insn_t *at, uint32_t w, uintptr_t target)
{
    uintptr_t slot, value;
    if (gen_ldr_reg(w) < 0) {
        return 0;
    }
    slot = (uintptr_t)at + (uintptr_t)(intptr_t)ldr_lit_delta(w);
    value = *(const uintptr_t*)slot;
    return value == target;
}

static int pool_has(const insn_t *out, uintptr_t target, int *count_out)
{
    int i, found = 0;
    for (i = 0; i < LITERAL_POOL_NUM; i++) {
        uintptr_t v;
        memcpy(&v, out + LITERAL_POOL_OFFSET + 2 * i, sizeof(v));
        if (v == target) {
            found++;
        }
    }
    if (count_out != NULL) {
        *count_out = found;
    }
    return found > 0;
}

/* "ldr xt, <pool holding target>" followed by "br xt" occupying [i..i+1]. */
static int is_jump_pair_to(const insn_t *out, size_t words, size_t i, uintptr_t target, int *reg_out)
{
    uint32_t ldr, br;
    int reg;
    if (i + 1 >= words) {
        return 0;
    }
    ldr = out[i];
    br = out[i + 1];
    reg = gen_ldr_reg(ldr);
    if (reg < 0 || !is_br(br) || (int)rn_of(br) != reg) {
        return 0;
    }
    if (!loads_target(out + i, ldr, target)) {
        return 0;
    }
    if (reg_out != NULL) {
        *reg_out = reg;
    }
    return 1;
}

/* A conditional skip must branch over exactly the following two words. */
static int skip_delta(uint32_t w)
{
    return (int)((((int32_t)(w << 8)) >> 11) & ~(int32_t)3);
}

static int skip_delta14(uint32_t w)
{
    return (int)((((int32_t)(w << 13)) >> 16) & ~(int32_t)3);
}

/* What kind of conditional skip word this is: 'b' (B.cond), 'z' (CBZ/CBNZ),
 * 't' (TBZ/TBNZ) or 0.  The destination is independently re-computed from the
 * PC and must land two words ahead. */
static const char *skip_kind(uint32_t w)
{
    if ((w & 0xFF000000u) == 0x54000000u) {
        return "b";
    }
    if ((w & 0x7E000000u) == 0x34000000u) {
        return "z";
    }
    if ((w & 0x7E000000u) == 0x36000000u) {
        return "t";
    }
    return NULL;
}

/* True when the condition of the emitted skip is the inverse of the original. */
static int skip_inverts(uint32_t original, uint32_t emitted)
{
    if ((original & 0xFF000000u) == 0x54000000u) {
        /* Every AArch64 condition code has its inverse in the low bit. */
        return (emitted & 0xFu) == ((original ^ 1u) & 0xFu);
    }
    /* CBZ/CBNZ and TBZ/TBNZ invert by toggling bit 24. */
    return ((emitted ^ original) & 0x01000000u) != 0;
}

/* The skip lands on the word right after the two-word jump pair, i.e. two
 * words after the instruction following it (12 bytes from the skip). */
static int skip_target_is_past_pair(const insn_t *out, uint32_t w)
{
    uintptr_t pc = (uintptr_t)out;
    int delta = ((w & 0xFF000000u) == 0x54000000u || (w & 0x7E000000u) == 0x34000000u)
        ? skip_delta(w) : skip_delta14(w);
    return (uintptr_t)((intptr_t)pc + (intptr_t)delta) == pc + 12;
}

/* --- helpers ---------------------------------------------------------- */

static int decode_words(const insn_t *code, size_t words, const char *expected[],
                        const char *tag)
{
    csh handle;
    cs_insn *insns = NULL;
    size_t count;
    size_t i;
    int ok = 1;

    if (cs_open(CS_ARCH_ARM64, CS_MODE_LITTLE_ENDIAN, &handle) != CS_ERR_OK) {
        return 0;
    }
    cs_option(handle, CS_OPT_DETAIL, CS_OPT_ON);
    count = cs_disasm(handle, (const uint8_t*)code, words * sizeof(insn_t),
                      0x1000, 0, &insns);
    if (count != words) {
        cs_close(&handle);
        return 0;
    }
    for (i = 0; i < words; i++) {
        if (expected != NULL && expected[i] != NULL) {
            if (strcmp(insns[i].mnemonic, expected[i]) != 0) {
                ok = 0;
            }
        }
    }
    (void)tag;
    cs_free(insns, count);
    cs_close(&handle);
    return ok;
}

static funchook_t *new_funchook(void)
{
    funchook_t *f = funchook_create();
    return f;
}

/* --- flow ------------------------------------------------------------- */

static int flow_diamond(void)
{
    /* CBZ x11, +8 over "add x9, x9, #1"; RET at +16. */
    insn_t code[] = {0xB500004BU, 0x91000529U, 0x9100054AU, 0xD65F03C0U};
    insn_t saved[4];
    insn_t out[TRAMPOLINE_SIZE];
    ip_displacement_t disp;
    size_t words = 0;
    funchook_t *f = new_funchook();
    int rv;

    TASK_CHECK(f != NULL);
    memcpy(saved, code, sizeof(code));
    rv = funchook_make_trampoline_checked(f, &disp, code, sizeof(code), 0, out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(!memcmp(code, saved, sizeof(code)));
    TASK_CHECK(words == 6);
    /* The conditional branch is inverted and skips the two-word jump to +8. */
    TASK_CHECK(strcmp(skip_kind(out[0]), "z") == 0);
    TASK_CHECK(skip_inverts(code[0], out[0]));     /* CBNZ became CBZ */
    TASK_CHECK(skip_target_is_past_pair(out, out[0]));
    TASK_CHECK(is_jump_pair_to(out, words, 1, (uintptr_t)(code + 2), NULL));
    TASK_CHECK(out[3] == code[1]);                 /* fall-through copy of add */
    TASK_CHECK(is_jump_pair_to(out, words, 4, (uintptr_t)(code + 2), NULL));
    TASK_CHECK(pool_has(out, (uintptr_t)(code + 2), NULL));
    funchook_destroy(f);
    return 0;
}

static int flow_backedge(void)
{
    /* nop; nop; add x9,x9,#1; cbz x11, -8 (back to +8); ret */
    insn_t code[] = {NOP, NOP, 0x91000529U, 0xB500FFE9U, 0xD65F03C0U};
    insn_t saved[5];
    insn_t out[TRAMPOLINE_SIZE];
    ip_displacement_t disp;
    size_t words = 0;
    uintptr_t exit5;
    funchook_t *f = new_funchook();
    int rv;

    TASK_CHECK(f != NULL);
    memcpy(saved, code, sizeof(code));
    exit5 = (uintptr_t)(code + 2);
    rv = funchook_make_trampoline_checked(f, &disp, code, sizeof(code), 0, out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(!memcmp(code, saved, sizeof(code)));
    TASK_CHECK(words == 4);
    TASK_CHECK(out[0] == NOP && out[1] == NOP);
    /* The back edge's own destination carries the exit live set: x9 was read
     * by the loop body but is dead once the loop is left, so any scratch fits. */
    TASK_CHECK(is_jump_pair_to(out, words, 2, exit5, NULL));
    TASK_CHECK(pool_has(out, exit5, NULL));
    funchook_destroy(f);
    return 0;
}

static int flow_exit_live_scratch(void)
{
    /* nop; nop; add x15,x15,#1; ret -- x15 must survive the exit. */
    insn_t code[] = {NOP, NOP, 0x91003DEFU, 0xD65F03C0U};
    insn_t out[TRAMPOLINE_SIZE];
    ip_displacement_t disp;
    size_t words = 0;
    int reg = 0;
    funchook_t *f = new_funchook();
    int rv;

    TASK_CHECK(f != NULL);
    rv = funchook_make_trampoline_checked(f, &disp, code, sizeof(code), LIVE(15), out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(words == 4);
    TASK_CHECK(is_jump_pair_to(out, words, 2, (uintptr_t)(code + 2), &reg));
    TASK_CHECK(reg != 15);

    /* x9..x14 live: x9 is still live and only x15 could be used, but it is
     * also live here, so the sticky register set cannot grow the sequence. */
    words = 0;
    {
        uint32_t live = LIVE(9) | LIVE(10) | LIVE(11) | LIVE(12) | LIVE(13) | LIVE(14) | LIVE(15);
        rv = funchook_make_trampoline_checked(f, &disp, code, sizeof(code), live, out, &words);
        TASK_CHECK(rv == FUNCHOOK_ERROR_NO_AVAILABLE_REGISTERS);
        TASK_CHECK(words == 0);
    }
    funchook_destroy(f);
    return 0;
}

static int flow_bcond_per_edge(void)
{
    /* The taken side reads x9/x10, the fall-through side reads x11.  The branch
     * jump must keep the union {x9,x10,x11} (so x12), while the continuation is
     * only live in x11 (so x9).  A single union of the whole region would force
     * x12 for both. */
    insn_t code[] = {0x54000080U, NOP, 0x12000D6BU, 0xD65F03C0U,
                     0x12000D29U, 0x12000D4AU, 0xD65F03C0U, NOP};
    insn_t out[TRAMPOLINE_SIZE];
    ip_displacement_t disp;
    size_t words = 0;
    int reg = 0, cont_reg = 0;
    funchook_t *f = new_funchook();
    int rv;

    TASK_CHECK(f != NULL);
    rv = funchook_make_trampoline_checked(f, &disp, code, 7 * sizeof(insn_t), 0, out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(words == 6);
    TASK_CHECK(strcmp(skip_kind(out[0]), "b") == 0);
    TASK_CHECK(skip_inverts(code[0], out[0]));
    TASK_CHECK(skip_target_is_past_pair(out, out[0]));
    TASK_CHECK(is_jump_pair_to(out, words, 1, (uintptr_t)(code + 4), &reg));
    TASK_CHECK(reg == 12);
    TASK_CHECK(out[3] == NOP);
    TASK_CHECK(is_jump_pair_to(out, words, 4, (uintptr_t)(code + 2), &cont_reg));
    TASK_CHECK(cont_reg == 9);
    TASK_CHECK(decode_words(out, words, NULL, "bcond"));
    funchook_destroy(f);
    return 0;
}

static int flow_data_unreachable(void)
{
    /* B +4 jumps over an undecodable word and a BL: neither is reachable.
     * (The B's imm26 field would not match a B.cond's imm19, which is why the
     * unconditional branch is decoded first.) */
    insn_t code[] = {0x14000004U, 0xFFFFFFFFU, 0x94000005U, 0xD65F03C0U, 0xD65F03C0U};
    insn_t out[TRAMPOLINE_SIZE];
    ip_displacement_t disp;
    size_t words = 0;
    funchook_t *f = new_funchook();
    int rv;

    TASK_CHECK(f != NULL);
    rv = funchook_make_trampoline_checked(f, &disp, code, sizeof(code), 0, out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(words == 2);
    TASK_CHECK(is_jump_pair_to(out, words, 0, (uintptr_t)(code + 4), NULL));

    /* A fall-through over the same data is reachable and must be reported. */
    code[0] = NOP;
    words = 0;
    rv = funchook_make_trampoline_checked(f, &disp, code, sizeof(code), 0, out, &words);
    TASK_CHECK(rv != 0);
    TASK_CHECK(words == 0);
    TASK_CHECK(strstr(funchook_error_message(f), "offset 0x4") != NULL);
    funchook_destroy(f);
    return 0;
}

static int flow_unsupported(void)
{
    struct {
        const char *name;
        insn_t first;
        int unreachable;
    } cases[] = {
        {"bl", 0x94000005U, 0},
        {"blr", 0xD63F0120U, 0},
        {"br", 0xD61F0120U, 0},
    };
    size_t i;
    funchook_t *f = new_funchook();

    TASK_CHECK(f != NULL);
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        insn_t code[4] = {NOP, NOP, NOP, 0xD65F03C0U};
        insn_t out[TRAMPOLINE_SIZE];
        ip_displacement_t disp;
        size_t words = 1;
        int rv;
        code[2] = cases[i].first;
        rv = funchook_make_trampoline_checked(f, &disp, code, sizeof(code), 0, out, &words);
        TASK_CHECK(rv == FUNCHOOK_ERROR_DISASSEMBLY);
        TASK_CHECK(words == 0);
        TASK_CHECK(strstr(funchook_error_message(f), "offset 0x8") != NULL);

        /* The same instruction just past an unconditional branch is not reachable. */
        code[0] = 0x14000003U; /* B +12 -> the RET after the unsupported word */
        code[2] = cases[i].first;
        code[3] = 0xD65F03C0U;
        words = 1;
        rv = funchook_make_trampoline_checked(f, &disp, code, sizeof(code), 0, out, &words);
        TASK_CHECK(rv == 0);
        TASK_CHECK(words == 2);
    }
    funchook_destroy(f);
    return 0;
}

static int flow_bad_input(void)
{
    insn_t code[] = {NOP, NOP};
    insn_t out[TRAMPOLINE_SIZE];
    ip_displacement_t disp;
    size_t words = 77;
    funchook_t *f = new_funchook();

    TASK_CHECK(f != NULL);
    TASK_CHECK(funchook_make_trampoline_checked(f, &disp, code, 0, 0, out, &words) != 0);
    TASK_CHECK(words == 0);
    words = 77;
    TASK_CHECK(funchook_make_trampoline_checked(f, &disp, code, 4, 0, out, &words) != 0);
    TASK_CHECK(words == 0);
    words = 77;
    TASK_CHECK(funchook_make_trampoline_checked(f, &disp, code, 6, 0, out, &words) != 0);
    TASK_CHECK(words == 0);
    words = 77;
    TASK_CHECK(funchook_make_trampoline_checked(f, &disp, code, sizeof(code), 0, out, &words) == 0);
    TASK_CHECK(words == 4);
    funchook_destroy(f);
    return 0;
}

/* --- scratch ---------------------------------------------------------- */

static int scratch_dead_reuse(void)
{
    /* LDR x9, pc+12 loads a dead value; the continuation may reuse x9 even
     * though x10..x15 were never seen. */
    insn_t code[] = {0x58000069U, NOP, 0xD65F03C0U, 0xFFFFFFFFU};
    insn_t out[TRAMPOLINE_SIZE];
    insn_t saved[4];
    ip_displacement_t disp;
    size_t words = 0;
    funchook_t *f = new_funchook();
    int rv, reg = 0, lit_reg;

    TASK_CHECK(f != NULL);
    memcpy(saved, code, sizeof(code));
    rv = funchook_make_trampoline_checked(f, &disp, code, 3 * sizeof(insn_t), 0, out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(!memcmp(code, saved, sizeof(code)));
    TASK_CHECK(words == 5);
    lit_reg = gen_ldr_reg(out[0]);
    TASK_CHECK(lit_reg == 9);
    TASK_CHECK(loads_target(out + 0, out[0], (uintptr_t)(code + 3)));
    /* The literal is loaded at +12 but only three words are covered: the ldr
     * x9,[x9] and the continuation jump must both still be generated. */
    TASK_CHECK(is_ldr_base(out[1], 9, 9));
    TASK_CHECK(out[2] == NOP);
    TASK_CHECK(is_jump_pair_to(out, words, 3, (uintptr_t)(code + 2), &reg));
    TASK_CHECK(reg == 9);
    TASK_CHECK(pool_has(out, (uintptr_t)(code + 3), NULL));
    TASK_CHECK(pool_has(out, (uintptr_t)(code + 2), NULL));
    funchook_destroy(f);
    return 0;
}

static int scratch_literal_dest_dead(void)
{
    /* The literal load's destination x10 is dead at the load, so the literal
     * address goes to x10 itself instead of spending x9. */
    insn_t code[] = {0x5800006AU, 0xF280054AU, 0xD65F03C0U, 0x11223344U};
    insn_t out[TRAMPOLINE_SIZE];
    ip_displacement_t disp;
    size_t words = 0;
    int rv, reg = 0;
    funchook_t *f = new_funchook();

    TASK_CHECK(f != NULL);
    rv = funchook_make_trampoline_checked(f, &disp, code, 3 * sizeof(insn_t), 0, out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(words == 5);
    /* movk x10 reads the old x10, so x10 is live before this instruction and
     * the literal address must not use it; x9 is the lowest dead register. */
    TASK_CHECK(gen_ldr_reg(out[0]) == 9);
    TASK_CHECK(out[1] == 0xF940012AU);         /* ldr x10, [x9] */
    TASK_CHECK(out[2] == 0xF280054AU);         /* movk x10, #.., lsl #16 */
    TASK_CHECK(is_jump_pair_to(out, words, 3, (uintptr_t)(code + 2), &reg));
    TASK_CHECK(reg == 9);
    funchook_destroy(f);
    return 0;
}

static int scratch_movk_reads_old(void)
{
    /* Semantic check: movk x9 merges into the old x9, so x9 must survive the
     * literal load even though nothing later reads x9. */
    insn_t code[] = {0x58000060U, 0xF2800569U, 0xD65F03C0U, 0x11223344U};
    insn_t out[TRAMPOLINE_SIZE];
    ip_displacement_t disp;
    size_t words = 0;
    int rv;
    funchook_t *f = new_funchook();

    TASK_CHECK(f != NULL);
    rv = funchook_make_trampoline_checked(f, &disp, code, 3 * sizeof(insn_t), 0, out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(words == 5);
    TASK_CHECK(gen_ldr_reg(out[0]) == 10);
    TASK_CHECK(out[1] == 0xF9400140U);          /* ldr x0, [x10] */
    TASK_CHECK(out[2] == 0xF2800569U);          /* movk x9 kept */
    TASK_CHECK(loads_target(out + 0, out[0], (uintptr_t)(code + 3)));
    funchook_destroy(f);
    return 0;
}

static int scratch_wx_alias(void)
{
    /* Same "seen so far" picture, different liveness: after the literal load
     * the following instruction either kills W9 (so x9 may hold the literal
     * address) or reads W9 (so x9 must be preserved). */
    insn_t killed[] = {0x5800006FU, 0x52800029U, 0xD65F03C0U, 0x11223344U};  /* ldr x15,lit; movz w9,#1 */
    insn_t read[]   = {0x5800006FU, 0x2A0903EAU, 0xD65F03C0U, 0x11223344U};  /* ldr x15,lit; mov w10,w9 */
    insn_t out[TRAMPOLINE_SIZE];
    ip_displacement_t disp;
    size_t words = 0;
    int rv, lit_reg;
    funchook_t *f = new_funchook();

    TASK_CHECK(f != NULL);
    rv = funchook_make_trampoline_checked(f, &disp, killed, 3 * sizeof(insn_t), 0, out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(words == 5);
    lit_reg = gen_ldr_reg(out[0]);
    TASK_CHECK(lit_reg == 9);
    TASK_CHECK(is_ldr_base(out[1], 15, 9));   /* ldr x15, [x9] */
    TASK_CHECK(out[2] == killed[1]);
    TASK_CHECK(loads_target(out + 0, out[0], (uintptr_t)(killed + 3)));

    words = 0;
    rv = funchook_make_trampoline_checked(f, &disp, read, 3 * sizeof(insn_t), 0, out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(words == 5);
    lit_reg = gen_ldr_reg(out[0]);
    TASK_CHECK(lit_reg == 10);                /* w9 is read by the next word */
    TASK_CHECK(is_ldr_base(out[1], 15, 10));
    TASK_CHECK(out[2] == read[1]);
    funchook_destroy(f);
    return 0;
}

static int scratch_read_then_overwrite(void)
{
    /* The first relocated word reads the old x9 and then overwrites it.  The
     * old value is dead after that instruction even though x9 was read in the
     * pair, so the continuation jump may use x9 again. */
    insn_t code[] = {0x12000D29U, NOP, 0xD65F03C0U};   /* and w9,w9,#0xf */
    insn_t out[TRAMPOLINE_SIZE];
    ip_displacement_t disp;
    size_t words = 0;
    int rv, reg = 0;
    funchook_t *f = new_funchook();

    TASK_CHECK(f != NULL);
    rv = funchook_make_trampoline_checked(f, &disp, code, sizeof(code), 0, out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(words == 4);
    TASK_CHECK(out[0] == code[0]);
    TASK_CHECK(out[1] == NOP);
    TASK_CHECK(is_jump_pair_to(out, words, 2, (uintptr_t)(code + 2), &reg));
    TASK_CHECK(reg == 9);
    funchook_destroy(f);
    return 0;
}

static int scratch_successor_not_seen(void)
{
    /* The relocated pair never touches x14, but the successor reads it: x14 is
     * unavailable for the continuation even though "seen so far" would allow it. */
    insn_t code[] = {NOP, NOP, 0x12000DCEU, 0xD65F03C0U};
    insn_t out[TRAMPOLINE_SIZE];
    ip_displacement_t disp;
    size_t words = 0;
    int rv, reg = 0;
    funchook_t *f = new_funchook();

    TASK_CHECK(f != NULL);
    rv = funchook_make_trampoline_checked(f, &disp, code, sizeof(code), 0, out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(words == 4);
    TASK_CHECK(out[0] == NOP && out[1] == NOP);
    TASK_CHECK(is_jump_pair_to(out, words, 2, (uintptr_t)(code + 2), &reg));
    TASK_CHECK(reg != 14);

    /* The continuation target itself reads x14 and x9..x13 are live at the
     * exit, so the successor's old x14 value must survive and only x15 is free.
     * A "seen so far" model would have spent x9 before ever looking here. */
    words = 0;
    rv = funchook_make_trampoline_checked(f, &disp, code, sizeof(code),
                                          LIVE(9) | LIVE(10) | LIVE(11) | LIVE(12) | LIVE(13),
                                          out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(is_jump_pair_to(out, words, 2, (uintptr_t)(code + 2), &reg));
    TASK_CHECK(reg == 15);
    funchook_destroy(f);
    return 0;
}

static int scratch_no_candidate(void)
{
    insn_t code[] = {NOP, NOP, 0xD65F03C0U};
    insn_t saved[3];
    insn_t out[TRAMPOLINE_SIZE];
    ip_displacement_t disp;
    size_t words = 77;
    funchook_t *f = new_funchook();
    int rv;

    TASK_CHECK(f != NULL);
    memcpy(saved, code, sizeof(code));
    rv = funchook_make_trampoline_checked(f, &disp, code, 2 * sizeof(insn_t), 0xFE00U, out, &words);
    TASK_CHECK(rv == FUNCHOOK_ERROR_NO_AVAILABLE_REGISTERS);
    TASK_CHECK(words == 0);
    TASK_CHECK(!memcmp(code, saved, sizeof(code)));
    /* Recovery: the very next call succeeds. */
    words = 0;
    rv = funchook_make_trampoline_checked(f, &disp, code, 2 * sizeof(insn_t), 0, out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(words == 4);
    TASK_CHECK(out[0] == NOP && out[1] == NOP);
    TASK_CHECK(is_jump_pair_to(out, words, 2, (uintptr_t)(code + 2), NULL));
    funchook_destroy(f);
    return 0;
}

/* --- relocate --------------------------------------------------------- */

static int relocate_nop_control(void)
{
    insn_t code[] = {NOP, NOP};
    insn_t out[TRAMPOLINE_SIZE];
    ip_displacement_t disp;
    size_t words = 0;
    int rv, count = 0;
    funchook_t *f = new_funchook();

    TASK_CHECK(f != NULL);
    rv = funchook_make_trampoline_checked(f, &disp, code, sizeof(code), 0, out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(words == 4);
    TASK_CHECK(out[0] == NOP && out[1] == NOP);
    TASK_CHECK(gen_ldr_reg(out[2]) == 9);
    TASK_CHECK(out[3] == 0xD61F0120U);
    TASK_CHECK(pool_has(out, (uintptr_t)(code + 2), &count));
    TASK_CHECK(count == 1);
    TASK_CHECK(decode_words(out, words, (const char*[]){ "nop", "nop", "ldr", "br" }, "nop"));
    funchook_destroy(f);
    return 0;
}

static int relocate_adr_control(void)
{
    insn_t code[] = {0x10000040U, NOP}; /* adr x0, pc+8 */
    insn_t out[TRAMPOLINE_SIZE];
    ip_displacement_t disp;
    size_t words = 0;
    int rv, count = 0, reg;
    funchook_t *f = new_funchook();

    TASK_CHECK(f != NULL);
    rv = funchook_make_trampoline_checked(f, &disp, code, sizeof(code), 0, out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(words == 4);
    reg = gen_ldr_reg(out[0]);
    TASK_CHECK(reg == 0);
    TASK_CHECK(loads_target(out + 0, out[0], (uintptr_t)(code + 2)));
    TASK_CHECK(pool_has(out, (uintptr_t)(code + 2), &count));
    TASK_CHECK(count >= 1);
    TASK_CHECK(out[1] == NOP);
    TASK_CHECK(is_jump_pair_to(out, words, 2, (uintptr_t)(code + 2), NULL));
    funchook_destroy(f);
    return 0;
}

static int relocate_literal_control(void)
{
    insn_t code[] = {0x58000080U, NOP, 0x11223344U, 0x55667788U};
    insn_t out[TRAMPOLINE_SIZE];
    insn_t saved[4];
    ip_displacement_t disp;
    size_t words = 0;
    int rv;
    funchook_t *f = new_funchook();

    TASK_CHECK(f != NULL);
    memcpy(saved, code, sizeof(code));
    /* LDR x0, pc+16 -> literal at code+16, outside the 8 byte region. */
    rv = funchook_make_trampoline_checked(f, &disp, code, 2 * sizeof(insn_t), 0, out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(!memcmp(code, saved, sizeof(code)));
    TASK_CHECK(words == 5);
    TASK_CHECK(gen_ldr_reg(out[0]) == 9);
    TASK_CHECK(out[1] == 0xF9400120U);     /* ldr x0, [x9] */
    TASK_CHECK(loads_target(out + 0, out[0], (uintptr_t)(code + 4)));
    TASK_CHECK(out[2] == NOP);
    TASK_CHECK(is_jump_pair_to(out, words, 3, (uintptr_t)(code + 2), NULL));
    /* func+8 is the word right after the overwritten pair (data here). */
    TASK_CHECK(decode_words(out, words,
                            (const char*[]){ "ldr", "ldr", "nop", "ldr", "br" }, "lit"));
    TASK_CHECK(pool_has(out, (uintptr_t)(code + 2), NULL));
    funchook_destroy(f);
    return 0;
}

static int relocate_live_semantics(void)
{
    /* A movk result that a later instruction actually consumes must survive:
     * the first expanded word writes x9 and the second relocation must not
     * clobber it while loading its literal address. */
    insn_t code[] = {0xF2800569U, 0x5800006AU, 0x12000D29U, 0xD65F03C0U, 0x11223344U};
    /* The literal load is PC-relative to its own word (offset 4): pc+16 is code[5]
     * but imm19=3 means pc+12, i.e. the word at code[4]. */
    insn_t out[TRAMPOLINE_SIZE];
    ip_displacement_t disp;
    size_t words = 0;
    int rv;
    funchook_t *f = new_funchook();

    TASK_CHECK(f != NULL);
    rv = funchook_make_trampoline_checked(f, &disp, code, 4 * sizeof(insn_t), 0, out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(words == 5);
    TASK_CHECK(out[0] == code[0]);                        /* movk x9 kept */
    TASK_CHECK(gen_ldr_reg(out[1]) != 9);                 /* x9 still needed */
    TASK_CHECK(loads_target(out + 1, out[1], (uintptr_t)(code + 4)));
    /* The literal destination x10 is itself still dead here, so the relocation
     * loads through x10 (ldr x10, [x10]) rather than spending another word. */
    TASK_CHECK(out[2] == 0xF940014AU);
    TASK_CHECK(is_jump_pair_to(out, words, 3, (uintptr_t)(code + 2), NULL));
    funchook_destroy(f);
    return 0;
}

static int relocate_second_word_pc(void)
{
    /* ADR at the second relocated word must resolve from its own PC (func+4),
     * not from func.  Here it targets func+4 itself (immediate zero). */
    insn_t code[] = {NOP, 0x10000000U, 0xD65F03C0U};
    insn_t out[TRAMPOLINE_SIZE];
    ip_displacement_t disp;
    size_t words = 0;
    int rv, count = 0;
    funchook_t *f = new_funchook();

    TASK_CHECK(f != NULL);
    rv = funchook_make_trampoline_checked(f, &disp, code, sizeof(code), 0, out, &words);
    TASK_CHECK(rv == 0);
    TASK_CHECK(words == 4);
    TASK_CHECK(out[0] == NOP);
    TASK_CHECK(gen_ldr_reg(out[1]) == 0);
    TASK_CHECK(loads_target(out + 1, out[1], (uintptr_t)(code + 1)));  /* func+4 */
    TASK_CHECK(pool_has(out, (uintptr_t)(code + 1), &count));
    TASK_CHECK(count >= 1);
    TASK_CHECK(is_jump_pair_to(out, words, 2, (uintptr_t)(code + 2), NULL));
    funchook_destroy(f);
    return 0;
}

const struct task_case task_cases[] = {
    { "flow", "diamond", flow_diamond },
    { "flow", "backedge", flow_backedge },
    { "flow", "exit_live_scratch", flow_exit_live_scratch },
    { "flow", "bcond_per_edge", flow_bcond_per_edge },
    { "flow", "unreachable_data", flow_data_unreachable },
    { "flow", "unsupported", flow_unsupported },
    { "flow", "bad_input", flow_bad_input },
    { "scratch", "dead_reuse", scratch_dead_reuse },
    { "scratch", "literal_dest_dead", scratch_literal_dest_dead },
    { "scratch", "movk_reads_old", scratch_movk_reads_old },
    { "scratch", "wx_alias", scratch_wx_alias },
    { "scratch", "successor_not_seen", scratch_successor_not_seen },
    { "scratch", "read_then_overwrite", scratch_read_then_overwrite },
    { "scratch", "no_candidate", scratch_no_candidate },
    { "relocate", "nop_control", relocate_nop_control },
    { "relocate", "adr_control", relocate_adr_control },
    { "relocate", "literal_control", relocate_literal_control },
    { "relocate", "live_semantics", relocate_live_semantics },
    { "relocate", "second_word_pc", relocate_second_word_pc },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
