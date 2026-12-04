// SPDX-FileCopyrightText: 2026 RizinOrg <info@rizin.re>
// SPDX-License-Identifier: LGPL-3.0-only

/*
 * Task acceptance tests for the machine-readable MSVC adjustment-thunk API
 * (libdemangle_msvc_info / libdemangle_msvc_info_free) and for the virtual
 * inheritance thunk support added to the production MSVC parsing chain.
 *
 * Only the C standard library and the project headers are used.
 */

#include "task_support/check.h"

#include "rz_msvc_info.h"
#include "rz_libdemangle.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int tc_contains(const char *haystack, const char *needle) {
	return haystack && needle && strstr(haystack, needle) != NULL;
}

static int tc_count(const char *haystack, const char *needle) {
	size_t nlen;
	int count = 0;
	const char *p;
	if (!haystack || !needle || !(nlen = strlen(needle))) {
		return 0;
	}
	for (p = haystack; (p = strstr(p, needle)) != NULL; p += nlen) {
		count++;
	}
	return count;
}

static RzMsvcInfo *tc_parse(const char *symbol) {
	return libdemangle_msvc_info(symbol, RZ_DEMANGLE_OPT_BASE);
}

/* ----------------------------------------------------------------------- */
/* Group 1: static adjustor thunks (existing W/G/O/P letter path, new info) */
/* ----------------------------------------------------------------------- */

static void test_adjustor(void) {
	/* Ordinary W static adjustor with hex offset BA@ = 16. */
	RzMsvcInfo *info = tc_parse("?f@C@@WBA@EAAHXZ");
	TASK_CHECK(info != NULL);
	TASK_CHECK(info->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(info->display != NULL);
	TASK_CHECK(tc_contains(info->display, "C::f`adjustor{16}'(void)"));
	TASK_CHECK(tc_contains(info->display, "[thunk]:public virtual:"));
	TASK_CHECK(info->is_thunk == true);
	TASK_CHECK(info->adjust_kind == RZ_MSVC_ADJUST_STATIC);
	TASK_CHECK(info->access == RZ_MSVC_ACCESS_PUBLIC);
	TASK_CHECK(info->near == true);
	TASK_CHECK(info->far == false);
	TASK_CHECK(info->selector == -1);
	TASK_CHECK(info->static_offset.present == true);
	TASK_CHECK(info->static_offset.value == 16);
	TASK_CHECK(info->static_offset.begin == 7);  /* 'B' of BA@ */
	TASK_CHECK(info->static_offset.end == 10);    /* after '@' */
	TASK_CHECK(info->adjust_begin == 6);          /* 'W' */
	TASK_CHECK(info->adjust_end == 10);
	TASK_CHECK(info->vtordisp.present == false);
	TASK_CHECK(info->vbptr_offset.present == false);
	TASK_CHECK(info->vbtable_slot.present == false);
	TASK_CHECK(info->this_mod.present == true);
	TASK_CHECK(info->this_mod.ptr64 == true);
	libdemangle_msvc_info_free(info);

	/* Digit-shortcut offset W7 -> encoded 8. */
	info = tc_parse("?f@C@@W7EAAHXZ");
	TASK_CHECK(info != NULL && info->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(info->adjust_kind == RZ_MSVC_ADJUST_STATIC);
	TASK_CHECK(info->static_offset.value == 8);
	TASK_CHECK(info->static_offset.begin == 7);
	TASK_CHECK(info->static_offset.end == 8);
	TASK_CHECK(tc_contains(info->display, "adjustor{8}"));
	libdemangle_msvc_info_free(info);

	/* H is the odd (far) private-virtual thunk letter; BA@ = 16. */
	info = tc_parse("?g@P@@HBA@EAAHXZ");
	TASK_CHECK(info != NULL && info->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(info->is_thunk == true);
	TASK_CHECK(info->adjust_kind == RZ_MSVC_ADJUST_STATIC);
	TASK_CHECK(info->access == RZ_MSVC_ACCESS_PRIVATE);
	TASK_CHECK(info->near == false);
	TASK_CHECK(info->far == true);
	TASK_CHECK(info->static_offset.value == 16);
	TASK_CHECK(tc_contains(info->display, "[thunk]:private virtual:"));
	TASK_CHECK(tc_contains(info->display, "P::g`adjustor{16}'"));
	libdemangle_msvc_info_free(info);

	/* The legacy string handler must still surface static adjustors. */
	char *legacy = libdemangle_handler_msvc("?f@C@@WBA@EAAHXZ", RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(legacy != NULL);
	TASK_CHECK(tc_contains(legacy, "adjustor{16}"));
	free(legacy);
}

/* ----------------------------------------------------------------------- */
/* Group 2: virtual inheritance thunks ($0..$5 vtordisp, $R0..$R5 ex)      */
/* ----------------------------------------------------------------------- */

static void test_virtual(void) {
	/* Mandated symbol 1: vtordisp (-4, 0), selector $4 = public near. */
	const char *s1 = "??_EDerived@@$4PPPPPPPM@A@EAAPEAXI@Z";
	RzMsvcInfo *v1 = tc_parse(s1);
	TASK_CHECK(v1 != NULL);
	TASK_CHECK(v1->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(v1->display != NULL);
	TASK_CHECK(tc_contains(v1->display, "Derived::vector_dtor"));
	TASK_CHECK(tc_contains(v1->display, "vtordisp{-4,0}"));
	TASK_CHECK(tc_contains(v1->display, "(unsigned int)"));
	TASK_CHECK(tc_contains(v1->display, "void * __ptr64 __cdecl"));
	TASK_CHECK(v1->is_thunk == true);
	TASK_CHECK(v1->adjust_kind == RZ_MSVC_ADJUST_VTORDISP);
	TASK_CHECK(v1->access == RZ_MSVC_ACCESS_PUBLIC);
	TASK_CHECK(v1->near == true);
	TASK_CHECK(v1->far == false);
	TASK_CHECK(v1->selector == 4);
	TASK_CHECK(v1->selector_field.present == true);
	TASK_CHECK(v1->selector_field.value == 4);
	TASK_CHECK(v1->selector_field.begin == 14); /* '4' */
	TASK_CHECK(v1->selector_field.end == 15);
	TASK_CHECK(v1->vtordisp.present == true);
	TASK_CHECK(v1->vtordisp.value == -4);        /* PPPPPPPM@ = 0xFFFFFFFC */
	TASK_CHECK(v1->vtordisp.begin == 15);
	TASK_CHECK(v1->vtordisp.end == 24);
	TASK_CHECK(v1->static_offset.present == true);
	TASK_CHECK(v1->static_offset.value == 0);    /* A@ */
	TASK_CHECK(v1->static_offset.begin == 24);
	TASK_CHECK(v1->static_offset.end == 26);
	TASK_CHECK(v1->vbptr_offset.present == false);
	TASK_CHECK(v1->vbtable_slot.present == false);
	TASK_CHECK(v1->adjust_begin == 13);         /* '$' */
	TASK_CHECK(v1->adjust_end == 26);
	TASK_CHECK(v1->this_mod.present == true);
	TASK_CHECK(v1->this_mod.ptr64 == true);
	libdemangle_msvc_info_free(v1);

	/* Mandated symbol 2: vtordispex (8, 8, -4, 8), selector $R4. */
	const char *s2 = "?f@A@simple@@$R477PPPPPPPM@7AEXXZ";
	RzMsvcInfo *v2 = tc_parse(s2);
	TASK_CHECK(v2 != NULL);
	TASK_CHECK(v2->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(v2->display != NULL);
	TASK_CHECK(tc_contains(v2->display, "simple::A::f"));
	TASK_CHECK(tc_contains(v2->display, "vtordispex{8,8,-4,8}"));
	TASK_CHECK(tc_contains(v2->display, "(void)"));
	TASK_CHECK(tc_contains(v2->display, "__thiscall"));
	TASK_CHECK(v2->is_thunk == true);
	TASK_CHECK(v2->adjust_kind == RZ_MSVC_ADJUST_VTORDISPEX);
	TASK_CHECK(v2->access == RZ_MSVC_ACCESS_PUBLIC);
	TASK_CHECK(v2->near == true);
	TASK_CHECK(v2->far == false);
	TASK_CHECK(v2->selector == 4);
	TASK_CHECK(v2->selector_field.value == 4);
	TASK_CHECK(v2->selector_field.begin == 15); /* '4' after '$R' */
	TASK_CHECK(v2->selector_field.end == 16);
	TASK_CHECK(v2->vbptr_offset.present == true);
	TASK_CHECK(v2->vbptr_offset.value == 8);     /* digit '7' => 8 */
	TASK_CHECK(v2->vbptr_offset.begin == 16);
	TASK_CHECK(v2->vbptr_offset.end == 17);
	TASK_CHECK(v2->vbtable_slot.present == true);
	TASK_CHECK(v2->vbtable_slot.value == 8);     /* second '7' */
	TASK_CHECK(v2->vbtable_slot.begin == 17);
	TASK_CHECK(v2->vbtable_slot.end == 18);
	TASK_CHECK(v2->vtordisp.present == true);
	TASK_CHECK(v2->vtordisp.value == -4);
	TASK_CHECK(v2->vtordisp.begin == 18);
	TASK_CHECK(v2->vtordisp.end == 27);
	TASK_CHECK(v2->static_offset.present == true);
	TASK_CHECK(v2->static_offset.value == 8);    /* trailing digit '7' */
	TASK_CHECK(v2->static_offset.begin == 27);
	TASK_CHECK(v2->static_offset.end == 28);
	TASK_CHECK(v2->adjust_begin == 13);
	TASK_CHECK(v2->adjust_end == 28);
	TASK_CHECK(v2->this_mod.present == true);
	TASK_CHECK(v2->this_mod.ptr64 == false);
	libdemangle_msvc_info_free(v2);

	/* The legacy handler must see the newly supported virtual thunks. */
	char *legacy1 = libdemangle_handler_msvc(s1, RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(legacy1 != NULL);
	TASK_CHECK(tc_contains(legacy1, "vtordisp{-4,0}"));
	free(legacy1);
	char *legacy2 = libdemangle_handler_msvc(s2, RZ_DEMANGLE_OPT_BASE);
	TASK_CHECK(legacy2 != NULL);
	TASK_CHECK(tc_contains(legacy2, "vtordispex{8,8,-4,8}"));
	free(legacy2);

	/* Selector matrix $0..$5: 0/1 private, 2/3 protected, 4/5 public;
	 * odd selectors are far.  Layout of "?f@C@@$<n>A@A@AEXXZ" is fixed. */
	const RzMsvcAccess expected_access[6] = {
		RZ_MSVC_ACCESS_PRIVATE, RZ_MSVC_ACCESS_PRIVATE,
		RZ_MSVC_ACCESS_PROTECTED, RZ_MSVC_ACCESS_PROTECTED,
		RZ_MSVC_ACCESS_PUBLIC, RZ_MSVC_ACCESS_PUBLIC,
	};
	for (int n = 0; n <= 5; n++) {
		char sym[64];
		snprintf(sym, sizeof(sym), "?f@C@@$%dA@A@AEXXZ", n);
		RzMsvcInfo *m = tc_parse(sym);
		TASK_CHECK(m != NULL);
		TASK_CHECK(m->error == RZ_MSVC_INFO_OK);
		TASK_CHECK(m->adjust_kind == RZ_MSVC_ADJUST_VTORDISP);
		TASK_CHECK(m->access == expected_access[n]);
		TASK_CHECK(m->selector == n);
		TASK_CHECK(m->far == (n & 1) != 0);
		TASK_CHECK(m->near == (n & 1) == 0);
		TASK_CHECK(m->selector_field.begin == 7);
		TASK_CHECK(m->selector_field.end == 8);
		TASK_CHECK(m->vtordisp.value == 0);
		TASK_CHECK(m->static_offset.value == 0);
		/* Display keeps the shared thunk style; near/far lives in fields. */
		TASK_CHECK(tc_contains(m->display, "[thunk]:"));
		TASK_CHECK(tc_contains(m->display, "vtordisp{0,0}"));
		libdemangle_msvc_info_free(m);
	}

	/* $R5: extended form with public/far selector and four zero fields. */
	RzMsvcInfo *rx = tc_parse("?f@C@@$R5A@A@A@A@AEXXZ");
	TASK_CHECK(rx != NULL && rx->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(rx->adjust_kind == RZ_MSVC_ADJUST_VTORDISPEX);
	TASK_CHECK(rx->access == RZ_MSVC_ACCESS_PUBLIC);
	TASK_CHECK(rx->far == true && rx->near == false);
	TASK_CHECK(rx->selector == 5);
	TASK_CHECK(rx->selector_field.begin == 8);
	TASK_CHECK(rx->vbptr_offset.value == 0 && rx->vbtable_slot.value == 0);
	TASK_CHECK(rx->vtordisp.value == 0 && rx->static_offset.value == 0);
	TASK_CHECK(tc_contains(rx->display, "vtordispex{0,0,0,0}"));
	libdemangle_msvc_info_free(rx);
}

/* ----------------------------------------------------------------------- */
/* Group 3: ordinary member/template signatures stay on the old parser      */
/* ----------------------------------------------------------------------- */

static void test_signature(void) {
	/* Plain public member with int return / void args + __ptr64. */
	RzMsvcInfo *pub = tc_parse("?public_func@TEST_CLASS@@QEAAHXZ");
	TASK_CHECK(pub != NULL && pub->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(pub->display != NULL);
	TASK_CHECK(pub->is_thunk == false);
	TASK_CHECK(pub->adjust_kind == RZ_MSVC_ADJUST_NONE);
	TASK_CHECK(pub->access == RZ_MSVC_ACCESS_PUBLIC);
	TASK_CHECK(pub->near == true && pub->far == false);
	TASK_CHECK(pub->selector == -1);
	TASK_CHECK(pub->static_offset.present == false);
	TASK_CHECK(tc_contains(pub->display,
	                       "public: int __cdecl TEST_CLASS::public_func(void) __ptr64"));
	TASK_CHECK(pub->this_mod.present == true);
	TASK_CHECK(pub->this_mod.ptr64 == true);
	TASK_CHECK(pub->this_mod.is_const == false);
	libdemangle_msvc_info_free(pub);

	/* Private member, void return. */
	RzMsvcInfo *priv = tc_parse("?private_func@TEST_CLASS@@AEAAXXZ");
	TASK_CHECK(priv != NULL && priv->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(priv->adjust_kind == RZ_MSVC_ADJUST_NONE);
	TASK_CHECK(priv->access == RZ_MSVC_ACCESS_PRIVATE);
	TASK_CHECK(tc_contains(priv->display,
	                        "private: void __cdecl TEST_CLASS::private_func(void) __ptr64"));
	libdemangle_msvc_info_free(priv);

	/* Const this qualifier must be captured structurally and in text. */
	RzMsvcInfo *c = tc_parse("?const_func@C@@QEBAHXZ");
	TASK_CHECK(c != NULL && c->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(c->access == RZ_MSVC_ACCESS_PUBLIC);
	TASK_CHECK(c->this_mod.present == true);
	TASK_CHECK(c->this_mod.is_const == true);
	TASK_CHECK(c->this_mod.is_volatile == false);
	TASK_CHECK(c->this_mod.ptr64 == true);
	TASK_CHECK(c->this_mod.text != NULL);
	TASK_CHECK(tc_contains(c->this_mod.text, "const"));
	TASK_CHECK(tc_contains(c->this_mod.text, "__ptr64"));
	TASK_CHECK(tc_contains(c->display, "C::const_func(void)const __ptr64"));
	libdemangle_msvc_info_free(c);

	/* Member template with template scope and a name back-reference (0). */
	RzMsvcInfo *tpl = tc_parse("??$MyTemplateFunction@VClass1@@@Class1@@QAEXPAV0@@Z");
	TASK_CHECK(tpl != NULL && tpl->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(tpl->adjust_kind == RZ_MSVC_ADJUST_NONE);
	TASK_CHECK(tpl->is_thunk == false);
	TASK_CHECK(tpl->access == RZ_MSVC_ACCESS_PUBLIC);
	TASK_CHECK(tc_contains(tpl->display,
	                        "Class1::MyTemplateFunction<class Class1>(class Class1 *)"));
	libdemangle_msvc_info_free(tpl);

	/* Nested template scope with two template arguments. */
	RzMsvcInfo *tpl2 = tc_parse("?xyz@?$abc@V?$def@H@@PAX@@YAXXZ");
	TASK_CHECK(tpl2 != NULL && tpl2->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(tpl2->adjust_kind == RZ_MSVC_ADJUST_NONE);
	TASK_CHECK(tc_contains(tpl2->display, "abc<class def<int>, void *>::xyz(void)"));
	libdemangle_msvc_info_free(tpl2);

	/* Member with three repeated int parameters. */
	RzMsvcInfo *rep = tc_parse("?repeat@C@@QEAAXHHH@Z");
	TASK_CHECK(rep != NULL && rep->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(rep->adjust_kind == RZ_MSVC_ADJUST_NONE);
	TASK_CHECK(rep->access == RZ_MSVC_ACCESS_PUBLIC);
	TASK_CHECK(tc_contains(rep->display, "C::repeat(int, int, int)"));
	TASK_CHECK(tc_count(rep->display, "int") >= 3);
	libdemangle_msvc_info_free(rep);

	/* Repeated back-referenced parameters (name + type abbreviation tables).
	 * The new $-field logic must not consume or disturb these. */
	RzMsvcInfo *br = tc_parse(
		"?AbbreviationOfRepeteadNames@@YAPEAVTEST_CLASS@@PEAV1@00AEAV1@@Z");
	TASK_CHECK(br != NULL && br->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(br->adjust_kind == RZ_MSVC_ADJUST_NONE);
	TASK_CHECK(br->access == RZ_MSVC_ACCESS_UNKNOWN); /* global Y function */
	/* One occurrence in the return type plus four repeated parameters. */
	TASK_CHECK(tc_count(br->display, "TEST_CLASS") == 5);
	TASK_CHECK(tc_contains(br->display,
	                        "class TEST_CLASS * __ptr64, class TEST_CLASS * __ptr64, "
	                        "class TEST_CLASS * __ptr64, class TEST_CLASS & __ptr64"));
	libdemangle_msvc_info_free(br);

	/* Bad adjustment field followed by a normal call must work and the
	 * failed call must not leak state into the next successful parse. */
	RzMsvcInfo *bad = tc_parse("?b@C@@$0PPPPPPPPP@A@AEXXZ");
	TASK_CHECK(bad != NULL);
	TASK_CHECK(bad->error != RZ_MSVC_INFO_OK);
	TASK_CHECK(bad->display == NULL);
	libdemangle_msvc_info_free(bad);

	RzMsvcInfo *after = tc_parse("?public_func@TEST_CLASS@@QEAAHXZ");
	TASK_CHECK(after != NULL && after->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(after->adjust_kind == RZ_MSVC_ADJUST_NONE);
	TASK_CHECK(tc_contains(after->display, "TEST_CLASS::public_func(void)"));
	libdemangle_msvc_info_free(after);
}

/* ----------------------------------------------------------------------- */
/* Group 4: number encoding boundaries, ranges and rejection categories    */
/* ----------------------------------------------------------------------- */

static void test_numbers(void) {
	/* A@ is explicitly 0. */
	RzMsvcInfo *z = tc_parse("?n@C@@$0A@A@AEXXZ");
	TASK_CHECK(z != NULL && z->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(z->vtordisp.present == true && z->vtordisp.value == 0);
	TASK_CHECK(z->vtordisp.begin == 8 && z->vtordisp.end == 10);
	TASK_CHECK(z->static_offset.value == 0);
	libdemangle_msvc_info_free(z);

	/* int32 max: 0x7FFFFFFF = H + seven P nibbles (A=0..P=15). */
	RzMsvcInfo *maxv = tc_parse("?n@C@@$0HPPPPPPP@A@AEXXZ");
	TASK_CHECK(maxv != NULL && maxv->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(maxv->vtordisp.value == 2147483647);
	TASK_CHECK(maxv->vtordisp.begin == 8 && maxv->vtordisp.end == 17);
	TASK_CHECK(tc_contains(maxv->display, "vtordisp{2147483647,0}"));
	libdemangle_msvc_info_free(maxv);

	/* int32 min: 0x80000000 = I + seven A nibbles. */
	RzMsvcInfo *minv = tc_parse("?n@C@@$0IAAAAAAA@A@AEXXZ");
	TASK_CHECK(minv != NULL && minv->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(minv->vtordisp.value == -2147483648);
	TASK_CHECK(minv->vtordisp.begin == 8 && minv->vtordisp.end == 17);
	TASK_CHECK(tc_contains(minv->display, "vtordisp{-2147483648,0}"));
	libdemangle_msvc_info_free(minv);

	/* Two's complement pattern without '?' sign: -4 and -1. */
	RzMsvcInfo *m4 = tc_parse("?n@C@@$0PPPPPPPM@A@AEXXZ");
	TASK_CHECK(m4 != NULL && m4->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(m4->vtordisp.value == -4);
	libdemangle_msvc_info_free(m4);
	RzMsvcInfo *m1 = tc_parse("?n@C@@$0PPPPPPPP@A@AEXXZ");
	TASK_CHECK(m1 != NULL && m1->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(m1->vtordisp.value == -1);
	libdemangle_msvc_info_free(m1);

	/* Digit shortcut '7' means 8; digit '9' means 10 with '?' sign -10. */
	RzMsvcInfo *d8 = tc_parse("?n@C@@$07A@AEXXZ");
	TASK_CHECK(d8 != NULL && d8->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(d8->vtordisp.value == 8);
	TASK_CHECK(d8->vtordisp.begin == 8 && d8->vtordisp.end == 9);
	TASK_CHECK(d8->static_offset.value == 0);
	libdemangle_msvc_info_free(d8);
	RzMsvcInfo *neg10 = tc_parse("?n@C@@$0?9A@AEXXZ");
	TASK_CHECK(neg10 != NULL && neg10->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(neg10->vtordisp.value == -10);
	TASK_CHECK(neg10->vtordisp.begin == 8 && neg10->vtordisp.end == 10);
	libdemangle_msvc_info_free(neg10);

	/* Over-wide hex number (9 nibbles > 32 bits): category + offset. */
	RzMsvcInfo *over = tc_parse("?b@C@@$0PPPPPPPPP@A@AEXXZ");
	TASK_CHECK(over != NULL);
	TASK_CHECK(over->error == RZ_MSVC_INFO_ERR_NUMBER_RANGE);
	TASK_CHECK(over->error_offset == 16); /* 9th P */
	TASK_CHECK(over->display == NULL);
	libdemangle_msvc_info_free(over);

	/* Missing '@' terminator: the run stops at '7'. */
	RzMsvcInfo *noterm = tc_parse("?b@C@@$0PPPPPPPM7A@AEXXZ");
	TASK_CHECK(noterm != NULL);
	TASK_CHECK(noterm->error == RZ_MSVC_INFO_ERR_NUMBER_TERMINATOR);
	TASK_CHECK(noterm->error_offset == 16); /* the '7' where '@' expected */
	libdemangle_msvc_info_free(noterm);

	/* Incomplete vtordisp fields (only one number before end). */
	RzMsvcInfo *inc = tc_parse("?b@C@@$0A@");
	TASK_CHECK(inc != NULL);
	TASK_CHECK(inc->error == RZ_MSVC_INFO_ERR_MALFORMED);
	TASK_CHECK(inc->error_offset == 10); /* strlen("?b@C@@$0A@") */
	libdemangle_msvc_info_free(inc);

	/* Incomplete vtordispex fields (three of four numbers). */
	RzMsvcInfo *incex = tc_parse("?b@C@@$R4A@A@A@");
	TASK_CHECK(incex != NULL);
	TASK_CHECK(incex->error == RZ_MSVC_INFO_ERR_MALFORMED);
	TASK_CHECK(incex->error_offset == 15); /* strlen */
	libdemangle_msvc_info_free(incex);

	/* Selector outside 0..5 (both forms). */
	RzMsvcInfo *badsel = tc_parse("?b@C@@$9A@A@AEXXZ");
	TASK_CHECK(badsel != NULL);
	TASK_CHECK(badsel->error == RZ_MSVC_INFO_ERR_MALFORMED);
	TASK_CHECK(badsel->error_offset == 7); /* '9' */
	libdemangle_msvc_info_free(badsel);
	RzMsvcInfo *badselr = tc_parse("?b@C@@$R9A@A@A@A@AEXXZ");
	TASK_CHECK(badselr != NULL);
	TASK_CHECK(badselr->error == RZ_MSVC_INFO_ERR_MALFORMED);
	TASK_CHECK(badselr->error_offset == 8); /* '9' after '$R' */
	libdemangle_msvc_info_free(badselr);

	/* Strict entry rejects trailing garbage the legacy handler tolerates. */
	RzMsvcInfo *trail = tc_parse("?f@C@@QEAAHXZJUNK");
	TASK_CHECK(trail != NULL);
	TASK_CHECK(trail->error == RZ_MSVC_INFO_ERR_TRAILING_INPUT);
	TASK_CHECK(trail->error_offset == 13); /* 'J' */
	TASK_CHECK(trail->display == NULL);
	libdemangle_msvc_info_free(trail);

	/* NULL input is rejected gracefully; free(NULL) is a no-op. */
	TASK_CHECK(libdemangle_msvc_info(NULL, RZ_DEMANGLE_OPT_BASE) == NULL);
	libdemangle_msvc_info_free(NULL);

	/* Interleaved success/failure calls must stay independent. */
	for (int round = 0; round < 5; round++) {
		RzMsvcInfo *bad = tc_parse("?b@C@@$0PPPPPPPPP@A@AEXXZ");
		TASK_CHECK(bad != NULL && bad->error == RZ_MSVC_INFO_ERR_NUMBER_RANGE);
		libdemangle_msvc_info_free(bad);
		RzMsvcInfo *good = tc_parse("??_EDerived@@$4PPPPPPPM@A@EAAPEAXI@Z");
		TASK_CHECK(good != NULL && good->error == RZ_MSVC_INFO_OK);
		TASK_CHECK(good->vtordisp.value == -4 && good->static_offset.value == 0);
		libdemangle_msvc_info_free(good);
	}

	/* Two results alive at once do not alias each other. */
	RzMsvcInfo *a = tc_parse("??_EDerived@@$4PPPPPPPM@A@EAAPEAXI@Z");
	RzMsvcInfo *b = tc_parse("?f@A@simple@@$R477PPPPPPPM@7AEXXZ");
	TASK_CHECK(a != NULL && b != NULL);
	TASK_CHECK(a->vtordisp.value == -4 && a->static_offset.value == 0);
	TASK_CHECK(b->vbptr_offset.value == 8 && b->vbtable_slot.value == 8);
	TASK_CHECK(b->vtordisp.value == -4 && b->static_offset.value == 8);
	TASK_CHECK(tc_contains(a->display, "vtordisp{-4,0}"));
	TASK_CHECK(tc_contains(b->display, "vtordispex{8,8,-4,8}"));
	libdemangle_msvc_info_free(a);
	libdemangle_msvc_info_free(b);

	/* The result owns its data: freeing the input afterwards is safe. */
	char *owned = strdup("??_EDerived@@$4PPPPPPPM@A@EAAPEAXI@Z");
	TASK_CHECK(owned != NULL);
	RzMsvcInfo *kept = tc_parse(owned);
	free(owned);
	TASK_CHECK(kept != NULL && kept->error == RZ_MSVC_INFO_OK);
	TASK_CHECK(kept->vtordisp.value == -4);
	TASK_CHECK(kept->display != NULL && tc_contains(kept->display, "vtordisp{-4,0}"));
	TASK_CHECK(kept->this_mod.text == NULL || strstr(kept->this_mod.text, "__ptr64") != NULL);
	libdemangle_msvc_info_free(kept);
}

/* ----------------------------------------------------------------------- */
/* Registration consumed by task_support/main.c                            */
/* ----------------------------------------------------------------------- */

const struct task_case task_cases[] = {
	{ "adjustor", test_adjustor },
	{ "virtual", test_virtual },
	{ "signature", test_signature },
	{ "numbers", test_numbers },
};

const unsigned task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
