/*
 * Copyright 2024 Tadashi G. Takaoka
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#ifndef __LIBASM_MEMORY_OPERAND_H__
#define __LIBASM_MEMORY_OPERAND_H__

#include <stddef.h>
#include <stdint.h>

namespace libasm {

/**
 * Structured description of one integer memory operand produced while
 * disassembling an instruction.
 *
 * A MemoryOperand is a pure value: every field is an integer or an enum,
 * so the owning Insn may keep the objects in a plain array and reset them
 * without any dynamic allocation. Nothing here references the input byte
 * stream, a temporary scanner or the textual output buffer.
 *
 * The effective address is described at one level of memory indirection at
 * most; the modeled memory itself is never read. With B the base register,
 * bd the base displacement, I the scaled index register, od the outer
 * displacement:
 *
 *   - INDIRECT_NONE:      B + bd + I
 *   - INDIRECT_PREINDEX:  Mem32[B + bd + I] + od
 *   - INDIRECT_POSTINDEX: Mem32[B + bd] + I + od
 *
 * Suppressed components (base register, index register, PC) are simply
 * absent from the expression, while the fact that a suppressed PC still
 * addresses program space is kept by the pcSpace field.
 *
 * Field units:
 *   - operandIndex   : zero-based semantic operand position in source
 *                      order (0 = first/source operand).
 *   - elementSize    : size of a single accessed element, in bytes
 *                      (1, 2 or 4). Zero when the instruction encodes no
 *                      element size for the operand. For element counts
 *                      (e.g. MOVEM register lists) consult the
 *                      instruction text; the model records one element
 *                      size, not a count.
 *   - mode           : the decoded addressing mode of the operand.
 *   - base/index     : register identity, or -1 (REG_UNDEF) when absent
 *                      or suppressed.
 *   - indexSize      : 2 for a word-wide index, 4 for a long-word index,
 *                      0 when there is no index.
 *   - indexScale     : 1, 2, 4 or 8; 1 when no scale is encoded.
 *   - baseSuppressed / indexSuppressed: the component is encoded but
 *                      suppressed, so it takes no part in the expression.
 *   - baseDisplacement/outerDisplacement: signed displacement values in
 *                      bytes. Meaningful only while the matching
 *                      has*Displacement flag is set.
 *   - hasBase/OuterDisplacement: false for a null (absent) displacement;
 *                      true for an encoded displacement, including an
 *                      encoded zero. A null displacement and an encoded
 *                      zero may yield the same effective address but stay
 *                      distinguishable here.
 *   - pcRelative     : the base is the program counter (including a
 *                      suppressed PC, see pcSpace()).
 *   - pcSpace        : the operand stems from program space, i.e. the
 *                      base was the PC even though it is suppressed;
 *                      distinct from an operand with no base at all.
 *   - pcBaseAddress  : when pcRelative is true, the address the PC is
 *                      known to hold at the extension word of the
 *                      operand, i.e. the address of the extension word
 *                      (or of the displacement word for plain PC
 *                      displacement). Zero otherwise.
 *   - preDecrement/postIncrement: -(An) / (An)+ addressing.
 *   - indirect       : the indirection level, see above.
 */
struct MemoryOperand {
    /** Memory indirection level encoded by an MC68020 full extension word. */
    enum Indirection : uint8_t {
        /** No memory indirect: B + bd + I. */
        INDIRECT_NONE = 0,
        /** Pre-indexed memory indirect: Mem32[B + bd + I] + od. */
        INDIRECT_PREINDEX = 1,
        /** Post-indexed memory indirect: Mem32[B + bd] + I + od. */
        INDIRECT_POSTINDEX = 2,
    };

    constexpr MemoryOperand()
        : operandIndex(0),
          elementSize(0),
          mode(0),
          base(-1),
          index(-1),
          indexSize(0),
          indexScale(1),
          baseSuppressed(false),
          indexSuppressed(false),
          baseDisplacement(0),
          hasBaseDisplacement(false),
          outerDisplacement(0),
          hasOuterDisplacement(false),
          pcRelative(false),
          pcSpace(false),
          pcBaseAddress(0),
          preDecrement(false),
          postIncrement(false),
          indirect(INDIRECT_NONE) {}

    /** Zero-based semantic operand index, in the instruction's operand order. */
    uint8_t operandIndex;
    /** Accessed element size in bytes (1, 2 or 4). */
    uint8_t elementSize;
    /** Decoded addressing mode (architecture specific AddrMode value). */
    uint8_t mode;

    /** Base register identity, or -1 when absent/suppressed. */
    int8_t base;
    /** Index register identity, or -1 when absent/suppressed. */
    int8_t index;
    /** Index register width in bytes: 2 (word), 4 (long), or 0 (no index). */
    uint8_t indexSize;
    /** Index scale factor: 1, 2, 4 or 8. */
    uint8_t indexScale;

    /** Base register is suppressed (full extension BS=1). */
    bool baseSuppressed;
    /** Index register is suppressed (full extension IS/Sp). */
    bool indexSuppressed;

    /** Signed base displacement in bytes; valid iff hasBaseDisplacement. */
    int32_t baseDisplacement;
    /** Whether a base displacement is encoded (false = null displacement). */
    bool hasBaseDisplacement;

    /** Signed outer displacement in bytes; valid iff hasOuterDisplacement. */
    int32_t outerDisplacement;
    /** Whether an outer displacement is encoded (false = null displacement). */
    bool hasOuterDisplacement;

    /** The base is the program counter (active or suppressed). */
    bool pcRelative;
    /** A suppressed PC still addresses program space. */
    bool pcSpace;
    /** PC value at the operand's extension/displacement word, when pcRelative. */
    uint32_t pcBaseAddress;

    /** Predecrement addressing: -(An). */
    bool preDecrement;
    /** Postincrement addressing: (An)+. */
    bool postIncrement;

    /** Memory indirection level. */
    Indirection indirect;
};

}  // namespace libasm

#endif  // __LIBASM_MEMORY_OPERAND_H__

// Local Variables:
// mode: c++
// c-basic-offset: 4
// tab-width: 4
// End:
// vim: set ft=cpp et ts=4 sw=4:
