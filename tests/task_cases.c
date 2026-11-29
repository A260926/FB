// SPDX-FileCopyrightText: 2026 RizinOrg <info@rizin.re>
// SPDX-License-Identifier: LGPL-3.0-only

// Task tests for the machine-readable MSVC this-adjustment (thunk) info.
//
// Field reference (see include/rz_msvc_info.h):
//   adjust_kind    NONE / STATIC / VTORDISP / VTORDISPEX
//   static_offset  static adjustor offset, or field b of a virtual thunk
//   vtordisp_offset   vtordisp displacement (field a)
//   vbptr_offset / vbtable_slot  the two extra vtordispex displacements
// Each RzMsvcNum carries a signed 32-bit value and the half-open byte range
// [start, end) it occupied in the original mangled symbol. Fields that do not
// apply to the adjustment kind keep present == false.

#include "task_support/check.h"
#include <rz_msvc_info.h>
#include <rz_libdemangle.h>
#include <string.h>
#include <stdlib.h>

// Compare the original symbol slice described by a number field.
static bool slice_eq(const char *sym, const RzMsvcNum *n, const char *want) {
	if (!n->present || n->end < n->start) {
		return false;
	}
	size_t wlen = strlen(want);
	if (n->end - n->start != wlen) {
		return false;
	}
	return strncmp(sym + n->start, want, wlen) == 0;
}

static bool streq(const char *a, const char *b) {
	return a && b && strcmp(a, b) == 0;
}

///////////////////////////////////////////////////////////////////////////////
// Group 1: static adjustor thunks ('G'..'X'), plain letters stay non-thunks
///////////////////////////////////////////////////////////////////////////////
static void run_adjustor(void) {
	RzMsvcInfo *i = libdemangle_msvc_info("?f@C@@WBA@EAAHXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE);
	TASK_CHECK(i->is_thunk && i->adjust_kind == RZ_MSVC_ADJUST_STATIC);
	TASK_CHECK(i->access == RZ_MSVC_ACCESS_PUBLIC && !i->is_far);
	TASK_CHECK(i->is_virtual && !i->is_static);
	TASK_CHECK(i->static_offset.present && i->static_offset.value == 16);
	TASK_CHECK(slice_eq("?f@C@@WBA@EAAHXZ", &i->static_offset, "BA@"));
	TASK_CHECK(!i->vbptr_offset.present && !i->vbtable_slot.present && !i->vtordisp_offset.present);
	TASK_CHECK(i->display && strstr(i->display, "`adjustor{16}'"));
	rz_msvc_info_free(i);

	// odd letter of each pair is far
	i = libdemangle_msvc_info("?f@C@@XBA@EAAHXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE && i->is_far);
	TASK_CHECK(i->access == RZ_MSVC_ACCESS_PUBLIC && i->adjust_kind == RZ_MSVC_ADJUST_STATIC);
	rz_msvc_info_free(i);

	// private near/far and protected near/far
	i = libdemangle_msvc_info("?f@C@@GBA@EAAHXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->access == RZ_MSVC_ACCESS_PRIVATE && !i->is_far);
	rz_msvc_info_free(i);
	i = libdemangle_msvc_info("?f@C@@HBA@EAAHXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->access == RZ_MSVC_ACCESS_PRIVATE && i->is_far);
	rz_msvc_info_free(i);
	i = libdemangle_msvc_info("?f@C@@OBA@EAAHXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->access == RZ_MSVC_ACCESS_PROTECTED && !i->is_far);
	rz_msvc_info_free(i);
	i = libdemangle_msvc_info("?f@C@@PBA@EAAHXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->access == RZ_MSVC_ACCESS_PROTECTED && i->is_far);
	rz_msvc_info_free(i);

	// ordinary member function: kind none, not a thunk
	i = libdemangle_msvc_info("?public_func@TEST_CLASS@@QEAAHXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE);
	TASK_CHECK(!i->is_thunk && i->adjust_kind == RZ_MSVC_ADJUST_NONE);
	TASK_CHECK(!i->static_offset.present);
	rz_msvc_info_free(i);
}

///////////////////////////////////////////////////////////////////////////////
// Group 2: virtual vtordisp / vtordispex thunks
///////////////////////////////////////////////////////////////////////////////
static void run_virtual(void) {
	const char *vd = "??_EDerived@@$4PPPPPPPM@A@EAAPEAXI@Z";
	RzMsvcInfo *i = libdemangle_msvc_info(vd, RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE);
	TASK_CHECK(i->is_thunk && i->adjust_kind == RZ_MSVC_ADJUST_VTORDISP);
	TASK_CHECK(i->access == RZ_MSVC_ACCESS_PUBLIC && !i->is_far);
	// required independent tuple: (-4, 0)
	TASK_CHECK(i->vtordisp_offset.present && i->vtordisp_offset.value == -4);
	TASK_CHECK(i->static_offset.present && i->static_offset.value == 0);
	TASK_CHECK(slice_eq(vd, &i->vtordisp_offset, "PPPPPPPM@"));
	TASK_CHECK(slice_eq(vd, &i->static_offset, "A@"));
	// a vtordisp thunk has no vtordispex-only fields
	TASK_CHECK(!i->vbptr_offset.present && !i->vbtable_slot.present);
	TASK_CHECK(i->display && strstr(i->display, "`vtordisp{-4,0}'"));
	rz_msvc_info_free(i);

	const char *ex = "?f@A@simple@@$R477PPPPPPPM@7AEXXZ";
	i = libdemangle_msvc_info(ex, RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE);
	TASK_CHECK(i->is_thunk && i->adjust_kind == RZ_MSVC_ADJUST_VTORDISPEX);
	TASK_CHECK(i->access == RZ_MSVC_ACCESS_PUBLIC && !i->is_far);
	// required independent tuple: (8, 8, -4, 8)
	TASK_CHECK(i->vbptr_offset.present && i->vbptr_offset.value == 8);
	TASK_CHECK(i->vbtable_slot.present && i->vbtable_slot.value == 8);
	TASK_CHECK(i->vtordisp_offset.present && i->vtordisp_offset.value == -4);
	TASK_CHECK(i->static_offset.present && i->static_offset.value == 8);
	TASK_CHECK(slice_eq(ex, &i->vbptr_offset, "7"));
	TASK_CHECK(slice_eq(ex, &i->vbtable_slot, "7"));
	TASK_CHECK(slice_eq(ex, &i->vtordisp_offset, "PPPPPPPM@"));
	TASK_CHECK(slice_eq(ex, &i->static_offset, "7"));
	TASK_CHECK(i->display && strstr(i->display, "`vtordispex{8,8,-4,8}'"));
	rz_msvc_info_free(i);

	// access/far encoding of the variant digit: $0 private near, $3 protected far
	i = libdemangle_msvc_info("??_EDerived@@$0PPPPPPPM@A@EAAPEAXI@Z", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE);
	TASK_CHECK(i->access == RZ_MSVC_ACCESS_PRIVATE && !i->is_far);
	TASK_CHECK(i->vtordisp_offset.value == -4 && i->static_offset.value == 0);
	rz_msvc_info_free(i);
	i = libdemangle_msvc_info("??_EDerived@@$3PPPPPPPM@A@EAAPEAXI@Z", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->access == RZ_MSVC_ACCESS_PROTECTED && i->is_far);
	rz_msvc_info_free(i);

	// extended private-far thunk with explicit zero fields
	i = libdemangle_msvc_info("?f@A@simple@@$R1A@A@A@7AEXXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE);
	TASK_CHECK(i->adjust_kind == RZ_MSVC_ADJUST_VTORDISPEX);
	TASK_CHECK(i->access == RZ_MSVC_ACCESS_PRIVATE && i->is_far);
	TASK_CHECK(i->vbptr_offset.value == 0 && i->vbtable_slot.value == 0);
	TASK_CHECK(i->vtordisp_offset.value == 0 && i->static_offset.value == 8);
	TASK_CHECK(i->display && strstr(i->display, "`vtordispex{0,0,0,8}'"));
	rz_msvc_info_free(i);
}

///////////////////////////////////////////////////////////////////////////////
// Group 3: ordinary signatures, templates, back-references, C calls, lifetime
///////////////////////////////////////////////////////////////////////////////
static void run_signature(void) {
	RzMsvcInfo *i = libdemangle_msvc_info("?public_func@TEST_CLASS@@QEAAHXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE);
	TASK_CHECK(streq(i->display, "public: int __cdecl TEST_CLASS::public_func(void) __ptr64"));
	TASK_CHECK(i->access == RZ_MSVC_ACCESS_PUBLIC && !i->is_thunk);
	TASK_CHECK(streq(i->this_modifier, "__ptr64"));
	rz_msvc_info_free(i);

	// const this pointer is reflected in the this modifier
	i = libdemangle_msvc_info("??B?$ABC@DUDEF@@@@QEBA_NXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE && streq(i->this_modifier, "const __ptr64"));
	rz_msvc_info_free(i);

	// static member: no this pointer at all
	i = libdemangle_msvc_info("?static_func@TEST_CLASS@@SAXH@Z", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE && i->is_static);
	TASK_CHECK(i->this_modifier && i->this_modifier[0] == '\0');
	rz_msvc_info_free(i);

	// template scope must not be eaten by the new adjustment fields
	i = libdemangle_msvc_info("??$MyTemplateFunction@VClass1@@@Class1@@QAEXPAV0@@Z", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE && !i->is_thunk);
	TASK_CHECK(i->display && strstr(i->display, "MyTemplateFunction<class Class1>"));
	TASK_CHECK(i->display && strstr(i->display, "(class Class1 *)"));
	rz_msvc_info_free(i);

	// repeated type back-references ('0','1') in the argument list
	i = libdemangle_msvc_info("?AbbreviationOfRepeteadTypes@@YA_NPEAHHH0_N1PEA_N@Z", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE && !i->is_thunk);
	TASK_CHECK(i->display && strstr(i->display, "__cdecl AbbreviationOfRepeteadTypes("));
	rz_msvc_info_free(i);

	// repeated name back-reference ('V1') in the argument list
	i = libdemangle_msvc_info("?AbbreviationOfRepeteadNames@@YAPEAVTEST_CLASS@@PEAV1@00AEAV1@@Z", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE);
	TASK_CHECK(i->display && strstr(i->display, "__cdecl AbbreviationOfRepeteadNames("));
	rz_msvc_info_free(i);

	// plain C-callable global function ('Y' function class): no this pointer,
	// not virtual, not far, demangled with the __cdecl convention
	i = libdemangle_msvc_info("?AbbreviationOfRepeteadTypes@@YA_NPEAHHH0_N1PEA_N@Z", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE && !i->is_thunk);
	TASK_CHECK(!i->is_virtual && !i->is_far && !i->is_static);
	TASK_CHECK(i->this_modifier && i->this_modifier[0] == '\0');
	TASK_CHECK(i->display && strstr(i->display, "bool __cdecl AbbreviationOfRepeteadTypes("));
	rz_msvc_info_free(i);

	// data symbol still parses as a non-function, non-thunk result
	i = libdemangle_msvc_info("?arr@@3PAHA", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE);
	TASK_CHECK(streq(i->display, "int * arr") && !i->is_thunk);
	TASK_CHECK(i->adjust_kind == RZ_MSVC_ADJUST_NONE);
	rz_msvc_info_free(i);

	// nested function type must not overwrite the outer thunk information
	i = libdemangle_msvc_info("?g@C@@WBA@EAAP6AHH@ZXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE);
	TASK_CHECK(i->adjust_kind == RZ_MSVC_ADJUST_STATIC && i->static_offset.value == 16);
	TASK_CHECK(i->display && strstr(i->display, "(__cdecl *)(int)"));
	TASK_CHECK(i->display && strstr(i->display, "`adjustor{16}'"));
	rz_msvc_info_free(i);

	// the result owns its text: freeing the input must leave it readable
	char *owned = strdup("?f@C@@WBA@EAAHXZ");
	i = libdemangle_msvc_info(owned, RZ_DEMANGLE_OPT_BASE);
	free(owned);
	TASK_CHECK(i && i->display && strstr(i->display, "`adjustor{16}'"));
	TASK_CHECK(i->static_offset.value == 16);
	rz_msvc_info_free(i);

	// successes and failures can be interleaved without cross-contamination
	RzMsvcInfo *bad = libdemangle_msvc_info("?f@C@@WPPPPPPPMEAAHXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(bad && bad->error == RZ_MSVC_INFO_ERR_NUMBER);
	RzMsvcInfo *good = libdemangle_msvc_info("?f@C@@WBA@EAAHXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(good && good->error == RZ_MSVC_INFO_ERR_NONE && good->static_offset.value == 16);
	RzMsvcInfo *bad2 = libdemangle_msvc_info("??_EDerived@@$4PPPPPPPM@A@EAAPEAXI@ZJUNK", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(bad2 && bad2->error == RZ_MSVC_INFO_ERR_TRAILING);
	RzMsvcInfo *good2 = libdemangle_msvc_info("?f@A@simple@@$R477PPPPPPPM@7AEXXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(good2 && good2->error == RZ_MSVC_INFO_ERR_NONE && good2->vtordisp_offset.value == -4);
	rz_msvc_info_free(bad);
	rz_msvc_info_free(good);
	rz_msvc_info_free(bad2);
	rz_msvc_info_free(good2);
}

///////////////////////////////////////////////////////////////////////////////
// Group 4: number encoding, signed boundaries, ranges and error categories
///////////////////////////////////////////////////////////////////////////////
static void run_numbers(void) {
	const char *one = "?f@C@@W0EAAHXZ";
	RzMsvcInfo *i = libdemangle_msvc_info(one, RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE && i->static_offset.value == 1);
	TASK_CHECK(slice_eq(one, &i->static_offset, "0")); // digit 0 encodes 1
	rz_msvc_info_free(i);

	const char *ten = "?f@C@@W9EAAHXZ";
	i = libdemangle_msvc_info(ten, RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->static_offset.value == 10 && slice_eq(ten, &i->static_offset, "9"));
	rz_msvc_info_free(i);

	const char *zero = "?f@C@@WA@EAAHXZ";
	i = libdemangle_msvc_info(zero, RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->static_offset.value == 0 && slice_eq(zero, &i->static_offset, "A@"));
	rz_msvc_info_free(i);

	// no-sign 0xFFFFFFFC must be the signed value -4, never 4294967292
	const char *neg4 = "?f@C@@WPPPPPPPM@EAAHXZ";
	i = libdemangle_msvc_info(neg4, RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE && i->static_offset.value == -4);
	TASK_CHECK(slice_eq(neg4, &i->static_offset, "PPPPPPPM@"));
	TASK_CHECK(i->static_offset.start == 7 && i->static_offset.end == 16);
	rz_msvc_info_free(i);

	// explicit '?' minus on a small digit
	const char *minus4 = "?f@C@@W?3EAAHXZ";
	i = libdemangle_msvc_info(minus4, RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->static_offset.value == -4 && slice_eq(minus4, &i->static_offset, "?3"));
	rz_msvc_info_free(i);

	// signed 32-bit boundaries
	i = libdemangle_msvc_info("?f@C@@WHPPPPPPP@EAAHXZ", RZ_DEMANGLE_OPT_BASE); // 0x7FFFFFFF
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE && i->static_offset.value == 2147483647);
	rz_msvc_info_free(i);
	i = libdemangle_msvc_info("?f@C@@W?IAAAAAAA@EAAHXZ", RZ_DEMANGLE_OPT_BASE); // -(0x80000000)
	TASK_CHECK(i && i->static_offset.value == (-2147483647 - 1));
	rz_msvc_info_free(i);
	i = libdemangle_msvc_info("?f@C@@WIAAAAAAA@EAAHXZ", RZ_DEMANGLE_OPT_BASE); // 0x80000000 reinterpreted
	TASK_CHECK(i && i->static_offset.value == (-2147483647 - 1));
	rz_msvc_info_free(i);

	// over-wide unsigned pattern: number error at the field's input offset
	i = libdemangle_msvc_info("?f@C@@WQQQQQQQQQQQQQQQQQQQQQ@EAAHXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NUMBER && i->error_offset == 7);
	TASK_CHECK(!i->display);
	rz_msvc_info_free(i);

	// negated magnitude that cannot fit signed 32-bit
	i = libdemangle_msvc_info("?f@C@@W?IAAAAAAB@EAAHXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NUMBER && i->error_offset == 7);
	rz_msvc_info_free(i);

	// missing '@' terminator
	i = libdemangle_msvc_info("?f@C@@WPPPPPPPMEAAHXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NUMBER && i->error_offset == 7);
	rz_msvc_info_free(i);

	// incomplete virtual adjustment field (second number missing)
	i = libdemangle_msvc_info("??_EDerived@@$4PPPPPPPM@EAAPEAXI@Z", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NUMBER && i->error_offset == 24);
	rz_msvc_info_free(i);

	// adjustment field cut off entirely (no encoded number follows); must be a
	// number error, never a crash, and a following good call stays independent
	i = libdemangle_msvc_info("?f@C@@G", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NUMBER && i->error_offset == 7);
	TASK_CHECK(!i->display);
	rz_msvc_info_free(i);
	i = libdemangle_msvc_info("??_EDerived@@$4", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NUMBER && i->error_offset == 15);
	rz_msvc_info_free(i);
	i = libdemangle_msvc_info("?f@C@@WBA@EAAHXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_NONE && i->static_offset.value == 16);
	rz_msvc_info_free(i);

	// trailing garbage after an otherwise complete symbol
	i = libdemangle_msvc_info("??_EDerived@@$4PPPPPPPM@A@EAAPEAXI@ZJUNK", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_TRAILING && i->error_offset == 36);
	rz_msvc_info_free(i);

	// unknown virtual thunk variant digit
	i = libdemangle_msvc_info("??_EDerived@@$9A@A@EAAPEAXI@Z", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_SYNTAX && i->error_offset == 14);
	rz_msvc_info_free(i);

	// unsupported / non-symbol inputs
	i = libdemangle_msvc_info("garbage", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_UNSUPPORTED);
	rz_msvc_info_free(i);
	i = libdemangle_msvc_info("??_9vcall@@$BA@AE", RZ_DEMANGLE_OPT_BASE); // vcall not required
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_UNSUPPORTED);
	rz_msvc_info_free(i);
	i = libdemangle_msvc_info("", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(i && i->error == RZ_MSVC_INFO_ERR_SYNTAX);
	rz_msvc_info_free(i);
	TASK_CHECK(libdemangle_msvc_info(NULL, RZ_DEMANGLE_OPT_BASE) != NULL); // object still returned
}

const struct task_case task_cases[] = {
	{ "adjustor", run_adjustor },
	{ "virtual", run_virtual },
	{ "signature", run_signature },
	{ "numbers", run_numbers },
};

const unsigned task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
