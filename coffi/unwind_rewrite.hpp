/*
 * Defensive offline instrumentation helpers for AMD64 PE32+ images.
 *
 * This module plans a migration of the exception-handling tables (.pdata /
 * .xdata) after a caller-supplied code layout change.  It reads file metadata
 * only; it never executes the image, restores a process snapshot, or moves
 * code on the caller's behalf.
 */

#ifndef COFFI_UNWIND_REWRITE_HPP
#define COFFI_UNWIND_REWRITE_HPP

#include <cstddef>
#include <cstdint>
#include <vector>

#include <coffi/coffi.hpp>

namespace COFFI {

//! One original RUNTIME_FUNCTION tuple (three little-endian uint32 fields).
struct RuntimeFunction
{
    uint32_t begin;
    uint32_t end;
    uint32_t unwind;
};

//! Maps an offset inside the old prolog to its offset inside the new prolog.
struct PrologBoundary
{
    uint32_t old_offset;
    uint32_t new_offset;
};

//! New interval and prolog layout for one logical function.
struct FunctionLayout
{
    RuntimeFunction              original;
    uint32_t                     begin;
    uint32_t                     end;
    std::vector<PrologBoundary>  prolog;
};

//! Source relation between an original tuple and one output tuple.
struct RewriteBinding
{
    RuntimeFunction original;
    RuntimeFunction output;
    size_t          directory_index; // SIZE_MAX for a chain-only tuple
    uint32_t        xdata_offset;    // relative to the requested target xdata RVA
};

//! Complete migration plan.  Independent of the image and layouts it came from.
struct RewritePlan
{
    std::vector<uint8_t>         pdata;
    std::vector<uint8_t>         xdata;
    std::vector<RewriteBinding>  bindings;
};

/*! Plan the exception-table rewrite described by @p layouts.
 *
 * @param[in] image       Loaded AMD64 PE32+ image (read only).
 * @param[in] layouts     One layout per unique reachable original tuple.
 * @param[in] xdata_rva   Target RVA of the new xdata block (4-byte aligned).
 *
 * @return A plan whose bindings remain valid after the image and layouts are
 *         destroyed.  On failure an exception derived from std::exception is
 *         thrown and no partial plan is returned.
 */
RewritePlan plan_unwind_rewrite(const coffi&                       image,
                                const std::vector<FunctionLayout>& layouts,
                                uint32_t                           xdata_rva);

} // namespace COFFI

#endif // COFFI_UNWIND_REWRITE_HPP
