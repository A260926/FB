// SPDX-FileCopyrightText: 2026 RizinOrg <info@rizin.re>
// SPDX-License-Identifier: LGPL-3.0-only

#ifndef RZ_MSVC_INFO_H
#define RZ_MSVC_INFO_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include "rz_libdemangle.h" /* RzDemangleOpts, DEM_LIB_EXPORT */

#ifdef __cplusplus
extern "C" {
#endif

/*!
 * \file rz_msvc_info.h
 * \brief Machine-readable MSVC (Windows C++ name mangling) demangling result.
 *
 * The classic entry point \ref libdemangle_handler_msvc() only returns a
 * rendered display string.  This header adds \ref libdemangle_msvc_info(),
 * which runs the same production MSVC parsing chain and additionally returns
 * the structured information needed by call-relationship analysis:
 *
 *  - the independently owned, fully rendered \c display text;
 *  - whether the symbol is a this-adjustment thunk (\c is_thunk);
 *  - the access level and near/far character of the function;
 *  - the decoded \c this pointer qualifier;
 *  - the adjustment kind (none / static adjustor / vtordisp / vtordispex);
 *  - every adjustment number as a signed 32-bit value together with its
 *    half-open byte range \c [begin,end) inside the original mangled input.
 *
 * Adjustment encoding (MSVC):
 * \code
 *   <static adjustor>  <A-X thunk letter><number>@
 *                      e.g. ?f@C@@WBA@EAAHXZ      -> adjustor{16}
 *
 *   <vtordisp>         $<0..5><vtordisp><static-offset>
 *                      e.g. ??_EDerived@@$4PPPPPPPM@A@EAAPEAXI@Z
 *                      selector 4 = public near;
 *                      PPPPPPPM@ = 0xFFFFFFFC = -4 (two's complement);
 *                      A@        = 0
 *                      => vtordisp{-4,0}
 *
 *   <vtordispex>       $R<0..5><vbptr-disp><vbtable-slot><vtordisp><static-offset>
 *                      e.g. ?f@A@simple@@$R477PPPPPPPM@7AEXXZ
 *                      7 = encoded 8 (digit 0..9 means 1..10);
 *                      => vtordispex{8,8,-4,8}
 * \endcode
 *
 * Selector indices \c 0/1, \c 2/3 and \c 4/5 select private, protected and
 * public respectively; odd indices select the far variant (mirroring the
 * A..X function-class letter pairing where every second letter is far).
 *
 * Number tokens keep their exact span in the original input:
 *  - digit form \c '0'..'9' is one byte and encodes value digit+1;
 *  - hex form is a run of \c 'A'..'P' nibbles terminated by \c '@' and the
 *    reported range includes the terminator;
 *  - an optional leading \c '?' negative sign is included in the range.
 *
 * Fields that do not exist for a given symbol are reported with
 * \c present == false (never silently zero).  The result owns all of its
 * strings and may be read after the caller frees the input symbol.  Every
 * successful call returns a fresh object; calls may be interleaved freely.
 *
 * The strict entry point consumes the whole symbol: trailing bytes are an
 * error (\ref RZ_MSVC_INFO_ERR_TRAILING_INPUT).  The legacy
 * \ref libdemangle_handler_msvc() keeps its original lenient behaviour.
 */

/*! \brief Kind of this-adjustment encoded by a symbol. */
typedef enum RzMsvcAdjustKind {
	RZ_MSVC_ADJUST_NONE = 0, /*!< Ordinary function/variable; no adjustment. */
	RZ_MSVC_ADJUST_STATIC,   /*!< Static adjustor: W/X (G/H, O/P) letter + offset. */
	RZ_MSVC_ADJUST_VTORDISP, /*!< Virtual vtordisp thunk: $0..$5 with two numbers. */
	RZ_MSVC_ADJUST_VTORDISPEX /*!< Extended vtordisp thunk: $R0..$R5 with four numbers. */
} RzMsvcAdjustKind;

/*! \brief Member access level decoded from the function class / $ selector. */
typedef enum RzMsvcAccess {
	RZ_MSVC_ACCESS_UNKNOWN = 0, /*!< Global function (Y/Z) or undetermined. */
	RZ_MSVC_ACCESS_PRIVATE,     /*!< private */
	RZ_MSVC_ACCESS_PROTECTED,   /*!< protected */
	RZ_MSVC_ACCESS_PUBLIC      /*!< public */
} RzMsvcAccess;

/*! \brief Error category for a strict \ref libdemangle_msvc_info() call. */
typedef enum RzMsvcInfoError {
	RZ_MSVC_INFO_OK = 0,             /*!< Parsed and consumed the whole symbol. */
	RZ_MSVC_INFO_ERR_INVALID_SYMBOL, /*!< NULL / empty input (currently only NULL). */
	RZ_MSVC_INFO_ERR_UNSUPPORTED,     /*!< Not an MSVC (? / .?) mangled symbol. */
	RZ_MSVC_INFO_ERR_MALFORMED,       /*!< Bad selector, bad field start, incomplete fields. */
	RZ_MSVC_INFO_ERR_NUMBER_RANGE,    /*!< More than 8 hex nibbles or value outside int32. */
	RZ_MSVC_INFO_ERR_NUMBER_TERMINATOR, /*!< Hex number run not terminated by '@'. */
	RZ_MSVC_INFO_ERR_TRAILING_INPUT,  /*!< Bytes remain after the complete symbol. */
	RZ_MSVC_INFO_ERR_ALLOC            /*!< Out of memory. */
} RzMsvcInfoError;

/*!
 * \brief One decoded adjustment number.
 *
 * \c value is always the signed 32-bit interpretation.  For a hex bit pattern
 * without a leading \c '?' the raw 32 bits are reinterpreted as two's
 * complement (so \c PPPPPPPM@ is \c -4, not 4294967292).
 *
 * \c begin/\c end are a half-open byte interval in the original symbol passed
 * to \ref libdemangle_msvc_info().  \c present is false when the field does
 * not exist for the adjustment kind of the symbol.
 */
typedef struct RzMsvcNumber {
	int32_t value;  /*!< Signed 32-bit decoded value (valid when present). */
	bool present;   /*!< Whether this field was encoded. */
	size_t begin;   /*!< Start offset (inclusive) in the original input. */
	size_t end;     /*!< End offset (exclusive) in the original input. */
} RzMsvcNumber;

/*! \brief Decoded \c this pointer qualifier of a member function. */
typedef struct RzMsvcThisModifier {
	bool present;     /*!< Symbol is a member function with an implicit this. */
	bool is_const;    /*!< this is const (storage codes B/J). */
	bool is_volatile; /*!< this is volatile (C/G/K). */
	bool ptr64;       /*!< __ptr64 marker / E pointer modifier. */
	bool unaligned;   /*!< __unaligned (F modifier). */
	bool restrict_;   /*!< __restrict (I modifier). */
	bool lvalue_ref;  /*!< this is an lvalue reference (G). */
	bool rvalue_ref;  /*!< this is an rvalue reference (H). */
	char *text;       /*!< Owned rendered qualifier, e.g. "const __ptr64"; may be NULL. */
} RzMsvcThisModifier;

/*!
 * \brief Full machine-readable MSVC demangling result.
 *
 * All pointer members are owned by the object and released by
 * \ref libdemangle_msvc_info_free().  On error \c error is not
 * \ref RZ_MSVC_INFO_OK, \c display is NULL and \c error_offset gives the
 * byte offset in the original input where the rejection was detected
 * (0 when no precise offset is available).
 */
typedef struct RzMsvcInfo {
	char *display;               /*!< Owned demangled text; NULL on error. */
	RzMsvcInfoError error;       /*!< Error category; RZ_MSVC_INFO_OK on success. */
	size_t error_offset;         /*!< Offset in the original input for \c error. */

	bool is_thunk;               /*!< True for static/vtordisp/vtordispex thunks. */
	RzMsvcAdjustKind adjust_kind; /*!< Adjustment kind; RZ_MSVC_ADJUST_NONE for plain funcs. */
	RzMsvcAccess access;         /*!< Access level from class letter or $ selector. */
	bool near;                   /*!< Near variant (even class/selector index). */
	bool far;                    /*!< Far variant (odd class/selector index). */
	int selector;                /*!< $0..$5 index (0..5); -1 for class-letter/static forms. */

	RzMsvcThisModifier this_mod; /*!< Decoded this-pointer qualifier. */

	/* Adjustment numbers, each with value + source range + presence. */
	RzMsvcNumber static_offset;  /*!< STATIC offset; VTORDISP field b; VTORDISPEX field d. */
	RzMsvcNumber vtordisp;       /*!< VTORDISP field a; VTORDISPEX field c. */
	RzMsvcNumber vbptr_offset;   /*!< VTORDISPEX field a (vbptr displacement). */
	RzMsvcNumber vbtable_slot;   /*!< VTORDISPEX field b (vbtable slot displacement). */
	RzMsvcNumber selector_field; /*!< Raw $ selector digit (value = index, range = digit byte). */

	size_t adjust_begin;         /*!< Start of the whole adjustment token ('$') in input. */
	size_t adjust_end;           /*!< End of the whole adjustment token (exclusive). */
} RzMsvcInfo;

/*!
 * \brief Demangle an MSVC symbol and return structured adjustment information.
 *
 * \param symbol NUL-terminated mangled MSVC symbol (must start with '?' or '.?').
 * \param opts   Demangler options (same enumeration as libdemangle_handler_msvc;
 *               the MSVC chain currently ignores option bits).
 * \return A fresh \ref RzMsvcInfo object (always non-NULL for a non-NULL
 *         \p symbol; inspect \c error for parse rejection), or NULL if
 *         \p symbol is NULL or allocation fails.  Release with
 *         \ref libdemangle_msvc_info_free().
 *
 * The call is strictly validated: malformed/over-wide/incomplete adjustment
 * fields and trailing input set \c error and \c error_offset.  The returned
 * object owns \c display and \c this_mod.text, so the input may be freed
 * immediately after the call.
 */
DEM_LIB_EXPORT RzMsvcInfo *libdemangle_msvc_info(const char *symbol, RzDemangleOpts opts);

/*!
 * \brief Release an object returned by \ref libdemangle_msvc_info().
 *
 * Safe to call with NULL.
 */
DEM_LIB_EXPORT void libdemangle_msvc_info_free(RzMsvcInfo *info);

#ifdef __cplusplus
}
#endif

#endif /* RZ_MSVC_INFO_H */
