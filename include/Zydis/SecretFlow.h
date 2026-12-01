/***************************************************************************************************

  Zydis Secret Flow Analysis

  Public interface for offline, non-executing secret-dependency analysis of a
  caller-provided x86-64 basic-block graph.

  This header is part of the public ABI. The structures declared below match the
  task contract; private implementation state lives in the translation units.

***************************************************************************************************/

#ifndef ZYDIS_SECRET_FLOW_H
#define ZYDIS_SECRET_FLOW_H

#include <Zydis/Zydis.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================================== */
/* Secret-flow specific status codes                                                              */
/* ============================================================================================== */

/*
 * The SecretFlow analyzer uses the user-module status range. All failure codes
 * have the error bit set, so `ZYAN_SUCCESS(status)` / `ZYAN_FAILED(status)` work
 * as usual. On failure `ZydisSecretFlowAnalyze` leaves the report without any
 * owned arrays (`states == ZYAN_NULL`, `events == ZYAN_NULL`, counts zero) and
 * stores the best-known location in `report->error_offset`.
 */

/**
 * A request argument was invalid (null pointer, bad array lengths, ...).
 * `error_offset` is `(ZyanUSize)-1` when no instruction location can be named.
 */
#define ZYDIS_SECRET_FLOW_STATUS_INVALID_REQUEST \
    ZYAN_MAKE_STATUS(1u, ZYAN_MODULE_USER, 0x20u)

/**
 * The basic-block graph is malformed: block ranges overlap or leave the buffer,
 * successor ids are out of range, the provided edges disagree with the
 * branch targets encoded in the machine code, a block contains a control
 * transfer before its last instruction, a branch target is not covered by a
 * block, or a reachable closed region cannot reach a RET. `error_offset` names
 * the offending instruction (usually the terminator) or the bad block start.
 */
#define ZYDIS_SECRET_FLOW_STATUS_INVALID_GRAPH \
    ZYAN_MAKE_STATUS(1u, ZYAN_MODULE_USER, 0x21u)

/**
 * Zydis failed to decode a block byte range (truncated instruction, invalid
 * encoding, ...). `error_offset` is the start offset of the failing instruction.
 */
#define ZYDIS_SECRET_FLOW_STATUS_DECODE \
    ZYAN_MAKE_STATUS(1u, ZYAN_MODULE_USER, 0x22u)

/**
 * The decoded code uses an instruction, operand form, prefix or addressing
 * mode outside the supported conservative subset (CALL/indirect transfer,
 * PUSH/POP, LOOP/JRCXZ, vector, LOCK/REP, FS/GS or 32-bit address overrides,
 * ...), or a reachable instruction reads a flag that is undefined at that point.
 * `error_offset` is the start offset of the offending instruction.
 */
#define ZYDIS_SECRET_FLOW_STATUS_UNSUPPORTED \
    ZYAN_MAKE_STATUS(1u, ZYAN_MODULE_USER, 0x23u)

/**
 * A required allocation failed. The report is left empty.
 */
#define ZYDIS_SECRET_FLOW_STATUS_OUT_OF_MEMORY \
    ZYAN_MAKE_STATUS(1u, ZYAN_MODULE_USER, 0x24u)

/* ============================================================================================== */
/* Types                                                                                          */
/* ============================================================================================== */

/**
 * One caller-provided basic block.
 *
 * `begin`/`end` are half-open byte ranges inside `ZydisSecretRequest::code`
 * (the code virtual base is treated as 0). Blocks must be pairwise disjoint.
 * `successors` are block indices into `ZydisSecretRequest::blocks`; the set (not
 * the order) must match the edges implied by the block's last instruction:
 * direct JMP -> one target block, Jcc -> target and sequential fallthrough,
 * RET -> none, any other last instruction -> the block at the next byte.
 */
typedef struct ZydisSecretBlock_
{
    ZyanUSize begin;
    ZyanUSize end;
    const ZyanUSize* successors;
    ZyanUSize successor_count;
} ZydisSecretBlock;

/**
 * Caller-marked data provenance for one MOV load at `offset`.
 *
 * `labels[b]` is the 64-bit secret set of loaded byte `b` (byte 0 is the least
 * significant loaded byte). Bit `k` set means "depends on caller secret id k";
 * zero means public. Entries must be unique, `offset` must identify a MOV load
 * instruction, and `labels[width..7]` must be zero for the load width.
 */
typedef struct ZydisSecretLoad_
{
    ZyanUSize offset;
    ZyanU64 labels[8];
} ZydisSecretLoad;

/**
 * The complete analysis request. The analyzer never retains a pointer to this
 * structure or to any of its arrays after `ZydisSecretFlowAnalyze` returns; the
 * produced report owns its data.
 *
 * `gpr[r][b]` is the entry label set of GPR `r` (RAX=0, RCX=1, ..., R15=15),
 * byte `b` (0 = least significant byte). `flags[f]` is the entry label set of
 * flag `f` in order CF, PF, AF, ZF, SF, OF; all entry flags are considered
 * defined.
 */
typedef struct ZydisSecretRequest_
{
    const ZyanU8* code;
    ZyanUSize length;
    const ZydisSecretBlock* blocks;
    ZyanUSize block_count;
    ZyanUSize entry;
    ZyanU64 gpr[16][8];
    ZyanU64 flags[6];
    const ZydisSecretLoad* loads;
    ZyanUSize load_count;
} ZydisSecretRequest;

/**
 * The propagated source state immediately BEFORE the instruction at `offset`.
 * Same byte/flag ordering as `ZydisSecretRequest`. `control` is the union of
 * branch labels that statically control the containing block at this fixpoint
 * (0 at a post-dominator join even when values keep secret labels).
 */
typedef struct ZydisSecretState_
{
    ZyanUSize offset;
    ZyanU64 gpr[16][8];
    ZyanU64 flags[6];
    ZyanU64 control;
} ZydisSecretState;

/**
 * Kind of a non-zero label event reported at an instruction offset.
 */
typedef enum ZydisSecretEventKind_
{
    /**
     * A conditional branch (Jcc) condition label.
     */
    ZYDIS_SECRET_BRANCH,
    /**
     * A MOV load whose effective address carries non-zero labels.
     */
    ZYDIS_SECRET_LOAD_ADDRESS,
    /**
     * A MOV store whose effective address carries non-zero labels.
     */
    ZYDIS_SECRET_STORE_ADDRESS
} ZydisSecretEventKind;

/**
 * One non-zero event. `labels` is the union of secret ids relevant to the
 * event (branch condition flags plus block control; address base/index bytes
 * plus block control).
 */
typedef struct ZydisSecretEvent_
{
    ZyanUSize offset;
    ZydisSecretEventKind kind;
    ZyanU64 labels;
} ZydisSecretEvent;

/**
 * Owned analysis result. `states` is sorted by `offset` (one entry per reachable
 * instruction, state before it); `events` is sorted by `(offset, kind)` with
 * equal keys unioned. Free with `ZydisSecretFlowFree`.
 */
typedef struct ZydisSecretReport_
{
    ZydisSecretState* states;
    ZyanUSize state_count;
    ZydisSecretEvent* events;
    ZyanUSize event_count;
    ZyanUSize error_offset;
} ZydisSecretReport;

/* ============================================================================================== */
/* API                                                                                            */
/* ============================================================================================== */

/**
 * Analyzes the secret-flow of the caller-provided block graph without executing
 * any machine code.
 *
 * The analysis decodes every block with Zydis (64-bit mode), validates the graph
 * against the encoded terminators, computes post-dominator control dependencies,
 * and runs a monotone byte/flag label fixed point over data and control sources
 * (loops iterate to stability; merge points take unions; unreachable blocks are
 * never merged in).
 *
 * On success `report` is filled with independently owned arrays. On failure
 * `report` is left empty except for `error_offset` and no partial results are
 * published; the request is never modified.
 *
 * @param   request The analysis request (must be non-null).
 * @param   report  The report to fill (must be non-null; contents are reset).
 *
 * @return  `ZYAN_STATUS_SUCCESS` or one of the `ZYDIS_SECRET_FLOW_STATUS_*`
 *          codes above (or a Zycore status for unexpected allocation failure).
 */
ZYDIS_EXPORT ZyanStatus ZydisSecretFlowAnalyze(const ZydisSecretRequest* request,
    ZydisSecretReport* report);

/**
 * Releases the arrays owned by `report` and resets it to an empty report. Safe to
 * call on a zero-initialized report and safe to call repeatedly on the same
 * report (after the first call the pointers are null). Does nothing if
 * `report` is null.
 */
ZYDIS_EXPORT void ZydisSecretFlowFree(ZydisSecretReport* report);

#ifdef __cplusplus
}
#endif

#endif /* ZYDIS_SECRET_FLOW_H */
