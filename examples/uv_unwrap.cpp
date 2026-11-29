// Example: cut-and-conformal-unwrap a curved polar disk and write the result
// as an OBJ with per-corner UVs and normals through the native attribute API.
#include <polymesh/algorithms/uv_unwrap.hh>
#include <polymesh/formats/obj.hh>

#include <array>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace
{
constexpr double pi = 3.14159265358979323846;

std::array<double, 3> normalized(std::array<double, 3> v)
{
    auto l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    return {{v[0] / l, v[1] / l, v[2] / l}};
}
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: " << argv[0] << " output.obj\n";
        return 1;
    }

    namespace pm = polymesh;

    // curved disk: polar grid bent into a paraboloid bowl
    pm::Mesh mesh;
    constexpr int rings = 8;
    constexpr int segments = 24;

    auto positions = mesh.vertices().make_attribute(std::array<double, 4>{{0.0, 0.0, 0.25, 1.0}});
    auto normals = mesh.halfedges().make_attribute(std::array<double, 3>{{0.0, 0.0, 1.0}});

    auto center = mesh.vertices().add();

    // ring_vertices[r][a], r = 1..rings
    std::vector<std::vector<pm::vertex_handle>> ring_verts(rings + 1);
    for (auto r = 1; r <= rings; ++r)
    {
        auto const radius = double(r) / rings;
        ring_verts[r].resize(segments);
        for (auto a = 0; a < segments; ++a)
        {
            auto const ang = 2.0 * pi * a / segments;
            auto v = mesh.vertices().add();
            auto const x = radius * std::cos(ang);
            auto const y = radius * std::sin(ang);
            auto const z = 0.25 * (1.0 - radius * radius); // bent, not flat
            positions[v] = {{x, y, z, 1.0}};
            ring_verts[r][a] = v;
        }
    }

    auto add_tri = [&](pm::vertex_handle v0, pm::vertex_handle v1, pm::vertex_handle v2) {
        pm::vertex_index vs[3] = {v0.idx, v1.idx, v2.idx};
        return mesh.faces().add(vs, 3);
    };

    // center fan and ring quads (CCW seen from +z). The ring triangles walk
    // the inner arc opposite to the center fan so the shared edge is
    // traversed in both directions as required by the halfedge structure.
    for (auto a = 0; a < segments; ++a)
    {
        auto const a1 = (a + 1) % segments;
        add_tri(center, ring_verts[1][a], ring_verts[1][a1]);
        for (auto r = 1; r < rings; ++r)
        {
            auto inner = ring_verts[r];
            auto outer = ring_verts[r + 1];
            add_tri(inner[a], outer[a1], inner[a1]);
            add_tri(inner[a], outer[a], outer[a1]);
        }
    }
    mesh.assert_consistency();

    // explicit per-corner normals: one constant normal per face
    for (auto f : mesh.faces())
    {
        auto hs = f.halfedges().to_vector();
        auto const& p0 = positions[hs[2].vertex_to()];
        auto const& p1 = positions[hs[0].vertex_to()];
        auto const& p2 = positions[hs[1].vertex_to()];
        std::array<double, 3> e1{{p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]}};
        std::array<double, 3> e2{{p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]}};
        auto n = normalized({{
            e1[1] * e2[2] - e1[2] * e2[1],
            e1[2] * e2[0] - e1[0] * e2[2],
            e1[0] * e2[1] - e1[1] * e2[0],
        }});
        for (auto h : hs)
            normals[h] = n;
    }

    // the disk already has one boundary, so no seams are required
    pm::uv_unwrap_session session(mesh, positions, normals);
    session.set_seams({});

    // pin two distinct boundary vertices to distinct UVs
    std::vector<pm::unwrap_pin> pins;
    auto pin_a = ring_verts[rings][0];
    auto pin_b = ring_verts[rings][segments / 2];
    bool pinned_a = false;
    bool pinned_b = false;
    for (auto f : mesh.faces())
        for (auto h : f.halfedges())
        {
            if (!pinned_a && h.vertex_to() == pin_a)
            {
                pins.push_back({int(h), {{0.0, 0.0}}});
                pinned_a = true;
            }
            else if (!pinned_b && h.vertex_to() == pin_b)
            {
                pins.push_back({int(h), {{1.0, 0.0}}});
                pinned_b = true;
            }
        }

    auto result = session.solve(pins);
    result->mesh->assert_consistency();

    // expose the result vectors through native attributes and hand them to
    // the existing OBJ writer
    auto out_pos = result->mesh->vertices().make_attribute(std::array<double, 4>{});
    auto out_uv = result->mesh->halfedges().make_attribute(std::array<double, 3>{});
    auto out_n = result->mesh->halfedges().make_attribute(std::array<double, 3>{});
    for (auto v : result->mesh->vertices())
        out_pos[v] = result->positions[int(v)];
    for (auto h : result->mesh->halfedges())
    {
        out_uv[h] = result->uv[int(h)];
        out_n[h] = result->normals[int(h)];
    }

    pm::obj_writer<double> writer{argv[1]};
    writer.write_mesh(out_pos, &out_uv, &out_n);

    std::cout << "UV_UNWRITE_EXAMPLE charts=" << result->chart_count
              << " faces=" << result->mesh->faces().size()
              << " energy=" << result->energy << "\n";
    return 0;
}
