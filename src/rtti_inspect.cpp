#include "include/rtti_inspect.hpp"

#include "include/elf.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace
{
    using u64 = std::uint64_t;
    using i64 = std::int64_t;
    using u8 = std::uint8_t;
    using u32 = std::uint32_t;

    constexpr std::size_t kMaxNameBytes = 4096;
    constexpr std::size_t kMaxDirectBases = 4096;
    constexpr std::uint32_t kPtLoad = 1;

    u64 load_le(const std::vector<u8>& bytes, std::size_t offset, std::size_t width)
    {
        u64 value = 0;
        for (std::size_t i = 0; i < width; ++i)
            value |= static_cast<u64>(bytes[offset + i]) << (i * 8);
        return value;
    }

    // Signed displacement arithmetic with an explicit overflow check. All
    // addresses are byte addresses in the target image, never host pointers.
    bool checked_add_signed(u64 base, i64 offset, u64& out)
    {
        if (offset >= 0)
        {
            const u64 delta = static_cast<u64>(offset);
            if (base > std::numeric_limits<u64>::max() - delta) return false;
            out = base + delta;
        }
        else
        {
            // -(offset + 1) is representable even for INT64_MIN.
            const u64 delta = static_cast<u64>(-(offset + 1)) + 1;
            if (base < delta) return false;
            out = base - delta;
        }
        return true;
    }

    bool checked_add(u64 base, u64 delta, u64& out)
    {
        if (base > std::numeric_limits<u64>::max() - delta) return false;
        out = base + delta;
        return true;
    }

    struct Span
    {
        u64 start;
        u64 end;
    };

    struct RegionView
    {
        u64 address;
        u64 size;
        const std::vector<u8>* bytes;
    };

    enum class ReadState { ok, missing, invalid };

    struct ReadOutcome
    {
        ReadState state = ReadState::ok;
        u64 fail_address = 0;
        std::size_t fail_width = 0;
    };

    struct DescBase
    {
        u64 typeinfo = 0;
        i64 offset = 0;
        bool is_virtual = false;
        bool is_public = false;
        u64 desc_address = 0;   // address of the RTTI word(s) describing this base
        std::size_t desc_width = 0;
    };

    struct TypeDesc
    {
        enum class Kind { class_info, si, vmi, unknown, unreadable } kind = Kind::unknown;
        std::string name;
        std::vector<DescBase> bases;
    };

    enum class ParseState { ok, incomplete, invalid };

    struct CachedDesc
    {
        ParseState state = ParseState::ok;
        TypeDesc desc;
    };

    struct InternalNode
    {
        u64 typeinfo;
        u64 address;
        std::string name;
    };

    struct InternalEdge
    {
        std::size_t parent;
        std::size_t child;
        bool is_virtual;
        bool is_public;
        std::vector<rtti::Evidence> evidence;
    };

    bool same_evidence(const rtti::Evidence& a, const rtti::Evidence& b)
    {
        return a.space == b.space && a.address == b.address && a.width == b.width;
    }

    class Engine
    {
    public:
        Engine(const elf::ELF& image, const std::vector<rtti::Region>& regions,
               u64 source_subobject, u64 wanted_typeinfo, rtti::Kinds kinds,
               std::size_t max_nodes)
            : elf_(image), input_regions_(regions), source_(source_subobject),
              wanted_(wanted_typeinfo), kinds_(kinds), max_nodes_(max_nodes)
        {
        }

        rtti::Result run()
        {
            if (!validate_input()) return finalize();

            std::vector<u8> word;

            // Recover the complete object from the source subobject's vptr.
            if (!read_word(source_, word)) return finalize();
            const u64 source_vptr = load_le(word, 0, 8);
            if (source_vptr < 16)
            {
                fail("vptr address underflow");
                return finalize();
            }

            bool have_top = false;
            bool have_dynamic = false;

            if (read_word(source_vptr - 16, word))
            {
                const i64 offset_to_top = static_cast<i64>(load_le(word, 0, 8));
                if (!checked_add_signed(source_, offset_to_top, complete_))
                {
                    fail("offset-to-top overflows the address space");
                    return finalize();
                }
                have_top = true;
            }

            if (read_word(source_vptr - 8, word))
            {
                dynamic_ = load_le(word, 0, 8);
                have_dynamic = true;
            }

            if (!have_top || !have_dynamic)
            {
                incomplete_ = true;
                return finalize();
            }

            if (max_nodes_ == 0)
            {
                incomplete_ = true;
                detail_ = "max_nodes exhausted";
                return finalize();
            }


            // Root node: dynamic type at the complete object address.
            root_index_ = add_node(dynamic_, complete_, queue_);

            while (!queue_.empty() && !invalid_ && !budget_exhausted_)
            {
                const std::size_t index = queue_.front();
                queue_.pop_front();
                process_node(index);
            }

            // Any directed cycle in the reachable RTTI inheritance graph is a
            // structural contradiction, not merely a missing branch.
            if (!invalid_) detect_inheritance_cycle();

            return finalize();
        }

    private:
        // ---------- input validation ----------

        bool fail(const std::string& detail)
        {
            invalid_ = true;
            if (detail_.empty()) detail_ = detail;
            return false;
        }

        bool validate_input()
        {
            if (!elf_.loaded()) return fail("ELF image is not held");

            const auto& header = elf_.header;
            if (!(header.ident(0) == 0x7f && header.ident(1) == 'E' &&
                  header.ident(2) == 'L' && header.ident(3) == 'F'))
                return fail("missing ELF magic");
            if (header.ident(4) != 2) return fail("not an ELF64 image");
            if (header.ident(5) != 1) return fail("not a little-endian image");
            if (header.type() != 2) return fail("not an ET_EXEC image");

            if (header.phnum() > 0 && header.phentsize() < 56)
                return fail("program header entry is too small");
            if (!elf_.program_header_table.is_valid())
                return fail("program header table is unreadable");

            for (const auto& ph : elf_.program_header_table.entries())
            {
                if (ph.type() != kPtLoad) continue;
                if (ph.filesz() > ph.memsz()) return fail("PT_LOAD p_filesz exceeds p_memsz");
                u64 memory_end = 0;
                if (!checked_add(ph.vaddr(), ph.memsz(), memory_end))
                    return fail("PT_LOAD virtual range overflows");
                u64 file_end = 0;
                if (!checked_add(ph.offset(), ph.filesz(), file_end))
                    return fail("PT_LOAD file range overflows");
                if (file_end > elf_.file_size())
                    return fail("PT_LOAD file range leaves the image");
                if (ph.memsz() > 0)
                    load_spans_.push_back({ph.vaddr(), memory_end});
            }

            std::sort(load_spans_.begin(), load_spans_.end(),
                      [](const Span& a, const Span& b) { return a.start < b.start; });
            for (std::size_t i = 1; i < load_spans_.size(); ++i)
                if (load_spans_[i].start < load_spans_[i - 1].end)
                    return fail("PT_LOAD memory ranges overlap");

            for (const auto& region : input_regions_)
            {
                const u64 size = static_cast<u64>(region.bytes.size());
                u64 end = 0;
                if (!checked_add(region.address, size, end))
                    return fail("snapshot region range overflows");
                region_views_.push_back({region.address, size, &region.bytes});
            }

            std::sort(region_views_.begin(), region_views_.end(),
                      [](const RegionView& a, const RegionView& b) { return a.address < b.address; });
            for (std::size_t i = 0; i < region_views_.size(); ++i)
            {
                const RegionView& view = region_views_[i];
                for (std::size_t j = 0; j < load_spans_.size(); ++j)
                {
                    const u64 r_end = view.address + view.size;
                    if (view.size == 0) continue;
                    if (view.address < load_spans_[j].end && r_end > load_spans_[j].start)
                        return fail("snapshot region overlaps a PT_LOAD range");
                }
                if (i + 1 < region_views_.size())
                {
                    const RegionView& next = region_views_[i + 1];
                    if (view.address < next.address + next.size &&
                        view.address + view.size > next.address &&
                        view.size != 0 && next.size != 0)
                        return fail("snapshot regions overlap");
                }
            }

            if (kinds_.class_vptr == kinds_.si_vptr ||
                kinds_.class_vptr == kinds_.vmi_vptr ||
                kinds_.si_vptr == kinds_.vmi_vptr)
                return fail("RTTI kind tags are not distinct");

            return true;
        }

        // ---------- bounded reads ----------

        // A read is satisfied byte-wise by PT_LOAD segments (whose
        // p_filesz..p_memsz tail reads as zero) or by snapshot regions. Two
        // address-adjacent snapshot regions may be concatenated into one read.
        ReadOutcome read(u64 address, std::size_t width, std::vector<u8>& out) const
        {
            ReadOutcome outcome;
            out.assign(width, 0);
            if (width == 0) return outcome;
            if (address > std::numeric_limits<u64>::max() - static_cast<u64>(width))
            {
                outcome.state = ReadState::invalid;
                return outcome;
            }
            const u64 end = address + static_cast<u64>(width);
            u64 cursor = address;

            while (cursor < end)
            {
                bool progressed = false;

                for (const Span& span : load_spans_)
                {
                    if (cursor < span.start || cursor >= span.end) continue;
                    const u64 stop = std::min(end, span.end);
                    std::vector<u8> chunk;
                    if (!elf_.read_virtual(cursor, static_cast<std::size_t>(stop - cursor), chunk))
                    {
                        outcome.state = ReadState::missing;
                        outcome.fail_address = cursor;
                        outcome.fail_width = static_cast<std::size_t>(end - cursor);
                        return outcome;
                    }
                    std::copy(chunk.begin(), chunk.end(),
                              out.begin() + static_cast<std::size_t>(cursor - address));
                    cursor = stop;
                    progressed = true;
                    break;
                }
                if (progressed) continue;

                for (const RegionView& region : region_views_)
                {
                    const u64 region_end = region.address + region.size;
                    if (cursor < region.address || cursor >= region_end) continue;
                    const u64 stop = std::min(end, region_end);
                    std::copy(region.bytes->begin() + static_cast<std::size_t>(cursor - region.address),
                              region.bytes->begin() + static_cast<std::size_t>(stop - region.address),
                              out.begin() + static_cast<std::size_t>(cursor - address));
                    cursor = stop;
                    progressed = true;
                    break;
                }
                if (progressed) continue;

                outcome.state = ReadState::missing;
                outcome.fail_address = cursor;
                outcome.fail_width = static_cast<std::size_t>(end - cursor);
                return outcome;
            }

            return outcome;
        }

        bool read_word(u64 address, std::vector<u8>& out)
        {
            const ReadOutcome outcome = read(address, 8, out);
            if (outcome.state == ReadState::invalid)
                return fail("address range overflows");
            if (outcome.state == ReadState::missing)
            {
                record_missing(outcome);
                incomplete_ = true;
                return false;
            }
            return true;
        }

        void record_missing(const ReadOutcome& outcome)
        {
            missing_.push_back({space_at(outcome.fail_address), outcome.fail_address,
                                outcome.fail_width});
        }

        std::string space_at(u64 address) const
        {
            for (const Span& span : load_spans_)
                if (address >= span.start && address < span.end) return "elf";
            for (const RegionView& region : region_views_)
                if (address >= region.address && address < region.address + region.size)
                    return "snapshot";
            // Unmapped addresses can only be recorded as a missing snapshot
            // read; no ELF segment claims them.
            return "snapshot";
        }

        // ---------- RTTI description parsing ----------

        ParseState read_name(u64 pointer, std::string& name)
        {
            name.clear();
            for (std::size_t i = 0; i <= kMaxNameBytes; ++i)
            {
                u64 address = 0;
                if (!checked_add(pointer, static_cast<u64>(i), address))
                {
                    fail("RTTI name address overflows");
                    return ParseState::invalid;
                }
                std::vector<u8> byte;
                const ReadOutcome outcome = read(address, 1, byte);
                if (outcome.state == ReadState::invalid)
                {
                    fail("address range overflows");
                    return ParseState::invalid;
                }
                if (outcome.state == ReadState::missing)
                {
                    record_missing(outcome);
                    incomplete_ = true;
                    return ParseState::incomplete;
                }
                if (byte[0] == 0) return ParseState::ok;
                name.push_back(static_cast<char>(byte[0]));
            }
            fail("RTTI name exceeds 4096 bytes");
            return ParseState::invalid;
        }

        ParseState merge_state(ParseState a, ParseState b)
        {
            if (a == ParseState::invalid || b == ParseState::invalid) return ParseState::invalid;
            if (a == ParseState::incomplete || b == ParseState::incomplete) return ParseState::incomplete;
            return ParseState::ok;
        }

        ParseState parse_desc(u64 typeinfo, TypeDesc& desc)
        {
            desc = TypeDesc();
            ParseState state = ParseState::ok;
            std::vector<u8> word;

            if (!read_word(typeinfo, word))
            {
                if (invalid_) return ParseState::invalid;
                desc.kind = TypeDesc::Kind::unreadable;
                return ParseState::incomplete;
            }

            const u64 tag = load_le(word, 0, 8);
            if (tag == kinds_.class_vptr) desc.kind = TypeDesc::Kind::class_info;
            else if (tag == kinds_.si_vptr) desc.kind = TypeDesc::Kind::si;
            else if (tag == kinds_.vmi_vptr) desc.kind = TypeDesc::Kind::vmi;
            else
            {
                desc.kind = TypeDesc::Kind::unknown;
                incomplete_ = true;
                if (detail_.empty()) detail_ = "unknown RTTI kind";
                return ParseState::incomplete;
            }

            // The mangled name pointer lives at typeinfo + 8.
            u64 name_pointer_address = 0;
            if (!checked_add(typeinfo, 8, name_pointer_address))
            {
                fail("RTTI name-pointer address overflows");
                return ParseState::invalid;
            }
            u64 name_pointer = 0;
            if (read_word(name_pointer_address, word))
            {
                name_pointer = load_le(word, 0, 8);
                state = merge_state(state, read_name(name_pointer, desc.name));
                if (invalid_) return ParseState::invalid;
            }
            else
            {
                if (invalid_) return ParseState::invalid;
                state = ParseState::incomplete;
            }

            if (desc.kind == TypeDesc::Kind::si)
            {
                // Single, public, non-virtual base at offset zero.
                u64 base_address = 0;
                if (!checked_add(typeinfo, 16, base_address))
                {
                    fail("RTTI base address overflows");
                    return ParseState::invalid;
                }
                if (read_word(base_address, word))
                {
                    DescBase base;
                    base.typeinfo = load_le(word, 0, 8);
                    base.offset = 0;
                    base.is_virtual = false;
                    base.is_public = true;
                    base.desc_address = base_address;
                    base.desc_width = 8;
                    desc.bases.push_back(base);
                    typeinfo_bases_[typeinfo].push_back(base.typeinfo);
                }
                else if (invalid_) return ParseState::invalid;
                else state = ParseState::incomplete;
            }
            else if (desc.kind == TypeDesc::Kind::vmi)
            {
                u64 flags_address = 0;
                if (!checked_add(typeinfo, 16, flags_address))
                {
                    fail("RTTI base-array address overflows");
                    return ParseState::invalid;
                }

                if (!read_word(flags_address, word))
                {
                    if (invalid_) return ParseState::invalid;
                    state = ParseState::incomplete;
                }
                else
                {
                    const u32 count = static_cast<u32>(load_le(word, 0, 8) >> 32);
                    if (count > kMaxDirectBases)
                    {
                        fail("RTTI class has more than 4096 direct bases");
                        return ParseState::invalid;
                    }

                    for (std::size_t i = 0; i < count; ++i)
                    {
                        u64 entry_address = 0;
                        u64 array_address = 0;
                        if (!checked_add(flags_address, 8, array_address) ||
                            !checked_add(array_address, static_cast<u64>(i) * 16, entry_address))
                        {
                            fail("RTTI base entry address overflows");
                            return ParseState::invalid;
                        }

                        std::vector<u8> entry;
                        const ReadOutcome outcome = read(entry_address, 16, entry);
                        if (outcome.state == ReadState::invalid)
                        {
                            fail("address range overflows");
                            return ParseState::invalid;
                        }
                        if (outcome.state == ReadState::missing)
                        {
                            record_missing(outcome);
                            incomplete_ = true;
                            state = ParseState::incomplete;
                            break;
                        }

                        DescBase base;
                        base.typeinfo = load_le(entry, 0, 8);
                        const u64 offset_flags = load_le(entry, 8, 8);
                        base.is_virtual = (offset_flags & 0x1u) != 0;
                        base.is_public = (offset_flags & 0x2u) != 0;
                        // Arithmetic right shift of the signed word.
                        base.offset = static_cast<i64>(offset_flags) >> 8;
                        base.desc_address = entry_address;
                        base.desc_width = 16;
                        desc.bases.push_back(base);
                        typeinfo_bases_[typeinfo].push_back(base.typeinfo);
                    }
                }
            }

            return state;
        }

        const TypeDesc* ensure_desc(u64 typeinfo)
        {
            const auto it = desc_cache_.find(typeinfo);
            if (it != desc_cache_.end())
            {
                if (it->second.state == ParseState::invalid)
                {
                    invalid_ = true;
                    return nullptr;
                }
                if (it->second.state == ParseState::incomplete) incomplete_ = true;
                return &it->second.desc;
            }

            CachedDesc cached;
            cached.state = parse_desc(typeinfo, cached.desc);
            auto inserted = desc_cache_.emplace(typeinfo, std::move(cached));
            const CachedDesc& stored = inserted.first->second;
            if (stored.state == ParseState::invalid)
            {
                invalid_ = true;
                return nullptr;
            }
            if (stored.state == ParseState::incomplete) incomplete_ = true;
            return &stored.desc;
        }

        // ---------- object graph expansion ----------

        std::size_t add_node(u64 typeinfo, u64 address, std::deque<std::size_t>& queue)
        {
            const auto key = std::make_pair(typeinfo, address);
            const auto it = node_map_.find(key);
            if (it != node_map_.end()) return it->second;
            if (nodes_.size() >= max_nodes_)
            {
                budget_exhausted_ = true;
                incomplete_ = true;
                detail_ = "max_nodes exhausted";
                return std::numeric_limits<std::size_t>::max();
            }
            const std::size_t index = nodes_.size();
            nodes_.push_back({typeinfo, address, std::string()});
            node_map_.emplace(key, index);
            queue.push_back(index);
            return index;
        }

        void process_node(std::size_t index)
        {
            // Copy the node's identity: pushing new nodes below may reallocate
            // nodes_, so no reference into it may be held across an expansion.
            const u64 node_address = nodes_[index].address;
            const u64 node_typeinfo = nodes_[index].typeinfo;
            std::vector<u8> word;

            // Verify this subobject's live vptr against the recovered root.
            bool vptr_ok = false;
            u64 vptr = 0;

            const ReadOutcome vptr_read = read(node_address, 8, word);
            if (vptr_read.state == ReadState::invalid)
            {
                fail("address range overflows");
                return;
            }
            if (vptr_read.state == ReadState::missing)
            {
                record_missing(vptr_read);
                incomplete_ = true;
            }
            else
            {
                vptr = load_le(word, 0, 8);
                if (vptr < 16)
                {
                    fail("vptr address underflow");
                    return;
                }
                vptr_ok = true;

                const ReadOutcome top_read = read(vptr - 16, 8, word);
                if (top_read.state == ReadState::invalid)
                {
                    fail("address range overflows");
                    return;
                }
                if (top_read.state == ReadState::missing)
                {
                    record_missing(top_read);
                    incomplete_ = true;
                }
                else
                {
                    const i64 offset_to_top = static_cast<i64>(load_le(word, 0, 8));
                    u64 top = 0;
                    if (!checked_add_signed(node_address, offset_to_top, top))
                    {
                        fail("subobject offset-to-top overflows the address space");
                        return;
                    }
                    if (top != complete_)
                    {
                        fail("subobject offset-to-top contradicts the complete object");
                        return;
                    }
                }

                const ReadOutcome type_read = read(vptr - 8, 8, word);
                if (type_read.state == ReadState::invalid)
                {
                    fail("address range overflows");
                    return;
                }
                if (type_read.state == ReadState::missing)
                {
                    record_missing(type_read);
                    incomplete_ = true;
                }
                else if (load_le(word, 0, 8) != dynamic_)
                {
                    fail("subobject dynamic RTTI contradicts the root");
                    return;
                }
            }

            const TypeDesc* desc = ensure_desc(node_typeinfo);
            if (desc == nullptr) return;
            nodes_[index].name = desc->name;
            if (desc->kind == TypeDesc::Kind::unknown || desc->kind == TypeDesc::Kind::unreadable)
            {
                incomplete_ = true;
                return;
            }

            for (const DescBase& base : desc->bases)
            {
                if (invalid_ || budget_exhausted_) return;

                u64 child_address = 0;
                u64 slot_address = 0;

                if (!base.is_virtual)
                {
                    if (!checked_add_signed(node_address, base.offset, child_address))
                    {
                        fail("non-virtual base offset overflows the address space");
                        return;
                    }
                }
                else
                {
                    // The virtual-base displacement slot is found through the
                    // current parent subobject's live vptr and the RTTI offset.
                    if (!vptr_ok)
                    {
                        incomplete_ = true;
                        continue;
                    }
                    if (!checked_add_signed(vptr, base.offset, slot_address))
                    {
                        fail("virtual base slot address overflows");
                        return;
                    }
                    std::vector<u8> slot;
                    const ReadOutcome slot_read = read(slot_address, 8, slot);
                    if (slot_read.state == ReadState::invalid)
                    {
                        fail("address range overflows");
                        return;
                    }
                    if (slot_read.state == ReadState::missing)
                    {
                        record_missing(slot_read);
                        incomplete_ = true;
                        continue;
                    }
                    const i64 displacement = static_cast<i64>(load_le(slot, 0, 8));
                    if (!checked_add_signed(node_address, displacement, child_address))
                    {
                        fail("virtual base displacement overflows the address space");
                        return;
                    }
                }

                const auto key = std::make_pair(base.typeinfo, child_address);
                auto it = node_map_.find(key);
                std::size_t child_index = 0;
                if (it == node_map_.end())
                {
                    if (nodes_.size() >= max_nodes_)
                    {
                        budget_exhausted_ = true;
                        incomplete_ = true;
                        detail_ = "max_nodes exhausted";
                        return;
                    }
                    child_index = nodes_.size();
                    nodes_.push_back({base.typeinfo, child_address, std::string()});
                    node_map_.emplace(key, child_index);
                    queue_.push_back(child_index);
                }
                else
                {
                    child_index = it->second;
                }

                InternalEdge edge;
                edge.parent = index;
                edge.child = child_index;
                edge.is_virtual = base.is_virtual;
                edge.is_public = base.is_public;
                edge.evidence.push_back({space_at(base.desc_address), base.desc_address,
                                         base.desc_width});
                if (base.is_virtual)
                {
                    edge.evidence.push_back({space_at(node_address), node_address, 8});
                    edge.evidence.push_back({space_at(slot_address), slot_address, 8});
                }
                edges_.push_back(std::move(edge));
            }
        }

        // Depth-first walk over the typeinfo -> base-typeinfo relation. A back
        // edge means the reachable RTTI inheritance graph contains a cycle.
        void detect_inheritance_cycle()
        {
            const auto root_edge = typeinfo_bases_.find(dynamic_);
            if (root_edge == typeinfo_bases_.end()) return;

            std::map<u64, int> colour;
            std::vector<std::pair<u64, std::size_t>> stack;
            colour[dynamic_] = 1;
            stack.emplace_back(dynamic_, 0);

            while (!stack.empty())
            {
                u64 current = stack.back().first;
                std::size_t& next = stack.back().second;
                const auto it = typeinfo_bases_.find(current);
                if (it == typeinfo_bases_.end() || next >= it->second.size())
                {
                    colour[current] = 2;
                    stack.pop_back();
                    continue;
                }
                const u64 neighbour = it->second[next++];
                const auto found = colour.find(neighbour);
                const int state = found == colour.end() ? 0 : found->second;
                if (state == 1)
                {
                    fail("reachable RTTI inheritance cycle");
                    return;
                }
                if (state == 0)
                {
                    colour[neighbour] = 1;
                    stack.emplace_back(neighbour, 0);
                }
            }
        }

        // ---------- result assembly ----------

        rtti::Result finalize()
        {
            rtti::Result result;
            result.complete_object = complete_;
            result.dynamic_type = dynamic_;
            result.detail = detail_;

            result.missing = missing_;
            std::sort(result.missing.begin(), result.missing.end(),
                      [](const rtti::Evidence& a, const rtti::Evidence& b) {
                          if (a.address != b.address) return a.address < b.address;
                          if (a.width != b.width) return a.width < b.width;
                          return a.space < b.space;
                      });
            result.missing.erase(
                std::unique(result.missing.begin(), result.missing.end(),
                            [](const rtti::Evidence& a, const rtti::Evidence& b) {
                                return same_evidence(a, b);
                            }),
                result.missing.end());

            // Nodes sort by (address, typeinfo); edge endpoints and candidate
            // indices are remapped into that order.
            std::vector<std::size_t> order(nodes_.size());
            for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
            std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
                if (nodes_[a].address != nodes_[b].address)
                    return nodes_[a].address < nodes_[b].address;
                return nodes_[a].typeinfo < nodes_[b].typeinfo;
            });
            std::vector<std::size_t> final_index(nodes_.size(), 0);
            for (std::size_t i = 0; i < order.size(); ++i) final_index[order[i]] = i;

            // Least fixed point of public reachability from the root.
            std::vector<bool> public_flag(nodes_.size(), false);
            if (!nodes_.empty())
            {
                public_flag[root_index_] = true;  // the root node is always public
                bool changed = true;
                while (changed)
                {
                    changed = false;
                    for (const InternalEdge& edge : edges_)
                    {
                        if (edge.is_public && public_flag[edge.parent] && !public_flag[edge.child])
                        {
                            public_flag[edge.child] = true;
                            changed = true;
                        }
                    }
                }
            }

            for (std::size_t i = 0; i < order.size(); ++i)
            {
                const InternalNode& node = nodes_[order[i]];
                result.nodes.push_back({node.typeinfo, node.address, node.name,
                                        public_flag[order[i]]});
            }

            // Merge duplicate physical edge descriptions, keeping all of the
            // read evidence accumulated for them.
            std::map<std::tuple<std::size_t, std::size_t, bool, bool>, std::size_t> edge_map;
            for (const InternalEdge& edge : edges_)
            {
                const std::size_t parent = final_index[edge.parent];
                const std::size_t child = final_index[edge.child];
                const auto key = std::make_tuple(parent, child, edge.is_virtual, edge.is_public);
                const auto found = edge_map.find(key);
                std::size_t target;
                if (found == edge_map.end())
                {
                    target = result.edges.size();
                    rtti::Edge merged;
                    merged.parent = parent;
                    merged.child = child;
                    merged.is_virtual = edge.is_virtual;
                    merged.is_public = edge.is_public;
                    result.edges.push_back(std::move(merged));
                    edge_map.emplace(key, target);
                }
                else
                {
                    target = found->second;
                }

                for (const rtti::Evidence& item : edge.evidence)
                {
                    bool duplicate = false;
                    for (const rtti::Evidence& existing : result.edges[target].evidence)
                        if (same_evidence(existing, item)) { duplicate = true; break; }
                    if (!duplicate) result.edges[target].evidence.push_back(item);
                }
            }

            std::sort(result.edges.begin(), result.edges.end(),
                      [](const rtti::Edge& a, const rtti::Edge& b) {
                          if (a.parent != b.parent) return a.parent < b.parent;
                          if (a.child != b.child) return a.child < b.child;
                          if (a.is_virtual != b.is_virtual) return !a.is_virtual;
                          return a.is_public < b.is_public;
                      });

            // Nodes are already ordered by address, so candidate indices are
            // naturally sorted by address.
            for (std::size_t i = 0; i < result.nodes.size(); ++i)
                if (result.nodes[i].typeinfo == wanted_ && result.nodes[i].public_from_top)
                    result.candidates.push_back(i);

            if (invalid_)
            {
                result.status = rtti::Status::invalid;
                result.verdict = rtti::Verdict::invalid;
                return result;
            }

            result.status = (incomplete_ || budget_exhausted_)
                ? rtti::Status::incomplete
                : rtti::Status::complete;

            if (result.candidates.size() >= 2)
                result.verdict = rtti::Verdict::ambiguous;
            else if (result.status == rtti::Status::incomplete)
                result.verdict = rtti::Verdict::unknown;
            else if (result.candidates.empty())
                result.verdict = rtti::Verdict::none;
            else
                result.verdict = rtti::Verdict::unique;

            return result;
        }

        const elf::ELF& elf_;
        const std::vector<rtti::Region>& input_regions_;
        const u64 source_;
        const u64 wanted_;
        const rtti::Kinds kinds_;
        const std::size_t max_nodes_;

        std::size_t root_index_ = 0;
        std::vector<Span> load_spans_;
        std::vector<RegionView> region_views_;

        bool invalid_ = false;
        bool incomplete_ = false;
        bool budget_exhausted_ = false;
        std::string detail_;

        u64 complete_ = 0;
        u64 dynamic_ = 0;

        std::vector<InternalNode> nodes_;
        std::map<std::pair<u64, u64>, std::size_t> node_map_;
        std::deque<std::size_t> queue_;
        std::vector<InternalEdge> edges_;
        std::vector<rtti::Evidence> missing_;

        std::map<u64, CachedDesc> desc_cache_;
        std::map<u64, std::vector<u64>> typeinfo_bases_;
    };
}

namespace rtti
{
    Result inspect_object(const elf::ELF& image, const std::vector<Region>& regions,
                          uint64_t source_subobject, uint64_t wanted_typeinfo, Kinds kinds,
                          std::size_t max_nodes)
    {
        Engine engine(image, regions, source_subobject, wanted_typeinfo, kinds, max_nodes);
        return engine.run();
    }
}
