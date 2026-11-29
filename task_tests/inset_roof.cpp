#include "task_support/check.h"
#include <OpenGP/SurfaceMesh/SurfaceMesh.h>
#include <OpenGP/SurfaceMesh/InsetRoof.h>

#include <array>
#include <cmath>
#include <limits>
#include <set>
#include <vector>

using namespace OpenGP;

namespace {

using P2 = Eigen::Vector2d;
using P3 = Eigen::Vector3d;

constexpr float TOL = 1e-4f;

// --------------------------------------------------------------------------
// shared geometry helpers
// --------------------------------------------------------------------------

static P3 to3(const SurfaceMesh& m, SurfaceMesh::Vertex v) {
    const Vec3& p = m.position(v);
    return P3(p.x(), p.y(), p.z());
}

static double cross2d(const P2& a, const P2& b) {
    return a.x()*b.y() - a.y()*b.x();
}

// fan triangulation of a CCW (possibly concave) polygon from vertex 0
static std::vector<SurfaceMesh::Face>
make_polygon(SurfaceMesh& m, const std::vector<P2>& pts,
             std::vector<SurfaceMesh::Vertex>& verts) {
    verts.clear();
    for (const P2& p : pts)
        verts.push_back(m.add_vertex(Vec3((Scalar)p.x(), (Scalar)p.y(), 0.0f)));
    std::vector<SurfaceMesh::Face> fs;
    for (std::size_t i = 1; i + 1 < pts.size(); ++i)
        fs.push_back(m.add_triangle(verts[0], verts[i], verts[i+1]));
    return fs;
}

static double projected_area(SurfaceMesh& m) {
    double area = 0.0;
    for (auto f : m.faces()) {
        std::vector<P3> p;
        for (auto v : m.vertices(f)) p.push_back(to3(m, v));
        area += 0.5 * (p[1]-p[0]).cross(p[2]-p[0]).z();
    }
    return area;
}

// generic post-conditions shared by every wavefront/topology check
static int check_well_formed(SurfaceMesh& m,
                             const std::set<int>& source_ids,
                             double orig_area) {
    auto fsrc   = m.get_face_property<int>("f:source_face");
    auto froof  = m.get_face_property<int>("f:roof_edge");
    auto hnorm  = m.get_halfedge_property<Vec3>("h:normal");
    TASK_CHECK((bool)fsrc);
    TASK_CHECK((bool)froof);
    TASK_CHECK((bool)hnorm);

    double roof_area = 0.0;
    for (auto f : m.faces()) {
        TASK_CHECK(m.valence(f) == 3);
        if (fsrc[f] < 0) continue;             // an untouched external face
        TASK_CHECK(source_ids.count(fsrc[f]) == 1);
        TASK_CHECK(froof[f] >= -1);
        P3 nacc(0, 0, 0);
        for (auto h : m.halfedges(f)) {
            // only face corners carry a geometric normal (free boundary
            // halfedges have no incident face and are left untouched)
            TASK_CHECK(std::abs(hnorm[h].norm() - 1.0f) < TOL);
            nacc += P3(hnorm[h].x(), hnorm[h].y(), hnorm[h].z());
        }
        // upward orientation
        TASK_CHECK(nacc.z() > 0.0);
        std::vector<P3> p;
        for (auto v : m.vertices(f)) p.push_back(to3(m, v));
        roof_area += 0.5 * (p[1]-p[0]).cross(p[2]-p[0]).z();
    }

    // manifold edges: one or two incident faces
    for (auto e : m.edges()) {
        int n = (m.face(m.halfedge(e, 0)).is_valid() ? 1 : 0)
              + (m.face(m.halfedge(e, 1)).is_valid() ? 1 : 0);
        TASK_CHECK(n >= 1 && n <= 2);
    }
    // manifold vertices: a single boundary gap at most
    for (auto v : m.vertices())
        TASK_CHECK(m.is_manifold(v));

    // the roof projects exactly once onto the original selected region
    TASK_CHECK(std::abs(roof_area - orig_area) < 1e-3 *
               std::max(1.0, orig_area));
    return 0;
}

// an annulus (square outer loop, square inner hole)
static std::vector<SurfaceMesh::Face>
make_annulus(SurfaceMesh& m,
             std::vector<SurfaceMesh::Vertex>& boundary_verts) {
    auto O=m.add_vertex(Vec3(0,0,0)), A=m.add_vertex(Vec3(4,0,0));
    auto B=m.add_vertex(Vec3(4,4,0)), C=m.add_vertex(Vec3(0,4,0));
    auto o=m.add_vertex(Vec3(1.5f,1.5f,0)), a=m.add_vertex(Vec3(2.5f,1.5f,0));
    auto b=m.add_vertex(Vec3(2.5f,2.5f,0)), c=m.add_vertex(Vec3(1.5f,2.5f,0));
    SurfaceMesh::Vertex outer[4] = {O,A,B,C};
    SurfaceMesh::Vertex inner[4] = {o,a,b,c};
    std::vector<SurfaceMesh::Face> fs;
    for (int i = 0; i < 4; ++i) {
        int j = (i+1) % 4;
        fs.push_back(m.add_triangle(outer[i], outer[j], inner[j]));
        fs.push_back(m.add_triangle(outer[i], inner[j], inner[i]));
    }
    boundary_verts = {O,A,B,C,o,a,b,c};
    return fs;
}

} // namespace

// ==========================================================================
// wavefront group: skeleton event evolution
// ==========================================================================

// concave region: a reflex vertex splits the wavefront into two rings
static int test_concave_split() {
    SurfaceMesh m;
    std::vector<SurfaceMesh::Vertex> bv;
    auto fs = make_polygon(m,
        {P2(0,0), P2(3,0), P2(3,1), P2(1,1), P2(1,3), P2(0,3)}, bv);
    std::set<int> ids;
    for (auto f : fs) ids.insert(f.idx());

    inset_roof(m, fs, 0.3f);
    TASK_CHECK(check_well_formed(m, ids, 5.0) == 0);

    auto froof = m.get_face_property<int>("f:roof_edge");
    int caps = 0;
    std::set<float> interior_heights;
    for (auto f : m.faces()) if (froof[f] == -1) ++caps;
    TASK_CHECK(caps > 0);                       // truncated -> a cap exists

    // interior (non-boundary) vertices are lifted above zero
    std::set<int> bset;
    for (auto v : bv) bset.insert(v.idx());
    for (auto v : m.vertices()) {
        if (bset.count(v.idx())) continue;
        interior_heights.insert(m.position(v).z());
    }
    TASK_CHECK(!interior_heights.empty());
    for (float z : interior_heights) TASK_CHECK(z > 0.0f);

    // boundary vertices remain on the base plane
    for (auto v : bv) TASK_CHECK(std::abs(m.position(v).z()) < TOL);
    return 0;
}

// hole wavefront expands until it meets the outer wavefront (merge event)
static int test_hole_merge() {
    SurfaceMesh m;
    std::vector<SurfaceMesh::Vertex> bv;
    auto fs = make_annulus(m, bv);
    std::set<int> ids;
    for (auto f : fs) ids.insert(f.idx());

    // truncated before contact: both outer cap and an open hole survive
    inset_roof(m, fs, 0.2f);
    TASK_CHECK(check_well_formed(m, ids, 15.0) == 0);

    // every original boundary vertex (outer and hole ring) stays at height 0
    for (auto v : bv) TASK_CHECK(std::abs(m.position(v).z()) < TOL);

    // the hole vertices keep a free (boundary) halfedge: the hole is not capped
    for (std::size_t i = 4; i < bv.size(); ++i) {
        bool has_boundary = false;
        for (auto h : m.halfedges(bv[i]))
            if (m.is_boundary(h)) { has_boundary = true; break; }
        TASK_CHECK(has_boundary);
    }

    auto froof = m.get_face_property<int>("f:roof_edge");
    int caps = 0;
    for (auto f : m.faces()) if (froof[f] == -1) ++caps;
    TASK_CHECK(caps > 0);
    return 0;
}

// events at distinct times produce several distinct interior heights
static int test_sequential_events() {
    SurfaceMesh m;
    std::vector<SurfaceMesh::Vertex> bv;
    // elongated asymmetric L-shape: collapses happen at several different times
    auto fs = make_polygon(m,
        {P2(0,0), P2(6,0), P2(6,1), P2(2,1), P2(2,4), P2(0,4)}, bv);
    std::set<int> ids;
    for (auto f : fs) ids.insert(f.idx());

    inset_roof(m, fs, 2.0f);                 // large distance: run to completion
    TASK_CHECK(check_well_formed(m, ids, 12.0) == 0);

    auto froof = m.get_face_property<int>("f:roof_edge");
    for (auto f : m.faces()) TASK_CHECK(froof[f] != -1);  // no cap at completion

    std::set<float> heights;
    std::set<int> bset;
    for (auto v : bv) bset.insert(v.idx());
    for (auto v : m.vertices())
        if (!bset.count(v.idx())) heights.insert(m.position(v).z());
    // at least two distinct event levels prove sequential (non-simultaneous) events
    TASK_CHECK(heights.size() >= 2);
    return 0;
}

// rectangle whose long edges vanish simultaneously. Its straight skeleton ends
// in a horizontal medial ridge segment at the inradius height; the check is
// that all ridge vertices share exactly that height with no perturbation.
static int test_simultaneous_collapse() {
    SurfaceMesh m;
    std::vector<SurfaceMesh::Vertex> bv;
    auto fs = make_polygon(m,
        {P2(0,0), P2(4,0), P2(4,2), P2(0,2)}, bv);
    std::set<int> ids;
    for (auto f : fs) ids.insert(f.idx());

    inset_roof(m, fs, 1.0f);                 // inradius of the 4x2 rectangle
    TASK_CHECK(check_well_formed(m, ids, 8.0) == 0);

    std::vector<P2> ridge;
    float maxz = 0.0f;
    std::set<int> bset;
    for (auto v : bv) bset.insert(v.idx());
    for (auto v : m.vertices()) {
        float z = m.position(v).z();
        maxz = std::max(maxz, z);
        if (bset.count(v.idx()) == 0 && std::abs(z - 1.0f) < TOL)
            ridge.push_back(P2(m.position(v).x(), m.position(v).y()));
    }
    TASK_CHECK(std::abs(maxz - 1.0f) < TOL);
    TASK_CHECK(ridge.size() >= 2);           // a ridge segment, not a jittered point
    // every ridge vertex sits on the medial line y = 1 (no random perturbation)
    for (const P2& p : ridge) TASK_CHECK(std::abs(p.y() - 1.0) < TOL);
    return 0;
}

// ==========================================================================
// topology group
// ==========================================================================

// UV seam and a material boundary that run through the skeleton region
static int test_uv_material_seam() {
    SurfaceMesh m;
    auto a=m.add_vertex(Vec3(0,0,0)), b=m.add_vertex(Vec3(2,0,0));
    auto c=m.add_vertex(Vec3(2,2,0)), d=m.add_vertex(Vec3(0,2,0));
    auto f=m.add_triangle(a,b,c), g=m.add_triangle(a,c,d);

    auto htex = m.halfedge_property<Vec3>("h:texcoord", Vec3(0,0,0));
    auto fmat = m.face_property<int>("f:material", 0);
    fmat[f] = 7;
    fmat[g] = 9;
    // deliberately different UVs on the shared edge: a texture seam
    Vec3 uv0(0,0,0), uv1(10,0,0), uv2(10,10,0), uv3(0,10,0);
    Vec3 guv0(5,5,0), guv1(20,5,0), guv2(20,20,0);
    htex[m.halfedge(f)] = uv0;
    htex[m.next_halfedge(m.halfedge(f))] = uv1;
    htex[m.next_halfedge(m.next_halfedge(m.halfedge(f)))] = uv2;
    htex[m.halfedge(g)] = guv0;
    htex[m.next_halfedge(m.halfedge(g))] = guv2;
    htex[m.next_halfedge(m.next_halfedge(m.halfedge(g)))] = guv1;

    std::set<int> ids{f.idx(), g.idx()};
    inset_roof(m, {f, g}, 0.25f);
    TASK_CHECK(check_well_formed(m, ids, 4.0) == 0);

    auto fsrc2 = m.get_face_property<int>("f:source_face");
    auto fmat2 = m.get_face_property<int>("f:material");
    auto htex2 = m.get_halfedge_property<Vec3>("h:texcoord");
    TASK_CHECK((bool)htex2);
    for (auto nf : m.faces()) {
        TASK_CHECK(fmat2[nf] == (fsrc2[nf] == f.idx() ? 7 : 9));
        // every stored UV is a convex combination of its own source triangle,
        // i.e. seam values are never mixed across the shared edge
        for (auto h : m.halfedges(nf)) {
            Vec3 t = htex2[h];
            TASK_CHECK(t.x() >= -TOL && t.y() >= -TOL);
            TASK_CHECK(t.x() <= 20.0f + TOL && t.y() <= 20.0f + TOL);
        }
    }
    return 0;
}

// run after garbage collection, which compacts every handle
static int test_compacted_adjacency() {
    SurfaceMesh m;
    auto a=m.add_vertex(Vec3(0,0,0)), b=m.add_vertex(Vec3(2,0,0));
    auto c=m.add_vertex(Vec3(2,2,0)), d=m.add_vertex(Vec3(0,2,0));
    auto f=m.add_triangle(a,b,c), g=m.add_triangle(a,c,d);

    // create and remove an extra face so the mesh carries garbage
    auto x=m.add_vertex(Vec3(5,5,0)), y=m.add_vertex(Vec3(6,5,0));
    auto z=m.add_vertex(Vec3(6,6,0));
    auto junk=m.add_triangle(x,y,z);
    m.delete_face(junk);
    m.garbage_collection();

    // reacquire the surviving faces through the mesh after compaction
    std::vector<SurfaceMesh::Face> region;
    std::set<int> ids;
    for (auto ff : m.faces()) { region.push_back(ff); ids.insert(ff.idx()); }
    TASK_CHECK(region.size() == 2);

    inset_roof(m, region, 0.25f);
    TASK_CHECK(check_well_formed(m, ids, 4.0) == 0);
    return 0;
}

// unselected neighbour faces and the region boundary handles stay untouched
static int test_external_faces_preserved() {
    SurfaceMesh m;
    // two triangles side by side; only the left one is selected
    auto a=m.add_vertex(Vec3(0,0,0)), b=m.add_vertex(Vec3(1,0,0));
    auto c=m.add_vertex(Vec3(1,1,0)), d=m.add_vertex(Vec3(0,1,0));
    auto e=m.add_vertex(Vec3(2,0,0)), fv=m.add_vertex(Vec3(2,1,0));
    auto sel=m.add_triangle(a,b,c);
    auto sel2=m.add_triangle(a,c,d);
    auto ext=m.add_triangle(b,e,fv);
    auto ext2=m.add_triangle(b,fv,c);   // this one sits on the shared edge b-c

    // snapshot the external face before the operation
    Vec3 ext_pos[3];
    int k = 0;
    for (auto v : m.vertices(ext)) ext_pos[k++] = m.position(v);
    SurfaceMesh::Edge shared = m.find_edge(b, c);

    std::set<int> ids{sel.idx(), sel2.idx()};
    inset_roof(m, {sel, sel2}, 0.1f);
    TASK_CHECK(check_well_formed(m, ids, 1.0) == 0);

    // both external faces still exist with their original geometry
    TASK_CHECK(ext.is_valid() && !m.is_deleted(ext));
    TASK_CHECK(ext2.is_valid() && !m.is_deleted(ext2));
    k = 0;
    for (auto v : m.vertices(ext))
        TASK_CHECK((m.position(v) - ext_pos[k++]).norm() < TOL);

    // the shared boundary edge survives and still borders the external face
    TASK_CHECK(shared.is_valid() && !m.is_deleted(shared));
    bool touches_ext = false;
    for (unsigned i = 0; i < 2; ++i)
        if (m.face(m.halfedge(shared, i)) == ext2) touches_ext = true;
    TASK_CHECK(touches_ext);
    return 0;
}

// ==========================================================================
// attributes group
// ==========================================================================

static int test_identity_traceability() {
    SurfaceMesh m;
    std::vector<SurfaceMesh::Vertex> bv;
    auto fs = make_polygon(m,
        {P2(0,0), P2(2,0), P2(2,2), P2(0,2)}, bv);
    std::set<int> ids;
    for (auto f : fs) ids.insert(f.idx());

    inset_roof(m, fs, 0.25f);
    TASK_CHECK(check_well_formed(m, ids, 4.0) == 0);

    auto fsrc  = m.get_face_property<int>("f:source_face");
    auto froof = m.get_face_property<int>("f:roof_edge");
    int caps = 0, roof = 0;
    for (auto f : m.faces()) {
        TASK_CHECK(ids.count(fsrc[f]) == 1);
        if (froof[f] == -1) ++caps;
        else {
            ++roof;
            // a roof face references a real (kept) boundary halfedge
            TASK_CHECK(froof[f] >= 0);
        }
    }
    TASK_CHECK(caps > 0 && roof > 0);
    return 0;
}

// geometric normals are per-face-upward and never averaged across the ridge
static int test_normals_not_averaged() {
    SurfaceMesh m;
    std::vector<SurfaceMesh::Vertex> bv;
    auto fs = make_polygon(m,
        {P2(0,0), P2(3,0), P2(3,1), P2(1,1), P2(1,3), P2(0,3)}, bv);
    std::set<int> ids;
    for (auto f : fs) ids.insert(f.idx());

    inset_roof(m, fs, 0.4f);
    auto hnorm = m.get_halfedge_property<Vec3>("h:normal");
    std::set<int> distinct;
    for (auto f : m.faces()) {
        // all three corner normals of a face are identical (flat shading)
        std::vector<Vec3> ns;
        for (auto h : m.halfedges(f)) ns.push_back(hnorm[h]);
        TASK_CHECK((ns[0]-ns[1]).norm() < TOL);
        TASK_CHECK((ns[1]-ns[2]).norm() < TOL);
        int key = (int)std::lround(ns[0].x()*1000.0f) * 73856093
                ^ (int)std::lround(ns[0].y()*1000.0f) * 19349663;
        distinct.insert(key);
    }
    // a concave roof has several differently oriented roof planes
    TASK_CHECK(distinct.size() >= 2);
    return 0;
}

static int test_default_material() {
    SurfaceMesh m;
    std::vector<SurfaceMesh::Vertex> bv;
    auto fs = make_polygon(m,
        {P2(0,0), P2(2,0), P2(2,2), P2(0,2)}, bv);
    TASK_CHECK(!m.get_face_property<int>("f:material"));
    inset_roof(m, fs, 0.2f);
    auto fmat = m.get_face_property<int>("f:material");
    TASK_CHECK((bool)fmat);
    for (auto f : m.faces()) TASK_CHECK(fmat[f] == 0);
    return 0;
}

static int test_validation_throws() {
    SurfaceMesh m;
    auto a=m.add_vertex(Vec3(0,0,0)), b=m.add_vertex(Vec3(1,0,0));
    auto c=m.add_vertex(Vec3(1,1,0));
    auto f=m.add_triangle(a,b,c);

    bool threw = false;
    // invalid (out of range) face handle
    try { inset_roof(m, {SurfaceMesh::Face(9999)}, 0.1f); }
    catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);

    // non-finite / non-positive distance
    threw = false;
    try { inset_roof(m, {f}, 0.0f); }
    catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);

    threw = false;
    try { inset_roof(m, {f}, std::numeric_limits<Scalar>::quiet_NaN()); }
    catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);

    // non-planar region
    auto d=m.add_vertex(Vec3(0,1,0.5f));
    auto g=m.add_triangle(a,c,d);
    threw = false;
    try { inset_roof(m, {f, g}, 0.1f); }
    catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
    return 0;
}

static int test_empty_region_noop() {
    SurfaceMesh m;
    auto a=m.add_vertex(Vec3(0,0,0)), b=m.add_vertex(Vec3(1,0,0));
    auto c=m.add_vertex(Vec3(1,1,0));
    m.add_triangle(a,b,c);
    unsigned faces_before = m.n_faces();
    inset_roof(m, {}, 0.1f);                       // empty: nothing changes
    TASK_CHECK(m.n_faces() == faces_before);

    // duplicates are ignored, so a list of one repeated face still works
    auto d=m.add_vertex(Vec3(0,1,0));
    auto f2=m.add_triangle(a,c,d);
    inset_roof(m, {f2, f2}, 0.1f);
    TASK_CHECK(m.n_faces() >= faces_before);
    return 0;
}

// ==========================================================================
// registration
// ==========================================================================

const task_case task_cases[] = {
    {"wavefront", "concave_split",          test_concave_split},
    {"wavefront", "hole_merge",             test_hole_merge},
    {"wavefront", "sequential_events",      test_sequential_events},
    {"wavefront", "simultaneous_collapse",  test_simultaneous_collapse},
    {"topology",  "uv_material_seam",       test_uv_material_seam},
    {"topology",  "compacted_adjacency",    test_compacted_adjacency},
    {"topology",  "external_faces_preserved", test_external_faces_preserved},
    {"attributes","identity_traceability",   test_identity_traceability},
    {"attributes","normals_not_averaged",    test_normals_not_averaged},
    {"attributes","default_material",        test_default_material},
    {"attributes","validation_throws",       test_validation_throws},
    {"attributes","empty_region_noop",       test_empty_region_noop},
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
