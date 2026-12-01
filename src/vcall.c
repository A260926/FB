/*
vcall.c

Public entry points and input validation for the vcall resolver.  The heavy
lifting lives in vcall_support.c, vcall_thunk.c and vcall_exec.c.
*/

#include "vcall_internal.h"

#include <stdlib.h>
#include <string.h>

static int cmp_span(const void *pa, const void *pb)
{
	const VCSpan *a = (const VCSpan *)pa;
	const VCSpan *b = (const VCSpan *)pb;
	if (a->va != b->va) return a->va < b->va ? -1 : 1;
	return 0;
}

static int cmp_func(const void *pa, const void *pb)
{
	const VCFunc *a = (const VCFunc *)pa;
	const VCFunc *b = (const VCFunc *)pb;
	if (a->entry != b->entry) return a->entry < b->entry ? -1 : 1;
	return 0;
}

static int cmp_table(const void *pa, const void *pb)
{
	const VCTable *a = (const VCTable *)pa;
	const VCTable *b = (const VCTable *)pb;
	if (a->ap != b->ap) return a->ap < b->ap ? -1 : 1;
	return 0;
}

static int cmp_u64(const void *pa, const void *pb)
{
	uint64_t a = *(const uint64_t *)pa;
	uint64_t b = *(const uint64_t *)pb;
	if (a != b) return a < b ? -1 : 1;
	return 0;
}

static int validate_spans(VCEngine *e, const distorm_vcall_input *in)
{
	uint32_t i, j;
	for (i = 0; i < in->span_count; i++) {
		const distorm_vcall_span *s = &in->spans[i];
		if (!s->bytes || s->size == 0) return 0;
		if (s->kind != DISTORM_VCALL_SPAN_CODE &&
		    s->kind != DISTORM_VCALL_SPAN_RODATA) return 0;
		if (s->va > UINT64_MAX - s->size) return 0;
		e->spans[i].va = s->va;
		e->spans[i].size = s->size;
		e->spans[i].id = s->id;
		e->spans[i].kind = s->kind;
		e->spans[i].bytes = s->bytes;
	}
	/* Reject overlapping spans of the same kind; ids must be unique. */
	qsort(e->spans, e->nspans, sizeof(*e->spans), cmp_span);
	for (i = 0; i < in->span_count; i++) {
		for (j = i + 1; j < in->span_count; j++) {
			if (e->spans[j].va >= e->spans[i].va + e->spans[i].size) break;
			if (e->spans[j].kind == e->spans[i].kind) return 0;
		}
	}
	for (i = 0; i < in->span_count; i++)
		for (j = i + 1; j < in->span_count; j++)
			if (e->spans[i].id == e->spans[j].id) return 0;
	e->code_spans = (uint32_t *)calloc(in->span_count, sizeof(uint32_t));
	e->ro_spans = (uint32_t *)calloc(in->span_count, sizeof(uint32_t));
	if (!e->code_spans || !e->ro_spans) return 0;
	for (i = 0; i < e->nspans; i++) {
		if (e->spans[i].kind == DISTORM_VCALL_SPAN_CODE)
			e->code_spans[e->ncode_spans++] = i;
		else
			e->ro_spans[e->nro_spans++] = i;
	}
	return 1;
}

static int validate_functions(VCEngine *e, const distorm_vcall_input *in)
{
	uint32_t i;
	for (i = 0; i < in->function_count; i++) {
		const distorm_vcall_range *r = &in->functions[i];
		if (r->entry >= r->end) return 0;
		e->funcs[i].entry = r->entry;
		e->funcs[i].end = r->end;
		e->funcs[i].insn = NULL;
		e->funcs[i].addr = NULL;
		e->funcs[i].count = 0;
		e->funcs[i].state = 0;
	}
	qsort(e->funcs, e->nfuncs, sizeof(*e->funcs), cmp_func);
	for (i = 1; i < e->nfuncs; i++) {
		if (e->funcs[i - 1].end > e->funcs[i].entry) return 0;
	}
	return 1;
}

static int validate_tables(VCEngine *e, const distorm_vcall_input *in)
{
	uint32_t i;
	for (i = 0; i < in->vtable_count; i++) {
		const distorm_vcall_table *t = &in->vtables[i];
		uint64_t header_bytes, prefix_bytes, total;
		if (t->slot_count == 0) return 0;
		if (t->address_point == 0 || (t->address_point & 7u) != 0) return 0;
		if (t->vcall_prefix_count > UINT32_MAX / 8) return 0;
		header_bytes = 16;
		if (t->address_point < header_bytes) return 0;
		prefix_bytes = (uint64_t)t->vcall_prefix_count * 8;
		if (t->address_point < header_bytes + prefix_bytes) return 0;
		/* Descriptor bytes must be declared read-only data. */
		if (!vc_mul_u64(t->slot_count, 8, &total)) return 0;
		if (!vc_find_span(e, t->address_point, total, DISTORM_VCALL_SPAN_RODATA,
		                  &(uint32_t){0}, &(uint64_t){0})) return 0;
		if (!vc_find_span(e, t->address_point - 16, 16,
		                  DISTORM_VCALL_SPAN_RODATA, &(uint32_t){0}, &(uint64_t){0})) return 0;
		if (prefix_bytes &&
		    !vc_find_span(e, t->address_point - 16 - prefix_bytes, prefix_bytes,
		                  DISTORM_VCALL_SPAN_RODATA, &(uint32_t){0}, &(uint64_t){0})) return 0;
		e->tables[i].ap = t->address_point;
		e->tables[i].slots = t->slot_count;
		e->tables[i].prefix = t->vcall_prefix_count;
	}
	qsort(e->tables, e->ntables, sizeof(*e->tables), cmp_table);
	for (i = 1; i < in->vtable_count; i++) {
		const VCTable *prev = &e->tables[i - 1];
		const VCTable *cur = &e->tables[i];
		uint64_t prev_lo, prev_hi, cur_lo, cur_hi;
		if (prev->ap == cur->ap) return 0;
		prev_hi = prev->ap + (uint64_t)prev->slots * 8;
		cur_hi = cur->ap + (uint64_t)cur->slots * 8;
		prev_lo = prev->ap - 16 - (uint64_t)prev->prefix * 8;
		cur_lo = cur->ap - 16 - (uint64_t)cur->prefix * 8;
		if (prev_lo < cur_hi && cur_lo < prev_hi) return 0;
	}
	return 1;
}

static int validate_thunks(VCEngine *e, const distorm_vcall_input *in)
{
	uint32_t i;
	for (i = 0; i < in->thunk_count; i++) {
		if (!vc_find_func_entry(e, in->thunk_entries[i], &(uint32_t){0})) return 0;
		e->thunks[i] = in->thunk_entries[i];
	}
	qsort(e->thunks, e->nthunks, sizeof(*e->thunks), cmp_u64);
	for (i = 1; i < e->nthunks; i++)
		if (e->thunks[i - 1] == e->thunks[i]) return 0;
	return 1;
}

static int validate_entries(VCEngine *e, const distorm_vcall_input *in)
{
	uint32_t i;
	for (i = 0; i < in->entry_count; i++) {
		if (!vc_find_func_entry(e, in->entries[i], &(uint32_t){0})) return 0;
		e->entries[i] = in->entries[i];
	}
	qsort(e->entries, e->nentries, sizeof(*e->entries), cmp_u64);
	for (i = 1; i < e->nentries; i++)
		if (e->entries[i - 1] == e->entries[i]) return 0;
	return 1;
}

void distorm_vcalls_free(distorm_vcall_report *report)
{
	uint32_t i;
	if (!report) return;
	for (i = 0; i < report->record_count; i++) {
		distorm_vcall_record *r = &report->records[i];
		free(r->path);
		vc_call_release(&r->call);
	}
	free(report->records);
	free(report->spans);
	free(report->tables);
	free(report);
}

static void engine_release(VCEngine *e)
{
	uint32_t i;
	if (!e) return;
	for (i = 0; i < e->nfuncs; i++) {
		free(e->funcs[i].insn);
		free(e->funcs[i].addr);
	}
	free(e->spans);
	free(e->code_spans);
	free(e->ro_spans);
	free(e->funcs);
	free(e->tables);
	free(e->thunks);
	free(e->entries);
	free(e->records);
	free(e->queue);
	free(e);
}

int distorm_resolve_vcalls64(const distorm_vcall_input *input,
                             distorm_vcall_report **report)
{
	VCEngine *e;
	distorm_vcall_report *out;
	uint32_t i;

	if (report) *report = NULL;
	if (!input || !report) return 0;
	if (input->object_size == 0 || input->step_limit == 0 ||
	    input->state_limit == 0 || input->call_limit == 0 ||
	    input->thunk_limit == 0) return 0;
	if (input->span_count == 0 || input->entry_count == 0) return 0;
	if (input->span_count > 1000000u || input->function_count > 1000000u ||
	    input->vtable_count > 1000000u || input->thunk_count > 1000000u ||
	    input->entry_count > 1000000u) return 0;
	if (!input->spans || !input->functions || !input->entries) return 0;
	if (input->thunk_count && !input->thunk_entries) return 0;
	if (input->vtable_count && !input->vtables) return 0;
	if (input->function_count > 0 && !input->functions) return 0;

	e = (VCEngine *)calloc(1, sizeof(VCEngine));
	if (!e) return 0;
	e->object_size = input->object_size;
	e->step_limit = input->step_limit;
	e->state_limit = input->state_limit;
	e->call_limit = input->call_limit;
	e->thunk_limit = input->thunk_limit;
	e->nspans = input->span_count;
	e->nfuncs = input->function_count;
	e->ntables = input->vtable_count;
	e->nthunks = input->thunk_count;
	e->nentries = input->entry_count;

	if (e->nspans) e->spans = (VCSpan *)calloc(e->nspans, sizeof(VCSpan));
	if (e->nfuncs) e->funcs = (VCFunc *)calloc(e->nfuncs, sizeof(VCFunc));
	if (e->ntables) e->tables = (VCTable *)calloc(e->ntables, sizeof(VCTable));
	if (e->nthunks) e->thunks = (uint64_t *)calloc(e->nthunks, sizeof(uint64_t));
	if (e->nentries) e->entries = (uint64_t *)calloc(e->nentries, sizeof(uint64_t));
	if ((e->nspans && !e->spans) || (e->nfuncs && !e->funcs) ||
	    (e->ntables && !e->tables) || (e->nthunks && !e->thunks) ||
	    (e->nentries && !e->entries)) {
		engine_release(e);
		return 0;
	}

	{
		int vs = validate_spans(e, input);
		int vf = vs ? validate_functions(e, input) : 0;
		int vt = vf ? validate_tables(e, input) : 0;
		int vk = vt ? validate_thunks(e, input) : 0;
		int ve = vk ? validate_entries(e, input) : 0;
		if (!ve) {
			engine_release(e);
			return 0;
		}
	}

	if (!vc_run(e)) {
		engine_release(e);
		return 0;
	}

	out = (distorm_vcall_report *)calloc(1, sizeof(distorm_vcall_report));
	if (!out) {
		engine_release(e);
		return 0;
	}
	out->record_count = e->nrecords;
	out->span_count = e->nspans;
	out->table_count = e->ntables;
	out->steps_used = e->steps_used;
	out->states_used = e->states_used;
	out->thunks_used = e->thunks_used;
	out->peak_call_depth = e->peak_depth;
	out->records = e->records;
	e->records = NULL;
	e->nrecords = 0;
	if (e->nspans) {
		out->spans = (distorm_vcall_span_info *)calloc(e->nspans, sizeof(*out->spans));
		if (!out->spans) goto fail_report;
		for (i = 0; i < e->nspans; i++) {
			out->spans[i].id = e->spans[i].id;
			out->spans[i].kind = e->spans[i].kind;
			out->spans[i].va = e->spans[i].va;
			out->spans[i].size = e->spans[i].size;
		}
	}
	if (e->ntables) {
		out->tables = (distorm_vcall_table_info *)calloc(e->ntables, sizeof(*out->tables));
		if (!out->tables) goto fail_report;
		for (i = 0; i < e->ntables; i++) {
			out->tables[i].address_point = e->tables[i].ap;
			out->tables[i].slot_count = e->tables[i].slots;
			out->tables[i].vcall_prefix_count = e->tables[i].prefix;
		}
	}
	engine_release(e);
	*report = out;
	return 1;

fail_report:
	distorm_vcalls_free(out);
	engine_release(e);
	return 0;
}
