/* -*- indent-tabs-mode: nil -*-
 *
 * This file is part of Funchook.
 * https://github.com/kubo/funchook
 *
 * Funchook is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation, either version 2 of the License, or (at your
 * option) any later version.
 *
 * As a special exception, the copyright holders of this library give you
 * permission to link this library with independent modules to produce an
 * executable, regardless of the license terms of these independent
 * modules, and to copy and distribute the resulting executable under
 * terms of your choice, provided that you also meet, for each linked
 * independent module, the terms and conditions of the license of that
 * module. An independent module is a module which is not derived from or
 * based on this library. If you modify this library, you may extend that
 * exception to your version of the library, but you are not obliged to
 * do so. If you do not wish to do so, delete this exception statement
 * from your version.
 *
 * Funchook is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 * for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Funchook. If not, see <http://www.gnu.org/licenses/>.
 */
#include "config.h"
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "funchook_internal.h"
#include "disasm.h"
#include "arm64_liveness.h"

/*
 * This module builds the arm64 trampoline from the control-flow reachable
 * instructions of a bounded analysis region instead of sweeping the region
 * linearly.  Every reachable instruction node carries a read/write mask over
 * x9..x15 (bit positions 9..15, the same layout as
 * FUNCHOOK_ARM64_CORRUPTIBLE_REGS).  A backwards data-flow fixpoint over the
 * recovered control-flow graph yields the live set at each node; that live
 * set - not a "seen so far" register list - decides which scratch register
 * each generated sequence may overwrite.
 */

/* Bounds of the analysis region and of the recovered control-flow graph. */
#define ANALYSIS_MAX_WORDS 128
#define ANALYSIS_MAX_NODES 128

#define LIVE_MASK ((uint32_t)FUNCHOOK_ARM64_CORRUPTIBLE_REGS)

/* Instruction field helpers (same encodings as arch_arm64.c). */
#define IMM26_OFFSET(ins) ((int64_t)(int32_t)((ins) << 6) >> 4)
#define IMM19_MASK       0x00FFFFE0u
#define IMM19_OFFSET(ins) (((int64_t)(int32_t)((ins) << 8) >> 11) & ~(int64_t)3)
#define IMM14_MASK       0x0007FFE0u
#define IMM14_OFFSET(ins) (((int64_t)(int32_t)((ins) << 13) >> 16) & ~(int64_t)3)
#define IMM_ADR_OFFSET(ins) (IMM19_OFFSET(ins) | (int64_t)(((ins) >> 29) & 3))
#define RD_REGNO(ins)    ((uint32_t)(ins) & 31u)
#define TO_RN(regno)     (((uint32_t)(regno)) << 5)

#define IMM19_CLEAR(ins) ((ins) & ~IMM19_MASK)
#define IMM14_CLEAR(ins) ((ins) & ~IMM14_MASK)

/* Instruction classes relevant to control flow and relocation. */
enum {
    CLS_OTHER = 0,
    CLS_ADR,
    CLS_ADRP,
    CLS_LDR_LIT,
    CLS_PRFM_LIT,
    CLS_B,
    CLS_BCOND,
    CLS_CB,
    CLS_TB,
    CLS_BL,
    CLS_RET,
    CLS_ERET,
    CLS_TRAP
};

typedef struct {
    int32_t off;             /* byte offset from func */
    uint32_t word;           /* raw instruction word */
    uint32_t cls;
    uint32_t reads;          /* GPRs read (bit n = Wn/Xn) */
    uint32_t writes;         /* GPRs written (bit n = Wn/Xn) */
    uint32_t live_in;        /* live at the start of this instruction */
    uint32_t live_out;       /* live at its successors */
    int unsupported;         /* reachable instruction we cannot relocate */
    int has_target;          /* is a direct branch with an immediate target */
    int target_internal;     /* target within the analysis region */
    int32_t target_node;     /* node index when target_internal */
    int32_t target_off;      /* branch/literal target, bytes from func */
    int fallthrough;         /* has a sequential successor */
    int ft_internal;
    int32_t ft_node;
    int32_t ft_off;
    int exit_sink;           /* terminates flow at a region exit */
    int queued;
} lnode_t;

typedef struct {
    funchook_t *funchook;
    uintptr_t func_addr;
    insn_t *base;
    insn_t *dst;
    uint32_t pool_used;
} emit_ctx_t;

static int append_reg(csh handle, uint16_t reg, uint32_t *mask, int *unknown)
{
    const char *name;
    const char *p;
    unsigned value = 0;
    unsigned digits = 0;

    if (reg == ARM64_REG_INVALID) {
        return 0;
    }
    if (reg == ARM64_REG_XZR || reg == ARM64_REG_WZR) {
        return 0; /* zero register: not a real value identity */
    }
    if (reg == ARM64_REG_SP || reg == ARM64_REG_WSP) {
        return 0; /* preserved separately, never a scratch candidate */
    }
    if (reg == ARM64_REG_NZCV) {
        return 0; /* flags are preserved by the generated sequences */
    }
    if (reg == ARM64_REG_FP) {
        *mask |= 1u << 29;
        return 0;
    }
    if (reg == ARM64_REG_LR) {
        *mask |= 1u << 30;
        return 0;
    }
    name = cs_reg_name(handle, (unsigned)reg);
    if (name == NULL) {
        *unknown = 1;
        return 0;
    }
    if ((name[0] == 'x' || name[0] == 'w') && name[1] >= '0' && name[1] <= '9') {
        for (p = name + 1; *p >= '0' && *p <= '9'; p++) {
            value = value * 10 + (unsigned)(*p - '0');
            if (++digits > 2) {
                break;
            }
        }
        if (*p == '\0' && value < 32) {
            *mask |= 1u << value;
        } else {
            *unknown = 1;
        }
        return 0;
    }
    /* NEON/SVE registers do not alias the general purpose registers. */
    if (name[1] >= '0' && name[1] <= '9' &&
        (name[0] == 'v' || name[0] == 'q' || name[0] == 'd' || name[0] == 's' ||
         name[0] == 'h' || name[0] == 'b' || name[0] == 'z' || name[0] == 'p')) {
        return 0;
    }
    *unknown = 1;
    return 0;
}

/*
 * Derive the x9..x15 read/write masks of one instruction.  Capstone's
 * cs_regs_access() is used together with the per-operand access flags because
 * neither is sufficient on its own: cs_regs_access() reports the writeback base
 * as written (correct) but wrongly classifies the first operand of CMP/CMN/TST
 * as written (it only feeds condition flags).  MOVK's read of its old
 * destination is taken from both sources.
 */
static int collect_rw(csh handle, const cs_insn *insn, uint32_t *reads, uint32_t *writes, int *unknown)
{
    const cs_arm64 *a64;
    cs_regs rregs, wregs;
    uint8_t rcount = 0, wcount = 0;
    int i;

    *reads = 0;
    *writes = 0;
    *unknown = 0;
    if (insn->detail == NULL) {
        return -1;
    }
    a64 = &insn->detail->arm64;
    for (i = 0; i < a64->op_count; i++) {
        const cs_arm64_op *op = &a64->operands[i];
        if (op->type == ARM64_OP_REG) {
            if (op->access & CS_AC_READ) {
                append_reg(handle, op->reg, reads, unknown);
            }
            if (op->access & CS_AC_WRITE) {
                append_reg(handle, op->reg, writes, unknown);
            }
        } else if (op->type == ARM64_OP_MEM) {
            /* Address components are always read. */
            append_reg(handle, op->mem.base, reads, unknown);
            append_reg(handle, op->mem.index, reads, unknown);
        }
    }
    if (cs_regs_access(handle, insn, rregs, &rcount, wregs, &wcount) != CS_ERR_OK) {
        return -1;
    }
    for (i = 0; i < (int)rcount; i++) {
        append_reg(handle, rregs[i], reads, unknown);
    }
    for (i = 0; i < (int)wcount; i++) {
        append_reg(handle, wregs[i], writes, unknown);
    }
    switch (insn->id) {
    case ARM64_INS_CMP:
    case ARM64_INS_CMN:
    case ARM64_INS_TST:
    case ARM64_INS_CCMP:
    case ARM64_INS_CCMN:
        /* These compare instructions write NZCV only; their first operand is a
         * source value.  Capstone marks it as a write in regs_access. */
        *writes = 0;
        if (a64->op_count > 0 && a64->operands[0].type == ARM64_OP_REG) {
            append_reg(handle, a64->operands[0].reg, reads, unknown);
        }
        break;
    case ARM64_INS_MOVK:
        /* MOVK merges into the old destination value: the old value is read. */
        if (a64->op_count > 0 && a64->operands[0].type == ARM64_OP_REG) {
            append_reg(handle, a64->operands[0].reg, reads, unknown);
        }
        break;
    default:
        break;
    }
    *reads &= LIVE_MASK;
    *writes &= LIVE_MASK;
    return 0;
}

static int decode_node(funchook_t *funchook, const insn_t *func, int32_t off, int allow_call, lnode_t *n)
{
    funchook_disasm_t disasm;
    const funchook_insn_t *insn;
    const cs_insn *ci;
    const cs_arm64 *a64;
    uint32_t word = func[off / (int32_t)sizeof(insn_t)];
    int unknown = 0;
    int rv;

    memset(n, 0, sizeof(*n));
    n->off = off;
    n->word = word;
    n->target_node = -1;
    n->ft_node = -1;
    n->ft_off = -1;
    n->target_off = 0;

    rv = funchook_disasm_init(&disasm, funchook, func + off / (int32_t)sizeof(insn_t), 1,
                              (size_t)(uintptr_t)(func + off / (int32_t)sizeof(insn_t)));
    if (rv != 0) {
        return rv;
    }
    rv = funchook_disasm_next(&disasm, &insn);
    if (rv != 0) {
        funchook_disasm_cleanup(&disasm);
        return FUNCHOOK_ERROR_DISASSEMBLY;
    }
    ci = insn;
    if (funchook_insn_size(insn) != 1) {
        /* An instruction must cover exactly one 4-byte slot. */
        funchook_disasm_cleanup(&disasm);
        return FUNCHOOK_ERROR_DISASSEMBLY;
    }
    if (ci->detail == NULL) {
        funchook_disasm_cleanup(&disasm);
        n->unsupported = 1;
        return 0;
    }
    a64 = &ci->detail->arm64;
    if (collect_rw(disasm.handle, ci, &n->reads, &n->writes, &unknown) != 0 || unknown) {
        funchook_disasm_cleanup(&disasm);
        n->unsupported = 1;
        return 0;
    }

    switch (ci->id) {
    case ARM64_INS_ADR:
        n->cls = CLS_ADR;
        n->target_off = (int32_t)IMM_ADR_OFFSET(word);
        break;
    case ARM64_INS_ADRP:
        n->cls = CLS_ADRP;
        n->target_off = (int32_t)IMM_ADR_OFFSET(word);
        break;
    case ARM64_INS_B:
        if (a64->cc == ARM64_CC_INVALID || a64->cc == ARM64_CC_AL || a64->cc == ARM64_CC_NV) {
            n->cls = CLS_B;
            n->target_off = (int32_t)IMM26_OFFSET(word);
        } else {
            n->cls = CLS_BCOND;
            n->target_off = (int32_t)IMM19_OFFSET(word);
        }
        n->has_target = 1;
        break;
    case ARM64_INS_CBZ:
    case ARM64_INS_CBNZ:
        n->cls = CLS_CB;
        n->has_target = 1;
        n->target_off = (int32_t)IMM19_OFFSET(word);
        break;
    case ARM64_INS_TBZ:
    case ARM64_INS_TBNZ:
        n->cls = CLS_TB;
        n->has_target = 1;
        n->target_off = (int32_t)IMM14_OFFSET(word);
        break;
    case ARM64_INS_RET:
    case ARM64_INS_RETAA:
    case ARM64_INS_RETAB:
        n->cls = CLS_RET;
        n->exit_sink = 1;
        break;
    case ARM64_INS_ERET:
        n->cls = CLS_ERET;
        n->exit_sink = 1;
        break;
    case ARM64_INS_BRK:
    case ARM64_INS_HLT:
    case ARM64_INS_UDF:
        n->cls = CLS_TRAP;
        n->exit_sink = 1;
        break;
    case ARM64_INS_BL:
        /* A direct call only needs its target kept; the checked entry rejects
         * it to keep the analysed region call-free, while the legacy entry
         * (legacy_allow_call) relocates it exactly as it always did. */
        if (!allow_call) {
            n->unsupported = 1;
            break;
        }
        n->cls = CLS_BL;
        n->has_target = 1;
        n->target_off = (int32_t)IMM26_OFFSET(word);
        break;
    case ARM64_INS_BLR:
    case ARM64_INS_BLRAA:
    case ARM64_INS_BLRAAZ:
    case ARM64_INS_BLRAB:
    case ARM64_INS_BLRABZ:
    case ARM64_INS_BR:
    case ARM64_INS_BRAA:
    case ARM64_INS_BRAAZ:
    case ARM64_INS_BRAB:
    case ARM64_INS_BRABZ:
        /* Indirect calls/branches have no target the trampoline could keep. */
        n->unsupported = 1;
        break;
    case ARM64_INS_LDR:
    case ARM64_INS_LDRSW:
        if ((word & 0x20000000u) == 0) {
            n->cls = CLS_LDR_LIT;
            n->target_off = (int32_t)IMM19_OFFSET(word);
        } else {
            n->cls = CLS_OTHER;
        }
        break;
    case ARM64_INS_PRFM:
        if ((word & 0x20000000u) == 0) {
            n->cls = CLS_PRFM_LIT;
            n->target_off = (int32_t)IMM19_OFFSET(word);
        } else {
            n->cls = CLS_OTHER;
        }
        break;
    default:
        n->cls = CLS_OTHER;
        break;
    }

    funchook_disasm_cleanup(&disasm);

    switch (n->cls) {
    case CLS_B:
        n->fallthrough = 0;
        break;
    case CLS_BCOND:
    case CLS_CB:
    case CLS_TB:
    case CLS_BL:
        n->fallthrough = 1;
        break;
    case CLS_RET:
    case CLS_ERET:
    case CLS_TRAP:
        n->fallthrough = 0;
        break;
    default:
        if (!n->unsupported) {
            n->fallthrough = 1;
        }
        break;
    }
    return 0;
}

static uint32_t node_out_live(const lnode_t *n, const lnode_t *nodes, uint32_t exit_live)
{
    uint32_t out = 0;

    if (n->has_target) {
        out |= n->target_internal ? nodes[n->target_node].live_in : exit_live;
    }
    if (n->fallthrough) {
        out |= n->ft_internal ? nodes[n->ft_node].live_in : exit_live;
    }
    if (n->exit_sink) {
        out |= exit_live;
    }
    return out & LIVE_MASK;
}

static void solve_liveness(lnode_t *nodes, size_t count, uint32_t exit_live)
{
    size_t i;
    int changed;
    int iter;

    for (i = 0; i < count; i++) {
        nodes[i].live_in = 0;
        nodes[i].live_out = 0;
    }
    /* Least fixpoint; back edges make a single reverse sweep insufficient. */
    for (iter = 0; iter <= (int)count; iter++) {
        changed = 0;
        for (i = 0; i < count; i++) {
            uint32_t out = node_out_live(&nodes[i], nodes, exit_live);
            uint32_t in = nodes[i].reads | (out & ~nodes[i].writes & LIVE_MASK);
            in &= LIVE_MASK;
            if (in != nodes[i].live_in || out != nodes[i].live_out) {
                nodes[i].live_in = in;
                nodes[i].live_out = out;
                changed = 1;
            }
        }
        if (!changed) {
            break;
        }
    }
}

static int pick_reg(funchook_t *funchook, uint32_t available, uint32_t *regno)
{
    uint32_t candidates = available & LIVE_MASK;
    uint32_t r;

    for (r = 9; r <= 15; r++) {
        if (candidates & (1u << r)) {
            *regno = r;
            return 0;
        }
    }
    funchook_set_error_message(funchook, "All caller-saved registers are used.");
    return FUNCHOOK_ERROR_NO_AVAILABLE_REGISTERS;
}

/* Absolute address of the instruction at byte offset `off` from func. */
static uintptr_t node_pc(const emit_ctx_t *ctx, const lnode_t *n)
{
    return ctx->func_addr + (uintptr_t)(intptr_t)n->off;
}

static int emit_word(emit_ctx_t *ctx, uint32_t word)
{
    if (ctx->dst >= ctx->base + LITERAL_POOL_OFFSET) {
        funchook_set_error_message(ctx->funchook, "Generated trampoline is too large.");
        return FUNCHOOK_ERROR_INTERNAL_ERROR;
    }
    *(ctx->dst++) = word;
    return 0;
}

/*
 * Emit "ldr <regno>, <literal slot>" and store addr into the next slot of the
 * literal pool.  The pool sits at the fixed LITERAL_POOL_OFFSET used by the
 * existing trampoline layout, so the continuation address stays where callers
 * expect it.
 */
static int emit_ldr_addr(emit_ctx_t *ctx, uint32_t regno, uintptr_t addr)
{
    uintptr_t slot;
    int64_t delta;
    size_t value = (size_t)addr;

    if (ctx->pool_used >= (uint32_t)LITERAL_POOL_NUM) {
        funchook_set_error_message(ctx->funchook, "Generated literal pool is too large.");
        return FUNCHOOK_ERROR_INTERNAL_ERROR;
    }
    slot = (uintptr_t)ctx->base + (uintptr_t)(LITERAL_POOL_OFFSET + 2 * ctx->pool_used) * sizeof(insn_t);
    delta = ((int64_t)slot - (int64_t)(uintptr_t)ctx->dst) / (int64_t)sizeof(insn_t);
    if (delta < -(int64_t)(1 << 18) || delta >= (int64_t)(1 << 18)) {
        funchook_set_error_message(ctx->funchook, "Literal pool is out of reach.");
        return FUNCHOOK_ERROR_INTERNAL_ERROR;
    }
    memcpy((void*)(size_t)slot, &value, sizeof(value));
    ctx->pool_used++;
    return emit_word(ctx, 0x58000000u | (((uint32_t)delta & 0x7FFFFu) << 5) | (regno & 31u));
}

/* Load an absolute address into a scratch register and branch to it. */
static int emit_abs_jump(emit_ctx_t *ctx, uintptr_t target, uint32_t available, int is_call)
{
    uint32_t regno;
    int rv = pick_reg(ctx->funchook, available, &regno);
    if (rv != 0) {
        return rv;
    }
    rv = emit_ldr_addr(ctx, regno, target);
    if (rv != 0) {
        return rv;
    }
    /* br xN (or blr xN, kept for symmetry with the original layout) */
    return emit_word(ctx, 0xD61F0000u | (is_call ? 0x00200000u : 0u) | TO_RN(regno));
}

/*
 * Emit the relocated copy of one of the instructions that the patch region
 * overwrites.  Reached instructions beyond the patch region are analysed for
 * liveness but not emitted; control reaches them in the original code.
 * "terminal" reports that this expansion does not fall through, i.e. that no
 * continuation jump follows it.
 */
static int emit_node(emit_ctx_t *ctx, const lnode_t *n, int *terminal)
{
    uint32_t word = n->word;
    uintptr_t target;
    uint32_t regno;
    int rv;

    *terminal = 0;
    switch (n->cls) {
    case CLS_OTHER:
        return emit_word(ctx, word);
    case CLS_RET:
    case CLS_ERET:
    case CLS_TRAP:
        *terminal = 1;
        return emit_word(ctx, word);
    case CLS_ADR:
        /* ADR is PC-relative to its own address, not to func. */
        target = node_pc(ctx, n) + (uintptr_t)(intptr_t)n->target_off;
        return emit_ldr_addr(ctx, RD_REGNO(word), target);
    case CLS_ADRP:
        /* ADR Page: 4KiB page of this instruction plus the scaled immhi/immlo. */
        target = (ROUND_DOWN(node_pc(ctx, n), 4096)
                  + (uintptr_t)((int64_t)n->target_off << 12));
        return emit_ldr_addr(ctx, RD_REGNO(word), target);
    case CLS_LDR_LIT:
    case CLS_PRFM_LIT:
        /* The literal's destination is dead at this point when the flow does
         * not read it afterwards; the live set decides, so a dead Rt (or any
         * other dead register) can hold the literal address. */
        rv = pick_reg(ctx->funchook, ~n->live_in, &regno);
        if (rv != 0) {
            return rv;
        }
        target = node_pc(ctx, n) + (uintptr_t)(intptr_t)n->target_off;
        rv = emit_ldr_addr(ctx, regno, target);
        if (rv != 0) {
            return rv;
        }
        switch (word >> 24) {
        case 0x18: /* LDR <Wt>, <label> */
            return emit_word(ctx, 0xB9400000u | TO_RN(regno) | RD_REGNO(word));
        case 0x58: /* LDR <Xt>, <label> */
            return emit_word(ctx, 0xF9400000u | TO_RN(regno) | RD_REGNO(word));
        case 0x98: /* LDRSW <Xt>, <label> */
            return emit_word(ctx, 0xB9800000u | TO_RN(regno) | RD_REGNO(word));
        case 0x1C: /* LDR <St>, <label> */
            return emit_word(ctx, 0xBD400000u | TO_RN(regno) | RD_REGNO(word));
        case 0x5C: /* LDR <Dt>, <label> */
            return emit_word(ctx, 0xFD400000u | TO_RN(regno) | RD_REGNO(word));
        case 0x9C: /* LDR <Qt>, <label> */
            return emit_word(ctx, 0x3DC00000u | TO_RN(regno) | RD_REGNO(word));
        case 0xD8: /* PRFM <prfop>, <label> */
            return emit_word(ctx, 0xF9800000u | TO_RN(regno) | RD_REGNO(word));
        default:
            funchook_set_error_message(ctx->funchook, "Unknown literal load: 0x%08x", word);
            return FUNCHOOK_ERROR_INTERNAL_ERROR;
        }
    case CLS_BL:
        /* blr xN after loading the call target; the link register write is the
         * original call's own effect, so the scratch choice only has to keep
         * values live after the call. */
        target = node_pc(ctx, n) + (uintptr_t)(intptr_t)n->target_off;
        return emit_abs_jump(ctx, target, ~n->live_out, 1);
    case CLS_B:
        target = node_pc(ctx, n) + (uintptr_t)(intptr_t)n->target_off;
        *terminal = 1;
        /* The values live after the branch are exactly the live set of its
         * successor, so dead registers - even ones read by this branch - may
         * carry the target address. */
        return emit_abs_jump(ctx, target, ~n->live_out, 0);
    case CLS_BCOND:
    case CLS_CB:
    case CLS_TB: {
        uint32_t skip;
        target = node_pc(ctx, n) + (uintptr_t)(intptr_t)n->target_off;
        rv = pick_reg(ctx->funchook, ~n->live_out, &regno);
        if (rv != 0) {
            return rv;
        }
        if (n->cls == CLS_BCOND) {
            /* Invert the low condition bit and skip the two-word jump below;
             * every AArch64 condition code has its inverse in the low bit. */
            skip = (word & ~IMM19_MASK & ~0x1Fu) | ((word ^ 1u) & 0xFu) | (3u << 5);
        } else if (n->cls == CLS_CB) {
            /* CBZ <-> CBNZ: toggle the operation bit. */
            skip = (IMM19_CLEAR(word) | (3u << 5)) ^ (1u << 24);
        } else {
            /* TBZ <-> TBNZ: toggle the operation bit. */
            skip = (IMM14_CLEAR(word) | (3u << 5)) ^ (1u << 24);
        }
        rv = emit_word(ctx, skip);
        if (rv != 0) {
            return rv;
        }
        rv = emit_ldr_addr(ctx, regno, target);
        if (rv != 0) {
            return rv;
        }
        return emit_word(ctx, 0xD61F0000u | TO_RN(regno));
    }
    default:
        funchook_set_error_message(ctx->funchook, "Unhandled instruction class.");
        return FUNCHOOK_ERROR_INTERNAL_ERROR;
    }
}

static int emit_continuation(emit_ctx_t *ctx, uintptr_t target, uint32_t live_after)
{
    uint32_t regno;
    int rv = pick_reg(ctx->funchook, ~live_after, &regno);
    if (rv != 0) {
        return rv;
    }
    rv = emit_ldr_addr(ctx, regno, target);
    if (rv != 0) {
        return rv;
    }
    return emit_word(ctx, 0xD61F0000u | TO_RN(regno));
}

#define SET_DECODE_ERROR(f, off, word, what) \
    do { \
        if ((f) != NULL) { \
            funchook_set_error_message((f), "%s at instruction offset 0x%x: 0x%08x", \
                                       (what), (unsigned)(off), (unsigned)(word)); \
        } \
    } while (0)

/*
 * Recover the control-flow reachable instructions from func[0].  Only branches
 * we follow (B, B.cond, CBZ/CBNZ, TBZ/TBNZ) define edges; RET, traps, the
 * region end and any branch leaving the region are exits and inherit
 * exit_live.  Unreachable bytes are never decoded, so data between reachable
 * instructions is allowed.
 */
static int build_graph(funchook_t *funchook, const insn_t *func, size_t region_words,
                       int allow_call, lnode_t *nodes, size_t *node_count, int32_t *node_at)
{
    int32_t queue[ANALYSIS_MAX_NODES];
    size_t head = 0, tail = 0;
    int32_t region_bytes = (int32_t)(region_words * sizeof(insn_t));
    int rv;
    size_t i;

    for (i = 0; i < ANALYSIS_MAX_WORDS; i++) {
        node_at[i] = -1;
    }
    *node_count = 0;

    memset(&nodes[0], 0, sizeof(nodes[0]));
    rv = decode_node(funchook, func, 0, allow_call, &nodes[0]);
    if (rv != 0) {
        SET_DECODE_ERROR(funchook, 0, func[0], "Could not decode instruction");
        return FUNCHOOK_ERROR_DISASSEMBLY;
    }
    node_at[0] = 0;
    *node_count = 1;
    queue[tail++] = 0;

    while (head < tail) {
        int32_t idx = queue[head++];
        lnode_t *n = &nodes[idx];

        if (n->unsupported) {
            SET_DECODE_ERROR(funchook, n->off, n->word,
                             "Unsupported instruction (BL/BLR/BR or unknown register usage)");
            return FUNCHOOK_ERROR_DISASSEMBLY;
        }
        if (n->has_target) {
            int32_t t = n->target_off;
            if (t >= 0 && t < region_bytes) {
                int32_t child;
                if (t == 0 || t == (int32_t)sizeof(insn_t)) {
                    /* An internal edge back into the words the patch region
                     * overwrites; remapping them into the trampoline is out of
                     * scope. */
                    if (funchook != NULL) {
                        funchook_set_error_message(funchook,
                            "Branch from instruction offset 0x%x targets relocated "
                            "instruction offset 0x%x", (unsigned)n->off, (unsigned)t);
                    }
                    return FUNCHOOK_ERROR_FOUND_BACK_JUMP;
                }
                if ((t % (int32_t)sizeof(insn_t)) != 0) {
                    SET_DECODE_ERROR(funchook, n->off, n->word,
                                     "Branch target is not on an instruction boundary");
                    return FUNCHOOK_ERROR_DISASSEMBLY;
                }
                child = node_at[t / (int32_t)sizeof(insn_t)];
                if (child < 0) {
                    if (*node_count >= ANALYSIS_MAX_NODES) {
                        SET_DECODE_ERROR(funchook, n->off, n->word, "Analysis graph is too large");
                        return FUNCHOOK_ERROR_DISASSEMBLY;
                    }
                    memset(&nodes[*node_count], 0, sizeof(nodes[0]));
                    rv = decode_node(funchook, func, t, allow_call, &nodes[*node_count]);
                    if (rv != 0) {
                        SET_DECODE_ERROR(funchook, t, func[t / (int32_t)sizeof(insn_t)],
                                         "Could not decode branch target");
                        return FUNCHOOK_ERROR_DISASSEMBLY;
                    }
                    if (nodes[*node_count].unsupported) {
                        SET_DECODE_ERROR(funchook, t, nodes[*node_count].word,
                                         "Unsupported instruction at branch target");
                        return FUNCHOOK_ERROR_DISASSEMBLY;
                    }
                    child = (int32_t)*node_count;
                    node_at[t / (int32_t)sizeof(insn_t)] = child;
                    (*node_count)++;
                }
                n->target_internal = 1;
                n->target_node = child;
                if (!nodes[child].queued) {
                    nodes[child].queued = 1;
                    queue[tail++] = child;
                }
            } else {
                n->target_internal = 0;
            }
        }
        if (n->fallthrough) {
            int32_t ft = n->off + (int32_t)sizeof(insn_t);
            n->ft_off = ft;
            if (ft < region_bytes) {
                int32_t child = node_at[ft / (int32_t)sizeof(insn_t)];
                if (child < 0) {
                    if (*node_count >= ANALYSIS_MAX_NODES) {
                        SET_DECODE_ERROR(funchook, n->off, n->word, "Analysis graph is too large");
                        return FUNCHOOK_ERROR_DISASSEMBLY;
                    }
                    memset(&nodes[*node_count], 0, sizeof(nodes[0]));
                    rv = decode_node(funchook, func, ft, allow_call, &nodes[*node_count]);
                    if (rv != 0) {
                        SET_DECODE_ERROR(funchook, ft, func[ft / (int32_t)sizeof(insn_t)],
                                         "Could not decode fall-through instruction");
                        return FUNCHOOK_ERROR_DISASSEMBLY;
                    }
                    if (nodes[*node_count].unsupported) {
                        SET_DECODE_ERROR(funchook, ft, nodes[*node_count].word,
                                         "Unsupported instruction on fall-through path");
                        return FUNCHOOK_ERROR_DISASSEMBLY;
                    }
                    child = (int32_t)*node_count;
                    node_at[ft / (int32_t)sizeof(insn_t)] = child;
                    (*node_count)++;
                }
                n->ft_internal = 1;
                n->ft_node = child;
                if (!nodes[child].queued) {
                    nodes[child].queued = 1;
                    queue[tail++] = child;
                }
            } else {
                n->ft_internal = 0;
            }
        }
    }
    return 0;
}

int arm64_liveness_reachable_regs(funchook_t *funchook, const insn_t *func,
                                  size_t code_size, uint32_t *reads,
                                  uint32_t *writes)
{
    lnode_t nodes[ANALYSIS_MAX_NODES];
    int32_t node_at[ANALYSIS_MAX_WORDS];
    size_t node_count = 0;
    size_t region_words;
    size_t i;
    uint32_t r = 0, w = 0;
    int rv;

    if (reads == NULL) {
        return FUNCHOOK_ERROR_INTERNAL_ERROR;
    }
    *reads = 0;
    if (writes != NULL) {
        *writes = 0;
    }
    if (func == NULL || code_size == 0 || (code_size % sizeof(insn_t)) != 0 ||
        code_size < 2 * sizeof(insn_t)) {
        return FUNCHOOK_ERROR_INTERNAL_ERROR;
    }
    region_words = code_size / sizeof(insn_t);
    if (region_words > ANALYSIS_MAX_WORDS) {
        region_words = ANALYSIS_MAX_WORDS;
    }
    rv = build_graph(funchook, func, region_words, 1, nodes, &node_count, node_at);
    if (rv != 0) {
        return rv;
    }
    for (i = 0; i < node_count; i++) {
        r |= nodes[i].reads;
        w |= nodes[i].writes;
    }
    *reads = r & LIVE_MASK;
    if (writes != NULL) {
        *writes = w & LIVE_MASK;
    }
    return 0;
}

static int make_trampoline_impl(funchook_t *funchook, ip_displacement_t *disp,
                                const insn_t *func, size_t code_size, uint32_t exit_live,
                                int allow_call, insn_t *trampoline, size_t *trampoline_size)
{
    lnode_t nodes[ANALYSIS_MAX_NODES];
    int32_t node_at[ANALYSIS_MAX_WORDS];
    size_t node_count = 0;
    size_t region_words;
    emit_ctx_t ctx;
    int rv = 0;
    int terminal = 0;

    if (trampoline_size != NULL) {
        *trampoline_size = 0;
    }
    if (disp != NULL) {
        memset(disp, 0, sizeof(*disp));
    }
    if (funchook == NULL || func == NULL || trampoline == NULL || trampoline_size == NULL) {
        return FUNCHOOK_ERROR_INTERNAL_ERROR;
    }
    if (code_size == 0 || (code_size % sizeof(insn_t)) != 0 ||
        code_size < 2 * sizeof(insn_t)) {
        funchook_set_error_message(funchook,
                                   "code_size must be a non-zero multiple of 4 covering at least "
                                   "two instructions (got %lu)", (unsigned long)code_size);
        return FUNCHOOK_ERROR_INTERNAL_ERROR;
    }
    if (((uintptr_t)func & (sizeof(insn_t) - 1)) != 0) {
        funchook_set_error_message(funchook, "func is not aligned to an instruction boundary.");
        return FUNCHOOK_ERROR_INTERNAL_ERROR;
    }
    exit_live &= LIVE_MASK;
    region_words = code_size / sizeof(insn_t);
    if (region_words > ANALYSIS_MAX_WORDS) {
        region_words = ANALYSIS_MAX_WORDS;
    }

    rv = build_graph(funchook, func, region_words, allow_call, nodes, &node_count, node_at);
    if (rv != 0) {
        return rv;
    }
    solve_liveness(nodes, node_count, exit_live);

    /* Only touch the caller's output buffer once analysis has succeeded. */
    memset(trampoline, 0, TRAMPOLINE_BYTE_SIZE);
    ctx.funchook = funchook;
    ctx.func_addr = (uintptr_t)func;
    ctx.base = trampoline;
    ctx.dst = trampoline;
    ctx.pool_used = 0;

    /*
     * Relocate the instructions the patch region overwrites.  The first one is
     * always emitted.  A second one is emitted when the first expansion falls
     * through to it (branches, calls and returns that leave the region end the
     * trampoline).  After the last relocated instruction the trampoline
     * continues at its fall-through point, using that point's live set - not
     * the scratch registers chosen along the way.
     */
    rv = emit_node(&ctx, &nodes[0], &terminal);
    if (rv == 0 && !terminal) {
        uintptr_t resume;
        uint32_t live_after;

        if (nodes[0].ft_internal) {
            lnode_t *second = &nodes[nodes[0].ft_node];
            rv = emit_node(&ctx, second, &terminal);
            if (rv != 0) {
                return rv;
            }
            resume = ctx.func_addr + (uintptr_t)(intptr_t)second->ft_off;
            live_after = second->ft_internal ? nodes[second->ft_node].live_in : exit_live;
        } else {
            resume = ctx.func_addr + (uintptr_t)(intptr_t)nodes[0].ft_off;
            live_after = exit_live;
        }
        if (!terminal) {
            rv = emit_continuation(&ctx, resume, live_after);
            if (rv != 0) {
                return rv;
            }
        }
    }
    if (rv != 0) {
        return rv;
    }
    *trampoline_size = (size_t)(ctx.dst - trampoline);
    return 0;
}

int funchook_make_trampoline_checked(funchook_t *funchook, ip_displacement_t *disp,
                                     const insn_t *func, size_t code_size,
                                     uint32_t exit_live, insn_t *trampoline,
                                     size_t *trampoline_size)
{
    return make_trampoline_impl(funchook, disp, func, code_size, exit_live, 0,
                                trampoline, trampoline_size);
}

int arm64_liveness_make_legacy(funchook_t *funchook, ip_displacement_t *disp,
                               const insn_t *func, insn_t *trampoline,
                               size_t *trampoline_size)
{
    size_t code_size = (size_t)MAX_INSN_CHECK_SIZE * sizeof(insn_t);
    uint32_t reads = 0, writes = 0;
    int rv = arm64_liveness_reachable_regs(funchook, func, code_size, &reads, &writes);
    if (rv != 0) {
        if (trampoline_size != NULL) {
            *trampoline_size = 0;
        }
        return rv;
    }
    /*
     * Preserve the historical acceptance behaviour of funchook_make_trampoline():
     * every x9..x15 value the reachable instructions read is treated as live at
     * the exit (the old "exclude every register seen so far" selection) and
     * direct calls stay relocatable.
     */
    return make_trampoline_impl(funchook, disp, func, code_size, reads, 1,
                                trampoline, trampoline_size);
}
