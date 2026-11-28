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

// Standalone C++14 example for the structured integer memory operand model
// of the MC68020 disassembler. Build with the library sources on the include
// path, for example:
//
//   c++ -std=c++14 -I. -Isrc examples/mc68000/memory_operand_example.cpp \
//       $(ls src/*.cpp) -o memory_operand_example
//
// The program only decodes synthetic bytes: it never reads target memory or
// registers and never evaluates or executes the analyzed instruction.

#include <cstdio>
#include <cstring>

#include "array_memory.h"
#include "dis_mc68000.h"
#include "memory_operand.h"
#include "reg_mc68000.h"

using namespace libasm;
using namespace libasm::mc68000;

namespace {

const char *indirectionName(MemoryOperand::Indirection level) {
    switch (level) {
    case MemoryOperand::INDIRECT_PREINDEX:
        return "pre-indexed  Mem32[B+bd+I]+od";
    case MemoryOperand::INDIRECT_POSTINDEX:
        return "post-indexed Mem32[B+bd]+I+od";
    default:
        return "none         B+bd+I";
    }
}

void printOperand(const MemoryOperand &m) {
    std::printf("  operand #%u, element size %u byte(s), mode %u\n",
            m.operandIndex, m.elementSize, m.mode);
    std::printf("    base reg=%d suppressed=%d, index reg=%d suppressed=%d "
                "width=%u scale=%u\n",
            m.base, m.baseSuppressed, m.index, m.indexSuppressed, m.indexSize, m.indexScale);
    if (m.hasBaseDisplacement)
        std::printf("    base displacement=%ld (encoded)\n",
                static_cast<long>(m.baseDisplacement));
    else
        std::printf("    base displacement=null (not encoded)\n");
    if (m.hasOuterDisplacement)
        std::printf("    outer displacement=%ld (encoded)\n",
                static_cast<long>(m.outerDisplacement));
    else
        std::printf("    outer displacement=null (not encoded)\n");
    std::printf("    pcRelative=%d pcSpace=%d pcBase=0x%08lX predec=%d postinc=%d\n",
            m.pcRelative, m.pcSpace, static_cast<unsigned long>(m.pcBaseAddress),
            m.preDecrement, m.postIncrement);
    std::printf("    indirection: %s\n", indirectionName(m.indirect));
}

void decodeAndShow(DisMc68000 &dis, const uint8_t *bytes, size_t length) {
    const uint32_t origin = 0x1000;
    const ArrayMemory memory(origin, bytes, length, ENDIAN_BIG);
    auto cursor = memory.iterator();
    Insn insn(cursor.address());
    char operands[128] = {0};

    const auto error = dis.decode(cursor, insn, operands, sizeof(operands));
    std::printf("%s %s (error=%d, %u memory operand(s))\n", insn.name(), operands, error,
            insn.memoryOperandCount());
    for (uint8_t i = 0; i < insn.memoryOperandCount(); ++i)
        printOperand(insn.memoryOperands()[i]);
    std::printf("\n");
}

}  // namespace

int main() {
    DisMc68000 dis;
    Disassembler &decoder = dis;
    if (!decoder.setCpu("68020"))
        return 1;

    // MOVE.L ([18,A0,D1.L*2],$0034),D0: pre-indexed full extension.
    static const uint8_t preindexed[] = {
            0x20, 0x30, 0x1B, 0x22, 0x00, 0x12, 0x00, 0x34};
    // MOVE.L (A1),(A0): two plain memory operands.
    static const uint8_t mem_to_mem[] = {0x20, 0x91};
    // MOVE.L D0,D1: register direct, no memory operands.
    static const uint8_t reg_only[] = {0x22, 0x00};

    decodeAndShow(dis, preindexed, sizeof(preindexed));
    decodeAndShow(dis, mem_to_mem, sizeof(mem_to_mem));
    decodeAndShow(dis, reg_only, sizeof(reg_only));
    return 0;
}

// Local Variables:
// mode: c++
// c-basic-offset: 4
// tab-width: 4
// End:
// vim: set ft=cpp et ts=4 sw=4:
