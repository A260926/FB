// SPDX-FileCopyrightText: 2026 RizinOrg <info@rizin.re>
// SPDX-License-Identifier: LGPL-3.0-only

#include <rz_msvc_info.h>
#include "demangler.h"
#include "microsoft_demangle.h"

#include <stdlib.h>
#include <string.h>

static RzMsvcInfo *msvc_info_new(void) {
	RzMsvcInfo *info = calloc(1, sizeof(RzMsvcInfo));
	if (info) {
		info->access = RZ_MSVC_ACCESS_PRIVATE;
		info->adjust_kind = RZ_MSVC_ADJUST_NONE;
		info->error = RZ_MSVC_INFO_ERR_NONE;
	}
	return info;
}

static void msvc_info_copy_num(RzMsvcNum *dst, const SThunkField *src) {
	dst->present = src->present;
	if (src->present) {
		dst->value = thunk_field_value(src);
		dst->start = src->start;
		dst->end = src->end;
	}
}

static RzMsvcInfoErr msvc_map_error(EDemanglerErr derr, EThunkErrDomain domain) {
	switch (derr) {
	case eDemanglerErrMemoryAllocation:
		return RZ_MSVC_INFO_ERR_MEMORY;
	case eDemanglerErrUnsupportedMangling:
		return RZ_MSVC_INFO_ERR_UNSUPPORTED;
	default:
		break;
	}
	switch (domain) {
	case eThunkErrNumber:
		return RZ_MSVC_INFO_ERR_NUMBER;
	case eThunkErrTrailing:
		return RZ_MSVC_INFO_ERR_TRAILING;
	case eThunkErrSyntax:
	default:
		return RZ_MSVC_INFO_ERR_SYNTAX;
	}
}

RZ_MSVC_INFO_EXPORT RzMsvcInfo *libdemangle_msvc_info(const char *symbol, RzDemangleOpts opts) {
	(void)opts;
	RzMsvcInfo *info = msvc_info_new();
	if (!info) {
		return NULL;
	}

	if (!symbol || !*symbol) {
		info->error = RZ_MSVC_INFO_ERR_SYNTAX;
		info->error_offset = 0;
		return info;
	}

	// vcall thunks ('??_9...') and RTTI ('.?...') are not function symbols
	// exposed through this interface.
	if (!strncmp(symbol, "??_9", 4) || !strncmp(symbol, ".?", 2)) {
		info->error = RZ_MSVC_INFO_ERR_UNSUPPORTED;
		info->error_offset = 0;
		return info;
	}
	if (*symbol != '?') {
		info->error = RZ_MSVC_INFO_ERR_UNSUPPORTED;
		info->error_offset = 0;
		return info;
	}

	SDemangler *mangler = NULL;
	if (create_demangler(&mangler) != eDemanglerErrOK || !mangler) {
		info->error = RZ_MSVC_INFO_ERR_MEMORY;
		return info;
	}

	EDemanglerErr ierr = init_demangler(mangler, (char *)symbol);
	if (ierr != eDemanglerErrOK) {
		info->error = msvc_map_error(ierr, eThunkErrSyntax);
		free_demangler(mangler);
		return info;
	}

	// Offsets are measured against the full input symbol (including its
	// leading '?'), so every reported range points into the caller's string.
	SThunkCtx thunk;
	thunk_ctx_init(&thunk, mangler->symbol, true);

	char *display = NULL;
	EDemanglerErr err = microsoft_demangle_ex(mangler, &display, &thunk);

	if (err == eDemanglerErrOK && thunk.err == eDemanglerErrOK) {
		info->display = display; // already an independent allocation
		display = NULL;
		info->is_thunk = thunk.kind != eThunkNone;
		switch (thunk.access) {
		case 1:
			info->access = RZ_MSVC_ACCESS_PROTECTED;
			break;
		case 2:
			info->access = RZ_MSVC_ACCESS_PUBLIC;
			break;
		default:
			info->access = RZ_MSVC_ACCESS_PRIVATE;
			break;
		}
		info->is_virtual = thunk.virt;
		info->is_static = thunk.is_static;
		info->is_far = thunk.far;
		info->this_modifier = thunk.this_modifier ? strdup(thunk.this_modifier) : strdup("");
		if (!info->this_modifier) {
			info->error = RZ_MSVC_INFO_ERR_MEMORY;
		}
		switch (thunk.kind) {
		case eThunkStatic:
			info->adjust_kind = RZ_MSVC_ADJUST_STATIC;
			msvc_info_copy_num(&info->static_offset, &thunk.fields[3]);
			break;
		case eThunkVtordisp:
			info->adjust_kind = RZ_MSVC_ADJUST_VTORDISP;
			msvc_info_copy_num(&info->vtordisp_offset, &thunk.fields[2]);
			msvc_info_copy_num(&info->static_offset, &thunk.fields[3]);
			break;
		case eThunkVtordispex:
			info->adjust_kind = RZ_MSVC_ADJUST_VTORDISPEX;
			msvc_info_copy_num(&info->vbptr_offset, &thunk.fields[0]);
			msvc_info_copy_num(&info->vbtable_slot, &thunk.fields[1]);
			msvc_info_copy_num(&info->vtordisp_offset, &thunk.fields[2]);
			msvc_info_copy_num(&info->static_offset, &thunk.fields[3]);
			break;
		case eThunkNone:
		default:
			info->adjust_kind = RZ_MSVC_ADJUST_NONE;
			break;
		}
	} else {
		info->error = msvc_map_error(err != eDemanglerErrOK ? err : thunk.err, thunk.err_domain);
		info->error_offset = thunk.err_offset;
	}

	free(display);
	thunk_ctx_fini(&thunk);
	free_demangler(mangler);
	return info;
}

RZ_MSVC_INFO_EXPORT void rz_msvc_info_free(RzMsvcInfo *info) {
	if (!info) {
		return;
	}
	free(info->display);
	free(info->this_modifier);
	free(info);
}
