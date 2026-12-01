/*
vcall.h

Offline virtual-call provenance resolution for a constrained, benign subset
of x86-64 Itanium C++ firmware fragments.

This interface is deliberately independent of diStorm's decoding structures.
All addresses, sizes and object offsets are unsigned 64 bit values.  The
implementation only reads caller supplied immutable byte buffers; it never
executes them, never maps objects and never consults symbols or RTTI type
hierarchies.

Object model
------------
The analysed object is an abstract byte region O[0, object_size).  It has no
host address.  Every analysis entry starts with RDI = O (an object offset of
zero), all other general purpose registers unknown and every object byte
unknown.  Values reported as "this" and as vptr field offsets are offsets
inside O, not host pointers.

Report model
------------
A successful call returns a self contained report.  It remains valid after
the input arrays and byte buffers have been released; release it with
distorm_vcalls_free().  Every explored execution path terminates with one
record holding its status, diagnostic, termination PC and the full instruction
and branch path.  A path that reached a declared vtable slot also carries call
evidence (has_call != 0), including a dispatch that failed later during this
adjustment; such a record keeps its slot/vptr evidence but its status is not
DISTORM_VCALL_RESOLVED.  Only a record with status DISTORM_VCALL_RESOLVED
names a final implementation.  Records are sorted by entry address, then by
the lexicographic instruction/branch path, then by indirect call PC.  The
report also echoes the canonical, address-sorted span and table lists so a
consumer can interpret table indices without the input arrays.

Byte sources
------------
Every byte the resolver used from an input span is reported as a span id plus
an offset in that span and a length, together with the absolute address.
 */

#ifndef VCALL_H
#define VCALL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Input span kinds. */
#define DISTORM_VCALL_SPAN_CODE   1u
#define DISTORM_VCALL_SPAN_RODATA 2u

#define DISTORM_VCALL_NO_TABLE 0xffffffffu

typedef struct {
	uint32_t id;         /* unique span id, echoed in sources */
	uint32_t kind;       /* DISTORM_VCALL_SPAN_CODE or _RODATA */
	const uint8_t *bytes;
	uint64_t va;
	uint64_t size;
} distorm_vcall_span;

typedef struct {
	uint64_t entry;      /* first byte of the function */
	uint64_t end;        /* one past the last byte; entry < end */
} distorm_vcall_range;

typedef struct {
	uint64_t address_point;      /* address of slot 0, 8 byte aligned */
	uint32_t slot_count;         /* number of function pointer slots, > 0 */
	uint32_t vcall_prefix_count; /* vcall offset slots before AP-16 */
} distorm_vcall_table;

typedef struct {
	/* Null when the corresponding count is zero. */
	const distorm_vcall_span *spans;
	uint32_t span_count;

	const distorm_vcall_range *functions;
	uint32_t function_count;

	const distorm_vcall_table *vtables;
	uint32_t vtable_count;

	const uint64_t *thunk_entries;
	uint32_t thunk_count;

	const uint64_t *entries;
	uint32_t entry_count;

	uint64_t object_size;   /* > 0 */
	uint64_t step_limit;    /* > 0, includes boundary pre-decoding */
	uint64_t state_limit;   /* > 0, initial plus forked states */
	uint64_t call_limit;    /* > 0, maximum active direct call depth */
	uint64_t thunk_limit;   /* > 0, thunks traversed by one dispatch */
} distorm_vcall_input;

/* A half open byte range inside one input span. */
typedef struct {
	uint32_t span_id;
	uint32_t length;     /* number of bytes, at most 8 for values read here */
	uint64_t offset;     /* offset inside the span */
	uint64_t address;    /* span.va + offset */
} distorm_vcall_source;

/*
 * The span and table declarations are echoed back in canonical order so a
 * consumer can map indices (notably distorm_vcall_vptr.table_index) without
 * keeping the input arrays alive.  Spans are sorted by virtual address;
 * tables by address point.  Inputs with duplicate or overlapping entries are
 * rejected, so the ordering is unambiguous.
 */
typedef struct {
	uint32_t id;
	uint32_t kind;
	uint64_t va;
	uint64_t size;
} distorm_vcall_span_info;

typedef struct {
	uint64_t address_point;
	uint32_t slot_count;
	uint32_t vcall_prefix_count;
} distorm_vcall_table_info;

typedef enum {
	DISTORM_VCALL_RESOLVED = 0,
	DISTORM_VCALL_UNRESOLVED = 1,
	DISTORM_VCALL_MALFORMED = 2,
	DISTORM_VCALL_UNSUPPORTED = 3,
	DISTORM_VCALL_BUDGET = 4
} distorm_vcall_status;

typedef enum {
	DISTORM_VCALL_DIAG_NONE = 0,
	DISTORM_VCALL_DIAG_NO_VCALL = 1,
	DISTORM_VCALL_DIAG_UNKNOWN_INDIRECT = 2,
	DISTORM_VCALL_DIAG_OUTSIDE_FUNCTION = 3,
	DISTORM_VCALL_DIAG_MID_INSTRUCTION = 4,
	DISTORM_VCALL_DIAG_BAD_FUNCTION = 5,
	DISTORM_VCALL_DIAG_UNSUPPORTED_INSN = 6,
	DISTORM_VCALL_DIAG_UNSUPPORTED_FLOW = 7,
	DISTORM_VCALL_DIAG_OBJECT_BOUNDS = 8,
	DISTORM_VCALL_DIAG_THIS_MISMATCH = 9,
	DISTORM_VCALL_DIAG_VTABLE_DATA = 10,
	DISTORM_VCALL_DIAG_OFFSET_TO_TOP = 11,
	DISTORM_VCALL_DIAG_BAD_SLOT = 12,
	DISTORM_VCALL_DIAG_BAD_TARGET = 13,
	DISTORM_VCALL_DIAG_BAD_SOURCE = 14,
	DISTORM_VCALL_DIAG_THUNK_FORM = 15,
	DISTORM_VCALL_DIAG_THUNK_LOOP = 16,
	DISTORM_VCALL_DIAG_THUNK_THIS = 17,
	DISTORM_VCALL_DIAG_BUDGET_STEPS = 18,
	DISTORM_VCALL_DIAG_BUDGET_STATES = 19,
	DISTORM_VCALL_DIAG_BUDGET_CALLS = 20,
	DISTORM_VCALL_DIAG_BUDGET_THUNKS = 21,
	DISTORM_VCALL_DIAG_READ_ONLY_WRITE = 22
} distorm_vcall_diagnostic;

/* Branch choice recorded with each executed instruction. */
typedef enum {
	DISTORM_VCALL_BRANCH_NONE = 0,          /* straight line instruction */
	DISTORM_VCALL_BRANCH_FALLTHROUGH = 1,   /* conditional branch not taken */
	DISTORM_VCALL_BRANCH_TAKEN = 2,         /* conditional branch taken */
	DISTORM_VCALL_BRANCH_UNCONDITIONAL = 3, /* intra-function direct JMP */
	DISTORM_VCALL_BRANCH_CALL = 4,          /* direct CALL into a function */
	DISTORM_VCALL_BRANCH_RETURN = 5,        /* matching RET */
	DISTORM_VCALL_BRANCH_TAIL = 6,          /* direct JMP to another entry */
	DISTORM_VCALL_BRANCH_DISPATCH = 7       /* terminating virtual CALL/JMP */
} distorm_vcall_branch;

typedef struct {
	uint64_t pc;
	uint32_t branch;    /* distorm_vcall_branch */
	uint32_t reserved;  /* zero */
} distorm_vcall_path_step;

/* One active direct call frame at the moment of the indirect transfer. */
typedef struct {
	uint64_t call_pc;
	uint64_t callee_entry;
	uint64_t return_pc;
} distorm_vcall_frame;

/* Provenance of one vptr value. */
typedef struct {
	uint64_t object_offset; /* object field offset k that held the vptr */
	uint64_t write_pc;      /* last write that established this field value */
	uint64_t read_pc;       /* load that read the vptr out of the object */
	uint64_t value;         /* address point value held in that field */
	uint32_t table_index;   /* canonical table index (sorted by address
	                         * point), or DISTORM_VCALL_NO_TABLE */
	uint32_t declared;      /* non zero when value matched a declared table */
} distorm_vcall_vptr;

typedef struct {
	int64_t offset_to_top;                    /* signed AP-16 value */
	uint64_t rtti;                            /* opaque AP-8 value */
	distorm_vcall_source offset_to_top_source;
	distorm_vcall_source rtti_source;
} distorm_vcall_header;

typedef struct {
	uint64_t address;   /* AP + 8*index */
	uint64_t value;     /* 8 byte slot contents */
	uint32_t index;
	uint32_t reserved;
	distorm_vcall_source source;
} distorm_vcall_slot;

/*
 * One adjustment performed by a thunk.  Static adjustments have dynamic == 0
 * and no load information.  Virtual adjustments (vcall offset read from the
 * table prefix) have dynamic != 0 and describe both the sub-object vptr read
 * (vptr object_offset/read_pc/value and vptr_read_pc) and the signed vcall
 * offset load (load_pc/load_address/load_source/adjust).
 */
typedef struct {
	uint64_t thunk_entry;
	uint64_t adjust_pc;    /* PC of the ADD/SUB/LEA that changed RDI */
	int64_t adjust;        /* signed amount added to this */
	uint64_t load_pc;      /* PC of the vcall offset load, 0 if static */
	uint64_t load_address; /* absolute address read, 0 if static */
	uint64_t vptr_read_pc; /* PC of MOV scratch,[RDI], 0 if static */
	distorm_vcall_vptr vptr;
	distorm_vcall_header header; /* secondary table header, if has_header */
	distorm_vcall_source load_source;
	uint32_t dynamic;
	uint32_t has_header;
} distorm_vcall_thunk_step;

typedef struct {
	uint64_t call_pc;      /* indirect CALL or JMP PC */
	uint32_t is_jump;      /* 0 CALL, 1 JMP */
	uint32_t reserved0;

	distorm_vcall_vptr vptr;
	distorm_vcall_header header;
	distorm_vcall_slot slot;

	uint64_t slot_entry;   /* declared function entry stored in the slot */
	uint64_t final_target; /* implementation after all thunk adjustments */
	uint64_t this_before;  /* object offset at the transfer */
	uint64_t this_after;   /* object offset after all adjustments */

	uint32_t thunk_count;        /* number of adjustment steps below */
	uint32_t thunk_level_count;  /* number of thunk entries traversed */
	distorm_vcall_thunk_step *thunks;
	uint64_t *thunk_levels;

	/*
	 * Active direct call frames at the indirect transfer, outermost first.
	 * Populated only when has_call is set on the record, and also when the
	 * dispatch fails after slot resolution (the chain is preserved).
	 */
	uint32_t frame_count;
	uint32_t reserved1;
	distorm_vcall_frame *frames;
} distorm_vcall_call;

/*
 * One record per execution path.  A resolved virtual dispatch has
 * status == DISTORM_VCALL_RESOLVED and has_call != 0.  A dispatch that fails
 * after the slot was found still has has_call != 0 (so its evidence is
 * available) with a non-resolved status.  A path that ends without any vtable
 * slot has has_call == 0 and all call fields zero.
 */
typedef struct {
	uint32_t status;       /* distorm_vcall_status */
	uint32_t diagnostic;   /* distorm_vcall_diagnostic */
	uint64_t entry;        /* analysis entry this record belongs to */
	uint64_t termination_pc;
	uint32_t has_call;     /* non zero when call is populated */
	uint32_t path_count;
	distorm_vcall_path_step *path;
	distorm_vcall_call call;
} distorm_vcall_record;

typedef struct {
	uint32_t record_count;
	uint32_t span_count;
	uint64_t steps_used;    /* pre-decoding plus interpreted instructions */
	uint64_t states_used;   /* initial plus forked states */
	uint64_t thunks_used;   /* thunk levels interpreted */
	uint32_t peak_call_depth;
	uint32_t table_count;
	distorm_vcall_record *records;
	distorm_vcall_span_info *spans;
	distorm_vcall_table_info *tables;
} distorm_vcall_report;

/*
 * Canonical identifiers: distorm_vcall_vptr.table_index and the internal table
 * identity are ranks in the declared table set sorted by address_point (ties
 * are rejected).  Sorting the input arrays therefore never changes a report.
 */

/*
 * Resolve virtual dispatches for every declared entry.
 *
 * Returns 1 and stores a newly allocated report in *report on success.
 * Returns 0 on invalid input (including zero limits, duplicate or overlapping
 * declarations, malformed table declarations) or allocation failure; *report
 * is set to NULL in that case.
 *
 * The function is reentrant and keeps no global state.  Input arrays may be
 * freed or modified as soon as the call returns.
 */
int distorm_resolve_vcalls64(const distorm_vcall_input *input,
                             distorm_vcall_report **report);

/* Release a report returned by distorm_resolve_vcalls64().  NULL is a no-op. */
void distorm_vcalls_free(distorm_vcall_report *report);

#ifdef __cplusplus
}
#endif

#endif /* VCALL_H */
