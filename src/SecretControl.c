/***************************************************************************************************

  Zydis Secret Flow Analysis - control graph construction

  This translation unit owns everything that does not involve label transfer:
  request shape checks, Zydis decoding of every caller block, instruction /
  operand-support validation, canonical edge derivation and cross-check against
  the caller-provided successor lists, reachability and exit checks, and the
  standard post-dominator control-dependence computation.

  The analysis is offline: no decoded instruction is executed.

***************************************************************************************************/

#include "SecretFlowInternal.h"

#include <stdlib.h>
#include <string.h>

/* ============================================================================================== */
/* Small helpers                                                                                  */
/* ============================================================================================== */

ZyanStatus sf_fail(SFAnalysis* a, ZyanStatus status, ZyanUSize offset)
{
    a->status = status;
    a->error_offset = offset;
    return status;
}

static const ZyanU32 sf_flag_cpu_bits[SF_FLAG_COUNT] =
{
    ZYDIS_CPUFLAG_CF, /* 0x001 */
    ZYDIS_CPUFLAG_PF, /* 0x004 */
    ZYDIS_CPUFLAG_AF, /* 0x010 */
    ZYDIS_CPUFLAG_ZF, /* 0x040 */
    ZYDIS_CPUFLAG_SF, /* 0x080 */
    ZYDIS_CPUFLAG_OF  /* 0x800 */
};

ZyanU32 sf_flag_cpu_mask(int flag_index)
{
    if ((unsigned int)flag_index >= SF_FLAG_COUNT)
    {
        return 0;
    }
    return sf_flag_cpu_bits[flag_index];
}

int sf_flag_index_of_bit(ZyanU32 cpu_bit)
{
    for (int i = 0; i < SF_FLAG_COUNT; ++i)
    {
        if (sf_flag_cpu_bits[i] == cpu_bit)
        {
            return i;
        }
    }
    return -1;
}

ZyanBool sf_reg_layout(ZydisRegister reg, int* slot, int* byte_off, int* width)
{
    int s = -1;
    int o = 0;
    int w = 0;

    switch (reg)
    {
    /* 64-bit GPRs */
    case ZYDIS_REGISTER_RAX: s = 0; w = 8; break;
    case ZYDIS_REGISTER_RCX: s = 1; w = 8; break;
    case ZYDIS_REGISTER_RDX: s = 2; w = 8; break;
    case ZYDIS_REGISTER_RBX: s = 3; w = 8; break;
    case ZYDIS_REGISTER_RSP: s = 4; w = 8; break;
    case ZYDIS_REGISTER_RBP: s = 5; w = 8; break;
    case ZYDIS_REGISTER_RSI: s = 6; w = 8; break;
    case ZYDIS_REGISTER_RDI: s = 7; w = 8; break;
    case ZYDIS_REGISTER_R8:  s = 8; w = 8; break;
    case ZYDIS_REGISTER_R9:  s = 9; w = 8; break;
    case ZYDIS_REGISTER_R10: s = 10; w = 8; break;
    case ZYDIS_REGISTER_R11: s = 11; w = 8; break;
    case ZYDIS_REGISTER_R12: s = 12; w = 8; break;
    case ZYDIS_REGISTER_R13: s = 13; w = 8; break;
    case ZYDIS_REGISTER_R14: s = 14; w = 8; break;
    case ZYDIS_REGISTER_R15: s = 15; w = 8; break;

    /* 32-bit GPRs (write zero-extends) */
    case ZYDIS_REGISTER_EAX: s = 0; w = 4; break;
    case ZYDIS_REGISTER_ECX: s = 1; w = 4; break;
    case ZYDIS_REGISTER_EDX: s = 2; w = 4; break;
    case ZYDIS_REGISTER_EBX: s = 3; w = 4; break;
    case ZYDIS_REGISTER_ESP: s = 4; w = 4; break;
    case ZYDIS_REGISTER_EBP: s = 5; w = 4; break;
    case ZYDIS_REGISTER_ESI: s = 6; w = 4; break;
    case ZYDIS_REGISTER_EDI: s = 7; w = 4; break;
    case ZYDIS_REGISTER_R8D:  s = 8; w = 4; break;
    case ZYDIS_REGISTER_R9D:  s = 9; w = 4; break;
    case ZYDIS_REGISTER_R10D: s = 10; w = 4; break;
    case ZYDIS_REGISTER_R11D: s = 11; w = 4; break;
    case ZYDIS_REGISTER_R12D: s = 12; w = 4; break;
    case ZYDIS_REGISTER_R13D: s = 13; w = 4; break;
    case ZYDIS_REGISTER_R14D: s = 14; w = 4; break;
    case ZYDIS_REGISTER_R15D: s = 15; w = 4; break;

    /* 16-bit GPRs */
    case ZYDIS_REGISTER_AX: s = 0; w = 2; break;
    case ZYDIS_REGISTER_CX: s = 1; w = 2; break;
    case ZYDIS_REGISTER_DX: s = 2; w = 2; break;
    case ZYDIS_REGISTER_BX: s = 3; w = 2; break;
    case ZYDIS_REGISTER_SP: s = 4; w = 2; break;
    case ZYDIS_REGISTER_BP: s = 5; w = 2; break;
    case ZYDIS_REGISTER_SI: s = 6; w = 2; break;
    case ZYDIS_REGISTER_DI: s = 7; w = 2; break;
    case ZYDIS_REGISTER_R8W:  s = 8; w = 2; break;
    case ZYDIS_REGISTER_R9W:  s = 9; w = 2; break;
    case ZYDIS_REGISTER_R10W: s = 10; w = 2; break;
    case ZYDIS_REGISTER_R11W: s = 11; w = 2; break;
    case ZYDIS_REGISTER_R12W: s = 12; w = 2; break;
    case ZYDIS_REGISTER_R13W: s = 13; w = 2; break;
    case ZYDIS_REGISTER_R14W: s = 14; w = 2; break;
    case ZYDIS_REGISTER_R15W: s = 15; w = 2; break;

    /* Low byte of RAX..RDI */
    case ZYDIS_REGISTER_AL: s = 0; o = 0; w = 1; break;
    case ZYDIS_REGISTER_CL: s = 1; o = 0; w = 1; break;
    case ZYDIS_REGISTER_DL: s = 2; o = 0; w = 1; break;
    case ZYDIS_REGISTER_BL: s = 3; o = 0; w = 1; break;

    /* High byte of RAX..RBX (only encodable without a REX prefix) */
    case ZYDIS_REGISTER_AH: s = 0; o = 1; w = 1; break;
    case ZYDIS_REGISTER_CH: s = 1; o = 1; w = 1; break;
    case ZYDIS_REGISTER_DH: s = 2; o = 1; w = 1; break;
    case ZYDIS_REGISTER_BH: s = 3; o = 1; w = 1; break;

    /* REX low bytes of RSP..RDI and R8..R15 */
    case ZYDIS_REGISTER_SPL: s = 4; o = 0; w = 1; break;
    case ZYDIS_REGISTER_BPL: s = 5; o = 0; w = 1; break;
    case ZYDIS_REGISTER_SIL: s = 6; o = 0; w = 1; break;
    case ZYDIS_REGISTER_DIL: s = 7; o = 0; w = 1; break;
    case ZYDIS_REGISTER_R8B:  s = 8; o = 0; w = 1; break;
    case ZYDIS_REGISTER_R9B:  s = 9; o = 0; w = 1; break;
    case ZYDIS_REGISTER_R10B: s = 10; o = 0; w = 1; break;
    case ZYDIS_REGISTER_R11B: s = 11; o = 0; w = 1; break;
    case ZYDIS_REGISTER_R12B: s = 12; o = 0; w = 1; break;
    case ZYDIS_REGISTER_R13B: s = 13; o = 0; w = 1; break;
    case ZYDIS_REGISTER_R14B: s = 14; o = 0; w = 1; break;
    case ZYDIS_REGISTER_R15B: s = 15; o = 0; w = 1; break;

    default:
        return ZYAN_FALSE;
    }

    *slot = s;
    *byte_off = o;
    *width = w;
    return ZYAN_TRUE;
}

ZyanI64 sf_find_block(const SFAnalysis* a, ZyanUSize offset)
{
    for (ZyanUSize i = 0; i < a->block_count; ++i)
    {
        const SFBlock* b = &a->blocks[i];
        if (offset >= b->begin && offset < b->end)
        {
            return (ZyanI64)i;
        }
    }
    return -1;
}

ZyanStatus sf_event_push(SFEventVec* v, ZyanUSize offset, ZydisSecretEventKind kind,
    ZyanU64 labels)
{
    if (v->count == v->cap)
    {
        ZyanUSize new_cap = v->cap == 0 ? 16 : v->cap * 2;
        ZydisSecretEvent* p = (ZydisSecretEvent*)realloc(v->items,
            new_cap * sizeof(ZydisSecretEvent));
        if (p == NULL)
        {
            return ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY;
        }
        v->items = p;
        v->cap = new_cap;
    }
    v->items[v->count].offset = offset;
    v->items[v->count].kind = kind;
    v->items[v->count].labels = labels;
    ++v->count;
    return ZYAN_STATUS_SUCCESS;
}

/* ============================================================================================== */
/* Mnemonic classification                                                                        */
/* ============================================================================================== */

ZyanBool sf_is_jcc_mnemonic(ZydisMnemonic m)
{
    switch (m)
    {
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
        return ZYAN_TRUE;
    default:
        return ZYAN_FALSE;
    }
}

ZyanBool sf_is_cmov_mnemonic(ZydisMnemonic m)
{
    switch (m)
    {
    case ZYDIS_MNEMONIC_CMOVB:
    case ZYDIS_MNEMONIC_CMOVBE:
    case ZYDIS_MNEMONIC_CMOVL:
    case ZYDIS_MNEMONIC_CMOVLE:
    case ZYDIS_MNEMONIC_CMOVNB:
    case ZYDIS_MNEMONIC_CMOVNBE:
    case ZYDIS_MNEMONIC_CMOVNL:
    case ZYDIS_MNEMONIC_CMOVNLE:
    case ZYDIS_MNEMONIC_CMOVNO:
    case ZYDIS_MNEMONIC_CMOVNP:
    case ZYDIS_MNEMONIC_CMOVNS:
    case ZYDIS_MNEMONIC_CMOVNZ:
    case ZYDIS_MNEMONIC_CMOVO:
    case ZYDIS_MNEMONIC_CMOVP:
    case ZYDIS_MNEMONIC_CMOVS:
    case ZYDIS_MNEMONIC_CMOVZ:
        return ZYAN_TRUE;
    default:
        return ZYAN_FALSE;
    }
}

ZyanBool sf_is_setcc_mnemonic(ZydisMnemonic m)
{
    switch (m)
    {
    case ZYDIS_MNEMONIC_SETB:
    case ZYDIS_MNEMONIC_SETBE:
    case ZYDIS_MNEMONIC_SETL:
    case ZYDIS_MNEMONIC_SETLE:
    case ZYDIS_MNEMONIC_SETNB:
    case ZYDIS_MNEMONIC_SETNBE:
    case ZYDIS_MNEMONIC_SETNL:
    case ZYDIS_MNEMONIC_SETNLE:
    case ZYDIS_MNEMONIC_SETNO:
    case ZYDIS_MNEMONIC_SETNP:
    case ZYDIS_MNEMONIC_SETNS:
    case ZYDIS_MNEMONIC_SETNZ:
    case ZYDIS_MNEMONIC_SETO:
    case ZYDIS_MNEMONIC_SETP:
    case ZYDIS_MNEMONIC_SETS:
    case ZYDIS_MNEMONIC_SETZ:
        return ZYAN_TRUE;
    default:
        return ZYAN_FALSE;
    }
}

/* Control transfers that may only appear as a block's last instruction. */
static ZyanBool sf_is_block_terminator_mnemonic(ZydisMnemonic m)
{
    return (m == ZYDIS_MNEMONIC_JMP) || (m == ZYDIS_MNEMONIC_RET) || sf_is_jcc_mnemonic(m);
}

/* ============================================================================================== */
/* Instruction / operand validation                                                               */
/* ============================================================================================== */

static ZyanStatus sf_check_prefixes(SFAnalysis* a, const SFInstr* in)
{
    /* Only plain legacy/REX encodings of the supported integer subset. */
    if (in->dec.encoding != ZYDIS_INSTRUCTION_ENCODING_LEGACY)
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
    }
    for (ZyanU8 p = 0; p < in->dec.raw.prefix_count; ++p)
    {
        switch (in->dec.raw.prefixes[p].value)
        {
        case 0xF0: /* LOCK */
        case 0xF2: /* REPNE / mandatory SSE prefix */
        case 0xF3: /* REP / mandatory SSE prefix */
        case 0x26: /* ES override */
        case 0x2E: /* CS override */
        case 0x36: /* SS override */
        case 0x3E: /* DS override */
        case 0x64: /* FS override */
        case 0x65: /* GS override */
        case 0x67: /* 32-bit address size override */
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
        default:
            break; /* 0x66 operand-size and 0x40..0x4F REX are allowed */
        }
    }
    return ZYAN_STATUS_SUCCESS;
}

static ZyanStatus sf_check_mem(SFAnalysis* a, const SFInstr* in,
    const ZydisDecodedOperand* op)
{
    const ZydisDecodedOperandMem* mem = &op->mem;

    if (in->dec.address_width != 64)
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
    }
    if ((mem->segment == ZYDIS_REGISTER_FS) || (mem->segment == ZYDIS_REGISTER_GS))
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
    }
    if (mem->base != ZYDIS_REGISTER_NONE &&
        mem->base != ZYDIS_REGISTER_RIP &&
        mem->base != ZYDIS_REGISTER_EIP &&
        mem->base != ZYDIS_REGISTER_IP)
    {
        int slot, off, width;
        if (!sf_reg_layout(mem->base, &slot, &off, &width) || width != 8)
        {
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
        }
    }
    if (mem->index != ZYDIS_REGISTER_NONE)
    {
        int slot, off, width;
        if (!sf_reg_layout(mem->index, &slot, &off, &width) || width != 8)
        {
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
        }
    }
    return ZYAN_STATUS_SUCCESS;
}

/* Dynamic list of MOV-load positions (used to validate request load marks). */
typedef struct SFPosVec_
{
    SFLoadMark* items;
    ZyanUSize count;
    ZyanUSize cap;
} SFPosVec;

static ZyanStatus sf_pos_push(SFPosVec* v, ZyanUSize offset, ZyanU8 width)
{
    if (v->count == v->cap)
    {
        ZyanUSize new_cap = v->cap == 0 ? 32 : v->cap * 2;
        SFLoadMark* p = (SFLoadMark*)realloc(v->items, new_cap * sizeof(SFLoadMark));
        if (p == NULL)
        {
            return ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY;
        }
        v->items = p;
        v->cap = new_cap;
    }
    memset(&v->items[v->count], 0, sizeof(SFLoadMark));
    v->items[v->count].offset = offset;
    v->items[v->count].width = width;
    ++v->count;
    return ZYAN_STATUS_SUCCESS;
}

static ZyanStatus sf_check_condition_flags(SFAnalysis* a, const SFInstr* in)
{
    if (in->dec.cpu_flags == NULL)
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
    }
    const ZyanU32 tracked = sf_flag_cpu_mask(SF_FLAG_CF) | sf_flag_cpu_mask(SF_FLAG_PF) |
        sf_flag_cpu_mask(SF_FLAG_AF) | sf_flag_cpu_mask(SF_FLAG_ZF) |
        sf_flag_cpu_mask(SF_FLAG_SF) | sf_flag_cpu_mask(SF_FLAG_OF);
    if ((in->dec.cpu_flags->tested & ~tracked) != 0)
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
    }
    return ZYAN_STATUS_SUCCESS;
}

/*
 * Validates one decoded instruction against the supported subset and operand
 * shapes. MOV loads are recorded in `positions`.
 */
static ZyanStatus sf_validate_instr(SFAnalysis* a, SFInstr* in, SFPosVec* positions)
{
    ZYAN_CHECK(sf_check_prefixes(a, in));

    const ZyanU8 vis = in->dec.operand_count_visible;
    const ZydisDecodedOperand* o0 = &in->ops[0];
    const ZydisDecodedOperand* o1 = &in->ops[1];

    switch (in->mnemonic)
    {
    case ZYDIS_MNEMONIC_NOP:
        return ZYAN_STATUS_SUCCESS;

    case ZYDIS_MNEMONIC_RET:
        return ZYAN_STATUS_SUCCESS;

    case ZYDIS_MNEMONIC_JMP:
        if (vis != 1 || o0->type != ZYDIS_OPERAND_TYPE_IMMEDIATE ||
            !o0->imm.is_relative)
        {
            /* Indirect JMP (register/memory target) is rejected. */
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
        }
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
        if (vis != 1 || o0->type != ZYDIS_OPERAND_TYPE_IMMEDIATE ||
            !o0->imm.is_relative)
        {
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
        }
        ZYAN_CHECK(sf_check_condition_flags(a, in));
        return ZYAN_STATUS_SUCCESS;

    case ZYDIS_MNEMONIC_MOV:
    {
        if (vis != 2)
        {
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
        }
        int slot, off, width;
        if (o0->type == ZYDIS_OPERAND_TYPE_REGISTER &&
            o1->type == ZYDIS_OPERAND_TYPE_REGISTER)
        {
            if (!sf_reg_layout(o0->reg.value, &slot, &off, &width) ||
                !sf_reg_layout(o1->reg.value, &slot, &off, &width))
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
            }
        }
        else if (o0->type == ZYDIS_OPERAND_TYPE_REGISTER &&
                 o1->type == ZYDIS_OPERAND_TYPE_IMMEDIATE)
        {
            if (!sf_reg_layout(o0->reg.value, &slot, &off, &width))
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
            }
        }
        else if (o0->type == ZYDIS_OPERAND_TYPE_REGISTER &&
                 o1->type == ZYDIS_OPERAND_TYPE_MEMORY)
        {
            if (!sf_reg_layout(o0->reg.value, &slot, &off, &width))
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
            }
            ZYAN_CHECK(sf_check_mem(a, in, o1));
            ZYAN_CHECK(sf_pos_push(positions, in->offset, (ZyanU8)width));
        }
        else if (o0->type == ZYDIS_OPERAND_TYPE_MEMORY &&
                 o1->type == ZYDIS_OPERAND_TYPE_REGISTER)
        {
            ZYAN_CHECK(sf_check_mem(a, in, o0));
            if (!sf_reg_layout(o1->reg.value, &slot, &off, &width))
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
            }
        }
        else if (o0->type == ZYDIS_OPERAND_TYPE_MEMORY &&
                 o1->type == ZYDIS_OPERAND_TYPE_IMMEDIATE)
        {
            ZYAN_CHECK(sf_check_mem(a, in, o0));
        }
        else
        {
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
        }
        return ZYAN_STATUS_SUCCESS;
    }

    case ZYDIS_MNEMONIC_MOVZX:
    case ZYDIS_MNEMONIC_MOVSX:
    case ZYDIS_MNEMONIC_MOVSXD:
        if (vis != 2 || o0->type != ZYDIS_OPERAND_TYPE_REGISTER ||
            o1->type != ZYDIS_OPERAND_TYPE_REGISTER)
        {
            /* Memory-source extensions are outside the granted MOV-only memory
             * scope. */
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
        }
        {
            int slot, off, width;
            if (!sf_reg_layout(o0->reg.value, &slot, &off, &width) ||
                !sf_reg_layout(o1->reg.value, &slot, &off, &width))
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
            }
        }
        return ZYAN_STATUS_SUCCESS;

    case ZYDIS_MNEMONIC_LEA:
        if (vis != 2 || o0->type != ZYDIS_OPERAND_TYPE_REGISTER ||
            o1->type != ZYDIS_OPERAND_TYPE_MEMORY)
        {
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
        }
        {
            int slot, off, width;
            if (!sf_reg_layout(o0->reg.value, &slot, &off, &width))
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
            }
        }
        ZYAN_CHECK(sf_check_mem(a, in, o1));
        return ZYAN_STATUS_SUCCESS;

    case ZYDIS_MNEMONIC_ADD:
    case ZYDIS_MNEMONIC_SUB:
    case ZYDIS_MNEMONIC_AND:
    case ZYDIS_MNEMONIC_OR:
    case ZYDIS_MNEMONIC_XOR:
    case ZYDIS_MNEMONIC_CMP:
    case ZYDIS_MNEMONIC_TEST:
        if (vis != 2 || o0->type != ZYDIS_OPERAND_TYPE_REGISTER)
        {
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
        }
        {
            int slot, off, width;
            if (!sf_reg_layout(o0->reg.value, &slot, &off, &width))
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
            }
        }
        if (o1->type == ZYDIS_OPERAND_TYPE_REGISTER)
        {
            int slot, off, width;
            if (!sf_reg_layout(o1->reg.value, &slot, &off, &width))
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
            }
        }
        else if (o1->type == ZYDIS_OPERAND_TYPE_IMMEDIATE)
        {
            /* public constant */
        }
        else
        {
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
        }
        return ZYAN_STATUS_SUCCESS;

    default:
        if (sf_is_cmov_mnemonic(in->mnemonic))
        {
            if (vis != 2 || o0->type != ZYDIS_OPERAND_TYPE_REGISTER ||
                o1->type != ZYDIS_OPERAND_TYPE_REGISTER)
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
            }
            int slot, off, width;
            if (!sf_reg_layout(o0->reg.value, &slot, &off, &width) ||
                !sf_reg_layout(o1->reg.value, &slot, &off, &width))
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
            }
            ZYAN_CHECK(sf_check_condition_flags(a, in));
            return ZYAN_STATUS_SUCCESS;
        }
        if (sf_is_setcc_mnemonic(in->mnemonic))
        {
            if (vis != 1 || o0->type != ZYDIS_OPERAND_TYPE_REGISTER)
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
            }
            int slot, off, width;
            if (!sf_reg_layout(o0->reg.value, &slot, &off, &width) || width != 1)
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
            }
            ZYAN_CHECK(sf_check_condition_flags(a, in));
            return ZYAN_STATUS_SUCCESS;
        }
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED, in->offset);
    }
}

/* ============================================================================================== */
/* Request shape validation                                                                       */
/* ============================================================================================== */

static ZyanStatus sf_validate_request_shape(SFAnalysis* a)
{
    const ZydisSecretRequest* r = a->req;

    if (r->code == ZYAN_NULL || r->block_count == 0 || r->blocks == ZYAN_NULL)
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST, (ZyanUSize)-1);
    }
    if (r->entry >= r->block_count)
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST, (ZyanUSize)-1);
    }
    if (r->load_count > 0 && r->loads == ZYAN_NULL)
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST, (ZyanUSize)-1);
    }

    for (ZyanUSize i = 0; i < r->block_count; ++i)
    {
        const ZydisSecretBlock* b = &r->blocks[i];
        if (b->begin > b->end || b->end > r->length)
        {
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST, b->begin);
        }
        if (b->successor_count > 0 && b->successors == ZYAN_NULL)
        {
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST, b->begin);
        }
        for (ZyanUSize j = 0; j < b->successor_count; ++j)
        {
            if (b->successors[j] >= r->block_count)
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST, b->begin);
            }
        }
    }

    /* Pairwise disjoint half-open ranges. */
    for (ZyanUSize i = 0; i < r->block_count; ++i)
    {
        for (ZyanUSize j = i + 1; j < r->block_count; ++j)
        {
            const ZydisSecretBlock* bi = &r->blocks[i];
            const ZydisSecretBlock* bj = &r->blocks[j];
            if (bi->begin < bj->end && bj->begin < bi->end)
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_GRAPH, bj->begin);
            }
        }
    }
    return ZYAN_STATUS_SUCCESS;
}

/* ============================================================================================== */
/* Decoding                                                                                       */
/* ============================================================================================== */

static ZyanStatus sf_decode_blocks(SFAnalysis* a, SFPosVec* positions)
{
    const ZydisSecretRequest* r = a->req;

    if (!ZYAN_SUCCESS(ZydisDecoderInit(&a->decoder, ZYDIS_MACHINE_MODE_LONG_64,
            ZYDIS_STACK_WIDTH_64)))
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_DECODE, 0);
    }

    a->blocks = (SFBlock*)calloc(r->block_count, sizeof(SFBlock));
    if (a->blocks == ZYAN_NULL)
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY, (ZyanUSize)-1);
    }
    a->block_count = r->block_count;
    a->entry = r->entry;

    for (ZyanUSize bi = 0; bi < r->block_count; ++bi)
    {
        const ZydisSecretBlock* rb = &r->blocks[bi];
        SFBlock* b = &a->blocks[bi];
        b->begin = rb->begin;
        b->end = rb->end;
        b->provided_count = rb->successor_count;
        b->provided_succ = rb->successors;

        ZyanUSize at = b->begin;
        while (at < b->end)
        {
            SFInstr* grown = (SFInstr*)realloc(b->instrs,
                (b->instr_count + 1) * sizeof(SFInstr));
            if (grown == ZYAN_NULL)
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY, at);
            }
            b->instrs = grown;
            SFInstr* in = &b->instrs[b->instr_count];
            memset(in, 0, sizeof(*in));

            ZyanStatus st = ZydisDecoderDecodeFull(&a->decoder, r->code + at,
                b->end - at, &in->dec, in->ops);
            if (ZYAN_FAILED(st))
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_DECODE, at);
            }
            in->offset = at;
            in->length = in->dec.length;
            in->mnemonic = in->dec.mnemonic;
            if (in->length == 0 || (ZyanUSize)in->length > b->end - at)
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_DECODE, at);
            }

            st = sf_validate_instr(a, in, positions);
            if (ZYAN_FAILED(st))
            {
                return st;
            }
            ++b->instr_count;
            at += in->length;
        }
        if (at != b->end)
        {
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_DECODE, b->begin);
        }
    }
    return ZYAN_STATUS_SUCCESS;
}

/* ============================================================================================== */
/* Canonical edges and caller edge cross-check                                                    */
/* ============================================================================================== */

static ZyanStatus sf_resolve_target(SFAnalysis* a, ZyanUSize target, ZyanUSize err_off,
    ZyanUSize* block_id)
{
    ZyanI64 id = sf_find_block(a, target);
    if (id < 0)
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_GRAPH, err_off);
    }
    *block_id = (ZyanUSize)id;
    return ZYAN_STATUS_SUCCESS;
}

static int sf_uint_cmp(const void* x, const void* y)
{
    ZyanUSize a = *(const ZyanUSize*)x;
    ZyanUSize b = *(const ZyanUSize*)y;
    return (a > b) - (a < b);
}

static ZyanStatus sf_build_edges(SFAnalysis* a)
{
    const ZydisSecretRequest* r = a->req;

    for (ZyanUSize bi = 0; bi < a->block_count; ++bi)
    {
        SFBlock* b = &a->blocks[bi];
        if (b->instr_count == 0)
        {
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_GRAPH, b->begin);
        }
        const SFInstr* last = &b->instrs[b->instr_count - 1];
        b->term_offset = last->offset;

        /* No control transfer may appear before the final instruction. */
        for (ZyanUSize j = 0; j + 1 < b->instr_count; ++j)
        {
            if (sf_is_block_terminator_mnemonic(b->instrs[j].mnemonic))
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_GRAPH,
                    b->instrs[j].offset);
            }
        }

        ZyanUSize targets[2];
        ZyanUSize edge_count = 0;
        ZyanU8 kind = SF_TERM_OTHER;

        if (last->mnemonic == ZYDIS_MNEMONIC_RET)
        {
            kind = SF_TERM_RET;
            edge_count = 0;
        }
        else if (last->mnemonic == ZYDIS_MNEMONIC_JMP)
        {
            const ZydisDecodedOperand* imm = &last->ops[0];
            ZyanI64 rel = imm->imm.value.s;
            ZyanI64 t64 = (ZyanI64)last->offset + (ZyanI64)last->length + rel;
            if (t64 < 0 || (ZyanUSize)t64 > r->length)
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_GRAPH, last->offset);
            }
            ZyanUSize tid;
            ZYAN_CHECK(sf_resolve_target(a, (ZyanUSize)t64, last->offset, &tid));
            targets[edge_count++] = tid;
            kind = SF_TERM_JMP;
        }
        else if (sf_is_jcc_mnemonic(last->mnemonic))
        {
            const ZydisDecodedOperand* imm = &last->ops[0];
            ZyanI64 rel = imm->imm.value.s;
            ZyanI64 t64 = (ZyanI64)last->offset + (ZyanI64)last->length + rel;
            if (t64 < 0 || (ZyanUSize)t64 > r->length)
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_GRAPH, last->offset);
            }
            ZyanUSize tid, fid;
            ZYAN_CHECK(sf_resolve_target(a, (ZyanUSize)t64, last->offset, &tid));
            ZyanUSize fallthrough = last->offset + last->length;
            ZYAN_CHECK(sf_resolve_target(a, fallthrough, last->offset, &fid));
            targets[edge_count++] = tid;
            targets[edge_count++] = fid;
            qsort(targets, edge_count, sizeof(ZyanUSize), sf_uint_cmp);
            kind = SF_TERM_JCC;
        }
        else
        {
            ZyanUSize fallthrough = last->offset + last->length;
            ZyanUSize fid;
            ZYAN_CHECK(sf_resolve_target(a, fallthrough, last->offset, &fid));
            targets[edge_count++] = fid;
            kind = SF_TERM_OTHER;
        }

        b->term_kind = kind;
        b->edge_count = edge_count;
        for (ZyanUSize e = 0; e < edge_count; ++e)
        {
            b->edges[e] = targets[e];
        }

        /* The caller edge set must equal the machine-code-derived edge set. */
        if (b->provided_count != edge_count)
        {
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_GRAPH, last->offset);
        }
        for (ZyanUSize j = 0; j < b->provided_count; ++j)
        {
            ZyanUSize pid = b->provided_succ[j];
            ZyanBool found = ZYAN_FALSE;
            for (ZyanUSize e = 0; e < edge_count; ++e)
            {
                if (b->edges[e] == pid)
                {
                    found = ZYAN_TRUE;
                    break;
                }
            }
            if (!found)
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_GRAPH, last->offset);
            }
        }
    }
    return ZYAN_STATUS_SUCCESS;
}

/* ============================================================================================== */
/* Load table validation                                                                          */
/* ============================================================================================== */

static ZyanStatus sf_validate_loads(SFAnalysis* a, const SFPosVec* positions)
{
    const ZydisSecretRequest* r = a->req;

    a->load_mark_count = r->load_count;
    if (r->load_count == 0)
    {
        a->load_marks = ZYAN_NULL;
        return ZYAN_STATUS_SUCCESS;
    }
    a->load_marks = (SFLoadMark*)calloc(r->load_count, sizeof(SFLoadMark));
    if (a->load_marks == ZYAN_NULL)
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY, (ZyanUSize)-1);
    }

    for (ZyanUSize k = 0; k < r->load_count; ++k)
    {
        const ZydisSecretLoad* lm = &r->loads[k];

        for (ZyanUSize j = 0; j < k; ++j)
        {
            if (r->loads[j].offset == lm->offset)
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST, lm->offset);
            }
        }

        const SFLoadMark* pos = ZYAN_NULL;
        for (ZyanUSize p = 0; p < positions->count; ++p)
        {
            if (positions->items[p].offset == lm->offset)
            {
                pos = &positions->items[p];
                break;
            }
        }
        if (pos == ZYAN_NULL)
        {
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST, lm->offset);
        }
        for (int b = pos->width; b < SF_BYTE_LANES; ++b)
        {
            if (lm->labels[b] != 0)
            {
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST, lm->offset);
            }
        }

        a->load_marks[k].offset = lm->offset;
        a->load_marks[k].width = pos->width;
        memcpy(a->load_marks[k].labels, lm->labels, sizeof(lm->labels));
    }
    return ZYAN_STATUS_SUCCESS;
}

/* ============================================================================================== */
/* Reachability and exit requirement                                                              */
/* ============================================================================================== */

static ZyanStatus sf_compute_reachability(SFAnalysis* a)
{
    a->reachable = (ZyanBool*)calloc(a->block_count, sizeof(ZyanBool));
    ZyanUSize* stack = (ZyanUSize*)malloc(a->block_count * sizeof(ZyanUSize));
    if (a->reachable == ZYAN_NULL || stack == ZYAN_NULL)
    {
        free(stack);
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY, (ZyanUSize)-1);
    }

    ZyanUSize sp = 0;
    stack[sp++] = a->entry;
    a->reachable[a->entry] = ZYAN_TRUE;
    while (sp > 0)
    {
        ZyanUSize b = stack[--sp];
        const SFBlock* blk = &a->blocks[b];
        for (ZyanUSize e = 0; e < blk->edge_count; ++e)
        {
            ZyanUSize s = blk->edges[e];
            if (!a->reachable[s])
            {
                a->reachable[s] = ZYAN_TRUE;
                stack[sp++] = s;
            }
        }
    }
    free(stack);

    a->reach_order = (ZyanUSize*)malloc(a->block_count * sizeof(ZyanUSize));
    if (a->reach_order == ZYAN_NULL)
    {
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY, (ZyanUSize)-1);
    }
    a->reach_count = 0;
    for (ZyanUSize i = 0; i < a->block_count; ++i)
    {
        if (a->reachable[i])
        {
            a->reach_order[a->reach_count++] = i;
        }
    }
    /* Appended in block-id order; block numbering must not affect the result
     * (report arrays are sorted by buffer offset later). */
    return ZYAN_STATUS_SUCCESS;
}

/* ============================================================================================== */
/* Post-dominators and control dependencies                                                       */
/* ============================================================================================== */

typedef struct SFBits_
{
    ZyanUSize n;
    ZyanUSize words;
    ZyanU64* w;
} SFBits;

static ZyanBool sf_bits_init(SFBits* b, ZyanUSize n)
{
    b->n = n;
    b->words = (n + 63) / 64;
    b->w = (ZyanU64*)calloc(b->words == 0 ? 1 : b->words, sizeof(ZyanU64));
    return b->w != ZYAN_NULL;
}

static void sf_bits_free(SFBits* b)
{
    free(b->w);
    b->w = ZYAN_NULL;
}

static void sf_bits_set(SFBits* b, ZyanUSize i)
{
    b->w[i >> 6] |= (ZyanU64)1 << (i & 63);
}

static ZyanBool sf_bits_get(const SFBits* b, ZyanUSize i)
{
    return (ZyanBool)((b->w[i >> 6] >> (i & 63)) & 1u);
}

static void sf_bits_set_all(SFBits* b)
{
    memset(b->w, 0xFF, b->words * sizeof(ZyanU64));
    if ((b->n & 63) != 0)
    {
        b->w[b->words - 1] &= ((ZyanU64)1 << (b->n & 63)) - 1;
    }
}

static void sf_bits_and(SFBits* dst, const SFBits* src)
{
    for (ZyanUSize i = 0; i < dst->words; ++i)
    {
        dst->w[i] &= src->w[i];
    }
}

static ZyanBool sf_bits_equal(const SFBits* x, const SFBits* y)
{
    return memcmp(x->w, y->w, x->words * sizeof(ZyanU64)) == 0;
}

static ZyanUSize sf_bits_popcount(const SFBits* b)
{
    ZyanUSize total = 0;
    for (ZyanUSize i = 0; i < b->words; ++i)
    {
        ZyanU64 v = b->w[i];
        while (v)
        {
            v &= v - 1;
            ++total;
        }
    }
    return total;
}

/*
 * Records that `controlled` (the walked block on the post-dominator chain) is
 * control-dependent on the branch block `controller` (the edge source B).
 * The per-controller list `cd_children[controller]` is what the label fixed
 * point iterates when a branch label grows.
 */
static ZyanStatus sf_cd_add(SFAnalysis* a, ZyanUSize controlled, ZyanUSize controller)
{
    for (ZyanUSize i = 0; i < a->cd_count[controller]; ++i)
    {
        if (a->cd_children[controller][i] == controlled)
        {
            return ZYAN_STATUS_SUCCESS;
        }
    }
    ZyanUSize n = a->cd_count[controller] + 1;
    ZyanUSize* p = (ZyanUSize*)realloc(a->cd_children[controller], n * sizeof(ZyanUSize));
    if (p == ZYAN_NULL)
    {
        return ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY;
    }
    a->cd_children[controller] = p;
    a->cd_children[controller][a->cd_count[controller]] = controlled;
    ++a->cd_count[controller];
    return ZYAN_STATUS_SUCCESS;
}

static ZyanStatus sf_compute_control(SFAnalysis* a)
{
    const ZyanUSize B = a->block_count;
    const ZyanUSize X = B; /* virtual exit node, only for graph computation */
    const ZyanUSize N = B + 1;

    /* Exit requirement: every reachable block reaches a RET block. */
    {
        ZyanUSize* pred_count = (ZyanUSize*)calloc(B, sizeof(ZyanUSize));
        ZyanUSize** preds = (ZyanUSize**)calloc(B, sizeof(ZyanUSize*));
        ZyanUSize* cap = (ZyanUSize*)calloc(B, sizeof(ZyanUSize));
        ZyanBool* can_ret = (ZyanBool*)calloc(B, sizeof(ZyanBool));
        ZyanUSize* queue = (ZyanUSize*)malloc(B * sizeof(ZyanUSize));
        if (pred_count == ZYAN_NULL || preds == ZYAN_NULL || cap == ZYAN_NULL ||
            can_ret == ZYAN_NULL || queue == ZYAN_NULL)
        {
            free(pred_count); free(preds); free(cap); free(can_ret); free(queue);
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY, (ZyanUSize)-1);
        }
        for (ZyanUSize b = 0; b < B; ++b)
        {
            for (ZyanUSize e = 0; e < a->blocks[b].edge_count; ++e)
            {
                ZyanUSize s = a->blocks[b].edges[e];
                if (pred_count[s] == cap[s])
                {
                    ZyanUSize nc = cap[s] == 0 ? 8 : cap[s] * 2;
                    ZyanUSize* np = (ZyanUSize*)realloc(preds[s], nc * sizeof(ZyanUSize));
                    if (np == ZYAN_NULL)
                    {
                        free(pred_count); free(preds); free(cap); free(can_ret); free(queue);
                        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY, (ZyanUSize)-1);
                    }
                    preds[s] = np;
                    cap[s] = nc;
                }
                preds[s][pred_count[s]++] = b;
            }
        }

        ZyanUSize qh = 0, qt = 0;
        for (ZyanUSize b = 0; b < B; ++b)
        {
            if (a->blocks[b].term_kind == SF_TERM_RET)
            {
                can_ret[b] = ZYAN_TRUE;
                queue[qt++] = b;
            }
        }
        while (qh < qt)
        {
            ZyanUSize s = queue[qh++];
            for (ZyanUSize i = 0; i < pred_count[s]; ++i)
            {
                ZyanUSize p = preds[s][i];
                if (!can_ret[p])
                {
                    can_ret[p] = ZYAN_TRUE;
                    queue[qt++] = p;
                }
            }
        }

        ZyanStatus st = ZYAN_STATUS_SUCCESS;
        for (ZyanUSize i = 0; i < a->reach_count; ++i)
        {
            ZyanUSize b = a->reach_order[i];
            if (!can_ret[b])
            {
                st = sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_GRAPH,
                    a->blocks[b].term_offset);
                break;
            }
        }
        for (ZyanUSize b = 0; b < B; ++b)
        {
            free(preds[b]);
        }
        free(pred_count); free(preds); free(cap); free(can_ret); free(queue);
        if (ZYAN_FAILED(st))
        {
            return st;
        }
    }

    /* Post-dominator sets via monotone intersection. */
    SFBits* pd = (SFBits*)calloc(N, sizeof(SFBits));
    ZyanUSize* ipd = (ZyanUSize*)malloc(N * sizeof(ZyanUSize));
    if (pd == ZYAN_NULL || ipd == ZYAN_NULL)
    {
        free(pd); free(ipd);
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY, (ZyanUSize)-1);
    }
    for (ZyanUSize n = 0; n < N; ++n)
    {
        if (!sf_bits_init(&pd[n], N))
        {
            for (ZyanUSize k = 0; k < n; ++k)
            {
                sf_bits_free(&pd[k]);
            }
            free(pd); free(ipd);
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY, (ZyanUSize)-1);
        }
        if (n == X)
        {
            sf_bits_set(&pd[n], X);
        }
        else
        {
            sf_bits_set_all(&pd[n]);
        }
    }

    for (;;)
    {
        ZyanBool changed = ZYAN_FALSE;
        for (ZyanUSize ri = 0; ri < a->reach_count; ++ri)
        {
            ZyanUSize b = a->reach_order[ri];
            SFBits tmp;
            if (!sf_bits_init(&tmp, N))
            {
                for (ZyanUSize k = 0; k < N; ++k)
                {
                    sf_bits_free(&pd[k]);
                }
                free(pd); free(ipd);
                return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY, (ZyanUSize)-1);
            }
            sf_bits_set_all(&tmp);
            for (ZyanUSize e = 0; e < a->blocks[b].edge_count; ++e)
            {
                sf_bits_and(&tmp, &pd[a->blocks[b].edges[e]]);
            }
            if (a->blocks[b].term_kind == SF_TERM_RET)
            {
                sf_bits_and(&tmp, &pd[X]);
            }
            sf_bits_set(&tmp, b);
            if (!sf_bits_equal(&tmp, &pd[b]))
            {
                sf_bits_free(&pd[b]);
                pd[b] = tmp;
                changed = ZYAN_TRUE;
            }
            else
            {
                sf_bits_free(&tmp);
            }
        }
        if (!changed)
        {
            break;
        }
    }

    /* Immediate post-dominator: closest post-dominator = largest pd set. */
    ipd[X] = X;
    for (ZyanUSize ri = 0; ri < a->reach_count; ++ri)
    {
        ZyanUSize b = a->reach_order[ri];
        ZyanUSize best = X;
        ZyanUSize best_size = 0;
        ZyanBool have = ZYAN_FALSE;
        for (ZyanUSize p = 0; p < N; ++p)
        {
            if (p == b || !sf_bits_get(&pd[b], p))
            {
                continue;
            }
            ZyanUSize sz = sf_bits_popcount(&pd[p]);
            if (!have || sz > best_size || (sz == best_size && p < best))
            {
                best = p;
                best_size = sz;
                have = ZYAN_TRUE;
            }
        }
        if (!have)
        {
            for (ZyanUSize k = 0; k < N; ++k)
            {
                sf_bits_free(&pd[k]);
            }
            free(pd); free(ipd);
            return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_GRAPH,
                a->blocks[b].term_offset);
        }
        ipd[b] = best;
    }

    /* Control dependencies from the edge walk. */
    a->cd_count = (ZyanUSize*)calloc(B, sizeof(ZyanUSize));
    a->cd_children = (ZyanUSize**)calloc(B, sizeof(ZyanUSize*));
    if (a->cd_count == ZYAN_NULL || a->cd_children == ZYAN_NULL)
    {
        for (ZyanUSize k = 0; k < N; ++k)
        {
            sf_bits_free(&pd[k]);
        }
        free(pd); free(ipd);
        return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY, (ZyanUSize)-1);
    }

    for (ZyanUSize ri = 0; ri < a->reach_count; ++ri)
    {
        ZyanUSize b = a->reach_order[ri];
        /* Outgoing control-graph edges: canonical block edges plus RET->X. */
        ZyanUSize edge_targets[3];
        ZyanUSize ec = 0;
        for (ZyanUSize e = 0; e < a->blocks[b].edge_count && ec < 2; ++e)
        {
            edge_targets[ec++] = a->blocks[b].edges[e];
        }
        if (a->blocks[b].term_kind == SF_TERM_RET)
        {
            edge_targets[ec++] = X;
        }

        for (ZyanUSize ei = 0; ei < ec; ++ei)
        {
            ZyanUSize s = edge_targets[ei];
            if (sf_bits_get(&pd[b], s))
            {
                continue; /* S post-dominates B: no control dependence */
            }
            ZyanUSize p = s;
            for (ZyanUSize guard = 0; guard <= N + 1; ++guard)
            {
                if (p == ipd[b])
                {
                    break;
                }
                if (p == X)
                {
                    for (ZyanUSize k = 0; k < N; ++k)
                    {
                        sf_bits_free(&pd[k]);
                    }
                    free(pd); free(ipd);
                    return sf_fail(a, ZYDIS_SECRET_FLOW_STATUS_INVALID_GRAPH,
                        a->blocks[b].term_offset);
                }
                ZyanStatus st = sf_cd_add(a, p, b);
                if (ZYAN_FAILED(st))
                {
                    for (ZyanUSize k = 0; k < N; ++k)
                    {
                        sf_bits_free(&pd[k]);
                    }
                    free(pd); free(ipd);
                    return st;
                }
                p = ipd[p];
            }
        }
    }

    for (ZyanUSize k = 0; k < N; ++k)
    {
        sf_bits_free(&pd[k]);
    }
    free(pd);
    free(ipd);
    return ZYAN_STATUS_SUCCESS;
}

/* ============================================================================================== */
/* Public-internal prepare entry / teardown                                                       */
/* ============================================================================================== */

ZyanStatus sf_prepare(SFAnalysis* a)
{
    ZYAN_CHECK(sf_validate_request_shape(a));

    SFPosVec positions;
    memset(&positions, 0, sizeof(positions));

    ZyanStatus st = sf_decode_blocks(a, &positions);
    if (ZYAN_SUCCESS(st))
    {
        st = sf_build_edges(a);
    }
    if (ZYAN_SUCCESS(st))
    {
        st = sf_validate_loads(a, &positions);
    }
    free(positions.items);
    if (ZYAN_FAILED(st))
    {
        return st;
    }

    st = sf_compute_reachability(a);
    if (ZYAN_FAILED(st))
    {
        return st;
    }
    st = sf_compute_control(a);
    return st;
}

void sf_analysis_destroy(SFAnalysis* a)
{
    if (a == ZYAN_NULL)
    {
        return;
    }
    for (ZyanUSize i = 0; i < a->block_count; ++i)
    {
        if (a->blocks != ZYAN_NULL)
        {
            free(a->blocks[i].instrs);
        }
        if (a->cd_children != ZYAN_NULL)
        {
            free(a->cd_children[i]);
        }
    }
    free(a->blocks);
    free(a->reachable);
    free(a->reach_order);
    free(a->cd_count);
    free(a->cd_children);
    free(a->load_marks);
    memset(a, 0, sizeof(*a));
}
