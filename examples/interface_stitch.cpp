// Interface stitching example:
//
// Two independently meshed polyhedra share a geometrically coincident
// interface plane but use incompatible triangulations (a two-triangle
// diagonal on the left, a center-vertex fan with collinear boundary split
// points on the right). stitch_interfaces() turns the two coincident
// boundary interfaces into one shared topological interface.
//
// The stitched mesh is written as an ASCII OVM file, read back again, and
// its boundary is exported to Wavefront OBJ. Face normals recomputed
// through NormalAttrib are then used to verify that every cell halfface
// still points into its incident cell.
//
// Usage: interface_stitch <output-directory>

#include <OpenVolumeMesh/Unstable/Topology/InterfaceStitch.hh>
#include <OpenVolumeMesh/Mesh/PolyhedralMesh.hh>
#include <OpenVolumeMesh/FileManager/FileManager.hh>
#include <OpenVolumeMesh/Attribs/NormalAttrib.hh>
#include <OpenVolumeMesh/Attribs/StatusAttrib.hh>

#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace OpenVolumeMesh;
using P = Geometry::Vec3d;

namespace {

GeometricPolyhedralMeshV3d& configure(GeometricPolyhedralMeshV3d& m) {
    m.enable_deferred_deletion(true);
    m.enable_bottom_up_incidences(true);
    return m;
}

// Inward halfface of a face relative to a reference interior point.
HFH inward(GeometricPolyhedralMeshV3d& m, FaceHandle fh, const P& center) {
    HFH h0 = m.halfface_handle(fh, 0);
    auto vs = m.get_halfface_vertices(h0);
    P fc(0,0,0);
    for (VH v : vs) fc = fc + m.vertex(v);
    fc = fc * (1.0 / double(vs.size()));
    P e1 = m.vertex(vs[1]) - m.vertex(vs[0]);
    P e2 = m.vertex(vs[2]) - m.vertex(vs[1]);
    P nrm = e1.cross(e2);
    return nrm.dot(center - fc) > 0.0 ? h0 : m.opposite_halfface_handle(h0);
}

struct Box {
    CellHandle cell;
    std::vector<HalfFaceHandle> iface;
};

// Left box: interface on +x, two triangles, fixed diagonal.
Box make_left_box(GeometricPolyhedralMeshV3d& m) {
    auto V=[&](double x,double y,double z){ return m.add_vertex(P(x,y,z)); };
    VH c[8]={V(0,0,0),V(1,0,0),V(1,1,0),V(0,1,0),
             V(0,0,1),V(1,0,1),V(1,1,1),V(0,1,1)};
    // five non-interface faces (the +x face is triangulated separately)
    const int q[5][4]={{1,2,3,0},{7,6,5,4},{4,5,1,0},
                       {6,7,3,2},{7,4,0,3}};
    P center(0.5,0.5,0.5);
    std::vector<HFH> shell;
    for (auto& loop : q) {
        FH f=m.add_face({c[loop[0]],c[loop[1]],c[loop[2]],c[loop[3]]});
        shell.push_back(inward(m,f,center));
    }
    Box b;
    auto tri=[&](VH a,VH bb,VH d){
        FH f=m.add_face({a,bb,d});
        HFH h=inward(m,f,center);
        b.iface.push_back(h);
        shell.push_back(h);
    };
    tri(c[5],c[6],c[2]);
    tri(c[5],c[2],c[1]);
    b.cell=m.add_cell(shell,true);
    if (!b.cell.is_valid()) throw std::runtime_error("left cell construction failed");
    return b;
}

// Right box: interface on -x, fan around a center vertex, one collinear
// split point on every interface edge; side faces are conforming strips.
Box make_right_box(GeometricPolyhedralMeshV3d& m) {
    auto V=[&](double x,double y,double z){ return m.add_vertex(P(x,y,z)); };
    const double yy[4]={0,1,1,0}, zz[4]={1,1,0,0};
    auto ring=[&](double x){
        std::vector<VH> r;
        for (int e=0;e<4;++e) {
            r.push_back(V(x,yy[e],zz[e]));
            r.push_back(V(x,0.5*(yy[e]+yy[(e+1)%4]),
                            0.5*(zz[e]+zz[(e+1)%4])));
        }
        return r;
    };
    std::vector<VH> ri=ring(1.0), rb=ring(2.0);
    VH ci=V(1.0,0.5,0.5), cb=V(2.0,0.5,0.5);
    P center(1.5,0.5,0.5);
    std::vector<HFH> shell;
    Box b;
    auto add=[&](std::vector<VH> loop, bool interface_face){
        FH f=m.add_face(loop);
        HFH h=inward(m,f,center);
        shell.push_back(h);
        if (interface_face) b.iface.push_back(h);
    };
    const size_t R=ri.size();
    for (size_t i=0;i<R;++i) {
        size_t j=(i+1)%R;
        add({ri[i],ri[j],rb[j],rb[i]}, false); // side strip
    }
    for (size_t i=0;i<R;++i)
        add({ci,ri[(i+1)%R],ri[i]}, true);      // interface fan
    for (size_t i=0;i<R;++i)
        add({cb,rb[i],rb[(i+1)%R]}, false);     // back fan
    b.cell=m.add_cell(shell,true);
    if (!b.cell.is_valid()) throw std::runtime_error("right cell construction failed");
    return b;
}

void export_obj(const std::string& path, const GeometricPolyhedralMeshV3d& m) {
    std::ofstream out(path);
    if (!out.good()) throw std::runtime_error("cannot open " + path);

    // Collect boundary faces and the vertices they use first so that every
    // OBJ "v" record is written before the "f" records that index it.
    std::vector<std::vector<VertexHandle>> boundary;
    std::vector<char> used(m.n_vertices(), false);
    for (size_t i=0;i<m.n_faces();++i) {
        FaceHandle fh{int(i)};
        if (m.is_deleted(fh) || !m.is_boundary(fh)) continue;
        std::vector<VertexHandle> loop;
        for (VH v : m.halfface_vertices(m.halfface_handle(fh, 0))) {
            loop.push_back(v);
            used[v.uidx()] = true;
        }
        boundary.push_back(std::move(loop));
    }
    if (boundary.empty()) throw std::runtime_error("no boundary faces exported");

    std::vector<int> obj_index(m.n_vertices(), -1);
    int counter = 0;
    for (size_t i=0;i<m.n_vertices();++i) {
        VertexHandle v{int(i)};
        if (!used[i]) continue;
        obj_index[i] = ++counter;
        const P& p = m.vertex(v);
        out << "v " << p[0] << ' ' << p[1] << ' ' << p[2] << '\n';
    }
    for (const auto& loop : boundary) {
        out << "f";
        for (VH v : loop) out << ' ' << obj_index[v.uidx()];
        out << '\n';
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: " << argv[0] << " <output-directory>\n";
        return 1;
    }
    const std::string dir = argv[1];

    GeometricPolyhedralMeshV3d mesh;
    configure(mesh);
    Box left  = make_left_box(mesh);
    Box right = make_right_box(mesh);

    const auto stitched = unstable::stitch_interfaces(mesh, left.iface, right.iface);
    if (stitched.empty()) {
        std::cerr << "stitching produced no interface faces\n";
        return 2;
    }
    if (mesh.n_logical_cells() != 2) {
        std::cerr << "cell count changed during stitching\n";
        return 2;
    }
    std::cout << "stitched " << stitched.size() << " interface polygons\n";

    const std::string ovm_path = dir + "/stitched.ovm";
    // The OVM writer stores raw entity counts, so compress the deferred
    // deletion slots left by the replaced interface faces first.
    {
        StatusAttrib status(mesh);
        status.garbage_collection();
    }
    IO::FileManager fm;
    if (!fm.writeFile(ovm_path, mesh)) {
        std::cerr << "failed to write " << ovm_path << "\n";
        return 3;
    }

    GeometricPolyhedralMeshV3d reread;
    configure(reread);
    if (!fm.readFile(ovm_path, reread, true, true)) {
        std::cerr << "failed to read back " << ovm_path << "\n";
        return 4;
    }
    if (reread.n_logical_cells() != 2) {
        std::cerr << "read-back mesh has wrong cell count\n";
        return 4;
    }

    const std::string obj_path = dir + "/surface.obj";
    export_obj(obj_path, reread);

    // Recompute face normals and verify orientation: every halfface normal
    // of every cell must point toward the interior of that cell.
    NormalAttrib<GeometricPolyhedralMeshV3d> normals(reread);
    normals.update_face_normals();
    for (CellHandle ch : reread.cells()) {
        P center(0,0,0);
        size_t nv = 0;
        for (VH v : reread.cell_vertices(ch)) { center = center + reread.vertex(v); ++nv; }
        center = center * (1.0 / double(nv));
        for (HFH hfh : reread.cell_halffaces(ch)) {
            P fc(0,0,0);
            auto vs = reread.get_halfface_vertices(hfh);
            for (VH v : vs) fc = fc + reread.vertex(v);
            fc = fc * (1.0 / double(vs.size()));
            P nrm = normals[hfh];
            if (nrm.dot(center - fc) <= 0.0) {
                std::cerr << "halfface " << hfh.idx()
                          << " normal does not point into its cell\n";
                return 5;
            }
        }
    }
    std::cout << "wrote " << ovm_path << " and " << obj_path
              << "; all cell halfface normals point inward\n";
    return 0;
}
