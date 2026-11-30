// Internal shared model for DWARF layout comparison.
// The public surface stays in layout_compare.hh (task_support/layout-api.hh).
#ifndef DWARF_LAYOUT_INTERNAL_HH
#define DWARF_LAYOUT_INTERNAL_HH
#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "libdwarf.h"

namespace dwarf_layout {

enum class NodeKind { base, aggregate, pointer, array, void_type, unknown };
enum class AggKind { structure, union_type };

struct BitRange {
    std::uint64_t bit_offset = 0; // bits from the start of the containing object
    std::uint64_t bit_width = 0;
};

struct Member {
    BitRange place;
    std::uint64_t target = 0; // node id within the same object model
    unsigned decl_index = 0;  // original declaration order, for witness paths
    Dwarf_Off die = 0;        // section offset of the member DIE
    bool place_unknown = false;   // no definite bit coordinate
    bool target_unknown = false;  // target itself is an unknown node
    std::string soft_reason;      // why the place/target is uncertain
};

struct Node {
    NodeKind kind = NodeKind::unknown;
    Dwarf_Off die = 0;
    // base type
    bool have_byte_size = false;
    std::uint64_t byte_size = 0;
    bool have_encoding = false;
    std::uint64_t encoding = 0;
    // aggregate
    AggKind agg = AggKind::structure;
    std::vector<Member> members;
    // pointer
    unsigned pointer_bytes = 0;
    std::uint64_t pointee = 0;
    bool has_pointee = false;
    // array
    std::uint64_t element = 0;
    bool have_dimensions = false;
    std::uint64_t dimension_count = 0;
    std::vector<std::uint64_t> dimensions;
    // unknown / unsupported
    std::string unsupported_reason;
};

struct Model {
    std::string path;
    Dwarf_Off root_offset = 0;
    std::vector<Node> nodes;
    std::uint64_t root = 0;
};
// Reads one linked, uncompressed ELF32/64 DWARF4 .debug_info tree into a Model.
// Throws std::runtime_error (with file/root/DIE provenance) on corrupt data,
// value cycles and layout arithmetic wrap-around. Unsupported-but-legal
// constructs become NodeKind::unknown nodes instead.
class ObjectReader {
public:
    ObjectReader(const std::string &path, Dwarf_Off root_offset);
    ~ObjectReader();
    ObjectReader(const ObjectReader &) = delete;
    ObjectReader &operator=(const ObjectReader &) = delete;

    Model read();

private:
    std::string path_;
    Dwarf_Off root_offset_;
    Dwarf_Debug dbg_ = nullptr;
    bool big_endian_ = false;
    unsigned address_size_ = 0;

    // deque: references handed out while building nested nodes must stay valid
    std::deque<Node> nodes_;
    std::unordered_map<Dwarf_Off, std::uint64_t> cache_;
    std::unordered_set<Dwarf_Off> active_;
    std::uint64_t void_id_ = static_cast<std::uint64_t>(-1);

    [[noreturn]] void fail(Dwarf_Off die, const std::string &what);
    Dwarf_Die openDie(Dwarf_Off off);
    Dwarf_Off dieOffset(Dwarf_Die die);
    bool attrU(Dwarf_Die die, unsigned attr, std::uint64_t &out);
    bool attrS(Dwarf_Die die, unsigned attr, std::int64_t &out);
    int attrForm(Dwarf_Die die, unsigned attr);
    // Follows DW_AT_type, transparently crossing typedef/qualifier chains.
    // Throws on value cycles or broken references.
    Dwarf_Off resolveAlias(Dwarf_Off off);
    Dwarf_Off typeTarget(Dwarf_Die die, bool required);
    std::uint64_t buildNode(Dwarf_Off off);
    // Value edge (aggregate member, array element): reaching a DIE still being
    // expanded is a by-value cycle and is a hard format error. Pointer edges
    // go through buildNode directly and may legally close a cycle.
    std::uint64_t buildValueNode(Dwarf_Off off);
    std::uint64_t buildUnknown(Dwarf_Die die, const std::string &reason);
    void buildUnknownInto(std::uint64_t id, const std::string &reason);
    // Representable byte size of a node for member/bitfield placement.
    // Pointers use their address width; arrays multiply out their dimensions.
    bool nodeByteSize(const Node &n, std::uint64_t &out);
    void buildBase(Dwarf_Die die, Dwarf_Off off, Node &n);
    void buildPointer(Dwarf_Die die, Node &n);
    void buildArray(Dwarf_Die die, Node &n);
    void buildAggregate(Dwarf_Die die, Dwarf_Off off, Node &n);
    // Returns false (and fills reason) when the member layout relies on an
    // unsupported construct; throws on malformed arithmetic.
    bool memberPlace(Dwarf_Die die, const Node &target, bool is_union,
                     const Node &container, BitRange &out, std::string &reason);
    static bool checkedAdd(std::uint64_t a, std::uint64_t b, std::uint64_t &r);
    static bool checkedMul8(std::uint64_t bytes, std::uint64_t &bits);
};

} // namespace dwarf_layout
#endif
