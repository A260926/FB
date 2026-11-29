#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>
namespace mapbox {
using SpherePoint=std::array<double,3>;
using SphereRings=std::vector<std::vector<SpherePoint>>;
struct SphereMesh {
 std::vector<SpherePoint> positions;
 std::vector<uint32_t> indices;
 std::vector<std::array<double,2>> corner_uv;
};
void triangulate_spherical(const SphereRings& rings, const SpherePoint& hemisphere,
 double max_gap, std::size_t max_triangles, SphereMesh& out);
}
