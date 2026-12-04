// SPDX-FileCopyrightText: 2015 inisider <inisider@gmail.com>
// SPDX-License-Identifier: LGPL-3.0-only

#ifndef MICROSOFT_DEMANGLE_H
#define MICROSOFT_DEMANGLE_H

#include "demangler_util.h"
#include "demangler_types.h"

///////////////////////////////////////////////////////////////////////////////
/// \brief Do demangle for microsoft mangling scheme. Demangled name need to be
///			free by user
/// \param demangler 'this' object of demangler
/// \param demangled_name Demangled name of symbol of demangler object
/// \return Returns OK if initialization has been finish with success, else one
///			of next errors: eDemanglerErrUnsupportedMangling, ...
///////////////////////////////////////////////////////////////////////////////
EDemanglerErr microsoft_demangle(SDemangler *demangler, char **demangled_name);

/*
 * Strict entry used by libdemangle_msvc_info(): runs the same production
 * parsing chain as microsoft_demangle() and additionally records the decoded
 * this-adjustment fields into \p info (may be NULL for string-only callers).
 * On success *demangled_name is a malloc'd display string (caller frees).
 * Adjustment-specific failures fill info->error / info->error_offset.
 * The caller owns \p info and all strings it contains.
 */
struct RzMsvcInfo;
EDemanglerErr microsoft_demangle_msvc_info(const char *symbol, struct RzMsvcInfo *info, char **demangled_name);

#endif // MICROSOFT_DEMANGLE_H
