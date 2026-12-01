/*
vcall_internal.h

Internal data model shared by the vcall_*.c translation units.  Nothing in
here is part of the public ABI.
*/

#ifndef VCALL_INTERNAL_H
#define VCALL_INTERNAL_H

#include <stdint.h>
#include <stddef.h>

#include "../include/vcall.h"
#include "../include/distorm.h"
#include "../include/mnemonics.h"

#ifdef SUPPORT_64BIT_OFFSET
_DecodeResult distorm_decompose64(_CodeInfo *ci, _DInst result[],
                                  unsigned int maxInstructions,
                                  unsigned int *usedInstructionsCount);
#define vc_decompose distorm_decompose64
#else
_DecodeResult distorm_decompose32(_CodeInfo *ci, _DInst result[],
                                  unsigned int maxInstructions,
                                  unsigned int *usedInstructionsCount);
#define vc_decompose distorm_decompose32
#endif

#define VC_MAX_GPR 16
#define VC_NO_TABLE 0xffffffffu

/* Span copied out of the caller's input, sorted by va. */
typedef struct {
	uint64_t va;
	uint64_t size;
	uint32_t id;
	uint32_t kind;
	const uint8_t *bytes;
} VCSpan;

/* Pre-decoded function, sorted by entry. */
typedef struct {
	uint64_t entry;
	uint64_t end;
	_DInst *insn;
	uint64_t *addr;
	uint32_t count;
	/* 0 = usable, 1 = malformed declaration/bytes, 2 = pre-decode budget. */
	uint8_t state;
} VCFunc;

/* Declared vtable descriptor, sorted by address point. */
typedef struct {
	uint64_t ap;
	uint32_t slots;
	uint32_t prefix;
} VCTable;

/* Register value classifications. */
#define VC_K_UNKNOWN 0
#define VC_K_OBJ     1 /* value is an offset inside the abstract object */
#define VC_K_CONST   2 /* value is an absolute address / address point */
#define VC_K_SLOT    3 /* value is a function pointer read from a slot */

typedef struct {
	uint8_t kind;
	uint8_t has_prov;   /* CONST carries object-derived vptr provenance */
	uint8_t has_slot;   /* SLOT carries slot provenance */
	uint8_t pad;
	uint64_t value;     /* OBJ offset, CONST address, or function target */

	/* vptr provenance (CONST with has_prov, or the base of a SLOT). */
	uint32_t table;
	uint32_t declared;
	uint64_t field_off;
	uint64_t write_pc;
	uint64_t read_pc;
	uint64_t ap;        /* address point the provenance was established from */

	/* SLOT provenance. */
	uint32_t slot_table;
	uint32_t slot_index;
	uint64_t slot_value;
	uint64_t slot_read_pc;
	distorm_vcall_source slot_source;
	distorm_vcall_vptr slot_vptr;
} VCReg;

/* Known 8 byte object field holding a declared address point. */
typedef struct {
	uint64_t off;
	uint64_t value;
	uint64_t write_pc;
	uint32_t table;   /* 1 based canonical table identity, 0 = no identity */
} VCField;

/* Internal call frame. */
typedef struct {
	uint64_t call_pc;
	uint64_t callee_entry;
	uint64_t return_pc;
	uint32_t caller_func;
	uint32_t pad;
} VCFrame;

typedef struct VCState {
	VCReg reg[VC_MAX_GPR];
	VCField *fields;
	uint32_t nfields;
	uint32_t capfields;
	VCFrame *frames;
	uint32_t nframes;
	uint32_t capframes;
	distorm_vcall_path_step *path;
	uint32_t npath;
	uint32_t cappath;
	uint64_t entry;
	uint64_t pc;
} VCState;

typedef struct {
	VCSpan *spans;
	uint32_t nspans;
	uint32_t *code_spans;   /* indices into spans, sorted by va */
	uint32_t ncode_spans;
	uint32_t *ro_spans;
	uint32_t nro_spans;
	VCFunc *funcs;
	uint32_t nfuncs;
	VCTable *tables;
	uint32_t ntables;
	uint64_t *thunks;
	uint32_t nthunks;
	uint64_t *entries;
	uint32_t nentries;

	uint64_t object_size;
	uint64_t step_limit;
	uint64_t state_limit;
	uint64_t call_limit;
	uint64_t thunk_limit;

	uint64_t steps_used;
	uint64_t states_used;
	uint64_t thunks_used;
	uint32_t peak_depth;

	distorm_vcall_record *records;
	uint32_t nrecords;
	uint32_t caprecords;

	VCState **queue;
	uint32_t qhead;
	uint32_t qtail;
	uint32_t qcap;

	int oom;
} VCEngine;

/* ---- vcall_support.c ---- */

int vc_add_u64(uint64_t a, uint64_t b, uint64_t *out);
int vc_add_s64(uint64_t a, int64_t b, uint64_t *out);
/* a + b (is_sub == 0) or a - b (is_sub != 0), avoiding signed overflow. */
int vc_addsub_s64(uint64_t a, int64_t b, int is_sub, uint64_t *out);
int vc_mul_u64(uint64_t a, uint64_t b, uint64_t *out);

/* Locate a span covering [addr, addr+len) entirely.  Returns 1 on success and
 * fills span index / offset.  kind is a DISTORM_VCALL_SPAN_* value. */
int vc_find_span(VCEngine *e, uint64_t addr, uint64_t len, uint32_t kind,
                 uint32_t *span_index, uint64_t *offset);

/* Read len (1..8) little endian bytes from read-only data.  Returns 1 and
 * fills *value / *src on success. */
int vc_read_ro(VCEngine *e, uint64_t addr, uint32_t len, uint64_t *value,
               distorm_vcall_source *src, uint32_t *diag);

int vc_find_func_entry(VCEngine *e, uint64_t addr, uint32_t *index);
int vc_find_func_addr(VCEngine *e, uint64_t addr, uint32_t *index);
int vc_find_table(VCEngine *e, uint64_t ap, uint32_t *index);
int vc_is_thunk(VCEngine *e, uint64_t entry);
int vc_find_insn(const VCFunc *f, uint64_t pc, uint32_t *index);

/* Decode a function on first use.  Returns its state: 0 usable, 1 malformed,
 * 2 pre-decode step budget exhausted. */
int vc_ensure_func(VCEngine *e, uint32_t index);

/* Consume one interpretation step from step_limit.  Returns 0 at exhaustion. */
int vc_step_charge(VCEngine *e);

VCState *vc_state_new(VCEngine *e, uint64_t entry);
void vc_state_free(VCState *st);
VCState *vc_state_clone(VCEngine *e, const VCState *st);
int vc_path_push(VCEngine *e, VCState *st, uint64_t pc, uint32_t branch);

int vc_field_lookup(const VCState *st, uint64_t off, const VCField **out);
void vc_field_clobber(VCState *st, uint64_t off, uint64_t width);
/* table_plus1 is the declared table index plus one, 0 for "no table". */
void vc_field_establish(VCEngine *e, VCState *st, uint64_t off, uint64_t value,
                        uint64_t write_pc, uint32_t table_plus1);

int vc_emit_record(VCEngine *e, VCState *st, uint32_t status, uint32_t diag,
                   uint64_t term_pc, const distorm_vcall_path_step *extra,
                   distorm_vcall_call *call /* moved, may be NULL */);
void vc_call_release(distorm_vcall_call *call);
void vc_vptr_export(const VCReg *r, distorm_vcall_vptr *out);

/* ---- vcall_thunk.c ---- */

/*
 * Interpret the adjustment chain starting at slot_entry with the current this
 * offset.  Fills call->final_target, call->this_after, call->thunks,
 * call->thunk_levels.  Returns a distorm_vcall_status value.
 */
int vc_thunk_chain(VCEngine *e, const VCState *st, uint64_t slot_entry,
                   uint64_t this_off, distorm_vcall_call *call,
                   uint32_t *diag, uint64_t *term_pc);

/* ---- vcall_exec.c ---- */

int vc_run(VCEngine *e);

#endif /* VCALL_INTERNAL_H */
