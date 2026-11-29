// SPDX-FileCopyrightText: 2026 RizinOrg <info@rizin.re>
// SPDX-License-Identifier: LGPL-3.0-only

#ifndef RZ_MSVC_INFO_H
#define RZ_MSVC_INFO_H

#ifdef __cplusplus
extern "C" {
#endif

#include <rz_libdemangle.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#if defined(__GNUC__) && __GNUC__ >= 4
#define RZ_MSVC_INFO_EXPORT __attribute__((visibility("default")))
#elif defined(_MSC_VER)
#define RZ_MSVC_INFO_EXPORT __declspec(dllexport)
#else
#define RZ_MSVC_INFO_EXPORT
#endif

/// Kind of MSVC member-function this-adjustment (thunk) encoded in the symbol.
typedef enum {
	RZ_MSVC_ADJUST_NONE = 0, ///< ordinary function, no thunk
	RZ_MSVC_ADJUST_STATIC, ///< 'G'..'X' adjustor with a single static offset
	RZ_MSVC_ADJUST_VTORDISP, ///< '$0'..'$5' virtual thunk: vtordisp adjustment
	RZ_MSVC_ADJUST_VTORDISPEX, ///< '$R0'..'$R5' extended virtual thunk
} RzMsvcAdjustKind;

/// Member access level encoded by the function-class letter.
typedef enum {
	RZ_MSVC_ACCESS_PRIVATE = 0,
	RZ_MSVC_ACCESS_PROTECTED,
	RZ_MSVC_ACCESS_PUBLIC,
} RzMsvcAccess;

/// Why a strict MSVC info parse failed.
typedef enum {
	RZ_MSVC_INFO_ERR_NONE = 0,
	RZ_MSVC_INFO_ERR_MEMORY, ///< allocation failure
	RZ_MSVC_INFO_ERR_UNSUPPORTED, ///< unsupported mangling (e.g. vcall symbols)
	RZ_MSVC_INFO_ERR_SYNTAX, ///< malformed symbol or adjustment field
	RZ_MSVC_INFO_ERR_NUMBER, ///< malformed / over-wide / unterminated encoded number
	RZ_MSVC_INFO_ERR_TRAILING, ///< unconsumed bytes after the complete symbol
} RzMsvcInfoErr;

/// One signed 32-bit encoded number and its half-open byte range in the
/// original mangled symbol (start <= end, end is exclusive).
typedef struct {
	bool present;
	int32_t value;
	size_t start;
	size_t end;
} RzMsvcNum;

/// Machine-readable result of a strict MSVC mangled-symbol parse.
///
/// Every pointer (display, this_modifier) is owned by the structure and is
/// valid after the input symbol has been freed; release everything with
/// rz_msvc_info_free(). Numbers that do not apply to the adjustment kind keep
/// present == false, so callers never have to guess whether a zero was real.
typedef struct {
	char *display; ///< demangled text in the classic output style
	bool is_thunk; ///< true for static/vtordisp/vtordispex thunks
	RzMsvcAccess access; ///< private / protected / public
	bool is_virtual; ///< virtual member function
	bool is_static; ///< static member function
	bool is_far; ///< odd function-class letter (far)
	char *this_modifier; ///< this-pointer qualifier text, "" when absent
	RzMsvcAdjustKind adjust_kind; ///< adjustment kind, RZ_MSVC_ADJUST_NONE for plain functions
	RzMsvcNum static_offset; ///< static adjustor / vtordisp field b
	RzMsvcNum vtordisp_offset; ///< vtordisp field a (vtordisp / vtordispex)
	RzMsvcNum vbptr_offset; ///< vtordispex field: vbptr displacement
	RzMsvcNum vbtable_slot; ///< vtordispex field: vbtable slot displacement
	RzMsvcInfoErr error; ///< RZ_MSVC_INFO_ERR_NONE on success
	size_t error_offset; ///< byte offset into the input where the error starts
} RzMsvcInfo;

/// Parse a MSVC-mangled symbol into a strictly consumed, machine-readable
/// structure. On success returns a heap object whose display text is produced
/// by the regular demangling chain; on failure the returned object still
/// carries an error category and the input offset of the problem (display may
/// be NULL). The result never references @p symbol, so @p symbol may be freed
/// immediately. Release with rz_msvc_info_free(). Returns NULL only when no
/// result object could be allocated at all.
RZ_MSVC_INFO_EXPORT RzMsvcInfo *libdemangle_msvc_info(const char *symbol, RzDemangleOpts opts);

/// Free an RzMsvcInfo object (and every string it owns). NULL is accepted.
RZ_MSVC_INFO_EXPORT void rz_msvc_info_free(RzMsvcInfo *info);

#ifdef __cplusplus
}
#endif

#endif /* RZ_MSVC_INFO_H */
