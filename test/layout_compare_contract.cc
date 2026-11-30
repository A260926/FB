// Contract tests for dwarf_layout::compare.
//
// Each test hand-builds a small, linked, code-free ELF64 DWARF4 object so the
// expectations are independent of any compiler, system flags or type names.
// The builder supports both byte orders, multiple CUs, ref4/ref_addr and both
// old- and new-style bitfield encodings.
#include "layout_compare.hh"
#include "check.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

// The contract test is built without libdwarf's include path, so the small set
// of DWARF4 constants it needs to synthesize objects lives here.
namespace dwarfconst {
constexpr unsigned DW_TAG_array_type = 0x01;
constexpr unsigned DW_TAG_compile_unit = 0x11;
constexpr unsigned DW_TAG_member = 0x0d;
constexpr unsigned DW_TAG_pointer_type = 0x0f;
constexpr unsigned DW_TAG_structure_type = 0x13;
constexpr unsigned DW_TAG_typedef = 0x16;
constexpr unsigned DW_TAG_union_type = 0x17;
constexpr unsigned DW_TAG_subrange_type = 0x21;
constexpr unsigned DW_TAG_base_type = 0x24;
constexpr unsigned DW_TAG_const_type = 0x26;
constexpr unsigned DW_TAG_volatile_type = 0x35;
constexpr unsigned DW_TAG_restrict_type = 0x37;

constexpr unsigned DW_AT_name = 0x03;
constexpr unsigned DW_AT_byte_size = 0x0b;
constexpr unsigned DW_AT_bit_offset = 0x0c;
constexpr unsigned DW_AT_bit_size = 0x0d;
constexpr unsigned DW_AT_lower_bound = 0x22;
constexpr unsigned DW_AT_upper_bound = 0x2f;
constexpr unsigned DW_AT_count = 0x37;
constexpr unsigned DW_AT_data_member_location = 0x38;
constexpr unsigned DW_AT_encoding = 0x3e;
constexpr unsigned DW_AT_declaration = 0x3c;
constexpr unsigned DW_AT_type = 0x49;
constexpr unsigned DW_AT_data_bit_offset = 0x6b;

constexpr unsigned DW_FORM_string = 0x08;
constexpr unsigned DW_FORM_data1 = 0x0b;
constexpr unsigned DW_FORM_data2 = 0x05;
constexpr unsigned DW_FORM_data4 = 0x06;
constexpr unsigned DW_FORM_data8 = 0x07;
constexpr unsigned DW_FORM_flag = 0x0c;
constexpr unsigned DW_FORM_sdata = 0x0d;
constexpr unsigned DW_FORM_udata = 0x0f;
constexpr unsigned DW_FORM_ref_addr = 0x10;
constexpr unsigned DW_FORM_ref4 = 0x13;
constexpr unsigned DW_FORM_exprloc = 0x18;

constexpr unsigned DW_ATE_signed = 0x05;
constexpr unsigned DW_ATE_unsigned = 0x07;
// Vendor-specific tags: guaranteed outside the standard set, so they exercise
// the "legal but unsupported" path without colliding with DW_TAG_type_unit.
constexpr unsigned DW_TAG_unknown_a = 0x4080;
constexpr unsigned DW_TAG_unknown_b = 0x4081;
} // namespace dwarfconst
using namespace dwarfconst;

namespace {

using dwarf_layout::Comparison;
using dwarf_layout::Verdict;

// ---------------- minimal DWARF4 / ELF64 writer ----------------

struct Attr {
    unsigned name = 0, form = 0;
    std::uint64_t num = 0;
    std::string text;
    std::string ref; // target DIE label for reference forms
};
Attr aString(unsigned name, std::string s) {
    return Attr{name, DW_FORM_string, 0, std::move(s), {}};
}
Attr aU1(unsigned name, std::uint64_t v) { return Attr{name, DW_FORM_data1, v}; }
Attr aU4(unsigned name, std::uint64_t v) { return Attr{name, DW_FORM_data4, v}; }
Attr aUleb(unsigned name, std::uint64_t v) {
    return Attr{name, DW_FORM_udata, v};
}
Attr aSleb(unsigned name, std::int64_t v) {
    return Attr{name, DW_FORM_sdata, static_cast<std::uint64_t>(v)};
}
Attr aFlag(unsigned name, bool v) {
    return Attr{name, DW_FORM_flag, static_cast<std::uint64_t>(v ? 1 : 0)};
}
Attr aRef4(unsigned name, std::string label) {
    return Attr{name, DW_FORM_ref4, 0, {}, std::move(label)};
}
Attr aRefAddr(unsigned name, std::string label) {
    return Attr{name, DW_FORM_ref_addr, 0, {}, std::move(label)};
}
Attr aExpr(unsigned name, std::vector<unsigned char> bytes) {
    std::uint64_t packed = 0;
    for (unsigned char b : bytes)
        packed = (packed << 8) | b;
    Attr at{name, DW_FORM_exprloc, packed};
    at.text.assign(bytes.begin(), bytes.end());
    return at;
}

void uleb(std::vector<unsigned char> &v, std::uint64_t x) {
    do {
        unsigned char b = x & 0x7f;
        x >>= 7;
        if (x)
            b |= 0x80;
        v.push_back(b);
    } while (x);
}
void sleb(std::vector<unsigned char> &v, std::int64_t x) {
    bool more = true;
    while (more) {
        unsigned char b = x & 0x7f;
        x >>= 7;
        bool sign = b & 0x40;
        if ((x == 0 && !sign) || (x == -1 && sign))
            more = false;
        else
            b |= 0x80;
        v.push_back(b);
    }
}

class DwarfBuilder {
public:
    explicit DwarfBuilder(bool big_endian) : big_(big_endian) {}

    void beginUnit() {
        cu_base_ = info_.size();
        for (int i = 0; i < 11; ++i)
            info_.push_back(0); // unit_length, version, abbrev_off, addr_size
        // Every unit starts with a children-bearing DW_TAG_compile_unit.
        die("", DW_TAG_compile_unit, true, {});
    }

    std::uint64_t die(const std::string &label, unsigned tag, bool children,
                      std::vector<Attr> attrs) {
        std::uint64_t off = info_.size();
        if (!label.empty())
            labels_[label] = off;
        unsigned code = intern(tag, children, attrs);
        uleb(info_, code);
        for (const Attr &a : attrs)
            writeAttr(a);
        return off;
    }

    void endChildren() { info_.push_back(0); }

    void endUnit() {
        endChildren(); // close the compile_unit DIE
        std::uint32_t length =
            static_cast<std::uint32_t>(info_.size() - cu_base_ - 4);
        putN(info_, cu_base_, length, 4);
        putN(info_, cu_base_ + 4, 4, 2);       // DWARF version 4
        putN(info_, cu_base_ + 6, 0, 4);       // debug_abbrev_offset
        info_[cu_base_ + 10] = 8;              // address size
    }

    std::uint64_t offset(const std::string &label) const {
        return labels_.at(label);
    }

    void write(const std::string &path) {
        patchRefs();
        abbrev_.push_back(0); // null abbreviation code terminates the table
        std::vector<unsigned char> shstr;
        shstr.push_back(0);
        auto nameOff = [&](const std::string &s) {
            auto off = static_cast<std::uint32_t>(shstr.size());
            shstr.insert(shstr.end(), s.begin(), s.end());
            shstr.push_back(0);
            return off;
        };
        std::uint32_t n_shstr = nameOff(".shstrtab");
        std::uint32_t n_ab = nameOff(".debug_abbrev");
        std::uint32_t n_info = nameOff(".debug_info");

        std::vector<unsigned char> out(64, 0);
        static const unsigned char magic[4] = {0x7f, 'E', 'L', 'F'};
        std::memcpy(out.data(), magic, 4);
        out[4] = 2; // ELFCLASS64
        out[5] = big_ ? 2 : 1;
        out[6] = 1;
        putN(out, 16, 2, 2);                    // ET_EXEC
        putN(out, 18, big_ ? 20 : 62, 2);      // e_machine
        putN(out, 20, 1, 4);                   // e_version
        putN(out, 52, 64, 2);                  // e_ehsize
        putN(out, 58, 64, 2);                  // e_shentsize
        putN(out, 60, 4, 2);                   // e_shnum
        putN(out, 62, 1, 2);                   // e_shstrndx

        struct Sec {
            std::uint32_t name;
            unsigned type;
            const std::vector<unsigned char> *data;
        };
        std::vector<Sec> secs{{n_shstr, 3, &shstr},
                              {n_ab, 1, &abbrev_},
                              {n_info, 1, &info_}};
        std::uint64_t offsets[3], sizes[3];
        for (int i = 0; i < 3; ++i) {
            while (out.size() % 8)
                out.push_back(0);
            offsets[i] = out.size();
            out.insert(out.end(), secs[i].data->begin(),
                       secs[i].data->end());
            sizes[i] = secs[i].data->size();
        }
        while (out.size() % 8)
            out.push_back(0);
        std::uint64_t shoff = out.size();
        putN(out, 40, shoff, 8);
        out.resize(shoff + 4 * 64, 0);
        for (int i = 0; i < 3; ++i) {
            std::uint64_t h = shoff + static_cast<std::uint64_t>(i + 1) * 64;
            putN(out, h + 0, secs[i].name, 4);
            putN(out, h + 4, secs[i].type, 4);
            putN(out, h + 24, offsets[i], 8);
            putN(out, h + 32, sizes[i], 8);
            putN(out, h + 48, 1, 8); // sh_addralign
        }
        std::ofstream f(path, std::ios::binary);
        f.write(reinterpret_cast<const char *>(out.data()),
                static_cast<std::ptrdiff_t>(out.size()));
        if (!f)
            throw std::runtime_error("cannot write test ELF " + path);
    }

private:
    struct Patch {
        std::uint64_t pos;
        unsigned form;
        std::string label;
        std::uint64_t cu_die_base;
    };
    bool big_;
    std::vector<unsigned char> info_, abbrev_;
    std::map<std::string, std::uint64_t> labels_;
    std::map<std::vector<std::uint64_t>, unsigned> abbrev_codes_;
    std::vector<Patch> patches_;
    std::uint64_t cu_base_ = 0;
    unsigned next_code_ = 1;

    void putN(std::vector<unsigned char> &v, std::uint64_t at,
              std::uint64_t x, unsigned n) const {
        for (unsigned i = 0; i < n; ++i) {
            unsigned shift = big_ ? (n - 1 - i) * 8 : i * 8;
            v.at(at + i) = static_cast<unsigned char>(x >> shift);
        }
    }
    void appendN(std::vector<unsigned char> &v, std::uint64_t x,
                 unsigned n) {
        std::uint64_t at = v.size();
        v.resize(at + n);
        putN(v, at, x, n);
    }

    unsigned intern(unsigned tag, bool children,
                    const std::vector<Attr> &attrs) {
        std::vector<std::uint64_t> key{
            static_cast<std::uint64_t>(tag),
            static_cast<std::uint64_t>(children ? 1 : 0)};
        for (const Attr &a : attrs) {
            key.push_back(a.name);
            key.push_back(a.form);
        }
        auto it = abbrev_codes_.find(key);
        if (it != abbrev_codes_.end())
            return it->second;
        unsigned code = next_code_++;
        uleb(abbrev_, code);
        uleb(abbrev_, tag);
        abbrev_.push_back(children ? 1 : 0);
        for (const Attr &a : attrs) {
            uleb(abbrev_, a.name);
            uleb(abbrev_, a.form);
        }
        abbrev_.push_back(0);
        abbrev_.push_back(0);
        abbrev_codes_[key] = code;
        return code;
    }

    void writeAttr(const Attr &a) {
        switch (a.form) {
        case DW_FORM_string:
            info_.insert(info_.end(), a.text.begin(), a.text.end());
            info_.push_back(0);
            break;
        case DW_FORM_data1:
            info_.push_back(static_cast<unsigned char>(a.num));
            break;
        case DW_FORM_data2:
            appendN(info_, a.num, 2);
            break;
        case DW_FORM_data4:
            appendN(info_, a.num, 4);
            break;
        case DW_FORM_data8:
            appendN(info_, a.num, 8);
            break;
        case DW_FORM_flag:
            info_.push_back(static_cast<unsigned char>(a.num));
            break;
        case DW_FORM_udata:
            uleb(info_, a.num);
            break;
        case DW_FORM_sdata:
            sleb(info_, static_cast<std::int64_t>(a.num));
            break;
        case DW_FORM_ref4:
            // ref4 is relative to the start of the CU header, not the CU DIE.
            patches_.push_back({info_.size(), a.form, a.ref, cu_base_});
            appendN(info_, 0, 4);
            break;
        case DW_FORM_ref_addr:
            // DWARF4 ref_addr follows the section offset size (4 for DWARF32).
            patches_.push_back({info_.size(), a.form, a.ref, 0});
            appendN(info_, 0, 4);
            break;
        case DW_FORM_exprloc:
            uleb(info_, a.text.size());
            info_.insert(info_.end(), a.text.begin(), a.text.end());
            break;
        default:
            throw std::runtime_error("unsupported test form");
        }
    }

    void patchRefs() {
        for (const Patch &p : patches_) {
            std::uint64_t target = labels_.at(p.label);
            if (p.form == DW_FORM_ref4)
                target -= p.cu_die_base;
            // Both ref4 and ref_addr are 4 bytes in DWARF32 here.
            putN(info_, p.pos, target, 4);
        }
    }
};

// ---------------- reusable type fragments ----------------

void baseType(DwarfBuilder &b, const std::string &label,
              const std::string &name, std::uint64_t size,
              std::uint64_t encoding) {
    b.die(label, DW_TAG_base_type, false,
          {aString(DW_AT_name, name), aU1(DW_AT_encoding, encoding),
           aU1(DW_AT_byte_size, size)});
}

void ptrType(DwarfBuilder &b, const std::string &label,
             const std::string &target, std::uint64_t size, bool ref_addr) {
    b.die(label, DW_TAG_pointer_type, false,
          {aU1(DW_AT_byte_size, size),
           ref_addr ? aRefAddr(DW_AT_type, target)
                    : aRef4(DW_AT_type, target)});
}

std::vector<Attr> plainMember(const std::string &type,
                              std::int64_t location) {
    return {aSleb(DW_AT_data_member_location, location),
            aRef4(DW_AT_type, type)};
}

std::string uniqueFile(const char *tag) {
    static unsigned counter = 0;
    return std::string(".task-build/ct-") + tag + "-" +
           std::to_string(counter++) + ".elf";
}

bool hasReason(const Comparison &c, const char *needle) {
    for (const auto &w : c.witnesses)
        if (w.reason.find(needle) != std::string::npos)
            return true;
    return false;
}

bool hasPathPrefix(const Comparison &c, const char *needle) {
    for (const auto &w : c.witnesses)
        if (w.path.find(needle) != std::string::npos)
            return true;
    return false;
}

// =================================================================
// Relations group: recursion, sharing, cross-CU identity, hard errors
// =================================================================

int rel_self_loop_vs_two_nodes() {
    // One self-looping node vs an alternating two-node unfolding: identical
    // infinite expansion, different DIE counts must still be compatible.
    DwarfBuilder a(false);
    a.beginUnit();
    baseType(a, "i32", "int", 4, DW_ATE_signed);
    ptrType(a, "pnode", "root", 8, false);
    a.die("root", DW_TAG_structure_type, true,
          {aString(DW_AT_name, "Node"), aU1(DW_AT_byte_size, 16)});
    a.die("m0", DW_TAG_member, false, plainMember("pnode", 0));
    a.die("m1", DW_TAG_member, false, plainMember("i32", 8));
    a.endChildren();
    a.endUnit();
    std::string fa = uniqueFile("rel-loop");
    a.write(fa);

    DwarfBuilder b(false);
    b.beginUnit();
    baseType(b, "i32", "int", 4, DW_ATE_signed);
    ptrType(b, "pa", "nb", 8, false);
    ptrType(b, "pb", "na", 8, false);
    b.die("na", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 16)});
    b.die("na0", DW_TAG_member, false, plainMember("pa", 0));
    b.die("na1", DW_TAG_member, false, plainMember("i32", 8));
    b.endChildren();
    b.die("nb", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 16)});
    b.die("nb0", DW_TAG_member, false, plainMember("pb", 0));
    b.die("nb1", DW_TAG_member, false, plainMember("i32", 8));
    b.endChildren();
    b.endUnit();
    std::string fb = uniqueFile("rel-two");
    b.write(fb);

    Comparison c = dwarf_layout::compare(fa, a.offset("root"), fb,
                                         b.offset("na"));
    TASK_CHECK(c.verdict == Verdict::compatible);
    TASK_CHECK(c.witnesses.empty());
    Comparison rev = dwarf_layout::compare(fb, b.offset("na"), fa,
                                           a.offset("root"));
    TASK_CHECK(rev.verdict == Verdict::compatible);
    return 0;
}

int rel_deep_conflict_propagates() {
    // The second node of the alternating graph hides an i64 where the looped
    // graph has i32. An early recursive candidate pair must be retracted.
    DwarfBuilder a(false);
    a.beginUnit();
    baseType(a, "i32", "int", 4, DW_ATE_signed);
    ptrType(a, "pnode", "root", 8, false);
    a.die("root", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 16)});
    a.die("m0", DW_TAG_member, false, plainMember("pnode", 0));
    a.die("m1", DW_TAG_member, false, plainMember("i32", 8));
    a.endChildren();
    a.endUnit();
    std::string fa = uniqueFile("rel-deep");
    a.write(fa);

    DwarfBuilder b(false);
    b.beginUnit();
    baseType(b, "i32", "int", 4, DW_ATE_signed);
    baseType(b, "i64", "long", 8, DW_ATE_signed);
    ptrType(b, "pa", "nb", 8, false);
    ptrType(b, "pb", "na", 8, false);
    b.die("na", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 16)});
    b.die("na0", DW_TAG_member, false, plainMember("pa", 0));
    b.die("na1", DW_TAG_member, false, plainMember("i32", 8));
    b.endChildren();
    b.die("nb", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 16)});
    b.die("nb0", DW_TAG_member, false, plainMember("pb", 0));
    b.die("nb1", DW_TAG_member, false, plainMember("i64", 8));
    b.endChildren();
    b.endUnit();
    std::string fb = uniqueFile("rel-deep2");
    b.write(fb);

    Comparison c = dwarf_layout::compare(fa, a.offset("root"), fb,
                                         b.offset("na"));
    TASK_CHECK(c.verdict == Verdict::incompatible);
    TASK_CHECK(!c.witnesses.empty());
    TASK_CHECK(hasReason(c, "size") || hasReason(c, "member-matching"));
    TASK_CHECK(hasPathPrefix(c, "/pointer"));
    // Reversing the two objects must keep the same final verdict.
    Comparison rev = dwarf_layout::compare(fb, b.offset("na"), fa,
                                           a.offset("root"));
    TASK_CHECK(rev.verdict == Verdict::incompatible);
    TASK_CHECK(hasReason(rev, "size") || hasReason(rev, "member-matching"));
    return 0;
}

int rel_shared_node_no_bijection() {
    // Both members of the left struct share one pointer target; the right side
    // points at two distinct but identical DIEs. Sharing must not force a
    // global node bijection.
    DwarfBuilder a(false);
    a.beginUnit();
    baseType(a, "u8", "byte", 1, DW_ATE_unsigned);
    a.die("tgt", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 4)});
    a.die("t0", DW_TAG_member, false, plainMember("u8", 0));
    a.endChildren();
    ptrType(a, "p", "tgt", 8, false);
    a.die("root", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 16)});
    a.die("r0", DW_TAG_member, false, plainMember("p", 0));
    a.die("r1", DW_TAG_member, false, plainMember("p", 8));
    a.endChildren();
    a.endUnit();
    std::string fa = uniqueFile("rel-share");
    a.write(fa);

    DwarfBuilder b(false);
    b.beginUnit();
    baseType(b, "u8", "byte", 1, DW_ATE_unsigned);
    b.die("t1", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 4)});
    b.die("t1m", DW_TAG_member, false, plainMember("u8", 0));
    b.endChildren();
    b.die("t2", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 4)});
    b.die("t2m", DW_TAG_member, false, plainMember("u8", 0));
    b.endChildren();
    ptrType(b, "p1", "t1", 8, false);
    ptrType(b, "p2", "t2", 8, false);
    b.die("root", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 16)});
    b.die("q0", DW_TAG_member, false, plainMember("p1", 0));
    b.die("q1", DW_TAG_member, false, plainMember("p2", 8));
    b.endChildren();
    b.endUnit();
    std::string fb = uniqueFile("rel-share2");
    b.write(fb);

    Comparison c = dwarf_layout::compare(fa, a.offset("root"), fb,
                                         b.offset("root"));
    TASK_CHECK(c.verdict == Verdict::compatible);
    return 0;
}

int rel_cross_cu_ref_addr() {
    // Same graph; the second object splits the base type into another CU and
    // reaches it with DW_FORM_ref_addr.
    DwarfBuilder a(false);
    a.beginUnit();
    baseType(a, "u32", "word", 4, DW_ATE_unsigned);
    a.die("root", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 4)});
    a.die("rm", DW_TAG_member, false, plainMember("u32", 0));
    a.endChildren();
    a.endUnit();
    std::string fa = uniqueFile("rel-xcu1");
    a.write(fa);

    DwarfBuilder b(false);
    b.beginUnit();
    b.die("root", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 4)});
    b.die("rm", DW_TAG_member, false,
          {aSleb(DW_AT_data_member_location, 0),
           aRefAddr(DW_AT_type, "u32far")});
    b.endChildren();
    b.endUnit();
    b.beginUnit();
    baseType(b, "u32far", "word", 4, DW_ATE_unsigned);
    b.endUnit();
    std::string fb = uniqueFile("rel-xcu2");
    b.write(fb);

    Comparison c = dwarf_layout::compare(fa, a.offset("root"), fb,
                                         b.offset("root"));
    TASK_CHECK(c.verdict == Verdict::compatible);
    // Local offsets that happen to be equal in two objects stay distinct
    // identities: cross-checking against a different layout stays incompatible.
    DwarfBuilder b2(false);
    b2.beginUnit();
    b2.die("root", DW_TAG_structure_type, true,
           {aU1(DW_AT_byte_size, 8)});
    b2.die("rm", DW_TAG_member, false,
           {aSleb(DW_AT_data_member_location, 0),
            aRefAddr(DW_AT_type, "u64far")});
    b2.endChildren();
    b2.endUnit();
    b2.beginUnit();
    baseType(b2, "u64far", "quad", 8, DW_ATE_unsigned);
    b2.endUnit();
    std::string fc = uniqueFile("rel-xcu3");
    b2.write(fc);
    Comparison d = dwarf_layout::compare(fa, a.offset("root"), fc,
                                         b2.offset("root"));
    TASK_CHECK(d.verdict == Verdict::incompatible);
    return 0;
}

int rel_value_cycle_and_broken_ref_throw() {
    // A by-value cycle is a format error; pointer cycles (built elsewhere) are
    // legal. A dangling ref4 is likewise an error with provenance.
    DwarfBuilder cyc(false);
    cyc.beginUnit();
    cyc.die("root", DW_TAG_structure_type, true,
            {aU1(DW_AT_byte_size, 8)});
    cyc.die("self", DW_TAG_member, false, plainMember("root", 0));
    cyc.endChildren();
    cyc.endUnit();
    std::string fc = uniqueFile("rel-cycle");
    cyc.write(fc);
    bool threw = false;
    try {
        dwarf_layout::compare(fc, cyc.offset("root"), fc,
                              cyc.offset("root"));
    } catch (const std::runtime_error &e) {
        threw = true;
        std::string msg = e.what();
        TASK_CHECK(msg.find("cycle") != std::string::npos);
        TASK_CHECK(msg.find(fc) != std::string::npos);
    }
    TASK_CHECK(threw);

    DwarfBuilder bad(false);
    bad.beginUnit();
    baseType(bad, "u32", "word", 4, DW_ATE_unsigned);
    bad.die("root", DW_TAG_structure_type, true,
            {aU1(DW_AT_byte_size, 8)});
    // DW_FORM_data4 is not a reference form: libdwarf rejects the resolution.
    bad.die("rm", DW_TAG_member, false,
            {aSleb(DW_AT_data_member_location, 0),
             aU4(DW_AT_type, 3)});
    bad.endChildren();
    bad.endUnit();
    std::string fb = uniqueFile("rel-broken");
    bad.write(fb);
    bool broke = false;
    try {
        dwarf_layout::compare(fb, bad.offset("root"), fb, bad.offset("root"));
    } catch (const std::runtime_error &e) {
        broke = true;
        TASK_CHECK(std::string(e.what()).find("broken") !=
                   std::string::npos);
        TASK_CHECK(std::string(e.what()).find(fb) != std::string::npos);
    }
    TASK_CHECK(broke);
    return 0;
}

int rel_pointer_width_and_void() {
    // Pointer compatibility follows the actual address width; a pointer with
    // no type is a void pointer, comparable to any same-width pointer whose
    // pointee layout is unknown only because it is void.
    auto ptr = [](const char *tag, unsigned width, bool with_target,
                  bool big = false) {
        DwarfBuilder b(big);
        b.beginUnit();
        baseType(b, "u8", "b", 1, DW_ATE_unsigned);
        std::vector<Attr> attrs{aU1(DW_AT_byte_size, width)};
        if (with_target)
            attrs.push_back(aRef4(DW_AT_type, "u8"));
        b.die("root", DW_TAG_pointer_type, false, attrs);
        b.endUnit();
        std::string f = uniqueFile(tag);
        b.write(f);
        return std::pair<std::string, DwarfBuilder>(f, std::move(b));
    };
    auto p4 = ptr("rel-ptr4", 4, true);
    auto p4void = ptr("rel-ptr4-void", 4, false);
    auto p8 = ptr("rel-ptr8", 8, true);
    TASK_CHECK(dwarf_layout::compare(p4.first, p4.second.offset("root"),
                                     p4void.first,
                                     p4void.second.offset("root"))
                       .verdict == Verdict::incompatible);
    TASK_CHECK(dwarf_layout::compare(p4.first, p4.second.offset("root"),
                                     p8.first, p8.second.offset("root"))
                       .verdict == Verdict::incompatible);
    auto p4again = ptr("rel-ptr4b", 4, true);
    TASK_CHECK(dwarf_layout::compare(p4.first, p4.second.offset("root"),
                                     p4again.first,
                                     p4again.second.offset("root"))
                       .verdict == Verdict::compatible);
    return 0;
}

int rel_alias_transparent() {
    // typedef/const/volatile/restrict wrappers must be invisible to layout.
    DwarfBuilder a(false);
    a.beginUnit();
    baseType(a, "u32", "uint32_t", 4, DW_ATE_unsigned);
    a.die("root", DW_TAG_typedef, false,
          {aString(DW_AT_name, "Size"), aRef4(DW_AT_type, "u32")});
    a.endUnit();
    std::string fa = uniqueFile("rel-alias1");
    a.write(fa);

    DwarfBuilder b(false);
    b.beginUnit();
    baseType(b, "u32", "unsigned int", 4, DW_ATE_unsigned);
    b.die("c1", DW_TAG_const_type, false, {aRef4(DW_AT_type, "u32")});
    b.die("v1", DW_TAG_volatile_type, false, {aRef4(DW_AT_type, "c1")});
    b.die("r1", DW_TAG_restrict_type, false, {aRef4(DW_AT_type, "v1")});
    b.die("root", DW_TAG_typedef, false,
          {aString(DW_AT_name, "TotallyDifferentName"),
           aRef4(DW_AT_type, "r1")});
    b.endUnit();
    std::string fb = uniqueFile("rel-alias2");
    b.write(fb);

    Comparison c = dwarf_layout::compare(fa, a.offset("root"), fb,
                                         b.offset("root"));
    TASK_CHECK(c.verdict == Verdict::compatible);
    return 0;
}

// =================================================================
// Matching group: ordering, multiplicity, bitfields, arrays
// =================================================================

int match_reordered_anonymous_union() {
    auto build = [](const char *tag, bool swap) {
        DwarfBuilder b(false);
        b.beginUnit();
        baseType(b, "u32", "w", 4, DW_ATE_unsigned);
        baseType(b, "u64", "q", 8, DW_ATE_unsigned);
        b.die("root", DW_TAG_union_type, true,
              {aU1(DW_AT_byte_size, 8)});
        if (!swap) {
            b.die("u0", DW_TAG_member, false, plainMember("u32", 0));
            b.die("u1", DW_TAG_member, false, plainMember("u64", 0));
        } else {
            b.die("u0", DW_TAG_member, false, plainMember("u64", 0));
            b.die("u1", DW_TAG_member, false, plainMember("u32", 0));
        }
        b.endChildren();
        b.endUnit();
        std::string f = uniqueFile(tag);
        b.write(f);
        return std::pair<std::string, DwarfBuilder>(f, std::move(b));
    };
    auto x = build("match-union-a", false);
    auto y = build("match-union-b", true);
    Comparison c = dwarf_layout::compare(x.first, x.second.offset("root"),
                                         y.first, y.second.offset("root"));
    TASK_CHECK(c.verdict == Verdict::compatible);
    return 0;
}

int match_greedy_trap_and_recursive_rebind() {
    // Declaration-order cross pairing: left union declares A then B, the right
    // declares the B-layout node C first and the A-layout node D second, so a
    // position-wise or first-candidate comparison pairs A with C and fails.
    // Multiplicity-preserving matching must recover A->D, B->C. A and D are
    // recursive self-looping structs, exercising candidate re-evaluation rather
    // than any one-shot greedy commitment.
    DwarfBuilder a(false);
    a.beginUnit();
    baseType(a, "i32", "i", 4, DW_ATE_signed);
    // A: struct { i32 at0; A* at32 } (self loop, size 16)
    ptrType(a, "pa", "A", 8, false);
    a.die("A", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 16)});
    a.die("a0", DW_TAG_member, false, plainMember("i32", 0));
    a.die("a1", DW_TAG_member, false, plainMember("pa", 8));
    a.endChildren();
    // B: struct { i32 at0; i32 at32 } size 8
    a.die("B", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 8)});
    a.die("b0", DW_TAG_member, false, plainMember("i32", 0));
    a.die("b1", DW_TAG_member, false, plainMember("i32", 4));
    a.endChildren();
    a.die("root", DW_TAG_union_type, true,
          {aU1(DW_AT_byte_size, 16)});
    a.die("l0", DW_TAG_member, false, plainMember("A", 0));
    a.die("l1", DW_TAG_member, false, plainMember("B", 0));
    a.endChildren();
    a.endUnit();
    std::string fa = uniqueFile("match-trap-a");
    a.write(fa);

    DwarfBuilder b(false);
    b.beginUnit();
    baseType(b, "i32", "i", 4, DW_ATE_signed);
    // C: layout-identical to B (so B matches C).
    b.die("C", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 8)});
    b.die("c0", DW_TAG_member, false, plainMember("i32", 0));
    b.die("c1", DW_TAG_member, false, plainMember("i32", 4));
    b.endChildren();
    // D: layout-identical to A, self-looping via its own pointer.
    ptrType(b, "pd", "D", 8, false);
    b.die("D", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 16)});
    b.die("d0", DW_TAG_member, false, plainMember("i32", 0));
    b.die("d1", DW_TAG_member, false, plainMember("pd", 8));
    b.endChildren();
    b.die("root", DW_TAG_union_type, true,
          {aU1(DW_AT_byte_size, 16)});
    b.die("r0", DW_TAG_member, false, plainMember("C", 0));
    b.die("r1", DW_TAG_member, false, plainMember("D", 0));
    b.endChildren();
    b.endUnit();
    std::string fb = uniqueFile("match-trap-b");
    b.write(fb);

    Comparison c = dwarf_layout::compare(fa, a.offset("root"), fb,
                                         b.offset("root"));
    TASK_CHECK(c.verdict == Verdict::compatible);
    TASK_CHECK(c.witnesses.empty());
    return 0;
}

int match_duplicate_member_multiplicity() {
    auto one = [](const char *tag, unsigned copies) {
        DwarfBuilder b(false);
        b.beginUnit();
        baseType(b, "u32", "w", 4, DW_ATE_unsigned);
        b.die("root", DW_TAG_union_type, true,
              {aU1(DW_AT_byte_size, 4)});
        for (unsigned i = 0; i < copies; ++i)
            b.die("m" + std::to_string(i), DW_TAG_member, false,
                  plainMember("u32", 0));
        b.endChildren();
        b.endUnit();
        std::string f = uniqueFile(tag);
        b.write(f);
        return std::pair<std::string, DwarfBuilder>(f, std::move(b));
    };
    auto two = one("match-mult-2", 2);
    auto twoAgain = one("match-mult-2b", 2);
    auto single = one("match-mult-1", 1);
    Comparison eq =
        dwarf_layout::compare(two.first, two.second.offset("root"),
                              twoAgain.first,
                              twoAgain.second.offset("root"));
    TASK_CHECK(eq.verdict == Verdict::compatible);
    Comparison ne =
        dwarf_layout::compare(two.first, two.second.offset("root"),
                              single.first, single.second.offset("root"));
    TASK_CHECK(ne.verdict == Verdict::incompatible);
    TASK_CHECK(hasReason(ne, "member-matching"));
    return 0;
}

int match_zero_size_members_keep_multiplicity() {
    // Two overlapping zero-size members in an ordinary struct must stay two
    // members: they are never merged just because their ranges coincide.
    auto one = [](const char *tag, unsigned zero_copies,
                  std::uint64_t tail_size) {
        DwarfBuilder b(false);
        b.beginUnit();
        baseType(b, "u32", "w", 4, DW_ATE_unsigned);
        b.die("empty", DW_TAG_structure_type, false,
              {aU1(DW_AT_byte_size, 0)});
        b.die("root", DW_TAG_structure_type, true,
              {aU1(DW_AT_byte_size, 4)});
        for (unsigned i = 0; i < zero_copies; ++i)
            b.die("z" + std::to_string(i), DW_TAG_member, false,
                  plainMember("empty", 0));
        b.die("tail", DW_TAG_member, false, plainMember("u32", 0));
        b.endChildren();
        (void)tail_size;
        b.endUnit();
        std::string f = uniqueFile(tag);
        b.write(f);
        return std::pair<std::string, DwarfBuilder>(f, std::move(b));
    };
    auto two = one("match-zero-2", 2, 4);
    auto twoAgain = one("match-zero-2b", 2, 4);
    auto single = one("match-zero-1", 1, 4);
    Comparison eq =
        dwarf_layout::compare(two.first, two.second.offset("root"),
                              twoAgain.first,
                              twoAgain.second.offset("root"));
    TASK_CHECK(eq.verdict == Verdict::compatible);
    Comparison ne =
        dwarf_layout::compare(two.first, two.second.offset("root"),
                              single.first, single.second.offset("root"));
    TASK_CHECK(ne.verdict == Verdict::incompatible);
    TASK_CHECK(hasReason(ne, "member-matching"));
    return 0;
}

int match_struct_member_reorder() {
    auto one = [](const char *tag, bool swap) {
        DwarfBuilder b(false);
        b.beginUnit();
        baseType(b, "u32", "w", 4, DW_ATE_unsigned);
        baseType(b, "u64", "q", 8, DW_ATE_unsigned);
        b.die("root", DW_TAG_structure_type, true,
              {aU1(DW_AT_byte_size, 16)});
        if (!swap) {
            b.die("s0", DW_TAG_member, false, plainMember("u64", 0));
            b.die("s1", DW_TAG_member, false, plainMember("u32", 8));
        } else {
            b.die("s0", DW_TAG_member, false, plainMember("u32", 8));
            b.die("s1", DW_TAG_member, false, plainMember("u64", 0));
        }
        b.endChildren();
        b.endUnit();
        std::string f = uniqueFile(tag);
        b.write(f);
        return std::pair<std::string, DwarfBuilder>(f, std::move(b));
    };
    auto x = one("match-reorder-a", false);
    auto y = one("match-reorder-b", true);
    Comparison c = dwarf_layout::compare(x.first, x.second.offset("root"),
                                         y.first, y.second.offset("root"));
    TASK_CHECK(c.verdict == Verdict::compatible);
    return 0;
}

int match_bitfields_both_endians_and_encodings() {
    // Three encodings of the same 3-bit field at object-relative bit 2 of a
    // one-byte container: new-style (data_bit_offset), old-style LE, old-style
    // BE. Old-style LE bit_offset=3; BE bit_offset=2.
    auto makeFile = [](const char *tag, bool big, int style,
                       unsigned width) {
        DwarfBuilder b(big);
        b.beginUnit();
        baseType(b, "u8", "byte", 1, DW_ATE_unsigned);
        b.die("root", DW_TAG_structure_type, true,
              {aU1(DW_AT_byte_size, 1)});
        std::vector<Attr> attrs;
        if (style == 0) { // new style
            attrs = {aUleb(DW_AT_data_bit_offset, 2),
                     aU1(DW_AT_bit_size, width),
                     aRef4(DW_AT_type, "u8")};
        } else { // old style
            unsigned bit_off = big ? 2 : 3;
            attrs = {aSleb(DW_AT_data_member_location, 0),
                     aSleb(DW_AT_bit_offset, bit_off),
                     aU1(DW_AT_bit_size, width),
                     aU1(DW_AT_byte_size, 1),
                     aRef4(DW_AT_type, "u8")};
        }
        b.die("bf", DW_TAG_member, false, attrs);
        b.endChildren();
        b.endUnit();
        std::string f = uniqueFile(tag);
        b.write(f);
        return std::pair<std::string, DwarfBuilder>(f, std::move(b));
    };
    auto neu = makeFile("match-bf-new", false, 0, 3);
    auto oldLe = makeFile("match-bf-old-le", false, 1, 3);
    auto oldBe = makeFile("match-bf-old-be", true, 1, 3);
    TASK_CHECK(dwarf_layout::compare(neu.first,
                                     neu.second.offset("root"), oldLe.first,
                                     oldLe.second.offset("root"))
                       .verdict == Verdict::compatible);
    TASK_CHECK(dwarf_layout::compare(oldLe.first,
                                     oldLe.second.offset("root"), oldBe.first,
                                     oldBe.second.offset("root"))
                       .verdict == Verdict::compatible);
    TASK_CHECK(dwarf_layout::compare(neu.first,
                                     neu.second.offset("root"), oldBe.first,
                                     oldBe.second.offset("root"))
                       .verdict == Verdict::compatible);

    auto wider = makeFile("match-bf-wide", false, 0, 4);
    Comparison ne = dwarf_layout::compare(neu.first,
                                          neu.second.offset("root"),
                                          wider.first,
                                          wider.second.offset("root"));
    TASK_CHECK(ne.verdict == Verdict::incompatible);
    TASK_CHECK(hasReason(ne, "member-matching"));
    return 0;
}

int match_arrays() {
    auto buildArray = [](const char *tag, bool use_count,
                         std::int64_t count, std::uint64_t elem_size) {
        DwarfBuilder b(false);
        b.beginUnit();
        baseType(b, "elem", "e", elem_size, DW_ATE_unsigned);
        b.die("root", DW_TAG_array_type, true,
              {aRef4(DW_AT_type, "elem")});
        b.die("sub", DW_TAG_subrange_type, false,
              use_count
                  ? std::vector<Attr>{aUleb(DW_AT_count,
                                            static_cast<std::uint64_t>(count))}
                  : std::vector<Attr>{
                        aSleb(DW_AT_lower_bound, 0),
                        aSleb(DW_AT_upper_bound, count - 1)});
        b.endChildren();
        b.endUnit();
        std::string f = uniqueFile(tag);
        b.write(f);
        return std::pair<std::string, DwarfBuilder>(f, std::move(b));
    };
    auto a3 = buildArray("match-arr-3c", true, 3, 4);
    auto a3b = buildArray("match-arr-3b", false, 3, 4);
    auto a4 = buildArray("match-arr-4", true, 4, 4);
    auto a3wide = buildArray("match-arr-3w", true, 3, 8);
    TASK_CHECK(dwarf_layout::compare(a3.first, a3.second.offset("root"),
                                     a3b.first, a3b.second.offset("root"))
                       .verdict == Verdict::compatible);
    Comparison cnt = dwarf_layout::compare(a3.first,
                                           a3.second.offset("root"), a4.first,
                                           a4.second.offset("root"));
    TASK_CHECK(cnt.verdict == Verdict::incompatible);
    TASK_CHECK(hasReason(cnt, "size"));
    Comparison el = dwarf_layout::compare(a3.first,
                                          a3.second.offset("root"), a3wide.first,
                                          a3wide.second.offset("root"));
    TASK_CHECK(el.verdict == Verdict::incompatible);
    return 0;
}

// =================================================================
// Uncertainty group: unknowns, hard errors, query isolation
// =================================================================

int unknown_side_branch_keeps_hard_conflict() {
    // Two definite problems (aggregate total size 16 vs 24, and an unsigned vs
    // signed encoding on member 0) coexist with an unsupported member 1. The
    // unknown side branch cannot erase the incompatibility, yet its own
    // unsupported provenance must still be reported.
    DwarfBuilder a(false);
    a.beginUnit();
    baseType(a, "u32", "w", 4, DW_ATE_unsigned);
    a.die("weird", DW_TAG_unknown_a, false,
          {aU1(DW_AT_byte_size, 4)});
    a.die("root", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 16)});
    a.die("m0", DW_TAG_member, false, plainMember("u32", 0));
    a.die("m1", DW_TAG_member, false, plainMember("weird", 8));
    a.endChildren();
    a.endUnit();
    std::string fa = uniqueFile("unc-mix-a");
    a.write(fa);

    DwarfBuilder b(false);
    b.beginUnit();
    baseType(b, "s32", "s", 4, DW_ATE_signed);
    b.die("weird", DW_TAG_unknown_a, false,
          {aU1(DW_AT_byte_size, 4)});
    b.die("root", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 24)});
    b.die("m0", DW_TAG_member, false, plainMember("s32", 0));
    b.die("m1", DW_TAG_member, false, plainMember("weird", 8));
    b.endChildren();
    b.endUnit();
    std::string fb = uniqueFile("unc-mix-b");
    b.write(fb);

    Comparison c = dwarf_layout::compare(fa, a.offset("root"), fb,
                                         b.offset("root"));
    TASK_CHECK(c.verdict == Verdict::incompatible);
    TASK_CHECK(hasReason(c, "size"));
    TASK_CHECK(hasReason(c, "unsupported"));
    return 0;
}

int unknown_only_is_indeterminate() {
    DwarfBuilder a(false);
    a.beginUnit();
    baseType(a, "u32", "w", 4, DW_ATE_unsigned);
    a.die("weird", DW_TAG_unknown_a, false,
          {aU1(DW_AT_byte_size, 4)});
    a.die("root", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 8)});
    a.die("m0", DW_TAG_member, false, plainMember("u32", 0));
    a.die("m1", DW_TAG_member, false, plainMember("weird", 4));
    a.endChildren();
    a.endUnit();
    std::string fa = uniqueFile("unc-only");
    a.write(fa);

    DwarfBuilder b(false);
    b.beginUnit();
    baseType(b, "u32", "w", 4, DW_ATE_unsigned);
    b.die("weird2", DW_TAG_unknown_b, false,
          {aU1(DW_AT_byte_size, 4)});
    b.die("root", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 8)});
    b.die("m0", DW_TAG_member, false, plainMember("u32", 0));
    b.die("m1", DW_TAG_member, false, plainMember("weird2", 4));
    b.endChildren();
    b.endUnit();
    std::string fb = uniqueFile("unc-only2");
    b.write(fb);

    Comparison c = dwarf_layout::compare(fa, a.offset("root"), fb,
                                         b.offset("root"));
    TASK_CHECK(c.verdict == Verdict::indeterminate);
    TASK_CHECK(!c.witnesses.empty());
    TASK_CHECK(hasReason(c, "unsupported"));
    // Every witness names a real source DIE created above and a path starting
    // at root; the unknown-tag node itself must appear in the provenance.
    std::vector<std::uint64_t> left_dies{
        a.offset("root"), a.offset("m0"), a.offset("m1"), a.offset("weird"),
        a.offset("u32")};
    std::vector<std::uint64_t> right_dies{
        b.offset("root"), b.offset("m0"), b.offset("m1"),
        b.offset("weird2"), b.offset("u32")};
    bool unknown_node_seen = false;
    for (const auto &w : c.witnesses) {
        TASK_CHECK(std::find(left_dies.begin(), left_dies.end(),
                             w.left_die) != left_dies.end());
        TASK_CHECK(std::find(right_dies.begin(), right_dies.end(),
                             w.right_die) != right_dies.end());
        TASK_CHECK(w.path.rfind("root", 0) == 0);
        if (w.left_die == a.offset("weird") ||
            w.right_die == b.offset("weird2"))
            unknown_node_seen = true;
    }
    TASK_CHECK(unknown_node_seen);
    // Reversing the objects keeps the same indeterminate verdict.
    Comparison rev = dwarf_layout::compare(fb, b.offset("root"), fa,
                                           a.offset("root"));
    TASK_CHECK(rev.verdict == Verdict::indeterminate);
    TASK_CHECK(hasReason(rev, "unsupported"));
    return 0;
}

int unknown_declaration_and_expression() {
    // Declaration without a definition and a location expression both yield
    // indeterminate, never zero-size compatibility.
    DwarfBuilder a(false);
    a.beginUnit();
    baseType(a, "u32", "w", 4, DW_ATE_unsigned);
    a.die("fwd", DW_TAG_structure_type, false,
          {aFlag(DW_AT_declaration, true), aString(DW_AT_name, "Opaque")});
    a.die("root", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 8)});
    a.die("m0", DW_TAG_member, false, plainMember("u32", 0));
    a.die("m1", DW_TAG_member, false, plainMember("fwd", 4));
    a.endChildren();
    a.endUnit();
    std::string fa = uniqueFile("unc-decl");
    a.write(fa);

    DwarfBuilder b(false);
    b.beginUnit();
    baseType(b, "u32", "w", 4, DW_ATE_unsigned);
    b.die("root", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 8)});
    b.die("m0", DW_TAG_member, false, plainMember("u32", 0));
    b.die("m1", DW_TAG_member, false,
          {aExpr(DW_AT_data_member_location, {0x96, 0x00}),
           aRef4(DW_AT_type, "u32")});
    b.endChildren();
    b.endUnit();
    std::string fb = uniqueFile("unc-expr");
    b.write(fb);

    Comparison c = dwarf_layout::compare(fa, a.offset("root"), fb,
                                         b.offset("root"));
    TASK_CHECK(c.verdict == Verdict::indeterminate);
    TASK_CHECK(hasReason(c, "unsupported"));
    // The expression-position member must carry its own concrete provenance.
    TASK_CHECK(hasReason(c, "position expression"));
    bool member_die_seen = false;
    for (const auto &w : c.witnesses) {
        TASK_CHECK(w.path.rfind("root", 0) == 0);
        if (w.left_die == a.offset("m1") || w.right_die == b.offset("m1"))
            member_die_seen = true;
    }
    TASK_CHECK(member_die_seen);
    return 0;
}

int format_errors_and_query_isolation() {
    // Conflicting new/old bit offsets and out-of-container members are hard
    // errors; afterwards a fresh, normal comparison must still work.
    DwarfBuilder bad(false);
    bad.beginUnit();
    baseType(bad, "u8", "b", 1, DW_ATE_unsigned);
    bad.die("root", DW_TAG_structure_type, true,
            {aU1(DW_AT_byte_size, 1)});
    bad.die("bf", DW_TAG_member, false,
            {aUleb(DW_AT_data_bit_offset, 2),
             aSleb(DW_AT_data_member_location, 0),
             aSleb(DW_AT_bit_offset, 0),
             aU1(DW_AT_bit_size, 3), aU1(DW_AT_byte_size, 1),
             aRef4(DW_AT_type, "u8")});
    bad.endChildren();
    bad.endUnit();
    std::string fb = uniqueFile("unc-contradict");
    bad.write(fb);
    bool threw = false;
    try {
        dwarf_layout::compare(fb, bad.offset("root"), fb, bad.offset("root"));
    } catch (const std::runtime_error &e) {
        threw = true;
        TASK_CHECK(std::string(e.what()).find("disagree") !=
                   std::string::npos);
    }
    TASK_CHECK(threw);

    DwarfBuilder overflow(false);
    overflow.beginUnit();
    baseType(overflow, "u32", "w", 4, DW_ATE_unsigned);
    overflow.die("root", DW_TAG_structure_type, true,
                 {aU1(DW_AT_byte_size, 4)});
    overflow.die("m", DW_TAG_member, false, plainMember("u32", 4));
    overflow.endChildren();
    overflow.endUnit();
    std::string fo = uniqueFile("unc-overflow");
    overflow.write(fo);
    bool overthrew = false;
    try {
        dwarf_layout::compare(fo, overflow.offset("root"), fo,
                              overflow.offset("root"));
    } catch (const std::runtime_error &e) {
        overthrew = true;
        TASK_CHECK(std::string(e.what()).find("container") !=
                   std::string::npos);
    }
    TASK_CHECK(overthrew);

    // A bitfield wider than its storage unit is a hard format error.
    DwarfBuilder wide(false);
    wide.beginUnit();
    baseType(wide, "u8", "b", 1, DW_ATE_unsigned);
    wide.die("root", DW_TAG_structure_type, true,
             {aU1(DW_AT_byte_size, 1)});
    wide.die("bf", DW_TAG_member, false,
             {aSleb(DW_AT_data_member_location, 0),
              aSleb(DW_AT_bit_offset, 0), aU1(DW_AT_bit_size, 9),
              aU1(DW_AT_byte_size, 1), aRef4(DW_AT_type, "u8")});
    wide.endChildren();
    wide.endUnit();
    std::string fw = uniqueFile("unc-widebit");
    wide.write(fw);
    bool widethrew = false;
    try {
        dwarf_layout::compare(fw, wide.offset("root"), fw,
                              wide.offset("root"));
    } catch (const std::runtime_error &e) {
        widethrew = true;
        TASK_CHECK(std::string(e.what()).find("wider") !=
                   std::string::npos);
        TASK_CHECK(std::string(e.what()).find(fw) != std::string::npos);
    }
    TASK_CHECK(widethrew);

    // A negative array dimension (upper below lower) is a hard format error.
    DwarfBuilder negdim(false);
    negdim.beginUnit();
    baseType(negdim, "u8", "b", 1, DW_ATE_unsigned);
    negdim.die("root", DW_TAG_array_type, true,
               {aRef4(DW_AT_type, "u8")});
    negdim.die("sub", DW_TAG_subrange_type, false,
               {aSleb(DW_AT_lower_bound, 5),
                aSleb(DW_AT_upper_bound, 1)});
    negdim.endChildren();
    negdim.endUnit();
    std::string fn = uniqueFile("unc-negdim");
    negdim.write(fn);
    bool negthrew = false;
    try {
        dwarf_layout::compare(fn, negdim.offset("root"), fn,
                              negdim.offset("root"));
    } catch (const std::runtime_error &e) {
        negthrew = true;
        TASK_CHECK(std::string(e.what()).find("negative") !=
                   std::string::npos);
    }
    TASK_CHECK(negthrew);

    // Next query on the same unaffected objects still succeeds.
    DwarfBuilder ok(false);
    ok.beginUnit();
    baseType(ok, "u32", "w", 4, DW_ATE_unsigned);
    ok.die("root", DW_TAG_structure_type, true,
           {aU1(DW_AT_byte_size, 4)});
    ok.die("m", DW_TAG_member, false, plainMember("u32", 0));
    ok.endChildren();
    ok.endUnit();
    std::string fok = uniqueFile("unc-ok");
    ok.write(fok);
    Comparison c = dwarf_layout::compare(fok, ok.offset("root"), fok,
                                         ok.offset("root"));
    TASK_CHECK(c.verdict == Verdict::compatible);
    return 0;
}

int witness_provenance_and_determinism() {
    DwarfBuilder a(false);
    a.beginUnit();
    baseType(a, "u32", "w", 4, DW_ATE_unsigned);
    baseType(a, "u64", "q", 8, DW_ATE_unsigned);
    a.die("root", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 8)});
    a.die("m0", DW_TAG_member, false, plainMember("u32", 0));
    a.endChildren();
    a.endUnit();
    std::string fa = uniqueFile("wit-a");
    a.write(fa);

    DwarfBuilder b(false);
    b.beginUnit();
    baseType(b, "u32", "w", 4, DW_ATE_unsigned);
    baseType(b, "u64", "q", 8, DW_ATE_unsigned);
    b.die("root", DW_TAG_structure_type, true,
          {aU1(DW_AT_byte_size, 8)});
    b.die("m0", DW_TAG_member, false, plainMember("u64", 0));
    b.endChildren();
    b.endUnit();
    std::string fb = uniqueFile("wit-b");
    b.write(fb);

    Comparison c1 = dwarf_layout::compare(fa, a.offset("root"), fb,
                                          b.offset("root"));
    Comparison c2 = dwarf_layout::compare(fa, a.offset("root"), fb,
                                          b.offset("root"));
    TASK_CHECK(c1.verdict == Verdict::incompatible);
    TASK_CHECK(c1.witnesses.size() == c2.witnesses.size());
    for (std::size_t i = 0; i < c1.witnesses.size(); ++i) {
        TASK_CHECK(c1.witnesses[i].path == c2.witnesses[i].path);
        TASK_CHECK(c1.witnesses[i].reason == c2.witnesses[i].reason);
        TASK_CHECK(c1.witnesses[i].left_die == c2.witnesses[i].left_die);
        TASK_CHECK(c1.witnesses[i].right_die == c2.witnesses[i].right_die);
    }
    bool die_seen = false;
    for (const auto &w : c1.witnesses) {
        TASK_CHECK(w.path.rfind("root", 0) == 0);
        if (w.left_die == a.offset("m0") || w.right_die == b.offset("m0"))
            die_seen = true;
    }
    TASK_CHECK(die_seen);
    return 0;
}

#define TASK(group, name) {group, #name, name}

} // namespace

// External linkage: task_support/driver.c (compiled as C++ by the harness)
// resolves these symbols through check.h.
const struct task_case task_cases[] = {
    TASK("Relations", rel_self_loop_vs_two_nodes),
    TASK("Relations", rel_deep_conflict_propagates),
    TASK("Relations", rel_shared_node_no_bijection),
    TASK("Relations", rel_cross_cu_ref_addr),
    TASK("Relations", rel_value_cycle_and_broken_ref_throw),
    TASK("Relations", rel_pointer_width_and_void),
    TASK("Relations", rel_alias_transparent),
    TASK("Matching", match_reordered_anonymous_union),
    TASK("Matching", match_greedy_trap_and_recursive_rebind),
    TASK("Matching", match_duplicate_member_multiplicity),
    TASK("Matching", match_zero_size_members_keep_multiplicity),
    TASK("Matching", match_struct_member_reorder),
    TASK("Matching", match_bitfields_both_endians_and_encodings),
    TASK("Matching", match_arrays),
    TASK("Uncertainty", unknown_side_branch_keeps_hard_conflict),
    TASK("Uncertainty", unknown_only_is_indeterminate),
    TASK("Uncertainty", unknown_declaration_and_expression),
    TASK("Uncertainty", format_errors_and_query_isolation),
    TASK("Uncertainty", witness_provenance_and_determinism),
};
const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
