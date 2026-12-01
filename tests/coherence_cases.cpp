/*
 * coherence_cases.cpp - registered rvaudit::analyze coherence cases.
 *
 * Registered through task_support/check.h into the visibility / versions /
 * search groups consumed by task_support/driver.c (which supplies main()).
 * All images here are local synthetic byte vectors; no machine code is run.
 */

#include "task_support/check.h"

#include "analysis/fence_audit.h"
#include "fixtures/patch_image.h"
#include "riscv-disas.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace {

using rvaudit::Report;
using rvaudit::Status;
using rvaudit::analyze;

/* ---------- tiny RISC-V encoders for the synthetic images ---------- */

void put32(std::vector<uint8_t>& image, size_t offset, uint32_t word) {
    for (unsigned i = 0; i < 4; ++i) {
        image[offset + i] = static_cast<uint8_t>(word >> (8 * i));
    }
}

void put16(std::vector<uint8_t>& image, size_t offset, uint16_t half) {
    image[offset] = static_cast<uint8_t>(half & 0xffu);
    image[offset + 1] = static_cast<uint8_t>(half >> 8);
}

uint32_t encI(uint32_t imm, uint32_t rs1, uint32_t funct3, uint32_t rd,
              uint32_t opcode) {
    return ((imm & 0xfffu) << 20) | (rs1 << 15) | (funct3 << 12) |
           (rd << 7) | opcode;
}

uint32_t encS(uint32_t imm, uint32_t rs2, uint32_t rs1, uint32_t funct3) {
    return ((imm & 0xfe0u) << 20) | ((imm & 0x1fu) << 7) |
           (rs2 << 20) | (rs1 << 15) | (funct3 << 12) | 0x23u;
}

uint32_t encSB(int32_t imm, uint32_t rs2, uint32_t rs1, uint32_t funct3) {
    uint32_t word = 0x63u;  /* BRANCH opcode */
    if (imm & 0x1000) word |= 1u << 31;        /* imm[12] */
    word |= ((static_cast<uint32_t>(imm) >> 5) & 0x3fu) << 25;  /* imm[10:5] */
    word |= ((static_cast<uint32_t>(imm) >> 1) & 0xfu) << 8;    /* imm[4:1] */
    if (imm & 0x800) word |= 1u << 7;          /* imm[11] */
    word |= (rs2 << 20) | (rs1 << 15) | (funct3 << 12);
    return word;
}

uint32_t encU(uint32_t imm20, uint32_t rd, uint32_t opcode) {
    return (imm20 << 12) | (rd << 7) | opcode;
}

uint32_t encJ(int32_t imm, uint32_t rd) {
    uint32_t word = 0x6fu | (rd << 7);  /* JAL opcode */
    if (imm & 0x100000) word |= 1u << 31;       /* imm[20] */
    word |= ((static_cast<uint32_t>(imm) >> 1) & 0x3ffu) << 21; /* imm[10:1] */
    if (imm & 0x800) word |= 1u << 20;          /* imm[11] */
    word |= ((static_cast<uint32_t>(imm) >> 12) & 0xffu) << 12; /* imm[19:12] */
    return word;
}

constexpr uint32_t OP_LUI = 0x37u;
constexpr uint32_t OP_AUIPC = 0x17u;
constexpr uint32_t OP_JAL = 0x6fu;
constexpr uint32_t OP_OPIMM = 0x13u;
constexpr uint32_t W_FENCE = 0x0ff0000fu;   /* pred=succ=rw: ordinary FENCE */
constexpr uint32_t W_FENCE_I = 0x0000100fu; /* funct3=1: FENCE.I */
constexpr uint32_t W_NOP = 0x00000013u;     /* ADDI x0,x0,0 */
constexpr uint32_t W_EBREAK = 0x00100073u;
constexpr uint32_t W_SPLIT_TAIL = 0x90020013u; /* bytes 13 00 02 90 */

std::vector<uint8_t> fixtureImage(int synchronized) {
    uint8_t raw[32];
    fixture_patch_image(raw, synchronized);
    return std::vector<uint8_t>(raw, raw + sizeof(raw));
}

bool pathIs(const Report& report, std::initializer_list<size_t> expected) {
    return report.path == std::vector<size_t>(expected);
}

/* ---------------- visibility group ---------------- */

int case_visibility_contract(void) {
    std::vector<uint8_t> bad = fixtureImage(0);
    std::vector<uint8_t> good = fixtureImage(1);
    const std::vector<uint8_t> before = bad;

    Report hazard = analyze(bad, 0x1000, 0, 10000);
    TASK_CHECK(hazard.status == Status::Hazard);
    TASK_CHECK(hazard.fetch_offset == 24);
    TASK_CHECK(hazard.store_offset == 12);
    TASK_CHECK(hazard.byte_offset == 24);
    TASK_CHECK(hazard.instruction_byte == 0x13);
    TASK_CHECK(hazard.data_byte == 0x01);
    TASK_CHECK(hazard.explored == 7);
    TASK_CHECK(pathIs(hazard, {0, 4, 8, 12, 16, 20, 24}));
    TASK_CHECK(hazard.reason.empty());
    /* The call owns its report and must not touch the input. */
    TASK_CHECK(bad == before);

    Report clean = analyze(good, 0x1000, 0, 10000);
    TASK_CHECK(clean.status == Status::Clean);
    TASK_CHECK(clean.path.empty());
    TASK_CHECK(clean.reason.empty());
    TASK_CHECK(clean.fetch_offset == good.size());
    TASK_CHECK(clean.store_offset == good.size());
    TASK_CHECK(clean.byte_offset == good.size());
    TASK_CHECK(clean.instruction_byte == 0);
    TASK_CHECK(clean.data_byte == 0);
    TASK_CHECK(clean.explored == 8);

    /* A second call after the hazard call starts from fresh state. */
    Report minimal = analyze(std::vector<uint8_t>{0x02, 0x90}, 0x1000, 0, 1);
    TASK_CHECK(minimal.status == Status::Clean);
    TASK_CHECK(minimal.explored == 1);
    return 0;
}

int case_visibility_invalid_inputs(void) {
    const std::vector<uint8_t> ebreak2{0x02, 0x90};

    TASK_CHECK(analyze(std::vector<uint8_t>{}, 0x1000, 0, 10).status ==
               Status::Invalid);
    TASK_CHECK(analyze(std::vector<uint8_t>{0x00}, 0x1000, 0, 10).status ==
               Status::Invalid);
    TASK_CHECK(analyze(std::vector<uint8_t>(3, 0), 0x1000, 0, 10).status ==
               Status::Invalid);
    TASK_CHECK(analyze(std::vector<uint8_t>(257, 0), 0x1000, 0, 10).status ==
               Status::Invalid);

    std::vector<uint8_t> maxImage(256, 0);
    put16(maxImage, 0, 0x9002u);  /* C.EBREAK at entry */
    TASK_CHECK(analyze(maxImage, 0x1000, 0, 1).status == Status::Clean);

    TASK_CHECK(analyze(ebreak2, 0x1001, 0, 10).status == Status::Invalid);
    TASK_CHECK(analyze(ebreak2, UINT64_MAX - 1, 0, 10).status ==
               Status::Invalid);  /* base even but base+size overflows */
    TASK_CHECK(analyze(ebreak2, 0x1000, 1, 10).status == Status::Invalid);
    TASK_CHECK(analyze(ebreak2, 0x1000, 2, 10).status == Status::Invalid);
    TASK_CHECK(analyze(ebreak2, 0x1000, 0, 0).status == Status::Invalid);
    TASK_CHECK(analyze(ebreak2, 0x1000, 0, 200001).status ==
               Status::Invalid);

    Report invalid = analyze(std::vector<uint8_t>{0x00}, 0x1000, 0, 10);
    TASK_CHECK(invalid.status == Status::Invalid);
    TASK_CHECK(!invalid.reason.empty());
    TASK_CHECK(invalid.fetch_offset == 1);
    TASK_CHECK(invalid.store_offset == 1);
    TASK_CHECK(invalid.byte_offset == 1);
    TASK_CHECK(invalid.instruction_byte == 0);
    TASK_CHECK(invalid.data_byte == 0);

    Report badArg = analyze(fixtureImage(0), 0x1000, 0, 0);
    TASK_CHECK(badArg.status == Status::Invalid);
    TASK_CHECK(badArg.fetch_offset == 32);
    return 0;
}

/* Byte-wise store that restores the original byte removes the difference
 * and its dirty source before the later fetch. */
int case_visibility_dirty_restore(void) {
    std::vector<uint8_t> restored(32, 0);
    put32(restored, 0, encU(0, 5, OP_AUIPC));           /* auipc x5,0 */
    put32(restored, 4, encI(1, 0, 0, 6, OP_OPIMM));     /* addi x6,x0,1 */
    put32(restored, 8, encS(24, 6, 5, 0));              /* sb x6,24(x5) */
    put32(restored, 12, encI(0x13, 0, 0, 7, OP_OPIMM)); /* addi x7,x0,0x13 */
    put32(restored, 16, encS(24, 7, 5, 0));             /* sb x7,24(x5) restores */
    put32(restored, 20, encJ(4, 0));                    /* jal x0,+4 -> 24 */
    put32(restored, 24, W_NOP);
    put32(restored, 28, W_EBREAK);

    Report clean = analyze(restored, 0x1000, 0, 10000);
    TASK_CHECK(clean.status == Status::Clean);
    TASK_CHECK(clean.reason.empty());

    /* Same image but the restoring store is replaced by NOP: the patch
     * survives and the hazard path is written out in full by hand. */
    std::vector<uint8_t> patched = restored;
    put32(patched, 16, W_NOP);
    Report hazard = analyze(patched, 0x1000, 0, 10000);
    TASK_CHECK(hazard.status == Status::Hazard);
    TASK_CHECK(hazard.fetch_offset == 24);
    TASK_CHECK(hazard.store_offset == 8);
    TASK_CHECK(hazard.byte_offset == 24);
    TASK_CHECK(hazard.instruction_byte == 0x13);
    TASK_CHECK(hazard.data_byte == 0x01);
    TASK_CHECK(pathIs(hazard, {0, 4, 8, 12, 16, 20, 24}));
    return 0;
}

/* Ordinary FENCE keeps D/I apart; FENCE.I publishes and the same tail then
 * decodes as two 16-bit instructions. */
int case_visibility_fence_separation(void) {
    auto build = [](uint32_t fenceWord) {
        std::vector<uint8_t> image(32, 0);
        put32(image, 0, encU(0, 5, OP_AUIPC));   /* auipc x5,0 */
        put32(image, 4, encI(1, 0, 0, 6, OP_OPIMM)); /* addi x6,x0,1 */
        put32(image, 8, encS(24, 6, 5, 0));      /* sb x6,24(x5) */
        put32(image, 12, fenceWord);             /* FENCE or FENCE.I */
        put32(image, 16, encJ(8, 0));            /* jal x0,+8 -> 24 */
        put32(image, 24, W_SPLIT_TAIL);          /* 13 00 02 90 */
        return image;
    };

    Report plain = analyze(build(W_FENCE), 0x1000, 0, 10000);
    TASK_CHECK(plain.status == Status::Hazard);
    TASK_CHECK(plain.fetch_offset == 24);
    TASK_CHECK(plain.store_offset == 8);
    TASK_CHECK(plain.byte_offset == 24);
    TASK_CHECK(plain.instruction_byte == 0x13);
    TASK_CHECK(plain.data_byte == 0x01);
    TASK_CHECK(pathIs(plain, {0, 4, 8, 12, 16, 24}));

    Report synced = analyze(build(W_FENCE_I), 0x1000, 0, 10000);
    TASK_CHECK(synced.status == Status::Clean);
    /* pc 0,4,8,12,16,24 (C.NOP),26 (C.EBREAK) */
    TASK_CHECK(synced.explored == 7);
    return 0;
}

/* ---------------- versions group ---------------- */

/* The public C bounded entry, called directly from C++ and linked against
 * the C-compiled production object: canonical 16/32 fields and the exact
 * short-buffer failure contract (output object and length unchanged). */
int case_versions_bounded_c_api(void) {
    const uint8_t compressed[] = {0x01, 0x00}; /* C.NOP -> ADDI x0,x0,0 */
    const uint8_t addi[] = {0x13, 0x05, 0x30, 0x00}; /* ADDI a0,x0,3 */
    const uint8_t ebreak16[] = {0x02, 0x90};   /* C.EBREAK */
    const uint8_t fenceI[] = {0x0f, 0x10, 0x00, 0x00};
    const uint8_t fence[] = {0x0f, 0x00, 0xf0, 0x0f};

    rv_decode out;
    size_t length = 99;
    std::memset(&out, 0xa5, sizeof(out));
    TASK_CHECK(rv_decode64_bounded(compressed, sizeof(compressed), 0x1018,
                                  &out, &length) == 0);
    TASK_CHECK(length == 2);
    TASK_CHECK(out.pc == 0x1018);
    TASK_CHECK(out.inst == 1);
    TASK_CHECK(out.op == rv_op_addi);
    TASK_CHECK(out.rd == 0);
    TASK_CHECK(out.rs1 == 0);
    TASK_CHECK(out.imm == 0);

    TASK_CHECK(rv_decode64_bounded(addi, sizeof(addi), 0x1020, &out,
                                  &length) == 0);
    TASK_CHECK(length == 4);
    TASK_CHECK(out.pc == 0x1020);
    TASK_CHECK(out.inst == 0x00300513u);
    TASK_CHECK(out.op == rv_op_addi);
    TASK_CHECK(out.rd == 10);
    TASK_CHECK(out.rs1 == 0);
    TASK_CHECK(out.imm == 3);

    TASK_CHECK(rv_decode64_bounded(ebreak16, sizeof(ebreak16), 0x1042,
                                   &out, &length) == 0);
    TASK_CHECK(length == 2);
    TASK_CHECK(out.op == rv_op_ebreak);
    TASK_CHECK(out.inst == 0x9002u);

    TASK_CHECK(rv_decode64_bounded(fenceI, sizeof(fenceI), 0x1010, &out,
                                    &length) == 0);
    TASK_CHECK(length == 4);
    TASK_CHECK(out.op == rv_op_fence_i);
    TASK_CHECK(rv_decode64_bounded(fence, sizeof(fence), 0x1010, &out,
                                  &length) == 0);
    TASK_CHECK(out.op == rv_op_fence);

    const uint8_t short16[] = {0x01};
    const uint8_t short32[] = {0x13, 0x05, 0x30};
    const uint8_t* shorts[] = {short16, short32};
    const size_t sizes[] = {sizeof(short16), sizeof(short32)};
    for (size_t i = 0; i < 2; ++i) {
        unsigned char before[sizeof(out)];
        std::memset(&out, 0xa5, sizeof(out));
        std::memcpy(before, &out, sizeof(out));
        length = 99;
        TASK_CHECK(rv_decode64_bounded(shorts[i], sizes[i], 0x1040, &out,
                                       &length) == -2);
        TASK_CHECK(length == 99);
        TASK_CHECK(std::memcmp(before, &out, sizeof(out)) == 0);
    }

    TASK_CHECK(rv_decode64_bounded(nullptr, 4, 0, &out, &length) == -1);
    TASK_CHECK(rv_decode64_bounded(addi, 4, 0, nullptr, &length) == -1);
    TASK_CHECK(rv_decode64_bounded(addi, 4, 0, &out, nullptr) == -1);
    return 0;
}

/* Publishing a patched first byte turns one 32-bit instruction into two
 * 16-bit instructions; the analyzer must re-decode from the published view
 * at the new PC instead of caching the entry decode. */
int case_versions_width_change(void) {
    std::vector<uint8_t> synced(20, 0);
    put32(synced, 0, encU(0, 5, OP_AUIPC));       /* auipc x5,0 */
    put32(synced, 4, encI(1, 0, 0, 6, OP_OPIMM)); /* addi x6,x0,1 */
    put32(synced, 8, encS(16, 6, 5, 0));          /* sb x6,16(x5) */
    put32(synced, 12, W_FENCE_I);                /* publish */
    put32(synced, 16, W_SPLIT_TAIL);             /* becomes c.nop+c.ebreak */

    Report clean = analyze(synced, 0x1000, 0, 10000);
    TASK_CHECK(clean.status == Status::Clean);
    /* pc 0,4,8,12,16 (2-byte C.NOP),18 (2-byte C.EBREAK) */
    TASK_CHECK(clean.explored == 6);

    std::vector<uint8_t> unsynced = synced;
    put32(unsynced, 12, W_FENCE);  /* ordinary FENCE: no publication */
    Report hazard = analyze(unsynced, 0x1000, 0, 10000);
    TASK_CHECK(hazard.status == Status::Hazard);
    TASK_CHECK(hazard.fetch_offset == 16);
    TASK_CHECK(hazard.store_offset == 8);
    TASK_CHECK(hazard.byte_offset == 16);
    TASK_CHECK(hazard.instruction_byte == 0x13);
    TASK_CHECK(hazard.data_byte == 0x01);
    TASK_CHECK(pathIs(hazard, {0, 4, 8, 12, 16}));
    return 0;
}

/* ---------------- search group ---------------- */

/* A FENCE.I on one branch publishes only that branch's view; the other
 * branch still reaches the same PC with the old I view and must report a
 * hazard. The two same-PC semantic states (different views/sources) are
 * explored separately. */
int case_search_branch_sync_isolation(void) {
    std::vector<uint8_t> mixed(68, 0);
    put32(mixed, 0, encU(0, 5, OP_AUIPC));            /* auipc x5,0 */
    put32(mixed, 4, encI(1, 0, 0, 6, OP_OPIMM));      /* addi x6,x0,1 */
    put32(mixed, 8, encS(64, 6, 5, 0));               /* sb x6,64(x5) */
    /* BEQ x1,x0,+12 with x1 initially unknown: both arms explored.
     * taken -> 24 (FENCE.I block), fallthrough -> 16 (plain FENCE block). */
    put32(mixed, 12, encSB(12, 0, 1, 0));
    put32(mixed, 16, W_FENCE);                        /* branch B: no publish */
    put32(mixed, 20, encJ(44, 0));                   /* B: jal x0 -> 64 */
    put32(mixed, 24, W_FENCE_I);                     /* branch A: publish */
    put32(mixed, 28, encJ(36, 0));                   /* A: jal x0 -> 64 */
    put32(mixed, 64, W_SPLIT_TAIL);                  /* shared tail */

    Report hazard = analyze(mixed, 0x1000, 0, 10000);
    TASK_CHECK(hazard.status == Status::Hazard);
    TASK_CHECK(hazard.fetch_offset == 64);
    TASK_CHECK(hazard.store_offset == 8);
    TASK_CHECK(hazard.byte_offset == 64);
    TASK_CHECK(hazard.instruction_byte == 0x13);
    TASK_CHECK(hazard.data_byte == 0x01);
    /* Exactly the plain-FENCE branch path; the synced branch ends clean. */
    TASK_CHECK(pathIs(hazard, {0, 4, 8, 12, 16, 20, 64}));
    /* 11 distinct complete states, including two different pc=64 states. */
    TASK_CHECK(hazard.explored == 11);

    std::vector<uint8_t> bothSynced = mixed;
    put32(bothSynced, 16, W_FENCE_I);  /* B also publishes */
    Report clean = analyze(bothSynced, 0x1000, 0, 10000);
    TASK_CHECK(clean.status == Status::Clean);
    /* The two arms reconverge to one identical published pc=64 state and
     * deduplicate; states: 0,4,8,12,16,24,20,28,64,66. */
    TASK_CHECK(clean.explored == 10);
    return 0;
}

/* Only bytes inside the final instruction length are compared. A store in the
 * prefetch neighbourhood but past a 16-bit instruction is checked at the
 * next fetch; a store inside the 2-byte length is reported at once with the
 * minimal differing byte. */
int case_search_prefetch_length_boundary(void) {
    auto build = [](uint32_t storeImm) {
        std::vector<uint8_t> image(22, 0);
        put32(image, 0, encU(0, 5, OP_AUIPC));       /* auipc x5,0 */
        put32(image, 4, encI(1, 0, 0, 6, OP_OPIMM)); /* addi x6,x0,1 */
        put32(image, 8, encS(storeImm, 6, 5, 0));    /* sb x6,imm(x5) */
        put32(image, 12, encJ(4, 0));               /* jal x0,+4 -> 16 */
        put16(image, 16, 0x0001u);                   /* C.NOP, length 2 */
        put32(image, 18, W_NOP);                    /* 32-bit NOP at 18 */
        return image;
    };

    Report beyond = analyze(build(18), 0x1000, 0, 10000);
    TASK_CHECK(beyond.status == Status::Hazard);
    TASK_CHECK(beyond.fetch_offset == 18);
    TASK_CHECK(beyond.byte_offset == 18);
    TASK_CHECK(beyond.store_offset == 8);
    TASK_CHECK(beyond.instruction_byte == 0x13);
    TASK_CHECK(beyond.data_byte == 0x01);
    TASK_CHECK(pathIs(beyond, {0, 4, 8, 12, 16, 18}));

    Report inside = analyze(build(17), 0x1000, 0, 10000);
    TASK_CHECK(inside.status == Status::Hazard);
    TASK_CHECK(inside.fetch_offset == 16);
    TASK_CHECK(inside.byte_offset == 17);  /* second byte of the C.NOP */
    TASK_CHECK(inside.store_offset == 8);
    TASK_CHECK(inside.instruction_byte == 0x00);
    TASK_CHECK(inside.data_byte == 0x01);
    TASK_CHECK(pathIs(inside, {0, 4, 8, 12, 16}));
    return 0;
}

/* The reported dirty source is the most recent store touching the byte:
 * a later different store wins; rewriting the same dirty value still
 * refreshes the source; restore-to-I followed by repatch reports the
 * repatching store. */
int case_search_last_write_source(void) {
    /* Two stores to byte 32, second writes 0x7f. */
    std::vector<uint8_t> last(40, 0);
    put32(last, 0, encU(0, 5, OP_AUIPC));
    put32(last, 4, encI(1, 0, 0, 6, OP_OPIMM));
    put32(last, 8, encI(0x7f, 0, 0, 7, OP_OPIMM));
    put32(last, 12, encS(32, 6, 5, 0));
    put32(last, 16, encS(32, 7, 5, 0));
    put32(last, 20, encJ(12, 0));
    put32(last, 32, W_NOP);
    put32(last, 36, W_EBREAK);
    Report r1 = analyze(last, 0x1000, 0, 10000);
    TASK_CHECK(r1.status == Status::Hazard);
    TASK_CHECK(r1.fetch_offset == 32);
    TASK_CHECK(r1.byte_offset == 32);
    TASK_CHECK(r1.store_offset == 16);
    TASK_CHECK(r1.data_byte == 0x7f);
    TASK_CHECK(r1.instruction_byte == 0x13);
    TASK_CHECK(pathIs(r1, {0, 4, 8, 12, 16, 20, 32}));

    /* Two stores write the same dirty value 0x01; source refreshes to 16. */
    std::vector<uint8_t> same(40, 0);
    put32(same, 0, encU(0, 5, OP_AUIPC));
    put32(same, 4, encI(1, 0, 0, 6, OP_OPIMM));
    put32(same, 8, W_NOP);
    put32(same, 12, encS(32, 6, 5, 0));
    put32(same, 16, encS(32, 6, 5, 0));
    put32(same, 20, encJ(12, 0));
    put32(same, 32, W_NOP);
    put32(same, 36, W_EBREAK);
    Report r2 = analyze(same, 0x1000, 0, 10000);
    TASK_CHECK(r2.status == Status::Hazard);
    TASK_CHECK(r2.store_offset == 16);
    TASK_CHECK(r2.data_byte == 0x01);
    TASK_CHECK(pathIs(r2, {0, 4, 8, 12, 16, 20, 32}));

    /* Patch, restore to the original I byte (source cleared), repatch. */
    std::vector<uint8_t> repatch(40, 0);
    put32(repatch, 0, encU(0, 5, OP_AUIPC));
    put32(repatch, 4, encI(1, 0, 0, 6, OP_OPIMM));
    put32(repatch, 8, encI(0x13, 0, 0, 7, OP_OPIMM));
    put32(repatch, 12, encS(32, 6, 5, 0));
    put32(repatch, 16, encS(32, 7, 5, 0));
    put32(repatch, 20, encS(32, 6, 5, 0));
    put32(repatch, 24, encJ(8, 0));
    put32(repatch, 32, W_NOP);
    put32(repatch, 36, W_EBREAK);
    Report r3 = analyze(repatch, 0x1000, 0, 10000);
    TASK_CHECK(r3.status == Status::Hazard);
    TASK_CHECK(r3.store_offset == 20);
    TASK_CHECK(r3.data_byte == 0x01);
    TASK_CHECK(pathIs(r3, {0, 4, 8, 12, 16, 20, 24, 32}));
    return 0;
}

/* A backward branch on identical x0 operands loops back to an identical
 * complete state; dedup terminates the search without a wall-clock bound. */
int case_search_loop_dedup(void) {
    std::vector<uint8_t> loop(8, 0);
    put32(loop, 0, W_NOP);
    put32(loop, 4, encSB(-4, 0, 0, 0));  /* BEQ x0,x0,-4 -> offset 0 */

    Report clean = analyze(loop, 0x1000, 0, 10000);
    TASK_CHECK(clean.status == Status::Clean);
    TASK_CHECK(clean.path.empty());
    TASK_CHECK(clean.explored == 2);

    /* The repeated state is a dedup hit and consumes no quota; max_states=2
     * is exactly the two distinct states and still Clean. */
    Report exact = analyze(loop, 0x1000, 0, 2);
    TASK_CHECK(exact.status == Status::Clean);
    TASK_CHECK(exact.explored == 2);

    /* max_states=1 admits only the initial state; the first successor would
     * be the second distinct state -> state_budget Incomplete. */
    Report budget = analyze(loop, 0x1000, 0, 1);
    TASK_CHECK(budget.status == Status::Incomplete);
    TASK_CHECK(budget.reason.find("state_budget") != std::string::npos);
    TASK_CHECK(budget.explored == 1);
    TASK_CHECK(budget.fetch_offset == loop.size());
    return 0;
}

/* Quota boundaries on the headline fixture and on a register-counter loop
 * that keeps producing distinct states. */
int case_search_state_budget(void) {
    std::vector<uint8_t> bad = fixtureImage(0);

    Report six = analyze(bad, 0x1000, 0, 6);
    TASK_CHECK(six.status == Status::Incomplete);
    TASK_CHECK(six.reason.find("state_budget") != std::string::npos);
    TASK_CHECK(six.explored == 6);
    TASK_CHECK(six.fetch_offset == bad.size());
    TASK_CHECK(six.store_offset == bad.size());
    TASK_CHECK(six.byte_offset == bad.size());
    TASK_CHECK(six.instruction_byte == 0);
    TASK_CHECK(six.data_byte == 0);

    Report seven = analyze(bad, 0x1000, 0, 7);
    TASK_CHECK(seven.status == Status::Hazard);
    TASK_CHECK(seven.fetch_offset == 24);
    TASK_CHECK(seven.store_offset == 12);
    TASK_CHECK(seven.byte_offset == 24);
    TASK_CHECK(seven.explored == 7);
    TASK_CHECK(pathIs(seven, {0, 4, 8, 12, 16, 20, 24}));

    /* Counter loop: x1 = 0; each pass increments and branches back, so the
     * pc=4/pc=8 states differ in x1 and never deduplicate. With limit 4 the
     * fourth state is processed and the fifth acceptance is refused. */
    std::vector<uint8_t> counter(12, 0);
    put32(counter, 0, encI(0, 0, 0, 1, OP_OPIMM));  /* addi x1,x0,0 */
    put32(counter, 4, encI(1, 1, 0, 1, OP_OPIMM));  /* addi x1,x1,1 */
    put32(counter, 8, encSB(-4, 0, 1, 1));          /* bne x1,x0,-4 */
    Report capped = analyze(counter, 0x1000, 0, 4);
    TASK_CHECK(capped.status == Status::Incomplete);
    TASK_CHECK(capped.reason.find("state_budget") != std::string::npos);
    TASK_CHECK(capped.explored == 4);
    return 0;
}

}  // namespace

const struct task_case task_cases[] = {
    {"visibility", "contract_report", case_visibility_contract},
    {"visibility", "invalid_inputs", case_visibility_invalid_inputs},
    {"visibility", "dirty_restore", case_visibility_dirty_restore},
    {"visibility", "fence_separation", case_visibility_fence_separation},
    {"versions", "bounded_c_api", case_versions_bounded_c_api},
    {"versions", "publish_width_change", case_versions_width_change},
    {"search", "branch_sync_isolation", case_search_branch_sync_isolation},
    {"search", "prefetch_length_boundary",
     case_search_prefetch_length_boundary},
    {"search", "last_write_source", case_search_last_write_source},
    {"search", "loop_dedup", case_search_loop_dedup},
    {"search", "state_budget", case_search_state_budget},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
