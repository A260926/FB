// RTTI object-graph recovery tests. Each case builds its own ELF fixture with
// an independent layout; TASK_CHECK verifies concrete addresses, identities,
// edges and evidence produced by the production analysis path.
#include "task_support/check.h"

#include "include/elf.hpp"
#include "include/rtti_inspect.hpp"
#include "task_support/fixture.hpp"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace
{
    constexpr uint64_t kImageVa = 0x400000;
    constexpr uint64_t kClassTag = 0x810001;
    constexpr uint64_t kSiTag = 0x810002;
    constexpr uint64_t kVmiTag = 0x810003;

    rtti::Kinds kinds()
    {
        return rtti::Kinds{kClassTag, kSiTag, kVmiTag};
    }

    // A fixture builder: one PT_LOAD covering the whole file image at
    // kImageVa, plus a snapshot of object bytes at a configurable base.
    struct Rig
    {
        std::vector<uint8_t> bytes;
        std::vector<uint8_t> snap;
        uint64_t object_va;
        uint64_t cursor;
        std::vector<std::pair<size_t, size_t>> views;

        explicit Rig(size_t file_size = 0x2000, size_t snap_size = 0x400,
                     uint64_t base = 0x91000000)
            : bytes(file_size, 0), snap(snap_size, 0), object_va(base),
              cursor(kImageVa + 0x300)
        {
            init_header(file_size);
            views.emplace_back(0, snap_size);
        }

        void init_header(size_t size)
        {
            bytes[0] = 0x7f; bytes[1] = 'E'; bytes[2] = 'L'; bytes[3] = 'F';
            bytes[4] = 2; bytes[5] = 1; bytes[6] = 1;
            fpatch(16, 2, 2);        // ET_EXEC
            fpatch(18, 62, 2);       // EM_X86_64
            fpatch(20, 1, 4);
            fpatch(24, 0x400100);
            fpatch(32, 64);          // e_phoff
            fpatch(40, 0);           // e_shoff
            fpatch(48, 0, 4);
            fpatch(52, 64, 2);       // e_ehsize
            fpatch(54, 56, 2);       // e_phentsize
            fpatch(56, 1, 2);        // e_phnum
            fpatch(58, 64, 2);
            fpatch(60, 0, 2);
            fpatch(62, 0, 2);
            fpatch(64, 1, 4);        // PT_LOAD
            fpatch(68, 4, 4);        // PF_R
            fpatch(72, 0);           // p_offset
            fpatch(80, kImageVa);    // p_vaddr
            fpatch(88, kImageVa);    // p_paddr
            fpatch(96, size);        // p_filesz
            fpatch(104, size);       // p_memsz
            fpatch(112, 4096);       // p_align
        }

        void fpatch(uint64_t offset, uint64_t value, size_t width = 8)
        {
            if (offset + width > bytes.size()) throw std::out_of_range("fpatch");
            for (size_t i = 0; i < width; ++i)
                bytes[offset + i] = static_cast<uint8_t>(value >> (8 * i));
        }

        void fput(uint64_t va, uint64_t value, size_t width = 8)
        {
            if (va < kImageVa || va - kImageVa + width > bytes.size())
                throw std::out_of_range("fput");
            for (size_t i = 0; i < width; ++i)
                bytes[va - kImageVa + i] = static_cast<uint8_t>(value >> (8 * i));
        }

        void oput(uint64_t va, uint64_t value, size_t width = 8)
        {
            if (va < object_va || va - object_va + width > snap.size())
                throw std::out_of_range("oput");
            for (size_t i = 0; i < width; ++i)
                snap[va - object_va + i] = static_cast<uint8_t>(value >> (8 * i));
        }

        uint64_t alloc_file(size_t width, uint64_t align = 8)
        {
            cursor = (cursor + align - 1) / align * align;
            const uint64_t va = cursor;
            cursor += width;
            if (cursor > kImageVa + bytes.size()) throw std::length_error("image full");
            return va;
        }

        uint64_t name(const std::string& text)
        {
            const uint64_t address = alloc_file(text.size() + 1, 1);
            for (size_t i = 0; i < text.size(); ++i)
                bytes[address - kImageVa + i] = static_cast<uint8_t>(text[i]);
            bytes[address - kImageVa + text.size()] = 0;
            return address;
        }

        uint64_t class_info(const std::string& text)
        {
            const uint64_t typeinfo = alloc_file(16);
            fput(typeinfo, kClassTag);
            fput(typeinfo + 8, name(text));
            return typeinfo;
        }

        uint64_t si_info(const std::string& text, uint64_t base)
        {
            const uint64_t typeinfo = alloc_file(24);
            fput(typeinfo, kSiTag);
            fput(typeinfo + 8, name(text));
            fput(typeinfo + 16, base);
            return typeinfo;
        }

        uint64_t vmi_info(const std::string& text,
                          const std::vector<std::pair<uint64_t, uint64_t>>& bases)
        {
            const uint64_t typeinfo = alloc_file(24 + 16 * bases.size());
            fput(typeinfo, kVmiTag);
            fput(typeinfo + 8, name(text));
            fput(typeinfo + 16, static_cast<uint64_t>(bases.size()) << 32);
            for (size_t i = 0; i < bases.size(); ++i)
            {
                fput(typeinfo + 24 + 16 * i, bases[i].first);
                fput(typeinfo + 32 + 16 * i, bases[i].second);
            }
            return typeinfo;
        }

        // Vtable address point: [slot -24][slot -32]... [top][dynamic][vptr].
        uint64_t vtable(int64_t top_offset, uint64_t dynamic_type,
                        const std::vector<int64_t>& slots = {})
        {
            const uint64_t base = alloc_file(16 + 8 * slots.size());
            const uint64_t vptr = base + 16 + 8 * slots.size();
            fput(vptr - 16, static_cast<uint64_t>(top_offset));
            fput(vptr - 8, dynamic_type);
            for (size_t i = 0; i < slots.size(); ++i)
                fput(vptr - 24 - 8 * i, static_cast<uint64_t>(slots[i]));
            return vptr;
        }

        std::vector<rtti::Region> regions() const
        {
            std::vector<rtti::Region> result;
            for (const auto& view : views)
            {
                rtti::Region region;
                region.address = object_va + view.first;
                region.bytes.assign(snap.begin() + view.first,
                                    snap.begin() + view.first + view.second);
                result.push_back(std::move(region));
            }
            return result;
        }

        void write(const std::string& path) const
        {
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(bytes.data()),
                      static_cast<std::streamsize>(bytes.size()));
            if (!out) throw std::runtime_error("fixture write failed");
        }

        std::unique_ptr<elf::ELF> image(const std::string& path) const
        {
            write(path);
            return std::make_unique<elf::ELF>(path);
        }
    };

    // Itanium offset/flags word: bit 0 virtual, bit 1 public, offset << 8.
    std::uint64_t nb_public(std::int64_t offset)
    {
        return static_cast<uint64_t>(offset) * 256 + 2;
    }

    std::uint64_t nb_private(std::int64_t offset)
    {
        return static_cast<uint64_t>(offset) * 256;
    }

    std::uint64_t vb_public(std::int64_t offset)
    {
        return static_cast<uint64_t>(offset) * 256 + 3;
    }

    std::uint64_t vb_private(std::int64_t offset)
    {
        return static_cast<uint64_t>(offset) * 256 + 1;
    }

    int find_node(const rtti::Result& result, uint64_t typeinfo, uint64_t address)
    {
        for (size_t i = 0; i < result.nodes.size(); ++i)
            if (result.nodes[i].typeinfo == typeinfo && result.nodes[i].address == address)
                return static_cast<int>(i);
        return -1;
    }

    int find_edge(const rtti::Result& result, int parent, int child,
                  bool is_virtual, bool is_public)
    {
        for (size_t i = 0; i < result.edges.size(); ++i)
        {
            const rtti::Edge& edge = result.edges[i];
            if (static_cast<int>(edge.parent) == parent &&
                static_cast<int>(edge.child) == child &&
                edge.is_virtual == is_virtual && edge.is_public == is_public)
                return static_cast<int>(i);
        }
        return -1;
    }

    size_t count_type(const rtti::Result& result, uint64_t typeinfo)
    {
        size_t count = 0;
        for (const rtti::Node& node : result.nodes)
            if (node.typeinfo == typeinfo) ++count;
        return count;
    }

    bool evidence_is(const rtti::Edge& edge, size_t index, const char* space,
                     uint64_t address, size_t width)
    {
        if (index >= edge.evidence.size()) return false;
        return edge.evidence[index].space == space &&
               edge.evidence[index].address == address &&
               edge.evidence[index].width == width;
    }

    bool node_public(const rtti::Result& result, int index)
    {
        return index >= 0 && result.nodes[static_cast<size_t>(index)].public_from_top;
    }

    bool invalid(const rtti::Result& result)
    {
        return result.status == rtti::Status::invalid &&
               result.verdict == rtti::Verdict::invalid;
    }

    bool is_complete(const rtti::Result& result, rtti::Verdict verdict)
    {
        return result.status == rtti::Status::complete && result.verdict == verdict;
    }

    // Builds the classic diamond used by the graph and truncated-branch cases:
    // D : B, C ; B : virtual A ; C : virtual A. A is shared.
    struct Diamond
    {
        Rig rig;
        uint64_t top = rig.object_va;
        uint64_t A, B, C, D;
        uint64_t Vd, Vc, Va;
    };

    std::unique_ptr<Diamond> make_diamond(uint64_t base)
    {
        auto d = std::make_unique<Diamond>(Diamond{Rig(0x2000, 0x400, base)});
        d->A = d->rig.class_info("A");
        d->B = d->rig.vmi_info("B", {{d->A, vb_public(-24)}});
        d->C = d->rig.vmi_info("C", {{d->A, vb_public(-24)}});
        d->D = d->rig.vmi_info("D", {{d->B, nb_public(0)},
                                     {d->C, nb_public(16)}});
        d->Vd = d->rig.vtable(0, d->D, {32});
        d->Vc = d->rig.vtable(-16, d->D, {16});
        d->Va = d->rig.vtable(-32, d->D, {});
        d->rig.oput(d->top, d->Vd);
        d->rig.oput(d->top + 16, d->Vc);
        d->rig.oput(d->top + 32, d->Va);
        return d;
    }

    // ---------------------------------------------------------------- graph

    int graph_diamond_identity()
    {
        auto d = make_diamond(0x91000000);
        auto image = d->rig.image(".task-build/case_graph_diamond.elf");
        const auto result = rtti::inspect_object(*image, d->rig.regions(),
                                                 d->top + 16, d->A, kinds());

        TASK_CHECK(is_complete(result, rtti::Verdict::unique));
        TASK_CHECK(result.complete_object == d->top);
        TASK_CHECK(result.dynamic_type == d->D);
        TASK_CHECK(result.nodes.size() == 4);
        TASK_CHECK(result.edges.size() == 4);
        TASK_CHECK(result.candidates.size() == 1);
        TASK_CHECK(result.missing.empty());

        const int root = find_node(result, d->D, d->top);
        const int b = find_node(result, d->B, d->top);
        const int c = find_node(result, d->C, d->top + 16);
        const int a = find_node(result, d->A, d->top + 32);
        TASK_CHECK(root >= 0 && b >= 0 && c >= 0 && a >= 0);
        TASK_CHECK(count_type(result, d->A) == 1);
        TASK_CHECK(node_public(result, root) && node_public(result, b) &&
                   node_public(result, c) && node_public(result, a));
        TASK_CHECK(result.nodes[static_cast<size_t>(a)].name == "A");
        TASK_CHECK(result.nodes[static_cast<size_t>(b)].name == "B");
        TASK_CHECK(result.nodes[static_cast<size_t>(c)].name == "C");
        TASK_CHECK(result.nodes[static_cast<size_t>(root)].name == "D");
        TASK_CHECK(static_cast<int>(result.candidates[0]) == a);

        const int edge_t_b = find_edge(result, root, b, false, true);
        const int edge_t_c = find_edge(result, root, c, false, true);
        const int edge_b_a = find_edge(result, b, a, true, true);
        const int edge_c_a = find_edge(result, c, a, true, true);
        TASK_CHECK(edge_t_b >= 0 && edge_t_c >= 0 && edge_b_a >= 0 && edge_c_a >= 0);
        TASK_CHECK(evidence_is(result.edges[edge_t_b], 0, "elf", d->D + 24, 16));
        TASK_CHECK(evidence_is(result.edges[edge_b_a], 0, "elf", d->B + 24, 16));
        TASK_CHECK(evidence_is(result.edges[edge_b_a], 1, "snapshot", d->top, 8));
        TASK_CHECK(evidence_is(result.edges[edge_b_a], 2, "elf", d->Vd - 24, 8));
        TASK_CHECK(evidence_is(result.edges[edge_c_a], 0, "elf", d->C + 24, 16));
        TASK_CHECK(evidence_is(result.edges[edge_c_a], 1, "snapshot", d->top + 16, 8));
        TASK_CHECK(evidence_is(result.edges[edge_c_a], 2, "elf", d->Vc - 24, 8));
        return 0;
    }

    int graph_private_then_public()
    {
        Rig rig(0x2000, 0x400, 0x92000000);
        const uint64_t top = rig.object_va;
        const uint64_t Y = rig.class_info("Y");
        const uint64_t W = rig.class_info("W");
        const uint64_t S = rig.vmi_info("S", {{Y, nb_public(8)}});
        const uint64_t P = rig.vmi_info("P", {{W, nb_public(8)},
                                              {S, vb_public(-24)}});
        const uint64_t M = rig.vmi_info("M", {{S, vb_public(-24)}});
        const uint64_t T = rig.vmi_info("T", {{P, nb_private(16)},
                                              {M, nb_public(0)}});

        const uint64_t Vt = rig.vtable(0, T, {32});
        const uint64_t Vp = rig.vtable(-16, T, {16});
        const uint64_t Vw = rig.vtable(-24, T, {});
        const uint64_t Vs = rig.vtable(-32, T, {});
        const uint64_t Vy = rig.vtable(-40, T, {});
        rig.oput(top, Vt);
        rig.oput(top + 16, Vp);
        rig.oput(top + 24, Vw);
        rig.oput(top + 32, Vs);
        rig.oput(top + 40, Vy);

        auto image = rig.image(".task-build/case_private_public.elf");
        const auto result = rtti::inspect_object(*image, rig.regions(),
                                                 top, Y, kinds());
        TASK_CHECK(is_complete(result, rtti::Verdict::unique));
        TASK_CHECK(result.nodes.size() == 6);
        TASK_CHECK(result.edges.size() == 6);

        const int nT = find_node(result, T, top);
        const int nM = find_node(result, M, top);
        const int nP = find_node(result, P, top + 16);
        const int nS = find_node(result, S, top + 32);
        const int nY = find_node(result, Y, top + 40);
        const int nW = find_node(result, W, top + 24);
        TASK_CHECK(nT >= 0 && nM >= 0 && nP >= 0 && nS >= 0 && nY >= 0 && nW >= 0);
        TASK_CHECK(node_public(result, nT) && node_public(result, nM));
        TASK_CHECK(!node_public(result, nP));
        TASK_CHECK(node_public(result, nS));
        TASK_CHECK(node_public(result, nY));
        TASK_CHECK(!node_public(result, nW));
        TASK_CHECK(result.candidates.size() == 1);
        TASK_CHECK(static_cast<int>(result.candidates[0]) == nY);

        const int edgeP = find_edge(result, nT, nP, false, false);
        const int edgeM = find_edge(result, nT, nM, false, true);
        TASK_CHECK(edgeP >= 0 && edgeM >= 0);
        TASK_CHECK(evidence_is(result.edges[edgeP], 0, "elf", T + 24, 16));
        TASK_CHECK(evidence_is(result.edges[edgeM], 0, "elf", T + 40, 16));

        // The private-only W target cannot become a public candidate.
        const auto private_query = rtti::inspect_object(*image, rig.regions(),
                                                        top, W, kinds());
        TASK_CHECK(is_complete(private_query, rtti::Verdict::none));
        TASK_CHECK(private_query.candidates.empty());
        TASK_CHECK(find_node(private_query, W, top + 24) >= 0);
        return 0;
    }

    int graph_repeated_nonvirtual()
    {
        Rig rig(0x2000, 0x400, 0x93000000);
        const uint64_t top = rig.object_va;
        const uint64_t B = rig.class_info("B");
        const uint64_t C = rig.class_info("C");
        const uint64_t T = rig.vmi_info("T", {{C, nb_public(0)},
                                              {B, nb_public(8)},
                                              {B, nb_public(24)}});
        const uint64_t Vt = rig.vtable(0, T, {});
        const uint64_t Vb1 = rig.vtable(-8, T, {});
        const uint64_t Vb2 = rig.vtable(-24, T, {});
        rig.oput(top, Vt);
        rig.oput(top + 8, Vb1);
        rig.oput(top + 24, Vb2);

        auto image = rig.image(".task-build/case_repeated.elf");
        const auto result = rtti::inspect_object(*image, rig.regions(),
                                                 top, B, kinds());
        TASK_CHECK(is_complete(result, rtti::Verdict::ambiguous));
        TASK_CHECK(result.nodes.size() == 4);
        TASK_CHECK(result.edges.size() == 3);
        TASK_CHECK(count_type(result, B) == 2);
        TASK_CHECK(find_node(result, B, top + 8) >= 0);
        TASK_CHECK(find_node(result, B, top + 24) >= 0);
        TASK_CHECK(find_node(result, C, top) >= 0);
        TASK_CHECK(result.candidates.size() == 2);
        TASK_CHECK(result.nodes[result.candidates[0]].address == top + 8);
        TASK_CHECK(result.nodes[result.candidates[1]].address == top + 24);
        return 0;
    }

    int graph_nested_nonvirtual_offsets()
    {
        Rig rig(0x2000, 0x400, 0x94000000);
        const uint64_t top = rig.object_va;
        const uint64_t N3 = rig.class_info("N3");
        const uint64_t N2 = rig.vmi_info("N2", {{N3, nb_public(16)}});
        const uint64_t N1 = rig.vmi_info("N1", {{N2, nb_public(8)}});
        const uint64_t T = rig.vmi_info("T", {{N1, nb_public(16)}});
        const uint64_t Vt = rig.vtable(0, T, {});
        const uint64_t V1 = rig.vtable(-16, T, {});
        const uint64_t V2 = rig.vtable(-24, T, {});
        const uint64_t V3 = rig.vtable(-40, T, {});
        rig.oput(top, Vt);
        rig.oput(top + 16, V1);
        rig.oput(top + 24, V2);
        rig.oput(top + 40, V3);

        auto image = rig.image(".task-build/case_nested.elf");
        const auto result = rtti::inspect_object(*image, rig.regions(),
                                                 top, N3, kinds());
        TASK_CHECK(is_complete(result, rtti::Verdict::unique));
        TASK_CHECK(result.nodes.size() == 4);
        TASK_CHECK(result.edges.size() == 3);
        const int nT = find_node(result, T, top);
        const int n1 = find_node(result, N1, top + 16);
        const int n2 = find_node(result, N2, top + 24);
        const int n3 = find_node(result, N3, top + 40);
        TASK_CHECK(nT >= 0 && n1 >= 0 && n2 >= 0 && n3 >= 0);
        TASK_CHECK(find_edge(result, nT, n1, false, true) >= 0);
        TASK_CHECK(find_edge(result, n1, n2, false, true) >= 0);
        TASK_CHECK(find_edge(result, n2, n3, false, true) >= 0);
        TASK_CHECK(evidence_is(result.edges[static_cast<size_t>(
            find_edge(result, n2, n3, false, true))], 0, "elf", N2 + 24, 16));
        TASK_CHECK(result.candidates.size() == 1);
        TASK_CHECK(static_cast<int>(result.candidates[0]) == n3);
        return 0;
    }

    // -------------------------------------------------------------- virtual

    int virtual_shared_slot_evidence()
    {
        Rig rig(0x2000, 0x400, 0x95000000);
        const uint64_t top = rig.object_va;
        const uint64_t A = rig.class_info("A");
        const uint64_t L = rig.vmi_info("L", {{A, vb_public(-24)}});
        const uint64_t R = rig.vmi_info("R", {{A, vb_public(-24)}});
        const uint64_t T = rig.vmi_info("T", {{L, nb_public(8)},
                                              {R, nb_public(40)}});
        const uint64_t Vt = rig.vtable(0, T, {});
        const uint64_t Vl = rig.vtable(-8, T, {40});
        const uint64_t Vr = rig.vtable(-40, T, {8});
        const uint64_t Va = rig.vtable(-48, T, {});
        rig.oput(top, Vt);
        rig.oput(top + 8, Vl);
        rig.oput(top + 40, Vr);
        rig.oput(top + 48, Va);

        auto image = rig.image(".task-build/case_virtual_shared.elf");
        const auto result = rtti::inspect_object(*image, rig.regions(),
                                                 top, A, kinds());
        TASK_CHECK(is_complete(result, rtti::Verdict::unique));
        TASK_CHECK(result.nodes.size() == 4);
        TASK_CHECK(result.edges.size() == 4);
        TASK_CHECK(count_type(result, A) == 1);
        const int nT = find_node(result, T, top);
        const int nL = find_node(result, L, top + 8);
        const int nR = find_node(result, R, top + 40);
        const int nA = find_node(result, A, top + 48);
        TASK_CHECK(nT >= 0 && nL >= 0 && nR >= 0 && nA >= 0);
        TASK_CHECK(result.candidates.size() == 1);
        TASK_CHECK(static_cast<int>(result.candidates[0]) == nA);

        const int la = find_edge(result, nL, nA, true, true);
        const int ra = find_edge(result, nR, nA, true, true);
        TASK_CHECK(la >= 0 && ra >= 0);
        TASK_CHECK(result.edges[static_cast<size_t>(la)].evidence.size() == 3);
        TASK_CHECK(evidence_is(result.edges[la], 0, "elf", L + 24, 16));
        TASK_CHECK(evidence_is(result.edges[la], 1, "snapshot", top + 8, 8));
        TASK_CHECK(evidence_is(result.edges[la], 2, "elf", Vl - 24, 8));
        TASK_CHECK(evidence_is(result.edges[ra], 0, "elf", R + 24, 16));
        TASK_CHECK(evidence_is(result.edges[ra], 1, "snapshot", top + 40, 8));
        TASK_CHECK(evidence_is(result.edges[ra], 2, "elf", Vr - 24, 8));

        size_t incoming = 0;
        for (const rtti::Edge& edge : result.edges)
            if (static_cast<int>(edge.child) == nA) ++incoming;
        TASK_CHECK(incoming == 2);
        return 0;
    }

    int virtual_parent_relative_negative()
    {
        Rig rig(0x2000, 0x400, 0x96000000);
        const uint64_t top = rig.object_va;
        const uint64_t A = rig.class_info("A");
        const uint64_t N = rig.vmi_info("N", {{A, vb_public(-24)}});
        const uint64_t P = rig.class_info("P");
        const uint64_t T = rig.vmi_info("T", {{P, nb_public(0)},
                                              {N, nb_public(0x60)}});
        const uint64_t Vt = rig.vtable(0, T, {});
        const uint64_t Vn = rig.vtable(-0x60, T, {-32});
        const uint64_t Va = rig.vtable(-0x40, T, {});
        rig.oput(top, Vt);
        rig.oput(top + 0x60, Vn);
        rig.oput(top + 0x40, Va);

        auto image = rig.image(".task-build/case_virtual_negative.elf");
        const auto result = rtti::inspect_object(*image, rig.regions(),
                                                 top, A, kinds());
        TASK_CHECK(is_complete(result, rtti::Verdict::unique));
        TASK_CHECK(result.nodes.size() == 4);
        const int nN = find_node(result, N, top + 0x60);
        const int nA = find_node(result, A, top + 0x40);
        TASK_CHECK(nN >= 0 && nA >= 0);
        const int edge = find_edge(result, nN, nA, true, true);
        TASK_CHECK(edge >= 0);
        TASK_CHECK(evidence_is(result.edges[edge], 0, "elf", N + 24, 16));
        TASK_CHECK(evidence_is(result.edges[edge], 1, "snapshot", top + 0x60, 8));
        TASK_CHECK(evidence_is(result.edges[edge], 2, "elf", Vn - 24, 8));
        TASK_CHECK(result.candidates.size() == 1);
        TASK_CHECK(static_cast<int>(result.candidates[0]) == nA);
        return 0;
    }

    int virtual_missing_slot()
    {
        Rig rig(0x2000, 0x400, 0x97000000);
        const uint64_t top = rig.object_va;
        const uint64_t A = rig.class_info("A");
        // N has a virtual base whose slot address is computed first, then
        // placed in the uncovered part of the snapshot address space.
        const uint64_t N = rig.alloc_file(24);
        const uint64_t P = rig.class_info("P");
        const uint64_t Vt = rig.vtable(0, 0, {});
        const uint64_t Vn = rig.vtable(-0x60, 0, {});
        // Root dynamic RTTI must be known before writing the vmi base entry.
        const uint64_t T = rig.vmi_info("T", {{P, nb_public(0)},
                                              {N, nb_public(0x60)}});
        // Build N after T so its RTTI can name T as the dynamic type.
        rig.fput(N, kVmiTag);
        rig.fput(N + 8, rig.name("N"));
        const uint64_t uncovered = top + 0x200;
        const uint64_t slot = uncovered;
        const std::int64_t displacement =
            static_cast<std::int64_t>(uncovered - Vn);
        rig.fput(N + 16, static_cast<uint64_t>(1) << 32);
        rig.fput(N + 24, A);
        rig.fput(N + 32, vb_public(displacement));
        rig.fput(Vt - 16, 0);
        rig.fput(Vt - 8, T);
        rig.fput(Vn - 16, static_cast<uint64_t>(-0x60));
        rig.fput(Vn - 8, T);
        rig.oput(top, Vt);
        rig.oput(top + 0x60, Vn);
        rig.views.clear();
        rig.views.emplace_back(0, 0x100);

        auto image = rig.image(".task-build/case_virtual_missing_slot.elf");
        const auto result = rtti::inspect_object(*image, rig.regions(),
                                                 top, A, kinds());
        TASK_CHECK(result.status == rtti::Status::incomplete);
        TASK_CHECK(result.verdict == rtti::Verdict::unknown);
        TASK_CHECK(result.nodes.size() == 3);
        TASK_CHECK(result.edges.size() == 2);
        TASK_CHECK(find_node(result, A, slot) < 0);
        TASK_CHECK(result.candidates.empty());
        TASK_CHECK(result.missing.size() == 1);
        TASK_CHECK(result.missing[0].address == slot);
        TASK_CHECK(result.missing[0].width == 8);
        TASK_CHECK(result.missing[0].space == "snapshot");
        return 0;
    }

    int virtual_duplicate_entries_merge()
    {
        Rig rig(0x2000, 0x400, 0x98000000);
        const uint64_t top = rig.object_va;
        const uint64_t A = rig.class_info("A");
        const uint64_t T = rig.vmi_info("T", {{A, nb_public(0)}, {A, nb_public(0)}});
        const uint64_t Vt = rig.vtable(0, T, {});
        rig.oput(top, Vt);

        auto image = rig.image(".task-build/case_duplicate_entries.elf");
        const auto result = rtti::inspect_object(*image, rig.regions(),
                                                 top, A, kinds());
        TASK_CHECK(is_complete(result, rtti::Verdict::unique));
        TASK_CHECK(result.nodes.size() == 2);
        TASK_CHECK(result.edges.size() == 1);
        TASK_CHECK(count_type(result, A) == 1);
        TASK_CHECK(result.edges[0].evidence.size() == 2);
        TASK_CHECK(evidence_is(result.edges[0], 0, "elf", T + 24, 16));
        TASK_CHECK(evidence_is(result.edges[0], 1, "elf", T + 40, 16));
        TASK_CHECK(result.candidates.size() == 1);
        return 0;
    }

    // -------------------------------------------------------------- unknown

    int unknown_truncated_branch()
    {
        auto d = make_diamond(0x99000000);
        d->rig.views.clear();
        d->rig.views.emplace_back(0, 24);  // A's vptr at top+32 is missing.
        auto image = d->rig.image(".task-build/case_truncated.elf");
        const auto result = rtti::inspect_object(*image, d->rig.regions(),
                                                 d->top, d->A, kinds());
        TASK_CHECK(result.status == rtti::Status::incomplete);
        TASK_CHECK(result.verdict == rtti::Verdict::unknown);
        TASK_CHECK(result.nodes.size() == 4);
        TASK_CHECK(result.edges.size() == 4);
        TASK_CHECK(result.candidates.size() == 1);
        TASK_CHECK(result.candidates[0] ==
                   static_cast<size_t>(find_node(result, d->A, d->top + 32)));
        TASK_CHECK(find_node(result, d->A, d->top + 32) >= 0);
        TASK_CHECK(result.nodes[result.candidates[0]].name == "A");
        TASK_CHECK(result.missing.size() == 1);
        TASK_CHECK(result.missing[0].address == d->top + 32);
        TASK_CHECK(result.missing[0].width == 8);
        TASK_CHECK(result.missing[0].space == "snapshot");
        return 0;
    }

    int unknown_kind()
    {
        Rig rig(0x2000, 0x400, 0x9a000000);
        const uint64_t top = rig.object_va;
        const uint64_t Z = rig.alloc_file(16);
        rig.fput(Z, 0xdead0001);
        rig.fput(Z + 8, rig.name("Z"));
        const uint64_t T = rig.vmi_info("T", {{Z, nb_public(0)}});
        const uint64_t Vt = rig.vtable(0, T, {});
        rig.oput(top, Vt);

        auto image = rig.image(".task-build/case_unknown_kind.elf");
        const auto result = rtti::inspect_object(*image, rig.regions(),
                                                 top, Z, kinds());
        TASK_CHECK(result.status == rtti::Status::incomplete);
        TASK_CHECK(result.verdict == rtti::Verdict::unknown);
        TASK_CHECK(result.nodes.size() == 2);
        TASK_CHECK(result.edges.size() == 1);
        TASK_CHECK(result.candidates.size() == 1);
        TASK_CHECK(result.detail.find("unknown") != std::string::npos);
        TASK_CHECK(result.missing.empty());
        return 0;
    }

    int unknown_budget()
    {
        auto d = make_diamond(0x9b000000);
        auto image = d->rig.image(".task-build/case_budget.elf");
        const auto two = rtti::inspect_object(*image, d->rig.regions(),
                                              d->top, d->A, kinds(), 2);
        TASK_CHECK(two.status == rtti::Status::incomplete);
        TASK_CHECK(two.verdict == rtti::Verdict::unknown);
        TASK_CHECK(two.nodes.size() == 2);
        TASK_CHECK(two.edges.size() == 1);
        TASK_CHECK(two.candidates.empty());
        TASK_CHECK(two.detail.find("max_nodes") != std::string::npos);

        const auto zero = rtti::inspect_object(*image, d->rig.regions(),
                                               d->top, d->A, kinds(), 0);
        TASK_CHECK(zero.status == rtti::Status::incomplete);
        TASK_CHECK(zero.verdict == rtti::Verdict::unknown);
        TASK_CHECK(zero.nodes.empty());
        return 0;
    }

    int unknown_ambiguous_with_incomplete()
    {
        Rig rig(0x2000, 0x400, 0x9c000000);
        const uint64_t top = rig.object_va;
        const uint64_t Z = rig.alloc_file(16);
        rig.fput(Z, 0xdead0002);
        rig.fput(Z + 8, rig.name("Z"));
        const uint64_t X = rig.class_info("X");
        const uint64_t C = rig.class_info("C");
        const uint64_t T = rig.vmi_info("T", {{C, nb_public(0)},
                                              {X, nb_public(8)},
                                              {X, nb_public(24)},
                                              {Z, nb_private(32)}});
        const uint64_t Vt = rig.vtable(0, T, {});
        const uint64_t Vx1 = rig.vtable(-8, T, {});
        const uint64_t Vx2 = rig.vtable(-24, T, {});
        const uint64_t Vz = rig.vtable(-32, T, {});
        rig.oput(top, Vt);
        rig.oput(top + 8, Vx1);
        rig.oput(top + 24, Vx2);
        rig.oput(top + 32, Vz);

        auto image = rig.image(".task-build/case_ambiguous_incomplete.elf");
        const auto result = rtti::inspect_object(*image, rig.regions(),
                                                 top, X, kinds());
        TASK_CHECK(result.status == rtti::Status::incomplete);
        TASK_CHECK(result.verdict == rtti::Verdict::ambiguous);
        TASK_CHECK(result.nodes.size() == 5);
        TASK_CHECK(result.candidates.size() == 2);
        TASK_CHECK(result.nodes[result.candidates[0]].address == top + 8);
        TASK_CHECK(result.nodes[result.candidates[1]].address == top + 24);
        return 0;
    }

    int unknown_private_only_none()
    {
        Rig rig(0x2000, 0x400, 0x9d000000);
        const uint64_t top = rig.object_va;
        const uint64_t X = rig.class_info("X");
        const uint64_t T = rig.vmi_info("T", {{X, nb_private(16)}});
        const uint64_t Vt = rig.vtable(0, T, {});
        const uint64_t Vx = rig.vtable(-16, T, {});
        rig.oput(top, Vt);
        rig.oput(top + 16, Vx);

        auto image = rig.image(".task-build/case_private_none.elf");
        const auto result = rtti::inspect_object(*image, rig.regions(),
                                                 top, X, kinds());
        TASK_CHECK(is_complete(result, rtti::Verdict::none));
        TASK_CHECK(result.candidates.empty());
        TASK_CHECK(result.nodes.size() == 2);
        const int x = find_node(result, X, top + 16);
        TASK_CHECK(x >= 0 && !node_public(result, x));
        TASK_CHECK(result.edges.size() == 1);
        TASK_CHECK(!result.edges[0].is_public);
        return 0;
    }

    int unknown_retry_after_failure()
    {
        auto d = make_diamond(0x9e000000);
        auto image = d->rig.image(".task-build/case_retry.elf");

        // Invalid query: two overlapping snapshot fragments.
        std::vector<rtti::Region> bad;
        bad.push_back({d->top, std::vector<uint8_t>(0x120, 0)});
        bad.push_back({d->top + 0x100, std::vector<uint8_t>(0x100, 0)});
        const auto first = rtti::inspect_object(*image, bad, d->top, d->A, kinds());
        TASK_CHECK(invalid(first));

        const auto normal = rtti::inspect_object(*image, d->rig.regions(),
                                                 d->top, d->A, kinds());
        TASK_CHECK(is_complete(normal, rtti::Verdict::unique));
        TASK_CHECK(normal.nodes.size() == 4);
        TASK_CHECK(normal.candidates.size() == 1);

        // Incomplete query from a truncated fragment, then a normal query.
        rtti::Region truncated;
        truncated.address = d->top;
        truncated.bytes.assign(d->rig.snap.begin(), d->rig.snap.begin() + 24);
        const auto partial = rtti::inspect_object(*image, {truncated},
                                                  d->top, d->A, kinds());
        TASK_CHECK(partial.status == rtti::Status::incomplete);
        const auto again = rtti::inspect_object(*image, d->rig.regions(),
                                                d->top, d->A, kinds());
        TASK_CHECK(is_complete(again, rtti::Verdict::unique));
        TASK_CHECK(again.nodes.size() == 4);
        return 0;
    }

    int unknown_missing_name()
    {
        Rig rig(0x2000, 0x400, 0x9f000000);
        const uint64_t top = rig.object_va;
        const uint64_t W = rig.alloc_file(24);
        rig.fput(W, kVmiTag);
        rig.fput(W + 8, top + 0x800);  // beyond the snapshot: unreadable.
        rig.fput(W + 16, 0);
        const uint64_t T = rig.vmi_info("T", {{W, nb_public(0)}});
        const uint64_t Vt = rig.vtable(0, T, {});
        rig.oput(top, Vt);

        auto image = rig.image(".task-build/case_missing_name.elf");
        const auto result = rtti::inspect_object(*image, rig.regions(),
                                                 top, W, kinds());
        TASK_CHECK(result.status == rtti::Status::incomplete);
        TASK_CHECK(result.verdict == rtti::Verdict::unknown);
        TASK_CHECK(result.candidates.size() == 1);
        const int w = find_node(result, W, top);
        TASK_CHECK(w >= 0 && result.nodes[static_cast<size_t>(w)].name.empty());
        TASK_CHECK(result.missing.size() == 1);
        TASK_CHECK(result.missing[0].address == top + 0x800);
        TASK_CHECK(result.missing[0].width == 1);
        return 0;
    }

    // -------------------------------------------------------- compatibility

    int compatibility_fixture_diamond()
    {
        fixture::write(".task-build/case_fixture.elf");
        rtti::Result result;
        {
            elf::ELF image(".task-build/case_fixture.elf");
            result = rtti::inspect_object(
                image, {{fixture::object_va, fixture::object()}},
                fixture::object_va + 16, fixture::leaf,
                {fixture::leaf_kind, fixture::si_kind, fixture::vmi_kind});
        }
        TASK_CHECK(is_complete(result, rtti::Verdict::unique));
        TASK_CHECK(result.complete_object == fixture::object_va);
        TASK_CHECK(result.dynamic_type == fixture::root);
        TASK_CHECK(result.nodes.size() == 4);
        TASK_CHECK(result.edges.size() == 4);
        TASK_CHECK(result.candidates.size() == 1);
        const int a = find_node(result, fixture::leaf, fixture::object_va + 48);
        TASK_CHECK(a >= 0);
        TASK_CHECK(count_type(result, fixture::leaf) == 1);
        TASK_CHECK(result.nodes[static_cast<size_t>(a)].name == "1A");
        TASK_CHECK(node_public(result, a));
        TASK_CHECK(result.nodes[result.candidates[0]].address == 0x90000030);

        const int b = find_node(result, fixture::left, fixture::object_va);
        const int c = find_node(result, fixture::right, fixture::object_va + 16);
        const int ba = find_edge(result, b, a, true, true);
        const int ca = find_edge(result, c, a, true, true);
        TASK_CHECK(ba >= 0 && ca >= 0);
        TASK_CHECK(evidence_is(result.edges[ba], 0, "elf", fixture::left + 24, 16));
        TASK_CHECK(evidence_is(result.edges[ba], 1, "snapshot", fixture::object_va, 8));
        TASK_CHECK(evidence_is(result.edges[ba], 2, "elf", 0x400400, 8));
        TASK_CHECK(evidence_is(result.edges[ca], 0, "elf", fixture::right + 24, 16));
        TASK_CHECK(evidence_is(result.edges[ca], 2, "elf", 0x400440, 8));
        return 0;
    }

    int compatibility_result_lifetime()
    {
        fixture::write(".task-build/case_lifetime.elf");
        rtti::Result saved;
        {
            elf::ELF image(".task-build/case_lifetime.elf");
            std::vector<rtti::Region> regions{
                {fixture::object_va, fixture::object()}};
            saved = rtti::inspect_object(image, regions, fixture::object_va + 16,
                                         fixture::leaf,
                                         {fixture::leaf_kind, fixture::si_kind,
                                          fixture::vmi_kind});
            // regions and image both die at the end of this scope.
        }
        TASK_CHECK(saved.status == rtti::Status::complete);
        TASK_CHECK(saved.nodes.size() == 4 && saved.edges.size() == 4);
        const int a = find_node(saved, fixture::leaf, fixture::object_va + 48);
        TASK_CHECK(a >= 0 && saved.nodes[static_cast<size_t>(a)].name == "1A");
        TASK_CHECK(saved.candidates.size() == 1);
        TASK_CHECK(saved.nodes[saved.candidates[0]].address == 0x90000030);
        bool found = false;
        for (const rtti::Edge& edge : saved.edges)
            for (const rtti::Evidence& item : edge.evidence)
                if (item.address == 0x400400 &&
                    item.space == "elf" && item.width == 8)
                    found = true;
        TASK_CHECK(found);
        TASK_CHECK(saved.missing.empty());
        return 0;
    }

    // Minimal valid scene: one class_info root with a vtable at the complete
    // object address.
    struct MiniScene
    {
        Rig rig;
        uint64_t top;
        uint64_t ti;
    };

    MiniScene make_mini(uint64_t base = 0xa0000000, size_t file_size = 0x2000)
    {
        MiniScene scene{Rig(file_size, 0x400, base), base, 0};
        scene.ti = scene.rig.class_info("T");
        const uint64_t vptr = scene.rig.vtable(0, scene.ti, {});
        scene.rig.oput(scene.top, vptr);
        return scene;
    }

    int compatibility_invalid_image()
    {
        MiniScene base = make_mini();
        auto regions = base.rig.regions();
        const uint64_t source = base.top;
        const uint64_t wanted = base.ti;

        auto expect_invalid = [&](const Rig& rig, const char* path) {
            auto image = rig.image(path);
            const auto result = rtti::inspect_object(*image, regions, source,
                                                     wanted, kinds());
            return invalid(result);
        };

        TASK_CHECK(expect_invalid(base.rig, ".task-build/case_inv_magic.elf") == false);

        Rig magic = base.rig;
        magic.bytes[0] = 0;
        TASK_CHECK(expect_invalid(magic, ".task-build/case_inv_magic.elf"));
        Rig class32 = base.rig;
        class32.bytes[4] = 1;
        TASK_CHECK(expect_invalid(class32, ".task-build/case_inv_class.elf"));
        Rig big_endian = base.rig;
        big_endian.bytes[5] = 2;
        TASK_CHECK(expect_invalid(big_endian, ".task-build/case_inv_data.elf"));
        Rig dyn = base.rig;
        dyn.fpatch(16, 3, 2);
        TASK_CHECK(expect_invalid(dyn, ".task-build/case_inv_type.elf"));
        Rig small_phent = base.rig;
        small_phent.fpatch(54, 40, 2);
        TASK_CHECK(expect_invalid(small_phent, ".task-build/case_inv_phent.elf"));
        Rig bad_sizes = base.rig;
        bad_sizes.fpatch(104, 0x1000);
        TASK_CHECK(expect_invalid(bad_sizes, ".task-build/case_inv_sizes.elf"));
        Rig bad_offset = base.rig;
        bad_offset.fpatch(72, 0x100);
        TASK_CHECK(expect_invalid(bad_offset, ".task-build/case_inv_offset.elf"));

        Rig overlapping = base.rig;
        overlapping.fpatch(56, 2, 2);
        overlapping.fpatch(120, 1, 4);    // second PT_LOAD
        overlapping.fpatch(124, 4, 4);
        overlapping.fpatch(128, 0);
        overlapping.fpatch(136, kImageVa + 0x40);   // overlaps the first segment
        overlapping.fpatch(144, kImageVa + 0x40);
        overlapping.fpatch(152, 0x100);
        overlapping.fpatch(160, 0x100);
        overlapping.fpatch(168, 4096);
        {
            auto image = overlapping.image(".task-build/case_inv_overlap.elf");
            const auto result = rtti::inspect_object(*image, regions, source,
                                                     wanted, kinds());
            TASK_CHECK(result.status == rtti::Status::invalid);
        }

        // Missing image file: the constructor never establishes a hold.
        {
            elf::ELF absent(".task-build/case_inv_absent.elf");
            const auto result = rtti::inspect_object(absent, regions, source,
                                                     wanted, kinds());
            TASK_CHECK(invalid(result));
        }
        return 0;
    }

    int compatibility_invalid_regions()
    {
        MiniScene base = make_mini();
        auto image = base.rig.image(".task-build/case_inv_regions.elf");

        std::vector<rtti::Region> overlap{
            {base.top, std::vector<uint8_t>(0x120, 0)},
            {base.top + 0x100, std::vector<uint8_t>(0x100, 0)}};
        TASK_CHECK(invalid(rtti::inspect_object(*image, overlap, base.top,
                                                base.ti, kinds())));

        std::vector<rtti::Region> over_load{
            {kImageVa, std::vector<uint8_t>(16, 0)}};
        TASK_CHECK(invalid(rtti::inspect_object(*image, over_load, base.top,
                                                base.ti, kinds())));

        std::vector<rtti::Region> overflowing{
            {UINT64_MAX - 7, std::vector<uint8_t>(16, 0)}};
        TASK_CHECK(invalid(rtti::inspect_object(*image, overflowing, base.top,
                                                base.ti, kinds())));

        // The same ELF still answers a normal query after these failures.
        const auto good = rtti::inspect_object(*image, base.rig.regions(),
                                               base.top, base.ti, kinds());
        TASK_CHECK(is_complete(good, rtti::Verdict::unique));
        return 0;
    }

    int compatibility_invalid_scene()
    {
        // Contradictory offset-to-top on a reachable subobject.
        {
            Rig rig(0x2000, 0x400, 0xa1000000);
            const uint64_t top = rig.object_va;
            const uint64_t X = rig.class_info("X");
            const uint64_t T = rig.vmi_info("T", {{X, nb_public(8)}});
            const uint64_t Vt = rig.vtable(0, T, {});
            const uint64_t Vx = rig.vtable(0, T, {});  // should be -8.
            rig.oput(top, Vt);
            rig.oput(top + 8, Vx);
            auto image = rig.image(".task-build/case_inv_top.elf");
            TASK_CHECK(invalid(rtti::inspect_object(*image, rig.regions(),
                                                    top, X, kinds())));
        }
        // Contradictory dynamic RTTI on a reachable subobject.
        {
            Rig rig(0x2000, 0x400, 0xa2000000);
            const uint64_t top = rig.object_va;
            const uint64_t X = rig.class_info("X");
            const uint64_t Other = rig.class_info("Other");
            const uint64_t T = rig.vmi_info("T", {{X, nb_public(8)}});
            const uint64_t Vt = rig.vtable(0, T, {});
            const uint64_t Vx = rig.vtable(-8, Other, {});
            rig.oput(top, Vt);
            rig.oput(top + 8, Vx);
            auto image = rig.image(".task-build/case_inv_dynamic.elf");
            TASK_CHECK(invalid(rtti::inspect_object(*image, rig.regions(),
                                                    top, X, kinds())));
        }
        // Reachable RTTI inheritance cycle A : B ; B : A.
        {
            Rig rig(0x2000, 0x400, 0xa3000000);
            const uint64_t top = rig.object_va;
            const uint64_t A = rig.alloc_file(24);
            const uint64_t B = rig.alloc_file(24);
            rig.fput(A, kSiTag);
            rig.fput(A + 8, rig.name("A"));
            rig.fput(B, kSiTag);
            rig.fput(B + 8, rig.name("B"));
            rig.fput(A + 16, B);
            rig.fput(B + 16, A);
            const uint64_t T = rig.vmi_info("T", {{A, nb_public(0)}});
            const uint64_t Vt = rig.vtable(0, T, {});
            rig.oput(top, Vt);
            auto image = rig.image(".task-build/case_inv_cycle.elf");
            TASK_CHECK(invalid(rtti::inspect_object(*image, rig.regions(),
                                                    top, A, kinds())));
        }
        // Kind tags must be mutually distinct.
        {
            MiniScene scene = make_mini(0xa4000000);
            auto image = scene.rig.image(".task-build/case_inv_kinds.elf");
            TASK_CHECK(invalid(rtti::inspect_object(
                *image, scene.rig.regions(), scene.top, scene.ti,
                {kClassTag, kClassTag, kVmiTag})));
        }
        return 0;
    }

    int compatibility_invalid_limits()
    {
        // A mangled name longer than 4096 bytes is invalid.
        {
            MiniScene scene = make_mini(0xa5000000, 0x4000);
            scene.ti = scene.rig.class_info(std::string(4097, 'a'));
            const uint64_t vptr = scene.rig.vtable(0, scene.ti, {});
            scene.rig.oput(scene.top, vptr);
            auto image = scene.rig.image(".task-build/case_inv_name.elf");
            TASK_CHECK(invalid(rtti::inspect_object(*image, scene.rig.regions(),
                                                    scene.top, scene.ti, kinds())));
        }
        // Exactly 4096 bytes is accepted.
        {
            MiniScene scene = make_mini(0xa6000000, 0x4000);
            scene.ti = scene.rig.class_info(std::string(4096, 'b'));
            const uint64_t vptr = scene.rig.vtable(0, scene.ti, {});
            scene.rig.oput(scene.top, vptr);
            auto image = scene.rig.image(".task-build/case_name_limit.elf");
            const auto result = rtti::inspect_object(*image, scene.rig.regions(),
                                                     scene.top, scene.ti, kinds());
            TASK_CHECK(is_complete(result, rtti::Verdict::unique));
            TASK_CHECK(result.nodes.size() == 1);
        }
        // More than 4096 direct bases is invalid.
        {
            Rig rig(0x2000, 0x400, 0xa7000000);
            const uint64_t top = rig.object_va;
            const uint64_t T = rig.alloc_file(24);
            rig.fput(T, kVmiTag);
            rig.fput(T + 8, rig.name("T"));
            rig.fput(T + 16, static_cast<uint64_t>(4097) << 32);
            const uint64_t vptr = rig.vtable(0, T, {});
            rig.oput(top, vptr);
            auto image = rig.image(".task-build/case_inv_bases.elf");
            TASK_CHECK(invalid(rtti::inspect_object(*image, rig.regions(),
                                                    top, T, kinds())));
        }
        return 0;
    }

    int compatibility_adjacent_fragments()
    {
        Rig rig(0x2000, 0x400, 0xa8000000);
        const uint64_t top = rig.object_va;
        const uint64_t Y = rig.class_info("Y");
        const uint64_t X = rig.class_info("X");
        const uint64_t T = rig.vmi_info("T", {{Y, nb_public(8)},
                                              {X, nb_public(32)}});
        const uint64_t Vt = rig.vtable(0, T, {});
        const uint64_t Vy = rig.vtable(-8, T, {});
        const uint64_t Vx = rig.vtable(-32, T, {});
        rig.oput(top, Vt);
        rig.oput(top + 8, Vy);
        rig.oput(top + 32, Vx);
        // The two adjacent fragments are stitched into one logical read that
        // runs from inside the first into the second.
        rig.views.clear();
        rig.views.emplace_back(0, 0x10);
        rig.views.emplace_back(0x10, 0x400 - 0x10);

        auto image = rig.image(".task-build/case_adjacent.elf");
        const auto result = rtti::inspect_object(*image, rig.regions(),
                                                 top, X, kinds());
        TASK_CHECK(result.status == rtti::Status::complete);
        TASK_CHECK(result.verdict == rtti::Verdict::unique);
        TASK_CHECK(result.nodes.size() == 3);
        TASK_CHECK(find_node(result, Y, top + 8) >= 0);
        TASK_CHECK(find_node(result, X, top + 32) >= 0);
        TASK_CHECK(result.candidates.size() == 1);
        TASK_CHECK(result.nodes[result.candidates[0]].address == top + 32);
        TASK_CHECK(result.edges.size() == 2);
        return 0;
    }

    int compatibility_zero_filled_tail()
    {
        Rig rig(0x2000, 0x400, 0xa9000000);
        rig.fpatch(104, 0x2100);  // 0x100 of zero-filled memory past p_filesz.
        const uint64_t top = rig.object_va;
        const uint64_t Z = 0x402000;  // lies in the file-less memory tail.
        const uint64_t T = rig.vmi_info("T", {{Z, nb_public(0)}});
        const uint64_t Vt = rig.vtable(0, T, {});
        rig.oput(top, Vt);

        auto image = rig.image(".task-build/case_zero_tail.elf");
        const auto result = rtti::inspect_object(*image, rig.regions(),
                                                 top, Z, kinds());
        TASK_CHECK(result.status == rtti::Status::incomplete);
        TASK_CHECK(result.verdict == rtti::Verdict::unknown);
        TASK_CHECK(result.missing.empty());
        TASK_CHECK(result.nodes.size() == 2);
        TASK_CHECK(result.detail.find("unknown") != std::string::npos);
        TASK_CHECK(result.candidates.size() == 1);
        return 0;
    }

}

const task_case task_cases[] = {
        {"graph", "diamond_identity", graph_diamond_identity},
        {"graph", "private_then_public", graph_private_then_public},
        {"graph", "repeated_nonvirtual", graph_repeated_nonvirtual},
        {"graph", "nested_nonvirtual_offsets", graph_nested_nonvirtual_offsets},
        {"virtual", "shared_slot_evidence", virtual_shared_slot_evidence},
        {"virtual", "parent_relative_negative", virtual_parent_relative_negative},
        {"virtual", "missing_slot", virtual_missing_slot},
        {"virtual", "duplicate_entries_merge", virtual_duplicate_entries_merge},
        {"unknown", "truncated_branch", unknown_truncated_branch},
        {"unknown", "unknown_kind", unknown_kind},
        {"unknown", "budget", unknown_budget},
        {"unknown", "ambiguous_with_incomplete", unknown_ambiguous_with_incomplete},
        {"unknown", "private_only_none", unknown_private_only_none},
        {"unknown", "retry_after_failure", unknown_retry_after_failure},
        {"unknown", "missing_name", unknown_missing_name},
        {"compatibility", "fixture_diamond", compatibility_fixture_diamond},
        {"compatibility", "result_lifetime", compatibility_result_lifetime},
        {"compatibility", "invalid_image", compatibility_invalid_image},
        {"compatibility", "invalid_regions", compatibility_invalid_regions},
        {"compatibility", "invalid_scene", compatibility_invalid_scene},
        {"compatibility", "invalid_limits", compatibility_invalid_limits},
        {"compatibility", "adjacent_fragments", compatibility_adjacent_fragments},
        {"compatibility", "zero_filled_tail", compatibility_zero_filled_tail},
};
extern const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
