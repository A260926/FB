/*
 * Copyright (c) 2026 Bitdefender
 * SPDX-License-Identifier: Apache-2.0
 */

//
// Offline consistency audit for Windows x64 version-1 UNWIND_INFO declarations.
//
// This interface only interprets bytes supplied by the caller: already-unwrapped image spans, RUNTIME_FUNCTION
// tables and explicitly designated epilog starts. It never loads or executes an image, never reads the host
// process memory and never takes a live stack snapshot. Every instruction is classified through NdDecodeEx;
// semantics are never inferred from formatted text or raw opcode templates.
//
// The supported feature set is the explicit subset documented in task_contract.md: UNWIND_INFO version 1 with
// flags 0 or UNW_FLAG_CHAININFO, integer non-volatile registers RBX/RBP/RSI/RDI/R12..R15, unwind codes
// UWOP_PUSH_NONVOL, UWOP_ALLOC_LARGE, UWOP_ALLOC_SMALL, UWOP_SET_FPREG, UWOP_SAVE_NONVOL and
// UWOP_SAVE_NONVOL_FAR. Everything else is reported as unsupported or malformed.
//
#ifndef BDX86_UNWIND_AUDIT_H
#define BDX86_UNWIND_AUDIT_H

#include "bddisasm_types.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

//
// Input span: a contiguous, already-unwrapped byte range of the image. Spans must not overlap. All ranges are
// half open. Addresses are only used to fetch exact bytes; no PE layout parsing is performed and no zero fill is
// synthesized for missing ranges.
//
typedef struct _ND_UNWIND_SPAN
{
    ND_UINT32              Id;            // Caller chosen identifier, echoed back in diagnostics.
    ND_UINT32              Rva;           // Image relative base address of Bytes.
    const ND_UINT8        *Bytes;         // Span contents; must remain valid for the duration of the call only.
    ND_UINT32              Length;        // Span size in bytes.
    ND_BOOL                Executable;    // ND_TRUE for code spans, ND_FALSE for read-only data spans.
} ND_UNWIND_SPAN;

//
// RUNTIME_FUNCTION table entry, as laid out by the Windows x64 ABI (all fields are image relative RVAs).
//
typedef struct _ND_RUNTIME_FUNCTION
{
    ND_UINT32              BeginAddress;
    ND_UINT32              EndAddress;
    ND_UINT32              UnwindData;    // RVA of the UNWIND_INFO structure inside a read-only span.
} ND_RUNTIME_FUNCTION;

//
// Explicitly designated epilog start for one function. Epilogs are never auto-detected and function bodies are
// never executed: only the given RVA is analyzed.
//
typedef struct _ND_EPILOG_INPUT
{
    ND_UINT32              FunctionBegin; // Must equal the BeginAddress of a table entry.
    ND_UINT32              EpilogRva;     // First instruction of the formal epilog.
} ND_EPILOG_INPUT;

//
// Whole audit request. Repeated calls with identical inputs produce identical results and share no mutable
// state. The report never borrows input pointers.
//
typedef struct _ND_UNWIND_AUDIT_INPUT
{
    const ND_UNWIND_SPAN          *Spans;             // Code and read-only spans.
    ND_UINT32                      SpanCount;
    const ND_RUNTIME_FUNCTION     *RuntimeFunctions;  // Function table. Function ranges must not overlap.
    ND_UINT32                      RuntimeFunctionCount;
    const ND_EPILOG_INPUT         *Epilogs;           // Optional, may be NULL when EpilogCount is 0.
    ND_UINT32                      EpilogCount;
    ND_BOOL                        BodyContractDeclared; // Caller-side precondition declaration, see below.
    ND_UINT32                      StepLimit;         // 0 performs no analysis. Each primary unwind code or
                                                       // decoded instruction costs one step; extension slots
                                                       // and padding are not charged separately.
} ND_UNWIND_AUDIT_INPUT;

//
// Result classification. ND_UA_KIND_MATCH is the only fully consistent verdict.
//
typedef enum _ND_UNWIND_AUDIT_KIND
{
    ND_UA_KIND_MATCH = 1,      // Declaration and instructions agree at this boundary.
    ND_UA_KIND_MISMATCH,       // A definite disagreement: wrong offset, wrong slot, wrong identity or RSP.
    ND_UA_KIND_UNKNOWN,        // Depends on an undeclared body contract or on an unknown body-produced value.
    ND_UA_KIND_MALFORMED,      // Truncated/corrupt record or code, bad reference, cycle, out-of-range offset.
    ND_UA_KIND_UNSUPPORTED,    // Decodable but outside the supported instruction/unwind subset.
    ND_UA_KIND_BUDGET,         // The step limit was reached before the analysis could finish.
} ND_UNWIND_AUDIT_KIND;

//
// What a single report item compares.
//
typedef enum _ND_UNWIND_AUDIT_PART
{
    ND_UA_PART_FUNCTION = 1,  // Whole-function scope item (record parsing, chain resolution, budget exhaustion).
    ND_UA_PART_PROLOG,        // One prolog instruction boundary comparison.
    ND_UA_PART_EPILOG,        // One epilog instruction boundary comparison.
} ND_UNWIND_AUDIT_PART;

//
// One evidence item. Every item locates both the code (FunctionBegin, Pc) and the record (UnwindRva,
// SlotIndex). SlotIndex is SIZE_MAX when the item does not refer to a specific unwind code slot. Mismatch
// items additionally carry the register (NDR_* value, or NDR_RSP for stack checks) together with the expected
// and actual signed stack-relative offsets in bytes, or the expected/actual entry-register identity tags.
//
typedef struct _ND_UNWIND_AUDIT_ITEM
{
    ND_UINT32              FunctionBegin;
    ND_UINT32              Pc;            // Code RVA of the boundary (entry RVA or an instruction end RVA).
    ND_UINT32              UnwindRva;     // RVA of the UNWIND_INFO backing the item; 0 if not applicable.
    size_t                 SlotIndex;     // Unwind code slot index, or SIZE_MAX.
    ND_UNWIND_AUDIT_KIND   Kind;
    ND_UNWIND_AUDIT_PART   Part;
    ND_UINT32              Register;      // NDR_* register id, or NDR_RSP when comparing stack state.
    ND_SINT64              ExpectedOffset;   // Signed expected offset relative to entry RSP.
    ND_SINT64              ActualOffset;     // Signed actual offset relative to entry RSP.
    ND_UINT32              ExpectedIdentity; // Entry-register identity tag expected at a slot/register.
    ND_UINT32              ActualIdentity;   // Identity tag observed there.
    ND_UINT32              Detail;        // Kind specific detail code (ND_UA_DETAIL_*).
} ND_UNWIND_AUDIT_ITEM;

//
// Detail codes supplementing an item. They are stable identifiers, not strings.
//
enum
{
    ND_UA_DETAIL_NONE = 0,
    ND_UA_DETAIL_STACK_SIZE,              // RSP allocation mismatch.
    ND_UA_DETAIL_FRAME_RELATION,          // Frame register/offset relation mismatch.
    ND_UA_DETAIL_SAVE_SLOT,               // Non-volatile save slot/offset mismatch.
    ND_UA_DETAIL_SAVE_IDENTITY,           // Slot holds a different entry-register identity.
    ND_UA_DETAIL_SAVE_OVERWRITE,          // A later save overwrote a still-declared slot.
    ND_UA_DETAIL_MISSING_SAVE,            // Declared save has no corresponding instruction.
    ND_UA_DETAIL_UNDECLARED_SAVE,         // Instruction saves a register the record does not declare.
    ND_UA_DETAIL_RESTORE,                 // Epilog restore produced a wrong value.
    ND_UA_DETAIL_MISSING_RESTORE,         // Saved register is never restored before RET.
    ND_UA_DETAIL_BODY_UNKNOWN,            // Result depends on an unknown body-produced register value.
    ND_UA_DETAIL_BODY_CONTRACT,           // Body contract was not declared by the caller.
    ND_UA_DETAIL_RETURN_SLOT,             // RET did not consume the entry return slot.
    ND_UA_DETAIL_RECORD_TRUNCATED,        // UNWIND_INFO or unwind code array is truncated.
    ND_UA_DETAIL_RECORD_VERSION,          // Unsupported UNWIND_INFO version/flags.
    ND_UA_DETAIL_RECORD_CODE,             // Unsupported unwind operation (XMM, machine frame and friends).
    ND_UA_DETAIL_RECORD_RESERVED,         // Reserved/illegal OpInfo or arithmetic overflow: malformed.
    ND_UA_DETAIL_RECORD_ORDER,            // Primary codes are not strictly descending or not code boundaries.
    ND_UA_DETAIL_RECORD_REGISTER,         // Illegal register id in an unwind code.
    ND_UA_DETAIL_CHAIN_BROKEN,            // CHAININFO parent does not match a table entry exactly.
    ND_UA_DETAIL_CHAIN_CYCLE,             // Parent chain contains a cycle.
    ND_UA_DETAIL_CHAIN_FRAME,             // Parent/child frame register or offset disagree.
    ND_UA_DETAIL_CHAIN_REDECLARATION,     // Child fragment repeats PUSH/ALLOC/SET_FPREG.
    ND_UA_DETAIL_SPAN_MISSING,            // An RVA is not covered by any span, or covered by the wrong kind.
    ND_UA_DETAIL_RANGE_MALFORMED,         // Function/runtime range is invalid or overlaps another.
    ND_UA_DETAIL_INSTRUCTION_TRUNCATED,   // A code range ends in the middle of an instruction.
    ND_UA_DETAIL_INSTRUCTION_UNSUPPORTED, // Decoded instruction is outside the supported subset.
    ND_UA_DETAIL_EPILOG_GRAMMAR,          // Epilog sequence violates the formal Win64 subset grammar.
    ND_UA_DETAIL_EPILOG_RANGE,            // Epilog start is outside the function or lands mid-instruction.
    ND_UA_DETAIL_BUDGET,                  // Step limit reached at the recorded position.
};

//
// Function level summary. Consistent is ND_TRUE only when every item scoped to the function is
// ND_UA_KIND_MATCH; unknown, unsupported, malformed, mismatch and budget items all prevent consistency.
//
typedef struct _ND_UNWIND_AUDIT_FUNCTION
{
    ND_UINT32              BeginAddress;
    ND_UINT32              EndAddress;
    ND_UINT32              UnwindData;
    ND_BOOL                HasEpilog;
    ND_UINT32              EpilogRva;
    ND_BOOL                Consistent;
} ND_UNWIND_AUDIT_FUNCTION;

//
// Independently owned report. All arrays are allocated by the library and released with NdFreeUnwindAudit.
// Items are sorted by FunctionBegin, Pc, UnwindRva, SlotIndex and Kind.
//
typedef struct _ND_UNWIND_AUDIT_REPORT
{
    const ND_UNWIND_AUDIT_FUNCTION   *Functions;
    ND_UINT32                         FunctionCount;
    const ND_UNWIND_AUDIT_ITEM       *Items;
    ND_UINT32                         ItemCount;
    ND_UINT32                         StepsUsed;      // Never exceeds the requested StepLimit.
    ND_BOOL                           BudgetExhausted;
    ND_BOOL                           FullyAnalyzed;  // ND_FALSE when budget stopped the analysis.
} ND_UNWIND_AUDIT_REPORT;

//
// Audit the supplied bytes against the supplied declarations. BodyContractDeclared is the caller's public
// assertion that unanalyzed bodies keep the fixed post-prolog RSP/frame relation, leave all save slots and the
// entry return slot untouched, preserve non-volatile registers without a declared save and contain no dynamic
// alloca. When it is ND_FALSE, prolog auditing still runs, but epilog results are ND_UA_KIND_UNKNOWN and a
// function can never be reported consistent. Returns ND_TRUE and a report even when the audited content is
// inconsistent or unsupported; ND_FALSE with a NULL report indicates a caller usage error.
//
ND_BOOL
NdAuditWin64Unwind(
    const ND_UNWIND_AUDIT_INPUT   *Input,
    ND_UNWIND_AUDIT_REPORT       **Report
    );

//
// Release a report obtained from NdAuditWin64Unwind. NULL is accepted.
//
void
NdFreeUnwindAudit(
    ND_UNWIND_AUDIT_REPORT        *Report
    );

#ifdef __cplusplus
}
#endif

#endif // BDX86_UNWIND_AUDIT_H
