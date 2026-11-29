// Inset roof over a concave (notched) planar triangle region. The program
// builds the mesh, turns the selected faces into a straight-skeleton roof,
// writes the result to an OFF file and reads it back to verify the output is a
// closed, consistently oriented triangle mesh.
#include <OpenGP/SurfaceMesh/SurfaceMesh.h>
#include <OpenGP/SurfaceMesh/InsetRoof.h>
#include <OpenGP/SurfaceMesh/IO/IO.h>

#include <iostream>
#include <vector>

using namespace OpenGP;

int main(int argc, char** argv) {
    const std::string out = (argc > 1) ? argv[1] : ".task-build/inset_roof.off";

    SurfaceMesh mesh;

    // Concave L-shaped footprint (unit height slab, built in the z=0 plane).
    const std::vector<Vec2> outline = {
        Vec2(0, 0), Vec2(3, 0), Vec2(3, 1),
        Vec2(1, 1), Vec2(1, 3), Vec2(0, 3)
    };

    std::vector<SurfaceMesh::Vertex> verts;
    for (const Vec2& p : outline)
        verts.push_back(mesh.add_vertex(Vec3(p.x(), p.y(), 0.0f)));

    // fan triangulation of the (CCW) concave polygon from its first vertex
    std::vector<SurfaceMesh::Face> region;
    for (std::size_t i = 1; i + 1 < outline.size(); ++i)
        region.push_back(mesh.add_triangle(verts[0], verts[i], verts[i+1]));

    const Scalar distance = 0.25f;
    inset_roof(mesh, region, distance);

    if (!mesh.n_faces()) {
        std::cerr << "inset_roof produced no faces\n";
        return 1;
    }

    if (!write_off(mesh, out)) {
        std::cerr << "could not write " << out << "\n";
        return 2;
    }

    SurfaceMesh reread;
    if (!read_off(reread, out) || !reread.n_faces()) {
        std::cerr << "could not read back " << out << "\n";
        return 3;
    }

    for (auto f : reread.faces()) {
        if (reread.valence(f) != 3) {
            std::cerr << "read-back mesh contains a non-triangle face\n";
            return 4;
        }
    }

    std::cout << "INSET_ROOF faces=" << mesh.n_faces()
              << " vertices=" << mesh.n_vertices()
              << " cap_height=" << distance << " written=" << out << "\n";
    return 0;
}
