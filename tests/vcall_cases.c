/*
tests/vcall_cases.c

Registered TASK_CHECK cases for the vcall resolver.  No main(); the runner in
task_support/driver.c invokes the registered cases by group.

Every case builds benign machine code and read-only table bytes in local
buffers, then calls the public distorm_resolve_vcalls64() /
distorm_vcalls_free() interface.  The buffers are released before each
assertion so the cases also prove the report is self contained.
*/

#include "task_support/check.h"
#include "include/vcall.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* ---- builders ---- */

#define CODE_MAX 512
#define RO_MAX 512
#define MAX_SPANS 8
#define MAX_FUNCS 12
#define MAX_TABLES 4
#define MAX_THUNKS 6
#define MAX_ENTRIES 4

typedef struct {
	uint8_t code[CODE_MAX];
	int nc;
	uint8_t ro[RO_MAX];
	int nr;
	distorm_vcall_span spans[MAX_SPANS];
	int ns;
	distorm_vcall_range funcs[MAX_FUNCS];
	int nf;
	distorm_vcall_table tables[MAX_TABLES];
	int nt;
	uint64_t thunks[MAX_THUNKS];
	int nk;
	uint64_t entries[MAX_ENTRIES];
	int ne;
	uint64_t code_va;
	uint64_t ro_va;
	uint64_t object_size;
	uint64_t step_limit, state_limit, call_limit, thunk_limit;
	distorm_vcall_report *report;
} Builder;

static void b_init(Builder *b, uint64_t code_va, uint64_t ro_va)
{
	memset(b, 0, sizeof(*b));
	b->code_va = code_va;
	b->ro_va = ro_va;
	b->object_size = 0x100;
	b->step_limit = 10000;
	b->state_limit = 256;
	b->call_limit = 16;
	b->thunk_limit = 8;
}

static uint64_t b_here(const Builder *b) { return b->code_va + (uint64_t)b->nc; }

static void b_byte(Builder *b, unsigned v) { b->code[b->nc++] = (uint8_t)v; }
static void b_dword(Builder *b, unsigned v)
{
	b_byte(b, v & 0xff); b_byte(b, (v >> 8) & 0xff);
	b_byte(b, (v >> 16) & 0xff); b_byte(b, (v >> 24) & 0xff);
}
static void b_qword(Builder *b, uint64_t v)
{
	b_dword(b, (unsigned)v); b_dword(b, (unsigned)(v >> 32));
}

/* lea reg64, [rip + disp] reaching absolute address target. */
static void b_lea_rip(Builder *b, unsigned reg, uint64_t target)
{
	uint64_t next = b_here(b) + 7;
	b_byte(b, 0x48); b_byte(b, 0x8d); b_byte(b, 0x05 | ((reg & 7) << 3));
	b_dword(b, (unsigned)(target - next));
}
static void b_lea_rdi_disp(Builder *b, int disp)
{
	b_byte(b, 0x48); b_byte(b, 0x8d); b_byte(b, 0x7f); b_byte(b, (unsigned char)disp);
}
static void b_add_rdi_imm(Builder *b, int imm)
{
	b_byte(b, 0x48); b_byte(b, 0x83); b_byte(b, 0xc7); b_byte(b, (unsigned char)imm);
}
static void b_sub_rdi_imm(Builder *b, int imm)
{
	b_byte(b, 0x48); b_byte(b, 0x83); b_byte(b, 0xef); b_byte(b, (unsigned char)imm);
}
static void b_mov_rax_rdi(Builder *b)
{
	b_byte(b, 0x48); b_byte(b, 0x8b); b_byte(b, 0x07);
}
static void b_mov_rdi_rax(Builder *b)
{
	b_byte(b, 0x48); b_byte(b, 0x89); b_byte(b, 0x07);
}
/* scratch is 0(rax) 1(rcx) 2(rdx); mov scratch,[rdi] */
static void b_mov_scratch_rdi(Builder *b, unsigned scratch)
{
	b_byte(b, 0x48); b_byte(b, 0x8b); b_byte(b, 0x07 | ((scratch & 7) << 3));
}
/* mov scratch,[scratch + disp8] */
static void b_mov_scratch_disp(Builder *b, unsigned scratch, int disp)
{
	b_byte(b, 0x48); b_byte(b, 0x8b);
	b_byte(b, 0x40 | ((scratch & 7) << 3) | (scratch & 7));
	b_byte(b, (unsigned char)disp);
}
/* add rdi, scratch */
static void b_add_rdi_scratch(Builder *b, unsigned scratch)
{
	b_byte(b, 0x48); b_byte(b, 0x01); b_byte(b, 0xc7 | ((scratch & 7) << 3));
}
/* add rdi,[scratch + disp8] : opcode 03 /r, reg=rdi, r/m=scratch */
static void b_add_rdi_mem(Builder *b, unsigned scratch, int disp)
{
	b_byte(b, 0x48); b_byte(b, 0x03);
	b_byte(b, 0x40 | (7u << 3) | (scratch & 7));
	b_byte(b, (unsigned char)disp);
}
static void b_call_reg(Builder *b, unsigned reg)
{
	b_byte(b, 0xff); b_byte(b, 0x10 | ((reg & 7) << 3)); /* call [reg] */
}
static void b_call_rreg(Builder *b, unsigned reg)
{
	b_byte(b, 0xff); b_byte(b, 0xd0 | (reg & 7));        /* call reg64 */
}
static void b_call_mem(Builder *b, unsigned reg, int disp)
{
	b_byte(b, 0xff); b_byte(b, 0x50 | ((reg & 7) << 3)); b_byte(b, (unsigned char)disp);
}
static void b_jmp_reg(Builder *b, unsigned reg)
{
	b_byte(b, 0xff); b_byte(b, 0x20 | ((reg & 7) << 3));
}
static void b_ret(Builder *b) { b_byte(b, 0xc3); }
static void b_nop(Builder *b) { b_byte(b, 0x90); }
static void b_store_byte(Builder *b, int disp, unsigned value)
{
	b_byte(b, 0xc6); b_byte(b, 0x47); b_byte(b, (unsigned char)disp);
	b_byte(b, value & 0xff);
}
static void b_store_dword(Builder *b, int disp, unsigned value)
{
	b_byte(b, 0xc7); b_byte(b, 0x47); b_byte(b, (unsigned char)disp); b_dword(b, value);
}
static void b_store_qword_imm(Builder *b, int disp, uint64_t value)
{
	/* mov qword [rdi+disp], imm32 sign extended is enough for our addresses */
	b_byte(b, 0x48); b_byte(b, 0xc7); b_byte(b, 0x47);
	b_byte(b, (unsigned char)disp); b_dword(b, (unsigned)value);
}
static void b_call_rel(Builder *b, uint64_t target)
{
	uint64_t next = b_here(b) + 5;
	b_byte(b, 0xe8); b_dword(b, (unsigned)(target - next));
}
static void b_jmp_rel(Builder *b, uint64_t target)
{
	uint64_t next = b_here(b) + 5;
	b_byte(b, 0xe9); b_dword(b, (unsigned)(target - next));
}
static void b_jcc_rel8(Builder *b, unsigned opcode, uint64_t target)
{
	uint64_t next = b_here(b) + 2;
	b_byte(b, opcode); b_byte(b, (unsigned char)(target - next));
}
static void b_test_rax(Builder *b)
{
	/* cmp rax, 0 : a 64 bit GPR/immediate condition generator. */
	b_byte(b, 0x48); b_byte(b, 0x83); b_byte(b, 0xf8); b_byte(b, 0x00);
}

/* rodata 8 byte writer at byte offset off inside ro[] */
static void b_ro64(Builder *b, int off, uint64_t value)
{
	int i;
	for (i = 0; i < 8; i++) b->ro[off + i] = (uint8_t)(value >> (8 * i));
}

static void b_code_span(Builder *b, uint32_t id)
{
	distorm_vcall_span *s = &b->spans[b->ns++];
	s->id = id;
	s->kind = DISTORM_VCALL_SPAN_CODE;
	s->bytes = b->code;
	s->va = b->code_va;
	s->size = (uint64_t)b->nc;
}
static void b_ro_span(Builder *b, uint32_t id, uint64_t va, uint64_t size)
{
	distorm_vcall_span *s = &b->spans[b->ns++];
	s->id = id;
	s->kind = DISTORM_VCALL_SPAN_RODATA;
	s->bytes = b->ro;
	s->va = va;
	s->size = size;
}
static void b_func(Builder *b, uint64_t entry, uint64_t end)
{
	b->funcs[b->nf].entry = entry;
	b->funcs[b->nf].end = end;
	b->nf++;
}
static void b_table(Builder *b, uint64_t ap, unsigned slots, unsigned prefix)
{
	b->tables[b->nt].address_point = ap;
	b->tables[b->nt].slot_count = slots;
	b->tables[b->nt].vcall_prefix_count = prefix;
	b->nt++;
}
static void b_thunk(Builder *b, uint64_t entry) { b->thunks[b->nk++] = entry; }
static void b_entry(Builder *b, uint64_t entry) { b->entries[b->ne++] = entry; }

static int b_run(Builder *b)
{
	distorm_vcall_input in;
	memset(&in, 0, sizeof(in));
	in.spans = b->spans;
	in.span_count = (uint32_t)b->ns;
	in.functions = b->funcs;
	in.function_count = (uint32_t)b->nf;
	in.vtables = b->tables;
	in.vtable_count = (uint32_t)b->nt;
	in.thunk_entries = b->thunks;
	in.thunk_count = (uint32_t)b->nk;
	in.entries = b->entries;
	in.entry_count = (uint32_t)b->ne;
	in.object_size = b->object_size;
	in.step_limit = b->step_limit;
	in.state_limit = b->state_limit;
	in.call_limit = b->call_limit;
	in.thunk_limit = b->thunk_limit;
	if (b->report) {
		distorm_vcalls_free(b->report);
		b->report = NULL;
	}
	return distorm_resolve_vcalls64(&in, &b->report);
}

/* ====================================================================== */
/* fields                                                                 */
/* ====================================================================== */

/* A declared address point stored into the object establishes a vptr field;
 * the later call through it must retain field offset, write and read PCs. */
static int case_field_provenance(void)
{
	Builder b;
	uint64_t entry;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);       /* rax = address point */
	b_mov_rdi_rax(&b);              /* [rdi + 0] = rax */
	b_mov_rax_rdi(&b);              /* rax = [rdi + 0] */
	b_call_reg(&b, 0);              /* call [rax + 0] */
	b_ret(&b);
	{
		uint64_t call_pc = b.code_va + 13;
		uint64_t write_pc = b.code_va + 7;
		uint64_t read_pc = b.code_va + 10;
		(void)call_pc;
		b_ro64(&b, 8, 0);          /* AP-16 offset-to-top for this offset 0 */
		b_ro64(&b, 16, 0x1234);    /* AP-8 opaque RTTI */
		b_ro64(&b, 24, 0x1500);    /* slot 0 */
		b_code_span(&b, 10);
		b_ro_span(&b, 20, 0x2000, 0x40);
		b_func(&b, entry, b.code_va + (uint64_t)b.nc);
		b_func(&b, 0x1500, 0x1501);
		b_table(&b, 0x2018, 1, 0);
		b_entry(&b, entry);
		TASK_CHECK(b_run(&b));
		TASK_CHECK(b.report->record_count == 1);
		TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_RESOLVED);
		TASK_CHECK(b.report->records[0].has_call);
		TASK_CHECK(b.report->records[0].call.vptr.object_offset == 0);
		TASK_CHECK(b.report->records[0].call.vptr.write_pc == write_pc);
		TASK_CHECK(b.report->records[0].call.vptr.read_pc == read_pc);
		TASK_CHECK(b.report->records[0].call.vptr.value == 0x2018);
		TASK_CHECK(b.report->records[0].call.vptr.table_index == 0);
		TASK_CHECK(b.report->records[0].call.slot.index == 0);
		TASK_CHECK(b.report->records[0].call.slot.value == 0x1500);
		TASK_CHECK(b.report->records[0].call.slot.source.span_id == 20);
		TASK_CHECK(b.report->records[0].call.slot.source.offset == 24);
		TASK_CHECK(b.report->records[0].call.slot.source.length == 8);
		TASK_CHECK(b.report->records[0].call.header.offset_to_top == 0);
		TASK_CHECK(b.report->records[0].call.header.rtti == 0x1234);
		TASK_CHECK(b.report->records[0].call.header.offset_to_top_source.span_id == 20);
		TASK_CHECK(b.report->records[0].call.header.offset_to_top_source.offset == 8);
		TASK_CHECK(b.report->records[0].call.final_target == 0x1500);
		TASK_CHECK(b.report->records[0].call.this_before == 0);
		TASK_CHECK(b.report->records[0].call.this_after == 0);
	}
	distorm_vcalls_free(b.report);
	return 0;
}

/* An immediate or unproven register vptr must not be reported as resolved. */
static int case_field_unknown_value(void)
{
	Builder b;
	uint64_t entry;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_byte(&b, 0x48); b_byte(&b, 0xb8); b_qword(&b, 0x2018); /* mov rax,imm64 */
	b_call_reg(&b, 0);                                       /* call [rax] */
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1500);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_UNRESOLVED);
	TASK_CHECK(!b.report->records[0].has_call);
	distorm_vcalls_free(b.report);
	return 0;
}

/* A narrow object write invalidates the intersecting vptr field; the same
 * narrow write outside the field footprint must not. */
static int case_field_narrow_store(void)
{
	Builder b;
	uint64_t entry, helper;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_call_rel(&b, 0x1010);          /* call helper */
	b_store_byte(&b, 0, 0);          /* mov byte [rdi],0 : clobbers field 0 */
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	while (b_here(&b) < 0x1010) b_nop(&b);
	helper = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1500);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, helper);
	b_func(&b, helper, b.code_va + (uint64_t)b.nc);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_UNRESOLVED);

	/* Rebuild with the byte store landing in an unrelated field. */
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_call_rel(&b, 0x1010);
	b_store_byte(&b, 0x40, 0);       /* outside field 0 */
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	while (b_here(&b) < 0x1010) b_nop(&b);
	helper = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1500);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, helper);
	b_func(&b, helper, b.code_va + (uint64_t)b.nc);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_RESOLVED);
	TASK_CHECK(b.report->records[0].call.vptr.object_offset == 0);
	distorm_vcalls_free(b.report);
	return 0;
}

/* An 8 byte overwrite by a non-declared value removes the provenance. */
static int case_field_overwrite(void)
{
	Builder b;
	uint64_t entry, helper;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_call_rel(&b, 0x1010);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	while (b_here(&b) < 0x1010) b_nop(&b);
	helper = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_store_qword_imm(&b, 0, 0x3000); /* overwrite with a non-table value */
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1500);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, helper);
	b_func(&b, helper, b.code_va + (uint64_t)b.nc);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_UNRESOLVED);
	distorm_vcalls_free(b.report);
	return 0;
}

/* Wrong offset-to-top for the object offset is malformed, never resolved. */
static int case_field_offset_to_top(void)
{
	Builder b;
	uint64_t entry;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	b_ro64(&b, 8, (uint64_t)(int64_t)-8); /* object offset 0, header says -8 */
	b_ro64(&b, 16, 0);
	b_ro64(&b, 24, 0x1500);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_MALFORMED);
	TASK_CHECK(b.report->records[0].diagnostic == DISTORM_VCALL_DIAG_OFFSET_TO_TOP);
	distorm_vcalls_free(b.report);
	return 0;
}

/* A slot index outside the declared slot count is rejected. */
static int case_field_slot_bounds(void)
{
	Builder b;
	uint64_t entry;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_mem(&b, 0, 8);            /* call [rax + 8], slot 1 of a 1 slot table */
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1500);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_MALFORMED);
	TASK_CHECK(b.report->records[0].diagnostic == DISTORM_VCALL_DIAG_BAD_SLOT);
	distorm_vcalls_free(b.report);
	return 0;
}

/* A slot target that is not a declared function entry is malformed. */
static int case_field_slot_target(void)
{
	Builder b;
	uint64_t entry;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1600);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_MALFORMED);
	TASK_CHECK(b.report->records[0].diagnostic == DISTORM_VCALL_DIAG_BAD_TARGET);
	distorm_vcalls_free(b.report);
	return 0;
}

/* The same target reached from two distinct entries must produce two records,
 * each with its own field provenance and read PC. */
static int case_field_two_entries(void)
{
	Builder b;
	uint64_t e1, e2;
	b_init(&b, 0x1000, 0x2000);
	e1 = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	e2 = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1500);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, e1, e2);
	b_func(&b, e2, b.code_va + (uint64_t)b.nc);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, e1);
	b_entry(&b, e2);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 2);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_RESOLVED);
	TASK_CHECK(b.report->records[1].status == DISTORM_VCALL_RESOLVED);
	TASK_CHECK(b.report->records[0].entry == e1);
	TASK_CHECK(b.report->records[1].entry == e2);
	TASK_CHECK(b.report->records[0].call.call_pc != b.report->records[1].call.call_pc);
	TASK_CHECK(b.report->records[0].call.slot.source.offset == 24);
	TASK_CHECK(b.report->records[1].call.slot.source.offset == 24);
	distorm_vcalls_free(b.report);
	return 0;
}

/* A non-declared overlapping slot read (raw code pointer) is not a vcall. */
static int case_field_raw_pointer(void)
{
	Builder b;
	uint64_t entry;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_lea_rip(&b, 0, 0x2020);        /* lea rax,[slot0] */
	b_mov_rax_rdi(&b);               /* [rdi]=slot address */
	b_mov_rax_rdi(&b);               /* rax = [rdi] = pointer to slot bytes */
	b_call_reg(&b, 0);               /* call into read-only data: unresolved */
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1500);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_UNRESOLVED);
	distorm_vcalls_free(b.report);
	return 0;
}

/* ====================================================================== */
/* contexts                                                               */
/* ====================================================================== */

/* Conditional branches keep independent object fields and this.  Both arms
 * store a declared address point, so both calls resolve independently. */
static int case_ctx_branch_independent(void)
{
	Builder b;
	uint64_t entry = 0x1000, jz, jmp_have, zero, have;
	b_init(&b, 0x1000, 0x2000);
	b_mov_rax_rdi(&b);
	b_test_rax(&b);
	jz = b_here(&b) + 1;
	b_jcc_rel8(&b, 0x74, 0);          /* je zero, patched below */
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	jmp_have = b_here(&b) + 1;
	b_jmp_rel(&b, 0);                 /* jmp have, patched below */
	zero = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	have = b_here(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	/* patch the relative displacements */
	{
		size_t o = (size_t)(jz - b.code_va);
		b.code[o] = (uint8_t)(zero - (jz + 1));
		o = (size_t)(jmp_have - b.code_va);
		{
			uint64_t next = jmp_have + 4;
			unsigned d = (unsigned)(have - next);
			b.code[o] = d & 0xff; b.code[o + 1] = (d >> 8) & 0xff;
			b.code[o + 2] = (d >> 16) & 0xff; b.code[o + 3] = (d >> 24) & 0xff;
		}
	}
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1500);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 2);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_RESOLVED);
	TASK_CHECK(b.report->records[1].status == DISTORM_VCALL_RESOLVED);
	TASK_CHECK(b.report->records[0].call.vptr.write_pc != b.report->records[1].call.vptr.write_pc);
	TASK_CHECK(b.report->records[0].call.vptr.object_offset == 0);
	TASK_CHECK(b.report->records[1].call.vptr.object_offset == 0);
	/* Paths differ only in which side of the conditional they took. */
	TASK_CHECK(b.report->records[0].path_count >= 3);
	TASK_CHECK(b.report->records[1].path_count >= 3);
	distorm_vcalls_free(b.report);
	return 0;
}

/* An arm that advances this (byte offset) then calls must not let the other
 * arm's this leak through the join. */
static int case_ctx_branch_this(void)
{
	Builder b;
	uint64_t entry = 0x1000, jz, jmp_have, zero, have;
	b_init(&b, 0x1000, 0x2000);
	b_mov_rax_rdi(&b);
	b_test_rax(&b);
	jz = b_here(&b) + 1;
	b_jcc_rel8(&b, 0x74, 0);
	/* nonzero arm advances this by 16 and stores ap2 */
	b_lea_rdi_disp(&b, 16);
	b_lea_rip(&b, 0, 0x2118);
	b_mov_rdi_rax(&b);
	jmp_have = b_here(&b) + 1;
	b_jmp_rel(&b, 0);
	zero = b_here(&b);
	/* zero arm stores ap1 at offset 0 */
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	have = b_here(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	{
		size_t o = (size_t)(jz - b.code_va);
		b.code[o] = (uint8_t)(zero - (jz + 1));
		o = (size_t)(jmp_have - b.code_va);
		{
			uint64_t next = jmp_have + 4;
			unsigned d = (unsigned)(have - next);
			b.code[o] = d & 0xff; b.code[o + 1] = (d >> 8) & 0xff;
			b.code[o + 2] = (d >> 16) & 0xff; b.code[o + 3] = (d >> 24) & 0xff;
		}
	}
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1500);      /* AP 0x2018 */
	b_ro64(&b, 0x118 - 16, (uint64_t)(int64_t)-16);                    /* AP 0x2118 */
	b_ro64(&b, 0x118 - 8, 0);
	b_ro64(&b, 0x118, 0x1500);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x140);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 1, 0);
	b_table(&b, 0x2118, 1, 0);
	b_entry(&b, entry);
	{
		const distorm_vcall_record *r0, *r1;
		TASK_CHECK(b_run(&b));
		TASK_CHECK(b.report->record_count == 2);
		unsigned i;
		r0 = r1 = NULL;
		for (i = 0; i < b.report->record_count; i++) {
			const distorm_vcall_record *q = &b.report->records[i];
			if (!q->has_call) continue;
			if (q->call.this_before == 0) r0 = q;
			else if (q->call.this_before == 16) r1 = q;
		}
		TASK_CHECK(r0 != NULL);
		TASK_CHECK(r1 != NULL);
		TASK_CHECK(r0->status == DISTORM_VCALL_RESOLVED);
		TASK_CHECK(r1->status == DISTORM_VCALL_RESOLVED);
		TASK_CHECK(r0->call.this_before == 0);
		TASK_CHECK(r1->call.this_before == 16);
		TASK_CHECK(r0->call.vptr.object_offset == 0);
		TASK_CHECK(r1->call.vptr.object_offset == 16);
		TASK_CHECK(r0->call.vptr.value == 0x2018);
		TASK_CHECK(r1->call.vptr.value == 0x2118);
		TASK_CHECK(r0->call.vptr.write_pc != r1->call.vptr.write_pc);
	}
	distorm_vcalls_free(b.report);
	return 0;
}

/* A direct call's callee modifies object fields and registers; the changes
 * must survive the matching RET.  A mismatched this then makes the call
 * unresolved rather than silently resolved. */
static int case_ctx_call_return(void)
{
	Builder b;
	uint64_t entry, helper;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_call_rel(&b, 0x1010);          /* call helper */
	b_mov_rax_rdi(&b);               /* rax = [rdi] */
	b_call_reg(&b, 0);               /* call [rax] */
	b_ret(&b);
	while (b_here(&b) < 0x1010) b_nop(&b);
	helper = b_here(&b);
	b_lea_rdi_disp(&b, 16);          /* this becomes O+16 */
	b_lea_rip(&b, 0, 0x2028);        /* address point for offset 16 */
	b_mov_rdi_rax(&b);               /* [O+16] = ap */
	b_ret(&b);
	b_ro64(&b, 0x18, (uint64_t)(int64_t)-16); /* AP-16 offset-to-top */
	b_ro64(&b, 0x20, 0);                      /* AP-8 RTTI */
	b_ro64(&b, 0x28, 0x1500);                 /* slot 0 */
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x80);
	b_func(&b, entry, helper);
	b_func(&b, helper, b.code_va + (uint64_t)b.nc);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2028, 1, 0);
	b_entry(&b, entry);
	{
		TASK_CHECK(b_run(&b));
		TASK_CHECK(b.report->record_count == 1);
		TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_RESOLVED);
		TASK_CHECK(b.report->records[0].call.frame_count == 0);
		TASK_CHECK(b.report->records[0].call.this_before == 16);
		TASK_CHECK(b.report->records[0].call.vptr.object_offset == 16);
		TASK_CHECK(b.report->records[0].call.vptr.value == 0x2028);
	}
	distorm_vcalls_free(b.report);
	return 0;
}

/* A top-level RET with no matching frame ends the path without inventing a
 * virtual dispatch, and reports no call evidence. */
static int case_ctx_top_level_ret(void)
{
	Builder b;
	uint64_t entry;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_ret(&b);
	b_code_span(&b, 1);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_UNRESOLVED);
	TASK_CHECK(!b.report->records[0].has_call);
	TASK_CHECK(b.report->records[0].diagnostic == DISTORM_VCALL_DIAG_NO_VCALL);
	distorm_vcalls_free(b.report);
	return 0;
}

/* Unknown indirect CALLs end unresolved and do not assume a return. */
static int case_ctx_unknown_indirect(void)
{
	Builder b;
	uint64_t entry;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_call_rreg(&b, 1);               /* call rcx, never written */
	b_ret(&b);
	b_code_span(&b, 1);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_UNRESOLVED);
	TASK_CHECK(!b.report->records[0].has_call);
	distorm_vcalls_free(b.report);
	return 0;
}

/* State budget exhaustion is reported as budget, not resolved. */
static int case_ctx_state_budget(void)
{
	Builder b;
	uint64_t entry = 0x1000, jz, jmp_have, zero, have;
	b_init(&b, 0x1000, 0x2000);
	b.state_limit = 1;               /* only the initial state */
	b_mov_rax_rdi(&b);
	b_test_rax(&b);
	jz = b_here(&b) + 1;
	b_jcc_rel8(&b, 0x74, 0);
	b_nop(&b);
	jmp_have = b_here(&b) + 1;
	b_jmp_rel(&b, 0);
	zero = b_here(&b);
	b_nop(&b);
	have = b_here(&b);
	b_ret(&b);
	{
		size_t o = (size_t)(jz - b.code_va);
		b.code[o] = (uint8_t)(zero - (jz + 1));
		o = (size_t)(jmp_have - b.code_va);
		{
			uint64_t next = jmp_have + 4;
			unsigned d = (unsigned)(have - next);
			b.code[o] = d & 0xff; b.code[o + 1] = (d >> 8) & 0xff;
			b.code[o + 2] = (d >> 16) & 0xff; b.code[o + 3] = (d >> 24) & 0xff;
		}
	}
	b_code_span(&b, 1);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count >= 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_BUDGET);
	TASK_CHECK(b.report->records[0].diagnostic == DISTORM_VCALL_DIAG_BUDGET_STATES);
	distorm_vcalls_free(b.report);
	return 0;
}

/* A step limit of one allows the pre-decode of the entry but not its first
 * interpreted instruction, so the path is budget limited. */
static int case_ctx_step_budget(void)
{
	Builder b;
	uint64_t entry;
	b_init(&b, 0x1000, 0x2000);
	b.step_limit = 1;
	entry = b_here(&b);
	b_nop(&b);
	b_nop(&b);
	b_ret(&b);
	b_code_span(&b, 1);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_BUDGET);
	TASK_CHECK(b.report->records[0].diagnostic == DISTORM_VCALL_DIAG_BUDGET_STEPS);
	distorm_vcalls_free(b.report);
	return 0;
}

/* Input arrays in any order must produce the same report. */
static int case_ctx_input_order(void)
{
	Builder b;
	uint64_t e1, e2;
	uint32_t i, first_count;
	uint64_t first_pcs[4];
	uint32_t first_slots[4];
	b_init(&b, 0x1000, 0x2000);
	e1 = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	e2 = b_here(&b);
	b_lea_rip(&b, 0, 0x2118);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1500);
	b_ro64(&b, 0x118 - 16, 0); b_ro64(&b, 0x118 - 8, 0); b_ro64(&b, 0x118, 0x1500);
	b_code_span(&b, 30);
	b_ro_span(&b, 40, 0x2000, 0x140);
	b_func(&b, e1, e2);
	b_func(&b, e2, b.code_va + (uint64_t)b.nc);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2118, 1, 0);       /* deliberately out of address order */
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, e2);                 /* deliberately out of address order */
	b_entry(&b, e1);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 2);
	TASK_CHECK(b.report->table_count == 2);
	TASK_CHECK(b.report->tables[0].address_point == 0x2018);
	TASK_CHECK(b.report->tables[1].address_point == 0x2118);
	first_count = b.report->record_count;
	for (i = 0; i < first_count; i++) {
		first_pcs[i] = b.report->records[i].call.call_pc;
		first_slots[i] = b.report->records[i].call.slot.source.offset;
	}
	distorm_vcalls_free(b.report);
	b.report = NULL;
	/* Reverse every input array and confirm identical output. */
	{
		distorm_vcall_span s0 = b.spans[0], s1 = b.spans[1];
		distorm_vcall_range f0 = b.funcs[0], f1 = b.funcs[1], f2 = b.funcs[2];
		distorm_vcall_table t0 = b.tables[0], t1 = b.tables[1];
		uint64_t e0 = b.entries[0], e1v = b.entries[1];
		b.spans[0] = s1; b.spans[1] = s0;
		b.funcs[0] = f2; b.funcs[1] = f1; b.funcs[2] = f0;
		b.tables[0] = t1; b.tables[1] = t0;
		b.entries[0] = e1v; b.entries[1] = e0;
	}
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == first_count);
	TASK_CHECK(b.report->tables[0].address_point == 0x2018);
	TASK_CHECK(b.report->tables[1].address_point == 0x2118);
	for (i = 0; i < first_count; i++) {
		TASK_CHECK(b.report->records[i].call.call_pc == first_pcs[i]);
		TASK_CHECK(b.report->records[i].call.slot.source.offset == first_slots[i]);
		TASK_CHECK(b.report->records[i].status == DISTORM_VCALL_RESOLVED);
	}
	distorm_vcalls_free(b.report);
	return 0;
}

/* Input validation: zero limits and overlapping functions are rejected with a
 * NULL report and no residual state. */
static int case_ctx_invalid_input(void)
{
	Builder b;
	uint64_t entry;
	distorm_vcall_input in;
	distorm_vcall_report *rep = (distorm_vcall_report *)(uintptr_t)1;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_ret(&b);
	b_code_span(&b, 1);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc); /* duplicate/overlap */
	b_entry(&b, entry);
	memset(&in, 0, sizeof(in));
	in.spans = b.spans; in.span_count = (uint32_t)b.ns;
	in.functions = b.funcs; in.function_count = (uint32_t)b.nf;
	in.entries = b.entries; in.entry_count = (uint32_t)b.ne;
	in.object_size = 0; in.step_limit = 10; in.state_limit = 10;
	in.call_limit = 4; in.thunk_limit = 4;
	TASK_CHECK(!distorm_resolve_vcalls64(&in, &rep));
	TASK_CHECK(rep == NULL);
	in.object_size = 0x40;
	in.step_limit = 0;
	TASK_CHECK(!distorm_resolve_vcalls64(&in, &rep));
	TASK_CHECK(rep == NULL);
	in.step_limit = 10;
	in.function_count = 1;
	TASK_CHECK(distorm_resolve_vcalls64(&in, &rep));
	TASK_CHECK(rep != NULL);
	distorm_vcalls_free(rep);
	distorm_vcalls_free(NULL); /* must be a no-op */
	return 0;
}

/* ====================================================================== */
/* thunks                                                                 */
/* ====================================================================== */

/* Static two level adjustment: ADD then LEA, each step recorded and the final
 * implementation reached with the summed this. */
static int case_thunk_static_chain(void)
{
	Builder b;
	uint64_t entry = 0x1000, t1 = 0x1030, t2 = 0x1040, impl = 0x1050;
	b_init(&b, 0x1000, 0x2000);
	memset(b.code, 0x90, sizeof(b.code));
	b.nc = 0;
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	while (b_here(&b) < t1) b_nop(&b);
	b_add_rdi_imm(&b, 16);
	b_jmp_rel(&b, t2);
	while (b_here(&b) < t2) b_nop(&b);
	b_lea_rdi_disp(&b, 8);
	b_jmp_rel(&b, impl);
	while (b_here(&b) < impl) b_nop(&b);
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, t1);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, 0x1020);
	b_func(&b, t1, t1 + 9);          /* add + jmp */
	b_func(&b, t2, t2 + 9);          /* lea/add + jmp */
	b_func(&b, impl, impl + 1);
	b_table(&b, 0x2018, 1, 0);
	b_thunk(&b, t1);
	b_thunk(&b, t2);
	b_entry(&b, entry);
	{
		const distorm_vcall_record *r;
		TASK_CHECK(b_run(&b));
		TASK_CHECK(b.report->record_count == 1);
		r = &b.report->records[0];
		TASK_CHECK(r->status == DISTORM_VCALL_RESOLVED);
		TASK_CHECK(r->has_call);
		TASK_CHECK(r->call.slot_entry == t1);
		TASK_CHECK(r->call.final_target == impl);
		TASK_CHECK(r->call.this_before == 0);
		TASK_CHECK(r->call.this_after == 24);
		TASK_CHECK(r->call.thunk_level_count == 2);
		TASK_CHECK(r->call.thunk_count == 2);
		TASK_CHECK(r->call.thunk_levels[0] == t1);
		TASK_CHECK(r->call.thunk_levels[1] == t2);
		TASK_CHECK(r->call.thunks[0].dynamic == 0);
		TASK_CHECK(r->call.thunks[0].adjust == 16);
		TASK_CHECK(r->call.thunks[1].dynamic == 0);
		TASK_CHECK(r->call.thunks[1].adjust == 8);
	}
	distorm_vcalls_free(b.report);
	return 0;
}

/* Virtual adjustment: the thunk re-reads the vptr from the adjusted this and
 * loads a negative prefix slot.  All sources and the secondary header must be
 * reported. */
static int case_thunk_virtual_adjust(void)
{
	Builder b;
	uint64_t entry = 0x1000, helper = 0x1010, t = 0x1030, impl = 0x1040, hlen;
	b_init(&b, 0x1000, 0x1ff8);     /* rodata covers the prefix */
	memset(b.code, 0x90, sizeof(b.code));
	b.nc = 0;
	b_call_rel(&b, helper);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	while (b_here(&b) < helper) b_nop(&b);
	b_lea_rip(&b, 0, 0x2018);       /* AP-relative base */
	b_mov_rdi_rax(&b);
	b_ret(&b);
	hlen = b_here(&b);
	while (b_here(&b) < t) b_nop(&b);
	b_mov_scratch_rdi(&b, 1);       /* mov rcx,[rdi] */
	b_mov_scratch_disp(&b, 1, -24); /* mov rcx,[rcx-24] : vcall prefix slot */
	b_add_rdi_scratch(&b, 1);       /* add rdi,rcx */
	b_jmp_rel(&b, impl);
	while (b_here(&b) < impl) b_nop(&b);
	b_ret(&b);
	/* rodata base 0x1ff8.  AP 0x2018 => prefix 0x2000, AP-16 0x2008,
	 * AP-8 0x2010, slot0 0x2018. */
	b_ro64(&b, 8, 16);                       /* vcall offset +16 */
	b_ro64(&b, 16, 0);                       /* AP-16 offset-to-top */
	b_ro64(&b, 24, 0x77);                    /* AP-8 RTTI */
	b_ro64(&b, 32, t);                       /* slot 0 */
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x1ff8, 0x40);
	b_func(&b, entry, helper);
	b_func(&b, helper, hlen);
	b_func(&b, t, impl);
	b_func(&b, impl, impl + 1);
	b_table(&b, 0x2018, 1, 1);
	b_thunk(&b, t);
	b_entry(&b, entry);
	{
		const distorm_vcall_record *r;
		TASK_CHECK(b_run(&b));
		TASK_CHECK(b.report->record_count == 1);
		r = &b.report->records[0];
		TASK_CHECK(r->status == DISTORM_VCALL_RESOLVED);
		TASK_CHECK(r->call.slot_entry == t);
		TASK_CHECK(r->call.final_target == impl);
		TASK_CHECK(r->call.this_before == 0);
		TASK_CHECK(r->call.this_after == 16);
		TASK_CHECK(r->call.thunk_count == 1);
		TASK_CHECK(r->call.thunks[0].dynamic == 1);
		TASK_CHECK(r->call.thunks[0].adjust == 16);
		TASK_CHECK(r->call.thunks[0].load_pc != 0);
		TASK_CHECK(r->call.thunks[0].load_address == 0x2000);
		TASK_CHECK(r->call.thunks[0].load_source.span_id == 2);
		TASK_CHECK(r->call.thunks[0].load_source.offset == 8);
		TASK_CHECK(r->call.thunks[0].vptr_read_pc != 0);
		TASK_CHECK(r->call.thunks[0].vptr.object_offset == 0);
		TASK_CHECK(r->call.thunks[0].vptr.value == 0x2018);
		TASK_CHECK(r->call.thunks[0].has_header);
		TASK_CHECK(r->call.thunks[0].header.offset_to_top == 0);
		TASK_CHECK(r->call.thunks[0].header.rtti == 0x77);
	}
	distorm_vcalls_free(b.report);
	return 0;
}

/* Reading a positive/header slot as a vcall offset is malformed. */
static int case_thunk_negative_slot_bounds(void)
{
	Builder b;
	uint64_t entry = 0x1000, helper = 0x1010, t = 0x1030, impl = 0x1040, hlen;
	b_init(&b, 0x1000, 0x1ff8);
	memset(b.code, 0x90, sizeof(b.code));
	b.nc = 0;
	b_call_rel(&b, helper);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	while (b_here(&b) < helper) b_nop(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_ret(&b);
	hlen = b_here(&b);
	while (b_here(&b) < t) b_nop(&b);
	b_mov_scratch_rdi(&b, 0);       /* rax = [rdi] */
	b_mov_scratch_disp(&b, 0, -8);  /* [rax-8] is the RTTI header, not a prefix */
	b_add_rdi_scratch(&b, 0);
	b_jmp_rel(&b, impl);
	while (b_here(&b) < impl) b_nop(&b);
	b_ret(&b);
	/* AP 0x2018 in a rodata base of 0x1ff8: slot0 at offset 32. */
	b_ro64(&b, 16, 0); b_ro64(&b, 24, 0); b_ro64(&b, 32, t);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x1ff8, 0x40);
	b_func(&b, entry, helper);
	b_func(&b, helper, hlen);
	b_func(&b, t, impl);
	b_func(&b, impl, impl + 1);
	b_table(&b, 0x2018, 1, 1);
	b_thunk(&b, t);
	b_entry(&b, entry);
	{
		TASK_CHECK(b_run(&b));
		TASK_CHECK(b.report->record_count == 1);
		TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_MALFORMED);
		TASK_CHECK(b.report->records[0].diagnostic == DISTORM_VCALL_DIAG_BAD_SLOT);
		TASK_CHECK(b.report->records[0].has_call);
		TASK_CHECK(b.report->records[0].call.thunk_count == 0);
	}
	distorm_vcalls_free(b.report);
	return 0;
}

/* A repeated thunk entry is malformed rather than an infinite chain. */
static int case_thunk_loop(void)
{
	Builder b;
	uint64_t entry = 0x1000, t = 0x1030;
	b_init(&b, 0x1000, 0x2000);
	memset(b.code, 0x90, sizeof(b.code));
	b.nc = 0;
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	while (b_here(&b) < t) b_nop(&b);
	b_add_rdi_imm(&b, 8);
	b_jmp_rel(&b, t);                /* jumps back to itself */
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, t);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, 0x1020);
	b_func(&b, t, b.code_va + (uint64_t)b.nc);
	b_table(&b, 0x2018, 1, 0);
	b_thunk(&b, t);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_MALFORMED);
	TASK_CHECK(b.report->records[0].diagnostic == DISTORM_VCALL_DIAG_THUNK_LOOP);
	distorm_vcalls_free(b.report);
	return 0;
}

/* thunk_limit bounds the number of thunk entries a single dispatch traverses. */
static int case_thunk_limit(void)
{
	Builder b;
	uint64_t entry = 0x1000, t1 = 0x1030, t2 = 0x1040, impl = 0x1050;
	b_init(&b, 0x1000, 0x2000);
	b.thunk_limit = 1;
	memset(b.code, 0x90, sizeof(b.code));
	b.nc = 0;
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	while (b_here(&b) < t1) b_nop(&b);
	b_add_rdi_imm(&b, 8);
	b_jmp_rel(&b, t2);
	while (b_here(&b) < t2) b_nop(&b);
	b_add_rdi_imm(&b, 8);
	b_jmp_rel(&b, impl);
	while (b_here(&b) < impl) b_nop(&b);
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, t1);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, 0x1020);
	b_func(&b, t1, t1 + 9);          /* add + jmp */
	b_func(&b, t2, t2 + 9);          /* lea/add + jmp */
	b_func(&b, impl, impl + 1);
	b_table(&b, 0x2018, 1, 0);
	b_thunk(&b, t1);
	b_thunk(&b, t2);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_BUDGET);
	TASK_CHECK(b.report->records[0].diagnostic == DISTORM_VCALL_DIAG_BUDGET_THUNKS);
	TASK_CHECK(b.report->records[0].has_call);
	TASK_CHECK(b.report->records[0].call.thunk_level_count == 1);
	distorm_vcalls_free(b.report);
	return 0;
}

/* A static SUB adjustment on the path to a thunk implementation. */
static int case_thunk_sub(void)
{
	Builder b;
	uint64_t entry = 0x1000, t = 0x1030, impl = 0x1040;
	b_init(&b, 0x1000, 0x2000);
	memset(b.code, 0x90, sizeof(b.code));
	b.nc = 0;
	b_lea_rdi_disp(&b, 32);
	b_lea_rip(&b, 0, 0x2038);        /* AP for object offset 32 */
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	while (b_here(&b) < t) b_nop(&b);
	b_sub_rdi_imm(&b, 8);
	b_jmp_rel(&b, impl);
	while (b_here(&b) < impl) b_nop(&b);
	b_ret(&b);
	b_ro64(&b, 0x38 - 16, (uint64_t)(int64_t)-32);
	b_ro64(&b, 0x38 - 8, 0);
	b_ro64(&b, 0x38, t);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x60);
	b_func(&b, entry, 0x1020);
	b_func(&b, t, t + 9);
	b_func(&b, impl, impl + 1);
	b_table(&b, 0x2038, 1, 0);
	b_thunk(&b, t);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_RESOLVED);
	TASK_CHECK(b.report->records[0].call.this_before == 32);
	TASK_CHECK(b.report->records[0].call.this_after == 24);
	TASK_CHECK(b.report->records[0].call.final_target == impl);
	TASK_CHECK(b.report->records[0].call.thunks[0].adjust == -8);
	distorm_vcalls_free(b.report);
	return 0;
}

/* An adjustment that leaves the object is unresolved, never resolved. */
static int case_thunk_this_bounds(void)
{
	Builder b;
	uint64_t entry = 0x1000, t = 0x1030, impl = 0x1040;
	b_init(&b, 0x1000, 0x2000);
	b.object_size = 0x20;
	memset(b.code, 0x90, sizeof(b.code));
	b.nc = 0;
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	while (b_here(&b) < t) b_nop(&b);
	b_add_rdi_imm(&b, 0x40);         /* way outside a 0x20 byte object */
	b_jmp_rel(&b, impl);
	while (b_here(&b) < impl) b_nop(&b);
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, t);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, 0x1020);
	b_func(&b, t, t + 9);
	b_func(&b, impl, impl + 1);
	b_table(&b, 0x2018, 1, 0);
	b_thunk(&b, t);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_UNRESOLVED);
	TASK_CHECK(b.report->records[0].diagnostic == DISTORM_VCALL_DIAG_THUNK_THIS);
	distorm_vcalls_free(b.report);
	return 0;
}

/* An unknown thunk form is unsupported, not silently resolved. */
static int case_thunk_unknown_form(void)
{
	Builder b;
	uint64_t entry = 0x1000, t = 0x1030, impl = 0x1040;
	b_init(&b, 0x1000, 0x2000);
	memset(b.code, 0x90, sizeof(b.code));
	b.nc = 0;
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	while (b_here(&b) < t) b_nop(&b);
	b_byte(&b, 0x48); b_byte(&b, 0xd1); b_byte(&b, 0xe0); /* shl rax,1 */
	b_jmp_rel(&b, impl);
	while (b_here(&b) < impl) b_nop(&b);
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, t);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, 0x1020);
	b_func(&b, t, impl);
	b_func(&b, impl, impl + 1);
	b_table(&b, 0x2018, 1, 0);
	b_thunk(&b, t);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_UNSUPPORTED);
	TASK_CHECK(b.report->records[0].diagnostic == DISTORM_VCALL_DIAG_THUNK_FORM);
	distorm_vcalls_free(b.report);
	return 0;
}

/* A slot target that is not a declared entry is malformed, with the call
 * evidence preserved for the source chain. */
static int case_thunk_bad_target(void)
{
	Builder b;
	uint64_t entry = 0x1000;
	b_init(&b, 0x1000, 0x2000);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1700);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_MALFORMED);
	TASK_CHECK(b.report->records[0].diagnostic == DISTORM_VCALL_DIAG_BAD_TARGET);
	distorm_vcalls_free(b.report);
	return 0;
}

/* A virtual function reached by an indirect JMP records is_jump. */
static int case_thunk_virtual_jmp(void)
{
	Builder b;
	uint64_t entry;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_jmp_reg(&b, 0);                /* jmp [rax] */
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1500);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_RESOLVED);
	TASK_CHECK(b.report->records[0].call.is_jump == 1);
	TASK_CHECK(b.report->records[0].call.final_target == 0x1500);
	distorm_vcalls_free(b.report);
	return 0;
}

/* A slot read into a register and then called retains slot evidence, and the
 * call-time this must equal the field that produced it. */
static int case_thunk_register_slot(void)
{
	Builder b;
	uint64_t entry;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);               /* [rdi] = ap */
	b_mov_rax_rdi(&b);               /* rax = vptr */
	b_byte(&b, 0x48); b_byte(&b, 0x8b); b_byte(&b, 0x48); b_byte(&b, 0x10); /* mov rcx,[rax+16] */
	b_call_rreg(&b, 1);              /* call rcx */
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 40, 0x1500); /* slot 2 at AP+16 */
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 3, 0);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_RESOLVED);
	TASK_CHECK(b.report->records[0].call.slot.index == 2);
	TASK_CHECK(b.report->records[0].call.slot.value == 0x1500);
	TASK_CHECK(b.report->records[0].call.slot.source.offset == 40);
	TASK_CHECK(b.report->records[0].call.vptr.object_offset == 0);
	distorm_vcalls_free(b.report);
	return 0;
}

/* The same helper is called by two entries; both leave the same field value,
 * but the records stay separate because entries differ. */
static int case_thunk_helper_shared(void)
{
	Builder b;
	uint64_t e1, e2, helper, hlen;
	b_init(&b, 0x1000, 0x2000);
	e1 = b_here(&b);
	b_call_rel(&b, 0x1030);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	e2 = b_here(&b);
	b_call_rel(&b, 0x1030);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	while (b_here(&b) < 0x1030) b_nop(&b);
	helper = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_ret(&b);
	hlen = b_here(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1500);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, e1, e2);
	b_func(&b, e2, helper);
	b_func(&b, helper, hlen);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, e1);
	b_entry(&b, e2);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 2);
	TASK_CHECK(b.report->records[0].entry == e1);
	TASK_CHECK(b.report->records[1].entry == e2);
	TASK_CHECK(b.report->records[0].call.vptr.write_pc == b.report->records[1].call.vptr.write_pc);
	TASK_CHECK(b.report->records[0].call.call_pc != b.report->records[1].call.call_pc);
	distorm_vcalls_free(b.report);
	return 0;
}

/* Differing call-time this with the same slot target must not be merged. */
static int case_thunk_same_target_two_this(void)
{
	Builder b;
	uint64_t e1, e2, t = 0x1060, impl = 0x1070;
	b_init(&b, 0x1000, 0x2000);
	e1 = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	e2 = b_here(&b);
	b_lea_rdi_disp(&b, 16);
	b_lea_rip(&b, 0, 0x2118);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	while (b_here(&b) < t) b_nop(&b);
	b_add_rdi_imm(&b, 8);
	b_jmp_rel(&b, impl);
	while (b_here(&b) < impl) b_nop(&b);
	b_ret(&b);
	/* rodata base 0x2000: AP 0x2018 => slot at +0x18, header at +0x08/+0x10;
	 * AP 0x2118 => header at +0x108/+0x110, slot at +0x118. */
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, t);
	b_ro64(&b, 0x118 - 16, (uint64_t)(int64_t)-16);
	b_ro64(&b, 0x118 - 8, 0);
	b_ro64(&b, 0x118, t);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x140);
	b_func(&b, e1, e2);
	b_func(&b, e2, t);
	b_func(&b, t, impl);
	b_func(&b, impl, impl + 1);
	b_table(&b, 0x2018, 1, 0);
	b_table(&b, 0x2118, 1, 0);
	b_thunk(&b, t);
	b_entry(&b, e1);
	b_entry(&b, e2);
	{
		unsigned i;
		int seen0 = 0, seen16 = 0;
		TASK_CHECK(b_run(&b));
		TASK_CHECK(b.report->record_count == 2);
		for (i = 0; i < b.report->record_count; i++) {
			const distorm_vcall_record *q = &b.report->records[i];
			TASK_CHECK(q->status == DISTORM_VCALL_RESOLVED);
			TASK_CHECK(q->call.slot_entry == t);
			TASK_CHECK(q->call.final_target == impl);
			if (q->call.this_before == 0) { seen0 = 1; TASK_CHECK(q->call.this_after == 8); }
			if (q->call.this_before == 16) { seen16 = 1; TASK_CHECK(q->call.this_after == 24); }
		}
		TASK_CHECK(seen0 && seen16);
	}
	distorm_vcalls_free(b.report);
	return 0;
}

/* RTTI may be zero; the header is still reported with a source. */
static int case_thunk_rtti_zero(void)
{
	Builder b;
	uint64_t entry;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1500);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_RESOLVED);
	TASK_CHECK(b.report->records[0].call.header.rtti == 0);
	TASK_CHECK(b.report->records[0].call.header.rtti_source.span_id == 2);
	TASK_CHECK(b.report->records[0].call.header.rtti_source.offset == 16);
	distorm_vcalls_free(b.report);
	return 0;
}

/* Overlapping table descriptors and overlapping spans are invalid input. */
static int case_thunk_bad_tables(void)
{
	Builder b;
	uint64_t entry;
	distorm_vcall_input in;
	distorm_vcall_report *rep;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1500);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_table(&b, 0x2018, 2, 0);
	b_table(&b, 0x2020, 2, 0);       /* overlaps the first table */
	b_entry(&b, entry);
	memset(&in, 0, sizeof(in));
	in.spans = b.spans; in.span_count = (uint32_t)b.ns;
	in.functions = b.funcs; in.function_count = (uint32_t)b.nf;
	in.vtables = b.tables; in.vtable_count = (uint32_t)b.nt;
	in.entries = b.entries; in.entry_count = (uint32_t)b.ne;
	in.object_size = 0x40; in.step_limit = 100; in.state_limit = 10;
	in.call_limit = 4; in.thunk_limit = 4;
	rep = (distorm_vcall_report *)(uintptr_t)1;
	TASK_CHECK(!distorm_resolve_vcalls64(&in, &rep));
	TASK_CHECK(rep == NULL);
	/* A table whose header or slots are not fully backed by rodata. */
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_ret(&b);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x10);  /* too small for header + slot */
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, entry);
	memset(&in, 0, sizeof(in));
	in.spans = b.spans; in.span_count = (uint32_t)b.ns;
	in.functions = b.funcs; in.function_count = (uint32_t)b.nf;
	in.vtables = b.tables; in.vtable_count = (uint32_t)b.nt;
	in.entries = b.entries; in.entry_count = (uint32_t)b.ne;
	in.object_size = 0x40; in.step_limit = 100; in.state_limit = 10;
	in.call_limit = 4; in.thunk_limit = 4;
	rep = (distorm_vcall_report *)(uintptr_t)1;
	TASK_CHECK(!distorm_resolve_vcalls64(&in, &rep));
	TASK_CHECK(rep == NULL);
	return 0;
}

/* The call depth limit is a budget failure, not a resolved dispatch. */
static int case_thunk_call_limit(void)
{
	Builder b;
	uint64_t entry, a, bb;
	b_init(&b, 0x1000, 0x2000);
	b.call_limit = 1;
	entry = b_here(&b);
	b_call_rel(&b, 0x1010);          /* call a -> depth 1 */
	b_ret(&b);
	while (b_here(&b) < 0x1010) b_nop(&b);
	a = b_here(&b);
	b_call_rel(&b, 0x1020);          /* call b -> would exceed limit */
	b_ret(&b);
	while (b_here(&b) < 0x1020) b_nop(&b);
	bb = b_here(&b);
	b_ret(&b);
	b_code_span(&b, 1);
	b_func(&b, entry, a);
	b_func(&b, a, bb);
	b_func(&b, bb, b.code_va + (uint64_t)b.nc);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_BUDGET);
	TASK_CHECK(b.report->records[0].diagnostic == DISTORM_VCALL_DIAG_BUDGET_CALLS);
	TASK_CHECK(!b.report->records[0].has_call);
	distorm_vcalls_free(b.report);
	return 0;
}

/* A direct call whose target is not a declared function entry is unsupported,
 * never assumed to return. */
static int case_thunk_direct_outside(void)
{
	Builder b;
	uint64_t entry;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_call_rel(&b, 0x1300);          /* target has no function range */
	b_ret(&b);
	b_code_span(&b, 1);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_UNSUPPORTED);
	TASK_CHECK(b.report->records[0].diagnostic == DISTORM_VCALL_DIAG_UNSUPPORTED_FLOW);
	distorm_vcalls_free(b.report);
	return 0;
}

/* Two entries call the same helper but pass a different address point in a
 * register; the helper stores it and each entry then dispatches, so the two
 * vptr fields must be explained separately (no cross-arm merge). */
static int case_thunk_helper_different_vptr(void)
{
	Builder b;
	uint64_t e1, e2, helper, hlen;
	b_init(&b, 0x1000, 0x2000);
	e1 = b_here(&b);
	b_lea_rip(&b, 6, 0x2018);        /* rsi = AP1 */
	b_call_rel(&b, 0x1030);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	e2 = b_here(&b);
	b_lea_rip(&b, 6, 0x2118);        /* rsi = AP2 */
	b_call_rel(&b, 0x1030);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	while (b_here(&b) < 0x1030) b_nop(&b);
	helper = b_here(&b);
	b_byte(&b, 0x48); b_byte(&b, 0x89); b_byte(&b, 0x37); /* mov [rdi],rsi */
	b_ret(&b);
	hlen = b_here(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1500);
	/* Both address points are stored at object offset 0, so both headers
	 * declare offset-to-top 0. */
	b_ro64(&b, 0x118 - 16, 0);
	b_ro64(&b, 0x118 - 8, 0);
	b_ro64(&b, 0x118, 0x1500);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x140);
	b_func(&b, e1, e2);
	b_func(&b, e2, helper);
	b_func(&b, helper, hlen);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 1, 0);
	b_table(&b, 0x2118, 1, 0);
	b_entry(&b, e1);
	b_entry(&b, e2);
	{
		unsigned i;
		int seen1 = 0, seen2 = 0;
		TASK_CHECK(b_run(&b));
		TASK_CHECK(b.report->record_count == 2);
		for (i = 0; i < b.report->record_count; i++) {
			const distorm_vcall_record *q = &b.report->records[i];
			TASK_CHECK(q->status == DISTORM_VCALL_RESOLVED);
			TASK_CHECK(q->call.vptr.table_index != DISTORM_VCALL_NO_TABLE);
			if (q->call.vptr.value == 0x2018) seen1++;
			if (q->call.vptr.value == 0x2118) {
				seen2++;
				TASK_CHECK(q->call.this_before == 0);
				TASK_CHECK(q->call.header.offset_to_top == 0);
			}
		}
		TASK_CHECK(seen1 == 1 && seen2 == 1);
	}
	distorm_vcalls_free(b.report);
	return 0;
}

/* Control falling off the declared function end is a positional malformed
 * diagnostic, not an implicit return. */
static int case_ctx_fall_off_end(void)
{
	Builder b;
	uint64_t entry;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_nop(&b);
	b_nop(&b);
	b_code_span(&b, 1);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_MALFORMED);
	TASK_CHECK(b.report->records[0].diagnostic == DISTORM_VCALL_DIAG_OUTSIDE_FUNCTION);
	TASK_CHECK(b.report->records[0].termination_pc == b.code_va + 2);
	distorm_vcalls_free(b.report);
	return 0;
}

/* RET with an immediate operand is outside the supported subset. */
static int case_ctx_ret_imm(void)
{
	Builder b;
	uint64_t entry;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_byte(&b, 0xc2); b_byte(&b, 0x08); b_byte(&b, 0x00); /* ret 8 */
	b_code_span(&b, 1);
	b_func(&b, entry, b.code_va + (uint64_t)b.nc);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_UNSUPPORTED);
	TASK_CHECK(!b.report->records[0].has_call);
	distorm_vcalls_free(b.report);
	return 0;
}

/* A virtual call issued inside an active direct call records the matching
 * frame stack (outermost first). */
static int case_ctx_frame_evidence(void)
{
	Builder b;
	uint64_t entry, helper;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_call_rel(&b, 0x1010);
	b_ret(&b);
	while (b_here(&b) < 0x1010) b_nop(&b);
	helper = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);               /* dispatch inside helper, frame active */
	b_ret(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1500);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, helper);
	b_func(&b, helper, b.code_va + (uint64_t)b.nc);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_RESOLVED);
	TASK_CHECK(b.report->records[0].call.frame_count == 1);
	TASK_CHECK(b.report->records[0].call.frames != NULL);
	TASK_CHECK(b.report->records[0].call.frames[0].call_pc == entry);
	TASK_CHECK(b.report->records[0].call.frames[0].callee_entry == helper);
	TASK_CHECK(b.report->peak_call_depth == 1);
	distorm_vcalls_free(b.report);
	return 0;
}

/* A static SUB adjustment and the combined ADD RDI,[scratch-disp] virtual
 * form are both exercised; the latter reads its vcall offset in one
 * instruction. */
static int case_thunk_sub_and_combined(void)
{
	Builder b;
	uint64_t entry = 0x1000, helper = 0x1010, t = 0x1030, impl = 0x1040, hlen;
	b_init(&b, 0x1000, 0x1ff8);
	memset(b.code, 0x90, sizeof(b.code));
	b.nc = 0;
	b_call_rel(&b, helper);
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	while (b_here(&b) < helper) b_nop(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_ret(&b);
	hlen = b_here(&b);
	while (b_here(&b) < t) b_nop(&b);
	/* mov rdx,[rdi]; add rdi,[rdx-24]; jmp impl */
	b_mov_scratch_rdi(&b, 2);
	b_add_rdi_mem(&b, 2, -24);
	b_jmp_rel(&b, impl);
	while (b_here(&b) < impl) b_nop(&b);
	b_ret(&b);
	b_ro64(&b, 8, 16); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x55); b_ro64(&b, 32, t);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x1ff8, 0x40);
	b_func(&b, entry, helper);
	b_func(&b, helper, hlen);
	b_func(&b, t, impl);
	b_func(&b, impl, impl + 1);
	b_table(&b, 0x2018, 1, 1);
	b_thunk(&b, t);
	b_entry(&b, entry);
	{
		const distorm_vcall_record *r;
		TASK_CHECK(b_run(&b));
		TASK_CHECK(b.report->record_count == 1);
		r = &b.report->records[0];
		TASK_CHECK(r->status == DISTORM_VCALL_RESOLVED);
		TASK_CHECK(r->call.this_after == 16);
		TASK_CHECK(r->call.final_target == impl);
		TASK_CHECK(r->call.thunk_count == 1);		TASK_CHECK(r->call.thunks[0].dynamic == 1);
		TASK_CHECK(r->call.thunks[0].adjust == 16);
		TASK_CHECK(r->call.thunks[0].load_address == 0x2000);
		TASK_CHECK(r->call.thunks[0].load_source.offset == 8);
		TASK_CHECK(r->call.thunks[0].vptr.object_offset == 0);
		TASK_CHECK(r->call.thunks[0].has_header);
		TASK_CHECK(r->call.thunks[0].header.rtti == 0x55);
	}
	distorm_vcalls_free(b.report);
	return 0;
}

/* A 32-bit object store overlaps the low half of the vptr field and must
 * invalidate it; an unrelated 32-bit store must not. */
static int case_ctx_store_dword(void)
{
	Builder b;
	uint64_t entry, helper, hlen;
	b_init(&b, 0x1000, 0x2000);
	entry = b_here(&b);
	b_call_rel(&b, 0x1020);
	b_store_dword(&b, 0, 0x11111111);   /* mov dword [rdi], imm32 */
	b_mov_rax_rdi(&b);
	b_call_reg(&b, 0);
	b_ret(&b);
	while (b_here(&b) < 0x1020) b_nop(&b);
	helper = b_here(&b);
	b_lea_rip(&b, 0, 0x2018);
	b_mov_rdi_rax(&b);
	b_ret(&b);
	hlen = b_here(&b);
	b_ro64(&b, 8, 0); b_ro64(&b, 16, 0); b_ro64(&b, 24, 0x1500);
	b_code_span(&b, 1);
	b_ro_span(&b, 2, 0x2000, 0x40);
	b_func(&b, entry, helper);
	b_func(&b, helper, hlen);
	b_func(&b, 0x1500, 0x1501);
	b_table(&b, 0x2018, 1, 0);
	b_entry(&b, entry);
	TASK_CHECK(b_run(&b));
	TASK_CHECK(b.report->record_count == 1);
	TASK_CHECK(b.report->records[0].status == DISTORM_VCALL_UNRESOLVED);
	distorm_vcalls_free(b.report);
	return 0;
}

/* ---- registration ---- */

const struct task_case task_cases[] = {
	{ "fields",   "provenance",      case_field_provenance },
	{ "fields",   "unknown_value",   case_field_unknown_value },
	{ "fields",   "narrow_store",    case_field_narrow_store },
	{ "fields",   "overwrite",       case_field_overwrite },
	{ "fields",   "offset_to_top",   case_field_offset_to_top },
	{ "fields",   "slot_bounds",     case_field_slot_bounds },
	{ "fields",   "slot_target",     case_field_slot_target },
	{ "fields",   "two_entries",     case_field_two_entries },
	{ "fields",   "raw_pointer",     case_field_raw_pointer },
	{ "contexts", "branch_independent", case_ctx_branch_independent },
	{ "contexts", "branch_this",        case_ctx_branch_this },
	{ "contexts", "call_return",        case_ctx_call_return },
	{ "contexts", "top_level_ret",      case_ctx_top_level_ret },
	{ "contexts", "unknown_indirect",   case_ctx_unknown_indirect },
	{ "contexts", "state_budget",       case_ctx_state_budget },
	{ "contexts", "step_budget",        case_ctx_step_budget },
	{ "contexts", "input_order",        case_ctx_input_order },
	{ "contexts", "invalid_input",      case_ctx_invalid_input },
	{ "contexts", "call_limit",         case_thunk_call_limit },
	{ "contexts", "direct_outside",     case_thunk_direct_outside },
	{ "contexts", "fall_off_end",       case_ctx_fall_off_end },
	{ "contexts", "ret_imm",            case_ctx_ret_imm },
	{ "contexts", "frame_evidence",     case_ctx_frame_evidence },
	{ "contexts", "store_dword",        case_ctx_store_dword },
	{ "thunks",   "static_chain",       case_thunk_static_chain },
	{ "thunks",   "virtual_adjust",     case_thunk_virtual_adjust },
	{ "thunks",   "negative_slot_bounds", case_thunk_negative_slot_bounds },
	{ "thunks",   "loop",               case_thunk_loop },
	{ "thunks",   "limit",              case_thunk_limit },
	{ "thunks",   "this_bounds",        case_thunk_this_bounds },
	{ "thunks",   "unknown_form",       case_thunk_unknown_form },
	{ "thunks",   "bad_target",         case_thunk_bad_target },
	{ "thunks",   "virtual_jmp",        case_thunk_virtual_jmp },
	{ "thunks",   "register_slot",      case_thunk_register_slot },
	{ "thunks",   "helper_shared",      case_thunk_helper_shared },
	{ "thunks",   "same_target_two_this", case_thunk_same_target_two_this },
	{ "thunks",   "rtti_zero",          case_thunk_rtti_zero },
	{ "thunks",   "bad_tables",         case_thunk_bad_tables },
	{ "thunks",   "helper_different_vptr", case_thunk_helper_different_vptr },
	{ "thunks",   "sub_and_combined",   case_thunk_sub_and_combined },
	{ "thunks",   "sub_static",         case_thunk_sub }
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
