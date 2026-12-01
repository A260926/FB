/*
vcall_support.c

Input validation, span lookup, read-only loads, function/table lookup, state
management and record emission for the vcall resolver.
*/

#include "vcall_internal.h"

#include <stdlib.h>
#include <string.h>

int vc_add_u64(uint64_t a, uint64_t b, uint64_t *out)
{
	if (a > UINT64_MAX - b) return 0;
	*out = a + b;
	return 1;
}

int vc_add_s64(uint64_t a, int64_t b, uint64_t *out)
{
	if (b >= 0) return vc_add_u64(a, (uint64_t)b, out);
	if (a < (uint64_t)0 - (uint64_t)b) return 0;
	*out = a - ((uint64_t)0 - (uint64_t)b);
	return 1;
}

int vc_addsub_s64(uint64_t a, int64_t b, int is_sub, uint64_t *out)
{
	if (is_sub) {
		uint64_t mag;
		if (b >= 0) {
			if (a < (uint64_t)b) return 0;
			*out = a - (uint64_t)b;
			return 1;
		}
		mag = (uint64_t)0 - (uint64_t)b;
		return vc_add_u64(a, mag, out);
	}
	return vc_add_s64(a, b, out);
}

int vc_mul_u64(uint64_t a, uint64_t b, uint64_t *out)
{
	if (a != 0 && b > UINT64_MAX / a) return 0;
	*out = a * b;
	return 1;
}

int vc_find_span(VCEngine *e, uint64_t addr, uint64_t len, uint32_t kind,
                 uint32_t *span_index, uint64_t *offset)
{
	const uint32_t *list;
	uint32_t nlist;
	uint32_t lo = 0, hi;
	uint64_t end;
	if (len == 0 || !vc_add_u64(addr, len, &end)) return 0;
	if (kind == DISTORM_VCALL_SPAN_CODE) {
		list = e->code_spans;
		nlist = e->ncode_spans;
	} else if (kind == DISTORM_VCALL_SPAN_RODATA) {
		list = e->ro_spans;
		nlist = e->nro_spans;
	} else {
		return 0;
	}
	hi = nlist;
	/* Find the last span of this kind starting at or before addr. */
	while (lo < hi) {
		uint32_t mid = lo + (hi - lo) / 2;
		if (e->spans[list[mid]].va <= addr) lo = mid + 1;
		else hi = mid;
	}
	if (lo == 0) return 0;
	{
		uint32_t si = list[lo - 1];
		const VCSpan *sp = &e->spans[si];
		uint64_t span_end;
		if (!vc_add_u64(sp->va, sp->size, &span_end)) return 0;
		if (addr >= sp->va && end <= span_end) {
			if (span_index) *span_index = si;
			if (offset) *offset = addr - sp->va;
			return 1;
		}
	}
	return 0;
}

static void vc_source_fill(distorm_vcall_source *src, const VCSpan *sp,
                           uint64_t offset, uint64_t addr, uint32_t len)
{
	src->span_id = sp->id;
	src->length = len;
	src->offset = offset;
	src->address = addr;
}

int vc_read_ro(VCEngine *e, uint64_t addr, uint32_t len, uint64_t *value,
               distorm_vcall_source *src, uint32_t *diag)
{
	uint32_t si;
	uint64_t off;
	const VCSpan *sp;
	uint64_t v = 0;
	uint32_t i;
	if (!vc_find_span(e, addr, len, DISTORM_VCALL_SPAN_RODATA, &si, &off)) {
		*diag = DISTORM_VCALL_DIAG_VTABLE_DATA;
		return 0;
	}
	sp = &e->spans[si];
	for (i = 0; i < len; i++) {
		v |= (uint64_t)sp->bytes[off + i] << (8u * i);
	}
	*value = v;
	vc_source_fill(src, sp, off, addr, len);
	*diag = DISTORM_VCALL_DIAG_NONE;
	return 1;
}

/* Binary search over the sorted function array for an exact entry. */
int vc_find_func_entry(VCEngine *e, uint64_t addr, uint32_t *index)
{
	uint32_t lo = 0, hi = e->nfuncs;
	while (lo < hi) {
		uint32_t mid = lo + (hi - lo) / 2;
		if (e->funcs[mid].entry == addr) {
			*index = mid;
			return 1;
		}
		if (e->funcs[mid].entry < addr) lo = mid + 1;
		else hi = mid;
	}
	return 0;
}

/* Find the function whose half open range contains addr. */
int vc_find_func_addr(VCEngine *e, uint64_t addr, uint32_t *index)
{
	uint32_t lo = 0, hi = e->nfuncs;
	while (lo < hi) {
		uint32_t mid = lo + (hi - lo) / 2;
		if (addr < e->funcs[mid].entry) hi = mid;
		else if (addr >= e->funcs[mid].end) lo = mid + 1;
		else {
			*index = mid;
			return 1;
		}
	}
	return 0;
}

int vc_find_table(VCEngine *e, uint64_t ap, uint32_t *index)
{
	uint32_t lo = 0, hi = e->ntables;
	while (lo < hi) {
		uint32_t mid = lo + (hi - lo) / 2;
		if (e->tables[mid].ap == ap) {
			*index = mid;
			return 1;
		}
		if (e->tables[mid].ap < ap) lo = mid + 1;
		else hi = mid;
	}
	return 0;
}

int vc_is_thunk(VCEngine *e, uint64_t entry)
{
	uint32_t lo = 0, hi = e->nthunks;
	while (lo < hi) {
		uint32_t mid = lo + (hi - lo) / 2;
		if (e->thunks[mid] == entry) return 1;
		if (e->thunks[mid] < entry) lo = mid + 1;
		else hi = mid;
	}
	return 0;
}

int vc_find_insn(const VCFunc *f, uint64_t pc, uint32_t *index)
{
	uint32_t lo = 0, hi = f->count;
	while (lo < hi) {
		uint32_t mid = lo + (hi - lo) / 2;
		if (f->addr[mid] == pc) {
			*index = mid;
			return 1;
		}
		if (f->addr[mid] < pc) lo = mid + 1;
		else hi = mid;
	}
	return 0;
}

/* ---- state management ---- */

VCState *vc_state_new(VCEngine *e, uint64_t entry)
{
	VCState *st = (VCState *)calloc(1, sizeof(VCState));
	(void)e;
	if (!st) {
		e->oom = 1;
		return NULL;
	}
	st->entry = entry;
	st->reg[R_RDI].kind = VC_K_OBJ;
	st->reg[R_RDI].value = 0;
	return st;
}

void vc_state_free(VCState *st)
{
	if (!st) return;
	free(st->fields);
	free(st->frames);
	free(st->path);
	free(st);
}

VCState *vc_state_clone(VCEngine *e, const VCState *src)
{
	VCState *dst = (VCState *)calloc(1, sizeof(VCState));
	if (!dst) {
		e->oom = 1;
		return NULL;
	}
	*dst = *src;
	dst->fields = NULL;
	dst->frames = NULL;
	dst->path = NULL;
	if (src->nfields) {
		dst->fields = (VCField *)malloc(sizeof(VCField) * src->nfields);
		if (!dst->fields) goto fail;
		memcpy(dst->fields, src->fields, sizeof(VCField) * src->nfields);
		dst->capfields = src->nfields;
	}
	if (src->nframes) {
		dst->frames = (VCFrame *)malloc(sizeof(VCFrame) * src->nframes);
		if (!dst->frames) goto fail;
		memcpy(dst->frames, src->frames, sizeof(VCFrame) * src->nframes);
		dst->capframes = src->nframes;
	}
	if (src->npath) {
		dst->path = (distorm_vcall_path_step *)malloc(sizeof(distorm_vcall_path_step) * src->npath);
		if (!dst->path) goto fail;
		memcpy(dst->path, src->path, sizeof(distorm_vcall_path_step) * src->npath);
		dst->cappath = src->npath;
	}
	return dst;
fail:
	vc_state_free(dst);
	e->oom = 1;
	return NULL;
}

int vc_path_push(VCEngine *e, VCState *st, uint64_t pc, uint32_t branch)
{
	if (st->npath == st->cappath) {
		uint32_t ncap = st->cappath ? st->cappath * 2 : 8;
		distorm_vcall_path_step *np;
		if (ncap < st->cappath) {
			e->oom = 1;
			return 0;
		}
		np = (distorm_vcall_path_step *)realloc(st->path, sizeof(*np) * ncap);
		if (!np) {
			e->oom = 1;
			return 0;
		}
		st->path = np;
		st->cappath = ncap;
	}
	st->path[st->npath].pc = pc;
	st->path[st->npath].branch = branch;
	st->path[st->npath].reserved = 0;
	st->npath++;
	return 1;
}

/* ---- object field tracking ---- */

int vc_field_lookup(const VCState *st, uint64_t off, const VCField **out)
{
	uint32_t i;
	for (i = 0; i < st->nfields; i++) {
		if (st->fields[i].off == off) {
			*out = &st->fields[i];
			return 1;
		}
	}
	return 0;
}

static void vc_field_remove(VCState *st, uint32_t i)
{
	st->fields[i] = st->fields[st->nfields - 1];
	st->nfields--;
}

/*
 * A write of `width` bytes at object offset off.  Every known field whose
 * 8 byte footprint intersects the written range is invalidated, including a
 * field that is only partially overwritten.
 */
void vc_field_clobber(VCState *st, uint64_t off, uint64_t width)
{
	uint64_t wend, fend;
	uint32_t i = 0;
	if (width == 0) return;
	wend = off + width; /* caller guarantees off+width <= object_size */
	while (i < st->nfields) {
		uint64_t fo = st->fields[i].off;
		fend = fo + 8;
		if (fo < wend && off < fend) vc_field_remove(st, i);
		else i++;
	}
}

void vc_field_establish(VCEngine *e, VCState *st, uint64_t off, uint64_t value,
                        uint64_t write_pc, uint32_t table_plus1)
{
	VCField *f;
	uint32_t i;
	for (i = 0; i < st->nfields; i++) {
		if (st->fields[i].off == off) {
			st->fields[i].value = value;
			st->fields[i].write_pc = write_pc;
			st->fields[i].table = table_plus1;
			return;
		}
	}
	if (st->nfields == st->capfields) {
		uint32_t ncap = st->capfields ? st->capfields * 2 : 4;
		VCField *np;
		if (ncap < st->capfields) {
			e->oom = 1;
			return;
		}
		np = (VCField *)realloc(st->fields, sizeof(*np) * ncap);
		if (!np) {
			e->oom = 1;
			return;
		}
		st->fields = np;
		st->capfields = ncap;
	}
	f = &st->fields[st->nfields++];
	f->off = off;
	f->value = value;
	f->write_pc = write_pc;
	f->table = table_plus1;
}

/* ---- record emission ---- */

static void vc_vptr_from_reg(const VCReg *r, distorm_vcall_vptr *out)
{
	out->object_offset = r->field_off;
	out->write_pc = r->write_pc;
	out->read_pc = r->read_pc;
	out->value = r->value;
	out->table_index = r->has_prov ? r->table : DISTORM_VCALL_NO_TABLE;
	out->declared = r->has_prov ? r->declared : 0;
}

void vc_call_release(distorm_vcall_call *call)
{
	if (!call) return;
	free(call->thunks);
	free(call->thunk_levels);
	free(call->frames);
	memset(call, 0, sizeof(*call));
}

int vc_emit_record(VCEngine *e, VCState *st, uint32_t status, uint32_t diag,
                   uint64_t term_pc, const distorm_vcall_path_step *extra,
                   distorm_vcall_call *call)
{
	distorm_vcall_record *rec;
	uint32_t npath = st->npath + (extra ? 1u : 0u);
	if (e->nrecords == e->caprecords) {
		uint32_t ncap = e->caprecords ? e->caprecords * 2 : 8;
		distorm_vcall_record *np;
		if (ncap < e->caprecords) {
			e->oom = 1;
			return 0;
		}
		np = (distorm_vcall_record *)realloc(e->records, sizeof(*np) * ncap);
		if (!np) {
			e->oom = 1;
			return 0;
		}
		e->records = np;
		e->caprecords = ncap;
	}
	rec = &e->records[e->nrecords];
	memset(rec, 0, sizeof(*rec));
	rec->status = status;
	rec->diagnostic = diag;
	rec->entry = st->entry;
	rec->termination_pc = term_pc;
	if (npath) {
		rec->path = (distorm_vcall_path_step *)malloc(sizeof(*rec->path) * npath);
		if (!rec->path) {
			e->oom = 1;
			return 0;
		}
		if (st->npath) memcpy(rec->path, st->path, sizeof(*rec->path) * st->npath);
		if (extra) rec->path[st->npath] = *extra;
		rec->path_count = npath;
	}
	if (call) {
		rec->has_call = 1;
		rec->call = *call;
		/* Ownership moved into the record. */
		memset(call, 0, sizeof(*call));
	}
	e->nrecords++;
	return 1;
}

/* Copy a register's vptr provenance into the public shape (used in exec). */
void vc_vptr_export(const VCReg *r, distorm_vcall_vptr *out)
{
	vc_vptr_from_reg(r, out);
}
