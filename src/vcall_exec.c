/*
vcall_exec.c

FIFO path exploration for the virtual-call resolver.

Every analysis entry starts with RDI = O + 0, all other general purpose
registers unknown and all object bytes unknown.  Direct calls create logical
frames (no machine stack is modelled); conditional branches fork independent
states, fall-through first and taken second; a resolved virtual dispatch is
the end of its path.  Instruction semantics come exclusively from
distorm_decompose's structured output.
*/

#include "vcall_internal.h"

#include <stdlib.h>
#include <string.h>

/* ---- pre-decoding ---- */

int vc_step_charge(VCEngine *e)
{
	if (e->steps_used >= e->step_limit) return 0;
	e->steps_used++;
	return 1;
}

/*
 * Gather up to `want` instruction bytes starting at `addr` from declared code
 * spans.  Bytes may come from several adjacent spans.  Returns the number of
 * bytes copied, 0 on a gap or overflow.
 */
static uint32_t gather_code_bytes(VCEngine *e, uint64_t addr, uint64_t want,
                                  uint8_t *buf)
{
	uint32_t n = 0;
	while (n < want) {
		uint32_t si;
		uint64_t off;
		uint64_t take, i;
		const VCSpan *sp;
		if (!vc_find_span(e, addr + n, 1, DISTORM_VCALL_SPAN_CODE, &si, &off))
			return 0;
		sp = &e->spans[si];
		take = sp->size - off;
		if (take > want - n) take = want - n;
		for (i = 0; i < take; i++) buf[n + i] = sp->bytes[off + i];
		n += (uint32_t)take;
	}
	return n;
}

/*
 * Decode the whole declared function linearly, validating every instruction
 * boundary.  A gap, undecodable byte or instruction crossing the end marks the
 * function malformed; running out of the global step budget marks it deferred.
 */
int vc_ensure_func(VCEngine *e, uint32_t index)
{
	VCFunc *f = &e->funcs[index];
	_DInst *insn = NULL;
	uint64_t *addr = NULL;
	uint32_t cap = 0, n = 0;
	uint64_t cur;

	if (f->insn != NULL || f->state != 0) return (int)f->state;
	if (f->entry >= f->end) {
		f->state = 1;
		return 1;
	}
	if (f->end - f->entry > 0x10000000u) {
		f->state = 1;
		return 1;
	}
	if (!vc_find_span(e, f->entry, 1, DISTORM_VCALL_SPAN_CODE,
	                  &(uint32_t){0}, &(uint64_t){0})) {
		f->state = 1;
		return 1;
	}
	cur = f->entry;
	while (cur < f->end) {
		uint64_t remain = f->end - cur;
		uint8_t buf[15];
		uint32_t have;
		_CodeInfo sub;
		_DInst one;
		unsigned int got = 0;

		if (remain > 15) remain = 15;
		have = gather_code_bytes(e, cur, remain, buf);
		if (have == 0) {
			f->state = 1;
			goto fail;
		}
		if (!vc_step_charge(e)) {
			f->state = 2;
			goto fail;
		}
		memset(&sub, 0, sizeof(sub));
		sub.code = buf;
		sub.codeLen = (int)have;
		sub.codeOffset = (_OffsetType)cur;
		sub.dt = Decode64Bits;
		{
			_DecodeResult dr = vc_decompose(&sub, &one, 1, &got);
			/* A full decode into a one entry array reports DECRES_MEMORYERR
			 * because bytes remain; that is not a decode failure. */
			if (got != 1 || dr == DECRES_INPUTERR ||
			    (one.flags == FLAG_NOT_DECODABLE)) {
				f->state = 1;
				goto fail;
			}
			if (dr == DECRES_SUCCESS && sub.nextOffset == cur) {
				/* No progress would mean a zero length instruction. */
				f->state = 1;
				goto fail;
			}
			if (one.flags == FLAG_NOT_DECODABLE || one.size == 0) {
				f->state = 1;
				goto fail;
			}
		}
		if (one.size == 0 || one.flags == FLAG_NOT_DECODABLE ||
		    (uint64_t)one.size > f->end - cur) {
			f->state = 1;
			goto fail;
		}
		if (n == cap) {
			uint32_t ncap = cap ? cap * 2 : 16;
			_DInst *ni;
			uint64_t *na;
			if (ncap <= cap) {
				e->oom = 1;
				f->state = 1;
				goto fail;
			}
			ni = (_DInst *)realloc(insn, sizeof(*ni) * ncap);
			if (!ni) {
				e->oom = 1;
				f->state = 1;
				goto fail;
			}
			insn = ni;
			na = (uint64_t *)realloc(addr, sizeof(*na) * ncap);
			if (!na) {
				e->oom = 1;
				f->state = 1;
				goto fail;
			}
			addr = na;
			cap = ncap;
		}
		insn[n] = one;
		addr[n] = cur;
		n++;
		cur += one.size;
	}
	f->insn = insn;
	f->addr = addr;
	f->count = n;
	f->state = 0;
	return 0;

fail:
	free(insn);
	free(addr);
	f->insn = NULL;
	f->addr = NULL;
	f->count = 0;
	return (int)f->state;
}

/* ---- small helpers ---- */

static int reg64_ok(uint8_t reg)
{
	return reg < VC_MAX_GPR;
}

static void reg_clear(VCReg *r)
{
	memset(r, 0, sizeof(*r));
	r->kind = VC_K_UNKNOWN;
}

static void reg_const(VCReg *r, uint64_t value)
{
	reg_clear(r);
	r->kind = VC_K_CONST;
	r->value = value;
}

static void reg_obj(VCReg *r, uint64_t off)
{
	reg_clear(r);
	r->kind = VC_K_OBJ;
	r->value = off;
}

static void reg_unknown(VCReg *r)
{
	reg_clear(r);
}

static void vptr_from_field(const VCField *f, uint64_t off, uint64_t read_pc,
                            VCReg *r)
{
	reg_clear(r);
	r->kind = VC_K_CONST;
	r->value = f->value;
	r->ap = f->value;
	r->has_prov = 1;
	r->declared = 1;
	r->table = f->table - 1;
	r->field_off = off;
	r->write_pc = f->write_pc;
	r->read_pc = read_pc;
}

static int mem_operand_ok(const _DInst *di, const _Operand *op)
{
	if (di->segment != R_NONE && !SEGMENT_IS_DEFAULT(di->segment)) return 0;
	if (FLAG_GET_ADDRSIZE(di->flags) != (unsigned)Decode64Bits) return 0;
	/* The machine stack is not modelled; RSP memory is out of the subset. */
	if (op->type == O_SMEM && op->index == R_RSP) return 0;
	if (op->type == O_SMEM && op->index == R_RIP) return 1;
	if (op->type == O_SMEM && !reg64_ok(op->index)) return 0;
	if (op->type == O_MEM) return 0; /* scaled index forms are not in subset */
	return 1;
}

static int flags_ok(const _DInst *di)
{
	if (FLAG_GET_PREFIX(di->flags) != 0) return 0;
	if (FLAG_GET_ADDRSIZE(di->flags) != (unsigned)Decode64Bits) return 0;
	return 1;
}

/* Absolute address of a RIP-relative or plain displacement memory operand. */
static int rip_address(const _DInst *di, uint64_t *out)
{
	uint64_t base;
	if (!vc_add_u64(di->addr, (uint64_t)di->size, &base)) return 0;
	if (di->flags & FLAG_RIP_RELATIVE) {
		return vc_add_s64(base, (int64_t)di->disp, out);
	}
	*out = di->disp;
	return 1;
}

/* ---- object field stores ---- */

static int write_width_bytes(uint16_t bits)
{
	return (int)(bits / 8u);
}

/*
 * Store `width` bytes at object offset off.  Every overlapping known vptr
 * field is invalidated first; an 8 byte store of a declared address point
 * establishes a fresh field provenance.
 */
static int object_store(VCEngine *e, VCState *st, uint64_t off, uint64_t width,
                        const VCReg *val)
{
	if (off >= e->object_size || width == 0 || width > 8 ||
	    off + width > e->object_size || off + width < off)
		return 0;
	vc_field_clobber(st, off, width);
	if (width == 8 && val->kind == VC_K_CONST) {
		uint32_t ti;
		if (vc_find_table(e, val->value, &ti))
			vc_field_establish(e, st, off, val->value, st->pc, ti + 1);
	}
	return 1;
}

/* ---- dispatch resolution ---- */

static int read_header(VCEngine *e, uint64_t ap, distorm_vcall_header *h,
                       uint32_t *diag)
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
	return 1;
}

static void copy_frames(VCEngine *e, const VCState *st, distorm_vcall_call *call)
{
	uint32_t k;
	if (st->nframes == 0) return;
	call->frames = (distorm_vcall_frame *)malloc(sizeof(distorm_vcall_frame) * st->nframes);
	if (!call->frames) {
		e->oom = 1;
		return;
	}
	for (k = 0; k < st->nframes; k++) {
		call->frames[k].call_pc = st->frames[k].call_pc;
		call->frames[k].callee_entry = st->frames[k].callee_entry;
		call->frames[k].return_pc = st->frames[k].return_pc;
	}
	call->frame_count = st->nframes;
}

/*
 * Resolve the indirect CALL/JMP at pc.  Fills `call` with whatever evidence
 * has been established when *have_call is set.  Returns a distorm_vcall_status
 * value; `call` is always initialised.
 */
static int resolve_dispatch(VCEngine *e, VCState *st, const _DInst *di,
                            uint64_t pc, distorm_vcall_call *call,
                            int *have_call, uint32_t *diag, uint64_t *term_pc)
{
	const _Operand *op = &di->ops[0];
	uint32_t table_index;
	uint32_t slot_index;
	uint64_t slot_addr;
	uint64_t slot_value;
	distorm_vcall_source slot_src;
	distorm_vcall_vptr vptr;
	const VCTable *t;
	uint64_t this_off;
	int status;

	memset(call, 0, sizeof(*call));
	memset(&vptr, 0, sizeof(vptr));
	memset(&slot_src, 0, sizeof(slot_src));
	*have_call = 0;
	call->call_pc = pc;
	call->is_jump = (META_GET_FC(di->meta) == FC_UNC_BRANCH) ? 1u : 0u;
	*term_pc = pc;

	if (op->type == O_SMEM) {
		const VCReg *base;
		if (!mem_operand_ok(di, op) || op->index == R_RIP || !reg64_ok(op->index)) {
			*diag = DISTORM_VCALL_DIAG_UNSUPPORTED_INSN;
			return DISTORM_VCALL_UNSUPPORTED;
		}
		base = &st->reg[op->index];
		if (base->kind != VC_K_CONST || !base->has_prov || !base->declared) {
			*diag = DISTORM_VCALL_DIAG_UNKNOWN_INDIRECT;
			return DISTORM_VCALL_UNRESOLVED;
		}
		if (base->table >= e->ntables) {
			*diag = DISTORM_VCALL_DIAG_VTABLE_DATA;
			return DISTORM_VCALL_MALFORMED;
		}
		if ((di->disp & 7u) != 0 ||
		    di->disp > ((uint64_t)e->tables[base->table].slots - 1u) * 8u) {
			*diag = DISTORM_VCALL_DIAG_BAD_SLOT;
			return DISTORM_VCALL_MALFORMED;
		}
		table_index = base->table;
		slot_index = (uint32_t)(di->disp >> 3);
		if (!vc_add_u64(base->ap, di->disp, &slot_addr)) {
			*diag = DISTORM_VCALL_DIAG_BAD_SLOT;
			return DISTORM_VCALL_MALFORMED;
		}
		vc_vptr_export(base, &vptr);
	} else if (op->type == O_REG) {
		const VCReg *r;
		if (!reg64_ok(op->index)) {
			*diag = DISTORM_VCALL_DIAG_UNSUPPORTED_INSN;
			return DISTORM_VCALL_UNSUPPORTED;
		}
		r = &st->reg[op->index];
		if (r->kind != VC_K_SLOT || !r->has_slot) {
			*diag = DISTORM_VCALL_DIAG_UNKNOWN_INDIRECT;
			return DISTORM_VCALL_UNRESOLVED;
		}
		table_index = r->slot_table;
		slot_index = r->slot_index;
		vptr = r->slot_vptr;
		if (table_index >= e->ntables) {
			*diag = DISTORM_VCALL_DIAG_VTABLE_DATA;
			return DISTORM_VCALL_MALFORMED;
		}
		t = &e->tables[table_index];
		if (!vc_add_u64(t->ap, (uint64_t)slot_index * 8u, &slot_addr)) {
			*diag = DISTORM_VCALL_DIAG_BAD_SLOT;
			return DISTORM_VCALL_MALFORMED;
		}
	} else {
		*diag = DISTORM_VCALL_DIAG_UNKNOWN_INDIRECT;
		return DISTORM_VCALL_UNRESOLVED;
	}

	if (table_index >= e->ntables) {
		*diag = DISTORM_VCALL_DIAG_VTABLE_DATA;
		return DISTORM_VCALL_MALFORMED;
	}
	t = &e->tables[table_index];
	if (slot_index >= t->slots) {
		*diag = DISTORM_VCALL_DIAG_BAD_SLOT;
		return DISTORM_VCALL_MALFORMED;
	}

	/* The slot bytes always come from declared read-only data. */
	if (!vc_read_ro(e, slot_addr, 8, &slot_value, &slot_src, diag))
		return DISTORM_VCALL_MALFORMED;
	if (!vc_find_func_entry(e, slot_value, &(uint32_t){0})) {
		*diag = DISTORM_VCALL_DIAG_BAD_TARGET;
		return DISTORM_VCALL_MALFORMED;
	}

	/* Itanium absolute pointer table header, checked for this sub-object. */
	if (!read_header(e, t->ap, &call->header, diag)) return DISTORM_VCALL_MALFORMED;
	this_off = vptr.object_offset;
	if (this_off > (uint64_t)INT64_MAX ||
	    call->header.offset_to_top != -(int64_t)this_off) {
		*diag = DISTORM_VCALL_DIAG_OFFSET_TO_TOP;
		return DISTORM_VCALL_MALFORMED;
	}

	/* Call-time this must be the object offset that produced the vptr. */
	if (st->reg[R_RDI].kind != VC_K_OBJ || st->reg[R_RDI].value != this_off) {
		*diag = DISTORM_VCALL_DIAG_THIS_MISMATCH;
		return DISTORM_VCALL_UNRESOLVED;
	}
	if (this_off >= e->object_size) {
		*diag = DISTORM_VCALL_DIAG_OBJECT_BOUNDS;
		return DISTORM_VCALL_UNRESOLVED;
	}

	call->vptr = vptr;
	call->slot.address = slot_addr;
	call->slot.value = slot_value;
	call->slot.index = slot_index;
	call->slot.source = slot_src;
	call->slot_entry = slot_value;
	call->this_before = this_off;
	call->this_after = this_off;
	call->final_target = slot_value;
	copy_frames(e, st, call);
	*have_call = 1;

	if (vc_is_thunk(e, slot_value)) {
		status = vc_thunk_chain(e, st, slot_value, this_off, call, diag, term_pc);
		return status;
	}
	call->final_target = slot_value;
	call->this_after = this_off;
	return DISTORM_VCALL_RESOLVED;
}

/* ---- frame handling ---- */

static int frame_push(VCEngine *e, VCState *st, uint64_t call_pc,
                      uint64_t callee, uint64_t return_pc, uint32_t caller_func)
{
	VCFrame *nf;
	if (st->nframes == st->capframes) {
		uint32_t ncap = st->capframes ? st->capframes * 2 : 4;
		if (ncap <= st->capframes) {
			e->oom = 1;
			return 0;
		}
		nf = (VCFrame *)realloc(st->frames, sizeof(*nf) * ncap);
		if (!nf) {
			e->oom = 1;
			return 0;
		}
		st->frames = nf;
		st->capframes = ncap;
	}
	nf = &st->frames[st->nframes++];
	nf->call_pc = call_pc;
	nf->callee_entry = callee;
	nf->return_pc = return_pc;
	nf->caller_func = caller_func;
	nf->pad = 0;
	if (st->nframes > e->peak_depth) e->peak_depth = st->nframes;
	return 1;
}

/* ---- queue ---- */

static int queue_push(VCEngine *e, VCState *st)
{
	if (e->qtail == e->qcap) {
		uint32_t used = e->qtail - e->qhead;
		if (e->qhead > 0) {
			memmove(e->queue, e->queue + e->qhead, sizeof(VCState *) * used);
			e->qtail = used;
			e->qhead = 0;
		}
	}
	if (e->qtail == e->qcap) {
		uint32_t ncap = e->qcap ? e->qcap * 2 : 16;
		VCState **np;
		if (ncap <= e->qcap) {
			e->oom = 1;
			return 0;
		}
		np = (VCState **)realloc(e->queue, sizeof(*np) * ncap);
		if (!np) {
			e->oom = 1;
			return 0;
		}
		e->queue = np;
		e->qcap = ncap;
	}
	e->queue[e->qtail++] = st;
	return 1;
}

/* ---- record helpers ---- */

static int emit(VCEngine *e, VCState *st, uint32_t status, uint32_t diag,
                uint64_t term_pc, uint64_t last_pc)
{
	distorm_vcall_path_step step;
	step.pc = last_pc;
	step.branch = DISTORM_VCALL_BRANCH_NONE;
	step.reserved = 0;
	if (st->npath && st->path[st->npath - 1].pc == last_pc)
		return vc_emit_record(e, st, status, diag, term_pc, NULL, NULL);
	return vc_emit_record(e, st, status, diag, term_pc, &step, NULL);
}

static int emit_call(VCEngine *e, VCState *st, uint32_t status, uint32_t diag,
                     uint64_t term_pc, distorm_vcall_call *call)
{
	distorm_vcall_path_step step;
	step.pc = call->call_pc;
	step.branch = DISTORM_VCALL_BRANCH_DISPATCH;
	step.reserved = 0;
	if (st->npath && st->path[st->npath - 1].pc == step.pc)
		return vc_emit_record(e, st, status, diag, term_pc, NULL, call);
	return vc_emit_record(e, st, status, diag, term_pc, &step, call);
}

/* ---- instruction execution ---- */

/*
 * Loads from an address that is neither the abstract object nor declared
 * read-only data are unknown by construction.  Emit an unresolved record at
 * pc and stop the path.
 */
static int fail_unresolved(VCEngine *e, VCState *st, uint64_t pc, uint32_t diag)
{
	emit(e, st, DISTORM_VCALL_UNRESOLVED, diag, pc, pc);
	return 0;
}

/*
 * Execute a single non-flow-control instruction.  Returns 1 to continue with
 * st->pc advanced by the caller, 0 when the path terminated with a record.
 */
static int exec_ordinary(VCEngine *e, VCState *st, const _DInst *di)
{
	uint64_t pc = st->pc;

	if (di->opcode == I_NOP && di->opsNo == 0) return 1;

	if (di->opcode == I_MOV) {
		const _Operand *dst = &di->ops[0];
		const _Operand *src = &di->ops[1];
		if (di->opsNo != 2) goto unsupported;

		/* MOV reg, imm */
		if (dst->type == O_REG && src->type == O_IMM) {
			VCReg *r;
			if (!reg64_ok(dst->index)) goto unsupported;
			r = &st->reg[dst->index];
			if (dst->size == 64) {
				reg_const(r, (uint64_t)di->imm.qword);
			} else if (dst->size == 32) {
				reg_const(r, (uint64_t)di->imm.dword);
			} else if (dst->size == 16) {
				reg_unknown(r);
				r->kind = VC_K_CONST;
				r->value = (uint64_t)(di->imm.qword & 0xffffu);
			} else if (dst->size == 8) {
				reg_unknown(r);
				r->kind = VC_K_CONST;
				r->value = (uint64_t)(di->imm.qword & 0xffu);
			} else {
				goto unsupported;
			}
			return 1;
		}

		/* MOV reg, reg */
		if (dst->type == O_REG && src->type == O_REG) {
			VCReg *d, *s;
			if (!reg64_ok(dst->index) || !reg64_ok(src->index)) goto unsupported;
			d = &st->reg[dst->index];
			s = &st->reg[src->index];
			if (dst->size == 64 && src->size == 64) {
				if (dst->index != src->index) *d = *s;
				return 1;
			}
			if (dst->size == 32) {
				/* Zero extension is only meaningful from a same-or-wider source. */
				if (src->size == 64 || src->size == 32) {
					if (s->kind == VC_K_CONST || s->kind == VC_K_OBJ)
						reg_const(d, (uint64_t)(uint32_t)s->value);
					else if (s->kind == VC_K_SLOT)
						reg_const(d, (uint64_t)(uint32_t)s->value);
					else
						reg_unknown(d);
				} else {
					reg_unknown(d);
				}
				return 1;
			}
			/* 8/16 bit register writes destroy the whole pointer identity. */
			reg_unknown(d);
			return 1;
		}

		/* MOV reg, [mem] */
		if (dst->type == O_REG && (src->type == O_SMEM || src->type == O_DISP)) {
			VCReg *d;
			uint64_t width;
			if (!reg64_ok(dst->index)) goto unsupported;
			if (src->type == O_SMEM && !mem_operand_ok(di, src)) goto unsupported;
			width = (uint64_t)write_width_bytes(dst->size);
			if (width == 0 || width > 8) goto unsupported;
			d = &st->reg[dst->index];

			if (src->type == O_SMEM && reg64_ok(src->index) &&
			    st->reg[src->index].kind == VC_K_OBJ) {
				const VCReg *base = &st->reg[src->index];
				uint64_t off;
				const VCField *field;
				if (!vc_add_s64(base->value, (int64_t)di->disp, &off) ||
				    off >= e->object_size || off + width > e->object_size) {
					return fail_unresolved(e, st, pc,
					                       DISTORM_VCALL_DIAG_OBJECT_BOUNDS);
				}
				if (width != 8) {
					reg_unknown(d);
					return 1;
				}
				if (vc_field_lookup(st, off, &field) && field->table) {
					vptr_from_field(field, off, pc, d);
				} else {
					reg_unknown(d);
				}
				return 1;
			}

			/* Read-only or constant address. */
			{
				uint64_t addr;
				uint64_t value;
				distorm_vcall_source source;
				uint32_t ti;
				if (src->type == O_SMEM && src->index == R_RIP) {
					if (!rip_address(di, &addr))
						return fail_unresolved(e, st, pc,
						                       DISTORM_VCALL_DIAG_UNKNOWN_INDIRECT);
				} else if (src->type == O_SMEM && reg64_ok(src->index) &&
				           st->reg[src->index].kind == VC_K_CONST &&
				           !st->reg[src->index].has_prov) {
					if (!vc_add_u64(st->reg[src->index].value, di->disp, &addr))
						return fail_unresolved(e, st, pc,
						                       DISTORM_VCALL_DIAG_UNKNOWN_INDIRECT);
				} else if (src->type == O_SMEM && reg64_ok(src->index) &&
				           st->reg[src->index].kind == VC_K_CONST &&
				           st->reg[src->index].has_prov) {
					const VCReg *base = &st->reg[src->index];
					if (!base->declared || (di->disp & 7u) != 0 ||
					    !vc_add_u64(base->ap, di->disp, &addr) ||
					    !vc_find_table(e, base->ap, &ti) ||
					    (di->disp / 8u) >= e->tables[ti].slots)
						return fail_unresolved(e, st, pc,
						                       DISTORM_VCALL_DIAG_BAD_SLOT);
					if (!vc_read_ro(e, addr, 8, &value, &source, &(uint32_t){0}))
						return fail_unresolved(e, st, pc,
						                       DISTORM_VCALL_DIAG_VTABLE_DATA);
					if (width != 8) {
						reg_const(d, (uint64_t)(uint32_t)value);
						return 1;
					}
					reg_clear(d);
					d->kind = VC_K_SLOT;
					d->has_slot = 1;
					d->value = value;
					d->slot_table = ti;
					d->slot_index = (uint32_t)(di->disp >> 3);
					d->slot_value = value;
					d->slot_read_pc = pc;
					d->slot_source = source;
					vc_vptr_export(base, &d->slot_vptr);
					return 1;
				} else if (src->type == O_DISP) {
					if (!rip_address(di, &addr))
						return fail_unresolved(e, st, pc,
						                       DISTORM_VCALL_DIAG_UNKNOWN_INDIRECT);
				} else if (src->type == O_SMEM && reg64_ok(src->index) &&
				           st->reg[src->index].kind == VC_K_SLOT) {
					return fail_unresolved(e, st, pc,
					                       DISTORM_VCALL_DIAG_UNKNOWN_INDIRECT);
				} else {
					return fail_unresolved(e, st, pc,
					                       DISTORM_VCALL_DIAG_UNKNOWN_INDIRECT);
				}
				if (!vc_read_ro(e, addr, (uint32_t)width, &value, &source, &(uint32_t){0}))
					return fail_unresolved(e, st, pc,
					                       DISTORM_VCALL_DIAG_UNKNOWN_INDIRECT);
				if (width == 8) reg_const(d, value);
				else reg_const(d, (uint64_t)(uint32_t)value);
				return 1;
			}
		}

		/* MOV [mem], reg/imm */
		if (dst->type == O_SMEM || dst->type == O_DISP) {
			const VCReg *val = NULL;
			VCReg temp;
			uint64_t width;
			uint64_t addr = 0;
			int is_obj = 0;
			uint64_t obj_off = 0;
			if (dst->type == O_SMEM && !mem_operand_ok(di, dst)) goto unsupported;
			width = (uint64_t)write_width_bytes(dst->size);
			if (width == 0 || width > 8) goto unsupported;

			if (dst->type == O_SMEM && reg64_ok(dst->index) &&
			    st->reg[dst->index].kind == VC_K_OBJ) {
				is_obj = 1;
				if (!vc_add_s64(st->reg[dst->index].value,
				                (int64_t)di->disp, &obj_off)) {
					return fail_unresolved(e, st, pc,
					                       DISTORM_VCALL_DIAG_OBJECT_BOUNDS);
				}
			} else if (dst->type == O_SMEM && dst->index == R_RIP) {
				if (!rip_address(di, &addr)) goto unsupported;
			} else if (dst->type == O_SMEM && reg64_ok(dst->index) &&
			           st->reg[dst->index].kind == VC_K_CONST) {
				if (!vc_add_u64(st->reg[dst->index].value, di->disp, &addr)) goto unsupported;
			} else if (dst->type == O_DISP) {
				if (!rip_address(di, &addr)) goto unsupported;
			} else {
				return fail_unresolved(e, st, pc,
				                       DISTORM_VCALL_DIAG_UNKNOWN_INDIRECT);
			}

			if (src->type == O_REG) {
				if (!reg64_ok(src->index)) goto unsupported;
				val = &st->reg[src->index];
				if (width < 8) {
					/* A narrow store cannot carry pointer identity. */
					reg_clear(&temp);
					temp.kind = VC_K_CONST;
					temp.value = (val->kind == VC_K_UNKNOWN) ? 0 : val->value;
					val = &temp;
				} else if (src->size != 64) {
					reg_clear(&temp);
					temp.kind = VC_K_CONST;
					temp.value = (val->kind == VC_K_UNKNOWN) ? 0 : val->value;
					val = &temp;
				}
			} else if (src->type == O_IMM) {
				reg_clear(&temp);
				temp.kind = VC_K_CONST;
				if (src->size == 64) temp.value = (uint64_t)di->imm.qword;
				else if (src->size == 32) {
					/* MOV r/m64, imm32 sign extends the immediate. */
					temp.value = (uint64_t)di->imm.sqword;
				} else temp.value = (uint64_t)(di->imm.qword & 0xffffu);
				val = &temp;
			} else {
				goto unsupported;
			}

			if (is_obj) {
				if (!object_store(e, st, obj_off, width, val))
					return fail_unresolved(e, st, pc,
					                       DISTORM_VCALL_DIAG_OBJECT_BOUNDS);
			} else {
				uint32_t si;
				uint64_t soff;
				if (vc_find_span(e, addr, width, DISTORM_VCALL_SPAN_RODATA, &si, &soff)) {
					emit(e, st, DISTORM_VCALL_UNSUPPORTED,
					     DISTORM_VCALL_DIAG_READ_ONLY_WRITE, pc, pc);
					return 0;
				}
				return fail_unresolved(e, st, pc,
				                       DISTORM_VCALL_DIAG_UNKNOWN_INDIRECT);
			}
			return 1;
		}
		goto unsupported;
	}

	if (di->opcode == I_LEA) {
		const _Operand *dst = &di->ops[0];
		const _Operand *src = &di->ops[1];
		uint64_t v;
		if (di->opsNo != 2 || dst->type != O_REG || !reg64_ok(dst->index) ||
		    dst->size != 64) goto unsupported;
		if (src->type == O_SMEM && src->index == R_RIP) {
			if (!rip_address(di, &v)) goto unsupported;
			reg_const(&st->reg[dst->index], v);
			return 1;
		}
		if (src->type == O_SMEM && reg64_ok(src->index) &&
		    !(di->flags & FLAG_RIP_RELATIVE)) {
			const VCReg *base = &st->reg[src->index];
			if (base->kind == VC_K_OBJ) {
				if (!vc_add_s64(base->value, (int64_t)di->disp, &v)) goto unsupported;
				reg_obj(&st->reg[dst->index], v);
				return 1;
			}
			if (base->kind == VC_K_CONST) {
				if (!vc_add_s64(base->value, (int64_t)di->disp, &v)) goto unsupported;
				reg_const(&st->reg[dst->index], v);
				return 1;
			}
		}
		goto unsupported;
	}

	if (di->opcode == I_ADD || di->opcode == I_SUB) {
		const _Operand *dst = &di->ops[0];
		const _Operand *src = &di->ops[1];
		int is_sub = di->opcode == I_SUB;
		VCReg *r;
		uint64_t v;
		if (di->opsNo != 2 || dst->type != O_REG || !reg64_ok(dst->index) ||
		    dst->size != 64 || src->type != O_IMM || src->size != 8)
			goto unsupported;
		r = &st->reg[dst->index];
		if (r->kind == VC_K_OBJ) {
			if (!vc_addsub_s64(r->value, di->imm.sqword, is_sub, &v))
				return fail_unresolved(e, st, pc,
				                       DISTORM_VCALL_DIAG_OBJECT_BOUNDS);
			reg_obj(r, v);
			return 1;
		}
		if (r->kind == VC_K_CONST) {
			if (!vc_addsub_s64(r->value, di->imm.sqword, is_sub, &v)) goto unsupported;
			/* Adding to a constant destroys any table identity. */
			reg_const(r, v);
			return 1;
		}
		reg_unknown(r);
		return 1;
	}

	if (di->opcode == I_TEST || di->opcode == I_CMP) {
		/*
		 * Condition generation only; flags are not modelled.  The subset
		 * admits only the 64 bit GPR against an immediate form.
		 */
		const _Operand *a0 = &di->ops[0];
		const _Operand *a1 = &di->ops[1];
		if (di->opsNo != 2) goto unsupported;
		if (a0->type != O_REG || a0->size != 64) goto unsupported;
		if (a1->type != O_IMM) goto unsupported;
		if (a1->size != 8 && a1->size != 32) goto unsupported;
		return 1;
	}

	goto unsupported;

unsupported:
	emit(e, st, DISTORM_VCALL_UNSUPPORTED, DISTORM_VCALL_DIAG_UNSUPPORTED_INSN, pc, pc);
	return 0;
}

/* ---- flow control ---- */

static void run_state(VCEngine *e, VCState *st)
{
	for (;;) {
		uint32_t fi;
		const VCFunc *f;
		uint32_t ii;
		const _DInst *di;
		uint32_t fc;

		if (!vc_find_func_addr(e, st->pc, &fi)) {
			emit(e, st, DISTORM_VCALL_MALFORMED,
			     DISTORM_VCALL_DIAG_OUTSIDE_FUNCTION, st->pc, st->pc);
			return;
		}
		if (vc_ensure_func(e, fi) != 0) {
			if (e->funcs[fi].state == 2)
				emit(e, st, DISTORM_VCALL_BUDGET,
				     DISTORM_VCALL_DIAG_BUDGET_STEPS, st->pc, st->pc);
			else
				emit(e, st, DISTORM_VCALL_MALFORMED,
				     DISTORM_VCALL_DIAG_BAD_FUNCTION, st->pc, st->pc);
			return;
		}
		f = &e->funcs[fi];
		if (!vc_find_insn(f, st->pc, &ii)) {
			emit(e, st, DISTORM_VCALL_MALFORMED,
			     DISTORM_VCALL_DIAG_MID_INSTRUCTION, st->pc, st->pc);
			return;
		}
		di = &f->insn[ii];

		if (!flags_ok(di)) {
			emit(e, st, DISTORM_VCALL_UNSUPPORTED,
			     DISTORM_VCALL_DIAG_UNSUPPORTED_INSN, st->pc, st->pc);
			return;
		}
		if (!vc_step_charge(e)) {
			emit(e, st, DISTORM_VCALL_BUDGET,
			     DISTORM_VCALL_DIAG_BUDGET_STEPS, st->pc, st->pc);
			return;
		}

		fc = META_GET_FC(di->meta);

		if (di->opcode == I_RET) {
			if (di->opsNo != 0) {
				emit(e, st, DISTORM_VCALL_UNSUPPORTED,
				     DISTORM_VCALL_DIAG_UNSUPPORTED_INSN, st->pc, st->pc);
				return;
			}
			if (!vc_path_push(e, st, st->pc, DISTORM_VCALL_BRANCH_RETURN)) return;
			if (st->nframes == 0) {
				/* Top-level RET with no matching frame ends the path. */
				emit(e, st, DISTORM_VCALL_UNRESOLVED,
				     DISTORM_VCALL_DIAG_NO_VCALL, st->pc, st->pc);
				return;
			}
			{
				VCFrame fr = st->frames[st->nframes - 1];
				uint32_t cf = fr.caller_func;
				st->nframes--;
				st->pc = fr.return_pc;
				if (cf >= e->nfuncs ||
				    st->pc < e->funcs[cf].entry || st->pc >= e->funcs[cf].end) {
					emit(e, st, DISTORM_VCALL_MALFORMED,
					     DISTORM_VCALL_DIAG_OUTSIDE_FUNCTION, st->pc, st->pc);
					return;
				}
			}
			continue;
		}

		if (fc == FC_CALL) {
			const _Operand *op = &di->ops[0];
			if (di->opsNo != 1) {
				emit(e, st, DISTORM_VCALL_UNSUPPORTED,
				     DISTORM_VCALL_DIAG_UNSUPPORTED_INSN, st->pc, st->pc);
				return;
			}
			if (op->type == O_PC) {
				uint64_t target = (uint64_t)INSTRUCTION_GET_TARGET(di);
				uint64_t ret = st->pc + di->size;
				uint32_t ti;
				if (!vc_find_func_entry(e, target, &ti)) {
					emit(e, st, DISTORM_VCALL_UNSUPPORTED,
					     DISTORM_VCALL_DIAG_UNSUPPORTED_FLOW, st->pc, st->pc);
					return;
				}
				if ((uint64_t)st->nframes >= e->call_limit) {
					emit(e, st, DISTORM_VCALL_BUDGET,
					     DISTORM_VCALL_DIAG_BUDGET_CALLS, st->pc, st->pc);
					return;
				}
				if (!vc_path_push(e, st, st->pc, DISTORM_VCALL_BRANCH_CALL)) return;
				if (!frame_push(e, st, st->pc, target, ret, fi)) return;
				st->pc = target;
				continue;
			}
			/* Indirect virtual dispatch: end of path. */
			{
				distorm_vcall_call call;
				uint32_t d = DISTORM_VCALL_DIAG_NONE;
				uint64_t term = st->pc;
				int have = 0;
				int status = resolve_dispatch(e, st, di, st->pc, &call, &have, &d, &term);
				if (have) {
					emit_call(e, st, (uint32_t)status, d, term, &call);
				} else {
					vc_call_release(&call);
					emit(e, st, (uint32_t)status, d, term, st->pc);
				}
				return;
			}
		}

		if (fc == FC_UNC_BRANCH) {
			const _Operand *op = &di->ops[0];
			if (di->opsNo != 1) {
				emit(e, st, DISTORM_VCALL_UNSUPPORTED,
				     DISTORM_VCALL_DIAG_UNSUPPORTED_INSN, st->pc, st->pc);
				return;
			}
			if (op->type == O_PC) {
				uint64_t target = (uint64_t)INSTRUCTION_GET_TARGET(di);
				uint32_t ti;
				uint32_t tf;
				if (vc_find_func_entry(e, target, &ti)) {
					/* Tail jump into another function: no new frame. */
					if (!vc_path_push(e, st, st->pc, DISTORM_VCALL_BRANCH_TAIL)) return;
					st->pc = target;
					continue;
				}
				if (vc_find_func_addr(e, target, &tf) && tf == fi) {
					if (!vc_path_push(e, st, st->pc, DISTORM_VCALL_BRANCH_UNCONDITIONAL)) return;
					st->pc = target;
					continue;
				}
				if (vc_find_func_addr(e, target, &tf)) {
					emit(e, st, DISTORM_VCALL_UNSUPPORTED,
					     DISTORM_VCALL_DIAG_UNSUPPORTED_FLOW, st->pc, st->pc);
					return;
				}
				emit(e, st, DISTORM_VCALL_MALFORMED,
				     DISTORM_VCALL_DIAG_OUTSIDE_FUNCTION, st->pc, st->pc);
				return;
			}
			/* Indirect JMP: a vtable slot jump ends the path. */
			{
				distorm_vcall_call call;
				uint32_t d = DISTORM_VCALL_DIAG_NONE;
				uint64_t term = st->pc;
				int have = 0;
				int status = resolve_dispatch(e, st, di, st->pc, &call, &have, &d, &term);
				if (have) {
					emit_call(e, st, (uint32_t)status, d, term, &call);
				} else {
					vc_call_release(&call);
					emit(e, st, (uint32_t)status, d, term, st->pc);
				}
				return;
			}
		}

		if (fc == FC_CND_BRANCH) {
			uint64_t target;
			uint64_t fall;
			uint32_t tf;
			uint32_t fall_fi, tgt_fi;
			VCState *taken;
			if (di->opsNo != 1 || di->ops[0].type != O_PC) {
				emit(e, st, DISTORM_VCALL_UNSUPPORTED,
				     DISTORM_VCALL_DIAG_UNSUPPORTED_INSN, st->pc, st->pc);
				return;
			}
			target = (uint64_t)INSTRUCTION_GET_TARGET(di);
			fall = st->pc + di->size;
			if (!vc_find_func_addr(e, fall, &fall_fi) || fall_fi != fi ||
			    !vc_find_insn(f, fall, &tf)) {
				emit(e, st, DISTORM_VCALL_MALFORMED,
				     DISTORM_VCALL_DIAG_OUTSIDE_FUNCTION, st->pc, st->pc);
				return;
			}
			if (!vc_find_func_addr(e, target, &tgt_fi) || tgt_fi != fi) {
				emit(e, st, DISTORM_VCALL_UNSUPPORTED,
				     DISTORM_VCALL_DIAG_UNSUPPORTED_FLOW, st->pc, st->pc);
				return;
			}
			if (!vc_path_push(e, st, st->pc, DISTORM_VCALL_BRANCH_FALLTHROUGH)) return;
			if (e->states_used >= e->state_limit) {
				emit(e, st, DISTORM_VCALL_BUDGET,
				     DISTORM_VCALL_DIAG_BUDGET_STATES, st->pc, st->pc);
				return;
			}
			/* Fork the taken edge with its own registers, fields and frames.
			 * Remove the fall-through step from the copy first so each path
			 * carries only its own branch flag. */
			taken = vc_state_clone(e, st);
			if (!taken) {
				e->oom = 1;
				emit(e, st, DISTORM_VCALL_BUDGET,
				     DISTORM_VCALL_DIAG_BUDGET_STATES, st->pc, st->pc);
				return;
			}
			e->states_used++;
			taken->npath--;
			if (!vc_path_push(e, taken, st->pc, DISTORM_VCALL_BRANCH_TAKEN)) {
				vc_state_free(taken);
				return;
			}
			taken->pc = target;
			if (!queue_push(e, taken)) {
				vc_state_free(taken);
				return;
			}
			st->pc = fall;
			continue;
		}

		/* Ordinary instruction. */
		if (!exec_ordinary(e, st, di)) return;
		if (!vc_path_push(e, st, st->pc, DISTORM_VCALL_BRANCH_NONE)) return;
		st->pc += di->size;
	}
}

/* ---- report ordering ---- */

static int path_compare(const distorm_vcall_record *a, const distorm_vcall_record *b)
{
	uint32_t n = a->path_count < b->path_count ? a->path_count : b->path_count;
	uint32_t i;
	for (i = 0; i < n; i++) {
		if (a->path[i].pc != b->path[i].pc)
			return a->path[i].pc < b->path[i].pc ? -1 : 1;
		if (a->path[i].branch != b->path[i].branch)
			return a->path[i].branch < b->path[i].branch ? -1 : 1;
	}
	if (a->path_count != b->path_count) return a->path_count < b->path_count ? -1 : 1;
	return 0;
}

static int record_compare(const void *pa, const void *pb)
{
	const distorm_vcall_record *a = (const distorm_vcall_record *)pa;
	const distorm_vcall_record *b = (const distorm_vcall_record *)pb;
	int c;
	if (a->entry != b->entry) return a->entry < b->entry ? -1 : 1;
	c = path_compare(a, b);
	if (c) return c;
	if (a->has_call && b->has_call) {
		if (a->call.call_pc != b->call.call_pc)
			return a->call.call_pc < b->call.call_pc ? -1 : 1;
		if (a->call.this_before != b->call.this_before)
			return a->call.this_before < b->call.this_before ? -1 : 1;
		if (a->call.slot.index != b->call.slot.index)
			return a->call.slot.index < b->call.slot.index ? -1 : 1;
		if (a->call.final_target != b->call.final_target)
			return a->call.final_target < b->call.final_target ? -1 : 1;
	} else if (a->has_call != b->has_call) {
		return a->has_call ? 1 : -1;
	}
	if (a->status != b->status) return a->status < b->status ? -1 : 1;
	if (a->diagnostic != b->diagnostic)
		return a->diagnostic < b->diagnostic ? -1 : 1;
	if (a->termination_pc != b->termination_pc)
		return a->termination_pc < b->termination_pc ? -1 : 1;
	return 0;
}

/* ---- top level ---- */

int vc_run(VCEngine *e)
{
	uint32_t ei;
	for (ei = 0; ei < e->nentries; ei++) {
		VCState *st;
		if (e->states_used >= e->state_limit) {
			uint32_t k;
			for (k = ei; k < e->nentries; k++) {
				VCState *b = vc_state_new(e, e->entries[k]);
				if (!b) return 0;
				b->pc = e->entries[k];
				emit(e, b, DISTORM_VCALL_BUDGET,
				     DISTORM_VCALL_DIAG_BUDGET_STATES, b->pc, b->pc);
				vc_state_free(b);
			}
			break;
		}
		st = vc_state_new(e, e->entries[ei]);
		if (!st) return 0;
		e->states_used++;
		st->pc = e->entries[ei];
		if (!queue_push(e, st)) {
			vc_state_free(st);
			return 0;
		}
		while (e->qhead < e->qtail) {
			VCState *cur = e->queue[e->qhead++];
			run_state(e, cur);
			vc_state_free(cur);
		}
	}
	if (e->nrecords)
		qsort(e->records, e->nrecords, sizeof(*e->records), record_compare);
	return e->oom ? 0 : 1;
}
