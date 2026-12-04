// layout_compare_contract.cc - contract tests for dwarf_layout::compare.
//
// Every ELF below is constructed in-process as bytes (no compiler, no external
// tool, no execution).  The file is compiled together with task_support/driver.c
// which supplies main() and the task_cases/task_case_count registry.

#include "layout_compare.hh"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "fixture.hpp"

namespace contract {

using Bytes = std::vector<unsigned char>;
using U64 = std::uint64_t;
using U32 = std::uint32_t;
using U16 = std::uint16_t;

inline void putN(Bytes &v, std::size_t at, U64 x, unsigned n, bool be) {
    for (unsigned i = 0; i < n; ++i) {
        unsigned shift = be ? (n - 1 - i) * 8 : i * 8;
        v.at(at + i) = static_cast<unsigned char>((x >> shift) & 0xff);
    }
}
inline void appN(Bytes &v, U64 x, unsigned n, bool be) {
    std::size_t at = v.size();
    v.resize(at + n);
    putN(v, at, x, n, be);
}
inline void appStr(Bytes &v, const char *s) {
    while (*s) v.push_back(static_cast<unsigned char>(*s++));
    v.push_back(0);
}

// Minimal hand-built linked ELF carrying one or more DWARF4 .debug_info CUs
// and a shared .debug_abbrev table.  Supports ELF32/64 and both endians.
struct DwarfElf {
    bool be;
    int cls;  // 32 or 64
    Bytes ab;
    Bytes info;
    unsigned code = 0;

    explicit DwarfElf(bool bigEndian = false, int elfClass = 64)
        : be(bigEndian), cls(elfClass) {}

    void w8(unsigned x) { info.push_back(static_cast<unsigned char>(x)); }
    void w16(U16 x) { appN(info, x, 2, be); }
    void w32(U32 x) { appN(info, x, 4, be); }
    void w64(U64 x) { appN(info, x, 8, be); }
    void uleb(U64 x) {
        do {
            unsigned c = static_cast<unsigned>(x & 0x7f);
            x >>= 7;
            if (x) c |= 0x80;
            info.push_back(static_cast<unsigned char>(c));
        } while (x);
    }
    void cstr(const char *s) { appStr(info, s); }
    std::size_t here() const { return info.size(); }
    void patch32(std::size_t at, U32 x) { putN(info, at, x, 4, be); }

    unsigned abbrev(unsigned tag, bool children,
                     std::vector<std::pair<unsigned, unsigned>> attrs) {
        unsigned c = ++code;
        ab.push_back(static_cast<unsigned char>(c));
        ab.push_back(static_cast<unsigned char>(tag));
        ab.push_back(children ? 1 : 0);
        for (auto &p : attrs) {
            ab.push_back(static_cast<unsigned char>(p.first));
            ab.push_back(static_cast<unsigned char>(p.second));
        }
        ab.push_back(0);
        ab.push_back(0);  // attribute list terminator
        return c;
    }
    void abEnd() { ab.push_back(0); }  // abbreviation table terminator

    struct CU {
        std::size_t lenPos;
        U64 base;  // section offset of the unit_length field (ref4 base)
        U64 dieOff;
    };
    CU beginCU(unsigned cuCode, unsigned addrSize = 8) {
        std::size_t lp = info.size();
        w32(0);       // unit_length (patched)
        w16(4);       // DWARF version 4
        w32(0);       // debug_abbrev_offset = 0 (shared table)
        w8(addrSize);
        U64 doff = static_cast<U64>(info.size());
        w8(cuCode);
        return CU{lp, static_cast<U64>(lp), doff};
    }
    void endCU(const CU &c) {
        w8(0);  // null DIE terminator for the CU's child list
        U32 len = static_cast<U32>(info.size() - c.lenPos - 4);
        patch32(c.lenPos, len);
    }

    void writeElf(const std::string &path) const {
        const unsigned ehSize = (cls == 64 ? 64 : 52);
        const unsigned shSize = (cls == 64 ? 64 : 40);
        Bytes out(ehSize, 0);
        auto put = [&](std::size_t at, U64 x, unsigned n) {
            putN(out, at, x, n, be);
        };
        out[0] = 0x7f;
        out[1] = 'E';
        out[2] = 'L';
        out[3] = 'F';
        // EI_CLASS is ELFCLASS32=1 / ELFCLASS64=2 (not the bit width 32/64).
        out[4] = static_cast<unsigned char>(cls == 64 ? 2 : 1);
        out[5] = static_cast<unsigned char>(be ? 2 : 1);
        out[6] = 1;
        put(16, 2, 2);  // e_type = ET_EXEC (linked, no machine code)
        if (cls == 64)
            put(18, be ? 21 : 62, 2);  // EM_PPC64 / EM_X86_64
        else
            put(18, be ? 20 : 3, 2);   // EM_PPC / EM_386
        put(20, 1, 4);                // e_version
        if (cls == 64) {
            put(52, ehSize, 2);
            put(58, shSize, 2);
            put(60, 4, 2);   // e_shnum: null + 3 sections
            put(62, 1, 2);   // e_shstrndx = .shstrtab
        } else {
            put(40, ehSize, 2);
            put(46, shSize, 2);
            put(48, 4, 2);
            put(50, 1, 2);
        }

        Bytes names;
        std::vector<U32> nameOff;
        for (const char *s : {".shstrtab", ".debug_abbrev", ".debug_info"}) {
            nameOff.push_back(static_cast<U32>(names.size()));
            appStr(names, s);
        }
        std::vector<Bytes> secs{names, ab, info};
        std::vector<std::size_t> offs;
        for (const Bytes &s : secs) {
            offs.push_back(out.size());
            out.insert(out.end(), s.begin(), s.end());
        }
        unsigned align = (cls == 64 ? 8 : 4);
        while (out.size() % align) out.push_back(0);
        std::size_t sht = out.size();
        out.resize(sht + 4 * shSize, 0);
        put(cls == 64 ? 40 : 32, sht, cls == 64 ? 8 : 4);  // e_shoff
        for (std::size_t i = 0; i < 3; ++i) {
            std::size_t h = sht + (i + 1) * shSize;
            put(h + 0, nameOff[i], 4);                       // sh_name
            put(h + 4, i == 0 ? 3 : 1, 4);                   // sh_type
            if (cls == 64) {
                put(h + 24, offs[i], 8);                     // sh_offset
                put(h + 32, secs[i].size(), 8);               // sh_size
                put(h + 48, 1, 8);                           // sh_addralign
            } else {
                put(h + 16, offs[i], 4);
                put(h + 20, secs[i].size(), 4);
                put(h + 32, 1, 4);
            }
        }
        std::ofstream f(path, std::ios::binary);
        if (!f) throw std::runtime_error("contract: cannot write " + path);
        f.write(reinterpret_cast<const char *>(out.data()),
                static_cast<std::streamsize>(out.size()));
        if (!f) throw std::runtime_error("contract: write failed " + path);
    }
};

struct Schema {
    unsigned cu, base, td, ct, st, un, mloc, mbitOld, mbitNew, mra, ptr, arr,
        srcnt, stdecl, en, mexpr;
};

inline Schema registerSchema(DwarfElf &d) {
    Schema s{};
    s.cu = d.abbrev(0x11 /*DW_TAG_compile_unit*/, true, {});
    s.base = d.abbrev(0x24 /*base_type*/, false,
                      {{0x03 /*name*/, 0x08 /*string*/},
                       {0x0b /*byte_size*/, 0x0b /*data1*/},
                       {0x3e /*encoding*/, 0x0b}});
    s.td = d.abbrev(0x16 /*typedef*/, false,
                    {{0x03, 0x08}, {0x49 /*type*/, 0x13 /*ref4*/}});
    s.ct = d.abbrev(0x26 /*const_type*/, false, {{0x49, 0x13}});
    s.st = d.abbrev(0x13 /*structure_type*/, true,
                    {{0x03, 0x08}, {0x0b, 0x0b}});
    s.un = d.abbrev(0x17 /*union_type*/, true,
                    {{0x03, 0x08}, {0x0b, 0x0b}});
    s.mloc = d.abbrev(0x0d /*member*/, false,
                      {{0x03, 0x08}, {0x49, 0x13},
                       {0x38 /*data_member_location*/, 0x0b}});
    s.mbitOld = d.abbrev(
        0x0d, false,
        {{0x03, 0x08}, {0x49, 0x13}, {0x38, 0x0b},
         {0x0c /*bit_offset*/, 0x0b}, {0x0d /*bit_size*/, 0x0b}});
    s.mbitNew = d.abbrev(
        0x0d, false,
        {{0x03, 0x08}, {0x49, 0x13},
         {0x6b /*data_bit_offset*/, 0x0b}, {0x0d, 0x0b}});
    s.mra = d.abbrev(0x0d, false,
                     {{0x03, 0x08}, {0x49, 0x10 /*ref_addr*/}, {0x38, 0x0b}});
    s.ptr = d.abbrev(0x0f /*pointer_type*/, false,
                     {{0x49, 0x13}, {0x0b, 0x0b}});
    s.arr = d.abbrev(0x01 /*array_type*/, true, {{0x49, 0x13}});
    s.srcnt = d.abbrev(0x21 /*subrange_type*/, false,
                       {{0x37 /*count*/, 0x0b}});
    s.stdecl = d.abbrev(0x13, false,
                        {{0x03, 0x08}, {0x3c /*declaration*/, 0x0c /*flag*/}});
    s.en = d.abbrev(0x28 /*enumeration_type*/, false,
                    {{0x03, 0x08}, {0x0b, 0x0b}});
    s.mexpr = d.abbrev(0x0d, false,
                       {{0x03, 0x08}, {0x49, 0x13},
                        {0x38, 0x18 /*exprloc*/}});
    d.abEnd();
    return s;
}

// DIE emission helpers.  All returned offsets are .debug_info section offsets.
inline U64 emitBase(DwarfElf &d, unsigned code, const char *name, U64 sz,
                    U64 enc) {
    U64 off = static_cast<U64>(d.here());
    d.w8(code);
    d.cstr(name);
    d.w8(static_cast<unsigned>(sz));
    d.w8(static_cast<unsigned>(enc));
    return off;
}
inline U64 emitTypedef(DwarfElf &d, unsigned code, const char *name, U64 target,
                        U64 cuBase) {
    U64 off = static_cast<U64>(d.here());
    d.w8(code);
    d.cstr(name);
    std::size_t p = d.here();
    d.w32(0);
    d.patch32(p, static_cast<U32>(target - cuBase));
    return off;
}
inline U64 emitConst(DwarfElf &d, unsigned code, U64 target, U64 cuBase) {
    U64 off = static_cast<U64>(d.here());
    d.w8(code);
    std::size_t p = d.here();
    d.w32(0);
    d.patch32(p, static_cast<U32>(target - cuBase));
    return off;
}
inline U64 emitAggStart(DwarfElf &d, unsigned code, const char *name, U64 sz) {
    U64 off = static_cast<U64>(d.here());
    d.w8(code);
    d.cstr(name);
    d.w8(static_cast<unsigned>(sz));
    return off;
}
inline void emitAggEnd(DwarfElf &d) { d.w8(0); }
inline U64 emitMemberLoc(DwarfElf &d, unsigned code, const char *name, U64 type,
                         U64 loc, U64 cuBase) {
    U64 off = static_cast<U64>(d.here());
    d.w8(code);
    d.cstr(name);
    std::size_t p = d.here();
    d.w32(0);
    d.patch32(p, static_cast<U32>(type - cuBase));
    d.w8(static_cast<unsigned>(loc));
    return off;
}
inline U64 emitMemberLocPatch(DwarfElf &d, unsigned code, const char *name,
                              U64 loc, std::size_t &refPos) {
    U64 off = static_cast<U64>(d.here());
    d.w8(code);
    d.cstr(name);
    refPos = d.here();
    d.w32(0);
    d.w8(static_cast<unsigned>(loc));
    return off;
}
inline void patchRef(DwarfElf &d, std::size_t pos, U64 target, U64 cuBase) {
    d.patch32(pos, static_cast<U32>(target - cuBase));
}
inline U64 emitBitOld(DwarfElf &d, unsigned code, const char *name, U64 type,
                       U64 loc, U64 bo, U64 bs, U64 cuBase) {
    U64 off = static_cast<U64>(d.here());
    d.w8(code);
    d.cstr(name);
    std::size_t p = d.here();
    d.w32(0);
    d.patch32(p, static_cast<U32>(type - cuBase));
    d.w8(static_cast<unsigned>(loc));
    d.w8(static_cast<unsigned>(bo));
    d.w8(static_cast<unsigned>(bs));
    return off;
}
inline U64 emitBitNew(DwarfElf &d, unsigned code, const char *name, U64 type,
                       U64 dbo, U64 bs, U64 cuBase) {
    U64 off = static_cast<U64>(d.here());
    d.w8(code);
    d.cstr(name);
    std::size_t p = d.here();
    d.w32(0);
    d.patch32(p, static_cast<U32>(type - cuBase));
    d.w8(static_cast<unsigned>(dbo));
    d.w8(static_cast<unsigned>(bs));
    return off;
}
inline U64 emitMemberRefAddr(DwarfElf &d, unsigned code, const char *name,
                             U64 absTarget, U64 loc) {
    U64 off = static_cast<U64>(d.here());
    d.w8(code);
    d.cstr(name);
    d.w32(static_cast<U32>(absTarget));
    d.w8(static_cast<unsigned>(loc));
    return off;
}
inline U64 emitPtr(DwarfElf &d, unsigned code, U64 target, U64 width,
                   U64 cuBase) {
    U64 off = static_cast<U64>(d.here());
    d.w8(code);
    std::size_t p = d.here();
    d.w32(0);
    d.patch32(p, static_cast<U32>(target - cuBase));
    d.w8(static_cast<unsigned>(width));
    return off;
}
inline U64 emitSubrangeCount(DwarfElf &d, unsigned code, U64 count) {
    U64 off = static_cast<U64>(d.here());
    d.w8(code);
    d.w8(static_cast<unsigned>(count));
    return off;
}
inline U64 emitDeclStruct(DwarfElf &d, unsigned code, const char *name) {
    U64 off = static_cast<U64>(d.here());
    d.w8(code);
    d.cstr(name);
    d.w8(1);  // DW_AT_declaration = true
    return off;
}
inline U64 emitEnum(DwarfElf &d, unsigned code, const char *name, U64 sz) {
    U64 off = static_cast<U64>(d.here());
    d.w8(code);
    d.cstr(name);
    d.w8(static_cast<unsigned>(sz));
    return off;
}
inline U64 emitExprMember(DwarfElf &d, unsigned code, const char *name,
                          U64 type, U64 cuBase) {
    U64 off = static_cast<U64>(d.here());
    d.w8(code);
    d.cstr(name);
    std::size_t p = d.here();
    d.w32(0);
    d.patch32(p, static_cast<U32>(type - cuBase));
    d.uleb(1);
    d.w8(0x30);  // DW_OP_lit0: a location expression we do not evaluate
    return off;
}

inline std::string makeTempDir() {
    static unsigned long counter = 0;
    auto ns = std::chrono::steady_clock::now().time_since_epoch().count();
    std::filesystem::path p = std::filesystem::temp_directory_path() /
        ("lc_layout_contract_" + std::to_string(static_cast<unsigned long>(ns)) +
         "_" + std::to_string(++counter));
    std::filesystem::create_directories(p);
    return p.string();
}

inline const dwarf_layout::Witness *
findReason(const dwarf_layout::Comparison &c, const std::string &kw) {
    for (const auto &w : c.witnesses)
        if (w.reason.find(kw) != std::string::npos) return &w;
    return nullptr;
}
inline const dwarf_layout::Witness *
findPath(const dwarf_layout::Comparison &c, const std::string &kw) {
    for (const auto &w : c.witnesses)
        if (w.path.find(kw) != std::string::npos) return &w;
    return nullptr;
}
inline const dwarf_layout::Witness *
findReasonAtPath(const dwarf_layout::Comparison &c, const std::string &kw,
                  const std::string &path) {
    for (const auto &w : c.witnesses)
        if (w.path == path && w.reason.find(kw) != std::string::npos)
            return &w;
    return nullptr;
}
inline void dumpWitnesses(const dwarf_layout::Comparison &c) {
    std::cout << "    verdict="
              << (c.verdict == dwarf_layout::Verdict::compatible
                      ? "compatible"
                      : c.verdict == dwarf_layout::Verdict::incompatible
                            ? "incompatible"
                            : "indeterminate")
              << " witnesses=" << c.witnesses.size() << "\n";
    for (const auto &w : c.witnesses)
        std::cout << "      WIT path=" << w.path << " L=" << w.left_die
                  << " R=" << w.right_die << " :: " << w.reason << "\n";
}

inline bool throwsRuntime(const std::function<void()> &fn,
                          std::string *message = nullptr) {
    try {
        fn();
    } catch (const std::runtime_error &e) {
        if (message) *message = e.what();
        return true;
    } catch (...) {
        return false;
    }
    return false;
}

}  // namespace contract

// driver.c is compiled by the C++ driver invocation as C++ (clang++ treats
// .c inputs as C++), so check.h's declarations use ordinary C++ linkage.
#include "check.h"

using namespace contract;
using dwarf_layout::Verdict;

// ---------------------------------------------------------------------------
// Relations group: identity of the layout relation itself.
// ---------------------------------------------------------------------------

static int case_fixed_fixture() {
    std::string dir = makeTempDir();
    std::string p = dir + "/base.elf";
    fixture::write(p);

    auto self = dwarf_layout::compare(p, 20, p, 20);
    dumpWitnesses(self);
    TASK_CHECK(self.verdict == Verdict::compatible);
    TASK_CHECK(self.witnesses.empty());

    auto kind = dwarf_layout::compare(p, 12, p, 51);
    dumpWitnesses(kind);
    TASK_CHECK(kind.verdict == Verdict::incompatible);
    TASK_CHECK(!kind.witnesses.empty());
    const auto *w = findReason(kind, "kind");
    TASK_CHECK(w != nullptr);
    TASK_CHECK(w->left_die == 12 && w->right_die == 51);

    auto structVsPtr = dwarf_layout::compare(p, 20, p, 51);
    TASK_CHECK(structVsPtr.verdict == Verdict::incompatible);
    TASK_CHECK(!structVsPtr.witnesses.empty());
    TASK_CHECK(findReason(structVsPtr, "kind") != nullptr);

    auto again = dwarf_layout::compare(p, 20, p, 20);
    TASK_CHECK(again.verdict == Verdict::compatible);
    return 0;
}

static int case_renamed_reordered() {
    std::string dir = makeTempDir();

    DwarfElf a(false, 64);
    Schema sa = registerSchema(a);
    auto cuA = a.beginCU(sa.cu, 8);
    U64 iA = emitBase(a, sa.base, "int32_t", 4, 5);       // signed
    U64 cA = emitBase(a, sa.base, "u8", 1, 8);            // unsigned char
    U64 lA = emitBase(a, sa.base, "int64_t", 8, 5);
    U64 rootA = emitAggStart(a, sa.st, "AlphaNode", 16);
    emitMemberLoc(a, sa.mloc, "a_int", iA, 0, cuA.base);
    emitMemberLoc(a, sa.mloc, "a_ch", cA, 4, cuA.base);
    emitMemberLoc(a, sa.mloc, "a_long", lA, 8, cuA.base);
    emitAggEnd(a);
    U64 tdA = emitTypedef(a, sa.td, "AlphaAlias", rootA, cuA.base);
    a.endCU(cuA);
    std::string pa = dir + "/ren_a.elf";
    a.writeElf(pa);

    DwarfElf b(false, 64);
    Schema sb = registerSchema(b);
    auto cuB = b.beginCU(sb.cu, 8);
    U64 iB = emitBase(b, sb.base, "word", 4, 5);
    U64 cB = emitBase(b, sb.base, "byte", 1, 8);
    U64 lB = emitBase(b, sb.base, "qword", 8, 5);
    U64 rootB = emitAggStart(b, sb.st, "BetaTotallyDifferentName", 16);
    // Declaration order deliberately reversed vs A.
    emitMemberLoc(b, sb.mloc, "z_long", lB, 8, cuB.base);
    emitMemberLoc(b, sb.mloc, "c_char", cB, 4, cuB.base);
    emitMemberLoc(b, sb.mloc, "i_int", iB, 0, cuB.base);
    emitAggEnd(b);
    b.endCU(cuB);
    std::string pb = dir + "/ren_b.elf";
    b.writeElf(pb);

    auto direct = dwarf_layout::compare(pa, rootA, pb, rootB);
    dumpWitnesses(direct);
    TASK_CHECK(direct.verdict == Verdict::compatible);
    TASK_CHECK(direct.witnesses.empty());

    // Root given as a typedef DIE on the A side: names/DIE numbers ignored.
    auto viaAlias = dwarf_layout::compare(pa, tdA, pb, rootB);
    TASK_CHECK(viaAlias.verdict == Verdict::compatible);

    // Reverse query must agree on verdict.
    auto reversed = dwarf_layout::compare(pb, rootB, pa, rootA);
    TASK_CHECK(reversed.verdict == Verdict::compatible);
    return 0;
}

static int case_alias_qualifier() {
    std::string dir = makeTempDir();

    DwarfElf a(false, 64);
    Schema sa = registerSchema(a);
    auto cuA = a.beginCU(sa.cu, 8);
    U64 iA = emitBase(a, sa.base, "my_int", 4, 5);
    U64 td = emitTypedef(a, sa.td, "MyInt", iA, cuA.base);
    U64 cst = emitConst(a, sa.ct, td, cuA.base);
    a.endCU(cuA);
    std::string pa = dir + "/alias_a.elf";
    a.writeElf(pa);

    DwarfElf b(false, 64);
    Schema sb = registerSchema(b);
    auto cuB = b.beginCU(sb.cu, 8);
    U64 iB = emitBase(b, sb.base, "plain", 4, 5);
    b.endCU(cuB);
    std::string pb = dir + "/alias_b.elf";
    b.writeElf(pb);

    auto ok = dwarf_layout::compare(pa, cst, pb, iB);
    dumpWitnesses(ok);
    TASK_CHECK(ok.verdict == Verdict::compatible);

    DwarfElf bad(false, 64);
    Schema sbad = registerSchema(bad);
    auto cuD = bad.beginCU(sbad.cu, 8);
    U64 wide = emitBase(bad, sbad.base, "wide", 8, 5);
    bad.endCU(cuD);
    std::string pd = dir + "/alias_d.elf";
    bad.writeElf(pd);

    auto ne = dwarf_layout::compare(pa, cst, pd, wide);
    dumpWitnesses(ne);
    TASK_CHECK(ne.verdict == Verdict::incompatible);
    const auto *sz = findReason(ne, "size");
    TASK_CHECK(sz != nullptr);
    TASK_CHECK(sz->left_die == iA && sz->right_die == wide);
    return 0;
}

static int case_array_shapes() {
    std::string dir = makeTempDir();

    // Flat [3][4]: one array DIE with two ordered subrange children.
    DwarfElf flat(false, 64);
    Schema sf = registerSchema(flat);
    auto cuF = flat.beginCU(sf.cu, 8);
    U64 ib = emitBase(flat, sf.base, "int", 4, 5);
    U64 arrFlat = flat.here();
    flat.w8(sf.arr);
    {
        std::size_t p = flat.here();
        flat.w32(0);
        flat.patch32(p, static_cast<U32>(ib - cuF.base));
    }
    emitSubrangeCount(flat, sf.srcnt, 3);
    U64 dim1 = emitSubrangeCount(flat, sf.srcnt, 4);
    emitAggEnd(flat);  // array children terminator
    flat.endCU(cuF);
    std::string pf = dir + "/arr_flat.elf";
    flat.writeElf(pf);

    // Nested [3] -> [4]: a different DIE decomposition of the same layout.
    DwarfElf nest(false, 64);
    Schema sn = registerSchema(nest);
    auto cuN = nest.beginCU(sn.cu, 8);
    U64 in = emitBase(nest, sn.base, "int", 4, 5);
    U64 inner = nest.here();
    nest.w8(sn.arr);
    {
        std::size_t p = nest.here();
        nest.w32(0);
        nest.patch32(p, static_cast<U32>(in - cuN.base));
    }
    emitSubrangeCount(nest, sn.srcnt, 4);
    emitAggEnd(nest);
    U64 outer = nest.here();
    nest.w8(sn.arr);
    {
        std::size_t p = nest.here();
        nest.w32(0);
        nest.patch32(p, static_cast<U32>(inner - cuN.base));
    }
    emitSubrangeCount(nest, sn.srcnt, 3);
    emitAggEnd(nest);
    nest.endCU(cuN);
    std::string pn = dir + "/arr_nest.elf";
    nest.writeElf(pn);

    auto same = dwarf_layout::compare(pf, arrFlat, pn, outer);
    dumpWitnesses(same);
    TASK_CHECK(same.verdict == Verdict::compatible);

    // Wrong second dimension (5 instead of 4).
    DwarfElf wrong(false, 64);
    Schema sw = registerSchema(wrong);
    auto cuW = wrong.beginCU(sw.cu, 8);
    U64 iw = emitBase(wrong, sw.base, "int", 4, 5);
    U64 arrWrong = wrong.here();
    wrong.w8(sw.arr);
    {
        std::size_t p = wrong.here();
        wrong.w32(0);
        wrong.patch32(p, static_cast<U32>(iw - cuW.base));
    }
    emitSubrangeCount(wrong, sw.srcnt, 3);
    U64 dimWrong = emitSubrangeCount(wrong, sw.srcnt, 5);
    emitAggEnd(wrong);
    wrong.endCU(cuW);
    std::string pw = dir + "/arr_wrong.elf";
    wrong.writeElf(pw);

    auto bad = dwarf_layout::compare(pf, arrFlat, pw, arrWrong);
    dumpWitnesses(bad);
    TASK_CHECK(bad.verdict == Verdict::incompatible);
    const auto *dimNote = findPath(bad, "array[1]");
    TASK_CHECK(dimNote != nullptr);
    TASK_CHECK(dimNote->reason.find("size") != std::string::npos);
    TASK_CHECK(dimNote->left_die == dim1 && dimNote->right_die == dimWrong);

    // Rank mismatch: [3][4] vs a single dimension of 12.
    DwarfElf one(false, 64);
    Schema so = registerSchema(one);
    auto cuO = one.beginCU(so.cu, 8);
    U64 io = emitBase(one, so.base, "int", 4, 5);
    U64 arrOne = one.here();
    one.w8(so.arr);
    {
        std::size_t p = one.here();
        one.w32(0);
        one.patch32(p, static_cast<U32>(io - cuO.base));
    }
    emitSubrangeCount(one, so.srcnt, 12);
    emitAggEnd(one);
    one.endCU(cuO);
    std::string po = dir + "/arr_one.elf";
    one.writeElf(po);
    auto rank = dwarf_layout::compare(pf, arrFlat, po, arrOne);
    TASK_CHECK(rank.verdict == Verdict::incompatible);
    TASK_CHECK(findReason(rank, "rank") != nullptr ||
               findReason(rank, "dimension count") != nullptr);
    return 0;
}

static int case_cross_cu_refs() {
    std::string dir = makeTempDir();

    // Left: CU1 root struct references a base type living in CU2 via
    // DW_FORM_ref_addr (absolute section offset).
    DwarfElf x(true /*LE*/, 64);
    Schema sx = registerSchema(x);
    auto cu1 = x.beginCU(sx.cu, 8);
    U64 rootX = emitAggStart(x, sx.st, "CrossRoot", 8);
    std::size_t mrefPos = 0;
    U64 memberX = emitMemberLocPatch(x, sx.mra, "p", 0, mrefPos);
    // emitMemberLocPatch used the mloc-like layout? It emits code given; but
    // mra abbrev expects ref_addr (4 bytes absolute) + location; the helper
    // writes a placeholder w32 which we fill with the absolute CU2 target.
    emitAggEnd(x);
    x.endCU(cu1);

    auto cu2 = x.beginCU(sx.cu, 8);
    U64 foreignOk = emitBase(x, sx.base, "ForeignU", 4, 7);  // unsigned
    emitBase(x, sx.base, "ForeignS", 4, 5);  // extra CU2 base, unused here
    x.endCU(cu2);
    x.patch32(mrefPos, static_cast<U32>(foreignOk));
    std::string px = dir + "/cross.elf";
    x.writeElf(px);
    TASK_CHECK(memberX != 0);

    // Right: single CU with a local ref4 to an equivalent unsigned base.
    DwarfElf r(false, 64);
    Schema sr = registerSchema(r);
    auto cuR = r.beginCU(sr.cu, 8);
    U64 localU = emitBase(r, sr.base, "LocalU", 4, 7);
    U64 rootR = emitAggStart(r, sr.st, "LocalRoot", 8);
    emitMemberLoc(r, sr.mloc, "p", localU, 0, cuR.base);
    emitAggEnd(r);
    r.endCU(cuR);
    std::string pr = dir + "/local.elf";
    r.writeElf(pr);

    auto ok = dwarf_layout::compare(px, rootX, pr, rootR);
    dumpWitnesses(ok);
    TASK_CHECK(ok.verdict == Verdict::compatible);
    TASK_CHECK(ok.witnesses.empty());

    // Repoint the cross-CU member at the signed foreign base by rebuilding a
    // second cross ELF with the bad target.
    DwarfElf xb(false, 64);
    Schema sxb = registerSchema(xb);
    auto cu1b = xb.beginCU(sxb.cu, 8);
    U64 rootXB = emitAggStart(xb, sxb.st, "CrossRoot", 8);
    std::size_t mrefPosB = 0;
    emitMemberLocPatch(xb, sxb.mra, "p", 0, mrefPosB);
    emitAggEnd(xb);
    xb.endCU(cu1b);
    auto cu2b = xb.beginCU(sxb.cu, 8);
    U64 fBad = emitBase(xb, sxb.base, "ForeignS", 4, 5);
    xb.endCU(cu2b);
    xb.patch32(mrefPosB, static_cast<U32>(fBad));
    std::string pxb = dir + "/cross_bad.elf";
    xb.writeElf(pxb);

    auto bad = dwarf_layout::compare(pxb, rootXB, pr, rootR);
    dumpWitnesses(bad);
    TASK_CHECK(bad.verdict == Verdict::incompatible);
    const auto *enc = findReason(bad, "encoding");
    TASK_CHECK(enc != nullptr);
    // The conflict source must be the CU2 DIE in the left object and the
    // local base DIE in the right object, not a numeric offset from the
    // other object.
    TASK_CHECK(enc->left_die == fBad);
    TASK_CHECK(enc->right_die == localU);
    return 0;
}

static int case_recursive_alternation() {
    std::string dir = makeTempDir();

    // Left: one struct node with a direct self-loop through its pointer.
    DwarfElf one(false, 64);
    Schema so = registerSchema(one);
    auto cuO = one.beginCU(so.cu, 8);
    U64 iL = emitBase(one, so.base, "int", 4, 5);
    U64 nL = emitAggStart(one, so.st, "NodeL", 16);
    emitMemberLoc(one, so.mloc, "value", iL, 0, cuO.base);
    std::size_t nextRef = 0;
    emitMemberLocPatch(one, so.mloc, "next", 8, nextRef);
    emitAggEnd(one);
    U64 pL = emitPtr(one, so.ptr, nL, 8, cuO.base);
    patchRef(one, nextRef, pL, cuO.base);
    one.endCU(cuO);
    std::string pOne = dir + "/rec_one.elf";
    one.writeElf(pOne);

    // Right: two alternating struct nodes A <-> B.
    DwarfElf two(false, 64);
    Schema st = registerSchema(two);
    auto cuT = two.beginCU(st.cu, 8);
    U64 iR = emitBase(two, st.base, "int", 4, 5);

    U64 aR = emitAggStart(two, st.st, "AltA", 16);
    emitMemberLoc(two, st.mloc, "value", iR, 0, cuT.base);
    std::size_t aNext = 0;
    emitMemberLocPatch(two, st.mloc, "next", 8, aNext);
    emitAggEnd(two);

    U64 bR = emitAggStart(two, st.st, "AltB", 16);
    emitMemberLoc(two, st.mloc, "value", iR, 0, cuT.base);
    std::size_t bNext = 0;
    emitMemberLocPatch(two, st.mloc, "next", 8, bNext);
    emitAggEnd(two);

    U64 pA = emitPtr(two, st.ptr, bR, 8, cuT.base);
    U64 pB = emitPtr(two, st.ptr, aR, 8, cuT.base);
    patchRef(two, aNext, pA, cuT.base);
    patchRef(two, bNext, pB, cuT.base);
    two.endCU(cuT);
    std::string pTwo = dir + "/rec_two.elf";
    two.writeElf(pTwo);

    auto ab = dwarf_layout::compare(pOne, nL, pTwo, aR);
    dumpWitnesses(ab);
    TASK_CHECK(ab.verdict == Verdict::compatible);
    TASK_CHECK(ab.witnesses.empty());

    // The single left node also corresponds to B directly.
    auto bb = dwarf_layout::compare(pOne, nL, pTwo, bR);
    TASK_CHECK(bb.verdict == Verdict::compatible);

    auto rev = dwarf_layout::compare(pTwo, aR, pOne, nL);
    TASK_CHECK(rev.verdict == Verdict::compatible);
    return 0;
}

// ---------------------------------------------------------------------------
// Matching group: candidate pairing, multiplicity, bit layouts, recursion.
// ---------------------------------------------------------------------------

static int case_union_swapped_candidates() {
    std::string dir = makeTempDir();

    DwarfElf a(false, 64);
    Schema sa = registerSchema(a);
    auto cuA = a.beginCU(sa.cu, 8);
    U64 sA = emitBase(a, sa.base, "signed", 4, 5);
    U64 uA = emitBase(a, sa.base, "unsigned", 4, 7);
    U64 uRootA = emitAggStart(a, sa.un, "PairU", 4);
    emitMemberLoc(a, sa.mloc, "si", sA, 0, cuA.base);  // candidate 0
    emitMemberLoc(a, sa.mloc, "ui", uA, 0, cuA.base);  // candidate 1
    emitAggEnd(a);
    a.endCU(cuA);
    std::string pa = dir + "/union_swap_a.elf";
    a.writeElf(pa);

    DwarfElf b(false, 64);
    Schema sb = registerSchema(b);
    auto cuB = b.beginCU(sb.cu, 8);
    U64 sB = emitBase(b, sb.base, "signed2", 4, 5);
    U64 uB = emitBase(b, sb.base, "unsigned2", 4, 7);
    U64 uRootB = emitAggStart(b, sb.un, "PairU2", 4);
    // Swapped declaration order: first candidate is the unsigned member.
    emitMemberLoc(b, sb.mloc, "uu", uB, 0, cuB.base);
    emitMemberLoc(b, sb.mloc, "ii", sB, 0, cuB.base);
    emitAggEnd(b);
    b.endCU(cuB);
    std::string pb = dir + "/union_swap_b.elf";
    b.writeElf(pb);

    auto c = dwarf_layout::compare(pa, uRootA, pb, uRootB);
    dumpWitnesses(c);
    TASK_CHECK(c.verdict == Verdict::compatible);
    TASK_CHECK(c.witnesses.empty());
    auto rev = dwarf_layout::compare(pb, uRootB, pa, uRootA);
    TASK_CHECK(rev.verdict == Verdict::compatible);
    return 0;
}

static int case_union_no_solution_sets() {
    std::string dir = makeTempDir();

    DwarfElf a(false, 64);
    Schema sa = registerSchema(a);
    auto cuA = a.beginCU(sa.cu, 8);
    U64 sA = emitBase(a, sa.base, "signed", 4, 5);
    U64 uA = emitBase(a, sa.base, "unsigned", 4, 7);
    U64 rootA = emitAggStart(a, sa.un, "BadPair", 4);
    emitMemberLoc(a, sa.mloc, "si", sA, 0, cuA.base);
    emitMemberLoc(a, sa.mloc, "ui", uA, 0, cuA.base);
    emitAggEnd(a);
    a.endCU(cuA);
    std::string pa = dir + "/union_nosolve_a.elf";
    a.writeElf(pa);

    // Right union has two signed members: the left unsigned candidate has no
    // compatible target under any bijection.
    DwarfElf b(false, 64);
    Schema sb = registerSchema(b);
    auto cuB = b.beginCU(sb.cu, 8);
    U64 sB0 = emitBase(b, sb.base, "signed0", 4, 5);
    U64 sB1 = emitBase(b, sb.base, "signed1", 4, 5);
    U64 rootB = emitAggStart(b, sb.un, "BadPairR", 4);
    U64 m0 = emitMemberLoc(b, sb.mloc, "a", sB0, 0, cuB.base);
    U64 m1 = emitMemberLoc(b, sb.mloc, "b", sB1, 0, cuB.base);
    emitAggEnd(b);
    b.endCU(cuB);
    std::string pb = dir + "/union_nosolve_b.elf";
    b.writeElf(pb);
    TASK_CHECK(m0 != m1);

    auto c = dwarf_layout::compare(pa, rootA, pb, rootB);
    dumpWitnesses(c);
    TASK_CHECK(c.verdict == Verdict::incompatible);
    const auto *enc = findReason(c, "encoding");
    TASK_CHECK(enc != nullptr);
    TASK_CHECK(enc->left_die == uA);  // the unsigned base is the irreducible conflict
    const auto *mm = findReasonAtPath(c, "member-matching", "root");
    TASK_CHECK(mm != nullptr);
    TASK_CHECK(mm->reason.find("left candidate indices=[0,1]") !=
               std::string::npos);
    TASK_CHECK(mm->reason.find("right candidate indices=[0,1]") !=
               std::string::npos);
    TASK_CHECK(mm->reason.find("key(coord=0,width=32)") != std::string::npos);
    return 0;
}

static int case_recursive_candidate_revocation() {
    std::string dir = makeTempDir();

    // Left union: candidate 0 -> signed recursive node, candidate 1 ->
    // unsigned recursive node.  Each recursive node has a self pointer.
    DwarfElf a(false, 64);
    Schema sa = registerSchema(a);
    auto cuA = a.beginCU(sa.cu, 8);
    U64 isL = emitBase(a, sa.base, "sint", 4, 5);
    U64 iuL = emitBase(a, sa.base, "uint", 4, 7);

    U64 sl = emitAggStart(a, sa.st, "SignedNode", 16);
    emitMemberLoc(a, sa.mloc, "v", isL, 0, cuA.base);
    std::size_t slNext = 0;
    emitMemberLocPatch(a, sa.mloc, "next", 8, slNext);
    emitAggEnd(a);
    U64 psl = emitPtr(a, sa.ptr, sl, 8, cuA.base);
    patchRef(a, slNext, psl, cuA.base);

    U64 ul = emitAggStart(a, sa.st, "UnsignedNode", 16);
    emitMemberLoc(a, sa.mloc, "v", iuL, 0, cuA.base);
    std::size_t ulNext = 0;
    emitMemberLocPatch(a, sa.mloc, "next", 8, ulNext);
    emitAggEnd(a);
    U64 pul = emitPtr(a, sa.ptr, ul, 8, cuA.base);
    patchRef(a, ulNext, pul, cuA.base);

    U64 rootA = emitAggStart(a, sa.un, "RecUnionL", 8);
    std::size_t p0 = 0;
    U64 m0 = emitMemberLocPatch(a, sa.mloc, "pS", 0, p0);
    std::size_t p1 = 0;
    U64 m1 = emitMemberLocPatch(a, sa.mloc, "pU", 0, p1);
    emitAggEnd(a);
    // Union members point at pointer DIEs whose targets are the nodes above.
    U64 ptrToSL = emitPtr(a, sa.ptr, sl, 8, cuA.base);
    U64 ptrToUL = emitPtr(a, sa.ptr, ul, 8, cuA.base);
    patchRef(a, p0, ptrToSL, cuA.base);
    patchRef(a, p1, ptrToUL, cuA.base);
    a.endCU(cuA);
    std::string pa = dir + "/revoke_a.elf";
    a.writeElf(pa);
    TASK_CHECK(m0 != m1);

    // Right union: members in swapped order.  Order-preserving pairing hits
    // deep encoding conflicts; the swapped bijection is a complete recursive
    // proof.
    DwarfElf b(false, 64);
    Schema sb = registerSchema(b);
    auto cuB = b.beginCU(sb.cu, 8);
    U64 isR = emitBase(b, sb.base, "sintR", 4, 5);
    U64 iuR = emitBase(b, sb.base, "uintR", 4, 7);

    U64 uru = emitAggStart(b, sb.st, "RUnsigned", 16);
    emitMemberLoc(b, sb.mloc, "v", iuR, 0, cuB.base);
    std::size_t uNext = 0;
    emitMemberLocPatch(b, sb.mloc, "next", 8, uNext);
    emitAggEnd(b);
    U64 puRu = emitPtr(b, sb.ptr, uru, 8, cuB.base);
    patchRef(b, uNext, puRu, cuB.base);

    U64 srs = emitAggStart(b, sb.st, "RSigned", 16);
    emitMemberLoc(b, sb.mloc, "v", isR, 0, cuB.base);
    std::size_t sNext = 0;
    emitMemberLocPatch(b, sb.mloc, "next", 8, sNext);
    emitAggEnd(b);
    U64 psRs = emitPtr(b, sb.ptr, srs, 8, cuB.base);
    patchRef(b, sNext, psRs, cuB.base);

    U64 rootB = emitAggStart(b, sb.un, "RecUnionR", 8);
    std::size_t q0 = 0;
    emitMemberLocPatch(b, sb.mloc, "pUfirst", 0, q0);
    std::size_t q1 = 0;
    emitMemberLocPatch(b, sb.mloc, "pSsecond", 0, q1);
    emitAggEnd(b);
    U64 ptrToURu = emitPtr(b, sb.ptr, uru, 8, cuB.base);
    U64 ptrToSRs = emitPtr(b, sb.ptr, srs, 8, cuB.base);
    patchRef(b, q0, ptrToURu, cuB.base);
    patchRef(b, q1, ptrToSRs, cuB.base);
    b.endCU(cuB);
    std::string pb = dir + "/revoke_b.elf";
    b.writeElf(pb);

    auto c = dwarf_layout::compare(pa, rootA, pb, rootB);
    dumpWitnesses(c);
    TASK_CHECK(c.verdict == Verdict::compatible);
    TASK_CHECK(c.witnesses.empty());
    return 0;
}

static int case_recursive_conflict_propagates() {
    std::string dir = makeTempDir();

    // Same left skeleton as the revocation case.
    DwarfElf a(false, 64);
    Schema sa = registerSchema(a);
    auto cuA = a.beginCU(sa.cu, 8);
    U64 isL = emitBase(a, sa.base, "sint", 4, 5);
    U64 iuL = emitBase(a, sa.base, "uint", 4, 7);
    U64 sl = emitAggStart(a, sa.st, "SignedNode", 16);
    emitMemberLoc(a, sa.mloc, "v", isL, 0, cuA.base);
    std::size_t slNext = 0;
    emitMemberLocPatch(a, sa.mloc, "next", 8, slNext);
    emitAggEnd(a);
    U64 psl = emitPtr(a, sa.ptr, sl, 8, cuA.base);
    patchRef(a, slNext, psl, cuA.base);
    U64 ul = emitAggStart(a, sa.st, "UnsignedNode", 16);
    emitMemberLoc(a, sa.mloc, "v", iuL, 0, cuA.base);
    std::size_t ulNext = 0;
    emitMemberLocPatch(a, sa.mloc, "next", 8, ulNext);
    emitAggEnd(a);
    U64 pul = emitPtr(a, sa.ptr, ul, 8, cuA.base);
    patchRef(a, ulNext, pul, cuA.base);
    U64 rootA = emitAggStart(a, sa.un, "RecUnionL", 8);
    std::size_t p0 = 0, p1 = 0;
    emitMemberLocPatch(a, sa.mloc, "pS", 0, p0);
    emitMemberLocPatch(a, sa.mloc, "pU", 0, p1);
    emitAggEnd(a);
    U64 ptrToSL = emitPtr(a, sa.ptr, sl, 8, cuA.base);
    U64 ptrToUL = emitPtr(a, sa.ptr, ul, 8, cuA.base);
    patchRef(a, p0, ptrToSL, cuA.base);
    patchRef(a, p1, ptrToUL, cuA.base);
    a.endCU(cuA);
    std::string pa = dir + "/prop_a.elf";
    a.writeElf(pa);

    // Right: swapped candidates, but the signed branch's scalar is now an
    // 8-byte signed type (size conflict) and the unsigned branch differs in
    // encoding too, so neither permutation survives the deep check.
    DwarfElf b(false, 64);
    Schema sb = registerSchema(b);
    auto cuB = b.beginCU(sb.cu, 8);
    U64 iuR = emitBase(b, sb.base, "uintR", 4, 7);
    U64 isWideR = emitBase(b, sb.base, "sintWideR", 8, 5);  // size mismatch
    U64 uru = emitAggStart(b, sb.st, "RUnsigned", 16);
    emitMemberLoc(b, sb.mloc, "v", iuR, 0, cuB.base);
    std::size_t uNext = 0;
    emitMemberLocPatch(b, sb.mloc, "next", 8, uNext);
    emitAggEnd(b);
    U64 puRu = emitPtr(b, sb.ptr, uru, 8, cuB.base);
    patchRef(b, uNext, puRu, cuB.base);
    U64 srs = emitAggStart(b, sb.st, "RSignedWide", 24);
    emitMemberLoc(b, sb.mloc, "v", isWideR, 0, cuB.base);
    std::size_t sNext = 0;
    emitMemberLocPatch(b, sb.mloc, "next", 8, sNext);
    emitAggEnd(b);
    U64 psRs = emitPtr(b, sb.ptr, srs, 8, cuB.base);
    patchRef(b, sNext, psRs, cuB.base);
    U64 rootB = emitAggStart(b, sb.un, "RecUnionR", 8);
    std::size_t q0 = 0, q1 = 0;
    emitMemberLocPatch(b, sb.mloc, "pUfirst", 0, q0);
    emitMemberLocPatch(b, sb.mloc, "pSsecond", 0, q1);
    emitAggEnd(b);
    U64 ptrToURu = emitPtr(b, sb.ptr, uru, 8, cuB.base);
    U64 ptrToSRs = emitPtr(b, sb.ptr, srs, 8, cuB.base);
    patchRef(b, q0, ptrToURu, cuB.base);
    patchRef(b, q1, ptrToSRs, cuB.base);
    b.endCU(cuB);
    std::string pb = dir + "/prop_b.elf";
    b.writeElf(pb);

    auto c = dwarf_layout::compare(pa, rootA, pb, rootB);
    dumpWitnesses(c);
    TASK_CHECK(c.verdict == Verdict::incompatible);
    // The shallow union matching must not mask the deep scalar conflict:
    // there is an encoding conflict traceable to the original base DIEs.
    const auto *enc = findReason(c, "encoding");
    TASK_CHECK(enc != nullptr);
    TASK_CHECK(enc->left_die == isL);
    TASK_CHECK(enc->right_die == iuR);  // identity pairing deep branch
    TASK_CHECK(findPath(c, "member[0]") != nullptr);
    TASK_CHECK(findPath(c, ".pointer") != nullptr);
    const auto *mm = findReasonAtPath(c, "member-matching", "root");
    TASK_CHECK(mm != nullptr);
    return 0;
}

static int case_duplicate_members() {
    std::string dir = makeTempDir();

    // A: two distinct member DIEs sharing exactly the same bit coordinate and
    // width (duplicate multiplicity must be preserved).
    DwarfElf a(false, 64);
    Schema sa = registerSchema(a);
    auto cuA = a.beginCU(sa.cu, 8);
    U64 iA = emitBase(a, sa.base, "int", 4, 5);
    U64 rootA = emitAggStart(a, sa.st, "Dup", 4);
    U64 da0 = emitMemberLoc(a, sa.mloc, "a", iA, 0, cuA.base);
    U64 da1 = emitMemberLoc(a, sa.mloc, "b", iA, 0, cuA.base);
    emitAggEnd(a);
    a.endCU(cuA);
    std::string pa = dir + "/dup_a.elf";
    a.writeElf(pa);
    TASK_CHECK(da0 != da1);

    DwarfElf b(false, 64);
    Schema sb = registerSchema(b);
    auto cuB = b.beginCU(sb.cu, 8);
    U64 iB = emitBase(b, sb.base, "int2", 4, 5);
    U64 rootB = emitAggStart(b, sb.st, "Dup2", 4);
    emitMemberLoc(b, sb.mloc, "c", iB, 0, cuB.base);
    emitMemberLoc(b, sb.mloc, "d", iB, 0, cuB.base);
    emitAggEnd(b);
    b.endCU(cuB);
    std::string pb = dir + "/dup_b.elf";
    b.writeElf(pb);

    auto ok = dwarf_layout::compare(pa, rootA, pb, rootB);
    dumpWitnesses(ok);
    TASK_CHECK(ok.verdict == Verdict::compatible);

    // B': one duplicate at coord 0 plus one at coord 4: same member count
    // but the layout-key multiset differs.
    DwarfElf bad(false, 64);
    Schema sbd = registerSchema(bad);
    auto cuD = bad.beginCU(sbd.cu, 8);
    U64 iD = emitBase(bad, sbd.base, "int", 4, 5);
    U64 rootD = emitAggStart(bad, sbd.st, "DupBad", 8);
    U64 db0 = emitMemberLoc(bad, sbd.mloc, "x", iD, 0, cuD.base);
    U64 db1 = emitMemberLoc(bad, sbd.mloc, "y", iD, 4, cuD.base);
    emitAggEnd(bad);
    bad.endCU(cuD);
    std::string pd = dir + "/dup_bad.elf";
    bad.writeElf(pd);

    auto ne = dwarf_layout::compare(pa, rootA, pd, rootD);
    dumpWitnesses(ne);
    TASK_CHECK(ne.verdict == Verdict::incompatible);
    const auto *br = findReason(ne, "bit-range");
    TASK_CHECK(br != nullptr);
    const auto *mm = findReason(ne, "member-matching");
    TASK_CHECK(mm != nullptr);
    TASK_CHECK(mm->reason.find("key(coord=0,width=32) left=[0,1]") !=
               std::string::npos);
    TASK_CHECK(mm->reason.find("key(coord=32,width=32) left=[] right=[1]") !=
               std::string::npos);
    TASK_CHECK(db0 != db1);
    return 0;
}

static int case_bitfield_endian_equivalence() {
    std::string dir = makeTempDir();

    // Logical layout: f0 @bit0 w1, f1 @bit1 w3, f2 @bit4 w4 inside a 32-bit
    // storage word whose type is unsigned 4-byte.
    // Little-endian legacy encoding: bit_offset = 32 - coord - width.
    DwarfElf le(false, 64);
    Schema sle = registerSchema(le);
    auto cuLE = le.beginCU(sle.cu, 8);
    U64 uLE = emitBase(le, sle.base, "u32", 4, 7);
    U64 rootLE = emitAggStart(le, sle.st, "BF_LE", 4);
    emitBitOld(le, sle.mbitOld, "f0", uLE, 0, 31, 1, cuLE.base);
    emitBitOld(le, sle.mbitOld, "f1", uLE, 0, 28, 3, cuLE.base);
    U64 f2 = emitBitOld(le, sle.mbitOld, "f2", uLE, 0, 24, 4, cuLE.base);
    emitAggEnd(le);
    le.endCU(cuLE);
    std::string pLE = dir + "/bf_le.elf";
    le.writeElf(pLE);

    // Big-endian legacy encoding: coord = location*8 + bit_offset.
    DwarfElf be(true, 64);
    Schema sbe = registerSchema(be);
    auto cuBE = be.beginCU(sbe.cu, 8);
    U64 uBE = emitBase(be, sbe.base, "u32be", 4, 7);
    U64 rootBE = emitAggStart(be, sbe.st, "BF_BE", 4);
    emitBitOld(be, sbe.mbitOld, "f0", uBE, 0, 0, 1, cuBE.base);
    emitBitOld(be, sbe.mbitOld, "f1", uBE, 0, 1, 3, cuBE.base);
    emitBitOld(be, sbe.mbitOld, "f2", uBE, 0, 4, 4, cuBE.base);
    emitAggEnd(be);
    be.endCU(cuBE);
    std::string pBE = dir + "/bf_be.elf";
    be.writeElf(pBE);

    // New-style DWARF4 data_bit_offset encoding on a little-endian ELF32.
    DwarfElf nw(false, 32);
    Schema snw = registerSchema(nw);
    auto cuNW = nw.beginCU(snw.cu, 4);
    U64 uNW = emitBase(nw, snw.base, "u32n", 4, 7);
    U64 rootNW = emitAggStart(nw, snw.st, "BF_NEW", 4);
    emitBitNew(nw, snw.mbitNew, "f0", uNW, 0, 1, cuNW.base);
    emitBitNew(nw, snw.mbitNew, "f1", uNW, 1, 3, cuNW.base);
    emitBitNew(nw, snw.mbitNew, "f2", uNW, 4, 4, cuNW.base);
    emitAggEnd(nw);
    nw.endCU(cuNW);
    std::string pNW = dir + "/bf_new32.elf";
    nw.writeElf(pNW);

    auto leBe = dwarf_layout::compare(pLE, rootLE, pBE, rootBE);
    dumpWitnesses(leBe);
    TASK_CHECK(leBe.verdict == Verdict::compatible);
    TASK_CHECK(leBe.witnesses.empty());

    auto leNew = dwarf_layout::compare(pLE, rootLE, pNW, rootNW);
    TASK_CHECK(leNew.verdict == Verdict::compatible);

    auto beNew = dwarf_layout::compare(pBE, rootBE, pNW, rootNW);
    TASK_CHECK(beNew.verdict == Verdict::compatible);

    // Changed width for f2 (logical width 5 at the same coordinate): the
    // encodings are otherwise identical, so this must be a bit-range conflict
    // traced to the two member DIEs.
    DwarfElf wide(false, 64);
    Schema sw = registerSchema(wide);
    auto cuW = wide.beginCU(sw.cu, 8);
    U64 uW = emitBase(wide, sw.base, "u32w", 4, 7);
    U64 rootW = emitAggStart(wide, sw.st, "BF_WIDE", 4);
    emitBitOld(wide, sw.mbitOld, "f0", uW, 0, 31, 1, cuW.base);
    emitBitOld(wide, sw.mbitOld, "f1", uW, 0, 28, 3, cuW.base);
    U64 f2w = emitBitOld(wide, sw.mbitOld, "f2", uW, 0, 23, 5, cuW.base);
    emitAggEnd(wide);
    wide.endCU(cuW);
    std::string pW = dir + "/bf_wide.elf";
    wide.writeElf(pW);

    auto changed = dwarf_layout::compare(pLE, rootLE, pW, rootW);
    dumpWitnesses(changed);
    TASK_CHECK(changed.verdict == Verdict::incompatible);
    // Locate the width conflict on the exact f2 member DIE pair rather than
    // any cross-candidate bit-range note.
    const dwarf_layout::Witness *br = nullptr;
    for (const auto &w : changed.witnesses) {
        if (w.reason.find("bit-range") != std::string::npos &&
            w.left_die == f2 && w.right_die == f2w) {
            br = &w;
            break;
        }
    }
    TASK_CHECK(br != nullptr);
    TASK_CHECK(br->reason.find("bit width mismatch") != std::string::npos);
    TASK_CHECK(findPath(changed, "member[2]") != nullptr);
    return 0;
}

// ---------------------------------------------------------------------------
// Uncertainty group: unknowns vs definite conflicts, unsupported features,
// and error recovery.
// ---------------------------------------------------------------------------

static int case_unknown_sidebranch_priority() {
    std::string dir = makeTempDir();

    // A: member 0 is a definite signed 32-bit scalar at coord 0; member 1 is
    // a new-style bitfield (concrete coordinate/width) whose target is a
    // forward-declared struct (unknown).
    DwarfElf a(false, 64);
    Schema sa = registerSchema(a);
    auto cuA = a.beginCU(sa.cu, 8);
    U64 iA = emitBase(a, sa.base, "sint", 4, 5);
    U64 ghostA = emitDeclStruct(a, sa.stdecl, "GhostA");
    U64 rootA = emitAggStart(a, sa.st, "HasUnknown", 16);
    U64 m0a = emitMemberLoc(a, sa.mloc, "good", iA, 0, cuA.base);
    U64 m1a = emitBitNew(a, sa.mbitNew, "shadow", ghostA, 64, 16, cuA.base);
    emitAggEnd(a);
    a.endCU(cuA);
    std::string pa = dir + "/unk_pri_a.elf";
    a.writeElf(pa);

    // B: same layout skeleton, but member 0 targets an unsigned 32-bit type
    // (definite encoding conflict) and member 1 is another unknown decl.
    DwarfElf b(false, 64);
    Schema sb = registerSchema(b);
    auto cuB = b.beginCU(sb.cu, 8);
    U64 jB = emitBase(b, sb.base, "uint", 4, 7);
    U64 ghostB = emitDeclStruct(b, sb.stdecl, "GhostB");
    U64 rootB = emitAggStart(b, sb.st, "HasUnknownB", 16);
    U64 m0b = emitMemberLoc(b, sb.mloc, "good", jB, 0, cuB.base);
    U64 m1b = emitBitNew(b, sb.mbitNew, "shadow", ghostB, 64, 16, cuB.base);
    emitAggEnd(b);
    b.endCU(cuB);
    std::string pb = dir + "/unk_pri_b.elf";
    b.writeElf(pb);
    TASK_CHECK(m0a != m0b && m1a != m1b);

    auto c = dwarf_layout::compare(pa, rootA, pb, rootB);
    dumpWitnesses(c);
    // Definite incompatibility must win over the unknown side branch.
    TASK_CHECK(c.verdict == Verdict::incompatible);
    const auto *enc = findReason(c, "encoding");
    TASK_CHECK(enc != nullptr);
    TASK_CHECK(enc->left_die == iA && enc->right_die == jB);
    TASK_CHECK(findPath(c, "member[0]") != nullptr);
    // The unknown branch is still evidenced, not silently dropped.
    TASK_CHECK(findReason(c, "unknown") != nullptr);
    return 0;
}

static int case_unknown_blocks_proof() {
    std::string dir = makeTempDir();

    DwarfElf a(false, 64);
    Schema sa = registerSchema(a);
    auto cuA = a.beginCU(sa.cu, 8);
    U64 iA = emitBase(a, sa.base, "sint", 4, 5);
    U64 ghostA = emitDeclStruct(a, sa.stdecl, "GhostA");
    U64 rootA = emitAggStart(a, sa.st, "NeedsGhost", 16);
    emitMemberLoc(a, sa.mloc, "good", iA, 0, cuA.base);
    U64 m1a = emitBitNew(a, sa.mbitNew, "shadow", ghostA, 64, 16, cuA.base);
    emitAggEnd(a);
    a.endCU(cuA);
    std::string pa = dir + "/unk_block_a.elf";
    a.writeElf(pa);

    // B: identical known member; the shadow member targets a known 16-bit
    // unsigned base with the same coordinate/width.  The A side is still an
    // undefined type, so no complete proof exists.
    DwarfElf b(false, 64);
    Schema sb = registerSchema(b);
    auto cuB = b.beginCU(sb.cu, 8);
    U64 iB = emitBase(b, sb.base, "sint", 4, 5);
    U64 uB = emitBase(b, sb.base, "u16", 2, 7);
    U64 rootB = emitAggStart(b, sb.st, "NeedsGhostB", 16);
    emitMemberLoc(b, sb.mloc, "good", iB, 0, cuB.base);
    U64 m1b = emitBitNew(b, sb.mbitNew, "shadow", uB, 64, 16, cuB.base);
    emitAggEnd(b);
    b.endCU(cuB);
    std::string pb = dir + "/unk_block_b.elf";
    b.writeElf(pb);
    TASK_CHECK(m1a != m1b);

    auto c = dwarf_layout::compare(pa, rootA, pb, rootB);
    dumpWitnesses(c);
    TASK_CHECK(c.verdict == Verdict::indeterminate);
    TASK_CHECK(!c.witnesses.empty());
    const auto *u = findReason(c, "unknown");
    TASK_CHECK(u != nullptr);
    TASK_CHECK(findPath(c, "member[1]") != nullptr);
    TASK_CHECK(u->left_die == ghostA);

    // Unknown against an undefined declaration on both sides is also
    // indeterminate, never compatible and never zero-sized.
    DwarfElf b2(false, 64);
    Schema s2 = registerSchema(b2);
    auto cu2 = b2.beginCU(s2.cu, 8);
    U64 i2 = emitBase(b2, s2.base, "sint", 4, 5);
    U64 ghostB2 = emitDeclStruct(b2, s2.stdecl, "GhostB2");
    U64 rootB2 = emitAggStart(b2, s2.st, "NeedsGhost2", 16);
    emitMemberLoc(b2, s2.mloc, "good", i2, 0, cu2.base);
    emitBitNew(b2, s2.mbitNew, "shadow", ghostB2, 64, 16, cu2.base);
    emitAggEnd(b2);
    b2.endCU(cu2);
    std::string pb2 = dir + "/unk_block_b2.elf";
    b2.writeElf(pb2);
    auto c2 = dwarf_layout::compare(pa, rootA, pb2, rootB2);
    TASK_CHECK(c2.verdict == Verdict::indeterminate);
    return 0;
}

static int case_unsupported_tag_and_expr() {
    std::string dir = makeTempDir();

    // Root is an enumeration type: a legal tag outside the supported set.
    DwarfElf e(false, 64);
    Schema se = registerSchema(e);
    auto cuE = e.beginCU(se.cu, 8);
    U64 rootE = emitEnum(e, se.en, "Color", 4);
    e.endCU(cuE);
    std::string pe = dir + "/enum.elf";
    e.writeElf(pe);

    DwarfElf b(false, 64);
    Schema sb = registerSchema(b);
    auto cuB = b.beginCU(sb.cu, 8);
    U64 iB = emitBase(b, sb.base, "int", 4, 5);
    U64 rootB = emitBase(b, sb.base, "plain", 4, 5);
    (void)rootB;
    b.endCU(cuB);
    std::string pb = dir + "/base_only.elf";
    b.writeElf(pb);

    auto c = dwarf_layout::compare(pe, rootE, pb, iB);
    dumpWitnesses(c);
    TASK_CHECK(c.verdict == Verdict::indeterminate);
    TASK_CHECK(findReason(c, "unsupported") != nullptr ||
               findReason(c, "unknown") != nullptr);

    // A member whose location is a runtime expression: coordinate cannot be
    // normalized -> indeterminate rather than a guessed offset.
    DwarfElf x(false, 64);
    Schema sx = registerSchema(x);
    auto cuX = x.beginCU(sx.cu, 8);
    U64 iX = emitBase(x, sx.base, "int", 4, 5);
    U64 rootX = emitAggStart(x, sx.st, "ExprMember", 8);
    emitExprMember(x, sx.mexpr, "dyn", iX, cuX.base);
    emitAggEnd(x);
    x.endCU(cuX);
    std::string px = dir + "/expr.elf";
    x.writeElf(px);

    auto c2 = dwarf_layout::compare(px, rootX, px, rootX);
    dumpWitnesses(c2);
    TASK_CHECK(c2.verdict == Verdict::indeterminate);
    TASK_CHECK(findReason(c2, "unsupported") != nullptr ||
               findReason(c2, "unknown") != nullptr);
    return 0;
}

static int case_corrupt_input_recovery() {
    std::string dir = makeTempDir();

    // ELF with a member type reference pointing far outside .debug_info.
    DwarfElf bad(false, 64);
    Schema sb = registerSchema(bad);
    auto cuB = bad.beginCU(sb.cu, 8);
    U64 rootBad = emitAggStart(bad, sb.st, "Corrupt", 8);
    std::size_t rp = 0;
    U64 badMember = emitMemberLocPatch(bad, sb.mloc, "m", 0, rp);
    emitAggEnd(bad);
    bad.endCU(cuB);
    bad.patch32(rp, 0x00012345);  // dangling ref
    std::string pBad = dir + "/corrupt_ref.elf";
    bad.writeElf(pBad);

    std::ostringstream hexMember;
    hexMember << std::hex << badMember;
    std::string memberHex = "0x" + hexMember.str();

    std::string msg;
    bool threw = throwsRuntime(
        [&]() { dwarf_layout::compare(pBad, rootBad, pBad, rootBad); }, &msg);
    std::cout << "    corrupt-ref message: " << msg << "\n";
    TASK_CHECK(threw);
    // The error names the ELF, the query root (via the compare wrapper) and
    // the DIE that carried the broken reference.
    TASK_CHECK(msg.find("corrupt_ref.elf") != std::string::npos);
    TASK_CHECK(msg.find(std::to_string(rootBad)) != std::string::npos);
    TASK_CHECK(msg.find(memberHex) != std::string::npos);
    TASK_CHECK(msg.find("FORM_OFFSET_BAD") != std::string::npos);

    // Bad root offset on an otherwise valid ELF.
    std::string good = dir + "/good.elf";
    fixture::write(good);
    std::string msg2;
    bool threw2 = throwsRuntime(
        [&]() { dwarf_layout::compare(good, 999999, good, 20); }, &msg2);
    std::cout << "    bad-root message: " << msg2 << "\n";
    TASK_CHECK(threw2);
    TASK_CHECK(msg2.find("999999") != std::string::npos);

    // Missing file.
    bool threw3 = throwsRuntime(
        [&]() {
            dwarf_layout::compare(dir + "/does_not_exist.elf", 0,
                                  good, 20);
        },
        &msg2);
    TASK_CHECK(threw3);

    // Repeated failing queries do not pollute later normal comparisons.
    throwsRuntime([&]() {
        dwarf_layout::compare(pBad, rootBad, pBad, rootBad);
    });
    auto recovered = dwarf_layout::compare(good, 20, good, 20);
    dumpWitnesses(recovered);
    TASK_CHECK(recovered.verdict == Verdict::compatible);

    // And the corrupt file still fails again deterministically.
    bool threw4 = throwsRuntime(
        [&]() { dwarf_layout::compare(pBad, rootBad, pBad, rootBad); });
    TASK_CHECK(threw4);
    return 0;
}

// Pure by-value cycles, alias cycles and layout arithmetic overflow are format
// errors with source attribution; they must throw (never yield a verdict) and
// must not poison the next normal query.
static int case_malformed_cycles_and_arithmetic() {
    std::string dir = makeTempDir();

    // 1) Struct whose member embeds the same struct directly (no pointer).
    DwarfElf cyc(false, 64);
    Schema sc = registerSchema(cyc);
    auto cuC = cyc.beginCU(sc.cu, 8);
    U64 rootC = emitAggStart(cyc, sc.st, "SelfCycle", 8);
    std::size_t cycRef = 0;
    U64 memC = emitMemberLocPatch(cyc, sc.mloc, "self", 0, cycRef);
    emitAggEnd(cyc);
    cyc.endCU(cuC);
    cyc.patch32(cycRef, static_cast<U32>(rootC - cuC.base));
    std::string pCyc = dir + "/value_cycle.elf";
    cyc.writeElf(pCyc);

    std::string msg;
    bool tCyc = throwsRuntime(
        [&]() { dwarf_layout::compare(pCyc, rootC, pCyc, rootC); }, &msg);
    std::cout << "    value-cycle message: " << msg << "\n";
    TASK_CHECK(tCyc);
    TASK_CHECK(msg.find("value_cycle.elf") != std::string::npos);
    TASK_CHECK(msg.find("by-value") != std::string::npos);
    {
        std::ostringstream hx;
        hx << std::hex << rootC;
        TASK_CHECK(msg.find("0x" + hx.str()) != std::string::npos);
    }
    TASK_CHECK(memC != 0);

    // 2) Two typedefs pointing at each other: an alias cycle.
    DwarfElf ac(false, 64);
    Schema sac = registerSchema(ac);
    auto cuA = ac.beginCU(sac.cu, 8);
    U64 td1 = static_cast<U64>(ac.here());
    ac.w8(sac.td);
    ac.cstr("T1");
    std::size_t p1 = ac.here();
    ac.w32(0);
    U64 td2 = static_cast<U64>(ac.here());
    ac.w8(sac.td);
    ac.cstr("T2");
    std::size_t p2 = ac.here();
    ac.w32(0);
    ac.endCU(cuA);
    ac.patch32(p1, static_cast<U32>(td2 - cuA.base));
    ac.patch32(p2, static_cast<U32>(td1 - cuA.base));
    std::string pAc = dir + "/alias_cycle.elf";
    ac.writeElf(pAc);
    bool tAlias = throwsRuntime(
        [&]() { dwarf_layout::compare(pAc, td1, pAc, td1); }, &msg);
    std::cout << "    alias-cycle message: " << msg << "\n";
    TASK_CHECK(tAlias);
    TASK_CHECK(msg.find("cyclic typedef/qualifier") != std::string::npos);

    // 3) Bit width larger than the storage unit.
    DwarfElf bb(false, 64);
    Schema sb = registerSchema(bb);
    auto cuB = bb.beginCU(sb.cu, 8);
    U64 uB = emitBase(bb, sb.base, "u32", 4, 7);
    U64 rootBB = emitAggStart(bb, sb.st, "BadBitWidth", 4);
    U64 memBig = emitBitOld(bb, sb.mbitOld, "big", uB, 0, 0, 200, cuB.base);
    emitAggEnd(bb);
    bb.endCU(cuB);
    std::string pBB = dir + "/bit_overflow.elf";
    bb.writeElf(pBB);
    bool tBit = throwsRuntime(
        [&]() { dwarf_layout::compare(pBB, rootBB, pBB, rootBB); }, &msg);
    std::cout << "    bit-width message: " << msg << "\n";
    TASK_CHECK(tBit);
    TASK_CHECK(msg.find("bit_size exceeds storage unit") !=
               std::string::npos);
    {
        std::ostringstream hx;
        hx << std::hex << memBig;
        TASK_CHECK(msg.find("0x" + hx.str()) != std::string::npos);
    }

    // 4) Member bit range beyond the container size (coordinate arithmetic).
    DwarfElf ov(false, 64);
    Schema so = registerSchema(ov);
    auto cuO = ov.beginCU(so.cu, 8);
    U64 uO = emitBase(ov, so.base, "u32", 4, 7);
    U64 rootO = emitAggStart(ov, so.st, "RangeOverflow", 4);
    U64 memOver = emitBitNew(ov, so.mbitNew, "far", uO, 250, 1, cuO.base);
    emitAggEnd(ov);
    ov.endCU(cuO);
    std::string pOv = dir + "/range_overflow.elf";
    ov.writeElf(pOv);
    bool tRange = throwsRuntime(
        [&]() { dwarf_layout::compare(pOv, rootO, pOv, rootO); }, &msg);
    std::cout << "    range-overflow message: " << msg << "\n";
    TASK_CHECK(tRange);
    TASK_CHECK(msg.find("exceeds enclosing aggregate") != std::string::npos);
    TASK_CHECK(memOver != 0);

    // 5) A normal comparison after all the failures still works.
    std::string good = dir + "/good.elf";
    fixture::write(good);
    auto recovered = dwarf_layout::compare(good, 20, good, 20);
    TASK_CHECK(recovered.verdict == Verdict::compatible);
    return 0;
}

const struct task_case task_cases[] = {
    {"Relations", "fixed_fixture", case_fixed_fixture},
    {"Relations", "renamed_reordered_layout", case_renamed_reordered},
    {"Relations", "alias_qualifier_transparent", case_alias_qualifier},
    {"Relations", "array_dimension_shapes", case_array_shapes},
    {"Relations", "same_cu_and_cross_cu_refs", case_cross_cu_refs},
    {"Relations", "recursive_single_vs_alternating",
     case_recursive_alternation},

    {"Matching", "anonymous_union_swapped_candidates",
     case_union_swapped_candidates},
    {"Matching", "union_no_solution_candidate_sets",
     case_union_no_solution_sets},
    {"Matching", "recursive_candidate_revocation",
     case_recursive_candidate_revocation},
    {"Matching", "recursive_deep_conflict_propagates",
     case_recursive_conflict_propagates},
    {"Matching", "duplicate_member_multiplicity", case_duplicate_members},
    {"Matching", "endian_bitfield_equivalence",
     case_bitfield_endian_equivalence},

    {"Uncertainty", "unknown_sidebranch_priority",
     case_unknown_sidebranch_priority},
    {"Uncertainty", "unknown_blocks_proof", case_unknown_blocks_proof},
    {"Uncertainty", "unsupported_tag_and_expression",
     case_unsupported_tag_and_expr},
    {"Uncertainty", "corrupt_input_throws_and_recovers",
     case_corrupt_input_recovery},
    {"Uncertainty", "malformed_cycles_and_arithmetic",
     case_malformed_cycles_and_arithmetic},
};

const std::size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
