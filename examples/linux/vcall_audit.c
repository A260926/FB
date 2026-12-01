/*
examples/linux/vcall_audit.c

A standalone C99 consumer of the vcall resolver.  It builds one benign
firmware-like snippet with a two-level Itanium this-adjustment chain, runs the
public distorm_resolve_vcalls64() interface and prints the complete provenance
chain: object vptr field, table header, slot, thunk adjustments and the final
implementation.

The example only reads the byte buffers it declares; no input is executed, no
host object is touched and no symbols are demangled.

Usage: vcall_audit            (prints the chain and VCALL_AUDIT_EXAMPLE_OK)

Supported subset (see include/vcall.h for the full contract):
  - x86-64, Decode64Bits, zero segment bases, absolute 64 bit Itanium vtable
    address points with a signed offset-to-top and an opaque RTTI pointer.
  - Ordinary code: NOP, 64 bit GPR mov/lea/add/sub, object field loads and
    stores, TEST/CMP, direct and indirect near CALL/JMP, near RET and Jcc.
  - Static this adjustments (ADD/SUB RDI, imm and LEA RDI, [RDI+disp]) and
    virtual adjustments through declared negative vcall offset slots.
  - Declared adjustment thunks only; the final implementation body is not
    entered and the report stops at the dispatch.
  Not supported: VTT, construction vtables, relative vtables, RTTI hierarchy
  reconstruction, real object construction, PUSH/POP/RSP memory, REP/LOCK,
  any decoded form outside the listed subset.
*/

#include "vcall.h"

#include <stdio.h>
#include <string.h>

#define CODE_VA   0x401000ull
#define RODATA_VA 0x402000ull

static uint8_t work[0x50];

static void put64(uint8_t *p, uint64_t v)
{
	int i;
	for (i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i));
}

/*
 * Build the snippet into `work` at CODE_VA:
 *   0x401000 entry:   call 0x401010; mov rax,[rdi]; call [rax]; ret
 *   0x401010 helper:  lea rax,[0x402020]; mov [rdi],rax; ret
 *   0x401030 thunk:   mov rcx,[rdi]; mov rcx,[rcx-24];
 *                     add rdi,rcx; jmp 0x401040
 *   0x401040 impl:    ret
 *
 * Declared function ranges must not overlap:
 *   [0x401000,0x401010) [0x401010,0x401030) [0x401030,0x401040)
 *   [0x401040,0x401041)
 */
static void build_code(void)
{
	int o = 0;
	work[o++] = 0xe8; work[o++] = 0x0b; work[o++] = 0x00; work[o++] = 0x00; work[o++] = 0x00;
	work[o++] = 0x48; work[o++] = 0x8b; work[o++] = 0x07;
	work[o++] = 0xff; work[o++] = 0x10;
	work[o++] = 0xc3;
	while (o < 0x10) work[o++] = 0x90;
	/* helper at +0x10: only one table is needed; the address point has a
	 * declared vcall prefix slot. */
	work[o++] = 0x48; work[o++] = 0x8d; work[o++] = 0x05; work[o++] = 0x09;
	work[o++] = 0x10; work[o++] = 0x00; work[o++] = 0x00;   /* lea rax,[rip+0x1009] = 0x402020 */
	work[o++] = 0x48; work[o++] = 0x89; work[o++] = 0x07;   /* mov [rdi],rax */
	work[o++] = 0xc3;                                       /* ret */
	while (o < 0x30) work[o++] = 0x90;
	/* thunk at +0x30 */
	work[o++] = 0x48; work[o++] = 0x8b; work[o++] = 0x0f;   /* mov rcx,[rdi] */
	work[o++] = 0x48; work[o++] = 0x8b; work[o++] = 0x49; work[o++] = 0xe8; /* mov rcx,[rcx-24] */
	work[o++] = 0x48; work[o++] = 0x01; work[o++] = 0xcf;   /* add rdi,rcx */
	work[o++] = 0xe9; work[o++] = 0x00; work[o++] = 0x00; work[o++] = 0x00; work[o++] = 0x00;
	while (o < 0x40) work[o++] = 0x90;
	work[o++] = 0xc3; /* impl at +0x40 */
	/* jmp at +0x3a: displacement relative to the end at +0x3f */
	{
		uint32_t disp = (uint32_t)(0x401040ull - 0x40103full);
		work[0x3b] = (uint8_t)(disp & 0xff);
		work[0x3c] = (uint8_t)((disp >> 8) & 0xff);
		work[0x3d] = (uint8_t)((disp >> 16) & 0xff);
		work[0x3e] = (uint8_t)((disp >> 24) & 0xff);
	}
}

int main(void)
{
	uint8_t rodata[0x140];
	distorm_vcall_span spans[2];
	distorm_vcall_range functions[4];
	distorm_vcall_table tables[1];
	const uint64_t thunks[1] = { 0x401030ull };
	const uint64_t entries[1] = { 0x401000ull };
	distorm_vcall_input in;
	distorm_vcall_report *report = NULL;
	const distorm_vcall_record *rec;
	const distorm_vcall_call *call;
	uint32_t i, j;
	int ok = 0;

	memset(rodata, 0, sizeof(rodata));
	build_code();

	/* Address point 0x402020 with one vcall prefix slot:
	 *   0x402008 vcall offset +16
	 *   0x402010 offset-to-top 0   0x402018 RTTI 0x402200
	 *   0x402020 slot 0 = 0x401030 (the adjustment thunk) */
	put64(rodata + 0x08, 16);
	put64(rodata + 0x10, 0);
	put64(rodata + 0x18, 0x402200ull);
	put64(rodata + 0x20, 0x401030ull);

	spans[0].id = 1;
	spans[0].kind = DISTORM_VCALL_SPAN_CODE;
	spans[0].bytes = work;
	spans[0].va = CODE_VA;
	spans[0].size = sizeof(work);
	spans[1].id = 2;
	spans[1].kind = DISTORM_VCALL_SPAN_RODATA;
	spans[1].bytes = rodata;
	spans[1].va = RODATA_VA;
	spans[1].size = sizeof(rodata);

	functions[0].entry = 0x401000ull; functions[0].end = 0x401010ull;
	functions[1].entry = 0x401010ull; functions[1].end = 0x401030ull;
	functions[2].entry = 0x401030ull; functions[2].end = 0x401040ull;
	functions[3].entry = 0x401040ull; functions[3].end = 0x401041ull;

	tables[0].address_point = 0x402020ull;
	tables[0].slot_count = 1;
	tables[0].vcall_prefix_count = 1;

	memset(&in, 0, sizeof(in));
	in.spans = spans;
	in.span_count = 2;
	in.functions = functions;
	in.function_count = 4;
	in.vtables = tables;
	in.vtable_count = 1;
	in.thunk_entries = thunks;
	in.thunk_count = 1;
	in.entries = entries;
	in.entry_count = 1;
	in.object_size = 0x100;
	in.step_limit = 4096;
	in.state_limit = 256;
	in.call_limit = 16;
	in.thunk_limit = 8;

	if (!distorm_resolve_vcalls64(&in, &report)) {
		fprintf(stderr, "resolve failed\n");
		return 1;
	}

	for (i = 0; i < report->record_count; i++) {
		rec = &report->records[i];
		if (!rec->has_call) continue;
		call = &rec->call;
		printf("entry 0x%llx  status=%u diag=%u\n",
		       (unsigned long long)rec->entry, rec->status, rec->diagnostic);
		printf("  vptr: object field +%llu, written at 0x%llx, read at 0x%llx, "
		       "value 0x%llx (table #%u)\n",
		       (unsigned long long)call->vptr.object_offset,
		       (unsigned long long)call->vptr.write_pc,
		       (unsigned long long)call->vptr.read_pc,
		       (unsigned long long)call->vptr.value, call->vptr.table_index);
		printf("  header: offset-to-top %lld (span %u+%llu), RTTI 0x%llx\n",
		       (long long)call->header.offset_to_top,
		       call->header.offset_to_top_source.span_id,
		       (unsigned long long)call->header.offset_to_top_source.offset,
		       (unsigned long long)call->header.rtti);
		printf("  call at 0x%llx: slot %u = 0x%llx (span %u+%llu), this +%llu\n",
		       (unsigned long long)call->call_pc, call->slot.index,
		       (unsigned long long)call->slot.value,
		       call->slot.source.span_id,
		       (unsigned long long)call->slot.source.offset,
		       (unsigned long long)call->this_before);
		for (j = 0; j < call->thunk_count; j++) {
			const distorm_vcall_thunk_step *t = &call->thunks[j];
			if (t->dynamic) {
				printf("  thunk 0x%llx: vcall offset %+lld from 0x%llx "
				       "(span %u+%llu), applied at 0x%llx\n",
				       (unsigned long long)t->thunk_entry,
				       (long long)t->adjust,
				       (unsigned long long)t->load_address,
				       t->load_source.span_id,
				       (unsigned long long)t->load_source.offset,
				       (unsigned long long)t->adjust_pc);
				printf("    subobject vptr field +%llu, value 0x%llx, "
				       "secondary offset-to-top %lld\n",
				       (unsigned long long)t->vptr.object_offset,
				       (unsigned long long)t->vptr.value,
				       (long long)t->header.offset_to_top);
			} else {
				printf("  thunk 0x%llx: static this adjustment %+lld at 0x%llx\n",
				       (unsigned long long)t->thunk_entry,
				       (long long)t->adjust,
				       (unsigned long long)t->adjust_pc);
			}
		}
		printf("  slot entry 0x%llx -> implementation 0x%llx, this +%llu -> +%llu\n",
		       (unsigned long long)call->slot_entry,
		       (unsigned long long)call->final_target,
		       (unsigned long long)call->this_before,
		       (unsigned long long)call->this_after);
		if (rec->status != DISTORM_VCALL_RESOLVED) continue;
		if (call->thunk_level_count != 1) continue;
		if (call->thunk_count != 1) continue;
		if (!call->thunks[0].dynamic) continue;
		if (call->thunks[0].adjust != 16) continue;
		if (call->thunks[0].vptr.object_offset != 0) continue;
		if (call->thunks[0].header.offset_to_top != 0) continue;
		if (call->this_after != 16) continue;
		if (call->final_target != 0x401040ull) continue;
		ok = 1;
	}

	distorm_vcalls_free(report);
	if (!ok) {
		fprintf(stderr, "example chain assertion failed\n");
		return 1;
	}
	printf("VCALL_AUDIT_EXAMPLE_OK\n");
	return 0;
}

