// SPDX-FileCopyrightText: 2026 RizinOrg <info@rizin.re>
// SPDX-License-Identifier: LGPL-3.0-only

#include "rz_msvc_info.h"
#include "microsoft_demangle.h"

#include <stdlib.h>

/*
 * Structured entry point for the MSVC demangling chain.
 *
 * The actual parsing (name/scope resolution, the function-category stage
 * where $0..$5 / $R0..$R5 adjustment blocks and static adjustor letters are
 * decoded, and the unchanged this-qualifier/calling-convention/return/
 * argument parser) lives in microsoft_demangle.c and is shared with the
 * legacy libdemangle_handler_msvc() entry.  This file only owns the public
 * result object lifecycle.
 */

DEM_LIB_EXPORT RzMsvcInfo *libdemangle_msvc_info(const char *symbol, RzDemangleOpts opts) {
	(void)opts; /* The MSVC chain has no option-dependent behaviour yet. */

	if (!symbol) {
		return NULL;
	}

	RzMsvcInfo *info = (RzMsvcInfo *)calloc(1, sizeof(*info));
	if (!info) {
		return NULL;
	}
	info->error = RZ_MSVC_INFO_OK;
	info->selector = -1;

	char *display = NULL;
	EDemanglerErr err = microsoft_demangle_msvc_info(symbol, info, &display);
	if (err != eDemanglerErrOK) {
		/* The parser already classified adjustment failures into
		 * info->error / info->error_offset; make sure no partial display
		 * is exposed on rejection. */
		free(display);
		display = NULL;
		if (info->error == RZ_MSVC_INFO_OK) {
			info->error = RZ_MSVC_INFO_ERR_MALFORMED;
		}
	}
	info->display = display;
	return info;
}

DEM_LIB_EXPORT void libdemangle_msvc_info_free(RzMsvcInfo *info) {
	if (!info) {
		return;
	}
	free(info->display);
	free(info->this_mod.text);
	free(info);
}
