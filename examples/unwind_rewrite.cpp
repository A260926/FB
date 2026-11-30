/*
 * Example: plan an unwind-table migration for an AMD64 PE32+ image.
 *
 * The image is a small benign synthetic buffer with two functions that share
 * one UNWIND_INFO record but have different new prolog layouts.  The example
 * prints a one-line summary of the resulting plan.
 */

#include <coffi/coffi.hpp>
#include <coffi/unwind_rewrite.hpp>

#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using Bytes = std::vector<uint8_t>;

void put(Bytes& b, size_t at, uint64_t v, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        b.at(at + i) = static_cast<uint8_t>(v >> (8 * i));
    }
}

Bytes build_image()
{
    Bytes b(0xa00, 0);
    put(b, 0, 0x5a4d, 2);
    put(b, 0x3c, 0x80, 4);
    put(b, 0x80, 0x4550, 4);
    put(b, 0x84, 0x8664, 2);
    put(b, 0x86, 3, 2);
    put(b, 0x94, 240, 2);
    put(b, 0x96, 0x22, 2);
    const size_t o = 0x98;
    put(b, o, 0x20b, 2);
    put(b, o + 16, 0x1000, 4);
    put(b, o + 20, 0x1000, 4);
    put(b, o + 24, 0x140000000ULL, 8);
    put(b, o + 32, 0x1000, 4);
    put(b, o + 36, 0x200, 4);
    put(b, o + 56, 0x4000, 4);
    put(b, o + 60, 0x400, 4);
    put(b, o + 68, 3, 2);
    put(b, o + 108, 16, 4);
    put(b, o + 112 + 3 * 8, 0x2000, 4);
    put(b, o + 116 + 3 * 8, 24, 4);

    const char* names[] = {".text", ".pdata", ".xdata"};
    for (size_t i = 0; i < 3; ++i) {
        const size_t h = 0x188 + 40 * i;
        for (size_t j = 0; names[i][j]; ++j) {
            b[h + j] = static_cast<uint8_t>(names[i][j]);
        }
        put(b, h + 8, 0x200, 4);
        put(b, h + 12, 0x1000 * (i + 1), 4);
        put(b, h + 16, 0x200, 4);
        put(b, h + 20, 0x400 + 0x200 * i, 4);
        put(b, h + 36, i == 0 ? 0x60000020 : 0x40000040, 4);
    }

    // Two pdata rows sharing one UNWIND_INFO at RVA 0x3000.
    put(b, 0x600, 0x1000, 4);
    put(b, 0x604, 0x1020, 4);
    put(b, 0x608, 0x3000, 4);
    put(b, 0x60c, 0x1040, 4);
    put(b, 0x610, 0x1060, 4);
    put(b, 0x614, 0x3000, 4);

    // v1 flags=0, prolog=6, count=2, descending code offsets:
    // PUSH_NONVOL(RBX) at 5, ALLOC_SMALL(32) at 1.
    b[0x800] = 1;
    b[0x801] = 6;
    b[0x802] = 2;
    b[0x804] = 5;
    b[0x805] = 0x00;
    b[0x806] = 1;
    b[0x807] = 0x32;
    return b;
}

} // namespace

int main()
{
    Bytes bytes = build_image();
    std::istringstream input(
        std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()),
        std::ios::binary);
    COFFI::coffi image;
    if (!image.load(input)) {
        std::cerr << "failed to load synthetic image\n";
        return 1;
    }

    // The two logical functions keep the same original tuple but are given
    // different new intervals and prolog layouts.
    std::vector<COFFI::FunctionLayout> layouts = {
        {{0x1000, 0x1020, 0x3000}, 0x2000, 0x2030,
         {{0, 0}, {1, 1}, {5, 4}, {6, 5}}},
        {{0x1040, 0x1060, 0x3000}, 0x2040, 0x2080,
         {{0, 0}, {1, 3}, {5, 7}, {6, 9}}},
    };

    COFFI::RewritePlan plan =
        COFFI::plan_unwind_rewrite(image, layouts, 0x5000);
    std::cout << "UNWIND_EXAMPLE records=" << plan.bindings.size() << "\n";
    return plan.bindings.empty() ? 2 : 0;
}
