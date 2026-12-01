// Example: triangulate a region that spans the date line and emit a textured Wavefront
// OBJ. v = unit-sphere positions, vt = equirectangular (u,v) texture coordinates stored in
// indices' corner order, and f = triangles. The path is supplied as argv[1].
#include <mapbox/spherical.hpp>

#include <cstdio>
#include <stdexcept>
#include <vector>

namespace {
using P = mapbox::SpherePoint;
constexpr double PI = 3.14159265358979323846;

P ll(double lonDeg, double latDeg) {
    double lo = lonDeg * PI / 180.0, la = latDeg * PI / 180.0;
    return {std::cos(la) * std::cos(lo), std::cos(la) * std::sin(lo), std::sin(la)};
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: %s output.obj\n", argv[0]);
        return 2;
    }

    // A belt centred on the antimeridian (longitudes 150E -> 150W), so the mesh must cut
    // the date line and carry shared geometry with split u=0/u=1 texture coordinates.
    mapbox::SphereRings rings;
    rings.push_back({ll(150, -20), ll(-150, -20), ll(-150, 20), ll(150, 20)});

    mapbox::SphereMesh mesh;
    mapbox::triangulate_spherical(rings, {-1.0, 0.0, 0.0}, 0.02, 200000, mesh);

    std::FILE* fp = std::fopen(argv[1], "w");
    if (!fp) {
        std::fprintf(stderr, "cannot open %s for writing\n", argv[1]);
        return 2;
    }

    std::fprintf(fp, "# spherical triangulation example (%zu triangles)\n",
                 mesh.indices.size() / 3);
    for (const P& p : mesh.positions)
        std::fprintf(fp, "v %.10f %.10f %.10f\n", p[0], p[1], p[2]);
    for (const auto& uv : mesh.corner_uv)
        std::fprintf(fp, "vt %.10f %.10f\n", uv[0], uv[1]);

    // OBJ is 1-based; texture index matches the position index (same corner order).
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        unsigned a = mesh.indices[i] + 1, b = mesh.indices[i + 1] + 1,
                 c = mesh.indices[i + 2] + 1;
        std::fprintf(fp, "f %u/%u %u/%u %u/%u\n", a, a, b, b, c, c);
    }
    std::fclose(fp);
    return 0;
}
