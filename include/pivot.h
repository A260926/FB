/*
pivot.h

Read-only stack-pivot fragment analysis for diStorm (defensive review).

The analyzer models every byte offset of a supplied code span as a candidate
entry point and explores the finite set of paths reachable through the
instructions required by task_support/pivot-contract.md.  It never executes
the supplied bytes: instructions are decoded with distorm_decompose and only
symbolic register/memory state is propagated.

The initial machine model is fixed for every entry:
  RAX = A+0 (A is the base of an independently controllable buffer),
  RSP = S+0 (S is the base of the normal, opaque stack),
  every other GPR holds distinct opaque register byte origins.
A and S are independent symbolic bases; code addresses are a third, separate
domain.  Each modeled region covers byte offsets -4096..4095.

A pivot_result owns every byte array it returns.  The input code span is only
read during pivot_analyze64 and may be released as soon as the call returns;
all evidence stays valid until pivot_result_free.
*/

#ifndef PIVOT_H
#define PIVOT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Return codes for pivot_analyze64. */
#define PIVOT_OK 0
#define PIVOT_ERR_NULL_POINTER (-1)
#define PIVOT_ERR_LENGTH (-2)
#define PIVOT_ERR_ADDRESS_OVERFLOW (-3)
#define PIVOT_ERR_LIMITS (-4)
#define PIVOT_ERR_MEMORY (-5)

/* Work caps for one entry point.  Both ranges are inclusive and validated. */
typedef struct {
    uint32_t max_instructions; /* 1..32, counted per path, RET included. */
    uint32_t max_states;       /* 1..65536, cumulative states per entry. */
} pivot_limits;

/* Leaf provenance of a single modeled byte. */
typedef enum {
    PIVOT_ORIGIN_INPUT_A = 1,  /* Controllable input byte A[region_offset]. */
    PIVOT_ORIGIN_STACK_S = 2,  /* Opaque normal-stack byte S[region_offset]. */
    PIVOT_ORIGIN_REGISTER = 3, /* Opaque initial GPR byte. */
    PIVOT_ORIGIN_CONSTANT = 4, /* Known constant byte (constant_value). */
    PIVOT_ORIGIN_POINTER = 5,  /* One byte of a modeled A/S affine pointer. */
    PIVOT_ORIGIN_OPAQUE = 6    /* Computed value with no recoverable source. */
} pivot_origin_type;

/* Symbolic region identifiers. */
typedef enum {
    PIVOT_BASE_A = 0,
    PIVOT_BASE_S = 1
} pivot_base;

/*
 * Full trace of one byte value.  The leaf origin describes where the byte
 * ultimately comes from; writers[] lists the instruction offsets that stored
 * this byte to memory, oldest write first.  A NULL/zero writers entry means
 * the byte is still at its initial origin.
 */
typedef struct {
    uint8_t type;                 /* pivot_origin_type. */
    int32_t region_offset;        /* A[d]/S[d] index for INPUT_A/STACK_S. */
    uint8_t register_index;       /* 0..15 for REGISTER. */
    uint8_t register_byte;        /* 0..7 lane for REGISTER. */
    uint8_t constant_value;       /* 0..255 for CONSTANT. */
    uint8_t pointer_base;         /* pivot_base for POINTER. */
    int64_t pointer_offset;       /* Affine offset for POINTER. */
    uint16_t writer_count;
    const uint32_t *writers;      /* Storing instruction offsets. */
} pivot_byte_origin;

/* Why a terminal path stopped. */
typedef enum {
    PIVOT_STOP_RET = 1,                  /* Near RET executed (return path). */
    PIVOT_STOP_UNSUPPORTED = 2,          /* Instruction/form not in the model. */
    PIVOT_STOP_UNRESOLVED_CALL = 3,      /* CALL/far CALL. */
    PIVOT_STOP_UNRESOLVED_INDIRECT = 4,  /* Indirect JMP/CALL. */
    PIVOT_STOP_UNRESOLVED_SYSTEM = 5,    /* SYSCALL/INT/HLT/privileged/RETF. */
    PIVOT_STOP_UNDECODABLE = 6,          /* distorm rejected the bytes. */
    PIVOT_STOP_OUT_OF_BOUNDS = 7,        /* Sequential flow left the span. */
    PIVOT_STOP_EXTERNAL_TARGET = 8,      /* Relative branch left the span. */
    PIVOT_STOP_BAD_ADDRESS = 9,          /* Dereference outside A/S region or
                                             through a non-affine address. */
    PIVOT_STOP_OFFSET_OVERFLOW = 10,     /* Checked signed affine overflow. */
    PIVOT_STOP_LIMIT_INSTRUCTIONS = 11,  /* Per-path instruction cap reached. */
    PIVOT_STOP_LIMIT_STATES = 12         /* Per-entry state budget reached. */
} pivot_stop_reason;

typedef enum {
    PIVOT_CHOICE_TAKEN = 1,
    PIVOT_CHOICE_FALLTHROUGH = 2
} pivot_choice;

/* One recorded conditional-branch decision on a path. */
typedef struct {
    uint32_t instruction_offset;
    uint8_t choice; /* pivot_choice. */
} pivot_branch;

/* Pivot classification of a RET, derived from the RSP read by the RET. */
typedef enum {
    PIVOT_PIVOT_NONE = 0, /* Not a RET path. */
    PIVOT_PIVOT_A = 1,    /* RSP before RET is A+d: stack migrated. */
    PIVOT_PIVOT_S = 2     /* RSP before RET is S+d: ordinary stack path. */
} pivot_pivot_kind;

/* Classification of the eight RET target bytes. */
typedef enum {
    PIVOT_CLASS_NONE = 0,
    /* Every byte is an InputA origin and the eight region offsets differ. */
    PIVOT_CLASS_CONTROLLED = 1,
    /* Every byte is a constant. */
    PIVOT_CLASS_FIXED = 2,
    /* Only constants/InputA bytes, at least one InputA, not controlled. */
    PIVOT_CLASS_CONSTRAINED = 3,
    /* At least one opaque origin (stack, register, pointer, computed). */
    PIVOT_CLASS_UNKNOWN = 4
} pivot_target_class;

/*
 * One terminal path.  All arrays are owned by the enclosing pivot_result and
 * stay valid until that result is freed.  The RET-specific fields are only
 * meaningful when is_return is nonzero.
 */
typedef struct {
    uint32_t entry_offset;
    uint32_t stop_offset;
    uint8_t stop_reason;       /* pivot_stop_reason. */
    uint16_t instruction_count;
    const uint32_t *instruction_offsets;
    uint16_t branch_count;
    const pivot_branch *branches;

    /* Work accounting snapshot for this entry when the path terminated. */
    uint32_t states_used;
    uint32_t states_remaining;
    uint32_t instructions_remaining;

    uint8_t is_return;
    uint8_t pivot_kind;             /* pivot_pivot_kind. */
    uint8_t target_classification;  /* pivot_target_class. */
    uint32_t ret_offset;
    uint16_t ret_imm16;             /* Zero when plain RET. */

    /* RSP immediately before/after the RET, as affine A/S values. */
    uint8_t rsp_before_base;        /* pivot_base. */
    int64_t rsp_before_offset;
    uint8_t rsp_after_base;         /* pivot_base. */
    int64_t rsp_after_offset;
    uint8_t rsp_after_valid;        /* Zero if the post-RET advance overflowed. */

    pivot_byte_origin target[8];    /* Little-endian RET target bytes. */
} pivot_path;

/* Analysis report.  Owns all referenced storage; free with pivot_result_free. */
typedef struct {
    size_t path_count;
    const pivot_path *paths;
    void *internal; /* Arena storage, do not touch. */
} pivot_result;

/*
 * Analyze a read-only code span.
 *
 * code/code_len: contiguous bytes, never executed and only read here.
 * virtual_base: virtual address of code[0]; used only to decode relative
 *   branches.  Rejected (PIVOT_ERR_ADDRESS_OVERFLOW) if virtual_base+code_len
 *   wraps uint64_t; code_len must not exceed INT_MAX.
 * limits: pivot_limits with both members in their documented ranges.
 * out: receives a heap-allocated pivot_result on PIVOT_OK.
 *
 * Every offset 0..code_len-1 is explored independently as an entry; the
 * returned paths are sorted by entry offset and then by the visited
 * instruction-offset sequence (taken before fallthrough on ties).
 */
int pivot_analyze64(const uint8_t *code, size_t code_len,
                    uint64_t virtual_base, const pivot_limits *limits,
                    pivot_result **out);

/* Release a result and all arrays it owns.  NULL is accepted. */
void pivot_result_free(pivot_result *result);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* PIVOT_H */
