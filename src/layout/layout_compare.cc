// layout_compare.cc - structural layout comparison for two DWARF4 ELF objects.
//
// Semantics are defined in task_support/compatibility.md and the public
// contract is task_support/layout-api.hh (copied to layout_compare.hh).
//
// The implementation has three layers:
//   1. ElfIdentity  - tiny read of the ELF header for class/endianness only.
//   2. DwarfModel   - libdwarf driven lazy extraction of a normalized type
//                     graph (aliases/qualifiers stripped, bit fields unified
//                     to bit coordinates from the container start).
//   3. Solver       - three-valued coinductive relation check.  Aggregate
//                     members are matched by a bottleneck bipartite matching
//                     over (bit coordinate, width) groups; recursive pointer
//                     cycles close coinductively on the active pair stack.
//
// Nothing here executes the ELF or touches a target process.  All state is
// local to one compare() call, so a malformed input that throws cannot poison
// a later query.

#include "layout_compare.hh"

#include "libdwarf.h"
#include "dwarf.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace dwarf_layout {
namespace {

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

using U64 = std::uint64_t;
using I128 = __int128_t;

[[noreturn]] void fail(const std::string &where, U64 die,
                       const std::string &msg) {
    std::ostringstream os;
    os << "layout_compare: " << where << " DIE offset 0x" << std::hex << die
       << std::dec << ": " << msg;
    throw std::runtime_error(os.str());
}

[[noreturn]] void failPath(const std::string &path, const std::string &msg) {
    throw std::runtime_error("layout_compare: " + path + ": " + msg);
}

std::string dwarfErrorText(Dwarf_Debug dbg, Dwarf_Error err) {
    std::string msg = "libdwarf error";
    if (err != nullptr) {
        const char *e = dwarf_errmsg(err);
        if (e != nullptr) msg = e;
        if (dbg != nullptr) dwarf_dealloc_error(dbg, err);
    }
    return msg;
}

// ELF header identity needed only for the endianness of the legacy bit-field
// coordinate formula and for documenting the accepted ELF classes.
struct ElfIdentity {
    unsigned klass = 0;   // 1 = ELF32, 2 = ELF64
    unsigned data = 0;    // 1 = little endian, 2 = big endian
    bool bigEndian = false;
};

ElfIdentity readElfIdentity(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) failPath(path, "cannot open ELF file");
    unsigned char hdr[20] = {};
    f.read(reinterpret_cast<char *>(hdr), sizeof(hdr));
    if (!f || std::memcmp(hdr, "\x7f" "ELF", 4) != 0)
        failPath(path, "not an ELF file");
    ElfIdentity id;
    id.klass = hdr[4];
    id.data = hdr[5];
    if (id.klass != 1 && id.klass != 2)
        failPath(path, "unsupported ELF class (only ELF32/ELF64)");
    if (id.data != 1 && id.data != 2)
        failPath(path, "unsupported ELF endianness");
    id.bigEndian = (id.data == 2);
    return id;
}

U64 checkedMul8(U64 bits, const std::string &what, U64 die) {
    I128 r = static_cast<I128>(bits) * 8;
    if (r > std::numeric_limits<U64>::max())
        fail(what, die, "bit arithmetic overflow while computing width");
    return static_cast<U64>(r);
}

// ---------------------------------------------------------------------------
// RAII wrappers around libdwarf handles
// ---------------------------------------------------------------------------

class DwarfSession {
public:
    explicit DwarfSession(const std::string &path) : path_(path) {
        Dwarf_Error err = nullptr;
        int r = dwarf_init_path(path.c_str(), nullptr, 0,
                                DW_GROUPNUMBER_ANY, nullptr, nullptr,
                                &dbg_, &err);
        if (r != DW_DLV_OK)
            failPath(path_, "dwarf_init_path failed: " +
                                dwarfErrorText(nullptr, err));
    }
    ~DwarfSession() {
        if (dbg_ != nullptr) dwarf_finish(dbg_);
    }
    DwarfSession(const DwarfSession &) = delete;
    DwarfSession &operator=(const DwarfSession &) = delete;

    Dwarf_Debug dbg() const { return dbg_; }
    const std::string &path() const { return path_; }

private:
    std::string path_;
    Dwarf_Debug dbg_ = nullptr;
};

class DieHandle {
public:
    DieHandle(Dwarf_Debug dbg, U64 off, Dwarf_Bool isInfo = 1) : dbg_(dbg) {
        Dwarf_Error err = nullptr;
        int r = dwarf_offdie_b(dbg, static_cast<Dwarf_Off>(off), isInfo,
                               &die_, &err);
        if (r == DW_DLV_ERROR)
            fail("DIE lookup", off, dwarfErrorText(dbg_, err));
        if (r == DW_DLV_NO_ENTRY)
            fail("DIE lookup", off, "no DIE at .debug_info offset");
    }
    ~DieHandle() {
        if (die_ != nullptr) dwarf_dealloc_die(die_);
    }
    DieHandle(const DieHandle &) = delete;
    DieHandle &operator=(const DieHandle &) = delete;
    Dwarf_Die get() const { return die_; }

private:
    Dwarf_Debug dbg_;
    Dwarf_Die die_ = nullptr;
};

class AttrHandle {
public:
    AttrHandle() = default;
    ~AttrHandle() {
        if (attr_ != nullptr) dwarf_dealloc_attribute(attr_);
    }
    AttrHandle(const AttrHandle &) = delete;
    AttrHandle &operator=(const AttrHandle &) = delete;
    Dwarf_Attribute &ref() { return attr_; }
    Dwarf_Attribute get() const { return attr_; }
    void set(Dwarf_Attribute a) { attr_ = a; }

private:
    Dwarf_Attribute attr_ = nullptr;
};

// ---------------------------------------------------------------------------
// Normalized model
// ---------------------------------------------------------------------------

enum class NodeKind { Unknown, Void, Base, Pointer, Array, Struct, Union };

struct ArrayDim {
    U64 count = 0;
    bool known = false;
    U64 die = 0;  // subrange DIE offset (or array DIE for direct bounds)
};

struct Member {
    U64 die = 0;          // DW_TAG_member DIE offset in this object's section
    U64 orig_index = 0;   // ordinal among member DIEs in declaration order
    bool coord_known = false;
    U64 coord = 0;       // bit offset from the container's first bit
    bool width_known = false;
    U64 width = 0;        // member width in bits
    int target = -1;     // Node id of the (alias-stripped) target type
    std::string layout_note;  // why coordinate/width could not be normalized
};

struct Node {
    U64 die = 0;
    NodeKind kind = NodeKind::Unknown;
    std::string note;  // reason for Unknown / unsupported

    // Base
    U64 byte_size = 0;
    bool size_known = false;
    U64 encoding = 0;
    bool encoding_known = false;

    // Pointer
    U64 ptr_size = 0;
    int pointee = -1;  // node id; voidId() means no DW_AT_type (void*)

    // Array (dimensions flattened through nested array DIEs)
    std::vector<ArrayDim> dims;
    int elem = -1;

    // Struct / Union
    bool is_union = false;
    U64 agg_size = 0;
    bool agg_size_known = false;
    bool unsupported_layout = false;  // inheritance / virtual base seen
    std::string unsupported_reason;
    std::vector<Member> members;
};

struct TypeRef {
    U64 offset = 0;
    bool signature_unit = false;  // target lives in .debug_types (unsupported)
};

class DwarfModel {
    // Value edges embed the target by value (members, array elements) and are
    // checked for pure by-value cycles; Ref edges go through a pointer and
    // may close recursive cycles.
    enum class Edge { Value, Ref };

public:
    DwarfModel(const std::string &path, U64 rootHint)
        : session_(path), elf_(readElfIdentity(path)) {
        // Synthetic void node used by pointer types without DW_AT_type.
        Node voidNode;
        voidNode.kind = NodeKind::Void;
        voidNode.die = rootHint;
        nodes_.push_back(std::move(voidNode));
        void_id_ = 0;
    }

    const std::string &path() const { return session_.path(); }
    bool bigEndian() const { return elf_.bigEndian; }
    Dwarf_Debug dbg() const { return session_.dbg(); }
    const std::deque<Node> &nodes() const { return nodes_; }
    const Node &node(int id) const { return nodes_.at(id); }
    int voidId() const { return void_id_; }

    // Resolve the user supplied root offset to a concrete node id.
    int root(U64 off) { return resolveType(off, Edge::Value); }

    // Resolve a DW_AT_type reference along the given edge kind.
    int resolveReference(const TypeRef &ref, Edge edge) {
        if (ref.signature_unit)
            return makeUnknown(ref.offset,
                               "unsupported signature/.debug_types reference");
        return resolveType(ref.offset, edge);
    }

    // Known byte size of a node, or nullopt when layout is missing/unknown.
    // Throws on arithmetic overflow (a wraparound in layout arithmetic).
    std::optional<U64> knownByteSize(int id, U64 contextDie) const {
        const Node &n = nodes_.at(id);
        switch (n.kind) {
        case NodeKind::Base:
            return n.size_known ? std::optional<U64>(n.byte_size)
                                : std::nullopt;
        case NodeKind::Pointer:
            return n.ptr_size;
        case NodeKind::Struct:
        case NodeKind::Union:
            return n.agg_size_known ? std::optional<U64>(n.agg_size)
                                    : std::nullopt;
        case NodeKind::Array: {
            I128 total = 1;
            for (const ArrayDim &d : n.dims) {
                if (!d.known) return std::nullopt;
                total *= static_cast<I128>(d.count);
                if (total > std::numeric_limits<U64>::max())
                    fail(path(), d.die, "array dimension arithmetic overflow");
            }
            std::optional<U64> es = knownByteSize(n.elem, contextDie);
            if (!es) return std::nullopt;
            total *= static_cast<I128>(*es);
            if (total > std::numeric_limits<U64>::max())
                fail(path(), n.die, "array total size arithmetic overflow");
            return static_cast<U64>(total);
        }
        case NodeKind::Void:
        case NodeKind::Unknown:
            return std::nullopt;
        }
        return std::nullopt;
    }

private:
    DwarfSession session_;
    ElfIdentity elf_;
    std::deque<Node> nodes_;
    int void_id_ = 0;
    std::unordered_map<U64, int> id_by_off_;
    std::unordered_set<U64> done_;
    std::unordered_set<U64> value_active_;

    static bool isAliasTag(Dwarf_Half tag) {
        return tag == DW_TAG_typedef || tag == DW_TAG_const_type ||
               tag == DW_TAG_volatile_type || tag == DW_TAG_restrict_type;
    }

    int makeUnknown(U64 off, const std::string &reason) {
        auto it = id_by_off_.find(off);
        if (it != id_by_off_.end() && done_.count(off)) return it->second;
        Node n;
        n.die = off;
        n.kind = NodeKind::Unknown;
        n.note = reason;
        int id = static_cast<int>(nodes_.size());
        nodes_.push_back(std::move(n));
        id_by_off_[off] = id;
        done_.insert(off);
        return id;
    }

    // Read a constant attribute.  Returns Absent when the attribute is not
    // present, NonConstant for forms that carry expressions/blocks/strings
    // (caller treats those as unsupported layout information).
    enum class ConstResult { Absent, Constant, NonConstant };
    ConstResult readConst(Dwarf_Die die, Dwarf_Half attr, U64 &value,
                           U64 dieOff) {
        Dwarf_Attribute a = nullptr;
        Dwarf_Error err = nullptr;
        int r = dwarf_attr(die, attr, &a, &err);
        if (r == DW_DLV_NO_ENTRY) return ConstResult::Absent;
        if (r != DW_DLV_OK)
            fail("attribute read", dieOff, dwarfErrorText(session_.dbg(), err));
        AttrHandle guard;
        guard.set(a);
        Dwarf_Half form = 0;
        err = nullptr;
        r = dwarf_whatform(a, &form, &err);
        if (r != DW_DLV_OK)
            fail("form read", dieOff, dwarfErrorText(session_.dbg(), err));
        switch (form) {
        case DW_FORM_data1:
        case DW_FORM_data2:
        case DW_FORM_data4:
        case DW_FORM_data8:
        case DW_FORM_udata: {
            Dwarf_Unsigned v = 0;
            err = nullptr;
            r = dwarf_formudata(a, &v, &err);
            if (r != DW_DLV_OK)
                fail("constant read", dieOff,
                     dwarfErrorText(session_.dbg(), err));
            value = static_cast<U64>(v);
            return ConstResult::Constant;
        }
        case DW_FORM_sdata: {
            Dwarf_Signed v = 0;
            err = nullptr;
            r = dwarf_formsdata(a, &v, &err);
            if (r != DW_DLV_OK)
                fail("signed constant read", dieOff,
                     dwarfErrorText(session_.dbg(), err));
            if (v < 0)
                fail("constant read", dieOff,
                     "negative constant where an unsigned layout value is "
                     "required");
            value = static_cast<U64>(v);
            return ConstResult::Constant;
        }
        case DW_FORM_flag: {
            Dwarf_Bool b = 0;
            err = nullptr;
            r = dwarf_formflag(a, &b, &err);
            if (r != DW_DLV_OK)
                fail("flag read", dieOff,
                     dwarfErrorText(session_.dbg(), err));
            value = b ? 1 : 0;
            return ConstResult::Constant;
        }
        default:
            return ConstResult::NonConstant;
        }
    }

    bool readFlag(Dwarf_Die die, Dwarf_Half attr, U64 dieOff) {
        U64 v = 0;
        return readConst(die, attr, v, dieOff) == ConstResult::Constant &&
               v != 0;
    }

    // Resolve DW_AT_type to a reference descriptor.  Absent attribute means
    // "no type" (caller maps to void for pointers / unknown for members).
    bool readTypeRef(Dwarf_Die die, U64 dieOff, TypeRef &out) {
        Dwarf_Attribute a = nullptr;
        Dwarf_Error err = nullptr;
        int r = dwarf_attr(die, DW_AT_type, &a, &err);
        if (r == DW_DLV_NO_ENTRY) return false;
        if (r != DW_DLV_OK)
            fail("type reference read", dieOff,
                 dwarfErrorText(session_.dbg(), err));
        AttrHandle guard;
        guard.set(a);
        Dwarf_Half form = 0;
        err = nullptr;
        if (dwarf_whatform(a, &form, &err) != DW_DLV_OK)
            fail("type form read", dieOff,
                 dwarfErrorText(session_.dbg(), err));
        if (form == DW_FORM_ref_sig8) {
            out.offset = dieOff;
            out.signature_unit = true;
            return true;
        }
        Dwarf_Off ref = 0;
        Dwarf_Bool isInfo = 1;
        err = nullptr;
        r = dwarf_global_formref_b(a, &ref, &isInfo, &err);
        if (r != DW_DLV_OK)
            fail("type reference resolution", dieOff,
                 dwarfErrorText(session_.dbg(), err) +
                     " (broken DW_AT_type reference)");
        out.offset = static_cast<U64>(ref);
        out.signature_unit = (isInfo == 0);
        return true;
    }

    U64 dieOffset(Dwarf_Die die) {
        Dwarf_Off off = 0;
        Dwarf_Error err = nullptr;
        if (dwarf_dieoffset(die, &off, &err) != DW_DLV_OK)
            fail("DIE offset", 0, dwarfErrorText(session_.dbg(), err));
        return static_cast<U64>(off);
    }

    Dwarf_Half dieTag(Dwarf_Die die, U64 off) {
        Dwarf_Half tag = 0;
        Dwarf_Error err = nullptr;
        if (dwarf_tag(die, &tag, &err) != DW_DLV_OK)
            fail("DIE tag read", off, dwarfErrorText(session_.dbg(), err));
        return tag;
    }

    // Strip typedef/const/volatile/restrict chains.  Returns the concrete
    // DIE offset; throws on an alias cycle.
    U64 stripAliases(U64 off) {
        U64 cur = off;
        std::vector<U64> chain;
        for (;;) {
            DieHandle dh(session_.dbg(), cur);
            Dwarf_Die die = dh.get();
            Dwarf_Half tag = dieTag(die, cur);
            if (!isAliasTag(tag)) return cur;
            for (U64 seen : chain)
                if (seen == cur)
                    fail("alias resolution", cur,
                         "cyclic typedef/qualifier chain");
            chain.push_back(cur);
            TypeRef tr;
            if (!readTypeRef(die, cur, tr))
                fail("alias resolution", cur,
                     "alias/qualifier DIE has no DW_AT_type");
            if (tr.signature_unit)
                fail("alias resolution", cur,
                     "alias points into an unsupported signature unit");
            cur = tr.offset;
        }
    }

    int resolveType(U64 off, Edge edge) {
        if (done_.count(off)) return id_by_off_.at(off);
        U64 concrete = stripAliases(off);
        if (done_.count(concrete)) return id_by_off_.at(concrete);
        auto building = id_by_off_.find(concrete);
        if (building != id_by_off_.end()) {
            // Placeholder for a node currently under construction.
            if (edge == Edge::Value && value_active_.count(concrete))
                fail("type resolution", concrete,
                     "pure by-value type cycle (aggregate/array embeds "
                     "itself without a pointer)");
            return building->second;  // pointer/indirect recursion
        }
        return buildConcrete(concrete);
    }

    int buildConcrete(U64 off) {
        DieHandle dh(session_.dbg(), off);
        Dwarf_Die die = dh.get();
        Dwarf_Half tag = dieTag(die, off);

        // Push a placeholder immediately so recursive references can resolve
        // to this id while the node is still being filled.  std::deque keeps
        // references to elements stable across further push_back calls.
        int id = static_cast<int>(nodes_.size());
        nodes_.push_back(Node{});
        id_by_off_[off] = id;
        Node &n = nodes_[id];
        n.die = off;

        switch (tag) {
        case DW_TAG_base_type: {
            n.kind = NodeKind::Base;
            U64 v = 0;
            if (readConst(die, DW_AT_byte_size, v, off) ==
                ConstResult::Constant) {
                n.byte_size = v;
                n.size_known = true;
            }
            if (readConst(die, DW_AT_encoding, v, off) ==
                ConstResult::Constant) {
                n.encoding = v;
                n.encoding_known = true;
            }
            break;
        }
        case DW_TAG_pointer_type: {
            n.kind = NodeKind::Pointer;
            U64 v = 0;
            if (readConst(die, DW_AT_byte_size, v, off) ==
                ConstResult::Constant) {
                n.ptr_size = v;
            } else {
                // No explicit size: take the address size of the owning CU,
                // never the host pointer width.
                Dwarf_Half addrSize = 0;
                Dwarf_Error err = nullptr;
                if (dwarf_get_die_address_size(die, &addrSize, &err) ==
                    DW_DLV_OK && addrSize != 0) {
                    n.ptr_size = addrSize;
                } else {
                    if (err != nullptr) dwarf_dealloc_error(session_.dbg(), err);
                    fail("pointer layout", off,
                         "pointer_type has no DW_AT_byte_size and CU address "
                         "size is unavailable");
                }
            }
            TypeRef tr;
            if (readTypeRef(die, off, tr))
                n.pointee = resolveReference(tr, Edge::Ref);
            else
                n.pointee = void_id_;  // DW_AT_type absent -> void*
            break;
        }
        case DW_TAG_array_type: {
            n.kind = NodeKind::Array;
            value_active_.insert(off);
            parseArray(die, off, n);
            value_active_.erase(off);
            break;
        }
        case DW_TAG_structure_type:
        case DW_TAG_union_type: {
            bool isUnion = (tag == DW_TAG_union_type);
            n.kind = isUnion ? NodeKind::Union : NodeKind::Struct;
            n.is_union = isUnion;
            U64 v = 0;
            if (readConst(die, DW_AT_byte_size, v, off) ==
                ConstResult::Constant) {
                n.agg_size = v;
                n.agg_size_known = true;
            }
            if (readFlag(die, DW_AT_declaration, off)) {
                // Forward declaration / incomplete definition: never zero size.
                n.kind = NodeKind::Unknown;
                n.note = isUnion
                    ? "forward-declared union (DW_AT_declaration, no layout)"
                    : "forward-declared structure (DW_AT_declaration, no "
                      "layout)";
                done_.insert(off);
                return id;
            }
            value_active_.insert(off);
            parseAggregate(die, off, n);
            value_active_.erase(off);
            break;
        }
        default: {
            n.kind = NodeKind::Unknown;
            std::ostringstream os;
            os << "unsupported DIE tag 0x" << std::hex << tag;
            n.note = os.str() +
                     " (outside the supported layout tag set)";
            break;
        }
        }

        done_.insert(off);
        return id;
    }

    void parseArray(Dwarf_Die arrayDie, U64 arrayOff, Node &n) {
        // Dimensions come from ordered DW_TAG_subrange_type children.  Some
        // producers put DW_AT_count / bounds directly on the array DIE.
        Dwarf_Die child = nullptr;
        Dwarf_Error err = nullptr;
        int r = dwarf_child(arrayDie, &child, &err);
        if (r == DW_DLV_ERROR)
            fail("array children", arrayOff,
                 dwarfErrorText(session_.dbg(), err));
        if (r == DW_DLV_OK) {
            Dwarf_Die cur = child;
            while (cur != nullptr) {
                U64 childOff = dieOffset(cur);
                Dwarf_Half tag = dieTag(cur, childOff);
                if (tag == DW_TAG_subrange_type) {
                    ArrayDim d;
                    d.die = childOff;
                    U64 v = 0;
                    ConstResult cr =
                        readConst(cur, DW_AT_count, v, childOff);
                    if (cr == ConstResult::Constant) {
                        d.count = v;
                        d.known = true;
                    } else {
                        U64 upper = 0, lower = 0;
                        ConstResult cu =
                            readConst(cur, DW_AT_upper_bound, upper, childOff);
                        ConstResult cl =
                            readConst(cur, DW_AT_lower_bound, lower, childOff);
                        if (cu == ConstResult::Constant) {
                            I128 cnt =
                                static_cast<I128>(upper) -
                                (cl == ConstResult::Constant
                                     ? static_cast<I128>(lower)
                                     : 0) +
                                1;
                            if (cnt < 0 || cnt >
                                             std::numeric_limits<U64>::max())
                                fail("array bounds", childOff,
                                     "array dimension count is negative or "
                                     "overflows");
                            d.count = static_cast<U64>(cnt);
                            d.known = true;
                        } else if (cu == ConstResult::NonConstant ||
                                   cl == ConstResult::NonConstant) {
                            d.known = false;
                        }
                        // Absent bounds -> unknown dimension.
                    }
                    n.dims.push_back(d);
                }
                Dwarf_Die next = nullptr;
                err = nullptr;
                int sr = dwarf_siblingof_b(session_.dbg(), cur, 1, &next, &err);
                dwarf_dealloc_die(cur);
                if (sr == DW_DLV_NO_ENTRY) break;
                if (sr != DW_DLV_OK)
                    fail("array sibling", childOff,
                         dwarfErrorText(session_.dbg(), err));
                cur = next;
            }
        }
        // Direct count/bounds on the array itself (single dimension).
        if (n.dims.empty()) {
            U64 v = 0;
            if (readConst(arrayDie, DW_AT_count, v, arrayOff) ==
                ConstResult::Constant) {
                n.dims.push_back(ArrayDim{v, true, arrayOff});
            } else {
                U64 upper = 0, lower = 0;
                ConstResult cu =
                    readConst(arrayDie, DW_AT_upper_bound, upper, arrayOff);
                ConstResult cl =
                    readConst(arrayDie, DW_AT_lower_bound, lower, arrayOff);
                if (cu == ConstResult::Constant) {
                    I128 cnt = static_cast<I128>(upper) -
                               (cl == ConstResult::Constant
                                    ? static_cast<I128>(lower)
                                    : 0) + 1;
                    if (cnt < 0 || cnt > std::numeric_limits<U64>::max())
                        fail("array bounds", arrayOff,
                             "array dimension count is negative or overflows");
                    n.dims.push_back(
                        ArrayDim{static_cast<U64>(cnt), true, arrayOff});
                } else {
                    n.dims.push_back(ArrayDim{0, false, arrayOff});
                }
            }
        }
        TypeRef tr;
        if (readTypeRef(arrayDie, arrayOff, tr))
            n.elem = resolveReference(tr, Edge::Value);
        else
            n.elem = makeUnknown(arrayOff, "array_type has no DW_AT_type");

        // Flatten nested array DIEs so that [3][4] represented as nested
        // array types compares equal to one array with two subranges.
        int guard = 0;
        while (n.elem >= 0 && nodes_.at(n.elem).kind == NodeKind::Array) {
            const Node &inner = nodes_.at(n.elem);
            n.dims.insert(n.dims.begin() + n.dims.size(), inner.dims.begin(),
                          inner.dims.end());
            n.elem = inner.elem;
            if (++guard > 100000)
                fail("array layout", arrayOff, "array nesting cycle");
        }
    }

    void parseAggregate(Dwarf_Die aggDie, U64 aggOff, Node &n) {
        Dwarf_Die child = nullptr;
        Dwarf_Error err = nullptr;
        int r = dwarf_child(aggDie, &child, &err);
        if (r == DW_DLV_ERROR)
            fail("aggregate children", aggOff,
                 dwarfErrorText(session_.dbg(), err));
        unsigned memberOrdinal = 0;
        if (r == DW_DLV_OK) {
            Dwarf_Die cur = child;
            while (cur != nullptr) {
                U64 childOff = dieOffset(cur);
                Dwarf_Half tag = dieTag(cur, childOff);
                if (tag == DW_TAG_member) {
                    Member m = parseMember(cur, childOff, memberOrdinal, n);
                    ++memberOrdinal;
                    n.members.push_back(std::move(m));
                } else if (tag == DW_TAG_inheritance) {
                    n.unsupported_layout = true;
                    n.unsupported_reason =
                        "DW_TAG_inheritance (inheritance/virtual base) is not "
                        "supported";
                }
                Dwarf_Die next = nullptr;
                err = nullptr;
                int sr = dwarf_siblingof_b(session_.dbg(), cur, 1, &next, &err);
                dwarf_dealloc_die(cur);
                if (sr == DW_DLV_NO_ENTRY) break;
                if (sr != DW_DLV_OK)
                    fail("aggregate sibling", childOff,
                         dwarfErrorText(session_.dbg(), err));
                cur = next;
            }
        }
        // Validate every normalized member range against the container size.
        if (n.agg_size_known) {
            I128 containerBits =
                static_cast<I128>(n.agg_size) * 8;
            for (const Member &m : n.members) {
                if (m.coord_known && m.width_known &&
                    static_cast<I128>(m.coord) +
                            static_cast<I128>(m.width) >
                        containerBits) {
                    fail("member layout", m.die,
                         "member bit range exceeds enclosing aggregate size");
                }
            }
        }
    }

    Member parseMember(Dwarf_Die mdie, U64 moff, unsigned ordinal,
                       const Node &container) {
        Member m;
        m.die = moff;
        m.orig_index = ordinal;
        const bool isUnion = container.kind == NodeKind::Union;

        U64 v = 0;
        ConstResult locCr =
            readConst(mdie, DW_AT_data_member_location, v, moff);
        U64 loc = 0;
        if (locCr == ConstResult::Constant) loc = v;

        bool haveBo = false, haveBs = false, haveDbo = false, haveMbs = false;
        U64 bo = 0, bs = 0, dbo = 0, mbs = 0;
        if (readConst(mdie, DW_AT_bit_offset, v, moff) ==
            ConstResult::Constant) {
            haveBo = true; bo = v;
        }
        if (readConst(mdie, DW_AT_bit_size, v, moff) ==
            ConstResult::Constant) {
            haveBs = true; bs = v;
        }
        if (readConst(mdie, DW_AT_data_bit_offset, v, moff) ==
            ConstResult::Constant) {
            haveDbo = true; dbo = v;
        }
        if (readConst(mdie, DW_AT_byte_size, v, moff) ==
            ConstResult::Constant) {
            haveMbs = true; mbs = v;
        }

        TypeRef tr;
        if (readTypeRef(mdie, moff, tr))
            m.target = resolveReference(tr, Edge::Value);
        else
            m.target = makeUnknown(moff, "member has no DW_AT_type");

        // Storage unit size: member byte_size wins, otherwise target size.
        std::optional<U64> targetSize = knownByteSize(m.target, moff);
        bool storageKnown = haveMbs || targetSize.has_value();
        U64 storageBytes = haveMbs ? mbs
                                   : (targetSize.has_value() ? *targetSize : 0);
        I128 storageBits = static_cast<I128>(storageBytes) * 8;

        if (haveDbo) {
            // New-style DWARF4 bit field: data_bit_offset is already the bit
            // coordinate from the container start.
            m.coord_known = true;
            m.coord = dbo;
            if (haveBs) {
                m.width_known = true;
                m.width = bs;
                if (storageKnown && static_cast<I128>(bs) > storageBits)
                    fail("bit field layout", moff,
                         "bit_size exceeds storage unit size");
            } else if (targetSize.has_value()) {
                m.width_known = true;
                m.width = checkedMul8(*targetSize, "member width", moff);
            } else {
                m.layout_note = "bit field lacks bit_size and target size";
            }
            // If the legacy encoding is present too, both normalizations must
            // agree.
            if (haveBo) {
                bool locUsable =
                    locCr == ConstResult::Constant ||
                    (locCr == ConstResult::Absent && isUnion);
                U64 effLoc = locCr == ConstResult::Constant
                                 ? loc
                                 : (isUnion ? 0 : 0);
                if (locUsable && haveBs && storageKnown) {
                    I128 oldCoord =
                        static_cast<I128>(effLoc) * 8 + storageBits -
                        static_cast<I128>(bo) - static_cast<I128>(bs);
                    if (oldCoord >= 0 &&
                        oldCoord <= std::numeric_limits<U64>::max() &&
                        static_cast<U64>(oldCoord) != dbo)
                        fail("bit field layout", moff,
                             "data_bit_offset and legacy bit_offset "
                             "encodings disagree");
                }
            }
        } else if (haveBo) {
            // Legacy bit field.  Coordinate formula is endian dependent:
            //   little: location*8 + storage_bits - bit_offset - bit_size
            //   big   : location*8 + bit_offset
            bool locKnown = false;
            U64 effLoc = 0;
            if (locCr == ConstResult::Constant) {
                locKnown = true;
                effLoc = loc;
            } else if (locCr == ConstResult::Absent && isUnion) {
                locKnown = true;
                effLoc = 0;  // union defaults to location 0
            } else if (locCr == ConstResult::NonConstant) {
                m.layout_note =
                    "data_member_location is a runtime expression, unsupported";
            } else {
                m.layout_note =
                    "legacy bit field missing constant data_member_location";
            }
            if (haveBs) {
                m.width_known = true;
                m.width = bs;
                if (storageKnown && static_cast<I128>(bs) > storageBits)
                    fail("bit field layout", moff,
                         "bit_size exceeds storage unit size");
            }
            if (locKnown && haveBs && storageKnown) {
                I128 coord128;
                if (elf_.bigEndian) {
                    coord128 = static_cast<I128>(effLoc) * 8 +
                               static_cast<I128>(bo);
                } else {
                    coord128 = static_cast<I128>(effLoc) * 8 + storageBits -
                               static_cast<I128>(bo) -
                               static_cast<I128>(bs);
                }
                if (coord128 < 0 ||
                    coord128 > std::numeric_limits<U64>::max())
                    fail("bit field layout", moff,
                         "legacy bit coordinate arithmetic wraps or is "
                         "negative");
                m.coord_known = true;
                m.coord = static_cast<U64>(coord128);
            } else if (!m.layout_note.empty()) {
                // note already set
            } else {
                m.layout_note =
                    "legacy bit field cannot be normalized (missing location, "
                    "bit_size or storage size)";
            }
        } else {
            // Plain member: coordinate is the constant member location times
            // eight bits.  Unions default to zero; struct members require a
            // constant location.
            if (locCr == ConstResult::Constant) {
                m.coord_known = true;
                m.coord = checkedMul8(loc, "member coordinate", moff);
            } else if (locCr == ConstResult::Absent && isUnion) {
                m.coord_known = true;
                m.coord = 0;
            } else if (locCr == ConstResult::NonConstant) {
                m.layout_note =
                    "data_member_location is a runtime expression, unsupported";
            } else {
                m.layout_note =
                    "structure member lacks a constant data_member_location";
            }
            if (targetSize.has_value()) {
                m.width_known = true;
                m.width = checkedMul8(*targetSize, "member width", moff);
            } else {
                m.layout_note = m.layout_note.empty()
                                    ? "member target size is unknown"
                                    : m.layout_note +
                                          "; member target size is unknown";
            }
        }
        return m;
    }
};

}  // namespace

// ---------------------------------------------------------------------------
// Comparison solver (three-valued coinductive relation with matching)
// ---------------------------------------------------------------------------

namespace {

enum class Level { Ok = 0, Uncertain = 1, Conflict = 2 };

struct Note {
    Level level = Level::Conflict;
    std::string path;
    U64 left_die = 0;
    U64 right_die = 0;
    std::string reason;
};

struct CheckResult {
    Level level = Level::Ok;
    std::vector<Note> notes;
};

class Solver {
public:
    Solver(const DwarfModel &left, const DwarfModel &right)
        : L_(left), R_(right) {}

    CheckResult run(int leftRoot, int rightRoot) {
        return checkPair(leftRoot, rightRoot, "root");
    }

private:
    const DwarfModel &L_;
    const DwarfModel &R_;
    std::vector<std::pair<int, int>> stack_;

    static Level worse(Level a, Level b) {
        return static_cast<int>(a) >= static_cast<int>(b) ? a : b;
    }

    static Note note(Level lv, const std::string &path, U64 ld, U64 rd,
                     const std::string &reason) {
        return Note{lv, path, ld, rd, reason};
    }

    CheckResult checkPair(int li, int ri, const std::string &path) {
        std::pair<int, int> key{li, ri};
        for (auto &p : stack_)
            if (p == key) return CheckResult{Level::Ok, {}};  // cycle closes
        stack_.push_back(key);
        CheckResult res = checkNode(li, ri, path);
        stack_.pop_back();
        return res;
    }

    CheckResult combine(CheckResult a, const CheckResult &b) {
        a.level = worse(a.level, b.level);
        a.notes.insert(a.notes.end(),
                       std::make_move_iterator(b.notes.begin()),
                       std::make_move_iterator(b.notes.end()));
        return a;
    }

    CheckResult checkNode(int li, int ri, const std::string &path) {
        const Node &a = L_.node(li);
        const Node &b = R_.node(ri);

        if (a.kind == NodeKind::Unknown || b.kind == NodeKind::Unknown) {
            CheckResult r;
            r.level = Level::Uncertain;
            std::string why =
                a.kind == NodeKind::Unknown ? a.note : b.note;
            U64 ld = a.die, rd = b.die;
            r.notes.push_back(note(
                Level::Uncertain, path, ld, rd,
                "unknown: cannot prove layout relation: " + why));
            return r;
        }

        if (a.kind != b.kind) {
            CheckResult r;
            r.level = Level::Conflict;
            r.notes.push_back(note(
                Level::Conflict, path, a.die, b.die,
                std::string("kind: incompatible type kinds (") +
                    kindName(a.kind) + " vs " + kindName(b.kind) + ")"));
            return r;
        }

        switch (a.kind) {
        case NodeKind::Base:
            return checkBase(a, b, path);
        case NodeKind::Void:
            return CheckResult{Level::Ok, {}};
        case NodeKind::Pointer:
            return checkPointer(a, b, path);
        case NodeKind::Array:
            return checkArray(a, b, path);
        case NodeKind::Struct:
        case NodeKind::Union:
            return checkAggregate(a, b, path);
        default:
            CheckResult r;
            r.level = Level::Uncertain;
            r.notes.push_back(note(Level::Uncertain, path, a.die, b.die,
                                   "unknown: unhandled node kind"));
            return r;
        }
    }

    static const char *kindName(NodeKind k) {
        switch (k) {
        case NodeKind::Unknown: return "unknown";
        case NodeKind::Void: return "void";
        case NodeKind::Base: return "base_type";
        case NodeKind::Pointer: return "pointer_type";
        case NodeKind::Array: return "array_type";
        case NodeKind::Struct: return "structure_type";
        case NodeKind::Union: return "union_type";
        }
        return "?";
    }

    CheckResult checkBase(const Node &a, const Node &b,
                          const std::string &path) {
        CheckResult r;
        if (a.size_known && b.size_known) {
            if (a.byte_size != b.byte_size) {
                r.level = Level::Conflict;
                r.notes.push_back(note(
                    Level::Conflict, path, a.die, b.die,
                    "size: base_type byte_size " +
                        std::to_string(a.byte_size) + " != " +
                        std::to_string(b.byte_size)));
            }
        } else {
            r.level = Level::Uncertain;
            r.notes.push_back(note(
                Level::Uncertain, path, a.die, b.die,
                "unknown: base_type byte_size missing on one side"));
        }
        if (a.encoding_known && b.encoding_known) {
            if (a.encoding != b.encoding) {
                r.level = worse(r.level, Level::Conflict);
                r.notes.push_back(note(
                    Level::Conflict, path, a.die, b.die,
                    "encoding: DW_AT_encoding " +
                        std::to_string(a.encoding) + " != " +
                        std::to_string(b.encoding)));
            }
        } else {
            r.level = worse(r.level, Level::Uncertain);
            r.notes.push_back(note(
                Level::Uncertain, path, a.die, b.die,
                "unknown: base_type encoding missing on one side"));
        }
        return r;
    }

    CheckResult checkPointer(const Node &a, const Node &b,
                             const std::string &path) {
        CheckResult r;
        if (a.ptr_size != b.ptr_size) {
            r.level = Level::Conflict;
            r.notes.push_back(note(
                Level::Conflict, path, a.die, b.die,
                "size: pointer byte width " + std::to_string(a.ptr_size) +
                    " != " + std::to_string(b.ptr_size)));
        }
        int va = L_.voidId(), vb = R_.voidId();
        bool aVoid = (a.pointee == va);
        bool bVoid = (b.pointee == vb);
        if (aVoid || bVoid) {
            if (aVoid != bVoid) {
                r.level = worse(r.level, Level::Conflict);
                r.notes.push_back(note(
                    Level::Conflict, path + ".pointer", a.die, b.die,
                    std::string("kind: pointer target is void on one side and ") +
                        kindName((aVoid ? R_.node(b.pointee).kind
                                       : L_.node(a.pointee).kind)) +
                        " on the other"));
            }
            // void/void needs no target comparison.
        } else {
            CheckResult t =
                checkPair(a.pointee, b.pointee, path + ".pointer");
            r = combine(std::move(r), std::move(t));
        }
        return r;
    }

    CheckResult checkArray(const Node &a, const Node &b,
                           const std::string &path) {
        CheckResult r;
        if (a.dims.size() != b.dims.size()) {
            r.level = Level::Conflict;
            r.notes.push_back(note(
                Level::Conflict, path, a.die, b.die,
                "size: array dimension count (rank) " +
                    std::to_string(a.dims.size()) + " != " +
                    std::to_string(b.dims.size())));
        }
        size_t common = std::min(a.dims.size(), b.dims.size());
        for (size_t k = 0; k < common; ++k) {
            const ArrayDim &da = a.dims[k];
            const ArrayDim &db = b.dims[k];
            std::string dp = path + ".array[" + std::to_string(k) + "]";
            if (da.known && db.known) {
                if (da.count != db.count) {
                    r.level = worse(r.level, Level::Conflict);
                    r.notes.push_back(note(
                        Level::Conflict, dp, da.die, db.die,
                        "size: array dimension " + std::to_string(k) +
                            " count " + std::to_string(da.count) + " != " +
                            std::to_string(db.count)));
                }
            } else {
                r.level = worse(r.level, Level::Uncertain);
                r.notes.push_back(note(
                    Level::Uncertain, dp, da.die, db.die,
                    "unknown: array dimension " + std::to_string(k) +
                        " bound/count missing"));
            }
        }
        CheckResult e = checkPair(a.elem, b.elem, path + ".array[]");
        r = combine(std::move(r), std::move(e));
        return r;
    }

    struct EdgeResult {
        Level tier = Level::Ok;
        std::vector<Note> notes;
    };

    // Deterministic Kuhn augmenting-path perfect matching.  Edges whose tier
    // is <= maxTier are usable.  Returns matchL[i] = matched R index.
    static bool perfectMatching(const std::vector<std::vector<Level>> &tier,
                                int n, Level maxTier,
                                std::vector<int> &matchL) {
        std::vector<int> matchR(n, -1);  // R j -> L i
        std::vector<int> seen(n);
        std::function<bool(int)> augment = [&](int i) -> bool {
            for (int j = 0; j < n; ++j) {
                if (static_cast<int>(tier[i][j]) >
                    static_cast<int>(maxTier))
                    continue;
                if (seen[j]) continue;
                seen[j] = 1;
                if (matchR[j] == -1 || augment(matchR[j])) {
                    matchR[j] = i;
                    return true;
                }
            }
            return false;
        };
        for (int i = 0; i < n; ++i) {
            std::fill(seen.begin(), seen.end(), 0);
            if (!augment(i)) return false;
        }
        matchL.assign(n, -1);
        for (int j = 0; j < n; ++j)
            if (matchR[j] != -1) matchL[matchR[j]] = j;
        return true;
    }

    CheckResult checkAggregate(const Node &a, const Node &b,
                               const std::string &path) {
        CheckResult agg;
        // Container kind is already known equal (struct vs union is distinct).
        if (a.agg_size_known && b.agg_size_known) {
            if (a.agg_size != b.agg_size) {
                agg.level = Level::Conflict;
                agg.notes.push_back(note(
                    Level::Conflict, path, a.die, b.die,
                    "size: " + std::string(a.is_union ? "union" : "structure") +
                        " total byte_size " + std::to_string(a.agg_size) +
                        " != " + std::to_string(b.agg_size)));
            }
        } else {
            agg.level = Level::Uncertain;
            agg.notes.push_back(note(
                Level::Uncertain, path, a.die, b.die,
                "unknown: aggregate total byte_size missing on one side"));
        }
        if (a.unsupported_layout || b.unsupported_layout) {
            agg.level = worse(agg.level, Level::Uncertain);
            agg.notes.push_back(note(
                Level::Uncertain, path, a.die, b.die,
                "unsupported: inheritance/virtual base present (" +
                    (a.unsupported_layout ? a.unsupported_reason
                                          : b.unsupported_reason) + ")"));
        }

        const std::vector<Member> &am = a.members;
        const std::vector<Member> &bm = b.members;
        int n = static_cast<int>(am.size());
        int m = static_cast<int>(bm.size());

        CheckResult matchRes;
        if (n != m) {
            matchRes.level = Level::Conflict;
            std::string la, rb;
            for (int i = 0; i < n; ++i)
                la += (i ? "," : "") + std::to_string(i);
            for (int j = 0; j < m; ++j)
                rb += (j ? "," : "") + std::to_string(j);
            matchRes.notes.push_back(note(
                Level::Conflict, path, a.die, b.die,
                "member-matching: member multiplicity differs (left count=" +
                    std::to_string(n) + " indices=[" + la +
                    "], right count=" + std::to_string(m) + " indices=[" + rb +
                    "]); no bijection preserving member multiset"));
            return combine(std::move(agg), std::move(matchRes));
        }

        // Build the candidate edge matrix.  Every (L member, R member) pair
        // is a candidate; hard layout facts set the edge tier and attach
        // bit-range notes; the target relation is checked recursively.
        std::vector<std::vector<Level>> tiers(n,
                                              std::vector<Level>(n));
        std::vector<std::vector<std::vector<Note>>> edgeNotes(
            n, std::vector<std::vector<Note>>(n));
        for (int i = 0; i < n; ++i) {
            for (int j = 0; j < n; ++j) {
                const Member &lm = am[i];
                const Member &rm = bm[j];
                Level tier = Level::Ok;
                std::vector<Note> en;
                std::string mp =
                    path + ".member[" + std::to_string(lm.orig_index) + "]";

                if (lm.coord_known && rm.coord_known &&
                    lm.coord != rm.coord) {
                    tier = Level::Conflict;
                    en.push_back(note(
                        Level::Conflict, mp, lm.die, rm.die,
                        "bit-range: bit coordinate mismatch left coord=" +
                            std::to_string(lm.coord) + " width=" +
                            std::to_string(lm.width_known ? lm.width : 0) +
                            " vs right coord=" + std::to_string(rm.coord) +
                            " width=" +
                            std::to_string(rm.width_known ? rm.width : 0)));
                } else if (!lm.coord_known || !rm.coord_known) {
                    tier = Level::Uncertain;
                    en.push_back(note(
                        Level::Uncertain, mp, lm.die, rm.die,
                        "unsupported/unknown: member bit coordinate not "
                        "normalizable (" +
                            (lm.coord_known ? rm.layout_note
                                            : lm.layout_note) + ")"));
                }
                if (lm.width_known && rm.width_known &&
                    lm.width != rm.width) {
                    tier = Level::Conflict;
                    en.push_back(note(
                        Level::Conflict, mp, lm.die, rm.die,
                        "bit-range: bit width mismatch left width=" +
                            std::to_string(lm.width) + " coord=" +
                            std::to_string(lm.coord_known ? lm.coord : 0) +
                            " vs right width=" + std::to_string(rm.width) +
                            " coord=" +
                            std::to_string(rm.coord_known ? rm.coord : 0)));
                } else if (!lm.width_known || !rm.width_known) {
                    tier = worse(tier, Level::Uncertain);
                    en.push_back(note(
                        Level::Uncertain, mp, lm.die, rm.die,
                        "unknown: member bit width missing (" +
                            (lm.width_known ? rm.layout_note
                                            : lm.layout_note) + ")"));
                }

                CheckResult tr = checkPair(lm.target, rm.target, mp);
                tier = worse(tier, tr.level);
                en.insert(en.end(),
                          std::make_move_iterator(tr.notes.begin()),
                          std::make_move_iterator(tr.notes.end()));
                tiers[i][j] = tier;
                edgeNotes[i][j] = std::move(en);
            }
        }

        std::vector<int> perm;
        if (perfectMatching(tiers, n, Level::Ok, perm)) {
            matchRes.level = Level::Ok;
        } else if (perfectMatching(tiers, n, Level::Uncertain, perm)) {
            matchRes.level = Level::Uncertain;
            for (int i = 0; i < n; ++i) {
                int j = perm[i];
                for (auto &nt : edgeNotes[i][j])
                    if (static_cast<int>(nt.level) >=
                        static_cast<int>(Level::Uncertain))
                        matchRes.notes.push_back(std::move(nt));
            }
        } else {
            // No bijection avoiding definite conflicts.  Keep a deterministic
            // permutation trace, but surface every definite conflict found on
            // candidate edges so a deep scalar mismatch cannot be hidden by the
            // particular permutation the matcher landed on.  The summary below
            // gives the candidate index sets instead of inventing one fixed
            // wrong pairing.
            perfectMatching(tiers, n, Level::Conflict, perm);
            matchRes.level = Level::Conflict;
            for (int i = 0; i < n; ++i)
                for (int j = 0; j < n; ++j)
                    for (Note &nt : edgeNotes[i][j])
                        matchRes.notes.push_back(std::move(nt));
            matchRes.notes.push_back(
                memberMatchingSummary(path, a, b, am, bm));
        }
        return combine(std::move(agg), std::move(matchRes));
    }

    static Note memberMatchingSummary(const std::string &path, const Node &a,
                                       const Node &b,
                                       const std::vector<Member> &am,
                                       const std::vector<Member> &bm) {
        std::ostringstream r;
        r << "member-matching: no multiplicity-preserving bijection with "
             "equal bit coordinate/width and compatible targets at "
          << path << "; left candidate indices=[";
        for (size_t i = 0; i < am.size(); ++i)
            r << (i ? "," : "") << am[i].orig_index;
        r << "], right candidate indices=[";
        for (size_t j = 0; j < bm.size(); ++j)
            r << (j ? "," : "") << bm[j].orig_index;
        r << "]";
        // Group candidate sets by normalized layout key.
        std::map<std::pair<U64, U64>, std::pair<std::vector<U64>,
                                                 std::vector<U64>>>
            groups;
        std::vector<U64> flexL, flexR;
        for (const Member &m : am) {
            if (m.coord_known && m.width_known)
                groups[{m.coord, m.width}].first.push_back(m.orig_index);
            else
                flexL.push_back(m.orig_index);
        }
        for (const Member &m : bm) {
            if (m.coord_known && m.width_known)
                groups[{m.coord, m.width}].second.push_back(m.orig_index);
            else
                flexR.push_back(m.orig_index);
        }
        for (auto &kv : groups) {
            r << "; key(coord=" << kv.first.first << ",width="
              << kv.first.second << ") left=[";
            for (size_t i = 0; i < kv.second.first.size(); ++i)
                r << (i ? "," : "") << kv.second.first[i];
            r << "] right=[";
            for (size_t j = 0; j < kv.second.second.size(); ++j)
                r << (j ? "," : "") << kv.second.second[j];
            r << "]";
        }
        if (!flexL.empty() || !flexR.empty()) {
            r << "; layout-unknown left=[";
            for (size_t i = 0; i < flexL.size(); ++i)
                r << (i ? "," : "") << flexL[i];
            r << "] right=[";
            for (size_t j = 0; j < flexR.size(); ++j)
                r << (j ? "," : "") << flexR[j];
            r << "]";
        }
        return note(Level::Conflict, path, a.die, b.die, r.str());
    }
};

}  // namespace

// ---------------------------------------------------------------------------
// Public entry point
// ---------------------------------------------------------------------------

Comparison compare(const std::string &left_elf, U64 left_info_die,
                   const std::string &right_elf, U64 right_info_die) {
    try {
        DwarfModel left(left_elf, left_info_die);
        DwarfModel right(right_elf, right_info_die);

        int lr = left.root(left_info_die);
        int rr = right.root(right_info_die);

        Solver solver(left, right);
        CheckResult res = solver.run(lr, rr);

        Comparison out;
        if (res.level == Level::Ok) {
            out.verdict = Verdict::compatible;
        } else if (res.level == Level::Uncertain) {
            out.verdict = Verdict::indeterminate;
        } else {
            out.verdict = Verdict::incompatible;
        }

        // Deterministic de-duplication of identical notes while preserving order.
        std::set<std::tuple<std::string, U64, U64, std::string>> seen;
        for (const Note &n : res.notes) {
            auto key = std::make_tuple(n.path, n.left_die, n.right_die, n.reason);
            if (!seen.insert(key).second) continue;
            out.witnesses.push_back(
                Witness{n.path, n.left_die, n.right_die, n.reason});
        }
        if (out.witnesses.empty() && out.verdict != Verdict::compatible) {
            out.witnesses.push_back(Witness{
                "root", left_info_die, right_info_die,
                out.verdict == Verdict::incompatible
                    ? "incompatible: no compatible layout relation found"
                    : "unknown: layout cannot be fully determined"});
        }
        return out;
    } catch (const std::exception &e) {
        // Attach the query identity so every source error names both inputs
        // and root offsets; the inner message carries the offending DIE.
        throw std::runtime_error(
            std::string("dwarf_layout::compare(left=") + left_elf + "@" +
            std::to_string(left_info_die) + ", right=" + right_elf + "@" +
            std::to_string(right_info_die) + "): " + e.what());
    }
}

}  // namespace dwarf_layout
