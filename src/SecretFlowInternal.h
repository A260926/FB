/***************************************************************************************************

  Zydis Secret Flow Analysis - internal shared definitions

  This header is private to the SecretFlow implementation split between
  src/SecretControl.c (decoding, graph validation, post-dominator control
  dependencies) and src/SecretFlow.c (request validation entry, byte/flag
  transfer semantics, monotone fixed point and report assembly).

***************************************************************************************************/

#ifndef ZYDIS_SECRET_FLOW_INTERNAL_H
#define ZYDIS_SECRET_FLOW_INTERNAL_H

#include <Zydis/SecretFlow.h>

/* Number of architectural GPR slots exposed by the public ABI. */
#define SF_GPR_SLOTS 16
/* Bytes per 64-bit GPR lane array. */
#define SF_BYTE_LANES 8
/* Tracked flags in the public order CF, PF, AF, ZF, SF, OF. */
#define SF_FLAG_COUNT 6

enum
{
    SF_FLAG_CF = 0,
    SF_FLAG_PF = 1,
    SF_FLAG_AF = 2,
    SF_FLAG_ZF = 3,
    SF_FLAG_SF = 4,
    SF_FLAG_OF = 5
};

/* Block terminator classification derived from the decoded last instruction. */
enum
{
    SF_TERM_OTHER = 0, /* last instruction has one sequential successor */
    SF_TERM_JMP   = 1, /* direct JMP, one target successor */
    SF_TERM_JCC   = 2, /* conditional Jcc, target + fallthrough successors */
    SF_TERM_RET   = 3  /* RET, no block successors (virtual exit only) */
};

/* Per-instruction decoded record (operand arrays are owned by the analysis). */
typedef struct SFInstr_
{
    ZyanUSize offset;
    ZyanU8 length;
    ZydisMnemonic mnemonic;
    ZydisDecodedInstruction dec;
    ZydisDecodedOperand ops[ZYDIS_MAX_OPERAND_COUNT];
} SFInstr;

/* One caller-provided block plus its decoded instructions and canonical edges. */
typedef struct SFBlock_
{
    ZyanUSize begin;
    ZyanUSize end;
    ZyanUSize provided_count;
    const ZyanUSize* provided_succ;

    ZyanUSize instr_count;
    SFInstr* instrs;

    ZyanU8 term_kind;
    ZyanUSize term_offset;
    ZyanUSize edge_count;
    ZyanUSize edges[2];
} SFBlock;

/* Validated caller load annotation with its decoded load width. */
typedef struct SFLoadMark_
{
    ZyanUSize offset;
    ZyanU8 width;
    ZyanU64 labels[SF_BYTE_LANES];
} SFLoadMark;

/* Mutable analysis context. */
typedef struct SFAnalysis_
{
    const ZydisSecretRequest* req;
    ZydisDecoder decoder;

    SFBlock* blocks;
    ZyanUSize block_count;
    ZyanUSize entry;

    /* Reachability from the request entry over canonical edges. */
    ZyanBool* reachable;
    ZyanUSize* reach_order; /* reachable block ids, ascending by block begin */
    ZyanUSize reach_count;

    /*
     * Control-dependence children: cd_children[b] lists the reachable blocks
     * whose control labels include the branch label of Jcc block b.
     */
    ZyanUSize* cd_count;
    ZyanUSize** cd_children;

    /* Validated load annotations (one per request load entry). */
    SFLoadMark* load_marks;
    ZyanUSize load_mark_count;

    /* Failure location/status filled by the prepare phase. */
    ZyanStatus status;
    ZyanUSize error_offset;
} SFAnalysis;

/* Byte/flag label state at a block boundary or instruction boundary. */
typedef struct SFState_
{
    ZyanU64 gpr[SF_GPR_SLOTS][SF_BYTE_LANES];
    ZyanU64 flg[SF_FLAG_COUNT];
    /* Bit i set when tracked flag i is architecturally undefined here. */
    ZyanU8 undef;
} SFState;

/* Event accumulation vector used by the transfer pass. */
typedef struct SFEventVec_
{
    ZydisSecretEvent* items;
    ZyanUSize count;
    ZyanUSize cap;
} SFEventVec;

/* --- SecretControl.c ------------------------------------------------------ */

/*
 * Validates the request shape, decodes every block, checks instruction support
 * and operand forms, derives and cross-checks canonical CFG edges, verifies
 * reachability/exit requirements, computes post-dominator control dependencies
 * and validates the load annotation table. On failure sets a->status and
 * a->error_offset and returns that status.
 */
ZyanStatus sf_prepare(SFAnalysis* a);

/* Releases all internal allocations of an analysis context (not the context). */
void sf_analysis_destroy(SFAnalysis* a);

/*
 * Normalizes a decoded GPR register to the public slot order (RAX=0..R15=15),
 * the byte offset of the accessed lane inside the 8-byte register and the
 * access width in bytes. Returns ZYAN_TRUE for the supported GPR aliases.
 */
ZyanBool sf_reg_layout(ZydisRegister reg, int* slot, int* byte_off, int* width);

/* CPU flag bit (ZYDIS_CPUFLAG_*) corresponding to tracked flag index, or 0. */
ZyanU32 sf_flag_cpu_mask(int flag_index);

/* Maps a single Zydis CPU flag bit to tracked index 0..5, or -1. */
int sf_flag_index_of_bit(ZyanU32 cpu_bit);

/* Conditional mnemonic classifiers (supported condition set only). */
ZyanBool sf_is_jcc_mnemonic(ZydisMnemonic m);
ZyanBool sf_is_cmov_mnemonic(ZydisMnemonic m);
ZyanBool sf_is_setcc_mnemonic(ZydisMnemonic m);

/* Returns the index of the block whose half-open range contains `offset`, -1. */
ZyanI64 sf_find_block(const SFAnalysis* a, ZyanUSize offset);

/* Appends an event to a vector, growing as needed. */
ZyanStatus sf_event_push(SFEventVec* v, ZyanUSize offset, ZydisSecretEventKind kind,
    ZyanU64 labels);

/* Records the failure status/location on an analysis context and returns it. */
ZyanStatus sf_fail(SFAnalysis* a, ZyanStatus status, ZyanUSize offset);

/* --- SecretFlow.c --------------------------------------------------------- */

/*
 * Runs the joint data/control monotone fixed point and builds the owned report
 * arrays. On failure sets a->status/a->error_offset and returns the status;
 * `report` stays empty.
 */
ZyanStatus sf_run_analysis(SFAnalysis* a, ZydisSecretReport* report);

#endif /* ZYDIS_SECRET_FLOW_INTERNAL_H */
