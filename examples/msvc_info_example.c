// SPDX-FileCopyrightText: 2026 RizinOrg <info@rizin.re>
// SPDX-License-Identifier: LGPL-3.0-only

/*
 * msvc_info_example.c - C usage example for libdemangle_msvc_info().
 *
 * Build from the repository root (only the C standard library is used by
 * this example itself; it links the MSVC demangling chain):
 *
 *   cc -std=gnu99 -O1 -Wall -Iinclude -Isrc \
 *      examples/msvc_info_example.c \
 *      src/msvc_info.c src/microsoft_demangle.c src/demangler.c src/demangler_util.c \
 *      -o msvc_info_example
 *   ./msvc_info_example
 *
 * The example prints the machine-readable adjustment information that a call
 * relationship analyzer needs for Windows C++ multiple-inheritance thunks:
 *
 *   - display      : owned, fully rendered demangled signature (same style as
 *                    libdemangle_handler_msvc(), with `vtordisp{a,b}' or
 *                    `vtordispex{a,b,c,d}' markers for virtual thunks);
 *   - error/offset : RZ_MSVC_INFO_OK on success, otherwise the rejection
 *                    category and the byte offset in the original symbol;
 *   - is_thunk / adjust_kind : none | static | vtordisp | vtordispex;
 *   - access       : private / protected / public / unknown (global);
 *   - near/far     : derived from the class letter or $ selector parity
 *                    ($0/1 private, $2/3 protected, $4/5 public; odd = far);
 *   - this_mod     : const/volatile/__ptr64/__unaligned/__restrict/ref flags
 *                    plus an owned rendered qualifier text;
 *   - numbers      : static_offset, vtordisp, vbptr_offset, vbtable_slot,
 *                    each with a signed int32 value, a present flag and the
 *                    half-open [begin,end) byte range in the input symbol.
 *                    Absent fields have present == false (never zero-filled).
 *
 * The result owns its strings, so the input buffer may be freed immediately
 * after the call; release the result with libdemangle_msvc_info_free().
 */

#include "rz_msvc_info.h"

#include <stdio.h>
#include <stdlib.h>

static const char *kind_name(RzMsvcAdjustKind kind) {
	switch (kind) {
	case RZ_MSVC_ADJUST_NONE:      return "none";
	case RZ_MSVC_ADJUST_STATIC:    return "static";
	case RZ_MSVC_ADJUST_VTORDISP:  return "vtordisp";
	case RZ_MSVC_ADJUST_VTORDISPEX: return "vtordispex";
	}
	return "?";
}

static const char *access_name(RzMsvcAccess access) {
	switch (access) {
	case RZ_MSVC_ACCESS_PRIVATE:   return "private";
	case RZ_MSVC_ACCESS_PROTECTED: return "protected";
	case RZ_MSVC_ACCESS_PUBLIC:    return "public";
	default:                       return "unknown";
	}
}

static const char *error_name(RzMsvcInfoError error) {
	switch (error) {
	case RZ_MSVC_INFO_OK:                  return "ok";
	case RZ_MSVC_INFO_ERR_INVALID_SYMBOL:   return "invalid-symbol";
	case RZ_MSVC_INFO_ERR_UNSUPPORTED:      return "unsupported";
	case RZ_MSVC_INFO_ERR_MALFORMED:        return "malformed";
	case RZ_MSVC_INFO_ERR_NUMBER_RANGE:     return "number-range";
	case RZ_MSVC_INFO_ERR_NUMBER_TERMINATOR: return "number-terminator";
	case RZ_MSVC_INFO_ERR_TRAILING_INPUT:   return "trailing-input";
	case RZ_MSVC_INFO_ERR_ALLOC:            return "alloc";
	}
	return "?";
}

static void print_number(const char *label, const RzMsvcNumber *n) {
	if (!n->present) {
		printf("    %-14s absent\n", label);
		return;
	}
	printf("    %-14s value=%d range=[%zu,%zu)\n",
	       label, n->value, n->begin, n->end);
}

static void analyze(const char *symbol) {
	RzMsvcInfo *info = libdemangle_msvc_info(symbol, RZ_DEMANGLE_OPT_BASE);
	if (!info) {
		printf("symbol: %s\n  libdemangle_msvc_info returned NULL (bad argument/alloc)\n\n",
		       symbol);
		return;
	}

	printf("symbol : %s\n", symbol);
	printf("error  : %s (offset %zu)\n", error_name(info->error), info->error_offset);
	if (info->display) {
		printf("display: %s\n", info->display);
	}
	printf("thunk  : %s kind=%s access=%s near=%s far=%s selector=%d\n",
	       info->is_thunk ? "yes" : "no",
	       kind_name(info->adjust_kind),
	       access_name(info->access),
	       info->near ? "yes" : "no",
	       info->far ? "yes" : "no",
	       info->selector);
	printf("this   : const=%d volatile=%d ptr64=%d unaligned=%d restrict=%d "
	       "lref=%d rref=%d text=\"%s\"\n",
	       info->this_mod.is_const, info->this_mod.is_volatile, info->this_mod.ptr64,
	       info->this_mod.unaligned, info->this_mod.restrict_,
	       info->this_mod.lvalue_ref, info->this_mod.rvalue_ref,
	       info->this_mod.text ? info->this_mod.text : "");
	printf("adjustment numbers (signed int32 + source ranges):\n");
	print_number("static_offset", &info->static_offset);
	print_number("vtordisp", &info->vtordisp);
	print_number("vbptr_offset", &info->vbptr_offset);
	print_number("vbtable_slot", &info->vbtable_slot);
	print_number("selector", &info->selector_field);
	printf("adjust token span: [%zu,%zu)\n\n", info->adjust_begin, info->adjust_end);

	libdemangle_msvc_info_free(info);
}

int main(void) {
	/* Virtual inheritance vtordisp thunk: (-4, 0), public near ($4). */
	analyze("??_EDerived@@$4PPPPPPPM@A@EAAPEAXI@Z");

	/* Extended vtordisp thunk: (vbptr=8, vbtable=8, vtordisp=-4, static=8). */
	analyze("?f@A@simple@@$R477PPPPPPPM@7AEXXZ");

	/* Ordinary member function: kind == none, full normal signature. */
	analyze("?public_func@TEST_CLASS@@QEAAHXZ");

	/* A rejected symbol: over-wide number reports category and offset. */
	analyze("?b@C@@$0PPPPPPPPP@A@AEXXZ");

	return 0;
}
