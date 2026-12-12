#include "clipper2/clipper.h"
#include <array>
#include <cstdint>
#include <ctime>
#include <iomanip>
#include <iostream>

using namespace Clipper2Lib;

static double tree_area(PolyTree64 const& tree) { return tree.Area(); }
static double (*volatile measure_tree)(PolyTree64 const&) = tree_area;

static Path64 parcel(std::int64_t x)
{
    Path64 p;
    for (std::int64_t i = 0; i < 16; ++i) p.emplace_back(x + i, std::int64_t{0});
    for (std::int64_t i = 0; i < 16; ++i) p.emplace_back(x + 16, i);
    for (std::int64_t i = 16; i > 0; --i) p.emplace_back(x + i, std::int64_t{16});
    for (std::int64_t i = 16; i > 0; --i) p.emplace_back(x, i);
    return p;
}

int main()
{
    constexpr std::int64_t integer_origin = std::int64_t{1} << 56;
    Path64 local{{0, 0}, {127, 3}, {27, 51}, {1, 9}};
    auto survey = local;
    for (auto& point : survey) {
        point.x += integer_origin;
        point.y += integer_origin;
    }
    std::cout << std::setprecision(12)
              << "Integer area, local " << Area(local) << ", shifted " << Area(survey) << '\n';

    constexpr double decimal_origin = static_cast<double>(std::int64_t{1} << 48);
    PathD field{{0, 0}, {307.125, .25}, {.25, 2.125}};
    auto moved = field;
    for (auto& point : moved) {
        point.x += decimal_origin;
        point.y += decimal_origin;
    }
    std::cout << "Decimal area, local " << Area(field) << ", shifted " << Area(moved) << '\n';

    PolyTree64 tree;
    for (int i = 0; i < 1450; ++i) tree.AddChild(parcel(i * 32));
    auto start = std::clock();
    double checksum = 0;
    for (int i = 0; i < 1750; ++i) checksum += measure_tree(tree);
    std::cout << "Area panel CPU " << (double)(std::clock() - start) / CLOCKS_PER_SEC
              << " s (checksum " << checksum << ")\n";
}
