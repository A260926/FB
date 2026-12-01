/*
 * Copyright (c) 2026 Bitdefender
 * SPDX-License-Identifier: Apache-2.0
 *
 * Offline consistency audit between Windows x64 version-1 UNWIND_INFO declarations and the actual machine
 * instructions. The implementation only interprets caller supplied bytes: nothing is loaded, executed or read
 * from the host process. Instruction semantics come exclusively from NdDecodeEx.
 */
#include "include/bddisasm_crt.h"

#include "../inc/bddisasm.h"
#include "../inc/bdx86_unwind_audit.h"

#include <stdlib.h>
#include <string.h>


//
// Supported integer non-volatile registers, in the order used by the abstract state arrays.
//
#define UA_NONVOL_COUNT             8

static const ND_UINT8 uaNonVolRegs[UA_NONVOL_COUNT] =
{
    NDR_RBX, NDR_RBP, NDR_RSI, NDR_RDI, NDR_R12, NDR_R13, NDR_R14, NDR_R15
};

//
// Abstract value identities. Slot 0 at entry holds the return address; every non-volatile register has its own
// entry identity. Body produced values get a separate, never-equal identity.
//
#define UA_ID_NONE                  0u
#define UA_ID_RETURN_SLOT           2u
#define UA_ID_REG_ENTRY(i)          (16u + (ND_UINT32)(i))
#define UA_ID_REG_BODY(i)           (64u + (ND_UINT32)(i))
#define UA_ID_FRAME                 128u
#define UA_IS_REG_ENTRY(id)         ((id) >= 16u && (id) < 16u + UA_NONVOL_COUNT)
#define UA_REG_ENTRY_INDEX(id)      ((unsigned)((id) - 16u))

#define UA_MAX_CODES                128
#define UA_MAX_INSTRUCTIONS         256
#define UA_MAX_SLOTS                256
#define UA_MAX_CHAIN_DEPTH          64

//
// UNWIND_INFO header fields and unwind operation codes.
//
#define UA_FLAG_CHAININFO           0x04
#define UA_UWOP_PUSH_NONVOL         0
#define UA_UWOP_ALLOC_LARGE         1
#define UA_UWOP_ALLOC_SMALL         2
#define UA_UWOP_SET_FPREG           3
#define UA_UWOP_SAVE_NONVOL         4
#define UA_UWOP_SAVE_NONVOL_FAR     5
#define UA_UWOP_MAX_SUPPORTED       5

typedef struct _UA_UCODE
{
    ND_UINT8    CodeOffset;
    ND_UINT8    Op;
    ND_UINT8    OpInfo;
    ND_UINT16   RawSlots;       // Number of raw unwind code slots consumed, including extension slots.
    ND_UINT16   PrimaryIndex;   // Index of the primary slot inside the raw code array.
    ND_UINT32   Value;          // Allocation size or positive raw save-slot offset.
} UA_UCODE;

typedef struct _UA_RECORD
{
    ND_UINT32              UnwindRva;
    ND_UINT8               Version;
    ND_UINT8               Flags;
    ND_UINT8               PrologSize;
    ND_UINT8               CodeCount;
    ND_UINT8               FrameRegister;      // ABI encoded frame register, 0 when absent.
    ND_UINT8               FrameOffsetScaled;
    ND_UINT8               CodeNum;            // Number of primary operations.
    UA_UCODE               Codes[UA_MAX_CODES];
    ND_BOOL                HasChain;
    ND_UINT32              ChainBegin;
    ND_UINT32              ChainEnd;
    ND_UINT32              ChainUnwind;
    ND_UINT32              ChainRva;
    ND_BOOL                ParseOk;
    ND_UNWIND_AUDIT_KIND   ParseKind;          // Verdict class (malformed/unsupported) of a parse failure.
    ND_UINT32              ParseDetail;        // ND_UA_DETAIL_* when parsing failed.
    size_t                 ParseSlot;          // Raw slot the parse failure refers to.
} UA_RECORD;

//
// One decoded stack slot with the abstract identity currently stored there.
//
typedef struct _UA_SLOT
{
    ND_SINT64   Offset;     // Signed offset relative to entry RSP.
    ND_UINT32   Identity;   // Abstract identity stored at Offset.
} UA_SLOT;

//
// Abstract machine state. Offsets are signed and relative to the entry RSP, which is defined as zero.
//
typedef struct _UA_STATE
{
    ND_SINT64   RspRel;
    ND_BOOL     HasFrame;
    ND_UINT32   FrameReg;       // NDR_* register id.
    ND_SINT64   FrameOff;       // Frame register value relative to entry RSP.
    ND_UINT32   RegValue[UA_NONVOL_COUNT];
    ND_UINT32   SlotCount;
    UA_SLOT     Slots[UA_MAX_SLOTS];
} UA_STATE;

typedef struct _UA_INSN
{
    INSTRUX     Decoded;
    ND_UINT32   Rva;
    ND_UINT32   Length;
    ND_UINT32   EndOffset;      // Offset relative to the fragment begin.
} UA_INSN;

//
// Classified prolog instruction.
//
typedef enum _UA_PKIND
{
    UA_P_NOP = 1,
    UA_P_PUSH,
    UA_P_SUB_RSP,
    UA_P_SAVE,
    UA_P_FRAME_MOV,
    UA_P_FRAME_LEA,
    UA_P_UNSUPPORTED,
} UA_PKIND;

typedef struct _UA_PINSN
{
    UA_INSN     Insn;
    UA_PKIND    Kind;
    ND_UINT32   RegIndex;       // Non-volatile index for push/save/frame forms.
    ND_SINT64   Imm;            // SUB immediate or memory displacement / LEA displacement.
    ND_UINT32   MemBase;        // NDR_* base register for save forms.
} UA_PINSN;

typedef struct _UA_AUDIT_CTX
{
    const ND_UNWIND_AUDIT_INPUT    *Input;
    ND_UNWIND_AUDIT_ITEM           *Items;
    ND_UINT32                       ItemCount;
    ND_UINT32                       ItemCap;
    ND_UINT32                       StepsUsed;
    ND_BOOL                         BudgetDone;
} UA_AUDIT_CTX;


static ND_BOOL
ua_add_s64(
    ND_SINT64 A,
    ND_SINT64 B,
    ND_SINT64 *Result
    )
{
    if ((B > 0 && A > (ND_SINT64)(((ND_UINT64)0 - 1u) / 2u) - B) ||
        (B < 0 && A < (ND_SINT64)(-(((ND_UINT64)0 - 1u) / 2u) - 1u) - B))
    {
        return ND_FALSE;
    }

    *Result = A + B;
    return ND_TRUE;
}


static ND_BOOL
ua_charge(
    UA_AUDIT_CTX *Ctx
    )
{
    if (Ctx->BudgetDone)
    {
        return ND_FALSE;
    }

    if (Ctx->StepsUsed >= Ctx->Input->StepLimit)
    {
        Ctx->BudgetDone = ND_TRUE;
        return ND_FALSE;
    }

    Ctx->StepsUsed++;
    return ND_TRUE;
}


static ND_BOOL
ua_emit(
    UA_AUDIT_CTX *Ctx,
    ND_UINT32 FunctionBegin,
    ND_UINT32 Pc,
    ND_UINT32 UnwindRva,
    size_t SlotIndex,
    ND_UNWIND_AUDIT_KIND Kind,
    ND_UNWIND_AUDIT_PART Part,
    ND_UINT32 Register,
    ND_SINT64 ExpectedOffset,
    ND_SINT64 ActualOffset,
    ND_UINT32 ExpectedIdentity,
    ND_UINT32 ActualIdentity,
    ND_UINT32 Detail
    )
{
    if (Ctx->ItemCount >= Ctx->ItemCap)
    {
        ND_UINT32 newcap = (Ctx->ItemCap == 0) ? 16u : (Ctx->ItemCap * 2u);
        ND_UNWIND_AUDIT_ITEM *grown =
            (ND_UNWIND_AUDIT_ITEM *)realloc(Ctx->Items, newcap * sizeof(ND_UNWIND_AUDIT_ITEM));
        if (grown == ND_NULL)
        {
            return ND_FALSE;
        }

        Ctx->Items = grown;
        Ctx->ItemCap = newcap;
    }

    ND_UNWIND_AUDIT_ITEM *item = &Ctx->Items[Ctx->ItemCount];
    item->FunctionBegin = FunctionBegin;
    item->Pc = Pc;
    item->UnwindRva = UnwindRva;
    item->SlotIndex = SlotIndex;
    item->Kind = Kind;
    item->Part = Part;
    item->Register = Register;
    item->ExpectedOffset = ExpectedOffset;
    item->ActualOffset = ActualOffset;
    item->ExpectedIdentity = ExpectedIdentity;
    item->ActualIdentity = ActualIdentity;
    item->Detail = Detail;
    Ctx->ItemCount++;
    return ND_TRUE;
}


//
// Locate the span that contains [Rva, Rva+Length) and require the requested executable/non-executable kind.
//
static const ND_UINT8 *
ua_fetch(
    const ND_UNWIND_AUDIT_INPUT *Input,
    ND_UINT32 Rva,
    ND_UINT32 Length,
    ND_BOOL Executable,
    ND_UINT32 *Detail
    )
{
    ND_UINT64 end = (ND_UINT64)Rva + Length;

    for (ND_UINT32 i = 0; i < Input->SpanCount; i++)
    {
        const ND_UNWIND_SPAN *span = &Input->Spans[i];
        ND_UINT64 span_end = (ND_UINT64)span->Rva + span->Length;

        if ((ND_UINT64)span->Rva <= Rva && end <= span_end)
        {
            if (span->Executable != Executable)
            {
                *Detail = ND_UA_DETAIL_SPAN_MISSING;
                return ND_NULL;
            }

            return span->Bytes + (Rva - span->Rva);
        }
    }

    *Detail = ND_UA_DETAIL_SPAN_MISSING;
    return ND_NULL;
}


static int
ua_nonvol_index(
    ND_UINT32 Reg
    )
{
    for (int i = 0; i < UA_NONVOL_COUNT; i++)
    {
        if (uaNonVolRegs[i] == Reg)
        {
            return i;
        }
    }

    return -1;
}


//
// Translate an ABI unwind register encoding into a non-volatile index. Returns -1 for illegal encodings.
//
static int
ua_abi_reg_index(
    ND_UINT32 Encoding
    )
{
    switch (Encoding)
    {
    case 3: return 0;   // RBX
    case 5: return 1;   // RBP
    case 6: return 2;   // RSI
    case 7: return 3;   // RDI
    case 12: return 4;  // R12
    case 13: return 5;  // R13
    case 14: return 6;  // R14
    case 15: return 7;  // R15
    default: return -1;
    }
}


static ND_UINT32
ua_read_le16(
    const ND_UINT8 *P
    )
{
    return (ND_UINT32)P[0] | ((ND_UINT32)P[1] << 8);
}


static ND_UINT32
ua_read_le32(
    const ND_UINT8 *P
    )
{
    return (ND_UINT32)P[0] | ((ND_UINT32)P[1] << 8) |
           ((ND_UINT32)P[2] << 16) | ((ND_UINT32)P[3] << 24);
}


//
// Mark a record parse failure with its verdict class and evidence detail.
//
static void
ua_parse_fail(
    UA_RECORD *Record,
    ND_UNWIND_AUDIT_KIND Kind,
    ND_UINT32 Detail,
    size_t Slot
    )
{
    Record->ParseOk = ND_FALSE;
    Record->ParseKind = Kind;
    Record->ParseDetail = Detail;
    if (Slot != SIZE_MAX)
    {
        Record->ParseSlot = Slot;
    }
}


//
// Parse one UNWIND_INFO structure. Parse failures are recorded inside the record; a partially parsed record is
// still returned so callers can emit evidence at the right location.
//
static void
ua_parse_record(
    const ND_UNWIND_AUDIT_INPUT *Input,
    ND_UINT32 UnwindRva,
    UA_RECORD *Record
    )
{
    nd_memzero(Record, sizeof(*Record));
    Record->UnwindRva = UnwindRva;
    Record->ParseSlot = SIZE_MAX;

    ND_UINT32 detail = ND_UA_DETAIL_NONE;
    const ND_UINT8 *header = ua_fetch(Input, UnwindRva, 4, ND_FALSE, &detail);
    if (header == ND_NULL)
    {
        ua_parse_fail(Record, ND_UA_KIND_MALFORMED, detail, SIZE_MAX);
        return;
    }

    Record->Version = header[0] & 0x07;
    Record->Flags = header[0] >> 3;
    Record->PrologSize = header[1];
    Record->CodeCount = header[2];
    Record->FrameRegister = header[3] & 0x0F;
    Record->FrameOffsetScaled = header[3] >> 4;

    // Any version other than 1 is a format this interface does not support.
    if (Record->Version != 1)
    {
        ua_parse_fail(Record, ND_UA_KIND_UNSUPPORTED, ND_UA_DETAIL_RECORD_VERSION, SIZE_MAX);
        return;
    }

    // Handler flags other than CHAININFO (language/handler scope) are outside the supported subset.
    if (Record->Flags != 0 && Record->Flags != UA_FLAG_CHAININFO)
    {
        ua_parse_fail(Record, ND_UA_KIND_UNSUPPORTED, ND_UA_DETAIL_RECORD_VERSION, SIZE_MAX);
        return;
    }

    // Frame register 0 means absent; an illegal encoding is corrupt data.
    if (Record->FrameRegister != 0 &&
        ua_abi_reg_index(Record->FrameRegister) < 0)
    {
        ua_parse_fail(Record, ND_UA_KIND_MALFORMED, ND_UA_DETAIL_RECORD_REGISTER, SIZE_MAX);
        return;
    }

    ND_UINT32 code_bytes = (ND_UINT32)Record->CodeCount * 2u;
    const ND_UINT8 *codes = ua_fetch(Input, UnwindRva + 4, code_bytes, ND_FALSE, &detail);
    if (codes == ND_NULL)
    {
        ua_parse_fail(Record, ND_UA_KIND_MALFORMED, ND_UA_DETAIL_RECORD_TRUNCATED, SIZE_MAX);
        return;
    }

    ND_UINT32 padded = (Record->CodeCount + 1u) & ~1u;
    if (Record->Flags == UA_FLAG_CHAININFO)
    {
        ND_UINT32 need = 4u + padded * 2u + 12u;
        const ND_UINT8 *tail = ua_fetch(Input, UnwindRva, need, ND_FALSE, &detail);
        if (tail == ND_NULL)
        {
            ua_parse_fail(Record, ND_UA_KIND_MALFORMED, ND_UA_DETAIL_RECORD_TRUNCATED, SIZE_MAX);
            return;
        }

        const ND_UINT8 *chain = tail + 4u + padded * 2u;
        Record->HasChain = ND_TRUE;
        Record->ChainBegin = ua_read_le32(chain);
        Record->ChainEnd = ua_read_le32(chain + 4);
        Record->ChainUnwind = ua_read_le32(chain + 8);
        Record->ChainRva = UnwindRva + 4u + padded * 2u;
    }

    ND_UINT8 previous_offset = 255u;
    ND_UINT32 slot = 0;
    while (slot < Record->CodeCount)
    {
        ND_UINT8 code_offset = codes[slot * 2u];
        ND_UINT8 op = codes[slot * 2u + 1u] & 0x0F;
        ND_UINT8 opinfo = codes[slot * 2u + 1u] >> 4;

        // A fully zero slot is the even-count tail padding, never a real operation (real CodeOffsets are > 0).
        if (code_offset == 0u && op == 0u && opinfo == 0u)
        {
            if (slot != Record->CodeCount - 1u)
            {
                ua_parse_fail(Record, ND_UA_KIND_MALFORMED, ND_UA_DETAIL_RECORD_ORDER, slot);
                return;
            }
            break;
        }

        if (Record->CodeNum >= UA_MAX_CODES)
        {
            ua_parse_fail(Record, ND_UA_KIND_MALFORMED, ND_UA_DETAIL_RECORD_TRUNCATED, slot);
            return;
        }

        // Operations 6..9 (SAVE_XMM, SAVE_XMM_FAR, SAVE_XMM128, SAVE_XMM128_FAR) and the machine frame /
        // context push operations are part of the ABI but explicitly outside this interface's subset.
        if (op > UA_UWOP_MAX_SUPPORTED)
        {
            ua_parse_fail(Record, ND_UA_KIND_UNSUPPORTED, ND_UA_DETAIL_RECORD_CODE, slot);
            return;
        }

        if (code_offset >= previous_offset)
        {
            ua_parse_fail(Record, ND_UA_KIND_MALFORMED, ND_UA_DETAIL_RECORD_ORDER, slot);
            return;
        }
        previous_offset = code_offset;

        UA_UCODE *uc = &Record->Codes[Record->CodeNum];
        uc->CodeOffset = code_offset;
        uc->Op = op;
        uc->OpInfo = opinfo;
        uc->PrimaryIndex = (ND_UINT16)slot;

        switch (op)
        {
        case UA_UWOP_PUSH_NONVOL:
            if (ua_abi_reg_index(opinfo) < 0)
            {
                ua_parse_fail(Record, ND_UA_KIND_MALFORMED, ND_UA_DETAIL_RECORD_REGISTER, slot);
                return;
            }
            uc->RawSlots = 1;
            slot += 1;
            break;

        case UA_UWOP_ALLOC_SMALL:
            uc->Value = (ND_UINT32)opinfo * 8u + 8u;
            uc->RawSlots = 1;
            slot += 1;
            break;

        case UA_UWOP_SET_FPREG:
            if (opinfo != 0)
            {
                ua_parse_fail(Record, ND_UA_KIND_MALFORMED, ND_UA_DETAIL_RECORD_RESERVED, slot);
                return;
            }
            uc->RawSlots = 1;
            slot += 1;
            break;

        case UA_UWOP_SAVE_NONVOL:
            if (ua_abi_reg_index(opinfo) < 0)
            {
                ua_parse_fail(Record, ND_UA_KIND_MALFORMED, ND_UA_DETAIL_RECORD_REGISTER, slot);
                return;
            }
            if (slot + 1u >= Record->CodeCount)
            {
                ua_parse_fail(Record, ND_UA_KIND_MALFORMED, ND_UA_DETAIL_RECORD_TRUNCATED, slot);
                return;
            }
            uc->Value = (ND_UINT32)ua_read_le16(codes + (slot + 1u) * 2u) * 8u;
            uc->RawSlots = 2;
            slot += 2;
            break;

        case UA_UWOP_ALLOC_LARGE:
            if (opinfo == 0)
            {
                if (slot + 1u >= Record->CodeCount)
                {
                    ua_parse_fail(Record, ND_UA_KIND_MALFORMED, ND_UA_DETAIL_RECORD_TRUNCATED, slot);
                    return;
                }
                ND_UINT32 scaled = ua_read_le16(codes + (slot + 1u) * 2u);
                if (scaled > 0x1FFFFFFFu)
                {
                    ua_parse_fail(Record, ND_UA_KIND_MALFORMED, ND_UA_DETAIL_RECORD_RESERVED, slot);
                    return;
                }
                uc->Value = scaled * 8u;
                uc->RawSlots = 2;
                slot += 2;
            }
            else if (opinfo == 1)
            {
                if (slot + 2u >= Record->CodeCount)
                {
                    ua_parse_fail(Record, ND_UA_KIND_MALFORMED, ND_UA_DETAIL_RECORD_TRUNCATED, slot);
                    return;
                }
                ND_UINT32 raw = ua_read_le16(codes + (slot + 1u) * 2u) |
                                (ua_read_le16(codes + (slot + 2u) * 2u) << 16);
                if (raw == 0u || (raw % 8u) != 0u)
                {
                    ua_parse_fail(Record, ND_UA_KIND_MALFORMED, ND_UA_DETAIL_RECORD_RESERVED, slot);
                    return;
                }
                uc->Value = raw;
                uc->RawSlots = 3;
                slot += 3;
            }
            else
            {
                ua_parse_fail(Record, ND_UA_KIND_MALFORMED, ND_UA_DETAIL_RECORD_RESERVED, slot);
                return;
            }
            break;

        case UA_UWOP_SAVE_NONVOL_FAR:
            if (ua_abi_reg_index(opinfo) < 0)
            {
                ua_parse_fail(Record, ND_UA_KIND_MALFORMED, ND_UA_DETAIL_RECORD_REGISTER, slot);
                return;
            }
            if (slot + 1u >= Record->CodeCount)
            {
                ua_parse_fail(Record, ND_UA_KIND_MALFORMED, ND_UA_DETAIL_RECORD_TRUNCATED, slot);
                return;
            }
            uc->Value = ua_read_le16(codes + (slot + 1u) * 2u);
            uc->RawSlots = 2;
            slot += 2;
            break;

        default:
            ua_parse_fail(Record, ND_UA_KIND_UNSUPPORTED, ND_UA_DETAIL_RECORD_CODE, slot);
            return;
        }

        Record->CodeNum++;
    }

    Record->ParseOk = ND_TRUE;
}


//
// Abstract state helpers.
//
static void
ua_state_entry(
    UA_STATE *State
    )
{
    nd_memzero(State, sizeof(*State));
    State->SlotCount = 1;
    State->Slots[0].Offset = 0;
    State->Slots[0].Identity = UA_ID_RETURN_SLOT;
    for (int i = 0; i < UA_NONVOL_COUNT; i++)
    {
        State->RegValue[i] = UA_ID_REG_ENTRY(i);
    }
}


static UA_SLOT *
ua_find_slot(
    UA_STATE *State,
    ND_SINT64 Offset
    )
{
    for (ND_UINT32 i = 0; i < State->SlotCount; i++)
    {
        if (State->Slots[i].Offset == Offset)
        {
            return &State->Slots[i];
        }
    }

    return ND_NULL;
}


static ND_BOOL
ua_write_slot(
    UA_STATE *State,
    ND_SINT64 Offset,
    ND_UINT32 Identity
    )
{
    UA_SLOT *existing = ua_find_slot(State, Offset);
    if (existing != ND_NULL)
    {
        existing->Identity = Identity;
        return ND_TRUE;
    }

    if (State->SlotCount >= UA_MAX_SLOTS)
    {
        return ND_FALSE;
    }

    State->Slots[State->SlotCount].Offset = Offset;
    State->Slots[State->SlotCount].Identity = Identity;
    State->SlotCount++;
    return ND_TRUE;
}


static ND_UINT32
ua_read_slot(
    const UA_STATE *State,
    ND_SINT64 Offset
    )
{
    for (ND_UINT32 i = 0; i < State->SlotCount; i++)
    {
        if (State->Slots[i].Offset == Offset)
        {
            return State->Slots[i].Identity;
        }
    }

    return UA_ID_NONE;
}


//
// Decode one instruction at Rva with the exact span bound so truncation is rejected.
//
static ND_BOOL
ua_decode_at(
    UA_AUDIT_CTX *Ctx,
    ND_UINT32 Rva,
    ND_UINT32 HardEnd,
    UA_INSN *Out,
    ND_UINT32 *Detail
    )
{
    ND_UINT32 available = HardEnd - Rva;
    const ND_UINT8 *code = ua_fetch(Ctx->Input, Rva, available, ND_TRUE, Detail);
    if (code == ND_NULL)
    {
        return ND_FALSE;
    }

    if (!ua_charge(Ctx))
    {
        *Detail = ND_UA_DETAIL_BUDGET;
        return ND_FALSE;
    }

    INSTRUX ix;
    NDSTATUS st = NdDecodeEx(&ix, code, available, ND_CODE_64, ND_DATA_64);
    if (!ND_SUCCESS(st))
    {
        *Detail = ND_UA_DETAIL_INSTRUCTION_TRUNCATED;
        return ND_FALSE;
    }

    if (ix.Length == 0 || ix.Length > available)
    {
        *Detail = ND_UA_DETAIL_INSTRUCTION_TRUNCATED;
        return ND_FALSE;
    }

    Out->Decoded = ix;
    Out->Rva = Rva;
    Out->Length = ix.Length;
    Out->EndOffset = 0;
    return ND_TRUE;
}


//
// Decode without charging the step budget. Used only to re-scan bytes that were already charged during the
// prolog analysis, so the reported step count never double counts an instruction.
//
static ND_BOOL
ua_decode_nofee(
    UA_AUDIT_CTX *Ctx,
    ND_UINT32 Rva,
    ND_UINT32 HardEnd,
    UA_INSN *Out
    )
{
    ND_UINT32 detail = ND_UA_DETAIL_NONE;
    ND_UINT32 available = HardEnd - Rva;
    const ND_UINT8 *code = ua_fetch(Ctx->Input, Rva, available, ND_TRUE, &detail);
    if (code == ND_NULL)
    {
        return ND_FALSE;
    }

    INSTRUX ix;
    if (!ND_SUCCESS(NdDecodeEx(&ix, code, available, ND_CODE_64, ND_DATA_64)))
    {
        return ND_FALSE;
    }
    if (ix.Length == 0 || ix.Length > available)
    {
        return ND_FALSE;
    }

    Out->Decoded = ix;
    Out->Rva = Rva;
    Out->Length = ix.Length;
    Out->EndOffset = 0;
    return ND_TRUE;
}


static ND_BOOL
ua_is_gpr64(
    const ND_OPERAND *Op,
    ND_UINT32 Reg
    )
{
    return Op->Type == ND_OP_REG &&
           Op->Info.Register.Type == ND_REG_GPR &&
           Op->Size == ND_SIZE_64BIT &&
           Op->Info.Register.Reg == Reg;
}


//
// Classify a decoded prolog instruction into the supported straight-line subset.
//
static UA_PKIND
ua_classify_prolog(
    const UA_INSN *Insn,
    ND_UINT32 *RegIndex,
    ND_SINT64 *Imm,
    ND_UINT32 *MemBase
    )
{
    const INSTRUX *ix = &Insn->Decoded;
    *RegIndex = UINT32_MAX;
    *Imm = 0;
    *MemBase = UINT32_MAX;

    if (ix->Instruction == ND_INS_NOP)
    {
        return UA_P_NOP;
    }

    if (ix->Instruction == ND_INS_PUSH && ix->OperandsCount >= 2)
    {
        const ND_OPERAND *src = &ix->Operands[0];
        const ND_OPERAND *mem = &ix->Operands[1];
        if (src->Type == ND_OP_REG && src->Info.Register.Type == ND_REG_GPR &&
            src->Size == ND_SIZE_64BIT &&
            mem->Type == ND_OP_MEM && mem->Info.Memory.IsStack &&
            mem->Info.Memory.HasBase && mem->Info.Memory.Base == NDR_RSP)
        {
            int idx = ua_nonvol_index(src->Info.Register.Reg);
            if (idx >= 0)
            {
                *RegIndex = (ND_UINT32)idx;
                return UA_P_PUSH;
            }
        }
        return UA_P_UNSUPPORTED;
    }

    if (ix->Instruction == ND_INS_SUB && ix->OperandsCount >= 2)
    {
        const ND_OPERAND *dst = &ix->Operands[0];
        const ND_OPERAND *src = &ix->Operands[1];
        if (ua_is_gpr64(dst, NDR_RSP) && src->Type == ND_OP_IMM &&
            src->Info.Immediate.Imm > 0 &&
            src->Info.Immediate.Imm <= (ND_UINT64)(((ND_UINT64)0 - 1u) / 2u))
        {
            *Imm = (ND_SINT64)src->Info.Immediate.Imm;
            return UA_P_SUB_RSP;
        }
        return UA_P_UNSUPPORTED;
    }

    if (ix->Instruction == ND_INS_MOV && ix->OperandsCount >= 2)
    {
        const ND_OPERAND *dst = &ix->Operands[0];
        const ND_OPERAND *src = &ix->Operands[1];

        // Frame establishment: MOV frame, RSP.
        if (dst->Type == ND_OP_REG && dst->Info.Register.Type == ND_REG_GPR &&
            dst->Size == ND_SIZE_64BIT && ua_is_gpr64(src, NDR_RSP))
        {
            int idx = ua_nonvol_index(dst->Info.Register.Reg);
            if (idx >= 0)
            {
                *RegIndex = (ND_UINT32)idx;
                return UA_P_FRAME_MOV;
            }
            return UA_P_UNSUPPORTED;
        }

        // 64 bit non-volatile save: MOV [RSP/frame+disp], reg.
        if (dst->Type == ND_OP_MEM && dst->Size == ND_SIZE_64BIT &&
            dst->Info.Memory.HasBase && !dst->Info.Memory.HasIndex &&
            (dst->Info.Memory.Base == NDR_RSP || ua_nonvol_index(dst->Info.Memory.Base) >= 0) &&
            src->Type == ND_OP_REG && src->Info.Register.Type == ND_REG_GPR &&
            src->Size == ND_SIZE_64BIT)
        {
            int idx = ua_nonvol_index(src->Info.Register.Reg);
            if (idx >= 0)
            {
                *RegIndex = (ND_UINT32)idx;
                *MemBase = dst->Info.Memory.Base;
                *Imm = (ND_SINT64)dst->Info.Memory.Disp;
                return UA_P_SAVE;
            }
        }
        return UA_P_UNSUPPORTED;
    }

    if (ix->Instruction == ND_INS_LEA && ix->OperandsCount >= 2)
    {
        const ND_OPERAND *dst = &ix->Operands[0];
        const ND_OPERAND *src = &ix->Operands[1];
        if (dst->Type == ND_OP_REG && dst->Info.Register.Type == ND_REG_GPR &&
            dst->Size == ND_SIZE_64BIT &&
            src->Type == ND_OP_MEM && src->Info.Memory.IsAG &&
            src->Info.Memory.HasBase && !src->Info.Memory.HasIndex &&
            src->Info.Memory.Base == NDR_RSP)
        {
            int idx = ua_nonvol_index(dst->Info.Register.Reg);
            if (idx >= 0)
            {
                *RegIndex = (ND_UINT32)idx;
                *Imm = (ND_SINT64)src->Info.Memory.Disp;
                return UA_P_FRAME_LEA;
            }
        }
        return UA_P_UNSUPPORTED;
    }

    return UA_P_UNSUPPORTED;
}


//
// Apply one classified prolog instruction to the abstract state.
//
static ND_BOOL
ua_apply_prolog_insn(
    const UA_PINSN *P,
    UA_STATE *State,
    ND_UINT32 *Detail
    )
{
    ND_SINT64 off;

    switch (P->Kind)
    {
    case UA_P_NOP:
        return ND_TRUE;

    case UA_P_PUSH:
        if (!ua_add_s64(State->RspRel, -8, &off))
        {
            *Detail = ND_UA_DETAIL_INSTRUCTION_UNSUPPORTED;
            return ND_FALSE;
        }
        State->RspRel = off;
        if (!ua_write_slot(State, off, State->RegValue[P->RegIndex]))
        {
            *Detail = ND_UA_DETAIL_INSTRUCTION_UNSUPPORTED;
            return ND_FALSE;
        }
        return ND_TRUE;

    case UA_P_SUB_RSP:
        if (!ua_add_s64(State->RspRel, -P->Imm, &off))
        {
            *Detail = ND_UA_DETAIL_INSTRUCTION_UNSUPPORTED;
            return ND_FALSE;
        }
        State->RspRel = off;
        return ND_TRUE;

    case UA_P_SAVE:
    {
        ND_SINT64 base_rel = (P->MemBase == NDR_RSP) ? State->RspRel :
                            (State->HasFrame && State->FrameReg == P->MemBase) ? State->FrameOff : 0;
        if (P->MemBase != NDR_RSP && !(State->HasFrame && State->FrameReg == P->MemBase))
        {
            *Detail = ND_UA_DETAIL_INSTRUCTION_UNSUPPORTED;
            return ND_FALSE;
        }
        if (!ua_add_s64(base_rel, P->Imm, &off))
        {
            *Detail = ND_UA_DETAIL_INSTRUCTION_UNSUPPORTED;
            return ND_FALSE;
        }
        if (!ua_write_slot(State, off, State->RegValue[P->RegIndex]))
        {
            *Detail = ND_UA_DETAIL_INSTRUCTION_UNSUPPORTED;
            return ND_FALSE;
        }
        return ND_TRUE;
    }

    case UA_P_FRAME_MOV:
        if (State->HasFrame)
        {
            *Detail = ND_UA_DETAIL_INSTRUCTION_UNSUPPORTED;
            return ND_FALSE;
        }
        State->HasFrame = ND_TRUE;
        State->FrameReg = uaNonVolRegs[P->RegIndex];
        State->FrameOff = State->RspRel;
        State->RegValue[P->RegIndex] = UA_ID_FRAME;
        return ND_TRUE;

    case UA_P_FRAME_LEA:
        if (State->HasFrame)
        {
            *Detail = ND_UA_DETAIL_INSTRUCTION_UNSUPPORTED;
            return ND_FALSE;
        }
        if (!ua_add_s64(State->RspRel, P->Imm, &off))
        {
            *Detail = ND_UA_DETAIL_INSTRUCTION_UNSUPPORTED;
            return ND_FALSE;
        }
        State->HasFrame = ND_TRUE;
        State->FrameReg = uaNonVolRegs[P->RegIndex];
        State->FrameOff = off;
        State->RegValue[P->RegIndex] = UA_ID_FRAME;
        return ND_TRUE;

    default:
        *Detail = ND_UA_DETAIL_INSTRUCTION_UNSUPPORTED;
        return ND_FALSE;
    }
}


//
// Apply one primary unwind operation (in ascending execution order) to the declared abstract state.
//
static ND_BOOL
ua_apply_ucode(
    const UA_RECORD *Record,
    const UA_UCODE *Uc,
    UA_STATE *State,
    ND_UINT32 *Detail
    )
{
    ND_SINT64 off;

    switch (Uc->Op)
    {
    case UA_UWOP_PUSH_NONVOL:
    {
        int idx = ua_abi_reg_index(Uc->OpInfo);
        if (!ua_add_s64(State->RspRel, -8, &off))
        {
            *Detail = ND_UA_DETAIL_RECORD_CODE;
            return ND_FALSE;
        }
        State->RspRel = off;
        if (!ua_write_slot(State, off, UA_ID_REG_ENTRY(idx)))
        {
            *Detail = ND_UA_DETAIL_RECORD_CODE;
            return ND_FALSE;
        }
        return ND_TRUE;
    }

    case UA_UWOP_ALLOC_SMALL:
    case UA_UWOP_ALLOC_LARGE:
        if (!ua_add_s64(State->RspRel, -(ND_SINT64)Uc->Value, &off))
        {
            *Detail = ND_UA_DETAIL_RECORD_CODE;
            return ND_FALSE;
        }
        State->RspRel = off;
        return ND_TRUE;

    case UA_UWOP_SET_FPREG:
    {
        if (Record->FrameRegister == 0)
        {
            *Detail = ND_UA_DETAIL_RECORD_REGISTER;
            return ND_FALSE;
        }
        int idx = ua_abi_reg_index(Record->FrameRegister);
        if (idx < 0)
        {
            *Detail = ND_UA_DETAIL_RECORD_REGISTER;
            return ND_FALSE;
        }
        ND_SINT64 fpoff;
        if (!ua_add_s64(State->RspRel, (ND_SINT64)Record->FrameOffsetScaled * 16, &fpoff))
        {
            *Detail = ND_UA_DETAIL_RECORD_CODE;
            return ND_FALSE;
        }
        State->HasFrame = ND_TRUE;
        State->FrameReg = uaNonVolRegs[idx];
        State->FrameOff = fpoff;
        State->RegValue[idx] = UA_ID_FRAME;
        return ND_TRUE;
    }

    case UA_UWOP_SAVE_NONVOL:
    case UA_UWOP_SAVE_NONVOL_FAR:
    {
        int idx = ua_abi_reg_index(Uc->OpInfo);
        // The save slot is Uc->Value bytes above the RSP at the save point, inside the fixed allocation area.
        if (!ua_add_s64(State->RspRel, (ND_SINT64)Uc->Value, &off))
        {
            *Detail = ND_UA_DETAIL_RECORD_CODE;
            return ND_FALSE;
        }
        if (!ua_write_slot(State, off, UA_ID_REG_ENTRY(idx)))
        {
            *Detail = ND_UA_DETAIL_RECORD_CODE;
            return ND_FALSE;
        }
        return ND_TRUE;
    }

    default:
        *Detail = ND_UA_DETAIL_RECORD_CODE;
        return ND_FALSE;
    }
}

//
// Evidence emitted while comparing a declared and an actual abstract state at one prolog boundary.
//
typedef struct _UA_WRITTEN
{
    ND_SINT64   Offsets[UA_MAX_SLOTS];
    ND_UINT32   Count;
} UA_WRITTEN;

static ND_BOOL
ua_mark_written(
    UA_WRITTEN *Written,
    ND_SINT64 Offset
    )
{
    for (ND_UINT32 i = 0; i < Written->Count; i++)
    {
        if (Written->Offsets[i] == Offset)
        {
            return ND_TRUE;
        }
    }

    if (Written->Count >= UA_MAX_SLOTS)
    {
        return ND_FALSE;
    }

    Written->Offsets[Written->Count++] = Offset;
    return ND_TRUE;
}

static void
ua_compare_boundary(
    UA_AUDIT_CTX *Ctx,
    ND_UINT32 FunctionBegin,
    ND_UINT32 Pc,
    ND_UINT32 UnwindRva,
    const UA_RECORD *Record,
    const UA_STATE *Declared,
    const UA_STATE *Actual,
    const UA_WRITTEN *Written
    )
{
    // RSP allocation must agree.
    if (Declared->RspRel == Actual->RspRel)
    {
        ua_emit(Ctx, FunctionBegin, Pc, UnwindRva, SIZE_MAX, ND_UA_KIND_MATCH, ND_UA_PART_PROLOG,
                NDR_RSP, Declared->RspRel, Actual->RspRel, 0, 0, ND_UA_DETAIL_STACK_SIZE);
    }
    else
    {
        ua_emit(Ctx, FunctionBegin, Pc, UnwindRva, SIZE_MAX, ND_UA_KIND_MISMATCH, ND_UA_PART_PROLOG,
                NDR_RSP, Declared->RspRel, Actual->RspRel, 0, 0, ND_UA_DETAIL_STACK_SIZE);
    }

    // Frame register relation.
    if (Record->FrameRegister != 0 || Declared->HasFrame || Actual->HasFrame)
    {
        ND_BOOL ok = Declared->HasFrame == Actual->HasFrame;
        if (ok && Declared->HasFrame)
        {
            ok = (Declared->FrameReg == Actual->FrameReg) && (Declared->FrameOff == Actual->FrameOff);
        }

        ua_emit(Ctx, FunctionBegin, Pc, UnwindRva, SIZE_MAX,
                ok ? ND_UA_KIND_MATCH : ND_UA_KIND_MISMATCH, ND_UA_PART_PROLOG,
                Actual->HasFrame ? Actual->FrameReg : NDR_RSP,
                Declared->FrameOff, Actual->FrameOff, 0, 0, ND_UA_DETAIL_FRAME_RELATION);
    }

    // Every slot this fragment touched must hold the same abstract identity on both sides.
    for (ND_UINT32 i = 0; i < Written->Count; i++)
    {
        ND_SINT64 off = Written->Offsets[i];
        ND_UINT32 did = ua_read_slot(Declared, off);
        ND_UINT32 aid = ua_read_slot(Actual, off);

        if (did == aid)
        {
            ua_emit(Ctx, FunctionBegin, Pc, UnwindRva, SIZE_MAX, ND_UA_KIND_MATCH, ND_UA_PART_PROLOG,
                    NDR_RSP, off, off, did, aid, ND_UA_DETAIL_SAVE_SLOT);
        }
        else if (did == UA_ID_NONE)
        {
            ua_emit(Ctx, FunctionBegin, Pc, UnwindRva, SIZE_MAX, ND_UA_KIND_MISMATCH, ND_UA_PART_PROLOG,
                    NDR_RSP, off, off, did, aid, ND_UA_DETAIL_UNDECLARED_SAVE);
        }
        else if (aid == UA_ID_NONE)
        {
            ua_emit(Ctx, FunctionBegin, Pc, UnwindRva, SIZE_MAX, ND_UA_KIND_MISMATCH, ND_UA_PART_PROLOG,
                    NDR_RSP, off, off, did, aid, ND_UA_DETAIL_MISSING_SAVE);
        }
        else
        {
            ua_emit(Ctx, FunctionBegin, Pc, UnwindRva, SIZE_MAX, ND_UA_KIND_MISMATCH, ND_UA_PART_PROLOG,
                    NDR_RSP, off, off, did, aid, ND_UA_DETAIL_SAVE_IDENTITY);
        }
    }
}


typedef struct _UA_CHAIN_NODE
{
    ND_UINT32      RtIndex;
    UA_RECORD      Record;
} UA_CHAIN_NODE;

typedef struct _UA_CHAIN
{
    UA_CHAIN_NODE  Nodes[UA_MAX_CHAIN_DEPTH]; // Stored leaf first, root last.
    ND_UINT32     Count;
    ND_BOOL        Broken;
    ND_BOOL        Cycle;
} UA_CHAIN;


//
// Resolve the CHAININFO links of one table entry. Parent triples must match a table entry exactly; repeated
// entries form a rejected cycle.
//
static void
ua_resolve_chain(
    const ND_UNWIND_AUDIT_INPUT *Input,
    ND_UINT32 RtIndex,
    UA_CHAIN *Chain
    )
{
    nd_memzero(Chain, sizeof(*Chain));
    ND_UINT32 current = RtIndex;

    for (;;)
    {
        if (Chain->Count >= UA_MAX_CHAIN_DEPTH)
        {
            Chain->Broken = ND_TRUE;
            return;
        }

        for (ND_UINT32 i = 0; i < Chain->Count; i++)
        {
            if (Chain->Nodes[i].RtIndex == current)
            {
                Chain->Cycle = ND_TRUE;
                return;
            }
        }

        UA_CHAIN_NODE *node = &Chain->Nodes[Chain->Count];
        node->RtIndex = current;
        ua_parse_record(Input, Input->RuntimeFunctions[current].UnwindData, &node->Record);
        Chain->Count++;

        if (!node->Record.ParseOk)
        {
            Chain->Broken = ND_TRUE;
            return;
        }

        if (!node->Record.HasChain)
        {
            return;
        }

        ND_UINT32 match = UINT32_MAX;
        for (ND_UINT32 i = 0; i < Input->RuntimeFunctionCount; i++)
        {
            const ND_RUNTIME_FUNCTION *rf = &Input->RuntimeFunctions[i];
            if (rf->BeginAddress == node->Record.ChainBegin &&
                rf->EndAddress == node->Record.ChainEnd &&
                rf->UnwindData == node->Record.ChainUnwind)
            {
                match = i;
                break;
            }
        }

        if (match == UINT32_MAX)
        {
            Chain->Broken = ND_TRUE;
            return;
        }

        current = match;
    }
}


//
// Decode and classify the straight-line prolog of one fragment.
//
static ND_BOOL
ua_decode_prolog(
    UA_AUDIT_CTX *Ctx,
    const ND_RUNTIME_FUNCTION *Rf,
    const UA_RECORD *Record,
    UA_PINSN *Out,
    ND_UINT32 *OutCount,
    ND_BOOL *UnsupportedSeen
    )
{
    *OutCount = 0;
    *UnsupportedSeen = ND_FALSE;

    ND_UINT32 off = 0;
    while (off < Record->PrologSize)
    {
        UA_INSN insn;
        ND_UINT32 detail = ND_UA_DETAIL_NONE;
        ND_UINT32 pc = Rf->BeginAddress + off;
        ND_UINT32 hard_end = Rf->BeginAddress + Record->PrologSize;

        if (!ua_decode_at(Ctx, pc, hard_end, &insn, &detail))
        {
            ua_emit(Ctx, Rf->BeginAddress, pc, Record->UnwindRva, SIZE_MAX,
                    detail == ND_UA_DETAIL_BUDGET ? ND_UA_KIND_BUDGET : ND_UA_KIND_MALFORMED,
                    ND_UA_PART_PROLOG, NDR_RSP, 0, 0, 0, 0,
                    detail == ND_UA_DETAIL_BUDGET ? ND_UA_DETAIL_BUDGET :
                                                    ND_UA_DETAIL_INSTRUCTION_TRUNCATED);
            return ND_FALSE;
        }

        if (*OutCount >= UA_MAX_INSTRUCTIONS)
        {
            ua_emit(Ctx, Rf->BeginAddress, pc, Record->UnwindRva, SIZE_MAX,
                    ND_UA_KIND_UNSUPPORTED, ND_UA_PART_PROLOG, NDR_RSP, 0, 0, 0, 0,
                    ND_UA_DETAIL_INSTRUCTION_UNSUPPORTED);
            return ND_FALSE;
        }

        UA_PINSN *p = &Out[*OutCount];
        nd_memzero(p, sizeof(*p));
        p->Insn = insn;
        p->Insn.EndOffset = off + insn.Length;
        p->Kind = ua_classify_prolog(&insn, &p->RegIndex, &p->Imm, &p->MemBase);

        if (p->Kind == UA_P_UNSUPPORTED)
        {
            *UnsupportedSeen = ND_TRUE;
            ua_emit(Ctx, Rf->BeginAddress, Rf->BeginAddress + p->Insn.EndOffset,
                    Record->UnwindRva, SIZE_MAX, ND_UA_KIND_UNSUPPORTED, ND_UA_PART_PROLOG,
                    NDR_RSP, 0, 0, 0, 0, ND_UA_DETAIL_INSTRUCTION_UNSUPPORTED);
        }

        (*OutCount)++;
        off += insn.Length;
    }

    return ND_TRUE;
}


//
// Analyze one fragment against its record, threading the abstract state from its parent fragment.
//
static ND_BOOL
ua_analyze_fragment(
    UA_AUDIT_CTX *Ctx,
    ND_UINT32 LeafBegin,
    const ND_RUNTIME_FUNCTION *Rf,
    const UA_RECORD *Record,
    UA_STATE *ActualInOut,
    UA_STATE *DeclaredInOut
    )
{
    UA_PINSN *pinsns = (UA_PINSN *)malloc(UA_MAX_INSTRUCTIONS * sizeof(UA_PINSN));
    if (pinsns == ND_NULL)
    {
        return ND_FALSE;
    }
    ND_UINT32 pinsn_count = 0;
    ND_BOOL unsupported = ND_FALSE;

    if (!ua_decode_prolog(Ctx, Rf, Record, pinsns, &pinsn_count, &unsupported))
    {
        free(pinsns);
        return ND_FALSE;
    }

    // Every primary CodeOffset must land on a real instruction end boundary.
    ND_UINT32 boundaries[UA_MAX_INSTRUCTIONS + 1];
    ND_UINT32 boundary_count = 0;
    boundaries[boundary_count++] = 0;
    for (ND_UINT32 i = 0; i < pinsn_count; i++)
    {
        boundaries[boundary_count++] = pinsns[i].Insn.EndOffset;
    }

    for (ND_UINT32 c = 0; c < Record->CodeNum; c++)
    {
        const UA_UCODE *uc = &Record->Codes[c];
        ND_BOOL hit = ND_FALSE;
        for (ND_UINT32 b = 0; b < boundary_count; b++)
        {
            if (boundaries[b] == uc->CodeOffset)
            {
                hit = ND_TRUE;
                break;
            }
        }

        if (!hit)
        {
            ua_emit(Ctx, LeafBegin, Rf->BeginAddress + uc->CodeOffset, Record->UnwindRva,
                    uc->PrimaryIndex, ND_UA_KIND_MALFORMED, ND_UA_PART_PROLOG,
                    NDR_RSP, 0, 0, 0, 0, ND_UA_DETAIL_RECORD_ORDER);
        }
    }

    UA_STATE actual = *ActualInOut;
    UA_STATE declared = *DeclaredInOut;
    UA_WRITTEN written;
    nd_memzero(&written, sizeof(written));

    // Entry boundary: nothing from this fragment has executed yet.
    ua_compare_boundary(Ctx, LeafBegin, Rf->BeginAddress, Record->UnwindRva, Record,
                        &declared, &actual, &written);

    for (ND_UINT32 i = 0; i < pinsn_count; i++)
    {
        const UA_PINSN *p = &pinsns[i];
        ND_UINT32 end_pc = Rf->BeginAddress + p->Insn.EndOffset;

        if (p->Kind != UA_P_UNSUPPORTED)
        {
            ND_UINT32 detail = ND_UA_DETAIL_NONE;
            if (!ua_apply_prolog_insn(p, &actual, &detail))
            {
                ua_emit(Ctx, LeafBegin, end_pc, Record->UnwindRva, SIZE_MAX,
                        ND_UA_KIND_UNSUPPORTED, ND_UA_PART_PROLOG, NDR_RSP, 0, 0, 0, 0, detail);
                unsupported = ND_TRUE;
            }
            else if (p->Kind == UA_P_PUSH || p->Kind == UA_P_SAVE)
            {
                ND_SINT64 slot_off = (p->Kind == UA_P_PUSH) ? actual.RspRel : 0;
                if (p->Kind == UA_P_SAVE)
                {
                    ND_SINT64 base_rel = (p->MemBase == NDR_RSP) ? actual.RspRel : actual.FrameOff;
                    ND_SINT64 full;
                    if (!ua_add_s64(base_rel, p->Imm, &full))
                    {
                        full = base_rel;
                    }
                    slot_off = full;
                }
                ua_mark_written(&written, slot_off);
            }
        }

        // Only primary operations whose CodeOffset equals this instruction boundary take effect now.
        for (ND_SINT32 c = (ND_SINT32)Record->CodeNum - 1; c >= 0; c--)
        {
            const UA_UCODE *uc = &Record->Codes[c];
            if (uc->CodeOffset != p->Insn.EndOffset)
            {
                continue;
            }

            if (!ua_charge(Ctx))
            {
                ua_emit(Ctx, LeafBegin, end_pc, Record->UnwindRva, uc->PrimaryIndex,
                        ND_UA_KIND_BUDGET, ND_UA_PART_PROLOG, NDR_RSP, 0, 0, 0, 0,
                        ND_UA_DETAIL_BUDGET);
                *ActualInOut = actual;
                *DeclaredInOut = declared;
                free(pinsns);
                return ND_FALSE;
            }

            ND_UINT32 detail = ND_UA_DETAIL_NONE;
            if (!ua_apply_ucode(Record, uc, &declared, &detail))
            {
                ua_emit(Ctx, LeafBegin, end_pc, Record->UnwindRva, uc->PrimaryIndex,
                        ND_UA_KIND_MALFORMED, ND_UA_PART_PROLOG, NDR_RSP, 0, 0, 0, 0, detail);
            }
            else if (uc->Op == UA_UWOP_PUSH_NONVOL ||
                     uc->Op == UA_UWOP_SAVE_NONVOL ||
                     uc->Op == UA_UWOP_SAVE_NONVOL_FAR)
            {
                ND_SINT64 slot_off = 0;
                if (uc->Op == UA_UWOP_PUSH_NONVOL)
                {
                    slot_off = declared.RspRel;
                }
                else
                {
                    ND_SINT64 full;
                    if (!ua_add_s64(declared.RspRel, (ND_SINT64)uc->Value, &full))
                    {
                        full = declared.RspRel;
                    }
                    slot_off = full;
                }
                ua_mark_written(&written, slot_off);
            }
        }

        ua_compare_boundary(Ctx, LeafBegin, end_pc, Record->UnwindRva, Record,
                            &declared, &actual, &written);
    }

    *ActualInOut = actual;
    *DeclaredInOut = declared;
    ND_BOOL result = !unsupported;
    free(pinsns);
    return result;
}

//
// Whole chain evidence and simulation. The chain stores the leaf fragment first and the root parent last.
//
static void
ua_audit_chain(
    UA_AUDIT_CTX *Ctx,
    ND_UINT32 LeafRtIndex,
    const UA_CHAIN *Chain,
    UA_STATE *ActualEnd,
    UA_STATE *DeclaredEnd,
    ND_BOOL *StructuralFailure
    )
{
    *StructuralFailure = ND_FALSE;

    const UA_RECORD *root = &Chain->Nodes[Chain->Count - 1].Record;

    for (ND_UINT32 n = 0; n < Chain->Count; n++)
    {
        const UA_CHAIN_NODE *node = &Chain->Nodes[n];
        const UA_RECORD *rec = &node->Record;
        ND_UINT32 leaf_begin = Ctx->Input->RuntimeFunctions[LeafRtIndex].BeginAddress;

        if (rec->FrameRegister != root->FrameRegister ||
            rec->FrameOffsetScaled != root->FrameOffsetScaled)
        {
            ua_emit(Ctx, leaf_begin,
                    Ctx->Input->RuntimeFunctions[node->RtIndex].BeginAddress,
                    rec->UnwindRva, SIZE_MAX, ND_UA_KIND_MALFORMED, ND_UA_PART_FUNCTION,
                    NDR_RSP, 0, 0, 0, 0, ND_UA_DETAIL_CHAIN_FRAME);
            *StructuralFailure = ND_TRUE;
        }

        if (n != Chain->Count - 1)
        {
            for (ND_UINT32 c = 0; c < rec->CodeNum; c++)
            {
                ND_UINT8 op = rec->Codes[c].Op;
                if (op == UA_UWOP_PUSH_NONVOL ||
                    op == UA_UWOP_ALLOC_LARGE ||
                    op == UA_UWOP_ALLOC_SMALL ||
                    op == UA_UWOP_SET_FPREG)
                {
                    ua_emit(Ctx, leaf_begin,
                            Ctx->Input->RuntimeFunctions[node->RtIndex].BeginAddress +
                                rec->Codes[c].CodeOffset,
                            rec->UnwindRva, rec->Codes[c].PrimaryIndex,
                            ND_UA_KIND_MALFORMED, ND_UA_PART_FUNCTION,
                            NDR_RSP, 0, 0, 0, 0, ND_UA_DETAIL_CHAIN_REDECLARATION);
                    *StructuralFailure = ND_TRUE;
                }
            }
        }
    }

    UA_STATE actual;
    UA_STATE declared;
    ua_state_entry(&actual);
    ua_state_entry(&declared);

    // Simulate from the root parent down to the leaf; the parent fixed allocation area never drifts.
    for (ND_SINT32 n = (ND_SINT32)Chain->Count - 1; n >= 0; n--)
    {
        const UA_CHAIN_NODE *node = &Chain->Nodes[n];
        const ND_RUNTIME_FUNCTION *rf = &Ctx->Input->RuntimeFunctions[node->RtIndex];

        if (Ctx->BudgetDone)
        {
            ua_emit(Ctx, Ctx->Input->RuntimeFunctions[LeafRtIndex].BeginAddress,
                    rf->BeginAddress, node->Record.UnwindRva, SIZE_MAX,
                    ND_UA_KIND_BUDGET, ND_UA_PART_FUNCTION, NDR_RSP, 0, 0, 0, 0,
                    ND_UA_DETAIL_BUDGET);
            *StructuralFailure = ND_TRUE;
            break;
        }

        ND_BOOL ok = ua_analyze_fragment(Ctx,
                                         Ctx->Input->RuntimeFunctions[LeafRtIndex].BeginAddress,
                                         rf, &node->Record, &actual, &declared);
        if (!ok)
        {
            *StructuralFailure = ND_TRUE;
            if (Ctx->BudgetDone)
            {
                break;
            }
        }
    }

    *ActualEnd = actual;
    *DeclaredEnd = declared;
}

//
// Epilog proof. Only the formal Win64 subset is accepted: an optional single ADD RSP,positive or
// LEA RSP,[frame+disp], zero or more POP non-volatile registers, then RET without immediate.
//
typedef enum _UA_EPHASE
{
    UA_E_ADJUST = 1,
    UA_E_POPS,
    UA_E_DONE,
} UA_EPHASE;

static ND_BOOL
ua_collect_saved_set(
    const UA_CHAIN *Chain,
    ND_BOOL Saved[UA_NONVOL_COUNT]
    )
{
    ND_BOOL any = ND_FALSE;
    for (int i = 0; i < UA_NONVOL_COUNT; i++)
    {
        Saved[i] = ND_FALSE;
    }

    for (ND_UINT32 n = 0; n < Chain->Count; n++)
    {
        const UA_RECORD *rec = &Chain->Nodes[n].Record;
        for (ND_UINT32 c = 0; c < rec->CodeNum; c++)
        {
            const UA_UCODE *uc = &rec->Codes[c];
            if (uc->Op == UA_UWOP_PUSH_NONVOL ||
                uc->Op == UA_UWOP_SAVE_NONVOL ||
                uc->Op == UA_UWOP_SAVE_NONVOL_FAR)
            {
                int idx = ua_abi_reg_index(uc->OpInfo);
                if (idx >= 0)
                {
                    Saved[idx] = ND_TRUE;
                    any = ND_TRUE;
                }
            }
        }
    }

    return any;
}


static void
ua_audit_epilog(
    UA_AUDIT_CTX *Ctx,
    const ND_RUNTIME_FUNCTION *Rf,
    const UA_CHAIN *Chain,
    const UA_STATE *DeclaredEnd,
    ND_UINT32 EpilogRva,
    ND_BOOL *EpilogProven
    )
{
    *EpilogProven = ND_FALSE;

    ND_BOOL saved[UA_NONVOL_COUNT];
    ua_collect_saved_set(Chain, saved);

    if (EpilogRva < Rf->BeginAddress || EpilogRva >= Rf->EndAddress)
    {
        ua_emit(Ctx, Rf->BeginAddress, EpilogRva, Chain->Nodes[0].Record.UnwindRva, SIZE_MAX,
                ND_UA_KIND_MALFORMED, ND_UA_PART_EPILOG, NDR_RSP, 0, 0, 0, 0,
                ND_UA_DETAIL_EPILOG_RANGE);
        return;
    }

    // A start inside the prolog must sit exactly on an instruction end boundary; landing mid-instruction is
    // malformed rather than an unsupported epilog sequence.
    const UA_RECORD *leaf_rec = &Chain->Nodes[0].Record;
    ND_UINT32 prolog_end = Rf->BeginAddress + leaf_rec->PrologSize;
    if (EpilogRva > Rf->BeginAddress && EpilogRva < prolog_end)
    {
        ND_BOOL on_boundary = ND_FALSE;
        ND_UINT32 scan = Rf->BeginAddress;
        while (scan < prolog_end)
        {
            UA_INSN probe;
            if (!ua_decode_nofee(Ctx, scan, prolog_end, &probe))
            {
                break;
            }
            scan += probe.Length;
            if (scan == EpilogRva)
            {
                on_boundary = ND_TRUE;
                break;
            }
        }

        if (!on_boundary)
        {
            ua_emit(Ctx, Rf->BeginAddress, EpilogRva, leaf_rec->UnwindRva, SIZE_MAX,
                    ND_UA_KIND_MALFORMED, ND_UA_PART_EPILOG, NDR_RSP, 0, 0, 0, 0,
                    ND_UA_DETAIL_EPILOG_RANGE);
            return;
        }
    }

    // Body entry state: slots survive with their entry identities, every saved register carries its own
    // independent body produced identity, and only the frame register keeps a known frame address relation.
    UA_STATE state = *DeclaredEnd;
    for (int i = 0; i < UA_NONVOL_COUNT; i++)
    {
        if (saved[i])
        {
            state.RegValue[i] = UA_ID_REG_BODY(i);
        }
    }
    if (state.HasFrame)
    {
        int fidx = ua_nonvol_index(state.FrameReg);
        if (fidx >= 0)
        {
            state.RegValue[fidx] = UA_ID_FRAME;
        }
    }

    ND_BOOL contract = Ctx->Input->BodyContractDeclared;
    if (!contract)
    {
        ua_emit(Ctx, Rf->BeginAddress, EpilogRva,
                Chain->Nodes[0].Record.UnwindRva, SIZE_MAX,
                ND_UA_KIND_UNKNOWN, ND_UA_PART_EPILOG, NDR_RSP, 0, 0, 0, 0,
                ND_UA_DETAIL_BODY_CONTRACT);
    }

    ND_UINT32 restore_kind[UA_NONVOL_COUNT];
    for (int i = 0; i < UA_NONVOL_COUNT; i++)
    {
        restore_kind[i] = UA_ID_NONE;
    }

    UA_EPHASE phase = UA_E_ADJUST;
    ND_UINT32 pc = EpilogRva;
    ND_BOOL saw_ret = ND_FALSE;
    ND_BOOL grammar_failed = ND_FALSE;
    ND_BOOL budget_hit = ND_FALSE;
    ND_UINT32 unwind_rva = Chain->Nodes[0].Record.UnwindRva;

    while (pc < Rf->EndAddress && !saw_ret && !grammar_failed && !budget_hit)
    {
        UA_INSN insn;
        ND_UINT32 detail = ND_UA_DETAIL_NONE;
        if (!ua_decode_at(Ctx, pc, Rf->EndAddress, &insn, &detail))
        {
            if (detail == ND_UA_DETAIL_BUDGET)
            {
                ua_emit(Ctx, Rf->BeginAddress, pc, unwind_rva, SIZE_MAX,
                        ND_UA_KIND_BUDGET, ND_UA_PART_EPILOG, NDR_RSP, 0, 0, 0, 0,
                        ND_UA_DETAIL_BUDGET);
                budget_hit = ND_TRUE;
            }
            else
            {
                ua_emit(Ctx, Rf->BeginAddress, pc, unwind_rva, SIZE_MAX,
                        ND_UA_KIND_MALFORMED, ND_UA_PART_EPILOG, NDR_RSP, 0, 0, 0, 0,
                        ND_UA_DETAIL_INSTRUCTION_TRUNCATED);
                grammar_failed = ND_TRUE;
            }
            break;
        }

        ND_UINT32 next_pc = pc + insn.Length;
        const INSTRUX *ix = &insn.Decoded;

        if (phase == UA_E_ADJUST && ix->Instruction == ND_INS_ADD && ix->OperandsCount >= 2)
        {
            const ND_OPERAND *dst = &ix->Operands[0];
            const ND_OPERAND *src = &ix->Operands[1];
            if (ua_is_gpr64(dst, NDR_RSP) && src->Type == ND_OP_IMM &&
                src->Info.Immediate.Imm > 0)
            {
                ND_SINT64 next;
                ND_BOOL ok = ua_add_s64(state.RspRel, (ND_SINT64)src->Info.Immediate.Imm, &next);
                if (!ok)
                {
                    ua_emit(Ctx, Rf->BeginAddress, next_pc, unwind_rva, SIZE_MAX,
                            ND_UA_KIND_MALFORMED, ND_UA_PART_EPILOG, NDR_RSP, 0, 0, 0, 0,
                            ND_UA_DETAIL_EPILOG_GRAMMAR);
                    grammar_failed = ND_TRUE;
                }
                else
                {
                    state.RspRel = next;
                    ua_emit(Ctx, Rf->BeginAddress, next_pc, unwind_rva, SIZE_MAX,
                            contract ? ND_UA_KIND_MATCH : ND_UA_KIND_UNKNOWN,
                            ND_UA_PART_EPILOG, NDR_RSP, next, next, 0, 0,
                            ND_UA_DETAIL_STACK_SIZE);
                    phase = UA_E_POPS;
                }
            }
            else
            {
                ua_emit(Ctx, Rf->BeginAddress, pc, unwind_rva, SIZE_MAX,
                        ND_UA_KIND_UNSUPPORTED, ND_UA_PART_EPILOG, NDR_RSP, 0, 0, 0, 0,
                        ND_UA_DETAIL_EPILOG_GRAMMAR);
                grammar_failed = ND_TRUE;
            }
        }
        else if (phase == UA_E_ADJUST && ix->Instruction == ND_INS_LEA && ix->OperandsCount >= 2)
        {
            const ND_OPERAND *dst = &ix->Operands[0];
            const ND_OPERAND *src = &ix->Operands[1];
            if (ua_is_gpr64(dst, NDR_RSP) && src->Type == ND_OP_MEM &&
                src->Info.Memory.IsAG && src->Info.Memory.HasBase &&
                !src->Info.Memory.HasIndex && state.HasFrame &&
                src->Info.Memory.Base == state.FrameReg)
            {
                ND_SINT64 next;
                if (!ua_add_s64(state.FrameOff, (ND_SINT64)src->Info.Memory.Disp, &next))
                {
                    ua_emit(Ctx, Rf->BeginAddress, next_pc, unwind_rva, SIZE_MAX,
                            ND_UA_KIND_MALFORMED, ND_UA_PART_EPILOG, NDR_RSP, 0, 0, 0, 0,
                            ND_UA_DETAIL_EPILOG_GRAMMAR);
                    grammar_failed = ND_TRUE;
                }
                else
                {
                    state.RspRel = next;
                    ua_emit(Ctx, Rf->BeginAddress, next_pc, unwind_rva, SIZE_MAX,
                            contract ? ND_UA_KIND_MATCH : ND_UA_KIND_UNKNOWN,
                            ND_UA_PART_EPILOG, NDR_RSP, next, next, 0, 0,
                            ND_UA_DETAIL_STACK_SIZE);
                    phase = UA_E_POPS;
                }
            }
            else
            {
                // LEA RSP through something other than the declared frame register (or with no frame) is
                // outside the accepted epilog subset.
                ua_emit(Ctx, Rf->BeginAddress, pc, unwind_rva, SIZE_MAX,
                        ND_UA_KIND_UNSUPPORTED, ND_UA_PART_EPILOG, NDR_RSP, 0, 0, 0, 0,
                        ND_UA_DETAIL_EPILOG_GRAMMAR);
                grammar_failed = ND_TRUE;
            }
        }
        else if (phase != UA_E_DONE && ix->Instruction == ND_INS_POP && ix->OperandsCount >= 2)
        {
            const ND_OPERAND *dst = &ix->Operands[0];
            const ND_OPERAND *mem = &ix->Operands[1];
            if (dst->Type == ND_OP_REG && dst->Info.Register.Type == ND_REG_GPR &&
                dst->Size == ND_SIZE_64BIT &&
                mem->Type == ND_OP_MEM && mem->Info.Memory.IsStack &&
                mem->Info.Memory.HasBase && mem->Info.Memory.Base == NDR_RSP)
            {
                int ridx = ua_nonvol_index(dst->Info.Register.Reg);
                if (ridx < 0)
                {
                    ua_emit(Ctx, Rf->BeginAddress, pc, unwind_rva, SIZE_MAX,
                            ND_UA_KIND_UNSUPPORTED, ND_UA_PART_EPILOG, NDR_RSP, 0, 0, 0, 0,
                            ND_UA_DETAIL_EPILOG_GRAMMAR);
                    grammar_failed = ND_TRUE;
                }
                else
                {
                    phase = UA_E_POPS;
                    ND_UINT32 slot_id = ua_read_slot(&state, state.RspRel);
                    ND_UINT32 expected = UA_ID_REG_ENTRY(ridx);
                    ND_UNWIND_AUDIT_KIND kind;
                    ND_UINT32 pop_detail;
                    if (!contract)
                    {
                        kind = ND_UA_KIND_UNKNOWN;
                        pop_detail = ND_UA_DETAIL_BODY_CONTRACT;
                    }
                    else if (slot_id == expected)
                    {
                        kind = ND_UA_KIND_MATCH;
                        pop_detail = ND_UA_DETAIL_RESTORE;
                    }
                    else if (slot_id == UA_ID_NONE)
                    {
                        kind = ND_UA_KIND_MISMATCH;
                        pop_detail = ND_UA_DETAIL_RESTORE;
                    }
                    else if (UA_IS_REG_ENTRY(slot_id) || slot_id == UA_ID_RETURN_SLOT ||
                             slot_id == UA_ID_FRAME)
                    {
                        kind = ND_UA_KIND_MISMATCH;
                        pop_detail = ND_UA_DETAIL_RESTORE;
                    }
                    else
                    {
                        kind = ND_UA_KIND_UNKNOWN;
                        pop_detail = ND_UA_DETAIL_BODY_UNKNOWN;
                    }

                    ua_emit(Ctx, Rf->BeginAddress, next_pc, unwind_rva, SIZE_MAX,
                            kind, ND_UA_PART_EPILOG, uaNonVolRegs[ridx],
                            state.RspRel, state.RspRel, expected, slot_id, pop_detail);

                    restore_kind[ridx] = kind;
                    state.RegValue[ridx] = slot_id;
                    ND_SINT64 after_pop;
                    if (!ua_add_s64(state.RspRel, 8, &after_pop))
                    {
                        ua_emit(Ctx, Rf->BeginAddress, next_pc, unwind_rva, SIZE_MAX,
                                ND_UA_KIND_MALFORMED, ND_UA_PART_EPILOG, NDR_RSP, 0, 0, 0, 0,
                                ND_UA_DETAIL_EPILOG_GRAMMAR);
                        grammar_failed = ND_TRUE;
                    }
                    else
                    {
                        state.RspRel = after_pop;
                    }
                }
            }
            else
            {
                ua_emit(Ctx, Rf->BeginAddress, pc, unwind_rva, SIZE_MAX,
                        ND_UA_KIND_UNSUPPORTED, ND_UA_PART_EPILOG, NDR_RSP, 0, 0, 0, 0,
                        ND_UA_DETAIL_EPILOG_GRAMMAR);
                grammar_failed = ND_TRUE;
            }
        }
        else if (ix->Instruction == ND_INS_RETN && !ix->HasImm1)
        {
            ND_UINT32 slot_id = ua_read_slot(&state, state.RspRel);
            ND_UNWIND_AUDIT_KIND kind;
            ND_UINT32 ret_detail;
            if (!contract)
            {
                kind = ND_UA_KIND_UNKNOWN;
                ret_detail = ND_UA_DETAIL_BODY_CONTRACT;
            }
            else if (slot_id == UA_ID_RETURN_SLOT)
            {
                kind = ND_UA_KIND_MATCH;
                ret_detail = ND_UA_DETAIL_RETURN_SLOT;
            }
            else if (slot_id == UA_ID_NONE)
            {
                kind = ND_UA_KIND_MISMATCH;
                ret_detail = ND_UA_DETAIL_RETURN_SLOT;
            }
            else
            {
                kind = ND_UA_KIND_MISMATCH;
                ret_detail = ND_UA_DETAIL_RETURN_SLOT;
            }

            ua_emit(Ctx, Rf->BeginAddress, next_pc, unwind_rva, SIZE_MAX,
                    kind, ND_UA_PART_EPILOG, NDR_RSP,
                    state.RspRel, state.RspRel, UA_ID_RETURN_SLOT, slot_id, ret_detail);

            ND_SINT64 after_ret;
            if (!ua_add_s64(state.RspRel, 8, &after_ret))
            {
                ua_emit(Ctx, Rf->BeginAddress, next_pc, unwind_rva, SIZE_MAX,
                        ND_UA_KIND_MALFORMED, ND_UA_PART_EPILOG, NDR_RSP, 0, 0, 0, 0,
                        ND_UA_DETAIL_EPILOG_GRAMMAR);
                grammar_failed = ND_TRUE;
            }
            else
            {
                state.RspRel = after_ret;
                ua_emit(Ctx, Rf->BeginAddress, next_pc, unwind_rva, SIZE_MAX,
                        contract ? (state.RspRel == 8 ? ND_UA_KIND_MATCH : ND_UA_KIND_MISMATCH)
                                 : ND_UA_KIND_UNKNOWN,
                        ND_UA_PART_EPILOG, NDR_RSP, 8, state.RspRel, 0, 0,
                        ND_UA_DETAIL_STACK_SIZE);
            }
            saw_ret = ND_TRUE;
            phase = UA_E_DONE;
        }
        else
        {
            // MOV memory restores, NOPs, jumps, repeated/interleaved adjustments and any other decodable form
            // are explicitly outside the supported epilog grammar.
            ua_emit(Ctx, Rf->BeginAddress, pc, unwind_rva, SIZE_MAX,
                    ND_UA_KIND_UNSUPPORTED, ND_UA_PART_EPILOG, NDR_RSP, 0, 0, 0, 0,
                    ND_UA_DETAIL_EPILOG_GRAMMAR);
            grammar_failed = ND_TRUE;
        }

        pc = next_pc;
    }

    if (!saw_ret && !grammar_failed && !budget_hit)
    {
        ua_emit(Ctx, Rf->BeginAddress, pc, unwind_rva, SIZE_MAX,
                ND_UA_KIND_UNSUPPORTED, ND_UA_PART_EPILOG, NDR_RSP, 0, 0, 0, 0,
                ND_UA_DETAIL_EPILOG_GRAMMAR);
        grammar_failed = ND_TRUE;
    }

    // Every register the declaration saved must be proven restored to its own entry identity.
    ND_BOOL restore_mismatch = ND_FALSE;
    ND_BOOL restore_unknown = ND_FALSE;
    for (int i = 0; i < UA_NONVOL_COUNT; i++)
    {
        if (!saved[i])
        {
            continue;
        }

        if (restore_kind[i] == ND_UA_KIND_MATCH)
        {
            continue;
        }
        if (restore_kind[i] == ND_UA_KIND_MISMATCH)
        {
            restore_mismatch = ND_TRUE;
            continue;
        }
        if (restore_kind[i] == ND_UA_KIND_UNKNOWN)
        {
            restore_unknown = ND_TRUE;
            continue;
        }

        // Never restored: the body produced identity is still live, so restoration cannot be proven.
        restore_unknown = ND_TRUE;
        ua_emit(Ctx, Rf->BeginAddress, pc, unwind_rva, SIZE_MAX,
                ND_UA_KIND_UNKNOWN,
                ND_UA_PART_EPILOG, uaNonVolRegs[i], 0, 0,
                UA_ID_REG_ENTRY(i), UA_ID_REG_BODY(i),
                contract ? ND_UA_DETAIL_MISSING_RESTORE : ND_UA_DETAIL_BODY_CONTRACT);
    }

    *EpilogProven = contract && saw_ret && !grammar_failed && !budget_hit &&
                    !restore_mismatch && !restore_unknown && (state.RspRel == 8);
}

static int
ua_item_compare(
    const void *A,
    const void *B
    )
{
    const ND_UNWIND_AUDIT_ITEM *x = (const ND_UNWIND_AUDIT_ITEM *)A;
    const ND_UNWIND_AUDIT_ITEM *y = (const ND_UNWIND_AUDIT_ITEM *)B;

    if (x->FunctionBegin != y->FunctionBegin) return (x->FunctionBegin > y->FunctionBegin) - (x->FunctionBegin < y->FunctionBegin);
    if (x->Pc != y->Pc) return (x->Pc > y->Pc) - (x->Pc < y->Pc);
    if (x->UnwindRva != y->UnwindRva) return (x->UnwindRva > y->UnwindRva) - (x->UnwindRva < y->UnwindRva);

    size_t sx = x->SlotIndex;
    size_t sy = y->SlotIndex;
    if (sx != sy) return (sx > sy) - (sx < sy);
    if (x->Kind != y->Kind) return (int)x->Kind - (int)y->Kind;
    if (x->Part != y->Part) return (int)x->Part - (int)y->Part;
    if (x->Register != y->Register) return (int)x->Register - (int)y->Register;
    return (int)x->Detail - (int)y->Detail;
}


//
// Check half-open span and function ranges for overlaps. Malformed global ranges are reported as
// function-scoped items with FunctionBegin 0.
//
static void
ua_validate_ranges(
    UA_AUDIT_CTX *Ctx,
    const ND_UNWIND_AUDIT_INPUT *Input
    )
{
    if (Input->SpanCount > 1)
    {
        ND_UINT32 *order = (ND_UINT32 *)malloc(Input->SpanCount * sizeof(ND_UINT32));
        if (order != ND_NULL)
        {
            for (ND_UINT32 i = 0; i < Input->SpanCount; i++) order[i] = i;
            // Simple insertion sort on span RVAs; inputs are small.
            for (ND_UINT32 i = 1; i < Input->SpanCount; i++)
            {
                ND_UINT32 key = order[i];
                ND_SINT32 j = (ND_SINT32)i - 1;
                while (j >= 0 && Input->Spans[order[j]].Rva > Input->Spans[key].Rva)
                {
                    order[j + 1] = order[j];
                    j--;
                }
                order[j + 1] = key;
            }

            for (ND_UINT32 i = 1; i < Input->SpanCount; i++)
            {
                const ND_UNWIND_SPAN *prev = &Input->Spans[order[i - 1]];
                const ND_UNWIND_SPAN *cur = &Input->Spans[order[i]];
                if ((ND_UINT64)prev->Rva + prev->Length > cur->Rva)
                {
                    ua_emit(Ctx, 0, cur->Rva, 0, SIZE_MAX, ND_UA_KIND_MALFORMED,
                            ND_UA_PART_FUNCTION, NDR_RSP, 0, 0, 0, 0,
                            ND_UA_DETAIL_RANGE_MALFORMED);
                }
            }
            free(order);
        }
    }

    if (Input->RuntimeFunctionCount > 1)
    {
        ND_UINT32 *order = (ND_UINT32 *)malloc(Input->RuntimeFunctionCount * sizeof(ND_UINT32));
        if (order != ND_NULL)
        {
            for (ND_UINT32 i = 0; i < Input->RuntimeFunctionCount; i++) order[i] = i;
            for (ND_UINT32 i = 1; i < Input->RuntimeFunctionCount; i++)
            {
                ND_UINT32 key = order[i];
                ND_SINT32 j = (ND_SINT32)i - 1;
                while (j >= 0 &&
                       Input->RuntimeFunctions[order[j]].BeginAddress >
                       Input->RuntimeFunctions[key].BeginAddress)
                {
                    order[j + 1] = order[j];
                    j--;
                }
                order[j + 1] = key;
            }

            for (ND_UINT32 i = 1; i < Input->RuntimeFunctionCount; i++)
            {
                const ND_RUNTIME_FUNCTION *prev = &Input->RuntimeFunctions[order[i - 1]];
                const ND_RUNTIME_FUNCTION *cur = &Input->RuntimeFunctions[order[i]];
                if (prev->BeginAddress >= prev->EndAddress ||
                    (ND_UINT64)prev->EndAddress > cur->BeginAddress)
                {
                    ua_emit(Ctx, cur->BeginAddress, cur->BeginAddress, cur->UnwindData, SIZE_MAX,
                            ND_UA_KIND_MALFORMED, ND_UA_PART_FUNCTION, NDR_RSP, 0, 0, 0, 0,
                            ND_UA_DETAIL_RANGE_MALFORMED);
                }
            }
            free(order);
        }
    }

    for (ND_UINT32 i = 0; i < Input->RuntimeFunctionCount; i++)
    {
        const ND_RUNTIME_FUNCTION *rf = &Input->RuntimeFunctions[i];
        if (rf->BeginAddress >= rf->EndAddress)
        {
            ua_emit(Ctx, rf->BeginAddress, rf->BeginAddress, rf->UnwindData, SIZE_MAX,
                    ND_UA_KIND_MALFORMED, ND_UA_PART_FUNCTION, NDR_RSP, 0, 0, 0, 0,
                    ND_UA_DETAIL_RANGE_MALFORMED);
        }
    }
}


ND_BOOL
NdAuditWin64Unwind(
    const ND_UNWIND_AUDIT_INPUT *Input,
    ND_UNWIND_AUDIT_REPORT **Report
    )
{
    if (Input == ND_NULL || Report == ND_NULL)
    {
        return ND_FALSE;
    }
    if ((Input->SpanCount > 0 && Input->Spans == ND_NULL) ||
        (Input->RuntimeFunctionCount > 0 && Input->RuntimeFunctions == ND_NULL) ||
        (Input->EpilogCount > 0 && Input->Epilogs == ND_NULL))
    {
        return ND_FALSE;
    }

    *Report = ND_NULL;

    ND_UNWIND_AUDIT_REPORT *report =
        (ND_UNWIND_AUDIT_REPORT *)calloc(1, sizeof(ND_UNWIND_AUDIT_REPORT));
    if (report == ND_NULL)
    {
        return ND_FALSE;
    }

    UA_AUDIT_CTX ctx;
    nd_memzero(&ctx, sizeof(ctx));
    ctx.Input = Input;
    ctx.Items = ND_NULL;
    ctx.ItemCount = 0;
    ctx.ItemCap = 0;
    ctx.StepsUsed = 0;
    ctx.BudgetDone = ND_FALSE;

    ND_UNWIND_AUDIT_FUNCTION *funcs = ND_NULL;
    if (Input->RuntimeFunctionCount > 0)
    {
        funcs = (ND_UNWIND_AUDIT_FUNCTION *)calloc(Input->RuntimeFunctionCount,
                                                   sizeof(ND_UNWIND_AUDIT_FUNCTION));
        if (funcs == ND_NULL)
        {
            free(report);
            return ND_FALSE;
        }
    }

    ua_validate_ranges(&ctx, Input);

    ND_UINT32 *epilog_for = ND_NULL;
    if (Input->EpilogCount > 0)
    {
        epilog_for = (ND_UINT32 *)malloc(Input->RuntimeFunctionCount * sizeof(ND_UINT32));
        if (epilog_for == ND_NULL)
        {
            free(funcs);
            free(report);
            free(ctx.Items);
            return ND_FALSE;
        }
        for (ND_UINT32 i = 0; i < Input->RuntimeFunctionCount; i++)
        {
            epilog_for[i] = UINT32_MAX;
        }
        for (ND_UINT32 e = 0; e < Input->EpilogCount; e++)
        {
            ND_BOOL matched = ND_FALSE;
            for (ND_UINT32 r = 0; r < Input->RuntimeFunctionCount; r++)
            {
                if (Input->RuntimeFunctions[r].BeginAddress == Input->Epilogs[e].FunctionBegin)
                {
                    epilog_for[r] = Input->Epilogs[e].EpilogRva;
                    matched = ND_TRUE;
                    break;
                }
            }
            if (!matched)
            {
                ua_emit(&ctx, Input->Epilogs[e].FunctionBegin, Input->Epilogs[e].EpilogRva,
                        0, SIZE_MAX, ND_UA_KIND_MALFORMED, ND_UA_PART_EPILOG,
                        NDR_RSP, 0, 0, 0, 0, ND_UA_DETAIL_EPILOG_RANGE);
            }
        }
    }

    // A zero step limit performs no analysis: every function gets a budget item and the report is never fully
    // analyzed.
    if (Input->StepLimit == 0)
    {
        ctx.BudgetDone = ND_TRUE;
    }

    for (ND_UINT32 r = 0; r < Input->RuntimeFunctionCount; r++)
    {
        const ND_RUNTIME_FUNCTION *rf = &Input->RuntimeFunctions[r];

        funcs[r].BeginAddress = rf->BeginAddress;
        funcs[r].EndAddress = rf->EndAddress;
        funcs[r].UnwindData = rf->UnwindData;
        funcs[r].HasEpilog = (epilog_for != ND_NULL && epilog_for[r] != UINT32_MAX);
        funcs[r].EpilogRva = funcs[r].HasEpilog ? epilog_for[r] : 0;
        funcs[r].Consistent = ND_FALSE;

        if (Input->StepLimit == 0)
        {
            ua_emit(&ctx, rf->BeginAddress, rf->BeginAddress, rf->UnwindData, SIZE_MAX,
                    ND_UA_KIND_BUDGET, ND_UA_PART_FUNCTION, NDR_RSP, 0, 0, 0, 0,
                    ND_UA_DETAIL_BUDGET);
            continue;
        }

        if (rf->BeginAddress >= rf->EndAddress)
        {
            continue;
        }

        UA_CHAIN *chain = (UA_CHAIN *)calloc(1, sizeof(UA_CHAIN));
        if (chain == ND_NULL)
        {
            continue;
        }

        ua_resolve_chain(Input, r, chain);

        if (chain->Cycle)
        {
            ua_emit(&ctx, rf->BeginAddress, rf->BeginAddress, rf->UnwindData, SIZE_MAX,
                    ND_UA_KIND_MALFORMED, ND_UA_PART_FUNCTION, NDR_RSP, 0, 0, 0, 0,
                    ND_UA_DETAIL_CHAIN_CYCLE);
            free(chain);
            continue;
        }

        if (chain->Broken)
        {
            const UA_RECORD *bad = &chain->Nodes[chain->Count - 1].Record;

            if (!bad->ParseOk)
            {
                // The record itself is corrupt or uses an unsupported version/operation.
                ua_emit(&ctx, rf->BeginAddress,
                        Input->RuntimeFunctions[chain->Nodes[chain->Count - 1].RtIndex].BeginAddress,
                        bad->UnwindRva, bad->ParseSlot, bad->ParseKind, ND_UA_PART_FUNCTION,
                        NDR_RSP, 0, 0, 0, 0, bad->ParseDetail);
            }

            // A chain tail that simply points outside the table is a broken reference, not a parser detail.
            if (bad->ParseOk && bad->HasChain)
            {
                ua_emit(&ctx, rf->BeginAddress, rf->BeginAddress, bad->UnwindRva, SIZE_MAX,
                        ND_UA_KIND_MALFORMED, ND_UA_PART_FUNCTION, NDR_RSP, 0, 0, 0, 0,
                        ND_UA_DETAIL_CHAIN_BROKEN);
            }
            free(chain);
            continue;
        }

        UA_STATE actual_end;
        UA_STATE declared_end;
        ND_BOOL structural = ND_FALSE;
        ua_audit_chain(&ctx, r, chain, &actual_end, &declared_end, &structural);

        ND_BOOL epilog_proven = ND_FALSE;
        if (!structural && funcs[r].HasEpilog && !ctx.BudgetDone)
        {
            ua_audit_epilog(&ctx, rf, chain, &declared_end, epilog_for[r], &epilog_proven);
        }
        else if (funcs[r].HasEpilog && ctx.BudgetDone)
        {
            ua_emit(&ctx, rf->BeginAddress, epilog_for[r], rf->UnwindData, SIZE_MAX,
                    ND_UA_KIND_BUDGET, ND_UA_PART_EPILOG, NDR_RSP, 0, 0, 0, 0,
                    ND_UA_DETAIL_BUDGET);
        }

        free(chain);
    }

    free(epilog_for);

    // Sort evidence and compute per-function consistency from the actual emitted items.
    if (ctx.ItemCount > 0)
    {
        qsort(ctx.Items, ctx.ItemCount, sizeof(ND_UNWIND_AUDIT_ITEM), ua_item_compare);
    }

    for (ND_UINT32 r = 0; r < Input->RuntimeFunctionCount; r++)
    {
        ND_BOOL consistent = ND_TRUE;
        for (ND_UINT32 i = 0; i < ctx.ItemCount; i++)
        {
            if (ctx.Items[i].FunctionBegin == funcs[r].BeginAddress &&
                ctx.Items[i].Kind != ND_UA_KIND_MATCH)
            {
                consistent = ND_FALSE;
                break;
            }
        }
        if (ctx.BudgetDone)
        {
            consistent = ND_FALSE;
        }
        funcs[r].Consistent = consistent;
    }

    report->Functions = funcs;
    report->FunctionCount = Input->RuntimeFunctionCount;
    report->Items = ctx.Items;
    report->ItemCount = ctx.ItemCount;
    report->StepsUsed = ctx.StepsUsed;
    report->BudgetExhausted = ctx.BudgetDone;
    report->FullyAnalyzed = ctx.BudgetDone ? ND_FALSE : ND_TRUE;

    *Report = report;
    return ND_TRUE;
}


void
NdFreeUnwindAudit(
    ND_UNWIND_AUDIT_REPORT *Report
    )
{
    if (Report == ND_NULL)
    {
        return;
    }

    free((void *)Report->Functions);
    free((void *)Report->Items);
    free(Report);
}
