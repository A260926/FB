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

// Regression tests for the structured integer memory operand model of the
// MC68000/MC68020 disassembler. Every functional assertion goes through
// TASK_CHECK; the driver in task_support/driver.c groups the cases below
// into structure, placement and lifetime groups.

#include <stdint.h>
#include <string.h>

#include "task_support/check.h"

#include "array_memory.h"
#include "dis_mc68000.h"
#include "entry_mc68000.h"
#include "reg_mc68000.h"

using namespace libasm;
using namespace libasm::mc68000;

namespace {

DisMc68000 makeDecoder() {
    DisMc68000 dis;
    Disassembler &base = dis;
    base.setCpu("68020");
    return dis;
}

Error decodeBytes(DisMc68000 &dis, Insn &insn, char *operands, size_t size, uint32_t origin,
        const uint8_t *bytes, size_t length) {
    const ArrayMemory memory(origin, bytes, length, ENDIAN_BIG);
    auto cursor = memory.iterator();
    return dis.decode(cursor, insn, operands, size);
}

// Decode the given big-endian instruction words at 0x1000. As the
// disassembler driver does, the Insn is reset (length cleared) first;
// decode() itself never assumes a zero length.
#define DECODE(dis, insn, opr, ...)                                                             \
    do {                                                                                         \
        static const uint8_t words[] = {__VA_ARGS__};                                            \
        insn.reset(ORIGIN);                                                                      \
        decodeBytes(dis, insn, opr, sizeof(opr), ORIGIN, words, sizeof(words));                  \
    } while (0)

constexpr uint32_t ORIGIN = 0x1000;
constexpr int8_t NO_REG = -1;

const MemoryOperand &onlyOperand(const Insn &insn) {
    return insn.memoryOperands()[0];
}

// ---------------------------------------------------------------------------
// structure group: fields of the model across every addressing shape.
// ---------------------------------------------------------------------------

int structure_simple_indirect() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    // MOVE.L (A2),D7
    DECODE(dis, insn, opr, 0x2E, 0x12);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strstr(opr, "(A2)") != nullptr);
    TASK_CHECK(insn.memoryOperandCount() == 1);
    const auto &m = onlyOperand(insn);
    TASK_CHECK(m.operandIndex == 0);
    TASK_CHECK(m.elementSize == 4);
    TASK_CHECK(m.mode == M_AIND);
    TASK_CHECK(m.base == REG_A2);
    TASK_CHECK(m.index == NO_REG);
    TASK_CHECK(m.indexSize == 0);
    TASK_CHECK(m.indexScale == 1);
    TASK_CHECK(!m.baseSuppressed && !m.indexSuppressed);
    TASK_CHECK(!m.hasBaseDisplacement && !m.hasOuterDisplacement);
    TASK_CHECK(!m.pcRelative && !m.pcSpace);
    TASK_CHECK(!m.preDecrement && !m.postIncrement);
    TASK_CHECK(m.indirect == MemoryOperand::INDIRECT_NONE);
    return 0;
}

int structure_predec_postinc_and_size() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    // MOVE.W (A0),D0: element size is one word (2 bytes).
    DECODE(dis, insn, opr, 0x30, 0x10);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(insn.memoryOperandCount() == 1);
    TASK_CHECK(onlyOperand(insn).elementSize == 2);

    // MOVE.L D1,-(A7): the memory operand is the destination.
    DECODE(dis, insn, opr, 0x2F, 0x01);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strstr(opr, "-(A7)") != nullptr);
    TASK_CHECK(insn.memoryOperandCount() == 1);
    const auto &pre = onlyOperand(insn);
    TASK_CHECK(pre.operandIndex == 1);
    TASK_CHECK(pre.base == REG_A7 && pre.preDecrement && !pre.postIncrement);

    // MOVE.L (A7)+,D1: the memory operand is the source.
    DECODE(dis, insn, opr, 0x22, 0x1F);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strstr(opr, "(A7)+") != nullptr);
    const auto &post = onlyOperand(insn);
    TASK_CHECK(insn.memoryOperandCount() == 1);
    TASK_CHECK(post.operandIndex == 0);
    TASK_CHECK(post.base == REG_A7 && post.postIncrement && !post.preDecrement);
    return 0;
}

int structure_displacement_and_pc() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    // MOVE.L ($1234,A6),D2
    DECODE(dis, insn, opr, 0x24, 0x2E, 0x12, 0x34);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(insn.memoryOperandCount() == 1);
    const auto &d = onlyOperand(insn);
    TASK_CHECK(d.mode == M_DISP && d.base == REG_A6);
    TASK_CHECK(d.hasBaseDisplacement && d.baseDisplacement == 0x1234);
    TASK_CHECK(!d.pcRelative);

    // MOVE.L (*+$1236,PC),D2: displacement word 0x1234 sits at 0x1002.
    DECODE(dis, insn, opr, 0x24, 0x3A, 0x12, 0x34);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(insn.memoryOperandCount() == 1);
    const auto &p = onlyOperand(insn);
    TASK_CHECK(p.mode == M_PCDSP && p.base == REG_PC);
    TASK_CHECK(p.pcRelative && !p.pcSpace);
    TASK_CHECK(p.pcBaseAddress == ORIGIN + 2);
    TASK_CHECK(p.hasBaseDisplacement && p.baseDisplacement == 0x1234);
    return 0;
}

int structure_absolute_short_and_long() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    // MOVE.L ($00001234).W,D2: positive short address, sign extended.
    DECODE(dis, insn, opr, 0x24, 0x38, 0x12, 0x34);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(onlyOperand(insn).mode == M_AWORD);
    TASK_CHECK(onlyOperand(insn).base == NO_REG);
    TASK_CHECK(onlyOperand(insn).hasBaseDisplacement);
    TASK_CHECK(onlyOperand(insn).baseDisplacement == 0x00001234);

    // MOVE.L ($FFFFFEDC).W,D2: sign extended to the 32-bit value.
    DECODE(dis, insn, opr, 0x24, 0x38, 0xFE, 0xDC);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(onlyOperand(insn).baseDisplacement == static_cast<int32_t>(0xFFFFFEDC));

    // MOVE.L ($12345678).L,D2: long address keeps its encoded value.
    DECODE(dis, insn, opr, 0x24, 0x39, 0x12, 0x34, 0x56, 0x78);
    TASK_CHECK(insn.getError() == OK);
    const auto &l = onlyOperand(insn);
    TASK_CHECK(l.mode == M_ALONG && l.base == NO_REG);
    TASK_CHECK(l.hasBaseDisplacement && l.baseDisplacement == 0x12345678);
    return 0;
}

int structure_brief_extension() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    // MOVE.L ($34,A7,D1.W),D2
    DECODE(dis, insn, opr, 0x24, 0x37, 0x10, 0x34);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strstr(opr, "A7") != nullptr && strstr(opr, "D1.W") != nullptr);
    const auto &w = onlyOperand(insn);
    TASK_CHECK(w.mode == M_INDX && w.base == REG_A7 && w.index == REG_D1);
    TASK_CHECK(w.indexSize == 2 && w.indexScale == 1);
    TASK_CHECK(w.hasBaseDisplacement && w.baseDisplacement == 0x34);
    TASK_CHECK(!w.hasOuterDisplacement && w.indirect == MemoryOperand::INDIRECT_NONE);

    // Same shape with a word index and *2 scale: extension 0x1234.
    DECODE(dis, insn, opr, 0x24, 0x37, 0x12, 0x34);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strstr(opr, "D1.W*2") != nullptr);
    const auto &s = onlyOperand(insn);
    TASK_CHECK(s.index == REG_D1 && s.indexSize == 2 && s.indexScale == 2);

    // Brief PC extension: PC base is the extension word at 0x1002.
    DECODE(dis, insn, opr, 0x24, 0x3B, 0x10, 0x34);
    TASK_CHECK(insn.getError() == OK);
    const auto &pc = onlyOperand(insn);
    TASK_CHECK(pc.mode == M_PCIDX && pc.base == REG_PC && pc.pcRelative);
    TASK_CHECK(pc.pcBaseAddress == ORIGIN + 2);
    TASK_CHECK(pc.baseDisplacement == 0x34 && pc.index == REG_D1);
    return 0;
}

int structure_full_preindex() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    // MOVE.L ([18,A0,D1.L*2],$0034),D0
    DECODE(dis, insn, opr, 0x20, 0x30, 0x1B, 0x22, 0x00, 0x12, 0x00, 0x34);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strstr(opr, "[") != nullptr && strstr(opr, "D1.L*2") != nullptr);
    TASK_CHECK(strstr(opr, "$0034") != nullptr);
    const auto &m = onlyOperand(insn);
    TASK_CHECK(m.indirect == MemoryOperand::INDIRECT_PREINDEX);
    TASK_CHECK(m.base == REG_A0 && !m.baseSuppressed);
    TASK_CHECK(m.index == REG_D1 && m.indexSize == 4 && m.indexScale == 2);
    TASK_CHECK(!m.indexSuppressed);
    TASK_CHECK(m.hasBaseDisplacement && m.baseDisplacement == 0x12);
    TASK_CHECK(m.hasOuterDisplacement && m.outerDisplacement == 0x34);

    // Same addressing with a null outer displacement (extension ends in 0).
    DECODE(dis, insn, opr, 0x20, 0x30, 0x1B, 0x21, 0x00, 0x12);
    TASK_CHECK(insn.getError() == OK);
    const auto &n = onlyOperand(insn);
    TASK_CHECK(n.indirect == MemoryOperand::INDIRECT_PREINDEX);
    TASK_CHECK(n.hasBaseDisplacement && n.baseDisplacement == 0x12);
    TASK_CHECK(!n.hasOuterDisplacement && n.outerDisplacement == 0);
    return 0;
}

int structure_full_postindex() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    // MOVE.L ([A7],D1.W),D2: post-indexed, null base and outer displacement.
    DECODE(dis, insn, opr, 0x24, 0x37, 0x11, 0x15);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strstr(opr, "[A7]") != nullptr && strstr(opr, "D1.W") != nullptr);
    const auto &m = onlyOperand(insn);
    TASK_CHECK(m.indirect == MemoryOperand::INDIRECT_POSTINDEX);
    TASK_CHECK(m.base == REG_A7 && m.index == REG_D1 && m.indexSize == 2);
    TASK_CHECK(!m.hasBaseDisplacement && m.baseDisplacement == 0);
    TASK_CHECK(!m.hasOuterDisplacement);
    return 0;
}

int structure_suppression_and_pc_space() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    // MOVE.L ($12345678,D1.W),D2: base suppressed, ordinary (non-PC) space.
    DECODE(dis, insn, opr, 0x24, 0x30, 0x11, 0xB0, 0x12, 0x34, 0x56, 0x78);
    TASK_CHECK(insn.getError() == OK);
    const auto &s = onlyOperand(insn);
    TASK_CHECK(s.baseSuppressed && s.base == NO_REG);
    TASK_CHECK(!s.pcRelative && !s.pcSpace);
    TASK_CHECK(s.index == REG_D1 && s.indexSize == 2 && !s.indexSuppressed);
    TASK_CHECK(s.hasBaseDisplacement && s.baseDisplacement == 0x12345678);

    // The same extension on a PC base renders ZPC: suppressed PC still
    // records that the operand stems from program space.
    DECODE(dis, insn, opr, 0x24, 0x3B, 0x11, 0xB0, 0x12, 0x34, 0x56, 0x78);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strstr(opr, "ZPC") != nullptr);
    const auto &z = onlyOperand(insn);
    TASK_CHECK(z.baseSuppressed && z.base == NO_REG);
    TASK_CHECK(z.pcRelative && z.pcSpace);
    TASK_CHECK(z.pcBaseAddress == ORIGIN + 2);
    TASK_CHECK(z.baseDisplacement == 0x12345678);
    return 0;
}

int structure_explicit_type_without_ea_field() {
    // MOVE16 is a 68040 instruction whose absolute-long operand has no
    // effective-address field of its own (OP___); the explicit table type
    // must still make it a structured memory operand.
    DisMc68000 dis;
    Disassembler &base = dis;
    TASK_CHECK(base.setCpu("68040"));
    Insn insn(ORIGIN);
    char opr[128] = {0};
    // MOVE16 (A1),($12345678).L
    DECODE(dis, insn, opr, 0xF6, 0x11, 0x12, 0x34, 0x56, 0x78);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strcmp(insn.name(), "MOVE16") == 0);
    TASK_CHECK(strstr(opr, "($12345678).L") != nullptr);
    TASK_CHECK(insn.memoryOperandCount() == 2);
    TASK_CHECK(insn.memoryOperands()[0].operandIndex == 0);
    TASK_CHECK(insn.memoryOperands()[0].base == REG_A1);
    const auto &abs = insn.memoryOperands()[1];
    TASK_CHECK(abs.operandIndex == 1);
    TASK_CHECK(abs.mode == M_ALONG && abs.base == NO_REG);
    TASK_CHECK(abs.hasBaseDisplacement && abs.baseDisplacement == 0x12345678);
    return 0;
}

int structure_null_vs_encoded_zero_displacement() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    // Post-indexed with a null base displacement (bd size = null).
    DECODE(dis, insn, opr, 0x24, 0x37, 0x11, 0x15);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(!onlyOperand(insn).hasBaseDisplacement);
    TASK_CHECK(onlyOperand(insn).baseDisplacement == 0);

    // Post-indexed with an encoded 16-bit base displacement of zero. The
    // address meaning is identical but the encoding distinction survives.
    DECODE(dis, insn, opr, 0x24, 0x37, 0x11, 0x25, 0x00, 0x00);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(onlyOperand(insn).hasBaseDisplacement);
    TASK_CHECK(onlyOperand(insn).baseDisplacement == 0);
    return 0;
}

// ---------------------------------------------------------------------------
// placement group: operand order, PC anchor position, MOVEM, paired text.
// ---------------------------------------------------------------------------

int placement_move_two_memory_operands() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    // MOVE.L (A1),(A0): both operands reference memory. The source ea is
    // encoded in the low mode/register field and printed first.
    DECODE(dis, insn, opr, 0x20, 0x91);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strstr(opr, "(A1)") != nullptr && strstr(opr, "(A0)") != nullptr);
    TASK_CHECK(insn.memoryOperandCount() == 2);
    TASK_CHECK(insn.memoryOperands()[0].operandIndex == 0);
    TASK_CHECK(insn.memoryOperands()[0].base == REG_A1);
    TASK_CHECK(insn.memoryOperands()[1].operandIndex == 1);
    TASK_CHECK(insn.memoryOperands()[1].base == REG_A0);
    return 0;
}

int placement_pc_base_is_extension_word() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    // Full PC extension with a 32-bit base displacement: the extension word
    // is at 0x1002 and the long displacement occupies 0x1004..0x1007, so the
    // PC anchor must not be derived from the instruction end.
    DECODE(dis, insn, opr, 0x24, 0x3B, 0x11, 0x30, 0x12, 0x34, 0x56, 0x78);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(insn.length() == 8);
    const auto &m = onlyOperand(insn);
    TASK_CHECK(m.pcRelative && m.pcBaseAddress == ORIGIN + 2);
    TASK_CHECK(m.baseDisplacement == 0x12345678);
    TASK_CHECK(m.base == REG_PC && !m.baseSuppressed);
    TASK_CHECK(m.index == REG_D1 && m.indexSize == 2);
    return 0;
}

int placement_movem_mask_before_extension() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    // MOVEM.L D0-A7,-(SP): mask word precedes the effective-address bytes;
    // the memory operand is still the second semantic operand.
    DECODE(dis, insn, opr, 0x48, 0xE7, 0xFF, 0xFF);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strstr(opr, "D0-A7") != nullptr && strstr(opr, "-(A7)") != nullptr);
    TASK_CHECK(insn.memoryOperandCount() == 1);
    const auto &push = onlyOperand(insn);
    TASK_CHECK(push.operandIndex == 1);
    TASK_CHECK(push.base == REG_A7 && push.preDecrement);
    TASK_CHECK(push.elementSize == 4);

    // MOVEM.L (SP)+,D0/A7: the memory operand is the first semantic operand.
    DECODE(dis, insn, opr, 0x4C, 0xDF, 0x80, 0x01);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strstr(opr, "(A7)+") != nullptr);
    TASK_CHECK(insn.memoryOperandCount() == 1);
    const auto &pull = onlyOperand(insn);
    TASK_CHECK(pull.operandIndex == 0);
    TASK_CHECK(pull.base == REG_A7 && pull.postIncrement);
    return 0;
}

int placement_text_and_model_agree() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    // No brackets in the text must match INDIRECT_NONE in the model.
    DECODE(dis, insn, opr, 0x24, 0x37, 0x10, 0x34);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strstr(opr, "[") == nullptr);
    TASK_CHECK(onlyOperand(insn).indirect == MemoryOperand::INDIRECT_NONE);

    // Bracketed text on both pre- and post-indexed full extensions.
    DECODE(dis, insn, opr, 0x20, 0x30, 0x1B, 0x22, 0x00, 0x12, 0x00, 0x34);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strstr(opr, "[") != nullptr && strstr(opr, "]") != nullptr);
    TASK_CHECK(onlyOperand(insn).indirect == MemoryOperand::INDIRECT_PREINDEX);

    DECODE(dis, insn, opr, 0x24, 0x37, 0x11, 0x15);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strstr(opr, "[") != nullptr && strstr(opr, "]") != nullptr);
    TASK_CHECK(onlyOperand(insn).indirect == MemoryOperand::INDIRECT_POSTINDEX);
    return 0;
}

// ---------------------------------------------------------------------------
// lifetime group: clearing boundaries, buffer reuse, opaque state survival.
// ---------------------------------------------------------------------------

int lifetime_register_and_immediate_have_no_entries() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    // MOVE.L D0,D1: register direct only.
    DECODE(dis, insn, opr, 0x22, 0x00);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(insn.memoryOperandCount() == 0);
    TASK_CHECK(insn.memoryOperands() != nullptr);

    // MOVE.L #$12345678,D0: immediate only.
    DECODE(dis, insn, opr, 0x20, 0x3C, 0x12, 0x34, 0x56, 0x78);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(insn.memoryOperandCount() == 0);
    return 0;
}

int lifetime_cleared_on_next_decode() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    DECODE(dis, insn, opr, 0x20, 0x30, 0x1B, 0x22, 0x00, 0x12, 0x00, 0x34);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(insn.memoryOperandCount() == 1);

    // A register-only decode on the same Insn empties the prior result.
    DECODE(dis, insn, opr, 0x22, 0x00);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(insn.memoryOperandCount() == 0);
    return 0;
}

int lifetime_cleared_on_reset() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    DECODE(dis, insn, opr, 0x2E, 0x12);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(insn.memoryOperandCount() == 1);

    insn.reset(ORIGIN);
    TASK_CHECK(insn.memoryOperandCount() == 0);
    TASK_CHECK(insn.memoryOperands() != nullptr);
    return 0;
}

int lifetime_cleared_after_truncation() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    // MOVE.L ($1234,A6),D2 with the displacement word missing.
    static const uint8_t truncated[] = {0x24, 0x2E};
    const auto error = decodeBytes(dis, insn, opr, sizeof(opr), ORIGIN, truncated,
            sizeof(truncated));
    TASK_CHECK(error == NO_MEMORY);
    TASK_CHECK(insn.getError() == NO_MEMORY);
    // Error diagnostics, read bytes and length remain available...
    TASK_CHECK(insn.length() == 2);
    TASK_CHECK(insn.bytes()[0] == 0x24 && insn.bytes()[1] == 0x2E);
    // ...but the partial model is discarded.
    TASK_CHECK(insn.memoryOperandCount() == 0);

    // The same Insn decodes the next, complete instruction normally.
    DECODE(dis, insn, opr, 0x2E, 0x12);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(insn.memoryOperandCount() == 1);
    TASK_CHECK(onlyOperand(insn).base == REG_A2);
    return 0;
}

int lifetime_buffer_reuse() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    DECODE(dis, insn, opr, 0x20, 0x30, 0x1B, 0x22, 0x00, 0x12, 0x00, 0x34);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strstr(opr, "D1.L*2") != nullptr);
    TASK_CHECK(insn.memoryOperandCount() == 1);
    TASK_CHECK(onlyOperand(insn).indirect == MemoryOperand::INDIRECT_PREINDEX);

    // Reuse both the Insn and the output buffer for a different instruction.
    DECODE(dis, insn, opr, 0x22, 0x1F);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strstr(opr, "(A7)+") != nullptr);
    TASK_CHECK(strstr(opr, "D1.L*2") == nullptr);
    TASK_CHECK(insn.memoryOperandCount() == 1);
    TASK_CHECK(onlyOperand(insn).postIncrement);
    TASK_CHECK(onlyOperand(insn).indirect == MemoryOperand::INDIRECT_NONE);
    return 0;
}

struct TrivialState {
    int value;
};

int lifetime_opaque_state_survives() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    insn.state<TrivialState>().value = 0x5A5A;

    DECODE(dis, insn, opr, 0x2E, 0x12);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(insn.memoryOperandCount() == 1);
    // The opaque continuation state has its own lifetime.
    TASK_CHECK(insn.state<TrivialState>().value == 0x5A5A);

    static const uint8_t truncated[] = {0x24, 0x2E};
    TASK_CHECK(decodeBytes(dis, insn, opr, sizeof(opr), ORIGIN, truncated,
                      sizeof(truncated)) == NO_MEMORY);
    TASK_CHECK(insn.memoryOperandCount() == 0);
    TASK_CHECK(insn.state<TrivialState>().value == 0x5A5A);

    insn.reset(ORIGIN);
    TASK_CHECK(insn.state<TrivialState>().value == 0x5A5A);
    return 0;
}

int lifetime_model_independent_of_display_options() {
    auto dis = makeDecoder();
    Insn insn(ORIGIN);
    char opr[128] = {0};
    DECODE(dis, insn, opr, 0x20, 0x30, 0x1B, 0x22, 0x00, 0x12, 0x00, 0x34);
    TASK_CHECK(insn.getError() == OK);
    const auto before = onlyOperand(insn);

    TASK_CHECK(dis.setOption("gnu-as", "on") == OK);
    DECODE(dis, insn, opr, 0x20, 0x30, 0x1B, 0x22, 0x00, 0x12, 0x00, 0x34);
    TASK_CHECK(insn.getError() == OK);
    const auto &after = onlyOperand(insn);
    TASK_CHECK(after.operandIndex == before.operandIndex);
    TASK_CHECK(after.elementSize == before.elementSize);
    TASK_CHECK(after.mode == before.mode);
    TASK_CHECK(after.base == before.base && after.index == before.index);
    TASK_CHECK(after.indexSize == before.indexSize && after.indexScale == before.indexScale);
    TASK_CHECK(after.baseDisplacement == before.baseDisplacement);
    TASK_CHECK(after.outerDisplacement == before.outerDisplacement);
    TASK_CHECK(after.indirect == before.indirect);

    TASK_CHECK(dis.setOption("relative", "on") == OK);
    DECODE(dis, insn, opr, 0x24, 0x3A, 0x12, 0x34);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(onlyOperand(insn).pcRelative);
    TASK_CHECK(onlyOperand(insn).pcBaseAddress == ORIGIN + 2);

    // sp-alias only changes the register spelling; the model keeps A7.
    TASK_CHECK(dis.setOption("sp-alias", "on") == OK);
    DECODE(dis, insn, opr, 0x22, 0x1F);
    TASK_CHECK(insn.getError() == OK);
    TASK_CHECK(strstr(opr, "(SP)+") != nullptr);
    TASK_CHECK(onlyOperand(insn).base == REG_A7);
    TASK_CHECK(onlyOperand(insn).postIncrement);
    return 0;
}

}  // namespace

const struct task_case task_cases[] = {
        {"structure", "simple_indirect", structure_simple_indirect},
        {"structure", "predec_postinc_and_size", structure_predec_postinc_and_size},
        {"structure", "displacement_and_pc", structure_displacement_and_pc},
        {"structure", "absolute_short_and_long", structure_absolute_short_and_long},
        {"structure", "brief_extension", structure_brief_extension},
        {"structure", "full_preindex", structure_full_preindex},
        {"structure", "full_postindex", structure_full_postindex},
        {"structure", "suppression_and_pc_space", structure_suppression_and_pc_space},
        {"structure", "explicit_type_without_ea_field", structure_explicit_type_without_ea_field},
        {"structure", "null_vs_encoded_zero", structure_null_vs_encoded_zero_displacement},

        {"placement", "move_two_memory_operands", placement_move_two_memory_operands},
        {"placement", "pc_base_is_extension_word", placement_pc_base_is_extension_word},
        {"placement", "movem_mask_before_extension", placement_movem_mask_before_extension},
        {"placement", "text_and_model_agree", placement_text_and_model_agree},

        {"lifetime", "register_and_immediate_no_entries",
                lifetime_register_and_immediate_have_no_entries},
        {"lifetime", "cleared_on_next_decode", lifetime_cleared_on_next_decode},
        {"lifetime", "cleared_on_reset", lifetime_cleared_on_reset},
        {"lifetime", "cleared_after_truncation", lifetime_cleared_after_truncation},
        {"lifetime", "buffer_reuse", lifetime_buffer_reuse},
        {"lifetime", "opaque_state_survives", lifetime_opaque_state_survives},
        {"lifetime", "independent_of_display_options",
                lifetime_model_independent_of_display_options},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
