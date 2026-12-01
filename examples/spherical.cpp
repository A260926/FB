// Generate a textured OBJ of a spherical region straddling the date line.
// Usage: spherical_example <out.obj>
#include <mapbox/spherical.hpp>

#include <cmath>
#include <cstdio>
#include <fstream>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <out.obj>\n", argv[0]);
        return 1;
    }
    const double deg = 3.14159265358979323846 / 180.0;
    const auto ll = [deg](double lon, double lat) {
        return mapbox::SpherePoint{std::cos(lat * deg) * std::cos(lon * deg),
                                   std::cos(lat * deg) * std::sin(lon * deg), std::sin(lat * deg)};
    };
    // A quad around (-1,0,0): longitudes 165..-165 cross the date line.
    const mapbox::SphereRings rings = {{ll(165, -25), ll(165, 25), ll(-165, 25), ll(-165, -25)}};
    mapbox::SphereMesh mesh;
    try {
        mapbox::triangulate_spherical(rings, {-1, 0, 0}, 0.01, 1000000, mesh);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "triangulation failed: %s\n", e.what());
        return 2;
    }
    std::ofstream o(argv[1]);
    if (!o) {
        std::fprintf(stderr, "cannot open %s\n", argv[1]);
        return 3;
    }
    o << "# triangulate_spherical demo: date-line-crossing region\n";
    for (const auto& p : mesh.positions) o << "v " << p[0] << ' ' << p[1] << ' ' << p[2] << '\n';
    // corner_uv is per corner, so each triangle corner references its own texcoord
    for (const auto& uv : mesh.corner_uv) o << "vt " << uv[0] << ' ' << uv[1] << '\n';
    for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
        o << "f " << mesh.indices[t] + 1 << '/' << t + 1 << ' ' << mesh.indices[t + 1] + 1 << '/' << t + 2 << ' '
          << mesh.indices[t + 2] + 1 << '/' << t + 3 << '\n';
    o.flush();
    if (!o) {
        std::fprintf(stderr, "failed writing %s\n", argv[1]);
        return 4;
    }
    std::printf("wrote %s: vertices=%zu triangles=%zu\n", argv[1], mesh.positions.size(), mesh.indices.size() / 3);
    return 0;
}
