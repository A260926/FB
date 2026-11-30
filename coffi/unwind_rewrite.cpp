/*
 * Offline planning of an AMD64 exception-table migration.
 *
 * Reads the original .pdata rows and UNWIND_INFO records from the loaded
 * image, applies caller-supplied function layouts, and produces the bytes a
 * later writer stage can emit.  Nothing here executes the image or touches
 * the caller's code.
 */

#include <coffi/unwind_rewrite.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <queue>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace COFFI {
namespace {

constexpr size_t kNoIndex = std::numeric_limits<size_t>::max();

//! Failure carrying the original RVA / tuple identity in its message.
class UnwindRewriteError : public std::runtime_error
{
  public:
    explicit UnwindRewriteError(const std::string& what)
        : std::runtime_error(what)
    {
    }
};

struct RuntimeLess
{
    bool operator()(const RuntimeFunction& a, const RuntimeFunction& b) const
    {
        if (a.begin != b.begin) {
            return a.begin < b.begin;
        }
        if (a.end != b.end) {
            return a.end < b.end;
        }
        return a.unwind < b.unwind;
    }
};

std::string hex32(uint32_t value)
{
    std::ostringstream out;
    out << "0x" << std::hex << value;
    return out.str();
}

std::string tuple_text(const RuntimeFunction& tuple)
{
    std::ostringstream out;
    out << "original tuple {begin=" << hex32(tuple.begin)
        << ", end=" << hex32(tuple.end) << ", unwind=" << hex32(tuple.unwind)
        << "}";
    return out.str();
}

[[noreturn]] void fail(const std::string& message)
{
    throw UnwindRewriteError("plan_unwind_rewrite: " + message);
}

[[noreturn]] void fail_at(uint32_t rva, const std::string& message)
{
    throw UnwindRewriteError(
        "plan_unwind_rewrite: " + message + " at original RVA " + hex32(rva));
}

[[noreturn]] void fail_tuple(const RuntimeFunction& tuple,
                             const std::string&      message)
{
    throw UnwindRewriteError("plan_unwind_rewrite: " + message + " for " +
                             tuple_text(tuple) + " (unwind RVA " +
                             hex32(tuple.unwind) + ")");
}

uint64_t checked_add(uint64_t a, uint64_t b, const std::string& what)
{
    if (a > std::numeric_limits<uint64_t>::max() - b) {
        fail("arithmetic overflow while computing " + what);
    }
    return a + b;
}

uint64_t checked_mul(uint64_t a, uint64_t b, const std::string& what)
{
    if (a != 0 && b > std::numeric_limits<uint64_t>::max() / a) {
        fail("arithmetic overflow while computing " + what);
    }
    return a * b;
}

uint32_t checked_u32(uint64_t value, const std::string& what)
{
    if (value > std::numeric_limits<uint32_t>::max()) {
        fail("32-bit RVA overflow while computing " + what);
    }
    return static_cast<uint32_t>(value);
}

uint64_t align4(uint64_t value)
{
    return checked_add(value, 3, "4-byte alignment") & ~uint64_t(3);
}

uint32_t read32(const uint8_t* p)
{
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) |
           (uint32_t(p[3]) << 24);
}

void write32(std::vector<uint8_t>& out, size_t at, uint32_t value)
{
    out.at(at + 0) = static_cast<uint8_t>(value);
    out.at(at + 1) = static_cast<uint8_t>(value >> 8);
    out.at(at + 2) = static_cast<uint8_t>(value >> 16);
    out.at(at + 3) = static_cast<uint8_t>(value >> 24);
}

// ---------------------------------------------------------------------------
// Original UNWIND_INFO, read once per original xdata RVA.
// ---------------------------------------------------------------------------

struct UnwindOp
{
    size_t  slot;         //!< index of the operation's code-offset slot
    uint8_t code_offset;  //!< original prolog offset
};

struct UnwindRecord
{
    uint32_t              old_rva{};
    uint8_t               version{};
    uint8_t               flags{};
    uint8_t               prolog_size{};
    uint8_t               count{};
    uint8_t               frame{};
    std::vector<uint8_t>  op_bytes;
    std::vector<UnwindOp> ops;
    bool                  chain{};
    RuntimeFunction       parent{};
};

// ---------------------------------------------------------------------------
// Per-tuple working state.
// ---------------------------------------------------------------------------

struct TupleInfo
{
    RuntimeFunction        original{};
    bool                   is_root{};
    size_t                 root_row{0};
    const UnwindRecord*    record{nullptr};
    const FunctionLayout*  layout{nullptr};
    std::vector<uint8_t>   header;  // transformed 4-byte header
    std::vector<uint8_t>   ops;     // transformed operation bytes
    uint32_t               xdata_off{0};
};

struct Variant
{
    std::vector<uint8_t>  header;
    std::vector<uint8_t>  ops;
    size_t                owner{0};  // tuple index of the smallest owner
    std::vector<size_t>   members;
    uint32_t              offset{0};
    uint32_t              padded_size{0};
};

struct Group
{
    uint32_t             old_rva{0};
    const UnwindRecord*  record{nullptr};
    std::vector<Variant> variants;
};

//! Runtime size of a record: header + 2-byte slots + optional chain tuple.
uint64_t record_size(const UnwindRecord& record)
{
    const uint64_t ops = checked_mul(record.count, 2, "operation slots");
    return checked_add(checked_add(4, ops, "record size"),
                       record.chain ? 12u : 0u, "record size");
}

class Rewriter
{
  public:
    Rewriter(const coffi& image, const std::vector<FunctionLayout>& layouts,
             uint32_t xdata_rva)
        : image_(image), layouts_(layouts), xdata_rva_(xdata_rva)
    {
    }

    RewritePlan run()
    {
        validate_image();
        if ((xdata_rva_ & 3u) != 0) {
            fail("target xdata RVA " + hex32(xdata_rva_) +
                 " is not 4-byte aligned");
        }

        read_directory();
        traverse();
        check_cycles();
        bind_layouts();
        prepare_layouts();
        allocate_records();
        emit_xdata();
        check_overlaps();
        emit_pdata_and_bindings();
        return std::move(plan_);
    }

  private:
    // -- image / section plumbing ------------------------------------------

    void validate_image() const
    {
        if (!image_.get_header()) {
            fail("image has no COFF header");
        }
        if (image_.get_header()->get_machine() != IMAGE_FILE_MACHINE_AMD64) {
            fail("image is not AMD64");
        }
        const optional_header* opt = image_.get_optional_header();
        if (!opt) {
            fail("image has no optional header");
        }
        if (opt->get_magic() != OH_MAGIC_PE32PLUS) {
            fail("image is not PE32+");
        }
    }

    //! Map a consumed RVA span to file bytes, requiring one complete mapping.
    const uint8_t* map_span(uint32_t rva, uint64_t length,
                            const std::string& what) const
    {
        const uint64_t begin = rva;
        const uint64_t end   = checked_add(begin, length, what);

        const section* hit       = nullptr;
        unsigned       hit_count = 0;
        const sections& secs     = image_.get_sections();
        for (size_t i = 0; i < secs.get_count(); ++i) {
            const section* sec = secs[i];
            const uint64_t va  = sec->get_virtual_address();
            const uint64_t ds  = sec->get_data_size();
            if (ds == 0) {
                continue;
            }
            const uint64_t sec_end = va + ds;
            if (begin >= va && end <= sec_end) {
                hit = sec;
                ++hit_count;
            }
        }
        if (hit_count == 0) {
            fail(what + " span " + hex32(rva) + "..+" + std::to_string(length) +
                 " has no complete file-backed section mapping");
        }
        if (hit_count > 1) {
            fail(what + " span " + hex32(rva) + "..+" + std::to_string(length) +
                 " has more than one section mapping");
        }
        const char* data = hit->get_data();
        if (!data) {
            fail(what + " span " + hex32(rva) + " is not backed by file data");
        }
        return reinterpret_cast<const uint8_t*>(data) +
               (begin - hit->get_virtual_address());
    }

    // -- original directory -------------------------------------------------

    void read_directory()
    {
        const directories& dirs = image_.get_directories();
        directories_va_         = 0;
        directories_size_       = 0;
        if (dirs.get_count() > 3) {
            directories_va_   = dirs[3]->get_virtual_address();
            directories_size_ = dirs[3]->get_size();
        }

        if (directories_size_ % 12 != 0) {
            fail_at(directories_va_,
                    "exception directory has an incomplete 12-byte row");
        }
        const uint64_t rows = directories_size_ / 12;
        if (rows > 0x10000000ull) {
            fail("exception directory row count is implausible");
        }

        roots_.reserve(static_cast<size_t>(rows));
        std::map<RuntimeFunction, size_t, RuntimeLess> seen;
        for (uint64_t row = 0; row < rows; ++row) {
            const uint64_t row_rva = checked_add(
                directories_va_, checked_mul(row, 12, "directory row"), "row");
            const uint8_t* p = map_span(checked_u32(row_rva, "directory row"),
                                        12, "exception directory row");
            RuntimeFunction tuple{read32(p), read32(p + 4), read32(p + 8)};
            if ((tuple.unwind & 1u) != 0) {
                fail_tuple(tuple,
                           "indirect low-bit runtime entry is not supported");
            }
            auto inserted = seen.emplace(tuple, roots_.size());
            if (!inserted.second) {
                fail_tuple(tuple, "duplicate original RUNTIME_FUNCTION row");
            }
            roots_.push_back(tuple);
        }
        check_root_overlaps();
    }

    void check_root_overlaps() const
    {
        std::vector<size_t> order(roots_.size());
        for (size_t i = 0; i < order.size(); ++i) {
            order[i] = i;
        }
        std::sort(order.begin(), order.end(), [this](size_t a, size_t b) {
            return RuntimeLess{}(roots_[a], roots_[b]);
        });

        bool                   have      = false;
        uint32_t               max_end   = 0;
        RuntimeFunction        max_tuple{};
        for (size_t idx : order) {
            const RuntimeFunction& t = roots_[idx];
            if (t.end < t.begin) {
                fail_tuple(t, "original interval has end before begin");
            }
            if (t.end == t.begin) {
                continue; // zero-length intervals never overlap
            }
            if (have && t.begin < max_end) {
                fail_tuple(t, "overlaps " + tuple_text(max_tuple));
            }
            if (!have || t.end > max_end) {
                max_end   = t.end;
                max_tuple = t;
            }
            have = true;
        }
    }

    // -- record parsing -----------------------------------------------------

    const UnwindRecord& record_for(uint32_t rva)
    {
        auto it = records_.find(rva);
        if (it != records_.end()) {
            return it->second;
        }
        UnwindRecord rec;
        rec.old_rva = rva;

        const uint8_t* header = map_span(rva, 4, "UNWIND_INFO header");
        rec.version     = static_cast<uint8_t>(header[0] & 0x7u);
        rec.flags       = static_cast<uint8_t>(header[0] >> 3);
        rec.prolog_size = header[1];
        rec.count       = header[2];
        rec.frame       = header[3];

        if (rec.version != 1) {
            fail_at(rva, "unsupported UNWIND_INFO version " +
                             std::to_string(rec.version));
        }
        if (rec.flags != 0 && rec.flags != 4) {
            fail_at(rva, "unsupported UNWIND_INFO flags " +
                             std::to_string(rec.flags) +
                             " (E/U handlers are not supported)");
        }

        const uint64_t op_bytes = checked_mul(rec.count, 2, "operation slots");
        if (op_bytes != 0) {
            const uint64_t ops_rva = checked_add(rva, 4, "operation RVA");
            const uint8_t* bytes =
                map_span(checked_u32(ops_rva, "operation RVA"), op_bytes,
                         "UNWIND_INFO operations");
            rec.op_bytes.assign(bytes, bytes + op_bytes);
        }
        parse_ops(rec);

        rec.chain = (rec.flags & 4) != 0;
        if (rec.chain) {
            const uint64_t chain_off =
                align4(checked_add(4, op_bytes, "chain offset"));
            const uint64_t chain_rva =
                checked_add(rva, chain_off, "chain tuple RVA");
            const uint8_t* p = map_span(checked_u32(chain_rva, "chain tuple RVA"),
                                        12, "chained RUNTIME_FUNCTION");
            rec.parent = RuntimeFunction{read32(p), read32(p + 4), read32(p + 8)};
        }

        auto inserted = records_.emplace(rva, std::move(rec));
        return inserted.first->second;
    }

    //! record_for() with the owning tuple's identity attached to failures.
    const UnwindRecord& record_for_tuple(const RuntimeFunction& tuple)
    {
        try {
            return record_for(tuple.unwind);
        }
        catch (const UnwindRewriteError& e) {
            fail_tuple(tuple, std::string("cannot read unwind record: ") +
                                  e.what());
        }
    }

    //! Validate opcode/info/slot shapes and record the primary slot indices.
    void parse_ops(UnwindRecord& rec) const
    {
        size_t slot = 0;
        while (slot < rec.count) {
            const uint8_t code_offset = rec.op_bytes[2 * slot];
            const uint8_t info        = rec.op_bytes[2 * slot + 1] >> 4;
            const uint8_t op          = rec.op_bytes[2 * slot + 1] & 0x0fu;

            size_t slots = 0;
            switch (op) {
            case 0: // UWOP_PUSH_NONVOL: OpInfo = nonvolatile register number
                slots = 1;
                break;
            case 1: // UWOP_ALLOC_LARGE: info 0 -> 1 operand slot, 1 -> 2
                if (info == 0) {
                    slots = 2;
                }
                else if (info == 1) {
                    slots = 3;
                }
                else {
                    fail_at(rec.old_rva,
                            "UWOP_ALLOC_LARGE has unsupported OpInfo " +
                                std::to_string(info));
                }
                break;
            case 2: // UWOP_ALLOC_SMALL: OpInfo = size/8 - 1
                slots = 1;
                break;
            case 3: // UWOP_SET_FPREG: OpInfo must be zero
                if (info != 0) {
                    fail_at(rec.old_rva,
                            "UWOP_SET_FPREG has unsupported OpInfo " +
                                std::to_string(info));
                }
                if ((rec.frame & 0x0fu) == 0) {
                    fail_at(rec.old_rva,
                            "UWOP_SET_FPREG without a frame register");
                }
                slots = 1;
                break;
            case 4: // UWOP_SAVE_NONVOL: OpInfo = register, 1 operand slot
                slots = 2;
                break;
            case 5: // UWOP_SAVE_NONVOL_FAR: 2 operand slots
                slots = 3;
                break;
            case 8: // UWOP_SAVE_XMM128: OpInfo = xmm register, 1 operand slot
                slots = 2;
                break;
            case 9: // UWOP_SAVE_XMM128_FAR: 2 operand slots
                slots = 3;
                break;
            case 10: // UWOP_PUSH_MACHFRAME: OpInfo 0 or 1
                if (info > 1) {
                    fail_at(rec.old_rva,
                            "UWOP_PUSH_MACHFRAME has unsupported OpInfo " +
                                std::to_string(info));
                }
                slots = 1;
                break;
            default:
                fail_at(rec.old_rva,
                        "unsupported unwind opcode " + std::to_string(op));
            }

            if (checked_add(slot, slots, "operation slots") > rec.count) {
                fail_at(rec.old_rva, "UNWIND_INFO operation slots are truncated");
            }
            if (code_offset > rec.prolog_size) {
                fail_at(rec.old_rva,
                        "unwind operation code offset " +
                            std::to_string(code_offset) +
                            " exceeds SizeOfProlog " +
                            std::to_string(rec.prolog_size));
            }
            if (!rec.ops.empty() && code_offset > rec.ops.back().code_offset) {
                fail_at(rec.old_rva,
                        "unwind operations are not in descending code-offset "
                        "order");
            }
            rec.ops.push_back(UnwindOp{slot, code_offset});
            slot += slots;
        }
    }

    // -- reachability -------------------------------------------------------

    size_t add_tuple(const RuntimeFunction& tuple)
    {
        auto it = tuple_index_.find(tuple);
        if (it != tuple_index_.end()) {
            return it->second;
        }
        const size_t index = tuples_.size();
        tuples_.push_back(tuple);
        parent_.push_back(kNoIndex);
        tuple_index_.emplace(tuple, index);
        pending_.push(index);
        return index;
    }

    void traverse()
    {
        for (const RuntimeFunction& root : roots_) {
            add_tuple(root);
        }
        while (!pending_.empty()) {
            const size_t index = pending_.front();
            pending_.pop();
            // copied: add_tuple() below may reallocate tuples_
            const RuntimeFunction tuple = tuples_[index];
            const UnwindRecord&    rec   = record_for_tuple(tuple);
            if (!rec.chain) {
                continue;
            }
            if (rec.parent.begin == 0 && rec.parent.end == 0 &&
                rec.parent.unwind == 0) {
                fail_tuple(tuple, "chained parent tuple is empty");
            }
            if ((rec.parent.unwind & 1u) != 0) {
                fail_tuple(tuple,
                           "chained parent is an indirect low-bit runtime "
                           "entry");
            }
            const size_t parent = add_tuple(rec.parent);
            parent_[index]      = parent;
            const UnwindRecord& parent_rec = record_for_tuple(rec.parent);
            if (rec.frame != parent_rec.frame) {
                fail_tuple(tuple,
                           "chained parent " + tuple_text(rec.parent) +
                               " has an inconsistent frame register/offset");
            }
        }
    }

    void check_cycles() const
    {
        const size_t         n = tuples_.size();
        std::vector<uint8_t> state(n, 0);
        for (size_t start = 0; start < n; ++start) {
            if (state[start] == 2) {
                continue;
            }
            std::vector<size_t> path;
            size_t              cur = start;
            while (cur != kNoIndex) {
                if (state[cur] == 1) {
                    fail_tuple(tuples_[cur],
                               "cycle in the UNWIND_INFO chain graph");
                }
                if (state[cur] == 2) {
                    break;
                }
                state[cur] = 1;
                path.push_back(cur);
                cur = parent_[cur];
            }
            for (size_t node : path) {
                state[node] = 2;
            }
        }
    }

    // -- layouts ------------------------------------------------------------

    void bind_layouts()
    {
        std::map<RuntimeFunction, const FunctionLayout*, RuntimeLess> by_tuple;
        for (const FunctionLayout& layout : layouts_) {
            if ((layout.original.unwind & 1u) != 0) {
                fail_tuple(layout.original,
                           "layout names an indirect low-bit runtime entry");
            }
            auto inserted = by_tuple.emplace(layout.original, &layout);
            if (!inserted.second) {
                fail_tuple(layout.original, "duplicate layout");
            }
        }
        for (size_t i = 0; i < tuples_.size(); ++i) {
            if (by_tuple.find(tuples_[i]) == by_tuple.end()) {
                fail_tuple(tuples_[i], "missing layout");
            }
        }
        for (const auto& entry : by_tuple) {
            if (tuple_index_.find(entry.first) == tuple_index_.end()) {
                fail_tuple(entry.first,
                           "extra layout for a tuple that is not reachable");
            }
        }
        layout_by_tuple_.clear();
        for (const auto& entry : by_tuple) {
            layout_by_tuple_.emplace(entry.first, entry.second);
        }
    }

    void prepare_layouts()
    {
        infos_.resize(tuples_.size());
        for (size_t i = 0; i < tuples_.size(); ++i) {
            TupleInfo& info  = infos_[i];
            info.original    = tuples_[i];
            info.record      = &record_for_tuple(tuples_[i]);
            info.layout      = layout_by_tuple_.at(tuples_[i]);
            info.is_root     = false;
            info.root_row    = 0;

            const FunctionLayout& L = *info.layout;
            const UnwindRecord&   R = *info.record;
            if (L.end < L.begin) {
                fail_tuple(tuples_[i], "new interval ends before it begins");
            }
            const uint64_t new_size   = uint64_t(L.end) - L.begin;
            const uint32_t new_prolog = require_prolog_map(tuples_[i], L, R);
            if (new_prolog > new_size) {
                fail_tuple(tuples_[i],
                           "new prolog size " + std::to_string(new_prolog) +
                               " exceeds the new function size " +
                               std::to_string(new_size));
            }

            info.header = {
                static_cast<uint8_t>(static_cast<uint8_t>(R.version) |
                                     static_cast<uint8_t>(R.flags << 3)),
                static_cast<uint8_t>(new_prolog), R.count, R.frame};

            info.ops = R.op_bytes;
            for (const UnwindOp& op : R.ops) {
                const uint32_t mapped = prolog_map_.at(op.code_offset);
                if (mapped > 255) {
                    fail_tuple(tuples_[i], "new prolog offset " +
                                               std::to_string(mapped) +
                                               " does not fit uint8");
                }
                if (mapped > new_size) {
                    fail_tuple(tuples_[i],
                               "new prolog offset " + std::to_string(mapped) +
                                   " exceeds the new function size");
                }
                info.ops[2 * op.slot] = static_cast<uint8_t>(mapped);
            }
        }

        for (size_t row = 0; row < roots_.size(); ++row) {
            const size_t index   = tuple_index_.at(roots_[row]);
            infos_[index].is_root  = true;
            infos_[index].root_row = row;
        }
    }

    //! Validate one layout's prolog map; returns the new prolog size.
    uint32_t require_prolog_map(const RuntimeFunction& tuple,
                                const FunctionLayout&  layout,
                                const UnwindRecord&    rec)
    {
        prolog_map_.clear();

        if (layout.prolog.empty()) {
            fail_tuple(tuple, "layout has no prolog boundaries");
        }
        const PrologBoundary& first = layout.prolog.front();
        if (first.old_offset != 0 || first.new_offset != 0) {
            fail_tuple(tuple, "layout prolog boundaries do not start at (0,0)");
        }
        for (size_t i = 0; i < layout.prolog.size(); ++i) {
            const PrologBoundary& b = layout.prolog[i];
            if (i != 0) {
                const PrologBoundary& prev = layout.prolog[i - 1];
                if (b.old_offset <= prev.old_offset) {
                    fail_tuple(tuple,
                               "layout old prolog offsets are not strictly "
                               "increasing");
                }
                if (b.new_offset <= prev.new_offset) {
                    fail_tuple(tuple,
                               "layout new prolog offsets are not strictly "
                               "increasing");
                }
            }
            if (b.new_offset > 255) {
                fail_tuple(tuple, "layout new prolog offset " +
                                      std::to_string(b.new_offset) +
                                      " does not fit uint8");
            }
            if (b.new_offset > uint64_t(layout.end) - layout.begin) {
                fail_tuple(tuple,
                           "layout new prolog offset " +
                               std::to_string(b.new_offset) +
                               " exceeds the new function size");
            }
            prolog_map_[b.old_offset] = b.new_offset;
        }
        if (layout.prolog.back().old_offset != rec.prolog_size) {
            fail_tuple(tuple,
                       "layout old boundaries end at " +
                           std::to_string(layout.prolog.back().old_offset) +
                           " but SizeOfProlog is " +
                           std::to_string(rec.prolog_size));
        }
        for (const UnwindOp& op : rec.ops) {
            if (prolog_map_.find(op.code_offset) == prolog_map_.end()) {
                fail_tuple(tuple,
                           "layout is missing a boundary for primary operation "
                           "code offset " +
                               std::to_string(op.code_offset));
            }
        }
        return prolog_map_.at(rec.prolog_size);
    }

    // -- allocation ---------------------------------------------------------

    void allocate_records()
    {
        groups_.clear();
        group_of_tuple_.assign(infos_.size(), kNoIndex);
        std::map<uint32_t, size_t> group_index;
        for (size_t i = 0; i < infos_.size(); ++i) {
            const uint32_t rva   = infos_[i].record->old_rva;
            auto           found = group_index.find(rva);
            size_t         g;
            if (found == group_index.end()) {
                g = groups_.size();
                groups_.push_back(Group{});
                groups_.back().old_rva = rva;
                groups_.back().record  = infos_[i].record;
                group_index.emplace(rva, g);
            }
            else {
                g = found->second;
            }
            group_of_tuple_[i] = g;
        }

        // Build variants within each group by transformed header + ops.  All
        // tuples in a group share the same old chain parent, so the
        // transformed chain tail is identical across the whole group.
        std::vector<std::map<std::vector<uint8_t>, size_t>> variant_of_sig(
            groups_.size());
        for (size_t i = 0; i < infos_.size(); ++i) {
            const size_t g = group_of_tuple_[i];
            std::vector<uint8_t> signature;
            signature.reserve(infos_[i].header.size() + infos_[i].ops.size());
            signature.insert(signature.end(), infos_[i].header.begin(),
                             infos_[i].header.end());
            signature.insert(signature.end(), infos_[i].ops.begin(),
                             infos_[i].ops.end());

            auto& by_sig = variant_of_sig[g];
            auto  found  = by_sig.find(signature);
            if (found == by_sig.end()) {
                Variant variant;
                variant.header            = infos_[i].header;
                variant.ops               = infos_[i].ops;
                variant.owner             = i;
                variant.padded_size       = static_cast<uint32_t>(
                    align4(record_size(*infos_[i].record)));
                variant.members.push_back(i);
                const size_t v = groups_[g].variants.size();
                groups_[g].variants.push_back(std::move(variant));
                by_sig.emplace(std::move(signature), v);
            }
            else {
                Variant& variant = groups_[g].variants[found->second];
                variant.members.push_back(i);
                if (RuntimeLess{}(infos_[i].original,
                                  infos_[variant.owner].original)) {
                    variant.owner = i;
                }
            }
        }

        // Order groups by ascending old RVA and variants by smallest owner.
        std::vector<size_t> group_order(groups_.size());
        for (size_t i = 0; i < group_order.size(); ++i) {
            group_order[i] = i;
        }
        std::sort(group_order.begin(), group_order.end(),
                  [this](size_t a, size_t b) {
                      return groups_[a].old_rva < groups_[b].old_rva;
                  });
        for (size_t g : group_order) {
            std::sort(groups_[g].variants.begin(), groups_[g].variants.end(),
                      [this](const Variant& a, const Variant& b) {
                          return RuntimeLess{}(infos_[a.owner].original,
                                               infos_[b.owner].original);
                      });
        }
        emission_order_ = group_order;

        uint64_t offset = 0;
        for (size_t g : emission_order_) {
            for (Variant& variant : groups_[g].variants) {
                variant.offset = checked_u32(offset, "xdata offset");
                offset = checked_add(offset, variant.padded_size, "xdata size");
            }
        }
        xdata_size_ = checked_u32(offset, "xdata size");
        checked_add(xdata_rva_, xdata_size_, "target xdata end");

        for (size_t g : emission_order_) {
            for (const Variant& variant : groups_[g].variants) {
                for (size_t member : variant.members) {
                    infos_[member].xdata_off = variant.offset;
                }
            }
        }
    }

    // -- emission -----------------------------------------------------------

    void emit_xdata()
    {
        plan_.xdata.assign(xdata_size_, 0);
        for (size_t g : emission_order_) {
            Group&     group = groups_[g];
            const bool chain = group.record->chain;
            for (const Variant& variant : group.variants) {
                size_t at = variant.offset;
                for (uint8_t byte : variant.header) {
                    plan_.xdata.at(at++) = byte;
                }
                for (uint8_t byte : variant.ops) {
                    plan_.xdata.at(at++) = byte;
                }
                const size_t body_end = at;
                if (chain) {
                    at = static_cast<size_t>(variant.offset) +
                         static_cast<size_t>(align4(uint64_t(body_end) -
                                                    variant.offset));
                    const size_t   parent_index =
                        tuple_index_.at(group.record->parent);
                    const TupleInfo& parent = infos_[parent_index];
                    const uint32_t parent_rva = checked_u32(
                        checked_add(xdata_rva_, parent.xdata_off,
                                    "parent xdata RVA"),
                        "parent xdata RVA");
                    write32(plan_.xdata, at, parent.layout->begin);
                    write32(plan_.xdata, at + 4, parent.layout->end);
                    write32(plan_.xdata, at + 8, parent_rva);
                    at += 12;
                }
                const size_t end =
                    static_cast<size_t>(variant.offset) + variant.padded_size;
                while (at < end) {
                    plan_.xdata.at(at++) = 0;
                }
            }
        }
    }

    void check_overlaps() const
    {
        if (xdata_size_ != 0) {
            const uint64_t x_begin = xdata_rva_;
            const uint64_t x_end =
                checked_add(x_begin, xdata_size_, "xdata end");
            for (const TupleInfo& info : infos_) {
                const uint64_t b = info.layout->begin;
                const uint64_t e = info.layout->end;
                if (e <= b) {
                    continue;
                }
                if (b < x_end && x_begin < e) {
                    fail_tuple(
                        info.original,
                        "generated xdata overlaps a new function interval");
                }
            }
        }

        std::vector<size_t> roots;
        roots.reserve(roots_.size());
        for (size_t i = 0; i < infos_.size(); ++i) {
            if (infos_[i].is_root) {
                roots.push_back(i);
            }
        }
        std::sort(roots.begin(), roots.end(), [this](size_t a, size_t b) {
            const FunctionLayout& la = *infos_[a].layout;
            const FunctionLayout& lb = *infos_[b].layout;
            if (la.begin != lb.begin) {
                return la.begin < lb.begin;
            }
            return la.end < lb.end;
        });
        bool     have    = false;
        uint64_t max_end = 0;
        for (size_t index : roots) {
            const FunctionLayout& L = *infos_[index].layout;
            if (L.end <= L.begin) {
                continue;
            }
            if (have && uint64_t(L.begin) < max_end) {
                fail_tuple(infos_[index].original,
                           "new root interval overlaps another root");
            }
            max_end = std::max(max_end, uint64_t(L.end));
            have    = true;
        }
    }

    void emit_pdata_and_bindings()
    {
        struct Row
        {
            uint32_t        begin;
            uint32_t        end;
            uint32_t        unwind;
            RuntimeFunction original;
        };

        std::vector<Row> rows;
        rows.reserve(roots_.size());
        for (const TupleInfo& info : infos_) {
            if (!info.is_root) {
                continue;
            }
            rows.push_back(
                Row{info.layout->begin, info.layout->end,
                    checked_u32(checked_add(xdata_rva_, info.xdata_off,
                                            "output unwind"),
                                "output unwind"),
                    info.original});
        }
        std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
            if (a.begin != b.begin) {
                return a.begin < b.begin;
            }
            if (a.end != b.end) {
                return a.end < b.end;
            }
            return RuntimeLess{}(a.original, b.original);
        });

        const uint64_t pdata_size = checked_mul(rows.size(), 12, "pdata size");
        if (pdata_size > 0xFFFFFFFFull) {
            fail("pdata size does not fit the directory format");
        }
        plan_.pdata.assign(static_cast<size_t>(pdata_size), 0);
        for (size_t i = 0; i < rows.size(); ++i) {
            write32(plan_.pdata, i * 12, rows[i].begin);
            write32(plan_.pdata, i * 12 + 4, rows[i].end);
            write32(plan_.pdata, i * 12 + 8, rows[i].unwind);
        }

        // Original root rows, in original row order.
        for (size_t row = 0; row < roots_.size(); ++row) {
            const TupleInfo& info = infos_[tuple_index_.at(roots_[row])];
            plan_.bindings.push_back(
                make_binding(info, row, info.xdata_off));
        }

        // Then chain-only tuples, in lexicographic tuple order.
        std::vector<size_t> chain_only;
        for (size_t i = 0; i < infos_.size(); ++i) {
            if (!infos_[i].is_root) {
                chain_only.push_back(i);
            }
        }
        std::sort(chain_only.begin(), chain_only.end(),
                  [this](size_t a, size_t b) {
                      return RuntimeLess{}(infos_[a].original, infos_[b].original);
                  });
        for (size_t index : chain_only) {
            plan_.bindings.push_back(
                make_binding(infos_[index], std::numeric_limits<size_t>::max(),
                             infos_[index].xdata_off));
        }
    }

    RewriteBinding make_binding(const TupleInfo& info, size_t directory_index,
                                uint32_t xdata_offset) const
    {
        RewriteBinding binding;
        binding.original        = info.original;
        binding.output.begin    = info.layout->begin;
        binding.output.end      = info.layout->end;
        binding.output.unwind   = checked_u32(
            checked_add(xdata_rva_, info.xdata_off, "output unwind"),
            "output unwind");
        binding.directory_index = directory_index;
        binding.xdata_offset    = xdata_offset;
        return binding;
    }

    // -- state --------------------------------------------------------------

    const coffi&                       image_;
    const std::vector<FunctionLayout>& layouts_;
    uint32_t                           xdata_rva_;

    uint32_t                     directories_va_{0};
    uint32_t                     directories_size_{0};
    std::vector<RuntimeFunction> roots_;

    std::map<uint32_t, UnwindRecord>                records_;
    std::map<RuntimeFunction, size_t, RuntimeLess>  tuple_index_;
    std::vector<RuntimeFunction>                    tuples_;
    std::vector<size_t>                             parent_;
    std::queue<size_t>                              pending_;

    std::map<RuntimeFunction, const FunctionLayout*, RuntimeLess>
                              layout_by_tuple_;
    std::vector<TupleInfo>    infos_;
    std::map<uint32_t, uint32_t> prolog_map_;

    std::vector<Group>  groups_;
    std::vector<size_t> group_of_tuple_;
    std::vector<size_t> emission_order_;
    uint32_t            xdata_size_{0};

    RewritePlan plan_;
};

} // namespace

RewritePlan plan_unwind_rewrite(const coffi&                       image,
                                const std::vector<FunctionLayout>& layouts,
                                uint32_t                           xdata_rva)
{
    Rewriter rewriter(image, layouts, xdata_rva);
    return rewriter.run();
}

} // namespace COFFI
