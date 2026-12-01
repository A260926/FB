/* libudis86/entry_select.h
 *
 * Entry-point selection over udis86 direct-control-flow closures.
 *
 * The API takes up to 24 candidate entry offsets into one 64-bit code
 * buffer, recovers the complete direct control-flow closure of every
 * candidate with ud_disassemble(), and selects a maximum-total-weight
 * compatible set that contains every required candidate.  Two roots are
 * compatible when no instructions with different start offsets have
 * overlapping half-open byte intervals; identical start offsets share one
 * instruction.
 *
 * All data returned through struct ud_entry_selection is owned by the
 * result and released with ud_entry_selection_free().  The caller's code
 * buffer and candidate array are only read during the call.
 */
#ifndef LIBUDIS86_ENTRY_SELECT_H
#define LIBUDIS86_ENTRY_SELECT_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One candidate entry.  offset is a byte offset relative to code[0].
 * weight must be positive; required must be 0 or 1. */
struct ud_entry_candidate {
    size_t   offset;
    uint32_t weight;
    int      required;
};

/* Return codes.  Any nonzero return sets *out to NULL and publishes no
 * report. */
enum ud_entry_status {
    UD_ENTRY_OK        = 0,
    UD_ENTRY_UNSAT     = 1, /* a required root is invalid/self-conflicting
                                or two required roots conflict */
    UD_ENTRY_ARGUMENT  = 2, /* bad parameters */
    UD_ENTRY_NOMEM     = 3  /* allocation failure */
};

/* Edge categories.  Only FALLTHROUGH and TAKEN execution edges contribute
 * to reachability / root attribution. */
enum ud_entry_edge_kind {
    UD_EDGE_FALLTHROUGH = 0, /* ordinary sequential successor, including the
                                sequential successor of a conditional branch */
    UD_EDGE_TAKEN       = 1, /* direct branch target (near JMP, Jcc, LOOP*,
                                JCXZ/JECXZ/JRCXZ) */
    UD_EDGE_CALL_REF    = 2, /* near direct CALL target reference; the call
                                itself continues at its return position */
    UD_EDGE_UNRESOLVED  = 3  /* indirect JMP/CALL whose target is not
                                inferred; to is -1 */
};

/* Coarse classification of a decoded instruction for the report.  The
 * `mnemonic` field of struct ud_entry_insn carries the full
 * enum ud_mnemonic_code from udis86/itab.h. */
enum ud_entry_insn_kind {
    UD_INSN_ORDINARY       = 0,
    UD_INSN_DIRECT_JMP     = 1,
    UD_INSN_COND_BRANCH     = 2,
    UD_INSN_DIRECT_CALL     = 3,
    UD_INSN_TERMINAL        = 4, /* RET/RETF/INT3/UD2/HLT */
    UD_INSN_INDIRECT_JMP    = 5,
    UD_INSN_INDIRECT_CALL   = 6
};

/* Per-root outcome. */
enum ud_entry_root_state {
    UD_ROOT_SELECTED               = 0, /* part of the chosen optimal set */
    UD_ROOT_EXCLUDED_CONFLICT     = 1, /* valid closure, lost the
                                          compatibility/weight optimization */
    UD_ROOT_INVALID_FAULT         = 2, /* closure hit a decode/control fault */
    UD_ROOT_INVALID_SELF_OVERLAP = 3  /* instructions inside this root's own
                                          closure overlap with distinct starts */
};

/* Stable fault categories for invalid roots. */
enum ud_entry_fault_kind {
    UD_FAULT_NONE          = 0,
    UD_FAULT_END           = 1, /* a sequential successor reached/passed the
                                    end of the buffer */
    UD_FAULT_TRUNCATED     = 2, /* udis86 ran out of bytes while decoding */
    UD_FAULT_INVALID       = 3, /* illegal / undecodable instruction */
    UD_FAULT_UNSUPPORTED  = 4, /* other control transfer (far JMP/CALL,
                                    INT/INTO/INT1, IRET*, SYSCALL family) */
    UD_FAULT_RANGE         = 5, /* direct internal target outside [0,size) */
    UD_FAULT_SELF_OVERLAP = 6
};

/* One graph edge.  `to` is a byte offset relative to code[0]; it may lie
 * outside [0,size) for a UD_EDGE_CALL_REF, and is -1 for
 * UD_EDGE_UNRESOLVED. */
struct ud_entry_edge {
    size_t  from;
    int64_t to;
    int     kind; /* enum ud_entry_edge_kind */
};

/* One edge of a witness path, in root-to-instruction order. */
struct ud_entry_path_step {
    size_t from;
    size_t to;
    int    kind; /* enum ud_entry_edge_kind */
};

/* A concrete path from a root start to one instruction start.  step_count
 * is the number of edges; step_count == 0 means the target is the root
 * itself and steps is NULL.  Every step matches an edge in the owning
 * root's `edges` array. */
struct ud_entry_path {
    size_t                    step_count;
    struct ud_entry_path_step *steps;
};

/* Witness for an overlap conflict.  For a cross-root exclusion witness,
 * root_a/insn_a belong to the excluded root and root_b/insn_b to a
 * selected root.  For a self-conflicting root, root_a == root_b and the
 * two paths are the two paths inside that one root.  overlap_start/end is
 * the half-open intersection of the two instruction byte intervals. */
struct ud_entry_overlap_witness {
    int                       root_a;
    int                       root_b;
    size_t                    insn_a;
    size_t                    insn_b;
    size_t                    overlap_start;
    size_t                    overlap_end;
    struct ud_entry_path      path_a;
    struct ud_entry_path      path_b;
};

/* One instruction in the union of the selected root closures, sorted by
 * offset in the result array.  root_mask has bit i set when selected root
 * i reaches this start through execution edges (FALLTHROUGH/TAKEN). */
struct ud_entry_insn {
    size_t   offset;
    size_t   length;
    int      mnemonic; /* enum ud_mnemonic_code */
    int      kind;     /* enum ud_entry_insn_kind */
    uint32_t root_mask;
};

/* Full per-candidate report, in the original input order. */
struct ud_entry_root_report {
    size_t                         index;    /* original candidate index */
    size_t                         offset;   /* candidate offset */
    uint32_t                       weight;
    int                            required;
    int                            selected; /* 1 iff bit index in selected_mask */
    int                            state;    /* enum ud_entry_root_state */
    int                            fault;    /* enum ud_entry_fault_kind */
    size_t                         fault_insn;   /* start of faulting insn */
    int64_t                        fault_target;/* bad target/successor, or -1 */
    struct ud_entry_path           fault_path;  /* root -> fault_insn */

    size_t                         closure_count;
    size_t                        *closure_offsets; /* sorted distinct starts */
    size_t                         edge_count;
    struct ud_entry_edge          *edges; /* sorted by (from,to,kind), unique */

    struct ud_entry_overlap_witness *witness; /* owned, may be NULL */
};

/* The complete owned result.  The first three fields are the minimal
 * contract from task_support/entry-api.md.  Mask bit i refers to
 * roots[i], never to offset order. */
struct ud_entry_selection {
    uint32_t                       selected_mask;
    uint64_t                       total_weight;
    size_t                         instruction_count;

    struct ud_entry_insn          *instructions; /* sorted by offset */

    size_t                         edge_count;
    struct ud_entry_edge          *edges; /* union of selected closures,
                                              sorted and de-duplicated */

    size_t                         root_count;
    struct ud_entry_root_report   *roots; /* original input order */
};

/* Select the optimal compatible set.
 *
 * root_count == 0 returns UD_ENTRY_OK with an empty selection; the
 * documented empty call passes code=NULL, size=0 and roots=NULL.
 * Returns UD_ENTRY_ARGUMENT for null out, null code/roots with
 * root_count > 0, size outside [1,65536], root_count > 24, an out-of-range
 * root offset, zero weight or a required value other than 0/1.
 * Returns UD_ENTRY_UNSAT when a required root is invalid/self-conflicting
 * or required roots conflict.  On failure *out is set to NULL and no
 * report is allocated.  The function keeps no global state, so a later
 * call with valid input works after any failure. */
int ud_select_entries64(const uint8_t *code,
                        size_t size,
                        const struct ud_entry_candidate *roots,
                        size_t root_count,
                        struct ud_entry_selection **out);

/* Release a result returned by ud_select_entries64().  NULL is allowed. */
void ud_entry_selection_free(struct ud_entry_selection *result);

#ifdef __cplusplus
}
#endif

#endif /* LIBUDIS86_ENTRY_SELECT_H */
