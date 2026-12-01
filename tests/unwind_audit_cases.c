/*
 * Copyright (c) 2026 Bitdefender
 * SPDX-License-Identifier: Apache-2.0
 *
 * Hand-written byte cases for the offline Win64 unwind consistency audit. Every case builds its own code and
 * read-only spans, UNWIND_INFO bytes and RUNTIME_FUNCTION table, then drives the public NdAuditWin64Unwind
 * entry point. Nothing is loaded or executed.
 */
#include "task_support/check.h"

#include "bddisasm.h"
#include "bdx86_unwind_audit.h"

#include <stdlib.h>
#include <string.h>

#define CODE_BASE   0x1000u
#define CODE_LIMIT  0x2000u
#define RDATA_BASE  0x4000u
#define RDATA_LIM   0x4400u

// Fixed function RVAs inside the code span.
#define GOOD_FN         0x1000u
#define BADOFF_FN       0x1040u
#define TRUNC_FN        0x1080u
#define PARENT_FN       0x1100u
#define CHILD_FN        0x1200u
#define CYCLE_A_FN      0x1300u
#define CYCLE_B_FN      0x1380u
#define BROKEN_FN       0x1400u
#define REDECL_FN       0x1500u
#define WRONGPOP_FN     0x1600u
#define MISSING_FN      0x1700u
#define MOVEP_FN        0x1800u
#define NOPEP_FN        0x1900u
#define RETIMM_FN       0x1A00u
#define MIDEP_FN        0x1B00u
#define FRAME_FN        0x1C00u
#define LEAEP_FN        0x1D00u
#define ALLOCL_FN       0x1E00u
#define NOFRAMELEA_FN   0x1F00u
#define XMM_FN          0x1F40u
#define HFLAG_FN        0x1F60u
#define BADVER_FN       0x1F80u
#define RESV_FN         0x1FA0u
#define PROLOGEP_FN     0x1FC0u

typedef struct _BLOB
{
    ND_UINT8    Data[4096];
    ND_UINT32   Len;
} BLOB;

static void
blob_put(
    BLOB *Blob,
    const void *Bytes,
    ND_UINT32 Length
    )
{
    memcpy(Blob->Data + Blob->Len, Bytes, Length);
    Blob->Len += Length;
}

static void
blob_byte(
    BLOB *Blob,
    ND_UINT8 Byte
    )
{
    Blob->Data[Blob->Len++] = Byte;
}

static void
blob_le16(
    BLOB *Blob,
    ND_UINT16 Value
    )
{
    blob_byte(Blob, (ND_UINT8)(Value & 0xFF));
    blob_byte(Blob, (ND_UINT8)(Value >> 8));
}

static void
blob_le32(
    BLOB *Blob,
    ND_UINT32 Value
    )
{
    blob_byte(Blob, (ND_UINT8)(Value & 0xFF));
    blob_byte(Blob, (ND_UINT8)((Value >> 8) & 0xFF));
    blob_byte(Blob, (ND_UINT8)((Value >> 16) & 0xFF));
    blob_byte(Blob, (ND_UINT8)((Value >> 24) & 0xFF));
}

struct ucode_desc
{
    ND_UINT8    Offset;
    ND_UINT8    Op;
    ND_UINT8    Info;
    ND_UINT16   Ext;
    ND_UINT16   Ext2;
    ND_UINT8    NumExt;     // 0, 1 or 2 extension slots.
};

//
// Emit one version-1 UNWIND_INFO and return its RVA.
//
static ND_UINT32
build_unwind_info(
    BLOB *Rdata,
    ND_UINT8 Flags,
    ND_UINT8 PrologSize,
    ND_UINT8 FrameRegister,
    ND_UINT8 FrameOffset,
    const struct ucode_desc *Codes,
    ND_UINT32 CodeCount,
    const ND_UINT32 Chain[3]
    )
{
    ND_UINT32 rva = RDATA_BASE + Rdata->Len;
    ND_UINT32 raw_slots = 0;

    for (ND_UINT32 i = 0; i < CodeCount; i++)
    {
        raw_slots += 1u + Codes[i].NumExt;
    }

    ND_UINT32 padded = (raw_slots + 1u) & ~1u;

    blob_byte(Rdata, (ND_UINT8)((Flags << 3) | 1u));
    blob_byte(Rdata, PrologSize);
    blob_byte(Rdata, (ND_UINT8)padded);
    blob_byte(Rdata, (ND_UINT8)((FrameOffset << 4) | FrameRegister));

    for (ND_UINT32 i = 0; i < CodeCount; i++)
    {
        blob_byte(Rdata, Codes[i].Offset);
        blob_byte(Rdata, (ND_UINT8)((Codes[i].Info << 4) | Codes[i].Op));
        if (Codes[i].NumExt >= 1u)
        {
            blob_le16(Rdata, Codes[i].Ext);
        }
        if (Codes[i].NumExt >= 2u)
        {
            blob_le16(Rdata, Codes[i].Ext2);
        }
    }

    while (raw_slots < padded)
    {
        blob_le16(Rdata, 0);
        raw_slots++;
    }

    if (Flags == 4u && Chain != NULL)
    {
        blob_le32(Rdata, Chain[0]);
        blob_le32(Rdata, Chain[1]);
        blob_le32(Rdata, Chain[2]);
    }

    return rva;
}

typedef struct _AUDIT_FIXTURE
{
    BLOB                        Code;
    BLOB                        Rdata;
    ND_UNWIND_SPAN              Spans[2];
    ND_RUNTIME_FUNCTION         Rt[8];
    ND_EPILOG_INPUT             Epilogs[4];
    ND_UNWIND_AUDIT_INPUT       Input;
    ND_UINT32                 NextRva;
} AUDIT_FIXTURE;

static void
fixture_init(
    AUDIT_FIXTURE *F,
    ND_BOOL BodyContract,
    ND_UINT32 StepLimit,
    ND_UINT32 CodeSpanEnd,
    ND_UINT32 RdataSpanEnd
    )
{
    memset(F, 0, sizeof(*F));
    F->NextRva = CODE_BASE;
    F->Spans[0].Id = 1;
    F->Spans[0].Rva = CODE_BASE;
    F->Spans[0].Bytes = F->Code.Data;
    F->Spans[0].Length = CodeSpanEnd - CODE_BASE;
    F->Spans[0].Executable = ND_TRUE;
    F->Spans[1].Id = 2;
    F->Spans[1].Rva = RDATA_BASE;
    F->Spans[1].Bytes = F->Rdata.Data;
    F->Spans[1].Length = RdataSpanEnd - RDATA_BASE;
    F->Spans[1].Executable = ND_FALSE;

    F->Input.Spans = F->Spans;
    F->Input.SpanCount = 2;
    F->Input.RuntimeFunctions = F->Rt;
    F->Input.Epilogs = F->Epilogs;
    F->Input.BodyContractDeclared = BodyContract;
    F->Input.StepLimit = StepLimit;
}

static void
fixture_code(
    AUDIT_FIXTURE *F,
    ND_UINT32 Rva,
    const ND_UINT8 *Bytes,
    ND_UINT32 Length
    )
{
    ND_UINT32 off = Rva - CODE_BASE;
    memcpy(F->Code.Data + off, Bytes, Length);
    if (off + Length > F->Code.Len)
    {
        F->Code.Len = off + Length;
    }
}

static ND_UINT32
fixture_rt(
    AUDIT_FIXTURE *F,
    ND_UINT32 Begin,
    ND_UINT32 End,
    ND_UINT32 UnwindData
    )
{
    ND_UINT32 idx = F->Input.RuntimeFunctionCount;
    F->Rt[idx].BeginAddress = Begin;
    F->Rt[idx].EndAddress = End;
    F->Rt[idx].UnwindData = UnwindData;
    F->Input.RuntimeFunctionCount++;
    return idx;
}

static void
fixture_epilog(
    AUDIT_FIXTURE *F,
    ND_UINT32 FunctionBegin,
    ND_UINT32 EpilogRva
    )
{
    ND_UINT32 idx = F->Input.EpilogCount;
    F->Epilogs[idx].FunctionBegin = FunctionBegin;
    F->Epilogs[idx].EpilogRva = EpilogRva;
    F->Input.EpilogCount++;
}

static int
fixture_has_item(
    const ND_UNWIND_AUDIT_REPORT *Report,
    ND_UINT32 FunctionBegin,
    ND_UNWIND_AUDIT_KIND Kind,
    ND_UNWIND_AUDIT_PART Part,
    ND_UINT32 Detail
    )
{
    for (ND_UINT32 i = 0; i < Report->ItemCount; i++)
    {
        const ND_UNWIND_AUDIT_ITEM *it = &Report->Items[i];
        if (it->FunctionBegin == FunctionBegin && it->Kind == Kind &&
            it->Part == Part && it->Detail == Detail)
        {
            return 1;
        }
    }

    return 0;
}

static int
fixture_count_kind(
    const ND_UNWIND_AUDIT_REPORT *Report,
    ND_UINT32 FunctionBegin,
    ND_UNWIND_AUDIT_KIND Kind
    )
{
    int n = 0;
    for (ND_UINT32 i = 0; i < Report->ItemCount; i++)
    {
        if (Report->Items[i].FunctionBegin == FunctionBegin &&
            Report->Items[i].Kind == Kind)
        {
            n++;
        }
    }

    return n;
}

static const ND_UNWIND_AUDIT_FUNCTION *
fixture_function(
    const ND_UNWIND_AUDIT_REPORT *Report,
    ND_UINT32 Begin
    )
{
    for (ND_UINT32 i = 0; i < Report->FunctionCount; i++)
    {
        if (Report->Functions[i].BeginAddress == Begin)
        {
            return &Report->Functions[i];
        }
    }

    return NULL;
}

//
// Fully consistent function: two pushed non-volatile registers, one allocation, formal epilog that proves
// every restore.
//
// push rbx            53
// push rsi            56
// sub  rsp, 0x20      48 83 EC 20
// add  rsp, 0x20      48 83 C4 20
// pop  rsi            5E
// pop  rbx            5B
// ret                 C3
//
static const ND_UINT8 good_code[] =
{
    0x53, 0x56, 0x48, 0x83, 0xEC, 0x20,
    0x48, 0x83, 0xC4, 0x20, 0x5E, 0x5B, 0xC3
};

#define GOOD_PROLOG_LEN     6u
#define GOOD_EPILOG_RVA     (GOOD_FN + GOOD_PROLOG_LEN)
#define GOOD_END            (GOOD_FN + sizeof(good_code))

static ND_UINT32
build_good_unwind(
    BLOB *Rdata
    )
{
    // Storage order is descending: ALLOC(off 6), PUSH rsi(off 2), PUSH rbx(off 1) plus one padding slot.
    const struct ucode_desc codes[] =
    {
        { 6, 2, 3, 0, 0, 0 },   // UWOP_ALLOC_SMALL, 3*8+8 = 0x20
        { 2, 0, 6, 0, 0, 0 },   // UWOP_PUSH_NONVOL rsi
        { 1, 0, 3, 0, 0, 0 },   // UWOP_PUSH_NONVOL rbx
    };

    return build_unwind_info(Rdata, 0, GOOD_PROLOG_LEN, 0, 0, codes, 3, NULL);
}


//
// ---- prolog group ----
//

static int
case_prolog_good_saves(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);
    fixture_code(&f, GOOD_FN, good_code, sizeof(good_code));
    ND_UINT32 ui = build_good_unwind(&f.Rdata);
    fixture_rt(&f, GOOD_FN, GOOD_END, ui);
    fixture_epilog(&f, GOOD_FN, GOOD_EPILOG_RVA);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(report != NULL);
    TASK_CHECK(report->FullyAnalyzed);
    TASK_CHECK(fixture_count_kind(report, GOOD_FN, ND_UA_KIND_MATCH) > 0);
    TASK_CHECK(fixture_count_kind(report, GOOD_FN, ND_UA_KIND_MISMATCH) == 0);
    TASK_CHECK(fixture_count_kind(report, GOOD_FN, ND_UA_KIND_UNKNOWN) == 0);
    TASK_CHECK(fixture_function(report, GOOD_FN)->Consistent);

    // Entry boundary and all three instruction end boundaries must be present.
    int boundaries = 0;
    for (ND_UINT32 i = 0; i < report->ItemCount; i++)
    {
        if (report->Items[i].Part == ND_UA_PART_PROLOG &&
            (report->Items[i].Pc == GOOD_FN ||
             report->Items[i].Pc == GOOD_FN + 1 ||
             report->Items[i].Pc == GOOD_FN + 2 ||
             report->Items[i].Pc == GOOD_FN + 6))
        {
            boundaries++;
        }
    }
    TASK_CHECK(boundaries >= 4);
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_prolog_partial_boundary(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);
    fixture_code(&f, GOOD_FN, good_code, sizeof(good_code));
    ND_UINT32 ui = build_good_unwind(&f.Rdata);
    fixture_rt(&f, GOOD_FN, GOOD_END, ui);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));

    // At the boundary after only PUSH RBX, RSP must be -8 and only the RBX entry identity may be visible;
    // the later RSI save and allocation must not be counted ahead of their instructions.
    int saw_early_rsp = 0;
    int early_rsi_items = 0;
    int early_rbx_items = 0;
    for (ND_UINT32 i = 0; i < report->ItemCount; i++)
    {
        const ND_UNWIND_AUDIT_ITEM *it = &report->Items[i];
        if (it->Part != ND_UA_PART_PROLOG || it->Pc != GOOD_FN + 1)
        {
            continue;
        }
        if (it->Detail == ND_UA_DETAIL_STACK_SIZE && it->Kind == ND_UA_KIND_MATCH &&
            it->ActualOffset == -8)
        {
            saw_early_rsp = 1;
        }
        if ((it->Detail == ND_UA_DETAIL_SAVE_SLOT ||
             it->Detail == ND_UA_DETAIL_SAVE_IDENTITY) &&
            (it->ExpectedIdentity == 18u || it->ActualIdentity == 18u))
        {
            early_rsi_items++;
        }
        if ((it->Detail == ND_UA_DETAIL_SAVE_SLOT ||
             it->Detail == ND_UA_DETAIL_SAVE_IDENTITY) &&
            it->ActualIdentity == 16u)
        {
            early_rbx_items++;
        }
    }
    TASK_CHECK(saw_early_rsp);
    TASK_CHECK(early_rsi_items == 0);
    TASK_CHECK(early_rbx_items > 0);

    // At the final prolog boundary the full -0x30 allocation is visible on both sides.
    int saw_full = 0;
    for (ND_UINT32 i = 0; i < report->ItemCount; i++)
    {
        const ND_UNWIND_AUDIT_ITEM *it = &report->Items[i];
        if (it->Part == ND_UA_PART_PROLOG && it->Pc == GOOD_FN + 6 &&
            it->Detail == ND_UA_DETAIL_STACK_SIZE && it->ActualOffset == -0x30 &&
            it->ExpectedOffset == -0x30)
        {
            saw_full = 1;
        }
    }
    TASK_CHECK(saw_full);
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_prolog_wrong_save_offset(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);

    // push rbx; sub rsp,0x20; mov [rsp+0x18],rsi ; real slot is rsp+0x18.
    const ND_UINT8 code[] =
    {
        0x53,
        0x48, 0x83, 0xEC, 0x20,
        0x48, 0x89, 0x74, 0x24, 0x18
    };
    fixture_code(&f, BADOFF_FN, code, sizeof(code));

    // The record lies: SAVE_NONVOL rsi claims scaled offset 4 (0x20) instead of 3 (0x18).
    const struct ucode_desc codes[] =
    {
        { 10, 4, 6, 4, 0, 1 },   // UWOP_SAVE_NONVOL rsi, ext slot = 4 (wrong)
        { 5, 2, 3, 0, 0, 0 },   // ALLOC_SMALL 0x20
        { 1, 0, 3, 0, 0, 0 },   // PUSH_NONVOL rbx
    };
    ND_UINT32 ui = build_unwind_info(&f.Rdata, 0, 10, 0, 0, codes, 3, NULL);
    fixture_rt(&f, BADOFF_FN, BADOFF_FN + sizeof(code), ui);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, BADOFF_FN, ND_UA_KIND_MISMATCH,
                                ND_UA_PART_PROLOG, ND_UA_DETAIL_SAVE_IDENTITY));
    TASK_CHECK(!fixture_function(report, BADOFF_FN)->Consistent);
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_prolog_record_truncated(void)
{
    AUDIT_FIXTURE f;
    // The read-only span ends immediately after the four-byte header, so the claimed code array is truncated.
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_BASE + 4u);
    fixture_code(&f, GOOD_FN, good_code, sizeof(good_code));

    // Hand-built header claims four code slots, but no code bytes follow inside the span.
    ND_UINT32 ui = RDATA_BASE + f.Rdata.Len;
    const ND_UINT8 header[] = { 0x01, GOOD_PROLOG_LEN, 0x04, 0x00 };
    blob_put(&f.Rdata, header, sizeof(header));
    fixture_rt(&f, GOOD_FN, GOOD_END, ui);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, GOOD_FN, ND_UA_KIND_MALFORMED,
                                ND_UA_PART_FUNCTION, ND_UA_DETAIL_RECORD_TRUNCATED));
    TASK_CHECK(!fixture_function(report, GOOD_FN)->Consistent);
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_prolog_instruction_truncated(void)
{
    // The executable span ends in the middle of the four-byte SUB instruction.
    AUDIT_FIXTURE f;
    ND_UINT32 span_end = TRUNC_FN + 3;
    fixture_init(&f, ND_TRUE, 100000u, span_end, RDATA_LIM);

    const ND_UINT8 code[] = { 0x53, 0x48, 0x83 };
    fixture_code(&f, TRUNC_FN, code, sizeof(code));

    const struct ucode_desc codes[] =
    {
        { 5, 2, 3, 0, 0, 0 },
        { 1, 0, 3, 0, 0, 0 },
    };
    ND_UINT32 ui = build_unwind_info(&f.Rdata, 0, 5, 0, 0, codes, 2, NULL);
    fixture_rt(&f, TRUNC_FN, TRUNC_FN + 5, ui);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, TRUNC_FN, ND_UA_KIND_MALFORMED,
                                ND_UA_PART_PROLOG, ND_UA_DETAIL_INSTRUCTION_TRUNCATED));
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_prolog_budget(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 1u, CODE_LIMIT, RDATA_LIM);
    fixture_code(&f, GOOD_FN, good_code, sizeof(good_code));
    ND_UINT32 ui = build_good_unwind(&f.Rdata);
    fixture_rt(&f, GOOD_FN, GOOD_END, ui);
    fixture_epilog(&f, GOOD_FN, GOOD_EPILOG_RVA);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(report->StepsUsed <= 1u);
    TASK_CHECK(report->BudgetExhausted);
    TASK_CHECK(!report->FullyAnalyzed);
    TASK_CHECK(fixture_has_item(report, GOOD_FN, ND_UA_KIND_BUDGET,
                                ND_UA_PART_PROLOG, ND_UA_DETAIL_BUDGET) ||
               fixture_has_item(report, GOOD_FN, ND_UA_KIND_BUDGET,
                                ND_UA_PART_FUNCTION, ND_UA_DETAIL_BUDGET));
    TASK_CHECK(!fixture_function(report, GOOD_FN)->Consistent);
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_prolog_zero_budget(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 0u, CODE_LIMIT, RDATA_LIM);
    fixture_code(&f, GOOD_FN, good_code, sizeof(good_code));
    ND_UINT32 ui = build_good_unwind(&f.Rdata);
    fixture_rt(&f, GOOD_FN, GOOD_END, ui);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(report->StepsUsed == 0u);
    TASK_CHECK(report->BudgetExhausted);
    TASK_CHECK(!report->FullyAnalyzed);
    TASK_CHECK(fixture_has_item(report, GOOD_FN, ND_UA_KIND_BUDGET,
                                ND_UA_PART_FUNCTION, ND_UA_DETAIL_BUDGET));
    TASK_CHECK(!fixture_function(report, GOOD_FN)->Consistent);
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_prolog_unsupported_insn(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);

    // push rbx; XOR eax,eax (31 C0) is not part of the supported straight-line prolog subset.
    const ND_UINT8 code[] = { 0x53, 0x31, 0xC0 };
    fixture_code(&f, BADOFF_FN, code, sizeof(code));
    const struct ucode_desc codes[] =
    {
        { 1, 0, 3, 0, 0, 0 },
    };
    ND_UINT32 ui = build_unwind_info(&f.Rdata, 0, 3, 0, 0, codes, 1, NULL);
    fixture_rt(&f, BADOFF_FN, BADOFF_FN + sizeof(code), ui);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, BADOFF_FN, ND_UA_KIND_UNSUPPORTED,
                                ND_UA_PART_PROLOG, ND_UA_DETAIL_INSTRUCTION_UNSUPPORTED));
    NdFreeUnwindAudit(report);
    return 0;
}


//
// ---- chains group ----
//

// Parent fragment: push rbx; sub rsp,0x20.
static const ND_UINT8 parent_code[] = { 0x53, 0x48, 0x83, 0xEC, 0x20 };

// Child fragment (discontinuous): mov [rsp+0x18],r12.
static const ND_UINT8 child_code[] = { 0x4C, 0x89, 0x64, 0x24, 0x18 };

static int
case_chain_parent_child(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);
    fixture_code(&f, PARENT_FN, parent_code, sizeof(parent_code));
    fixture_code(&f, CHILD_FN, child_code, sizeof(child_code));

    const struct ucode_desc parent_codes[] =
    {
        { 5, 2, 3, 0, 0, 0 },
        { 1, 0, 3, 0, 0, 0 },
    };
    ND_UINT32 parent_ui = build_unwind_info(&f.Rdata, 0, 5, 0, 0, parent_codes, 2, NULL);
    ND_UINT32 parent_idx = fixture_rt(&f, PARENT_FN, PARENT_FN + sizeof(parent_code), parent_ui);
    (void)parent_idx;

    ND_UINT32 chain[3] = { PARENT_FN, PARENT_FN + sizeof(parent_code), parent_ui };
    const struct ucode_desc child_codes[] =
    {
        { 5, 4, 12, 3, 0, 1 },    // UWOP_SAVE_NONVOL r12 at rsp+0x18
    };
    ND_UINT32 child_ui = build_unwind_info(&f.Rdata, 4, 5, 0, 0, child_codes, 1, chain);
    fixture_rt(&f, CHILD_FN, CHILD_FN + sizeof(child_code), child_ui);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_count_kind(report, CHILD_FN, ND_UA_KIND_MALFORMED) == 0);
    TASK_CHECK(fixture_count_kind(report, CHILD_FN, ND_UA_KIND_MISMATCH) == 0);
    TASK_CHECK(fixture_count_kind(report, PARENT_FN, ND_UA_KIND_MISMATCH) == 0);

    // The child save slot is expressed against the parent fixed allocation: -0x28 + 0x18 = -0x10.
    int found_slot = 0;
    for (ND_UINT32 i = 0; i < report->ItemCount; i++)
    {
        const ND_UNWIND_AUDIT_ITEM *it = &report->Items[i];
        if (it->FunctionBegin == CHILD_FN && it->Part == ND_UA_PART_PROLOG &&
            (it->Detail == ND_UA_DETAIL_SAVE_SLOT) &&
            it->ActualOffset == -0x10 && it->Kind == ND_UA_KIND_MATCH)
        {
            found_slot = 1;
        }
    }
    TASK_CHECK(found_slot);
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_chain_cycle(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);
    fixture_code(&f, CYCLE_A_FN, parent_code, sizeof(parent_code));
    fixture_code(&f, CYCLE_B_FN, child_code, sizeof(child_code));

    const struct ucode_desc simple[] =
    {
        { 1, 0, 3, 0, 0, 0 },
    };

    // Build B first; it will chain to A, and A then chains back to B.
    ND_UINT32 a_ui_placeholder = RDATA_BASE + 128u;
    ND_UINT32 chain_b[3] = { CYCLE_A_FN, CYCLE_A_FN + sizeof(parent_code), a_ui_placeholder };
    ND_UINT32 b_ui = build_unwind_info(&f.Rdata, 4, 5, 0, 0, simple, 1, chain_b);
    ND_UINT32 chain_a[3] = { CYCLE_B_FN, CYCLE_B_FN + sizeof(child_code), b_ui };
    ND_UINT32 a_ui = build_unwind_info(&f.Rdata, 4, 5, 0, 0, simple, 1, chain_a);

    // Patch B's chain triple so the placeholder points at the real A record. One code slot is padded to two
    // raw slots, hence the chain triple starts at record offset 8 and its UnwindData field at offset 16.
    chain_b[2] = a_ui;
    ND_UINT32 chain_field = (b_ui - RDATA_BASE) + 16u;
    f.Rdata.Data[chain_field + 0] = (ND_UINT8)(a_ui & 0xFF);
    f.Rdata.Data[chain_field + 1] = (ND_UINT8)((a_ui >> 8) & 0xFF);
    f.Rdata.Data[chain_field + 2] = (ND_UINT8)((a_ui >> 16) & 0xFF);
    f.Rdata.Data[chain_field + 3] = (ND_UINT8)((a_ui >> 24) & 0xFF);

    fixture_rt(&f, CYCLE_A_FN, CYCLE_A_FN + sizeof(parent_code), a_ui);
    fixture_rt(&f, CYCLE_B_FN, CYCLE_B_FN + sizeof(child_code), b_ui);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, CYCLE_A_FN, ND_UA_KIND_MALFORMED,
                                ND_UA_PART_FUNCTION, ND_UA_DETAIL_CHAIN_CYCLE) ||
               fixture_has_item(report, CYCLE_B_FN, ND_UA_KIND_MALFORMED,
                                ND_UA_PART_FUNCTION, ND_UA_DETAIL_CHAIN_CYCLE));
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_chain_broken_reference(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);
    fixture_code(&f, BROKEN_FN, child_code, sizeof(child_code));

    ND_UINT32 chain[3] = { 0x2FFFu, 0x3020u, 0x5FFFu };   // Matches no table entry.
    const struct ucode_desc codes[] =
    {
        { 5, 4, 12, 3, 0, 1 },
    };
    ND_UINT32 ui = build_unwind_info(&f.Rdata, 4, 5, 0, 0, codes, 1, chain);
    fixture_rt(&f, BROKEN_FN, BROKEN_FN + sizeof(child_code), ui);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, BROKEN_FN, ND_UA_KIND_MALFORMED,
                                ND_UA_PART_FUNCTION, ND_UA_DETAIL_CHAIN_BROKEN));
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_chain_child_redeclares_alloc(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);
    fixture_code(&f, PARENT_FN, parent_code, sizeof(parent_code));
    fixture_code(&f, REDECL_FN, parent_code, sizeof(parent_code));

    const struct ucode_desc parent_codes[] =
    {
        { 5, 2, 3, 0, 0, 0 },
        { 1, 0, 3, 0, 0, 0 },
    };
    ND_UINT32 parent_ui = build_unwind_info(&f.Rdata, 0, 5, 0, 0, parent_codes, 2, NULL);
    fixture_rt(&f, PARENT_FN, PARENT_FN + sizeof(parent_code), parent_ui);

    ND_UINT32 chain[3] = { PARENT_FN, PARENT_FN + sizeof(parent_code), parent_ui };
    // Child illegally repeats ALLOC and PUSH.
    ND_UINT32 child_ui = build_unwind_info(&f.Rdata, 4, 5, 0, 0, parent_codes, 2, chain);
    fixture_rt(&f, REDECL_FN, REDECL_FN + sizeof(parent_code), child_ui);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, REDECL_FN, ND_UA_KIND_MALFORMED,
                                ND_UA_PART_FUNCTION, ND_UA_DETAIL_CHAIN_REDECLARATION));
    NdFreeUnwindAudit(report);
    return 0;
}


//
// ---- epilog group ----
//

static int
case_epilog_intermediate_boundaries(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);
    fixture_code(&f, GOOD_FN, good_code, sizeof(good_code));
    ND_UINT32 ui = build_good_unwind(&f.Rdata);
    fixture_rt(&f, GOOD_FN, GOOD_END, ui);
    fixture_epilog(&f, GOOD_FN, GOOD_EPILOG_RVA);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_function(report, GOOD_FN)->Consistent);

    // After ADD the intermediate RSP is -16 (two pushes still live); after the first POP it is -8.
    int after_add = 0, after_first_pop = 0, after_ret = 0;
    for (ND_UINT32 i = 0; i < report->ItemCount; i++)
    {
        const ND_UNWIND_AUDIT_ITEM *it = &report->Items[i];
        if (it->Part != ND_UA_PART_EPILOG)
        {
            continue;
        }
        if (it->Pc == GOOD_EPILOG_RVA + 4 && it->Detail == ND_UA_DETAIL_STACK_SIZE &&
            it->ActualOffset == -16 && it->Kind == ND_UA_KIND_MATCH)
        {
            after_add = 1;
        }
        if (it->Pc == GOOD_EPILOG_RVA + 5 && it->Register == NDR_RSI &&
            it->Kind == ND_UA_KIND_MATCH)
        {
            after_first_pop = 1;
        }
        if (it->Detail == ND_UA_DETAIL_RETURN_SLOT && it->Kind == ND_UA_KIND_MATCH)
        {
            after_ret = 1;
        }
    }
    TASK_CHECK(after_add);
    TASK_CHECK(after_first_pop);
    TASK_CHECK(after_ret);
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_epilog_wrong_register_restore(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);

    // Same prolog, but the POP order is reversed: the stack ends correctly while identities are swapped.
    const ND_UINT8 code[] =
    {
        0x53, 0x56, 0x48, 0x83, 0xEC, 0x20,
        0x48, 0x83, 0xC4, 0x20, 0x5B, 0x5E, 0xC3
    };
    fixture_code(&f, WRONGPOP_FN, code, sizeof(code));
    ND_UINT32 ui = build_good_unwind(&f.Rdata);
    fixture_rt(&f, WRONGPOP_FN, WRONGPOP_FN + sizeof(code), ui);
    fixture_epilog(&f, WRONGPOP_FN, WRONGPOP_FN + 6);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, WRONGPOP_FN, ND_UA_KIND_MISMATCH,
                                ND_UA_PART_EPILOG, ND_UA_DETAIL_RESTORE));

    // Final RSP equality alone must not make the function consistent.
    int final_rsp_match = 0;
    for (ND_UINT32 i = 0; i < report->ItemCount; i++)
    {
        const ND_UNWIND_AUDIT_ITEM *it = &report->Items[i];
        if (it->Part == ND_UA_PART_EPILOG && it->Detail == ND_UA_DETAIL_STACK_SIZE &&
            it->ActualOffset == 8 && it->Kind == ND_UA_KIND_MATCH)
        {
            final_rsp_match = 1;
        }
    }
    TASK_CHECK(final_rsp_match);
    TASK_CHECK(!fixture_function(report, WRONGPOP_FN)->Consistent);
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_epilog_missing_restore_unknown(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);

    // push rbx; sub rsp,0x20; mov [rsp+0x18],rsi ; formal epilog only restores RSP and RBX.
    const ND_UINT8 code[] =
    {
        0x53,
        0x48, 0x83, 0xEC, 0x20,
        0x48, 0x89, 0x74, 0x24, 0x18,
        0x48, 0x83, 0xC4, 0x20,
        0x5B,
        0xC3
    };
    fixture_code(&f, MISSING_FN, code, sizeof(code));

    const struct ucode_desc codes[] =
    {
        { 10, 4, 6, 3, 0, 1 },
        { 5, 2, 3, 0, 0, 0 },
        { 1, 0, 3, 0, 0, 0 },
    };
    ND_UINT32 ui = build_unwind_info(&f.Rdata, 0, 10, 0, 0, codes, 3, NULL);
    fixture_rt(&f, MISSING_FN, MISSING_FN + sizeof(code), ui);
    fixture_epilog(&f, MISSING_FN, MISSING_FN + 10);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, MISSING_FN, ND_UA_KIND_UNKNOWN,
                                ND_UA_PART_EPILOG, ND_UA_DETAIL_MISSING_RESTORE));
    // RSP and the return slot are provably right, but the function still cannot be called consistent.
    TASK_CHECK(fixture_count_kind(report, MISSING_FN, ND_UA_KIND_MISMATCH) == 0);
    TASK_CHECK(!fixture_function(report, MISSING_FN)->Consistent);
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_epilog_no_body_contract_unknown(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_FALSE, 100000u, CODE_LIMIT, RDATA_LIM);
    fixture_code(&f, GOOD_FN, good_code, sizeof(good_code));
    ND_UINT32 ui = build_good_unwind(&f.Rdata);
    fixture_rt(&f, GOOD_FN, GOOD_END, ui);
    fixture_epilog(&f, GOOD_FN, GOOD_EPILOG_RVA);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));

    // Prolog auditing still runs and matches; the epilog is entirely unknown without the body declaration.
    TASK_CHECK(fixture_count_kind(report, GOOD_FN, ND_UA_KIND_MATCH) > 0);
    TASK_CHECK(fixture_has_item(report, GOOD_FN, ND_UA_KIND_UNKNOWN,
                                ND_UA_PART_EPILOG, ND_UA_DETAIL_BODY_CONTRACT));
    TASK_CHECK(fixture_count_kind(report, GOOD_FN, ND_UA_KIND_MISMATCH) == 0);
    TASK_CHECK(!fixture_function(report, GOOD_FN)->Consistent);
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_epilog_mov_restore_unsupported(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);

    // Epilog starts with a MOV memory restore: legal before a formal epilog, but outside this interface.
    const ND_UINT8 code[] =
    {
        0x53,
        0x48, 0x83, 0xEC, 0x20,
        0x48, 0x89, 0x74, 0x24, 0x18,
        0x48, 0x8B, 0x74, 0x24, 0x18,   // mov rsi,[rsp+0x18]
        0x48, 0x83, 0xC4, 0x20,
        0x5B,
        0xC3
    };
    fixture_code(&f, MOVEP_FN, code, sizeof(code));

    const struct ucode_desc codes[] =
    {
        { 10, 4, 6, 3, 0, 1 },
        { 5, 2, 3, 0, 0, 0 },
        { 1, 0, 3, 0, 0, 0 },
    };
    ND_UINT32 ui = build_unwind_info(&f.Rdata, 0, 10, 0, 0, codes, 3, NULL);
    fixture_rt(&f, MOVEP_FN, MOVEP_FN + sizeof(code), ui);
    fixture_epilog(&f, MOVEP_FN, MOVEP_FN + 10);   // Points at the MOV restore.

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, MOVEP_FN, ND_UA_KIND_UNSUPPORTED,
                                ND_UA_PART_EPILOG, ND_UA_DETAIL_EPILOG_GRAMMAR));
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_epilog_nop_unsupported(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);

    const ND_UINT8 code[] =
    {
        0x53, 0x56, 0x48, 0x83, 0xEC, 0x20,
        0x90,                         // NOP inside the designated epilog
        0x48, 0x83, 0xC4, 0x20, 0x5E, 0x5B, 0xC3
    };
    fixture_code(&f, NOPEP_FN, code, sizeof(code));
    ND_UINT32 ui = build_good_unwind(&f.Rdata);
    fixture_rt(&f, NOPEP_FN, NOPEP_FN + sizeof(code), ui);
    fixture_epilog(&f, NOPEP_FN, NOPEP_FN + 6);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, NOPEP_FN, ND_UA_KIND_UNSUPPORTED,
                                ND_UA_PART_EPILOG, ND_UA_DETAIL_EPILOG_GRAMMAR));
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_epilog_ret_immediate_unsupported(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);

    const ND_UINT8 code[] =
    {
        0x53, 0x56, 0x48, 0x83, 0xEC, 0x20,
        0x48, 0x83, 0xC4, 0x20, 0x5E, 0x5B,
        0xC2, 0x08, 0x00              // RET 8: outside the accepted grammar
    };
    fixture_code(&f, RETIMM_FN, code, sizeof(code));
    ND_UINT32 ui = build_good_unwind(&f.Rdata);
    fixture_rt(&f, RETIMM_FN, RETIMM_FN + sizeof(code), ui);
    fixture_epilog(&f, RETIMM_FN, RETIMM_FN + 6);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, RETIMM_FN, ND_UA_KIND_UNSUPPORTED,
                                ND_UA_PART_EPILOG, ND_UA_DETAIL_EPILOG_GRAMMAR));
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_epilog_bad_start_malformed(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);

    // The function ends on a lone 0x0F prefix; designating it as the epilog start lands mid-instruction.
    ND_UINT8 code[sizeof(good_code) + 1];
    memcpy(code, good_code, sizeof(good_code));
    code[sizeof(good_code)] = 0x0F;
    fixture_code(&f, MIDEP_FN, code, sizeof(code));
    ND_UINT32 ui = build_good_unwind(&f.Rdata);
    fixture_rt(&f, MIDEP_FN, MIDEP_FN + sizeof(code), ui);
    fixture_epilog(&f, MIDEP_FN, MIDEP_FN + sizeof(code) - 1u);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, MIDEP_FN, ND_UA_KIND_MALFORMED,
                                ND_UA_PART_EPILOG, ND_UA_DETAIL_INSTRUCTION_TRUNCATED) ||
               fixture_has_item(report, MIDEP_FN, ND_UA_KIND_MALFORMED,
                                ND_UA_PART_EPILOG, ND_UA_DETAIL_EPILOG_RANGE));
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_epilog_adjust_between_pops_unsupported(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);

    // A second stack adjustment interleaved between POPs violates the grammar.
    const ND_UINT8 code[] =
    {
        0x53, 0x56, 0x48, 0x83, 0xEC, 0x20,
        0x48, 0x83, 0xC4, 0x20,
        0x5E,
        0x48, 0x83, 0xC4, 0x08,
        0x5B, 0xC3
    };
    fixture_code(&f, NOPEP_FN, code, sizeof(code));
    ND_UINT32 ui = build_good_unwind(&f.Rdata);
    fixture_rt(&f, NOPEP_FN, NOPEP_FN + sizeof(code), ui);
    fixture_epilog(&f, NOPEP_FN, NOPEP_FN + 6);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, NOPEP_FN, ND_UA_KIND_UNSUPPORTED,
                                ND_UA_PART_EPILOG, ND_UA_DETAIL_EPILOG_GRAMMAR));
    NdFreeUnwindAudit(report);
    return 0;
}


//
// ---- frame pointer and large allocation ----
//

// push rsi; push rbp; sub rsp,0x20; mov rbp,rsp; mov [rbp+0x18],rbx
// then a frame based LEA epilog that restores every register through POPs.
static const ND_UINT8 frame_code[] =
{
    0x56, 0x55,
    0x48, 0x83, 0xEC, 0x20,
    0x48, 0x8B, 0xEC,
    0x48, 0x89, 0x5D, 0x18,
    0x48, 0x8D, 0x65, 0x18,   // lea rsp,[rbp+0x18]
    0x5B,                     // pop rbx
    0x5D,                     // pop rbp
    0x5E,                     // pop rsi
    0xC3
};

#define FRAME_PROLOG_LEN    13u

static int
case_prolog_frame_pointer(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);
    fixture_code(&f, FRAME_FN, frame_code, sizeof(frame_code));

    const struct ucode_desc codes[] =
    {
        { 13, 4, 3, 3, 0, 1 },     // SAVE_NONVOL rbx at rsp+0x18
        { 9, 3, 0, 0, 0, 0 },      // SET_FPREG
        { 6, 2, 3, 0, 0, 0 },      // ALLOC_SMALL 0x20
        { 2, 0, 5, 0, 0, 0 },      // PUSH rbp
        { 1, 0, 6, 0, 0, 0 },      // PUSH rsi
    };
    // ABI frame register RBP = 5, FrameOffset 0.
    ND_UINT32 ui = build_unwind_info(&f.Rdata, 0, FRAME_PROLOG_LEN, 5, 0, codes, 5, NULL);
    fixture_rt(&f, FRAME_FN, FRAME_FN + sizeof(frame_code), ui);
    fixture_epilog(&f, FRAME_FN, FRAME_FN + FRAME_PROLOG_LEN);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_count_kind(report, FRAME_FN, ND_UA_KIND_MALFORMED) == 0);
    TASK_CHECK(fixture_count_kind(report, FRAME_FN, ND_UA_KIND_MISMATCH) == 0);
    TASK_CHECK(fixture_count_kind(report, FRAME_FN, ND_UA_KIND_UNSUPPORTED) == 0);

    // The frame relation must be visible after the SET_FPREG boundary.
    int frame_relation = 0;
    for (ND_UINT32 i = 0; i < report->ItemCount; i++)
    {
        const ND_UNWIND_AUDIT_ITEM *it = &report->Items[i];
        if (it->FunctionBegin == FRAME_FN && it->Part == ND_UA_PART_PROLOG &&
            it->Detail == ND_UA_DETAIL_FRAME_RELATION && it->Kind == ND_UA_KIND_MATCH &&
            it->Pc == FRAME_FN + 9 && it->ActualOffset == -0x30)
        {
            frame_relation = 1;
        }
    }
    TASK_CHECK(frame_relation);
    TASK_CHECK(fixture_function(report, FRAME_FN)->Consistent);
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_prolog_alloc_large(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);

    // sub rsp,0x1000 ; add rsp,0x1000 ; ret
    const ND_UINT8 code[] =
    {
        0x48, 0x81, 0xEC, 0x00, 0x10, 0x00, 0x00,
        0x48, 0x81, 0xC4, 0x00, 0x10, 0x00, 0x00,
        0xC3
    };
    fixture_code(&f, ALLOCL_FN, code, sizeof(code));

    // UWOP_ALLOC_LARGE OpInfo 1: raw 0x1000 carried in two little-endian extension slots.
    const struct ucode_desc codes[] =
    {
        { 7, 1, 1, 0x1000, 0x0000, 2 },
    };
    ND_UINT32 ui = build_unwind_info(&f.Rdata, 0, 7, 0, 0, codes, 1, NULL);
    fixture_rt(&f, ALLOCL_FN, ALLOCL_FN + sizeof(code), ui);
    fixture_epilog(&f, ALLOCL_FN, ALLOCL_FN + 7);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_count_kind(report, ALLOCL_FN, ND_UA_KIND_MISMATCH) == 0);

    int full_alloc = 0;
    for (ND_UINT32 i = 0; i < report->ItemCount; i++)
    {
        const ND_UNWIND_AUDIT_ITEM *it = &report->Items[i];
        if (it->FunctionBegin == ALLOCL_FN && it->Part == ND_UA_PART_PROLOG &&
            it->Detail == ND_UA_DETAIL_STACK_SIZE && it->Pc == ALLOCL_FN + 7 &&
            it->ActualOffset == -0x1000 && it->Kind == ND_UA_KIND_MATCH)
        {
            full_alloc = 1;
        }
    }
    TASK_CHECK(full_alloc);
    TASK_CHECK(fixture_function(report, ALLOCL_FN)->Consistent);
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_epilog_lea_without_frame_unsupported(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);

    // No frame register is established, yet the epilog opens with LEA RSP,[RSP+disp].
    const ND_UINT8 code[] =
    {
        0x48, 0x83, 0xEC, 0x20,
        0x48, 0x8D, 0x64, 0x24, 0x20,   // lea rsp,[rsp+0x20]
        0xC3
    };
    fixture_code(&f, NOFRAMELEA_FN, code, sizeof(code));

    const struct ucode_desc codes[] =
    {
        { 4, 2, 3, 0, 0, 0 },
    };
    ND_UINT32 ui = build_unwind_info(&f.Rdata, 0, 4, 0, 0, codes, 1, NULL);
    fixture_rt(&f, NOFRAMELEA_FN, NOFRAMELEA_FN + sizeof(code), ui);
    fixture_epilog(&f, NOFRAMELEA_FN, NOFRAMELEA_FN + 4);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, NOFRAMELEA_FN, ND_UA_KIND_UNSUPPORTED,
                                ND_UA_PART_EPILOG, ND_UA_DETAIL_EPILOG_GRAMMAR));
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_epilog_save_overwrite_exposed(void)
{
    // Two different saves target the same slot: the later overwrite must surface as an identity mismatch,
    // because save events are not treated as permanently valid history.
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);

    // push rbx; sub rsp,0x20; mov [rsp+0x18],rsi ; mov [rsp+0x18],rdi (overwrites the RSI slot).
    const ND_UINT8 code[] =
    {
        0x53,
        0x48, 0x83, 0xEC, 0x20,
        0x48, 0x89, 0x74, 0x24, 0x18,
        0x48, 0x89, 0x7C, 0x24, 0x18
    };
    fixture_code(&f, LEAEP_FN, code, sizeof(code));

    // The record only declares RSI in that slot and never mentions RDI.
    const struct ucode_desc codes[] =
    {
        { 10, 4, 6, 3, 0, 1 },     // SAVE_NONVOL rsi at rsp+0x18
        { 5, 2, 3, 0, 0, 0 },
        { 1, 0, 3, 0, 0, 0 },
    };
    ND_UINT32 ui = build_unwind_info(&f.Rdata, 0, 15, 0, 0, codes, 3, NULL);
    fixture_rt(&f, LEAEP_FN, LEAEP_FN + sizeof(code), ui);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));

    // At the final boundary the slot holds RDI while the declaration still expects RSI.
    int overwrite = 0;
    for (ND_UINT32 i = 0; i < report->ItemCount; i++)
    {
        const ND_UNWIND_AUDIT_ITEM *it = &report->Items[i];
        if (it->FunctionBegin == LEAEP_FN && it->Pc == LEAEP_FN + 15 &&
            it->Kind == ND_UA_KIND_MISMATCH &&
            (it->Detail == ND_UA_DETAIL_SAVE_IDENTITY ||
             it->Detail == ND_UA_DETAIL_SAVE_OVERWRITE))
        {
            overwrite = 1;
        }
    }
    TASK_CHECK(overwrite);
    TASK_CHECK(!fixture_function(report, LEAEP_FN)->Consistent);
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_epilog_start_mid_prolog_malformed(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);
    fixture_code(&f, PROLOGEP_FN, good_code, sizeof(good_code));
    ND_UINT32 ui = build_good_unwind(&f.Rdata);
    fixture_rt(&f, PROLOGEP_FN, PROLOGEP_FN + sizeof(good_code), ui);

    // Offset 3 lands inside the four-byte SUB that starts at offset 2.
    fixture_epilog(&f, PROLOGEP_FN, PROLOGEP_FN + 3);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, PROLOGEP_FN, ND_UA_KIND_MALFORMED,
                                ND_UA_PART_EPILOG, ND_UA_DETAIL_EPILOG_RANGE));
    TASK_CHECK(!fixture_function(report, PROLOGEP_FN)->Consistent);
    NdFreeUnwindAudit(report);
    return 0;
}


//
// ---- record level unsupported/malformed classification ----
//

static ND_UINT32
build_raw_info(
    AUDIT_FIXTURE *F,
    const ND_UINT8 *Bytes,
    ND_UINT32 Length
    )
{
    ND_UINT32 rva = RDATA_BASE + F->Rdata.Len;
    blob_put(&F->Rdata, Bytes, Length);
    return rva;
}

static int
case_record_xmm_unsupported(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);
    const ND_UINT8 code[] = { 0x53 };
    fixture_code(&f, XMM_FN, code, sizeof(code));

    // Version 1, prolog 1, two code slots; first slot is UWOP_SAVE_XMM (op 6), second is padding.
    const ND_UINT8 raw[] = { 0x01, 0x01, 0x02, 0x00, 0x01, 0x06, 0x00, 0x00 };
    ND_UINT32 ui = build_raw_info(&f, raw, sizeof(raw));
    fixture_rt(&f, XMM_FN, XMM_FN + sizeof(code), ui);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, XMM_FN, ND_UA_KIND_UNSUPPORTED,
                                ND_UA_PART_FUNCTION, ND_UA_DETAIL_RECORD_CODE));
    TASK_CHECK(fixture_count_kind(report, XMM_FN, ND_UA_KIND_MALFORMED) == 0);
    TASK_CHECK(!fixture_function(report, XMM_FN)->Consistent);
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_record_handler_flag_unsupported(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);
    const ND_UINT8 code[] = { 0x53 };
    fixture_code(&f, HFLAG_FN, code, sizeof(code));

    // UNW_FLAG_EHANDLER (1) in the flags field: version 1 but a handler scope this interface does not cover.
    const ND_UINT8 raw[] = { 0x09, 0x01, 0x02, 0x00, 0x01, 0x03, 0x00, 0x00 };
    ND_UINT32 ui = build_raw_info(&f, raw, sizeof(raw));
    fixture_rt(&f, HFLAG_FN, HFLAG_FN + sizeof(code), ui);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, HFLAG_FN, ND_UA_KIND_UNSUPPORTED,
                                ND_UA_PART_FUNCTION, ND_UA_DETAIL_RECORD_VERSION));
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_record_bad_version_unsupported(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);
    const ND_UINT8 code[] = { 0x53 };
    fixture_code(&f, BADVER_FN, code, sizeof(code));

    // Version 2 in the low three bits: outside the only supported version.
    const ND_UINT8 raw[] = { 0x02, 0x01, 0x00, 0x00 };
    ND_UINT32 ui = build_raw_info(&f, raw, sizeof(raw));
    fixture_rt(&f, BADVER_FN, BADVER_FN + sizeof(code), ui);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, BADVER_FN, ND_UA_KIND_UNSUPPORTED,
                                ND_UA_PART_FUNCTION, ND_UA_DETAIL_RECORD_VERSION));
    NdFreeUnwindAudit(report);
    return 0;
}

static int
case_record_reserved_opinfo_malformed(void)
{
    AUDIT_FIXTURE f;
    fixture_init(&f, ND_TRUE, 100000u, CODE_LIMIT, RDATA_LIM);
    const ND_UINT8 code[] = { 0x53 };
    fixture_code(&f, RESV_FN, code, sizeof(code));

    // UWOP_SET_FPREG (op 3) with a reserved non-zero OpInfo (7): corrupt rather than merely unsupported.
    const ND_UINT8 raw[] = { 0x01, 0x01, 0x02, 0x00, 0x01, 0x73, 0x00, 0x00 };
    ND_UINT32 ui = build_raw_info(&f, raw, sizeof(raw));
    fixture_rt(&f, RESV_FN, RESV_FN + sizeof(code), ui);

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    TASK_CHECK(NdAuditWin64Unwind(&f.Input, &report));
    TASK_CHECK(fixture_has_item(report, RESV_FN, ND_UA_KIND_MALFORMED,
                                ND_UA_PART_FUNCTION, ND_UA_DETAIL_RECORD_RESERVED));
    TASK_CHECK(fixture_count_kind(report, RESV_FN, ND_UA_KIND_UNSUPPORTED) == 0);
    NdFreeUnwindAudit(report);
    return 0;
}


const struct task_case task_cases[] =
{
    { "prolog", "good_saves",                case_prolog_good_saves },
    { "prolog", "partial_boundary",          case_prolog_partial_boundary },
    { "prolog", "wrong_save_offset",         case_prolog_wrong_save_offset },
    { "prolog", "record_truncated",          case_prolog_record_truncated },
    { "prolog", "instruction_truncated",     case_prolog_instruction_truncated },
    { "prolog", "budget_exhausted",          case_prolog_budget },
    { "prolog", "zero_budget",               case_prolog_zero_budget },
    { "prolog", "unsupported_instruction",   case_prolog_unsupported_insn },
    { "prolog", "frame_pointer",             case_prolog_frame_pointer },
    { "prolog", "alloc_large",               case_prolog_alloc_large },
    { "prolog", "xmm_op_unsupported",        case_record_xmm_unsupported },
    { "prolog", "handler_flag_unsupported",  case_record_handler_flag_unsupported },
    { "prolog", "bad_version_unsupported",   case_record_bad_version_unsupported },
    { "prolog", "reserved_opinfo_malformed", case_record_reserved_opinfo_malformed },

    { "chains", "parent_child_chain",        case_chain_parent_child },
    { "chains", "cycle_rejected",            case_chain_cycle },
    { "chains", "broken_reference",          case_chain_broken_reference },
    { "chains", "child_redeclares_alloc",    case_chain_child_redeclares_alloc },

    { "epilog", "intermediate_boundaries",   case_epilog_intermediate_boundaries },
    { "epilog", "wrong_register_restore",    case_epilog_wrong_register_restore },
    { "epilog", "missing_restore_unknown",   case_epilog_missing_restore_unknown },
    { "epilog", "no_body_contract_unknown",  case_epilog_no_body_contract_unknown },
    { "epilog", "mov_restore_unsupported",   case_epilog_mov_restore_unsupported },
    { "epilog", "nop_unsupported",           case_epilog_nop_unsupported },
    { "epilog", "ret_immediate_unsupported", case_epilog_ret_immediate_unsupported },
    { "epilog", "lea_without_frame",         case_epilog_lea_without_frame_unsupported },
    { "epilog", "same_slot_overwrite",       case_epilog_save_overwrite_exposed },
    { "epilog", "bad_start_malformed",       case_epilog_bad_start_malformed },
    { "epilog", "start_mid_prolog",          case_epilog_start_mid_prolog_malformed },
    { "epilog", "adjust_between_pops",       case_epilog_adjust_between_pops_unsupported },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
