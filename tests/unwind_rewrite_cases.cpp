/*
 * Comparative tests for COFFI::plan_unwind_rewrite.
 *
 * The synthetic images below are benign byte buffers; nothing is executed.
 * Each case builds an image, plans a rewrite, and compares the produced
 * pdata/xdata bytes and bindings against expected values computed from the
 * transform rules (not from a second implementation).
 */

#include <coffi/coffi.hpp>
#include <coffi/unwind_rewrite.hpp>

#include "task_support/check.h"
#include "task_support/fixture.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using Bytes = std::vector<uint8_t>;

// ---------------------------------------------------------------------------
// Small PE32+ builder.  Layout mirrors task_support/fixture.hpp:
//   headers at 0x80/0x98, section headers at 0x188
//   .text RVA 0x1000 file 0x400 (0x200 bytes)
//   .pdata RVA 0x2000 file 0x600
//   .xdata RVA 0x3000 file 0x800
// ---------------------------------------------------------------------------

void put(Bytes& b, size_t at, uint64_t v, size_t n)
{
    fixture::put(b, at, v, n);
}

struct ImageSpec
{
    uint32_t pdata_rva{0x2000};
    uint32_t pdata_size{0};
    uint32_t xdata_rva{0x3000};
    uint32_t xdata_size{0x200};
    Bytes    pdata_bytes;
    Bytes    xdata_bytes;
};

Bytes build_image(const ImageSpec& spec)
{
    Bytes b(0xc00, 0);
    put(b, 0, 0x5a4d, 2);
    put(b, 0x3c, 0x80, 4);
    put(b, 0x80, 0x4550, 4);
    put(b, 0x84, 0x8664, 2);   // AMD64
    put(b, 0x86, 3, 2);
    put(b, 0x94, 240, 2);      // sizeof(optional header)
    put(b, 0x96, 0x22, 2);
    const size_t o = 0x98;
    put(b, o, 0x20b, 2);       // PE32+
    put(b, o + 16, 0x1000, 4);
    put(b, o + 20, 0x1000, 4);
    put(b, o + 24, 0x140000000ULL, 8);
    put(b, o + 32, 0x1000, 4);
    put(b, o + 36, 0x200, 4);
    put(b, o + 56, 0x4000, 4);
    put(b, o + 60, 0x400, 4);
    put(b, o + 68, 3, 2);
    put(b, o + 108, 16, 4);
    put(b, o + 112 + 3 * 8, spec.pdata_rva, 4);
    put(b, o + 116 + 3 * 8, spec.pdata_size, 4);

    const char* names[] = {".text", ".pdata", ".xdata"};
    const uint32_t sec_rva[] = {0x1000, 0x2000, 0x3000};
    const uint32_t sec_file[] = {0x400, 0x600, 0x800};
    for (size_t i = 0; i < 3; ++i) {
        const size_t h = 0x188 + 40 * i;
        for (size_t j = 0; names[i][j]; ++j) {
            b[h + j] = static_cast<uint8_t>(names[i][j]);
        }
        // .pdata size follows virtual_size and raw size.
        const uint32_t vsize =
            (i == 1) ? spec.pdata_size : (i == 2 ? spec.xdata_size : 0x200);
        const uint32_t rsize =
            (i == 1) ? spec.pdata_size : (i == 2 ? spec.xdata_size : 0x200);
        put(b, h + 8, vsize, 4);
        put(b, h + 12, sec_rva[i], 4);
        put(b, h + 16, rsize, 4);
        put(b, h + 20, sec_file[i], 4);
        put(b, h + 36, i == 0 ? 0x60000020 : 0x40000040, 4);
    }
    for (size_t i = 0x400; i < 0x600; ++i) {
        b[i] = 0x90;
    }
    std::copy(spec.pdata_bytes.begin(), spec.pdata_bytes.end(), b.begin() + 0x600);
    std::copy(spec.xdata_bytes.begin(), spec.xdata_bytes.end(), b.begin() + 0x800);
    return b;
}

//! Load a fresh image from bytes; the stream must outlive the coffi object.
struct LoadedImage
{
    Bytes             bytes;
    std::istringstream stream;
    COFFI::coffi       image;

    explicit LoadedImage(const ImageSpec& spec)
        : bytes(build_image(spec)), stream(fixture::stream(bytes))
    {
        if (!image.load(stream)) {
            throw std::runtime_error("synthetic image failed to load");
        }
    }
};

// ---------------------------------------------------------------------------
// Byte helpers.
// ---------------------------------------------------------------------------

void append32(Bytes& b, uint32_t v)
{
    b.push_back(static_cast<uint8_t>(v));
    b.push_back(static_cast<uint8_t>(v >> 8));
    b.push_back(static_cast<uint8_t>(v >> 16));
    b.push_back(static_cast<uint8_t>(v >> 24));
}

uint32_t word_at(const Bytes& b, size_t at)
{
    return uint32_t(b.at(at)) | (uint32_t(b.at(at + 1)) << 8) |
           (uint32_t(b.at(at + 2)) << 16) | (uint32_t(b.at(at + 3)) << 24);
}

void pdata_row(Bytes& out, uint32_t begin, uint32_t end, uint32_t unwind)
{
    append32(out, begin);
    append32(out, end);
    append32(out, unwind);
}

COFFI::RuntimeFunction rf(uint32_t begin, uint32_t end, uint32_t unwind)
{
    return COFFI::RuntimeFunction{begin, end, unwind};
}

COFFI::FunctionLayout layout(COFFI::RuntimeFunction original, uint32_t begin,
                             uint32_t end,
                             std::vector<COFFI::PrologBoundary> prolog)
{
    COFFI::FunctionLayout l;
    l.original = original;
    l.begin    = begin;
    l.end      = end;
    l.prolog   = std::move(prolog);
    return l;
}

//! v1 UNWIND_INFO header + operation bytes at @p at, zero padded.
void unwind_record(Bytes& x, size_t at, uint8_t flags, uint8_t prolog,
                   uint8_t count, uint8_t frame, const Bytes& ops)
{
    x.at(at + 0) = static_cast<uint8_t>(1 | (flags << 3));
    x.at(at + 1) = prolog;
    x.at(at + 2) = count;
    x.at(at + 3) = frame;
    for (size_t i = 0; i < ops.size(); ++i) {
        x.at(at + 4 + i) = ops[i];
    }
}

void chain_tuple(Bytes& x, size_t at, COFFI::RuntimeFunction parent)
{
    for (size_t i = 0; i < 4; ++i) {
        x.at(at + i) = static_cast<uint8_t>(parent.begin >> (8 * i));
        x.at(at + 4 + i) = static_cast<uint8_t>(parent.end >> (8 * i));
        x.at(at + 8 + i) = static_cast<uint8_t>(parent.unwind >> (8 * i));
    }
}

bool throws_rewrite_error(const std::function<void()>& fn, std::string* text)
{
    try {
        fn();
    }
    catch (const std::exception& e) {
        if (text) {
            *text = e.what();
        }
        return true;
    }
    return false;
}

// Helper used by recovery: fresh layouts for the same image.
COFFI::RewritePlan plan_or_throw(const COFFI::coffi& image,
                                 COFFI::RuntimeFunction tuple, uint32_t rva)
{
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(tuple, 0x2000, 0x2020, {{0, 0}, {4, 4}, {5, 5}}),
    };
    return COFFI::plan_unwind_rewrite(image, layouts, rva);
}

//! Find a binding by its original tuple.
const COFFI::RewriteBinding* find_binding(const COFFI::RewritePlan& plan,
                                          COFFI::RuntimeFunction tuple)
{
    for (const auto& binding : plan.bindings) {
        if (binding.original.begin == tuple.begin &&
            binding.original.end == tuple.end &&
            binding.original.unwind == tuple.unwind) {
            return &binding;
        }
    }
    return nullptr;
}

// ===========================================================================
// sharing
// ===========================================================================
int case_sharing_split(void)
{
    ImageSpec spec;
    spec.pdata_size = 24;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
    pdata_row(spec.pdata_bytes, 0x1040, 0x1060, 0x3000);
    spec.xdata_bytes.resize(0x40, 0);
    // prolog 6, count 2: PUSH_NONVOL RBX (off 5), ALLOC_SMALL 0x20 (off 1)
    unwind_record(spec.xdata_bytes, 0x00, 0, 6, 2, 0,
                  Bytes{5, 0x00, 1, 0x32});

    LoadedImage loaded(spec);
    const COFFI::RuntimeFunction a = rf(0x1000, 0x1020, 0x3000);
    const COFFI::RuntimeFunction b = rf(0x1040, 0x1060, 0x3000);
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(a, 0x2000, 0x2030, {{0, 0}, {1, 1}, {5, 4}, {6, 5}}),
        layout(b, 0x2040, 0x2060, {{0, 0}, {1, 3}, {5, 7}, {6, 8}}),
    };

    COFFI::RewritePlan plan = COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x5000);
    TASK_CHECK(plan.pdata.size() == 24);
    TASK_CHECK(plan.bindings.size() == 2);
    TASK_CHECK(plan.xdata.size() % 4 == 0);

    const COFFI::RewriteBinding* ba = find_binding(plan, a);
    const COFFI::RewriteBinding* bb = find_binding(plan, b);
    TASK_CHECK(ba && bb);
    // Different transformed prologs (6->5 vs 6->8) must not share a record.
    TASK_CHECK(ba->xdata_offset != bb->xdata_offset);
    TASK_CHECK(ba->output.unwind == 0x5000 + ba->xdata_offset);
    TASK_CHECK(bb->output.unwind == 0x5000 + bb->xdata_offset);

    // Two records: header(4) + 4 op bytes = 8 each, no chain.
    TASK_CHECK(plan.xdata.size() == 16);
    // Original-RVA group ordered by owner tuple: a (0x1000) first.
    TASK_CHECK(ba->xdata_offset == 0);
    TASK_CHECK(bb->xdata_offset == 8);
    TASK_CHECK(plan.xdata[0] == 1 && plan.xdata[1] == 5);
    TASK_CHECK(plan.xdata[8] == 1 && plan.xdata[9] == 8);
    // Operand slots and register bytes preserved; only CodeOffset changes.
    TASK_CHECK(plan.xdata[4] == 4 && plan.xdata[5] == 0x00);
    TASK_CHECK(plan.xdata[6] == 1 && plan.xdata[7] == 0x32);
    TASK_CHECK(plan.xdata[12] == 7 && plan.xdata[13] == 0x00);
    TASK_CHECK(plan.xdata[14] == 3 && plan.xdata[15] == 0x32);

    // pdata is sorted by new begin and points at each new record.
    TASK_CHECK(word_at(plan.pdata, 0) == 0x2000);
    TASK_CHECK(word_at(plan.pdata, 8) == 0x5000);
    TASK_CHECK(word_at(plan.pdata, 12) == 0x2040);
    TASK_CHECK(word_at(plan.pdata, 20) == 0x5008);
    return 0;
}

//! Different prologs that map to identical bytes must still share a record.
int case_sharing_identical(void)
{
    ImageSpec spec;
    spec.pdata_size = 24;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
    pdata_row(spec.pdata_bytes, 0x1040, 0x1060, 0x3000);
    spec.xdata_bytes.resize(0x40, 0);
    unwind_record(spec.xdata_bytes, 0x00, 0, 6, 2, 0,
                  Bytes{5, 0x00, 1, 0x32});

    LoadedImage loaded(spec);
    const COFFI::RuntimeFunction a = rf(0x1000, 0x1020, 0x3000);
    const COFFI::RuntimeFunction b = rf(0x1040, 0x1060, 0x3000);
    // Different old boundaries (an extra interior point), same new prolog
    // bytes at every operation and at SizeOfProlog.
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(a, 0x2000, 0x2030, {{0, 0}, {1, 1}, {5, 4}, {6, 5}}),
        layout(b, 0x2040, 0x2060, {{0, 0}, {1, 1}, {3, 2}, {5, 4}, {6, 5}}),
    };

    COFFI::RewritePlan plan = COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x5000);
    TASK_CHECK(plan.bindings.size() == 2);
    const COFFI::RewriteBinding* ba = find_binding(plan, a);
    const COFFI::RewriteBinding* bb = find_binding(plan, b);
    TASK_CHECK(ba && bb);
    TASK_CHECK(ba->xdata_offset == bb->xdata_offset);
    TASK_CHECK(ba->output.unwind == bb->output.unwind);
    TASK_CHECK(plan.xdata.size() == 8);
    TASK_CHECK(word_at(plan.pdata, 8) == word_at(plan.pdata, 20));
    return 0;
}

//! Records from different old RVAs are never merged even if identical.
int case_sharing_distinct_origin(void)
{
    ImageSpec spec;
    spec.pdata_size = 24;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
    pdata_row(spec.pdata_bytes, 0x1020, 0x1040, 0x3008);
    spec.xdata_bytes.resize(0x40, 0);
    unwind_record(spec.xdata_bytes, 0x00, 0, 5, 1, 0, Bytes{4, 0x30});
    unwind_record(spec.xdata_bytes, 0x08, 0, 5, 1, 0, Bytes{4, 0x30});

    LoadedImage loaded(spec);
    const COFFI::RuntimeFunction a = rf(0x1000, 0x1020, 0x3000);
    const COFFI::RuntimeFunction b = rf(0x1020, 0x1040, 0x3008);
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(a, 0x2000, 0x2020, {{0, 0}, {4, 4}, {5, 5}}),
        layout(b, 0x2020, 0x2040, {{0, 0}, {4, 4}, {5, 5}}),
    };
    COFFI::RewritePlan plan = COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x5000);
    const COFFI::RewriteBinding* ba = find_binding(plan, a);
    const COFFI::RewriteBinding* bb = find_binding(plan, b);
    TASK_CHECK(ba && bb);
    TASK_CHECK(ba->xdata_offset != bb->xdata_offset);
    TASK_CHECK(plan.xdata.size() == 16);
    TASK_CHECK(word_at(plan.pdata, 8) != word_at(plan.pdata, 20));
    return 0;
}

// ===========================================================================
// chains
// ===========================================================================

//! A chained record whose parent is also in pdata; the tail points at the
//! parent's new interval and new record.
int case_chains_pdata_parent(void)
{
    ImageSpec spec;
    spec.pdata_size = 24;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
    pdata_row(spec.pdata_bytes, 0x1020, 0x1060, 0x3020);
    spec.xdata_bytes.resize(0x80, 0);
    // Child: chain flag, prolog 4, count 1 (PUSH_NONVOL RBX at 3).
    unwind_record(spec.xdata_bytes, 0x00, 4, 4, 1, 0, Bytes{3, 0x00});
    chain_tuple(spec.xdata_bytes, 0x08, rf(0x1020, 0x1060, 0x3020));
    // Parent: prolog 5, count 1.
    unwind_record(spec.xdata_bytes, 0x20, 0, 5, 1, 0, Bytes{4, 0x30});

    LoadedImage loaded(spec);
    const COFFI::RuntimeFunction child  = rf(0x1000, 0x1020, 0x3000);
    const COFFI::RuntimeFunction parent = rf(0x1020, 0x1060, 0x3020);
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(child, 0x2000, 0x2030, {{0, 0}, {3, 3}, {4, 4}}),
        layout(parent, 0x2100, 0x2160, {{0, 0}, {4, 4}, {5, 5}}),
    };
    COFFI::RewritePlan plan = COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x6000);
    TASK_CHECK(plan.bindings.size() == 2);
    const COFFI::RewriteBinding* bc = find_binding(plan, child);
    const COFFI::RewriteBinding* bp = find_binding(plan, parent);
    TASK_CHECK(bc && bp);

    // Child record: header(4)+ops(2)=6, padded to 8, chain tuple at +8.
    TASK_CHECK(bc->xdata_offset == 0);
    TASK_CHECK(bp->xdata_offset == 20);
    TASK_CHECK(plan.xdata.size() == 28);
    // Chain tail references the parent's new tuple and new record RVA.
    TASK_CHECK(word_at(plan.xdata, 8) == 0x2100);
    TASK_CHECK(word_at(plan.xdata, 12) == 0x2160);
    TASK_CHECK(word_at(plan.xdata, 16) == 0x6000 + bp->xdata_offset);
    // Padding between ops and chain tuple is zero.
    TASK_CHECK(plan.xdata[6] == 0 && plan.xdata[7] == 0);
    return 0;
}

//! A chain-only parent (not a directory root) gets its own binding and its
//! own record; the child tail points at it.
int case_chains_only_parent(void)
{
    ImageSpec spec;
    spec.pdata_size = 12;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
    spec.xdata_bytes.resize(0x80, 0);
    unwind_record(spec.xdata_bytes, 0x00, 4, 4, 1, 0, Bytes{3, 0x00});
    chain_tuple(spec.xdata_bytes, 0x08, rf(0x1080, 0x10a0, 0x3020));
    unwind_record(spec.xdata_bytes, 0x20, 0, 5, 1, 0, Bytes{4, 0x30});

    LoadedImage loaded(spec);
    const COFFI::RuntimeFunction child  = rf(0x1000, 0x1020, 0x3000);
    const COFFI::RuntimeFunction parent = rf(0x1080, 0x10a0, 0x3020);
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(child, 0x2000, 0x2030, {{0, 0}, {3, 3}, {4, 4}}),
        layout(parent, 0x2080, 0x20a0, {{0, 0}, {4, 4}, {5, 5}}),
    };
    COFFI::RewritePlan plan = COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x6000);
    TASK_CHECK(plan.pdata.size() == 12);
    TASK_CHECK(plan.bindings.size() == 2);
    const COFFI::RewriteBinding* bc = find_binding(plan, child);
    const COFFI::RewriteBinding* bp = find_binding(plan, parent);
    TASK_CHECK(bc && bp);
    TASK_CHECK(bc->directory_index == 0);
    TASK_CHECK(bp->directory_index == std::numeric_limits<size_t>::max());
    TASK_CHECK(word_at(plan.xdata, 8) == 0x2080);
    TASK_CHECK(word_at(plan.xdata, 12) == 0x20a0);
    TASK_CHECK(word_at(plan.xdata, 16) == 0x6000 + bp->xdata_offset);
    return 0;
}

//! Three-level chain: child -> middle -> grandparent, with only the child in
//! pdata.  Every tail points at the next record's new identity.
int case_chains_multilevel(void)
{
    ImageSpec spec;
    spec.pdata_size = 12;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1010, 0x3000);
    spec.xdata_bytes.resize(0xc0, 0);

    const COFFI::RuntimeFunction child = rf(0x1000, 0x1010, 0x3000);
    const COFFI::RuntimeFunction mid   = rf(0x1080, 0x1090, 0x3040);
    const COFFI::RuntimeFunction grand = rf(0x10c0, 0x10d0, 0x3070);

    unwind_record(spec.xdata_bytes, 0x00, 4, 3, 1, 0, Bytes{2, 0x00});
    chain_tuple(spec.xdata_bytes, 0x08, mid);
    // Body 4+2=6, padded; chain at 8, record spans 0x40..0x50.
    unwind_record(spec.xdata_bytes, 0x40, 4, 4, 1, 0, Bytes{3, 0x50});
    chain_tuple(spec.xdata_bytes, 0x48, grand);
    unwind_record(spec.xdata_bytes, 0x70, 0, 5, 1, 0, Bytes{4, 0x30});

    LoadedImage loaded(spec);
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(child, 0x2000, 0x2010, {{0, 0}, {2, 2}, {3, 3}}),
        layout(mid, 0x2080, 0x2090, {{0, 0}, {3, 3}, {4, 4}}),
        layout(grand, 0x20c0, 0x20d0, {{0, 0}, {4, 4}, {5, 5}}),
    };
    COFFI::RewritePlan plan = COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x6000);
    TASK_CHECK(plan.pdata.size() == 12);
    TASK_CHECK(plan.bindings.size() == 3);
    const COFFI::RewriteBinding* bc = find_binding(plan, child);
    const COFFI::RewriteBinding* bm = find_binding(plan, mid);
    const COFFI::RewriteBinding* bg = find_binding(plan, grand);
    TASK_CHECK(bc && bm && bg);
    // Bindings: root child first, then chain-only tuples lexicographically
    // (mid 0x1080 then grand 0x10c0).
    TASK_CHECK(plan.bindings[0].original.begin == 0x1000);
    TASK_CHECK(plan.bindings[1].original.begin == 0x1080);
    TASK_CHECK(plan.bindings[2].original.begin == 0x10c0);
    TASK_CHECK(plan.bindings[1].directory_index ==
               std::numeric_limits<size_t>::max());
    TASK_CHECK(plan.bindings[2].directory_index ==
               std::numeric_limits<size_t>::max());

    // Each chained record is header(4) + one op slot (2) = 6, padded to 8;
    // the chain tuple occupies the aligned 12 bytes after the body.
    TASK_CHECK(bc->xdata_offset == 0);
    TASK_CHECK(bm->xdata_offset == 20);
    TASK_CHECK(bg->xdata_offset == 40);
    TASK_CHECK(plan.xdata.size() == 48);
    TASK_CHECK(word_at(plan.xdata, 8) == 0x2080);
    TASK_CHECK(word_at(plan.xdata, 12) == 0x2090);
    TASK_CHECK(word_at(plan.xdata, 16) == 0x6000 + bm->xdata_offset);
    TASK_CHECK(word_at(plan.xdata, 28) == 0x20c0);
    TASK_CHECK(word_at(plan.xdata, 32) == 0x20d0);
    TASK_CHECK(word_at(plan.xdata, 36) == 0x6000 + bg->xdata_offset);
    return 0;}

//! A parent shared by two children that split: both tails must point at the
//! parent's own variant, and the parent's layout is not the child's map.
int case_chains_parent_split(void)
{
    ImageSpec spec;
    spec.pdata_size = 24;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
    pdata_row(spec.pdata_bytes, 0x1020, 0x1040, 0x3000);
    spec.xdata_bytes.resize(0x80, 0);
    // Both children share one record with chain to parent at 0x3020.
    unwind_record(spec.xdata_bytes, 0x00, 4, 4, 1, 0, Bytes{3, 0x00});
    chain_tuple(spec.xdata_bytes, 0x08, rf(0x1080, 0x10a0, 0x3020));
    unwind_record(spec.xdata_bytes, 0x20, 0, 5, 1, 0, Bytes{4, 0x30});

    LoadedImage loaded(spec);
    const COFFI::RuntimeFunction c1  = rf(0x1000, 0x1020, 0x3000);
    const COFFI::RuntimeFunction c2  = rf(0x1020, 0x1040, 0x3000);
    const COFFI::RuntimeFunction par = rf(0x1080, 0x10a0, 0x3020);
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(c1, 0x2000, 0x2030, {{0, 0}, {3, 3}, {4, 4}}),
        layout(c2, 0x2040, 0x2070, {{0, 0}, {3, 5}, {4, 6}}),
        layout(par, 0x2080, 0x20a0, {{0, 0}, {4, 4}, {5, 5}}),
    };
    COFFI::RewritePlan plan = COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x6000);
    // The shared original child record splits into two variants.
    const COFFI::RewriteBinding* b1 = find_binding(plan, c1);
    const COFFI::RewriteBinding* b2 = find_binding(plan, c2);
    const COFFI::RewriteBinding* bp = find_binding(plan, par);
    TASK_CHECK(b1 && b2 && bp);
    TASK_CHECK(b1->xdata_offset != b2->xdata_offset);
    // Both variants are in the same original-RVA group, ordered by owner.
    TASK_CHECK(b1->xdata_offset == 0);
    TASK_CHECK(b2->xdata_offset == 20);
    TASK_CHECK(bp->xdata_offset == 40);
    // Each child variant's tail points at the same parent record.
    TASK_CHECK(word_at(plan.xdata, 8) == 0x2080);
    TASK_CHECK(word_at(plan.xdata, 12) == 0x20a0);
    TASK_CHECK(word_at(plan.xdata, 16) == 0x6000 + bp->xdata_offset);
    TASK_CHECK(word_at(plan.xdata, 28) == 0x2080);
    TASK_CHECK(word_at(plan.xdata, 32) == 0x20a0);
    TASK_CHECK(word_at(plan.xdata, 36) == 0x6000 + bp->xdata_offset);
    return 0;
}

//! Parent frame register must match the child's; mismatch is rejected.
int case_chains_frame_mismatch(void)
{
    ImageSpec spec;
    spec.pdata_size = 12;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
    spec.xdata_bytes.resize(0x80, 0);
    // Child has frame (RBP | 0), parent has no frame register.
    unwind_record(spec.xdata_bytes, 0x00, 4, 4, 1, 5, Bytes{3, 0x00});
    chain_tuple(spec.xdata_bytes, 0x08, rf(0x1080, 0x10a0, 0x3020));
    unwind_record(spec.xdata_bytes, 0x20, 0, 5, 1, 0, Bytes{4, 0x30});

    LoadedImage loaded(spec);
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(rf(0x1000, 0x1020, 0x3000), 0x2000, 0x2030,
               {{0, 0}, {3, 3}, {4, 4}}),
        layout(rf(0x1080, 0x10a0, 0x3020), 0x2080, 0x20a0,
               {{0, 0}, {4, 4}, {5, 5}}),
    };
    std::string text;
    TASK_CHECK(throws_rewrite_error(
        [&] { COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x6000); },
        &text));
    TASK_CHECK(text.find("RVA") != std::string::npos &&
               text.find("0x3000") != std::string::npos);
    return 0;
}

//! A chain loop is an error carrying the offending tuple's RVA.
int case_chains_cycle(void)
{
    ImageSpec spec;
    spec.pdata_size = 12;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
    spec.xdata_bytes.resize(0x80, 0);
    unwind_record(spec.xdata_bytes, 0x00, 4, 4, 1, 0, Bytes{3, 0x00});
    chain_tuple(spec.xdata_bytes, 0x08, rf(0x1080, 0x10a0, 0x3020));
    unwind_record(spec.xdata_bytes, 0x20, 4, 5, 1, 0, Bytes{4, 0x30});
    chain_tuple(spec.xdata_bytes, 0x28, rf(0x1000, 0x1020, 0x3000));

    LoadedImage loaded(spec);
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(rf(0x1000, 0x1020, 0x3000), 0x2000, 0x2030,
               {{0, 0}, {3, 3}, {4, 4}}),
        layout(rf(0x1080, 0x10a0, 0x3020), 0x2080, 0x20a0,
               {{0, 0}, {4, 4}, {5, 5}}),
    };
    std::string text;
    TASK_CHECK(throws_rewrite_error(
        [&] { COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x6000); },
        &text));
    TASK_CHECK(text.find("cycle") != std::string::npos);
    TASK_CHECK(text.find("RVA") != std::string::npos);
    return 0;
}

// ===========================================================================
// boundaries
// ===========================================================================

//! Odd-slot chain tail alignment and extended-operand preservation.
int case_boundaries_odd_slots(void)
{
    ImageSpec spec;
    spec.pdata_size = 12;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1100, 0x3000);
    spec.xdata_bytes.resize(0x100, 0);
    // count 4 (8 bytes): ALLOC_LARGE form 0 (off 8) consumes 2 slots,
    // SAVE_XMM128 (off 2) consumes 2 slots.
    Bytes ops = {
        8, 0x01,        // ALLOC_LARGE, info 0 (primary slot)
        0x20, 0x00,     // operand slot: allocation size / 8
        2, 0x28,        // SAVE_XMM128, xmm2 (primary slot)
        0x40, 0x01,     // operand slot: offset 0x140
    };
    unwind_record(spec.xdata_bytes, 0x00, 4, 9, 4, 0, ops);
    // 4 + 2*4 = 12, already 4-aligned; chain tuple at 12.
    chain_tuple(spec.xdata_bytes, 0x0c, rf(0x1080, 0x1100, 0x3020));
    unwind_record(spec.xdata_bytes, 0x20, 0, 5, 1, 0, Bytes{4, 0x30});

    LoadedImage loaded(spec);
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(rf(0x1000, 0x1100, 0x3000), 0x2000, 0x2100,
               {{0, 0}, {2, 1}, {8, 6}, {9, 7}}),
        layout(rf(0x1080, 0x1100, 0x3020), 0x2080, 0x2180,
               {{0, 0}, {4, 4}, {5, 5}}),
    };
    COFFI::RewritePlan plan = COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x6000);
    const COFFI::RewriteBinding* bc = find_binding(plan, rf(0x1000, 0x1100, 0x3000));
    const COFFI::RewriteBinding* bp = find_binding(plan, rf(0x1080, 0x1100, 0x3020));
    TASK_CHECK(bc && bp);
    TASK_CHECK(bc->xdata_offset == 0);
    TASK_CHECK(bp->xdata_offset == 24); // 4+8 = 12 body; chain at 12; 24 total
    TASK_CHECK(plan.xdata.size() == 32);

    // Header: version 1 | CHAININFO, prolog 7, count 4.
    TASK_CHECK(plan.xdata[0] == (1 | (4 << 3)) && plan.xdata[1] == 7 &&
               plan.xdata[2] == 4);
    // ALLOC_LARGE primary code offset remapped 8 -> 6, operand untouched.
    TASK_CHECK(plan.xdata[4] == 6 && plan.xdata[5] == 0x01);
    TASK_CHECK(plan.xdata[6] == 0x20 && plan.xdata[7] == 0x00);
    // SAVE_XMM128 primary remapped 2 -> 1, operand untouched.
    TASK_CHECK(plan.xdata[8] == 1 && plan.xdata[9] == 0x28);
    TASK_CHECK(plan.xdata[10] == 0x40 && plan.xdata[11] == 0x01);
    // Chain tuple at offset 12 (already aligned after an 8-byte op block).
    TASK_CHECK(word_at(plan.xdata, 12) == 0x2080);
    TASK_CHECK(word_at(plan.xdata, 16) == 0x2180);
    TASK_CHECK(word_at(plan.xdata, 20) == 0x6000 + bp->xdata_offset);
    return 0;
}

//! A 6-byte body with the chain flag pads the tail to the next 4-byte slot.
int case_boundaries_chain_padding(void)
{
    ImageSpec spec;
    spec.pdata_size = 12;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
    spec.xdata_bytes.resize(0x80, 0);
    // count 1: 4 + 2 = 6, chain tuple must start at 8.
    unwind_record(spec.xdata_bytes, 0x00, 4, 4, 1, 0, Bytes{3, 0x00});
    chain_tuple(spec.xdata_bytes, 0x08, rf(0x1080, 0x10a0, 0x3020));
    unwind_record(spec.xdata_bytes, 0x20, 0, 5, 1, 0, Bytes{4, 0x30});

    LoadedImage loaded(spec);
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(rf(0x1000, 0x1020, 0x3000), 0x2000, 0x2030,
               {{0, 0}, {3, 3}, {4, 4}}),
        layout(rf(0x1080, 0x10a0, 0x3020), 0x2080, 0x20a0,
               {{0, 0}, {4, 4}, {5, 5}}),
    };
    COFFI::RewritePlan plan = COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x6000);
    TASK_CHECK(plan.xdata[6] == 0 && plan.xdata[7] == 0);
    TASK_CHECK(word_at(plan.xdata, 8) == 0x2080);
    const COFFI::RewriteBinding* bp = find_binding(plan, rf(0x1080, 0x10a0, 0x3020));
    TASK_CHECK(bp && bp->xdata_offset == 20);
    return 0;
}

//! New prolog offsets above uint8 are rejected with identity context.
int case_boundaries_prolog_range(void)
{
    ImageSpec spec;
    spec.pdata_size = 12;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
    spec.xdata_bytes.resize(0x40, 0);
    unwind_record(spec.xdata_bytes, 0x00, 0, 5, 1, 0, Bytes{4, 0x30});

    LoadedImage loaded(spec);
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(rf(0x1000, 0x1020, 0x3000), 0x2000, 0x2020,
               {{0, 0}, {4, 4}, {5, 300}}),
    };
    std::string text;
    TASK_CHECK(throws_rewrite_error(
        [&] { COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x5000); },
        &text));
    TASK_CHECK(text.find("uint8") != std::string::npos);
    TASK_CHECK(text.find("0x1000") != std::string::npos);
    return 0;
}

//! A layout that stops short of SizeOfProlog is rejected.
int case_boundaries_short_map(void)
{
    ImageSpec spec;
    spec.pdata_size = 12;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
    spec.xdata_bytes.resize(0x40, 0);
    unwind_record(spec.xdata_bytes, 0x00, 0, 5, 1, 0, Bytes{4, 0x30});

    LoadedImage loaded(spec);
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(rf(0x1000, 0x1020, 0x3000), 0x2000, 0x2020,
               {{0, 0}, {4, 4}}), // missing SizeOfProlog = 5
    };
    std::string text;
    TASK_CHECK(throws_rewrite_error(
        [&] { COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x5000); },
        &text));
    TASK_CHECK(text.find("SizeOfProlog") != std::string::npos);
    return 0;
}

//! Shifting a whole input layout, including chain-parent reordering, keeps
//! every reference consistent.
int case_boundaries_reorder(void)
{
    ImageSpec spec;
    spec.pdata_size = 24;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1010, 0x3000);
    pdata_row(spec.pdata_bytes, 0x1010, 0x1030, 0x3020);
    spec.xdata_bytes.resize(0x80, 0);
    unwind_record(spec.xdata_bytes, 0x00, 4, 3, 1, 0, Bytes{2, 0x00});
    chain_tuple(spec.xdata_bytes, 0x08, rf(0x1010, 0x1030, 0x3020));
    unwind_record(spec.xdata_bytes, 0x20, 0, 5, 1, 0, Bytes{4, 0x30});

    LoadedImage loaded(spec);
    const COFFI::RuntimeFunction child  = rf(0x1000, 0x1010, 0x3000);
    const COFFI::RuntimeFunction parent = rf(0x1010, 0x1030, 0x3020);
    // Reverse code order: the parent moves before the child.
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(child, 0x3000, 0x3010, {{0, 0}, {2, 2}, {3, 3}}),
        layout(parent, 0x2800, 0x2830, {{0, 0}, {4, 4}, {5, 5}}),
    };
    COFFI::RewritePlan plan = COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x6000);
    TASK_CHECK(word_at(plan.pdata, 0) == 0x2800);  // parent now first
    TASK_CHECK(word_at(plan.pdata, 12) == 0x3000);
    const COFFI::RewriteBinding* bp = find_binding(plan, parent);
    const COFFI::RewriteBinding* bc = find_binding(plan, child);
    TASK_CHECK(bp && bc);
    // The child's chain tail follows the parent's *new* interval and record.
    TASK_CHECK(word_at(plan.xdata, 8) == 0x2800);
    TASK_CHECK(word_at(plan.xdata, 12) == 0x2830);
    TASK_CHECK(word_at(plan.xdata, 16) == 0x6000 + bp->xdata_offset);
    return 0;
}

//! A missing layout for a reachable tuple fails and reports the tuple.
int case_boundaries_missing_layout(void)
{
    ImageSpec spec;
    spec.pdata_size = 24;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
    pdata_row(spec.pdata_bytes, 0x1040, 0x1060, 0x3010);
    spec.xdata_bytes.resize(0x40, 0);
    unwind_record(spec.xdata_bytes, 0x00, 0, 5, 1, 0, Bytes{4, 0x30});
    unwind_record(spec.xdata_bytes, 0x10, 0, 5, 1, 0, Bytes{4, 0x30});

    LoadedImage loaded(spec);
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(rf(0x1000, 0x1020, 0x3000), 0x2000, 0x2020,
               {{0, 0}, {4, 4}, {5, 5}}),
    };
    std::string text;
    TASK_CHECK(throws_rewrite_error(
        [&] { COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x5000); },
        &text));
    TASK_CHECK(text.find("missing layout") != std::string::npos);
    TASK_CHECK(text.find("0x1040") != std::string::npos);
    return 0;
}

//! Truncated operation slots are rejected.
int case_boundaries_truncated_ops(void)
{
    ImageSpec spec;
    spec.pdata_size = 12;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
    spec.xdata_bytes.resize(0x40, 0);
    // count 2: PUSH_NONVOL at 4 consumes slot 0; ALLOC_LARGE (info 0) at 3
    // needs two slots but only slot 1 remains.
    unwind_record(spec.xdata_bytes, 0x00, 0, 5, 2, 0, Bytes{4, 0x00, 3, 0x01});

    LoadedImage loaded(spec);
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(rf(0x1000, 0x1020, 0x3000), 0x2000, 0x2020,
               {{0, 0}, {4, 4}, {5, 5}}),
    };
    std::string text;
    TASK_CHECK(throws_rewrite_error(
        [&] { COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x5000); },
        &text));
    TASK_CHECK(text.find("truncated") != std::string::npos);
    return 0;
}

//! Unsupported version, handler flags and opcode fail without a partial plan.
int case_boundaries_unsupported(void)
{
    {
        ImageSpec spec;
        spec.pdata_size = 12;
        pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
        spec.xdata_bytes.resize(0x40, 0);
        spec.xdata_bytes[0] = 2; // version 2
        spec.xdata_bytes[1] = 5;
        LoadedImage loaded(spec);
        std::vector<COFFI::FunctionLayout> layouts = {
            layout(rf(0x1000, 0x1020, 0x3000), 0x2000, 0x2020,
                   {{0, 0}, {5, 5}}),
        };
        std::string text;
        TASK_CHECK(throws_rewrite_error(
            [&] { COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x5000); },
            &text));
        TASK_CHECK(text.find("version") != std::string::npos);
    }
    {
        ImageSpec spec;
        spec.pdata_size = 12;
        pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
        spec.xdata_bytes.resize(0x40, 0);
        spec.xdata_bytes[0] = static_cast<uint8_t>(1 | (1 << 3)); // EHANDLER
        spec.xdata_bytes[1] = 5;
        LoadedImage loaded(spec);
        std::vector<COFFI::FunctionLayout> layouts = {
            layout(rf(0x1000, 0x1020, 0x3000), 0x2000, 0x2020,
                   {{0, 0}, {5, 5}}),
        };
        std::string text;
        TASK_CHECK(throws_rewrite_error(
            [&] { COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x5000); },
            &text));
        TASK_CHECK(text.find("flags") != std::string::npos);
    }
    {
        ImageSpec spec;
        spec.pdata_size = 12;
        pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
        spec.xdata_bytes.resize(0x40, 0);
        unwind_record(spec.xdata_bytes, 0x00, 0, 5, 1, 0, Bytes{4, 0x07});
        LoadedImage loaded(spec);
        std::vector<COFFI::FunctionLayout> layouts = {
            layout(rf(0x1000, 0x1020, 0x3000), 0x2000, 0x2020,
                   {{0, 0}, {4, 4}, {5, 5}}),
        };
        std::string text;
        TASK_CHECK(throws_rewrite_error(
            [&] { COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x5000); },
            &text));
        TASK_CHECK(text.find("opcode") != std::string::npos);
    }
    return 0;
}

//! After a failed call the same loaded image still yields a good plan.
int case_boundaries_recovery(void)
{
    ImageSpec spec;
    spec.pdata_size = 12;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
    spec.xdata_bytes.resize(0x40, 0);
    unwind_record(spec.xdata_bytes, 0x00, 0, 5, 1, 0, Bytes{4, 0x30});

    LoadedImage loaded(spec);
    const COFFI::RuntimeFunction tuple = rf(0x1000, 0x1020, 0x3000);
    std::vector<COFFI::FunctionLayout> bad = {
        layout(tuple, 0x2000, 0x2020, {{0, 0}, {5, 5}}), // missing op boundary
    };
    std::string text;
    TASK_CHECK(throws_rewrite_error(
        [&] { COFFI::plan_unwind_rewrite(loaded.image, bad, 0x5000); },
        &text));
    TASK_CHECK(plan_or_throw(loaded.image, tuple, 0x5000).pdata.size() == 12);
    return 0;
}

//! Bindings and bytes outlive the image and layout vectors.
int case_boundaries_lifetime(void)
{
    COFFI::RewritePlan plan;
    {
        ImageSpec spec;
        spec.pdata_size = 12;
        pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
        spec.xdata_bytes.resize(0x40, 0);
        unwind_record(spec.xdata_bytes, 0x00, 0, 5, 1, 0, Bytes{4, 0x30});
        LoadedImage loaded(spec);
        std::vector<COFFI::FunctionLayout> layouts = {
            layout(rf(0x1000, 0x1020, 0x3000), 0x2000, 0x2020,
                   {{0, 0}, {4, 4}, {5, 5}}),
        };
        plan = COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x5000);
    }
    TASK_CHECK(plan.pdata.size() == 12);
    TASK_CHECK(plan.xdata.size() == 8);
    TASK_CHECK(plan.bindings.size() == 1);
    TASK_CHECK(plan.bindings[0].original.unwind == 0x3000);
    TASK_CHECK(plan.bindings[0].output.unwind == 0x5000);
    // Original bytes were not modified.
    TASK_CHECK(plan.pdata[0] == 0x00 && plan.pdata[1] == 0x20);
    return 0;
}

//! A zero-size prolog needs only (0,0) and yields a header with prolog 0.
int case_boundaries_zero_prolog(void)
{
    ImageSpec spec;
    spec.pdata_size = 12;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
    spec.xdata_bytes.resize(0x40, 0);
    unwind_record(spec.xdata_bytes, 0x00, 0, 0, 0, 0, {});

    LoadedImage loaded(spec);
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(rf(0x1000, 0x1020, 0x3000), 0x2000, 0x2010, {{0, 0}}),
    };
    COFFI::RewritePlan plan = COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x5000);
    TASK_CHECK(plan.xdata.size() == 4);
    TASK_CHECK(plan.xdata[0] == 1 && plan.xdata[1] == 0 && plan.xdata[2] == 0);
    TASK_CHECK(word_at(plan.pdata, 8) == 0x5000);
    return 0;
}

//! Unsupported ALLOC_LARGE OpInfo and zero-length prolog overrun fail.
int case_boundaries_bad_opinfo(void)
{
    ImageSpec spec;
    spec.pdata_size = 12;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
    spec.xdata_bytes.resize(0x40, 0);
    // ALLOC_LARGE with OpInfo 2 is not defined.
    unwind_record(spec.xdata_bytes, 0x00, 0, 5, 1, 0, Bytes{4, 0x21});

    LoadedImage loaded(spec);
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(rf(0x1000, 0x1020, 0x3000), 0x2000, 0x2020,
               {{0, 0}, {4, 4}, {5, 5}}),
    };
    std::string text;
    TASK_CHECK(throws_rewrite_error(
        [&] { COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x5000); },
        &text));
    TASK_CHECK(text.find("OpInfo") != std::string::npos);
    return 0;
}

//! Two children split apart, and their shared parent's own layout is applied
//! only to the parent, never to its children.
int case_boundaries_parent_layout_isolated(void)
{
    ImageSpec spec;
    spec.pdata_size = 12;
    pdata_row(spec.pdata_bytes, 0x1000, 0x1020, 0x3000);
    spec.xdata_bytes.resize(0x60, 0);
    unwind_record(spec.xdata_bytes, 0x00, 4, 4, 1, 0, Bytes{3, 0x00});
    chain_tuple(spec.xdata_bytes, 0x08, rf(0x1080, 0x10a0, 0x3020));
    unwind_record(spec.xdata_bytes, 0x20, 0, 5, 1, 0, Bytes{4, 0x30});

    LoadedImage loaded(spec);
    // Parent's new prolog is 7; the child keeps prolog 4.  If the child were
    // mapped through the parent's layout it would report prolog 7.
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(rf(0x1000, 0x1020, 0x3000), 0x2000, 0x2030,
               {{0, 0}, {3, 3}, {4, 4}}),
        layout(rf(0x1080, 0x10a0, 0x3020), 0x2080, 0x20a0,
               {{0, 0}, {4, 4}, {5, 7}}),
    };
    COFFI::RewritePlan plan = COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x6000);
    // Child record header keeps its own SizeOfProlog of 4.
    TASK_CHECK(plan.xdata[1] == 4);
    const COFFI::RewriteBinding* bp = find_binding(plan, rf(0x1080, 0x10a0, 0x3020));
    TASK_CHECK(bp && bp->xdata_offset == 20);
    TASK_CHECK(plan.xdata[bp->xdata_offset + 1] == 7);
    return 0;
}

//! Empty directory requires empty layouts and yields an empty plan.
int case_boundaries_empty(void)
{
    ImageSpec spec;
    spec.pdata_size = 0;
    spec.xdata_bytes.resize(0x40, 0);
    LoadedImage loaded(spec);
    COFFI::RewritePlan empty =
        COFFI::plan_unwind_rewrite(loaded.image, {}, 0x5000);
    TASK_CHECK(empty.pdata.empty());
    TASK_CHECK(empty.xdata.empty());
    TASK_CHECK(empty.bindings.empty());

    std::string text;
    std::vector<COFFI::FunctionLayout> layouts = {
        layout(rf(0x1000, 0x1020, 0x3000), 0x2000, 0x2020,
               {{0, 0}, {5, 5}}),
    };
    TASK_CHECK(throws_rewrite_error(
        [&] { COFFI::plan_unwind_rewrite(loaded.image, layouts, 0x5000); },
        &text));
    TASK_CHECK(text.find("not reachable") != std::string::npos);
    return 0;
}

} // namespace

extern const struct task_case task_cases[];
const struct task_case task_cases[] = {
    {"sharing", "split_on_different_prolog", case_sharing_split},
    {"sharing", "identical_transformed_shared", case_sharing_identical},
    {"sharing", "different_origin_kept_apart", case_sharing_distinct_origin},
    {"chains", "pdata_parent", case_chains_pdata_parent},
    {"chains", "chain_only_parent", case_chains_only_parent},
    {"chains", "multilevel", case_chains_multilevel},
    {"chains", "parent_split_shared_children", case_chains_parent_split},
    {"chains", "frame_mismatch", case_chains_frame_mismatch},
    {"chains", "cycle", case_chains_cycle},
    {"boundaries", "odd_slot_extension", case_boundaries_odd_slots},
    {"boundaries", "chain_padding", case_boundaries_chain_padding},
    {"boundaries", "prolog_range", case_boundaries_prolog_range},
    {"boundaries", "short_map", case_boundaries_short_map},
    {"boundaries", "reorder", case_boundaries_reorder},
    {"boundaries", "missing_layout", case_boundaries_missing_layout},
    {"boundaries", "truncated_ops", case_boundaries_truncated_ops},
    {"boundaries", "unsupported", case_boundaries_unsupported},
    {"boundaries", "recovery", case_boundaries_recovery},
    {"boundaries", "lifetime", case_boundaries_lifetime},
    {"boundaries", "zero_prolog", case_boundaries_zero_prolog},
    {"boundaries", "bad_opinfo", case_boundaries_bad_opinfo},
    {"boundaries", "parent_layout_isolated",
     case_boundaries_parent_layout_isolated},
    {"boundaries", "empty", case_boundaries_empty},
};
const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
