#include "layout_internal.hh"
#include "dwarf.h"
#include <deque>
#include <limits>
#include <sstream>
#include <utility>

namespace dwarf_layout {
namespace {

constexpr unsigned kTagTypedef = DW_TAG_typedef;
constexpr unsigned kTagConst = DW_TAG_const_type;
constexpr unsigned kTagVolatile = DW_TAG_volatile_type;
constexpr unsigned kTagRestrict = DW_TAG_restrict_type;

bool isAliasTag(unsigned tag) {
    return tag == kTagTypedef || tag == kTagConst || tag == kTagVolatile ||
           tag == kTagRestrict;
}

} // namespace

ObjectReader::ObjectReader(const std::string &path, Dwarf_Off root_offset)
    : path_(path), root_offset_(root_offset) {
    Dwarf_Error err = nullptr;
    int rc = dwarf_init_path(path.c_str(), nullptr, 0, DW_GROUPNUMBER_ANY,
                             nullptr, nullptr, &dbg_, &err);
    if (rc != DW_DLV_OK) {
        std::ostringstream os;
        os << path << ": cannot open as DWARF object"
           << (err ? std::string(": ") + dwarf_errmsg(err) : "");
        if (err)
            dwarf_dealloc_error(dbg_, err);
        throw std::runtime_error(os.str());
    }
    Dwarf_Small ftype = 0;
    Dwarf_Bool big = 0;
    rc = dwarf_machine_architecture_a(dbg_, &ftype, nullptr, &big, nullptr,
                                      nullptr, nullptr, nullptr, nullptr,
                                      nullptr, nullptr, nullptr);
    if (rc != DW_DLV_OK || ftype != DW_FTYPE_ELF)
        throw std::runtime_error(path +
                                 ": only linked, uncompressed ELF is supported");
    big_endian_ = big != 0;
}

ObjectReader::~ObjectReader() {
    if (dbg_)
        dwarf_finish(dbg_);
}

void ObjectReader::fail(Dwarf_Off die, const std::string &what) {
    std::ostringstream os;
    os << path_ << " root DIE " << root_offset_ << " DIE " << die << ": "
       << what;
    throw std::runtime_error(os.str());
}

Dwarf_Die ObjectReader::openDie(Dwarf_Off off) {
    Dwarf_Die die = nullptr;
    Dwarf_Error err = nullptr;
    int rc = dwarf_offdie_b(dbg_, off, 1, &die, &err);
    if (rc == DW_DLV_ERROR) {
        std::string msg = err ? dwarf_errmsg(err) : "invalid reference";
        if (err)
            dwarf_dealloc_error(dbg_, err);
        fail(off, "broken DIE reference (" + msg + ")");
    }
    if (rc != DW_DLV_OK)
        fail(off, "broken DIE reference");
    Dwarf_Half version = 0, offset_size = 0, address_size = 0;
    Dwarf_Bool is_info = 0, is_dwo = 0;
    rc = dwarf_cu_header_basics(die, &version, &is_info, &is_dwo,
                                &offset_size, &address_size, nullptr, nullptr,
                                nullptr, nullptr, &err);
    if (rc != DW_DLV_OK) {
        std::string msg = err ? dwarf_errmsg(err) : "CU header unavailable";
        if (err)
            dwarf_dealloc_error(dbg_, err);
        fail(off, msg);
    }
    if (!is_info || is_dwo || version != 4)
        fail(off, "only ordinary DWARF4 .debug_info compile units are supported");
    if (address_size != 4 && address_size != 8)
        fail(off, "unsupported CU address size");
    address_size_ = address_size;
    return die;
}

Dwarf_Off ObjectReader::dieOffset(Dwarf_Die die) {
    Dwarf_Off off = 0;
    Dwarf_Error err = nullptr;
    if (dwarf_dieoffset(die, &off, &err) != DW_DLV_OK) {
        std::string msg = err ? dwarf_errmsg(err) : "die offset";
        if (err)
            dwarf_dealloc_error(dbg_, err);
        throw std::runtime_error(path_ + ": " + msg);
    }
    return off;
}

bool ObjectReader::attrU(Dwarf_Die die, unsigned attr, std::uint64_t &out) {
    Dwarf_Attribute a = nullptr;
    Dwarf_Error err = nullptr;
    if (dwarf_attr(die, attr, &a, &err) == DW_DLV_NO_ENTRY)
        return false;
    if (err) {
        std::string msg = dwarf_errmsg(err);
        dwarf_dealloc_error(dbg_, err);
        throw std::runtime_error(path_ + ": " + msg);
    }
    Dwarf_Unsigned v = 0;
    if (dwarf_formudata(a, &v, &err) != DW_DLV_OK) {
        std::string msg = err ? dwarf_errmsg(err) : "constant attribute";
        dwarf_dealloc_attribute(a);
        if (err)
            dwarf_dealloc_error(dbg_, err);
        throw std::runtime_error(path_ + ": " + msg);
    }
    dwarf_dealloc_attribute(a);
    out = v;
    return true;
}

// Signed view of a constant: data*/sdata/implicit_const sign-extend, udata is
// range-checked. libdwarf's dwarf_formsdata rejects DW_FORM_udata outright.
bool ObjectReader::attrS(Dwarf_Die die, unsigned attr, std::int64_t &out) {
    int form = attrForm(die, attr);
    if (form < 0)
        return false;
    if (form == DW_FORM_udata) {
        std::uint64_t v = 0;
        if (!attrU(die, attr, v))
            return false;
        if (v > static_cast<std::uint64_t>(
                    std::numeric_limits<std::int64_t>::max()))
            fail(dieOffset(die), "constant out of signed range");
        out = static_cast<std::int64_t>(v);
        return true;
    }
    Dwarf_Attribute a = nullptr;
    Dwarf_Error err = nullptr;
    if (dwarf_attr(die, attr, &a, &err) != DW_DLV_OK) {
        std::string msg = err ? dwarf_errmsg(err) : "constant attribute";
        if (err)
            dwarf_dealloc_error(dbg_, err);
        throw std::runtime_error(path_ + ": " + msg);
    }
    Dwarf_Signed v = 0;
    if (dwarf_formsdata(a, &v, &err) != DW_DLV_OK) {
        std::string msg = err ? dwarf_errmsg(err) : "signed constant attribute";
        dwarf_dealloc_attribute(a);
        if (err)
            dwarf_dealloc_error(dbg_, err);
        throw std::runtime_error(path_ + ": " + msg);
    }
    dwarf_dealloc_attribute(a);
    out = v;
    return true;
}

int ObjectReader::attrForm(Dwarf_Die die, unsigned attr) {
    Dwarf_Attribute a = nullptr;
    Dwarf_Error err = nullptr;
    int rc = dwarf_attr(die, attr, &a, &err);
    if (rc == DW_DLV_NO_ENTRY)
        return -1;
    if (rc == DW_DLV_ERROR) {
        std::string msg = err ? dwarf_errmsg(err) : "attribute";
        if (err)
            dwarf_dealloc_error(dbg_, err);
        throw std::runtime_error(path_ + ": " + msg);
    }
    Dwarf_Half form = 0;
    if (dwarf_whatform(a, &form, &err) != DW_DLV_OK) {
        std::string msg = err ? dwarf_errmsg(err) : "attribute form";
        dwarf_dealloc_attribute(a);
        if (err)
            dwarf_dealloc_error(dbg_, err);
        throw std::runtime_error(path_ + ": " + msg);
    }
    dwarf_dealloc_attribute(a);
    return static_cast<int>(form);
}

Dwarf_Off ObjectReader::resolveAlias(Dwarf_Off off) {
    std::unordered_set<Dwarf_Off> seen;
    Dwarf_Off cur = off;
    while (true) {
        if (!seen.insert(cur).second)
            fail(cur, "alias/qualifier cycle");
        Dwarf_Die die = openDie(cur);
        Dwarf_Half tag = 0;
        Dwarf_Error err = nullptr;
        if (dwarf_tag(die, &tag, &err) != DW_DLV_OK) {
            std::string msg = err ? dwarf_errmsg(err) : "die tag";
            if (err)
                dwarf_dealloc_error(dbg_, err);
            fail(cur, msg);
        }
        if (!isAliasTag(tag))
            return cur;
        Dwarf_Attribute a = nullptr;
        if (dwarf_attr(die, DW_AT_type, &a, &err) != DW_DLV_OK) {
            std::string msg = err ? dwarf_errmsg(err) : "alias target";
            if (err)
                dwarf_dealloc_error(dbg_, err);
            fail(cur, "alias without type target (" + msg + ")");
        }
        Dwarf_Off ref = 0;
        Dwarf_Bool is_info = 0;
        if (dwarf_global_formref_b(a, &ref, &is_info, &err) != DW_DLV_OK ||
            !is_info) {
            std::string msg = err ? dwarf_errmsg(err) : "type reference";
            dwarf_dealloc_attribute(a);
            if (err)
                dwarf_dealloc_error(dbg_, err);
            fail(cur, "broken type reference (" + msg + ")");
        }
        dwarf_dealloc_attribute(a);
        cur = ref;
    }
}

Dwarf_Off ObjectReader::typeTarget(Dwarf_Die die, bool required) {
    Dwarf_Attribute a = nullptr;
    Dwarf_Error err = nullptr;
    int rc = dwarf_attr(die, DW_AT_type, &a, &err);
    if (rc == DW_DLV_NO_ENTRY) {
        if (required)
            fail(dieOffset(die), "missing DW_AT_type");
        return 0;
    }
    if (rc == DW_DLV_ERROR) {
        std::string msg = err ? dwarf_errmsg(err) : "type attribute";
        if (err)
            dwarf_dealloc_error(dbg_, err);
        fail(dieOffset(die), msg);
    }
    Dwarf_Off ref = 0;
    Dwarf_Bool is_info = 0;
    if (dwarf_global_formref_b(a, &ref, &is_info, &err) != DW_DLV_OK ||
        !is_info) {
        std::string msg = err ? dwarf_errmsg(err) : "type reference";
        dwarf_dealloc_attribute(a);
        if (err)
            dwarf_dealloc_error(dbg_, err);
        fail(dieOffset(die), "broken type reference (" + msg + ")");
    }
    dwarf_dealloc_attribute(a);
    return ref;
}

bool ObjectReader::checkedAdd(std::uint64_t a, std::uint64_t b,
                              std::uint64_t &r) {
    if (a > std::numeric_limits<std::uint64_t>::max() - b)
        return false;
    r = a + b;
    return true;
}

bool ObjectReader::checkedMul8(std::uint64_t bytes, std::uint64_t &bits) {
    if (bytes > std::numeric_limits<std::uint64_t>::max() / 8)
        return false;
    bits = bytes * 8;
    return true;
}

std::uint64_t ObjectReader::buildUnknown(Dwarf_Die die,
                                         const std::string &reason) {
    Node n;
    n.kind = NodeKind::unknown;
    n.die = dieOffset(die);
    n.unsupported_reason = reason;
    nodes_.push_back(std::move(n));
    return nodes_.size() - 1;
}

void ObjectReader::buildUnknownInto(std::uint64_t id,
                                    const std::string &reason) {
    Node &n = nodes_[id];
    n.kind = NodeKind::unknown;
    n.unsupported_reason = reason;
}

bool ObjectReader::nodeByteSize(const Node &n, std::uint64_t &out) {
    switch (n.kind) {
    case NodeKind::base:
    case NodeKind::aggregate:
        if (!n.have_byte_size)
            return false;
        out = n.byte_size;
        return true;
    case NodeKind::pointer:
        out = n.pointer_bytes;
        return true;
    case NodeKind::array: {
        std::uint64_t elem_bytes = 0;
        if (!nodeByteSize(nodes_[n.element], elem_bytes))
            return false;
        std::uint64_t total = elem_bytes;
        for (std::uint64_t d : n.dimensions) {
            if (d == 0) {
                total = 0;
                continue;
            }
            if (total > std::numeric_limits<std::uint64_t>::max() / d)
                fail(n.die, "array total size wraps");
            total *= d;
        }
        out = total;
        return true;
    }
    case NodeKind::void_type:
    case NodeKind::unknown:
        return false;
    }
    return false;
}

void ObjectReader::buildBase(Dwarf_Die die, Dwarf_Off off, Node &n) {
    std::uint64_t size = 0, enc = 0;
    if (!attrU(die, DW_AT_byte_size, size) ||
        !attrU(die, DW_AT_encoding, enc)) {
        n.kind = NodeKind::unknown;
        n.unsupported_reason = "base type without byte_size or encoding";
        return;
    }
    n.kind = NodeKind::base;
    n.have_byte_size = true;
    n.byte_size = size;
    n.have_encoding = true;
    n.encoding = enc;
    (void)off;
}

void ObjectReader::buildPointer(Dwarf_Die die, Node &n) {
    n.kind = NodeKind::pointer;
    std::uint64_t size = 0;
    if (attrU(die, DW_AT_byte_size, size)) {
        if (size > std::numeric_limits<unsigned>::max())
            fail(n.die, "pointer byte_size overflow");
        n.pointer_bytes = static_cast<unsigned>(size);
    } else {
        n.pointer_bytes = address_size_;
    }
    Dwarf_Off target = typeTarget(die, false);
    n.has_pointee = true;
    if (!target) {
        if (void_id_ == static_cast<std::uint64_t>(-1)) {
            Node v;
            v.kind = NodeKind::void_type;
            nodes_.push_back(std::move(v));
            void_id_ = nodes_.size() - 1;
        }
        n.pointee = void_id_;
        return;
    }
    Dwarf_Off concrete = resolveAlias(target);
    // Pointer edges break the value chain: recursive pointers are legal.
    auto it = cache_.find(concrete);
    if (it != cache_.end())
        n.pointee = it->second;
    else
        n.pointee = buildNode(concrete);
}

void ObjectReader::buildArray(Dwarf_Die die, Node &n) {
    n.kind = NodeKind::array;
    Dwarf_Off elem = typeTarget(die, false);
    if (!elem) {
        n.kind = NodeKind::unknown;
        n.unsupported_reason = "array without element type";
        return;
    }
    Dwarf_Off concrete = resolveAlias(elem);
    n.element = buildValueNode(concrete);

    bool complete = true;
    std::vector<std::uint64_t> dims;
    Dwarf_Die child = nullptr;
    Dwarf_Error err = nullptr;
    int rc = dwarf_child(die, &child, &err);
    if (rc == DW_DLV_ERROR) {
        std::string msg = err ? dwarf_errmsg(err) : "array children";
        if (err)
            dwarf_dealloc_error(dbg_, err);
        fail(n.die, msg);
    }
    while (rc == DW_DLV_OK) {
        Dwarf_Half tag = 0;
        if (dwarf_tag(child, &tag, &err) != DW_DLV_OK) {
            std::string msg = err ? dwarf_errmsg(err) : "subrange tag";
            if (err)
                dwarf_dealloc_error(dbg_, err);
            fail(n.die, msg);
        }
        if (tag != DW_TAG_subrange_type) {
            complete = false;
            n.unsupported_reason = "array with non-subrange dimension";
        } else {
            std::uint64_t count = 0;
            bool have_count = attrU(child, DW_AT_count, count);
            std::int64_t lower = 0, upper = 0;
            bool have_lower = attrS(child, DW_AT_lower_bound, lower);
            bool have_upper = attrS(child, DW_AT_upper_bound, upper);
            if (!have_count && !have_upper) {
                complete = false;
                if (n.unsupported_reason.empty())
                    n.unsupported_reason = "array dimension without bounds";
            } else {
                std::uint64_t bound_count = 0;
                if (have_upper) {
                    std::int64_t lo = have_lower ? lower : 0;
                    if (upper < lo)
                        fail(dieOffset(child), "negative array dimension");
                    std::uint64_t span =
                        static_cast<std::uint64_t>(upper - lo);
                    if (span == std::numeric_limits<std::uint64_t>::max())
                        fail(dieOffset(child), "array dimension overflow");
                    bound_count = span + 1;
                }
                if (have_count && have_upper && bound_count != count)
                    fail(dieOffset(child),
                         "array count disagrees with lower/upper bounds");
                if (!have_count)
                    count = bound_count;
                dims.push_back(count);
            }
        }
        Dwarf_Die next = nullptr;
        int src = dwarf_siblingof_b(dbg_, child, 1, &next, &err);
        if (src == DW_DLV_NO_ENTRY) {
            dwarf_dealloc_die(child);
            child = nullptr;
            break;
        }
        if (src != DW_DLV_OK) {
            std::string msg = err ? dwarf_errmsg(err) : "array sibling";
            if (err)
                dwarf_dealloc_error(dbg_, err);
            fail(n.die, msg);
        }
        dwarf_dealloc_die(child);
        child = next;
        if (!child)
            break;
    }
    if (complete) {
        n.have_dimensions = true;
        n.dimension_count = dims.size();
        n.dimensions = std::move(dims);
    } else {
        n.kind = NodeKind::unknown;
    }
}

bool ObjectReader::memberPlace(Dwarf_Die die, const Node &target,
                               bool is_union, const Node &container,
                               BitRange &out, std::string &reason) {
    std::uint64_t bit_size = 0;
    bool is_bitfield = attrU(die, DW_AT_bit_size, bit_size);
    int loc_form = attrForm(die, DW_AT_data_member_location);
    if (loc_form == DW_FORM_exprloc) {
        reason = "member position expression is unsupported";
        return false;
    }
    auto isConstantForm = [](int f) {
        return f == DW_FORM_data1 || f == DW_FORM_data2 ||
               f == DW_FORM_data4 || f == DW_FORM_data8 ||
               f == DW_FORM_sdata || f == DW_FORM_udata ||
               f == DW_FORM_implicit_const;
    };
    std::int64_t loc_s = 0;
    bool have_loc = false;
    if (loc_form >= 0) {
        if (!isConstantForm(loc_form)) {
            reason = "member position has a non-constant form";
            return false;
        }
        have_loc = attrS(die, DW_AT_data_member_location, loc_s);
    }
    if (!have_loc && !is_union && !is_bitfield) {
        reason = "member without data_member_location";
        return false;
    }
    if (have_loc && loc_s < 0)
        fail(dieOffset(die), "negative member location");
    std::uint64_t location = have_loc ? static_cast<std::uint64_t>(loc_s) : 0;

    std::uint64_t start = 0;
    if (is_bitfield) {
        std::uint64_t new_off = 0;
        bool have_new = attrU(die, DW_AT_data_bit_offset, new_off);
        std::int64_t old_bit_off = 0;
        bool have_old = attrS(die, DW_AT_bit_offset, old_bit_off);
        std::uint64_t old_start = 0;
        bool old_ok = false;
        if (have_old || have_loc) {
            std::uint64_t storage_bits = 0;
            std::uint64_t member_bytes = 0;
            if (attrU(die, DW_AT_byte_size, member_bytes)) {
                if (!checkedMul8(member_bytes, storage_bits))
                    fail(dieOffset(die), "storage size wraps");
            } else if (nodeByteSize(target, member_bytes)) {
                if (!checkedMul8(member_bytes, storage_bits))
                    fail(dieOffset(die), "storage size wraps");
            } else {
                reason = "bitfield without determinable storage unit size";
                return false;
            }
            if (bit_size > storage_bits)
                fail(dieOffset(die), "bitfield wider than its storage unit");
            if (old_bit_off < 0 ||
                static_cast<std::uint64_t>(old_bit_off) + bit_size >
                    storage_bits)
                fail(dieOffset(die), "bitfield outside its storage unit");
            std::uint64_t loc_bits = 0;
            if (!checkedMul8(location, loc_bits))
                fail(dieOffset(die), "member location wraps");
            if (big_endian_) {
                if (!checkedAdd(loc_bits,
                                static_cast<std::uint64_t>(old_bit_off),
                                old_start))
                    fail(dieOffset(die), "bit offset wraps");
            } else {
                std::uint64_t tail = storage_bits -
                                     static_cast<std::uint64_t>(old_bit_off) -
                                     bit_size;
                if (!checkedAdd(loc_bits, tail, old_start))
                    fail(dieOffset(die), "bit offset wraps");
            }
            old_ok = true;
        }
        if (have_new) {
            start = new_off;
            if (old_ok && old_start != new_off)
                fail(dieOffset(die),
                     "new and old bit offset attributes disagree");
        } else if (old_ok) {
            start = old_start;
        } else {
            reason = "bitfield without data_bit_offset or bit_offset";
            return false;
        }
        out.bit_width = bit_size;
    } else {
        std::uint64_t target_bytes = 0;
        if (!nodeByteSize(target, target_bytes)) {
            reason = "member target has no determinable size";
            return false;
        }
        std::uint64_t loc_bits = 0, width = 0;
        if (!checkedMul8(location, loc_bits) ||
            !checkedMul8(target_bytes, width))
            fail(dieOffset(die), "member layout arithmetic wraps");
        start = loc_bits;
        out.bit_width = width;
    }
    std::uint64_t end = 0;
    if (!checkedAdd(start, out.bit_width, end))
        fail(dieOffset(die), "member bit range wraps");
    if (container.have_byte_size) {
        std::uint64_t container_bits = 0;
        if (!checkedMul8(container.byte_size, container_bits))
            fail(container.die, "container size wraps");
        if (end > container_bits)
            fail(dieOffset(die), "member exceeds container bit range");
    }
    out.bit_offset = start;
    return true;
}

void ObjectReader::buildAggregate(Dwarf_Die die, Dwarf_Off off, Node &n) {
    Dwarf_Half tag = 0;
    Dwarf_Error err = nullptr;
    if (dwarf_tag(die, &tag, &err) != DW_DLV_OK) {
        std::string msg = err ? dwarf_errmsg(err) : "aggregate tag";
        if (err)
            dwarf_dealloc_error(dbg_, err);
        fail(off, msg);
    }
    n.kind = NodeKind::aggregate;
    n.agg = tag == DW_TAG_union_type ? AggKind::union_type
                                      : AggKind::structure;
    std::uint64_t flag = 0;
    if (attrU(die, DW_AT_declaration, flag) && flag) {
        n.kind = NodeKind::unknown;
        n.unsupported_reason = "declared type without definition";
        return;
    }
    std::uint64_t size = 0;
    if (!attrU(die, DW_AT_byte_size, size)) {
        n.kind = NodeKind::unknown;
        n.unsupported_reason = "aggregate without byte_size";
        return;
    }
    n.have_byte_size = true;
    n.byte_size = size;

    Dwarf_Die child = nullptr;
    int rc = dwarf_child(die, &child, &err);
    if (rc == DW_DLV_ERROR) {
        std::string msg = err ? dwarf_errmsg(err) : "aggregate children";
        if (err)
            dwarf_dealloc_error(dbg_, err);
        fail(off, msg);
    }
    unsigned decl_index = 0;
    while (rc == DW_DLV_OK) {
        Dwarf_Half ctag = 0;
        if (dwarf_tag(child, &ctag, &err) != DW_DLV_OK) {
            std::string msg = err ? dwarf_errmsg(err) : "member tag";
            if (err)
                dwarf_dealloc_error(dbg_, err);
            fail(off, msg);
        }
        if (ctag == DW_TAG_member || ctag == DW_TAG_inheritance) {
            Member m;
            m.decl_index = decl_index;
            m.die = dieOffset(child);
            if (ctag == DW_TAG_inheritance) {
                m.place_unknown = true;
                m.target_unknown = true;
                m.soft_reason = "inheritance is unsupported";
                m.target = buildUnknown(child, m.soft_reason);
            } else {
                Dwarf_Off target_ref = typeTarget(child, false);
                if (!target_ref) {
                    m.place_unknown = true;
                    m.target_unknown = true;
                    m.soft_reason = "member without type target";
                    m.target = buildUnknown(child, m.soft_reason);
                } else {
                    Dwarf_Off concrete = resolveAlias(target_ref);
                    m.target = buildValueNode(concrete); // value edge
                    m.target_unknown =
                        nodes_[m.target].kind == NodeKind::unknown;
                    BitRange place;
                    std::string reason;
                    if (!memberPlace(child, nodes_[m.target],
                                     n.agg == AggKind::union_type, n, place,
                                     reason)) {
                        m.place_unknown = true;
                        m.soft_reason = reason;
                    } else {
                        m.place = place;
                    }
                }
            }
            n.members.push_back(std::move(m));
            ++decl_index;
        } // other children are nested declarations, not layout members.
        Dwarf_Die next = nullptr;
        int src = dwarf_siblingof_b(dbg_, child, 1, &next, &err);
        if (src == DW_DLV_NO_ENTRY) {
            dwarf_dealloc_die(child);
            child = nullptr;
            break;
        }
        if (src != DW_DLV_OK) {
            std::string msg = err ? dwarf_errmsg(err) : "member sibling";
            if (err)
                dwarf_dealloc_error(dbg_, err);
            fail(off, msg);
        }
        dwarf_dealloc_die(child);
        child = next;
        if (!child)
            break;
    }
}

std::uint64_t ObjectReader::buildValueNode(Dwarf_Off off) {
    // A value edge reaching a pointer is never a by-value cycle: pointers are
    // not inlined, so they break the value chain. Only container/value DIEs
    // still being expanded count as cycles.
    Dwarf_Die die = openDie(off);
    Dwarf_Half tag = 0;
    Dwarf_Error err = nullptr;
    if (dwarf_tag(die, &tag, &err) != DW_DLV_OK) {
        std::string msg = err ? dwarf_errmsg(err) : "die tag";
        dwarf_dealloc_die(die);
        if (err)
            dwarf_dealloc_error(dbg_, err);
        fail(off, msg);
    }
    dwarf_dealloc_die(die);
    if (tag == DW_TAG_pointer_type)
        return buildNode(off);
    if (active_.count(off))
        fail(off, "by-value type cycle");
    return buildNode(off);
}

std::uint64_t ObjectReader::buildNode(Dwarf_Off off) {
    auto it = cache_.find(off);
    if (it != cache_.end())
        return it->second;
    if (active_.count(off))
        fail(off, "by-value type cycle");
    Dwarf_Die die = openDie(off);
    Node n;
    n.die = off;
    nodes_.push_back(std::move(n));
    std::uint64_t id = nodes_.size() - 1;
    cache_[off] = id;
    active_.insert(off);

    Dwarf_Half tag = 0;
    Dwarf_Error err = nullptr;
    if (dwarf_tag(die, &tag, &err) != DW_DLV_OK) {
        std::string msg = err ? dwarf_errmsg(err) : "die tag";
        if (err)
            dwarf_dealloc_error(dbg_, err);
        fail(off, msg);
    }
    switch (tag) {
    case DW_TAG_base_type:
        buildBase(die, off, nodes_[id]);
        break;
    case DW_TAG_pointer_type:
        buildPointer(die, nodes_[id]);
        break;
    case DW_TAG_array_type:
        buildArray(die, nodes_[id]);
        break;
    case DW_TAG_structure_type:
    case DW_TAG_union_type:
        buildAggregate(die, off, nodes_[id]);
        break;
    default:
        if (isAliasTag(tag))
            fail(off, "alias DIE reached concrete parsing");
        {
            std::ostringstream os;
            os << "unsupported tag 0x" << std::hex << tag;
            buildUnknownInto(id, os.str());
        }
        break;
    }
    active_.erase(off);
    return id;
}

Model ObjectReader::read() {
    Model m;
    m.path = path_;
    m.root_offset = root_offset_;
    // The root DIE may itself be a typedef/qualifier; those are transparent.
    m.root = buildValueNode(resolveAlias(root_offset_));
    m.nodes.assign(nodes_.begin(), nodes_.end());
    return m;
}

} // namespace dwarf_layout
