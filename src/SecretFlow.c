/***************************************************************************************************

  Zydis Secret Flow Analysis - label transfer, fixed point and public API

  This translation unit implements the byte-per-lane secret-label semantics from
  task_support/contract.md, the joint monotone fixed point over block entry
  states and post-dominator control labels, and the owned report assembly plus
  the public ZydisSecretFlowAnalyze / ZydisSecretFlowFree entry points.

  No machine code is executed; Zydis is only used to decode and to read the
  decoded register/flag access information.

***************************************************************************************************/

#include "SecretFlowInternal.h"

#include <stdlib.h>
#include <string.h>

/* ============================================================================================== */
/* State helpers                                                                                  */
/* ============================================================================================== */

static void sf_state_copy(SFState* dst, const SFState* src)
{
    memcpy(dst->gpr, src->gpr, sizeof(dst->gpr));
    memcpy(dst->flg, src->flg, sizeof(dst->flg));
    dst->undef = src->undef;
}

/* Union `src` into `dst` at a control-flow merge. GPR bytes and defined flags
 * take the label union; a flag undefined on either incoming path stays marked
 * undefined with a zero label word (the read check uses the undef mask).
 * Returns ZYAN_TRUE if the stored merged state changed. */
static ZyanBool sf_state_merge(SFState* dst, const SFState* src)
{
    ZyanBool changed = ZYAN_FALSE;
    for (int r = 0; r < SF_GPR_SLOTS; ++r)
    {
        for (int b = 0; b < SF_BYTE_LANES; ++b)
        {
            ZyanU64 merged = dst->gpr[r][b] | src->gpr[r][b];
            if (merged != dst->gpr[r][b])
            {
                dst->gpr[r][b] = merged;
                changed = ZYAN_TRUE;
            }
        }
    }

    ZyanU8 undef = (ZyanU8)(dst->undef | src->undef);
    if (undef != dst->undef)
    {
        dst->undef = undef;
        changed = ZYAN_TRUE;
    }

    for (int f = 0; f < SF_FLAG_COUNT; ++f)
    {
        if ((dst->undef & (1u << f)) != 0)
        {
            if (dst->flg[f] != 0)
            {
                dst->flg[f] = 0;
                changed = ZYAN_TRUE;
            }
        }
        else
        {
            ZyanU64 merged = dst->flg[f] | src->flg[f];
            if (merged != dst->flg[f])
            {
                dst->flg[f] = merged;
                changed = ZYAN_TRUE;
            }
        }
    }
    return changed;
}

/* Union of all accessed byte labels of a register layout (coarse flag/LEA input). */
static ZyanU64 sf_reg_all_labels(const SFState* st, ZydisRegister reg)
{
    int slot, off, width;
    if (!sf_reg_layout(reg, &slot, &off, &width))
    {
        return 0;
    }
    ZyanU64 l = 0;
    for (int k = 0; k < width; ++k)
    {
        l |= st->gpr[slot][off + k];
    }
    return l;
}

/*
 * Applies the universal write rule: every explicitly written destination byte
 * receives its data-derived labels union the block control label. A 32-bit
 * register write zero-extends, so bytes 4..7 of the architectural GPR contain
 * only the control label (the write itself happens under control).
 */
static void sf_write_lanes(SFState* st, int slot, int off, int width,
    const ZyanU64 data[SF_BYTE_LANES], ZyanU64 control)
{
    for (int k = 0; k < width; ++k)
    {
        st->gpr[slot][off + k] = data[k] | control;
    }
    if (width == 4 && off == 0)
    {
        for (int k = 4; k < SF_BYTE_LANES; ++k)
        {
            st->gpr[slot][k] = control;
        }
    }
}

/* Effective-address labels from base/index actual used bytes; RIP/displacement
 * are public. Does NOT include block control (callers add it for events). */
static ZyanU64 sf_addr_reg_labels(const SFState* st, const ZydisDecodedOperand* mop)
{
    const ZydisDecodedOperandMem* mem = &mop->mem;
    ZyanU64 l = 0;
    if (mem->base != ZYDIS_REGISTER_NONE &&
        mem->base != ZYDIS_REGISTER_RIP &&
        mem->base != ZYDIS_REGISTER_EIP &&
        mem->base != ZYDIS_REGISTER_IP)
    {
        l |= sf_reg_all_labels(st, mem->base);
    }
    if (mem->index != ZYDIS_REGISTER_NONE)
    {
        l |= sf_reg_all_labels(st, mem->index);
    }
    return l;
}

/* Branch/condition label: the flags the instruction actually tests plus the
 * point's control. Reading an undefined tracked flag is an explicit failure. */
static ZyanStatus sf_condition_label(SFAnalysis* a, const SFInstr* in, const SFState* st,
    ZyanU64 control, ZyanU64* out)
{
    ZyanU64 l = control;
    ZyanU32 tested = in->dec.cpu_flags->tested;
    for (int f = 0; f < SF_FLAG_COUNT; ++f)
    {
        if ((tested & sf_flag_cpu_mask(f)) != 0)
        {
            if ((st->undef & (1u << f)) != 0)
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
            }
            l |= st->flg[f];
        }
    }
    *out = l;
    return ZYAN_STATUS_SUCCESS;
}

/* Looks up caller-provided per-byte labels for a MOV load at `offset`. */
static const SFLoadMark* sf_find_load_mark(const SFAnalysis* a, ZyanUSize offset)
{
    for (ZyanUSize i = 0; i < a->load_mark_count; ++i)
    {
        if (a->load_marks[i].offset == offset)
        {
            return &a->load_marks[i];
        }
    }
    return ZYAN_NULL;
}

/* Immediate byte value at relative byte position `k` of the encoded immediate
 * as presented by Zydis (sign-extended for sign-extended imm8 forms). */
static ZyanU8 sf_imm_byte(const ZydisDecodedOperand* imm, int k)
{
    return (ZyanU8)((imm->imm.value.u >> (8 * k)) & 0xFFu);
}

/* ============================================================================================== */
/* Instruction transfer                                                                           */
/* ============================================================================================== */

static ZyanStatus sf_exec_mov(SFAnalysis* a, const SFInstr* in, SFState* st,
    ZyanU64 control, SFEventVec* events)
{
    const ZydisDecodedOperand* o0 = &in->ops[0];
    const ZydisDecodedOperand* o1 = &in->ops[1];

    if (o0->type == ZYDIS_OPERAND_TYPE_REGISTER &&
        o1->type == ZYDIS_OPERAND_TYPE_REGISTER)
    {
        int ds, doff, dw;
        int ss, soff, sw;
        if (!sf_reg_layout(o0->reg.value, &ds, &doff, &dw) ||
            !sf_reg_layout(o1->reg.value, &ss, &soff, &sw))
        {
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
        }
        ZyanU64 data[SF_BYTE_LANES] = {0};
        for (int k = 0; k < dw; ++k)
        {
            if (k < sw)
            {
                data[k] = st->gpr[ss][soff + k];
            }
        }
        sf_write_lanes(st, ds, doff, dw, data, control);
        return ZYAN_STATUS_SUCCESS;
    }

    if (o0->type == ZYDIS_OPERAND_TYPE_REGISTER &&
        o1->type == ZYDIS_OPERAND_TYPE_IMMEDIATE)
    {
        int ds, doff, dw;
        if (!sf_reg_layout(o0->reg.value, &ds, &doff, &dw))
        {
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
        }
        ZyanU64 data[SF_BYTE_LANES] = {0}; /* constants are public */
        sf_write_lanes(st, ds, doff, dw, data, control);
        return ZYAN_STATUS_SUCCESS;
    }

    if (o0->type == ZYDIS_OPERAND_TYPE_REGISTER &&
        o1->type == ZYDIS_OPERAND_TYPE_MEMORY)
    {
        /* MOV load: address event first (address labels never include the value). */
        ZyanU64 addr = sf_addr_reg_labels(st, o1) | control;
        if (events != ZYAN_NULL && addr != 0)
        {
            ZYAN_CHECK(sf_event_push(events, in->offset, ZYDIS_SECRET_LOAD_ADDRESS, addr));
        }

        int ds, doff, dw;
        if (!sf_reg_layout(o0->reg.value, &ds, &doff, &dw))
        {
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
        }
        ZyanU64 data[SF_BYTE_LANES] = {0};
        const SFLoadMark* mark = sf_find_load_mark(a, in->offset);
        if (mark != ZYAN_NULL)
        {
            for (int k = 0; k < dw; ++k)
            {
                data[k] = mark->labels[k];
            }
        }
        /* Unlisted loads are public per byte (data stays zero). */
        sf_write_lanes(st, ds, doff, dw, data, control);
        return ZYAN_STATUS_SUCCESS;
    }

    if (o0->type == ZYDIS_OPERAND_TYPE_MEMORY &&
        (o1->type == ZYDIS_OPERAND_TYPE_REGISTER ||
         o1->type == ZYDIS_OPERAND_TYPE_IMMEDIATE))
    {
        /* MOV store: observe the address only; no memory write-read model. */
        ZyanU64 addr = sf_addr_reg_labels(st, o0) | control;
        if (events != ZYAN_NULL && addr != 0)
        {
            ZYAN_CHECK(sf_event_push(events, in->offset, ZYDIS_SECRET_STORE_ADDRESS, addr));
        }
        return ZYAN_STATUS_SUCCESS;
    }

    return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
}

static ZyanStatus sf_exec_extend(SFAnalysis* a, const SFInstr* in, SFState* st,
    ZyanU64 control)
{
    const ZydisDecodedOperand* o0 = &in->ops[0];
    const ZydisDecodedOperand* o1 = &in->ops[1];
    int ds, doff, dw;
    int ss, soff, sw;
    if (!sf_reg_layout(o0->reg.value, &ds, &doff, &dw) ||
        !sf_reg_layout(o1->reg.value, &ss, &soff, &sw))
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
    }

    ZyanU64 data[SF_BYTE_LANES] = {0};
    if (in->mnemonic == ZYDIS_MNEMONIC_MOVZX)
    {
        for (int k = 0; k < sw && k < dw; ++k)
        {
            data[k] = st->gpr[ss][soff + k];
        }
        /* Extension bytes stay public (zero). */
    }
    else
    {
        /* MOVSX / MOVSXD: extension bytes take the source highest byte label. */
        ZyanU64 top = st->gpr[ss][soff + sw - 1];
        for (int k = 0; k < sw && k < dw; ++k)
        {
            data[k] = st->gpr[ss][soff + k];
        }
        for (int k = sw; k < dw; ++k)
        {
            data[k] = top;
        }
    }
    sf_write_lanes(st, ds, doff, dw, data, control);
    return ZYAN_STATUS_SUCCESS;
}

static ZyanStatus sf_exec_lea(SFAnalysis* a, const SFInstr* in, SFState* st,
    ZyanU64 control)
{
    const ZydisDecodedOperand* o0 = &in->ops[0];
    const ZydisDecodedOperand* o1 = &in->ops[1];
    int ds, doff, dw;
    if (!sf_reg_layout(o0->reg.value, &ds, &doff, &dw))
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
    }
    ZyanU64 addr_labels = sf_addr_reg_labels(st, o1);
    /* LEA is address arithmetic, not a memory access: every result byte takes
     * the union of the actually used base/index bytes. */
    ZyanU64 data[SF_BYTE_LANES];
    for (int k = 0; k < SF_BYTE_LANES; ++k)
    {
        data[k] = addr_labels;
    }
    sf_write_lanes(st, ds, doff, dw, data, control);
    return ZYAN_STATUS_SUCCESS;
}

/*
 * Computes the per-byte data labels of an ADD/SUB/AND/OR/XOR/TEST result
 * (without the instruction control merge). For register sources this is the
 * position-corresponding union of old destination and source bytes; immediate
 * bytes are public except the contract's whole-byte constant clearing rules.
 */
static void sf_logic_result_bytes(const SFInstr* in, const SFState* st,
    int ds, int doff, int dw, const ZydisDecodedOperand* src,
    ZyanU64 data[SF_BYTE_LANES])
{
    for (int k = 0; k < SF_BYTE_LANES; ++k)
    {
        data[k] = 0;
    }

    ZyanBool same_reg = ZYAN_FALSE;
    int ss = -1, soff = 0, sw = 0;
    if (src->type == ZYDIS_OPERAND_TYPE_REGISTER)
    {
        if (src->reg.value == in->ops[0].reg.value)
        {
            same_reg = ZYAN_TRUE;
        }
        sf_reg_layout(src->reg.value, &ss, &soff, &sw);
    }

    if (in->mnemonic == ZYDIS_MNEMONIC_XOR && same_reg)
    {
        /* XOR same register yields a deterministic public zero. */
        return;
    }

    for (int k = 0; k < dw; ++k)
    {
        ZyanU64 v = st->gpr[ds][doff + k]; /* old destination (read-write) */
        if (src->type == ZYDIS_OPERAND_TYPE_REGISTER && k < sw)
        {
            v |= st->gpr[ss][soff + k];
        }
        data[k] = v;
    }

    if (src->type == ZYDIS_OPERAND_TYPE_IMMEDIATE)
    {
        for (int k = 0; k < dw; ++k)
        {
            ZyanU8 ib = sf_imm_byte(src, k);
            if (in->mnemonic == ZYDIS_MNEMONIC_AND && ib == 0x00)
            {
                /* AND with a whole zero byte forces that result byte to zero;
                 * the control merge (applied later) is unaffected. */
                data[k] = 0;
            }
            else if (in->mnemonic == ZYDIS_MNEMONIC_OR && ib == 0xFF)
            {
                /* OR with a whole 0xFF byte forces that result byte to 255. */
                data[k] = 0;
            }
        }
    }
}

/* Updates the six tracked flags for ADD/SUB/CMP (all modified and defined). */
static void sf_update_arith_flags(SFState* st, const SFInstr* in,
    int ds, int doff, int dw, const ZydisDecodedOperand* src, ZyanU64 control)
{
    ZyanU64 all = 0;
    for (int k = 0; k < dw; ++k)
    {
        all |= st->gpr[ds][doff + k];
    }
    if (src->type == ZYDIS_OPERAND_TYPE_REGISTER)
    {
        all |= sf_reg_all_labels(st, src->reg.value);
    }
    /* Immediate inputs are public constants. */
    for (int f = 0; f < SF_FLAG_COUNT; ++f)
    {
        st->flg[f] = all | control;
    }
    /* ADD/SUB/CMP define CF/PF/AF/ZF/SF/OF; no tracked flag stays undefined. */
    st->undef = 0;
    (void)in;
}

/* Updates flags for AND/OR/XOR/TEST: CF/OF deterministic public, PF/ZF/SF from
 * all result bytes, AF becomes undefined. */
static void sf_update_logic_flags(SFState* st, const ZyanU64 data[SF_BYTE_LANES],
    ZyanU64 control)
{
    ZyanU64 result_all = 0;
    for (int k = 0; k < SF_BYTE_LANES; ++k)
    {
        result_all |= data[k];
    }
    st->flg[SF_FLAG_CF] = control;          /* CF set to 0 */
    st->flg[SF_FLAG_OF] = control;         /* OF set to 0 */
    st->flg[SF_FLAG_PF] = result_all | control;
    st->flg[SF_FLAG_ZF] = result_all | control;
    st->flg[SF_FLAG_SF] = result_all | control;
    st->flg[SF_FLAG_AF] = 0;
    st->undef = (ZyanU8)(st->undef | (1u << SF_FLAG_AF));
}

static ZyanStatus sf_exec_arith(SFAnalysis* a, const SFInstr* in, SFState* st,
    ZyanU64 control)
{
    const ZydisDecodedOperand* o0 = &in->ops[0];
    const ZydisDecodedOperand* o1 = &in->ops[1];
    int ds, doff, dw;
    if (!sf_reg_layout(o0->reg.value, &ds, &doff, &dw))
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
    }

    const ZyanBool is_cmp = (in->mnemonic == ZYDIS_MNEMONIC_CMP);
    const ZyanBool is_test = (in->mnemonic == ZYDIS_MNEMONIC_TEST);
    const ZyanBool is_arith = (in->mnemonic == ZYDIS_MNEMONIC_ADD ||
                               in->mnemonic == ZYDIS_MNEMONIC_SUB || is_cmp);
    const ZyanBool is_logic = (in->mnemonic == ZYDIS_MNEMONIC_AND ||
                               in->mnemonic == ZYDIS_MNEMONIC_OR ||
                               in->mnemonic == ZYDIS_MNEMONIC_XOR || is_test);

    ZyanU64 data[SF_BYTE_LANES];
    sf_logic_result_bytes(in, st, ds, doff, dw, o1, data);

    if (is_arith)
    {
        sf_update_arith_flags(st, in, ds, doff, dw, o1, control);
        if (!is_cmp)
        {
            sf_write_lanes(st, ds, doff, dw, data, control);
        }
    }
    else if (is_logic)
    {
        sf_update_logic_flags(st, data, control);
        if (!is_test)
        {
            sf_write_lanes(st, ds, doff, dw, data, control);
        }
    }
    else
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
    }
    return ZYAN_STATUS_SUCCESS;
}

static ZyanStatus sf_exec_cmov(SFAnalysis* a, const SFInstr* in, SFState* st,
    ZyanU64 control)
{
    const ZydisDecodedOperand* o0 = &in->ops[0];
    const ZydisDecodedOperand* o1 = &in->ops[1];
    int ds, doff, dw;
    int ss, soff, sw;
    if (!sf_reg_layout(o0->reg.value, &ds, &doff, &dw) ||
        !sf_reg_layout(o1->reg.value, &ss, &soff, &sw))
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
    }
    ZyanU64 cond = 0;
    ZYAN_CHECK(sf_condition_label(a, in, st, control, &cond));

    ZyanU64 data[SF_BYTE_LANES];
    for (int k = 0; k < SF_BYTE_LANES; ++k)
    {
        data[k] = 0;
    }
    for (int k = 0; k < dw; ++k)
    {
        ZyanU64 v = st->gpr[ds][doff + k];                 /* old destination */
        if (k < sw)
        {
            v |= st->gpr[ss][soff + k];                    /* source */
        }
        v |= cond;                                          /* condition flags + control */
        data[k] = v;
    }
    /* For a 32-bit destination sf_write_lanes sets bytes 4..7 to control only. */
    sf_write_lanes(st, ds, doff, dw, data, control);
    return ZYAN_STATUS_SUCCESS;
}

static ZyanStatus sf_exec_setcc(SFAnalysis* a, const SFInstr* in, SFState* st,
    ZyanU64 control)
{
    const ZydisDecodedOperand* o0 = &in->ops[0];
    int ds, doff, dw;
    if (!sf_reg_layout(o0->reg.value, &ds, &doff, &dw) || dw != 1)
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
    }
    ZyanU64 cond = 0;
    ZYAN_CHECK(sf_condition_label(a, in, st, control, &cond));
    /* The SETcc byte takes only the condition flags (already including control). */
    st->gpr[ds][doff] = cond;
    return ZYAN_STATUS_SUCCESS;
}

/* Executes one instruction in place. For a Jcc `branch_label` receives the
 * branch label; events are appended only when `events` is non-null. */
static ZyanStatus sf_exec_instr(SFAnalysis* a, const SFInstr* in, SFState* st,
    ZyanU64 control, SFEventVec* events, ZyanU64* branch_label)
{
    if (branch_label != ZYAN_NULL)
    {
        *branch_label = 0;
    }

    switch (in->mnemonic)
    {
    case ZYDIS_MNEMONIC_NOP:
    case ZYDIS_MNEMONIC_RET:
    case ZYDIS_MNEMONIC_JMP:
        /* No architected label effect: RET does not model the implicit stack
         * read, and direct JMP only transfers control handled by the graph. */
        return ZYAN_STATUS_SUCCESS;

    case ZYDIS_MNEMONIC_JZ:
    case ZYDIS_MNEMONIC_JNZ:
    case ZYDIS_MNEMONIC_JB:
    case ZYDIS_MNEMONIC_JNB:
    case ZYDIS_MNEMONIC_JBE:
    case ZYDIS_MNEMONIC_JNBE:
    case ZYDIS_MNEMONIC_JL:
    case ZYDIS_MNEMONIC_JNL:
    case ZYDIS_MNEMONIC_JLE:
    case ZYDIS_MNEMONIC_JNLE:
    case ZYDIS_MNEMONIC_JO:
    case ZYDIS_MNEMONIC_JNO:
    case ZYDIS_MNEMONIC_JP:
    case ZYDIS_MNEMONIC_JNP:
    case ZYDIS_MNEMONIC_JS:
    case ZYDIS_MNEMONIC_JNS:
    {
        ZyanU64 label = 0;
        ZYAN_CHECK(sf_condition_label(a, in, st, control, &label));
        if (branch_label != ZYAN_NULL)
        {
            *branch_label = label;
        }
        if (events != ZYAN_NULL && label != 0)
        {
            ZYAN_CHECK(sf_event_push(events, in->offset, ZYDIS_SECRET_BRANCH, label));
        }
        return ZYAN_STATUS_SUCCESS;
    }

    case ZYDIS_MNEMONIC_MOV:
        return sf_exec_mov(a, in, st, control, events);

    case ZYDIS_MNEMONIC_MOVZX:
    case ZYDIS_MNEMONIC_MOVSX:
    case ZYDIS_MNEMONIC_MOVSXD:
        return sf_exec_extend(a, in, st, control);

    case ZYDIS_MNEMONIC_LEA:
        return sf_exec_lea(a, in, st, control);

    case ZYDIS_MNEMONIC_ADD:
    case ZYDIS_MNEMONIC_SUB:
    case ZYDIS_MNEMONIC_AND:
    case ZYDIS_MNEMONIC_OR:
    case ZYDIS_MNEMONIC_XOR:
    case ZYDIS_MNEMONIC_CMP:
    case ZYDIS_MNEMONIC_TEST:
        return sf_exec_arith(a, in, st, control);

    default:
        if (sf_is_cmov_mnemonic(in->mnemonic))
        {
            return sf_exec_cmov(a, in, st, control);
        }
        if (sf_is_setcc_mnemonic(in->mnemonic))
        {
            return sf_exec_setcc(a, in, st, control);
        }
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
    }
}

/* Runs every instruction of one block from `state` (mutated to exit state). */
static ZyanStatus sf_exec_block(SFAnalysis* a, ZyanUSize block_id, SFState* state,
    ZyanU64 control, ZyanU64* branch_label)
{
    const SFBlock* b = &a->blocks[block_id];
    for (ZyanUSize i = 0; i < b->instr_count; ++i)
    {
        ZyanU64 bl = 0;
        ZyanStatus st = sf_exec_instr(a, &b->instrs[i], state, control,
            ZYAN_NULL, &bl);
        if (ZYAN_FAILED(st))
        {
            return st;
        }
        if (branch_label != ZYAN_NULL)
        {
            *branch_label |= bl;
        }
    }
    return ZYAN_STATUS_SUCCESS;
}

/* ============================================================================================== */
/* Joint monotone fixed point                                                                     */
/* ============================================================================================== */

typedef struct SFBlockFlow_
{
    SFState entry;
    ZyanU64 control;
} SFBlockFlow;

static ZyanStatus sf_run_fixed_point(SFAnalysis* a, SFBlockFlow* flow)
{
    const ZyanUSize B = a->block_count;
    const ZydisSecretRequest* req = a->req;

    /* Seed the entry block from the request; all other blocks start bottom and
     * receive state only through reachable predecessors. */
    for (int r = 0; r < SF_GPR_SLOTS; ++r)
    {
        for (int b = 0; b < SF_BYTE_LANES; ++b)
        {
            flow[a->entry].entry.gpr[r][b] = req->gpr[r][b];
        }
    }
    for (int f = 0; f < SF_FLAG_COUNT; ++f)
    {
        flow[a->entry].entry.flg[f] = req->flags[f];
    }
    flow[a->entry].entry.undef = 0;
    flow[a->entry].control = 0;

    /* Dynamic worklist: a block may be re-enqueued whenever its entry state or
     * control label grows after it was processed. `queued` coalesces pending
     * duplicates; the vector itself grows with the total number of enqueues. */
    ZyanUSize* queue = ZYAN_NULL;
    ZyanUSize qcap = 0;
    ZyanUSize qlen = 0;
    ZyanUSize qhead = 0;
    ZyanBool* queued = (ZyanBool*)calloc(B, sizeof(ZyanBool));
    if (queued == ZYAN_NULL)
    {
        free(queue);
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY, (ZyanUSize)-1);
    }
#define SF_QUEUE_PUSH(block_id) do { \
        if (qlen == qcap) { \
            ZyanUSize new_cap = qcap == 0 ? 64 : qcap * 2; \
            ZyanUSize* qp = (ZyanUSize*)realloc(queue, new_cap * sizeof(ZyanUSize)); \
            if (qp == ZYAN_NULL) { free(queue); free(queued); \
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY, (ZyanUSize)-1); } \
            queue = qp; qcap = new_cap; \
        } \
        queue[qlen++] = (block_id); \
    } while (0)

    SF_QUEUE_PUSH(a->entry);
    queued[a->entry] = ZYAN_TRUE;

    while (qhead < qlen)
    {
        ZyanUSize b = queue[qhead++];
        queued[b] = ZYAN_FALSE;

        SFState exit_state;
        sf_state_copy(&exit_state, &flow[b].entry);
        ZyanU64 branch_label = 0;
        ZyanStatus st = sf_exec_block(a, b, &exit_state, flow[b].control, &branch_label);
        if (ZYAN_FAILED(st))
        {
            free(queue);
            free(queued);
            return st;
        }

        /* Data flow along canonical block edges (union at merges). */
        const SFBlock* blk = &a->blocks[b];
        for (ZyanUSize e = 0; e < blk->edge_count; ++e)
        {
            ZyanUSize s = blk->edges[e];
            if (sf_state_merge(&flow[s].entry, &exit_state) && !queued[s])
            {
                SF_QUEUE_PUSH(s);
                queued[s] = ZYAN_TRUE;
            }
        }

        /* Control labels along static control-dependence children. */
        for (ZyanUSize k = 0; k < a->cd_count[b]; ++k)
        {
            ZyanUSize d = a->cd_children[b][k];
            ZyanU64 merged_control = flow[d].control | branch_label;
            if (merged_control != flow[d].control)
            {
                flow[d].control = merged_control;
                if (!queued[d])
                {
                    SF_QUEUE_PUSH(d);
                    queued[d] = ZYAN_TRUE;
                }
            }
        }
    }

#undef SF_QUEUE_PUSH
    free(queue);
    free(queued);
    return ZYAN_STATUS_SUCCESS;
}

/* ============================================================================================== */
/* Report assembly                                                                                */
/* ============================================================================================== */

static int sf_state_offset_cmp(const void* x, const void* y)
{
    const ZydisSecretState* sx = (const ZydisSecretState*)x;
    const ZydisSecretState* sy = (const ZydisSecretState*)y;
    return (sx->offset > sy->offset) - (sx->offset < sy->offset);
}

static int sf_event_key_cmp(const void* x, const void* y)
{
    const ZydisSecretEvent* ex = (const ZydisSecretEvent*)x;
    const ZydisSecretEvent* ey = (const ZydisSecretEvent*)y;
    if (ex->offset != ey->offset)
    {
        return (ex->offset > ey->offset) - (ex->offset < ey->offset);
    }
    return (int)ex->kind - (int)ey->kind;
}

ZyanStatus sf_run_analysis(SFAnalysis* a, ZydisSecretReport* report)
{
    const ZyanUSize B = a->block_count;
    SFBlockFlow* flow = (SFBlockFlow*)calloc(B, sizeof(SFBlockFlow));
    ZydisSecretState* states = ZYAN_NULL;
    ZyanUSize state_count = 0;
    ZyanUSize state_cap = 0;
    SFEventVec events;
    memset(&events, 0, sizeof(events));

    if (flow == ZYAN_NULL)
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY, (ZyanUSize)-1);
    }

    ZyanStatus st = sf_run_fixed_point(a, flow);
    if (ZYAN_FAILED(st))
    {
        free(flow);
        free(events.items);
        return st;
    }

    /* Final deterministic pass: emit the before-instruction state for every
     * reachable instruction and collect events at the stabilized fixpoint. */
    for (ZyanUSize ri = 0; ri < a->reach_count; ++ri)
    {
        ZyanUSize b = a->reach_order[ri];
        const SFBlock* blk = &a->blocks[b];
        SFState cur;
        sf_state_copy(&cur, &flow[b].entry);
        ZyanU64 control = flow[b].control;

        for (ZyanUSize i = 0; i < blk->instr_count; ++i)
        {
            const SFInstr* in = &blk->instrs[i];

            if (state_count == state_cap)
            {
                ZyanUSize new_cap = state_cap == 0 ? 64 : state_cap * 2;
                ZydisSecretState* p = (ZydisSecretState*)realloc(states,
                    new_cap * sizeof(ZydisSecretState));
                if (p == ZYAN_NULL)
                {
                    st = sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY, in->offset);
                    goto cleanup;
                }
                states = p;
                state_cap = new_cap;
            }
            ZydisSecretState* out = &states[state_count++];
            memset(out, 0, sizeof(*out));
            out->offset = in->offset;
            memcpy(out->gpr, cur.gpr, sizeof(out->gpr));
            memcpy(out->flags, cur.flg, sizeof(out->flags));
            out->control = control;

            st = sf_exec_instr(a, in, &cur, control, &events, ZYAN_NULL);
            if (ZYAN_FAILED(st))
            {
                goto cleanup;
            }
        }
    }

    qsort(states, state_count, sizeof(ZydisSecretState), sf_state_offset_cmp);
    qsort(events.items, events.count, sizeof(ZydisSecretEvent), sf_event_key_cmp);

    /* Merge equal (offset, kind) keys by union. */
    ZyanUSize event_count = 0;
    for (ZyanUSize i = 0; i < events.count; ++i)
    {
        if (event_count > 0 &&
            events.items[event_count - 1].offset == events.items[i].offset &&
            events.items[event_count - 1].kind == events.items[i].kind)
        {
            events.items[event_count - 1].labels |= events.items[i].labels;
        }
        else
        {
            events.items[event_count++] = events.items[i];
        }
    }

    report->states = states;
    report->state_count = state_count;
    report->events = events.items;
    report->event_count = event_count;
    report->error_offset = 0;
    free(flow);
    return ZYAN_STATUS_SUCCESS;

cleanup:
    free(states);
    free(events.items);
    free(flow);
    return st;
}

/* ============================================================================================== */
/* Public API                                                                                     */
/* ============================================================================================== */

ZyanStatus ZydisSecretFlowAnalyze(const ZydisSecretRequest* request,
    ZydisSecretReport* report)
{
    if (request == ZYAN_NULL || report == ZYAN_NULL)
    {
        return ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST;
    }
    /* Reset the caller report so a failed analysis never exposes half results. */
    memset(report, 0, sizeof(*report));

    SFAnalysis* a = (SFAnalysis*)calloc(1, sizeof(SFAnalysis));
    if (a == ZYAN_NULL)
    {
        report->error_offset = (ZyanUSize)-1;
        return ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY;
    }
    a->req = request;

    ZyanStatus status = sf_prepare(a);
    if (ZYAN_FAILED(status))
    {
        report->error_offset = a->error_offset;
        sf_analysis_destroy(a);
        free(a);
        return status;
    }

    status = sf_run_analysis(a, report);
    if (ZYAN_FAILED(status))
    {
        report->error_offset = a->error_offset;
        sf_analysis_destroy(a);
        free(a);
        return status;
    }

    sf_analysis_destroy(a);
    free(a);
    return ZYAN_STATUS_SUCCESS;
}

void ZydisSecretFlowFree(ZydisSecretReport* report)
{
    if (report == ZYAN_NULL)
    {
        return;
    }
    free(report->states);
    free(report->events);
    memset(report, 0, sizeof(*report));
}
