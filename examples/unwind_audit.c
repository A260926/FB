/*
 * Copyright (c) 2026 Bitdefender
 * SPDX-License-Identifier: Apache-2.0
 *
 * Hand-written, fully benign example for the offline Windows x64 unwind consistency audit. The bytes below are
 * never executed: they are only decoded and compared against a hand-built version-1 UNWIND_INFO. The program
 * audits one consistent function and one deliberately inconsistent function, checks both verdicts, and prints
 * UNWIND_AUDIT_EXAMPLE_OK on success.
 */
#include "bdx86_unwind_audit.h"

#include <stdio.h>
#include <string.h>

#define EX_CODE_BASE    0x1000u
#define EX_RDATA_BASE   0x4000u

//
// Consistent function.
//   push rbx            53
//   push rsi            56
//   sub  rsp, 0x20      48 83 EC 20
//   add  rsp, 0x20      48 83 C4 20
//   pop  rsi            5E
//   pop  rbx            5B
//   ret                 C3
//
static const ND_UINT8 good_code[] =
{
    0x53, 0x56, 0x48, 0x83, 0xEC, 0x20,
    0x48, 0x83, 0xC4, 0x20, 0x5E, 0x5B, 0xC3
};

//
// Inconsistent function: the code really saves RSI at [rsp+0x18], but the record claims a different slot.
//   push rbx            53
//   sub  rsp, 0x20      48 83 EC 20
//   mov  [rsp+0x18],rsi 48 89 74 24 18
//
static const ND_UINT8 bad_code[] =
{
    0x53,
    0x48, 0x83, 0xEC, 0x20,
    0x48, 0x89, 0x74, 0x24, 0x18
};

#define GOOD_BEGIN  (EX_CODE_BASE)
#define BAD_BEGIN   (EX_CODE_BASE + 0x40u)

static ND_UINT8 rdata[256];
static ND_UINT32 rdata_len;

static void
put_byte(ND_UINT8 b)
{
    rdata[rdata_len++] = b;
}

static void
put_le16(ND_UINT16 v)
{
    put_byte((ND_UINT8)(v & 0xFF));
    put_byte((ND_UINT8)(v >> 8));
}

// One unwind code slot: CodeOffset followed by (OpInfo << 4) | UnwindOp.
static void
put_slot(ND_UINT8 code_offset, ND_UINT8 op, ND_UINT8 info)
{
    put_byte(code_offset);
    put_byte((ND_UINT8)((info << 4) | op));
}

static ND_UINT32
build_good_info(void)
{
    ND_UINT32 rva = EX_RDATA_BASE + rdata_len;
    put_byte(0x01);             // Version 1, flags 0.
    put_byte(6);                // SizeOfProlog.
    put_byte(4);                // CountOfCodes (three operations plus padding).
    put_byte(0x00);             // No frame register.

    put_slot(6, 2, 3);          // CodeOffset 6, UWOP_ALLOC_SMALL, OpInfo 3 -> 3*8+8 = 0x20.
    put_slot(2, 0, 6);          // CodeOffset 2, UWOP_PUSH_NONVOL RSI.
    put_slot(1, 0, 3);          // CodeOffset 1, UWOP_PUSH_NONVOL RBX.
    put_le16(0);                // Padding.
    return rva;
}

static ND_UINT32
build_bad_info(void)
{
    ND_UINT32 rva = EX_RDATA_BASE + rdata_len;
    put_byte(0x01);             // Version 1, flags 0.
    put_byte(10);               // SizeOfProlog.
    put_byte(4);                // CountOfCodes (SAVE with extension slot, ALLOC, PUSH, then padding).
    put_byte(0x00);

    put_slot(10, 4, 6);         // CodeOffset 10, UWOP_SAVE_NONVOL RSI.
    put_le16(4);                // Scaled slot 4 -> 0x20, but the code uses 0x18: deliberate mismatch.
    put_slot(5, 2, 3);          // UWOP_ALLOC_SMALL 0x20.
    put_slot(1, 0, 3);          // UWOP_PUSH_NONVOL RBX.
    return rva;
}

int
main(void)
{
    static ND_UINT8 code[0x80];
    memcpy(code + (GOOD_BEGIN - EX_CODE_BASE), good_code, sizeof(good_code));
    memcpy(code + (BAD_BEGIN - EX_CODE_BASE), bad_code, sizeof(bad_code));

    ND_UINT32 good_ui = build_good_info();
    ND_UINT32 bad_ui = build_bad_info();

    ND_UNWIND_SPAN spans[2];
    spans[0].Id = 1;
    spans[0].Rva = EX_CODE_BASE;
    spans[0].Bytes = code;
    spans[0].Length = sizeof(code);
    spans[0].Executable = ND_TRUE;

    spans[1].Id = 2;
    spans[1].Rva = EX_RDATA_BASE;
    spans[1].Bytes = rdata;
    spans[1].Length = sizeof(rdata);
    spans[1].Executable = ND_FALSE;

    ND_RUNTIME_FUNCTION rt[2];
    rt[0].BeginAddress = GOOD_BEGIN;
    rt[0].EndAddress = GOOD_BEGIN + sizeof(good_code);
    rt[0].UnwindData = good_ui;
    rt[1].BeginAddress = BAD_BEGIN;
    rt[1].EndAddress = BAD_BEGIN + sizeof(bad_code);
    rt[1].UnwindData = bad_ui;

    ND_EPILOG_INPUT epilog[1];
    epilog[0].FunctionBegin = GOOD_BEGIN;
    epilog[0].EpilogRva = GOOD_BEGIN + 6;

    ND_UNWIND_AUDIT_INPUT input;
    memset(&input, 0, sizeof(input));
    input.Spans = spans;
    input.SpanCount = 2;
    input.RuntimeFunctions = rt;
    input.RuntimeFunctionCount = 2;
    input.Epilogs = epilog;
    input.EpilogCount = 1;
    input.BodyContractDeclared = ND_TRUE;
    input.StepLimit = 100000u;

    ND_UNWIND_AUDIT_REPORT *report = NULL;
    if (!NdAuditWin64Unwind(&input, &report) || report == NULL)
    {
        fprintf(stderr, "audit call failed\n");
        return 1;
    }

    const ND_UNWIND_AUDIT_FUNCTION *good_fn = NULL;
    const ND_UNWIND_AUDIT_FUNCTION *bad_fn = NULL;
    for (ND_UINT32 i = 0; i < report->FunctionCount; i++)
    {
        if (report->Functions[i].BeginAddress == GOOD_BEGIN) good_fn = &report->Functions[i];
        if (report->Functions[i].BeginAddress == BAD_BEGIN) bad_fn = &report->Functions[i];
    }

    if (good_fn == NULL || bad_fn == NULL)
    {
        fprintf(stderr, "missing function summaries\n");
        NdFreeUnwindAudit(report);
        return 1;
    }

    int saw_mismatch = 0;
    for (ND_UINT32 i = 0; i < report->ItemCount; i++)
    {
        if (report->Items[i].FunctionBegin == BAD_BEGIN &&
            report->Items[i].Kind == ND_UA_KIND_MISMATCH)
        {
            saw_mismatch = 1;
        }
    }

    if (!good_fn->Consistent)
    {
        fprintf(stderr, "benign function unexpectedly inconsistent\n");
        NdFreeUnwindAudit(report);
        return 1;
    }
    if (bad_fn->Consistent || !saw_mismatch)
    {
        fprintf(stderr, "deliberately bad function unexpectedly passed\n");
        NdFreeUnwindAudit(report);
        return 1;
    }

    ND_UINT32 steps_used = report->StepsUsed;
    NdFreeUnwindAudit(report);
    printf("UNWIND_AUDIT_EXAMPLE_OK good=consistent bad=mismatch steps=%u\n", steps_used);
    return 0;
}
