/*
vcall_thunk.c

Itanium this-adjustment thunk interpretation for the vcall resolver.

Only entries explicitly declared as thunks reach this code; any other slot
target is taken as the final implementation.  A thunk chain is interpreted
strictly: unsupported shapes report unsupported, out-of-object adjustments
report unresolved, and a repeated thunk entry is malformed.

Supported per-thunk forms:
  NOP
  ADD RDI, imm / SUB RDI, imm          (64 bit, immediate)
  LEA RDI, [RDI + disp]                (64 bit)
  MOV r64, [RDI + disp]                (sub-object vptr; r in RAX/RCX/RDX)
  MOV r64, [r64 - 8*n]                 (vcall offset from declared prefix)
  ADD RDI, r64                         (r64 holds a loaded vcall offset)
  ADD RDI, [r64 - 8*n]                 (combined vcall offset read and add)
  JMP rel32                            (next thunk, else final implementation)

The vptr loaded by MOV r64,[RDI+disp] is read from the abstract object, so its
value comes from the resolver's object-field tracker, never from host memory.
The vcall offset is read from read-only span bytes and keeps its provenance.
*/

#include "vcall_internal.h"

#include <stdlib.h>
#include <string.h>

static int thunk_step_append(VCEngine *e, distorm_vcall_call *call,
                             const distorm_vcall_thunk_step *step)
{
	distorm_vcall_thunk_step *np = (distorm_vcall_thunk_step *)realloc(
		call->thunks, sizeof(*np) * (call->thunk_count + 1));
	if (!np) {
		e->oom = 1;
		return 0;
	}
	call->thunks = np;
	call->thunks[call->thunk_count++] = *step;
	return 1;
}

static int thunk_level_append(VCEngine *e, distorm_vcall_call *call, uint64_t entry)
{
	uint64_t *np = (uint64_t *)realloc(call->thunk_levels,
	                                   sizeof(*np) * (call->thunk_level_count + 1));
	if (!np) {
		e->oom = 1;
		return 0;
	}
	call->thunk_levels = np;
	call->thunk_levels[call->thunk_level_count++] = entry;
	return 1;
}

static int is_scratch(uint8_t reg)
{
	return reg == R_RAX || reg == R_RCX || reg == R_RDX;
}

/*
 * Read the secondary table header at the address point the scratch register
 * holds.  Returns 1 and fills h on success.
 */
static int thunk_header(VCEngine *e, uint64_t ap, int64_t expect_ott,
                        distorm_vcall_header *h, uint32_t *diag)
{
	uint64_t at, rt;
	if (ap < 16) {
		*diag = DISTORM_VCALL_DIAG_VTABLE_DATA;
		return 0;
	}
	if (!vc_read_ro(e, ap - 16, 8, &at, &h->offset_to_top_source, diag)) return 0;
	if (!vc_read_ro(e, ap - 8, 8, &rt, &h->rtti_source, diag)) return 0;
	h->offset_to_top = (int64_t)at;
	h->rtti = rt;
	/* A completed object's secondary table must agree with its vptr offset. */
	if (expect_ott != h->offset_to_top) {
		*diag = DISTORM_VCALL_DIAG_OFFSET_TO_TOP;
		return 0;
	}
	return 1;
}

/*
 * A scratch register's abstract contents while interpreting a thunk.
 * kind 0: vptr read from the object (provenance in vptr)
 * kind 1: signed vcall offset read from read-only data
 */
typedef struct {
	uint8_t reg;
	uint8_t kind;
	distorm_vcall_vptr vptr;
	int64_t offset;
	uint64_t load_pc;
	uint64_t load_address;
	distorm_vcall_source load_source;
} Scratch;

static void scratch_clear(Scratch *s)
{
	memset(s, 0, sizeof(*s));
	s->reg = R_NONE;
	s->load_source.span_id = UINT32_MAX;
}

/* Map a thunk diagnostic to the public status class. */
static int status_for_diag(uint32_t diag)
{
	switch (diag) {
	case DISTORM_VCALL_DIAG_THUNK_THIS:
	case DISTORM_VCALL_DIAG_BAD_SOURCE:
	case DISTORM_VCALL_DIAG_OBJECT_BOUNDS:
	case DISTORM_VCALL_DIAG_UNKNOWN_INDIRECT:
		return DISTORM_VCALL_UNRESOLVED;
	case DISTORM_VCALL_DIAG_THUNK_LOOP:
	case DISTORM_VCALL_DIAG_BAD_TARGET:
	case DISTORM_VCALL_DIAG_BAD_SLOT:
	case DISTORM_VCALL_DIAG_VTABLE_DATA:
	case DISTORM_VCALL_DIAG_OFFSET_TO_TOP:
	case DISTORM_VCALL_DIAG_BAD_FUNCTION:
		return DISTORM_VCALL_MALFORMED;
	case DISTORM_VCALL_DIAG_BUDGET_STEPS:
		return DISTORM_VCALL_BUDGET;
	default:
		return DISTORM_VCALL_UNSUPPORTED;
	}
}

/*
 * Interpret the thunk entry `func_index` with incoming this offset `this_in`.
 * On success sets *this_out, appends to call->thunks/thunk_levels, and:
 *   returns 1  and *next = next thunk entry to interpret, or
 *   returns 0  and *next = final implementation entry.
 * On failure returns -1 with status, diag and term_pc filled.
 */
static int parse_one_thunk(VCEngine *e, const VCState *st, uint32_t func_index,
                           uint64_t this_in, uint64_t *this_out,
                           distorm_vcall_call *call, uint64_t *next,
                           int *status, uint32_t *diag, uint64_t *term_pc)
{
	const VCFunc *f = &e->funcs[func_index];
	uint64_t this_cur = this_in;
	Scratch sc;
	uint32_t i;

	scratch_clear(&sc);
	*status = DISTORM_VCALL_UNSUPPORTED;

	for (i = 0; i < f->count; i++) {
		const _DInst *di = &f->insn[i];
		uint64_t pc = f->addr[i];

		if (!vc_step_charge(e)) {
			*diag = DISTORM_VCALL_DIAG_BUDGET_STEPS;
			*term_pc = pc;
			return -1;
		}

		if (di->opcode == I_NOP && di->opsNo == 0) continue;

		if (di->opcode == I_JMP) {
			uint64_t target;
			if (di->opsNo != 1 || di->ops[0].type != O_PC) {
				*diag = DISTORM_VCALL_DIAG_THUNK_FORM;
				*term_pc = pc;
				return -1;
			}
			target = (uint64_t)INSTRUCTION_GET_TARGET(di);
			*this_out = this_cur;
			if (!vc_find_func_entry(e, target, &func_index)) {
				*diag = DISTORM_VCALL_DIAG_BAD_TARGET;
				*term_pc = pc;
				return -1;
			}
			*next = target;
			return vc_is_thunk(e, target) ? 1 : 0;
		}

		if (di->opcode == I_MOV) {
			const _Operand *dst = &di->ops[0];
			const _Operand *src = &di->ops[1];
			if (di->opsNo != 2) goto unsupported;
			if (dst->type == O_REG && is_scratch((uint8_t)dst->index) &&
			    dst->size == 64 && src->type == O_SMEM && src->index == R_RDI &&
			    src->size == 64) {
				/* MOV scratch, [RDI + disp]: sub-object vptr from object. */
				const VCField *field;
				uint64_t off;
				uint32_t ti;
				if (!vc_add_s64(this_cur, (int64_t)di->disp, &off) ||
				    off >= e->object_size) {
					*diag = DISTORM_VCALL_DIAG_THUNK_THIS;
					*term_pc = pc;
					return -1;
				}
				if (!vc_field_lookup(st, off, &field) || !field->table) {
					/*
					 * The sub-object vptr is not known: report it as an
					 * unresolved source rather than inventing a table.
					 */
					*diag = DISTORM_VCALL_DIAG_BAD_SOURCE;
					*term_pc = pc;
					return -1;
				}
				if (!vc_find_table(e, field->value, &ti)) {
					*diag = DISTORM_VCALL_DIAG_VTABLE_DATA;
					*term_pc = pc;
					return -1;
				}
				scratch_clear(&sc);
				sc.reg = (uint8_t)dst->index;
				sc.kind = 0;
				sc.vptr.object_offset = off;
				sc.vptr.write_pc = field->write_pc;
				sc.vptr.read_pc = pc;
				sc.vptr.value = field->value;
				sc.vptr.table_index = ti;
				sc.vptr.declared = 1;
				continue;
			}
			if (dst->type == O_REG && is_scratch((uint8_t)dst->index) &&
			    dst->size == 64 && src->type == O_SMEM &&
			    is_scratch((uint8_t)src->index) && src->size == 64) {
				/* MOV scratch, [scratch + signed disp]: vcall offset. */
				uint64_t addr;
				uint64_t value;
				distorm_vcall_source source;
				uint32_t d;
				int64_t disp = (int64_t)di->disp;
				uint32_t ti;
				uint64_t lo, hi;
				if (sc.kind != 0 || sc.reg != src->index || disp >= 0) {
					*diag = DISTORM_VCALL_DIAG_THUNK_FORM;
					*term_pc = pc;
					return -1;
				}
				if (!vc_find_table(e, sc.vptr.value, &ti)) {
					*diag = DISTORM_VCALL_DIAG_VTABLE_DATA;
					*term_pc = pc;
					return -1;
				}
				/* The load must land in the declared prefix of this table. */
				{
					const VCTable *t = &e->tables[ti];
					if (t->prefix == 0) {
						*diag = DISTORM_VCALL_DIAG_BAD_SLOT;
						*term_pc = pc;
						return -1;
					}
					lo = t->ap - 16 - (uint64_t)t->prefix * 8;
					hi = t->ap - 16;
					if (!vc_add_s64(sc.vptr.value, disp, &addr) ||
					    addr < lo || addr >= hi || (addr & 7u) != 0) {
						*diag = DISTORM_VCALL_DIAG_BAD_SLOT;
						*term_pc = pc;
						return -1;
					}
				}
				if (!vc_read_ro(e, addr, 8, &value, &source, &d)) {
					*diag = d;
					*term_pc = pc;
					return -1;
				}
				/*
				 * The secondary table must describe this sub-object and
				 * the signed vcall offset must keep this within O.  The
				 * applied offset is validated at the ADD that consumes it.
				 */
				{
					distorm_vcall_header h;
					int64_t expect = -(int64_t)this_cur;
					uint32_t hd = DISTORM_VCALL_DIAG_NONE;
					if (!thunk_header(e, sc.vptr.value, expect, &h, &hd)) {
						*diag = hd;
						*term_pc = pc;
						return -1;
					}
				}
				/* Reuse the register's identity but hold the offset. */
				sc.kind = 1;
				sc.offset = (int64_t)value;
				sc.load_pc = pc;
				sc.load_address = addr;
				sc.load_source = source;
				continue;
			}
			goto unsupported;
		}

		if (di->opcode == I_ADD || di->opcode == I_SUB) {
			const _Operand *dst = &di->ops[0];
			const _Operand *src = &di->ops[1];
			int is_sub = di->opcode == I_SUB;
			if (di->opsNo != 2) goto unsupported;

			/* ADD RDI, [scratch + negative disp]: combined read and add. */
			if (!is_sub && dst->type == O_REG && dst->index == R_RDI &&
			    dst->size == 64 && src->type == O_SMEM &&
			    is_scratch((uint8_t)src->index) && src->size == 64) {
				uint64_t addr;
				uint64_t value;
				distorm_vcall_source source;
				uint32_t d, ti;
				int64_t disp = (int64_t)di->disp;
				uint64_t lo, hi, nthis;
				distorm_vcall_thunk_step step;
				if (sc.kind != 0 || sc.reg != src->index || disp >= 0) goto unsupported;
				if (!vc_find_table(e, sc.vptr.value, &ti)) {
					*diag = DISTORM_VCALL_DIAG_VTABLE_DATA;
					*term_pc = pc;
					return -1;
				}
				{
					const VCTable *t = &e->tables[ti];
					if (t->prefix == 0) {
						*diag = DISTORM_VCALL_DIAG_BAD_SLOT;
						*term_pc = pc;
						return -1;
					}
					lo = t->ap - 16 - (uint64_t)t->prefix * 8;
					hi = t->ap - 16;
					if (!vc_add_s64(sc.vptr.value, disp, &addr) ||
					    addr < lo || addr >= hi || (addr & 7u) != 0) {
						*diag = DISTORM_VCALL_DIAG_BAD_SLOT;
						*term_pc = pc;
						return -1;
					}
				}
				if (!vc_read_ro(e, addr, 8, &value, &source, &d)) {
					*diag = d;
					*term_pc = pc;
					return -1;
				}
				if (!vc_add_s64(this_cur, (int64_t)value, &nthis) ||
				    nthis >= e->object_size) {
					*diag = DISTORM_VCALL_DIAG_THUNK_THIS;
					*term_pc = pc;
					return -1;
				}
				memset(&step, 0, sizeof(step));
				step.thunk_entry = f->entry;
				step.adjust_pc = pc;
				step.adjust = (int64_t)value;
				step.load_pc = pc;
				step.load_address = addr;
				step.load_source = source;
				step.vptr_read_pc = sc.vptr.read_pc;
				step.vptr = sc.vptr;
				step.dynamic = 1;
				if (thunk_header(e, sc.vptr.value, -(int64_t)this_cur,
				                 &step.header, diag))
					step.has_header = 1;
				else {
					*term_pc = pc;
					return -1;
				}
				if (!thunk_step_append(e, call, &step)) return -1;
				this_cur = nthis;
				scratch_clear(&sc);
				continue;
			}

			/* ADD/SUB RDI, immediate. */
			if (dst->type == O_REG && dst->index == R_RDI && dst->size == 64 &&
			    src->type == O_IMM && src->size == 8) {
				int64_t imm = di->imm.sqword;
				uint64_t nthis;
				distorm_vcall_thunk_step step;
				if (is_sub) imm = -imm;
				if (!vc_add_s64(this_cur, imm, &nthis) || nthis >= e->object_size) {
					*diag = DISTORM_VCALL_DIAG_THUNK_THIS;
					*term_pc = pc;
					return -1;
				}
				memset(&step, 0, sizeof(step));
				step.thunk_entry = f->entry;
				step.adjust_pc = pc;
				step.adjust = imm;
				step.dynamic = 0;
				if (!thunk_step_append(e, call, &step)) return -1;
				this_cur = nthis;
				continue;
			}

			/* ADD RDI, scratch loaded from a vcall prefix slot. */
			if (!is_sub && dst->type == O_REG && dst->index == R_RDI &&
			    dst->size == 64 && src->type == O_REG &&
			    is_scratch((uint8_t)src->index)) {
				uint64_t nthis;
				distorm_vcall_thunk_step step;
				if (sc.kind != 1 || sc.reg != src->index) goto unsupported;
				if (!vc_add_s64(this_cur, sc.offset, &nthis) ||
				    nthis >= e->object_size) {
					*diag = DISTORM_VCALL_DIAG_THUNK_THIS;
					*term_pc = pc;
					return -1;
				}
				memset(&step, 0, sizeof(step));
				step.thunk_entry = f->entry;
				step.adjust_pc = pc;
				step.adjust = sc.offset;
				step.load_pc = sc.load_pc;
				step.load_address = sc.load_address;
				step.load_source = sc.load_source;
				step.vptr_read_pc = sc.vptr.read_pc;
				step.vptr = sc.vptr;
				step.dynamic = 1;
				if (thunk_header(e, sc.vptr.value, -(int64_t)this_cur,
				                 &step.header, diag))
					step.has_header = 1;
				else {
					*term_pc = pc;
					return -1;
				}
				if (!thunk_step_append(e, call, &step)) return -1;
				this_cur = nthis;
				scratch_clear(&sc);
				continue;
			}
			goto unsupported;
		}

		if (di->opcode == I_LEA) {
			const _Operand *dst = &di->ops[0];
			const _Operand *src = &di->ops[1];
			uint64_t nthis;
			distorm_vcall_thunk_step step;
			if (di->opsNo != 2) goto unsupported;
			if (dst->type != O_REG || dst->index != R_RDI || dst->size != 64) goto unsupported;
			if (src->type != O_SMEM || src->index != R_RDI) goto unsupported;
			if (!vc_add_s64(this_cur, (int64_t)di->disp, &nthis) ||
			    nthis >= e->object_size) {
				*diag = DISTORM_VCALL_DIAG_THUNK_THIS;
				*term_pc = pc;
				return -1;
			}
			memset(&step, 0, sizeof(step));
			step.thunk_entry = f->entry;
			step.adjust_pc = pc;
			step.adjust = (int64_t)di->disp;
			step.dynamic = 0;
			if (!thunk_step_append(e, call, &step)) return -1;
			this_cur = nthis;
			continue;
		}

		goto unsupported;
	}

	/* Fell off the declared function without a terminating direct JMP. */
	*diag = DISTORM_VCALL_DIAG_THUNK_FORM;
	*term_pc = f->count ? f->addr[f->count - 1] + f->insn[f->count - 1].size
	                    : f->entry;
	return -1;

unsupported:
	*diag = DISTORM_VCALL_DIAG_THUNK_FORM;
	*term_pc = f->addr[i];
	return -1;
}

int vc_thunk_chain(VCEngine *e, const VCState *st, uint64_t slot_entry,
                   uint64_t this_off, distorm_vcall_call *call,
                   uint32_t *diag, uint64_t *term_pc)
{
	uint64_t cur = slot_entry;
	uint64_t this_cur = this_off;
	uint64_t traversed = 0;
	call->this_before = this_off;

	for (;;) {
		uint32_t fi;
		uint64_t next = 0;
		int status = 0;
		int r;
		uint32_t k;
		if (!vc_find_func_entry(e, cur, &fi)) {
			*diag = DISTORM_VCALL_DIAG_BAD_TARGET;
			*term_pc = cur;
			return DISTORM_VCALL_MALFORMED;
		}
		if (vc_ensure_func(e, fi) != 0) {
			if (e->funcs[fi].state == 2) {
				*diag = DISTORM_VCALL_DIAG_BUDGET_STEPS;
				*term_pc = cur;
				return DISTORM_VCALL_BUDGET;
			}
			*diag = DISTORM_VCALL_DIAG_BAD_FUNCTION;
			*term_pc = cur;
			return DISTORM_VCALL_MALFORMED;
		}
		for (k = 0; k < call->thunk_level_count; k++) {
			if (call->thunk_levels[k] == cur) {
				*diag = DISTORM_VCALL_DIAG_THUNK_LOOP;
				*term_pc = cur;
				return DISTORM_VCALL_MALFORMED;
			}
		}
		if (traversed >= e->thunk_limit) {
			*diag = DISTORM_VCALL_DIAG_BUDGET_THUNKS;
			*term_pc = cur;
			return DISTORM_VCALL_BUDGET;
		}
		if (!thunk_level_append(e, call, cur)) {
			*diag = DISTORM_VCALL_DIAG_THUNK_FORM;
			*term_pc = cur;
			return DISTORM_VCALL_UNRESOLVED;
		}
		traversed++;
		e->thunks_used++;
		r = parse_one_thunk(e, st, fi, this_cur, &this_cur, call, &next,
		                    &status, diag, term_pc);
		if (r < 0) return status_for_diag(*diag);
		if (r == 0) {
			call->final_target = next;
			call->this_after = this_cur;
			return DISTORM_VCALL_RESOLVED;
		}
		cur = next;
	}
}
