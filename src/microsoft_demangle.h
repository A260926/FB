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

///////////////////////////////////////////////////////////////////////////////
// Function-class / this-adjustment (thunk) information.
//
// The adjustment fields are parsed together with the outer function-class
// letter, so one structure records classic adjustor thunks ('G'..'X') and the
// virtual vtordisp ('$0'..'$5') / vtordispex ('$R0'..'$R5') thunks. Nested
// function types are parsed with a NULL context, so they can never overwrite
// the outer symbol's thunk information.
///////////////////////////////////////////////////////////////////////////////

typedef enum EThunkKind {
	eThunkNone = 0,
	eThunkStatic,
	eThunkVtordisp,
	eThunkVtordispex,
} EThunkKind;

/// What kind of strict violation an adjustment parse recorded.
typedef enum EThunkErrDomain {
	eThunkErrSyntax = 0,
	eThunkErrNumber,
	eThunkErrTrailing,
} EThunkErrDomain;

typedef struct SThunkField {
	bool present; ///< the field exists in the symbol (a real zero stays present)
	bool negative; ///< explicit '?' minus sign
	ut32 raw; ///< unsigned bit pattern, reinterpreted as two's complement
	size_t start; ///< half-open byte range of the field text in the input
	size_t end;
} SThunkField;

typedef struct SThunkCtx {
	const char *origin; ///< start of the full mangled symbol, for offset math
	bool active; ///< false while a nested function type is being parsed
	bool strict; ///< true when trailing garbage must be rejected
	EThunkKind kind;
	int access; ///< -1 unknown, else 0 private / 1 protected / 2 public
	bool far;
	bool virt;
	bool is_static;
	char *this_modifier; ///< owned this-pointer qualifier text, NULL when absent
	SThunkField fields[4];
	EDemanglerErr err; ///< first error recorded while parsing
	EThunkErrDomain err_domain; ///< syntax / number / trailing
	size_t err_offset; ///< offset (from origin) where the error starts
} SThunkCtx;

void thunk_ctx_init(SThunkCtx *ctx, const char *origin, bool strict);
void thunk_ctx_fini(SThunkCtx *ctx);
int32_t thunk_field_value(const SThunkField *f);

///////////////////////////////////////////////////////////////////////////////
/// \brief Demangle a MSVC symbol while optionally recording thunk metadata.
///        With a NULL context this behaves exactly like microsoft_demangle().
/// \param demangler Demangler object (symbol already initialized)
/// \param demangled_name Receives the demangled text (free by user)
/// \param thunk Active/strict context to fill, or NULL
///////////////////////////////////////////////////////////////////////////////
EDemanglerErr microsoft_demangle_ex(SDemangler *demangler, char **demangled_name, SThunkCtx *thunk);

#endif // MICROSOFT_DEMANGLE_H
