#include "task_support/check.h"
#include "task_support/mesh.hpp"

#include <OpenVolumeMesh/Unstable/Topology/InterfaceStitch.hh>
#include <OpenVolumeMesh/FileManager/FileManager.hh>
#include <OpenVolumeMesh/Attribs/StatusAttrib.hh>

#include <cmath>
#include <map>
#include <set>
#include <vector>

using namespace OpenVolumeMesh;
using P = Geometry::Vec3d;

namespace {

// --------------------------------------------------------------------------
// Fixture helpers
// --------------------------------------------------------------------------

StitchTestMesh& new_mesh(StitchTestMesh& m) {
    m.enable_deferred_deletion(true);
    m.enable_bottom_up_incidences(true);
    return m;
}

double face_area3(StitchTestMesh& m, FaceHandle fh) {
    auto vs = m.get_halfface_vertices(m.halfface_handle(fh, 0));
    P o = m.vertex(vs[0]); double a = 0.0;
    for (size_t i = 1; i + 1 < vs.size(); ++i) {
        P x = m.vertex(vs[i]) - o, y = m.vertex(vs[i+1]) - o;
        a += x.cross(y).norm();
    }
    return 0.5 * a;
}

double cell_volume(StitchTestMesh& m, CellHandle ch) {
    double vol = 0.0;
    for (HFH hfh : m.cell_halffaces(ch)) {
        auto vs = m.get_halfface_vertices(hfh);
        P o = m.vertex(vs[0]);
        for (size_t i = 1; i + 1 < vs.size(); ++i)
            vol += o.dot(m.vertex(vs[i]).cross(m.vertex(vs[i+1]))) / 6.0;
    }
    return std::abs(vol);
}

// Halfface of fh whose normal points toward center (inward halfface).
HFH inward_hfh(StitchTestMesh& m, FaceHandle fh, const P& center) {
    HFH h0 = m.halfface_handle(fh, 0);
    auto vs = m.get_halfface_vertices(h0);
    P fc(0,0,0);
    for (VH v : vs) fc = fc + m.vertex(v);
    fc = fc * (1.0 / double(vs.size()));
    P e1 = m.vertex(vs[1]) - m.vertex(vs[0]);
    P e2 = m.vertex(vs[2]) - m.vertex(vs[1]);
    P nrm = e1.cross(e2);
    return nrm.dot(center - fc) > 0.0 ? h0
                                      : m.opposite_halfface_handle(h0);
}

struct SimpleBox {
    CellHandle cell;
    std::vector<HFH> iface;
};

// Cube [x0,x1]x[y0,y1]x[z0,z1], interface on +x (left) or -x (right),
// two triangles; diag_flip selects the geometric diagonal independently
// of halfface orientation.
SimpleBox make_cube(StitchTestMesh& m,
                    double x0,double x1,double y0,double y1,
                    double z0,double z1, bool left, bool diag_flip)
{
    auto V=[&](double x,double y,double z){ return m.add_vertex(P(x,y,z)); };
    VH c[8]={V(x0,y0,z0),V(x1,y0,z0),V(x1,y1,z0),V(x0,y1,z0),
             V(x0,y0,z1),V(x1,y0,z1),V(x1,y1,z1),V(x0,y1,z1)};
    const int q[6][4]={{1,2,3,0},{7,6,5,4},{4,5,1,0},{5,6,2,1},
                       {6,7,3,2},{7,4,0,3}};
    const int skip = left ? 3 : 5;
    std::vector<FH> walls;
    for (int i=0;i<6;++i) {
        if (i==skip) continue;
        std::vector<VH> loop;
        for (int j=0;j<4;++j) loop.push_back(c[q[i][j]]);
        walls.push_back(m.add_face(loop));
    }
    std::vector<VH> q4 = left ? std::vector<VH>{c[5],c[6],c[2],c[1]}
                              : std::vector<VH>{c[7],c[4],c[0],c[3]};
    std::vector<FH> tris;
    auto tri=[&](VH a,VH b,VH d){ tris.push_back(m.add_face({a,b,d})); };
    if (left) {
        if (!diag_flip) { tri(q4[0],q4[1],q4[2]); tri(q4[0],q4[2],q4[3]); }
        else             { tri(q4[0],q4[1],q4[3]); tri(q4[1],q4[2],q4[3]); }
    } else {
        if (!diag_flip) { tri(q4[1],q4[2],q4[3]); tri(q4[0],q4[1],q4[3]); }
        else             { tri(q4[0],q4[1],q4[2]); tri(q4[0],q4[2],q4[3]); }
    }
    // approximate cell center for inward-halfface selection
    P center(0.5*(x0+x1),0.5*(y0+y1),0.5*(z0+z1));
    std::vector<HFH> shell;
    for (FH f : walls) shell.push_back(inward_hfh(m, f, center));
    SimpleBox b;
    for (FH f : tris) {
        HFH h = inward_hfh(m, f, center);
        b.iface.push_back(h);
        shell.push_back(h);
    }
    b.cell = m.add_cell(shell, true);
    if (!b.cell.is_valid()) throw std::runtime_error("fixture cell");
    return b;
}

// Conforming box whose interface boundary carries nsplit collinear points
// per edge, triangulated as a fan around an interior center. Side faces are
// quad strips, so all incidences stay manifold before stitching.
SimpleBox make_ring_box(StitchTestMesh& m,
                        double xb,double xi,double y0,double y1,
                        double z0,double z1, bool left, int nsplit)
{
    auto V=[&](double x,double y,double z){ return m.add_vertex(P(x,y,z)); };
    const double yy[4]={y0,y1,y1,y0}, zz[4]={z1,z1,z0,z0};
    auto ring=[&](double x){
        std::vector<VH> r;
        for (int e=0;e<4;++e) {
            r.push_back(V(x,yy[e],zz[e]));
            for (int s=1;s<=nsplit;++s) {
                double t=double(s)/(nsplit+1);
                r.push_back(V(x, yy[e]+t*(yy[(e+1)%4]-yy[e]),
                                 zz[e]+t*(zz[(e+1)%4]-zz[e])));
            }
        }
        return r;
    };
    std::vector<VH> ri=ring(xi), rb=ring(xb);
    VH ci=V(xi,0.5*(y0+y1),0.5*(z0+z1)), cb=V(xb,0.5*(y0+y1),0.5*(z0+z1));
    P center(0.5*(xb+xi),0.5*(y0+y1),0.5*(z0+z1));
    std::vector<HFH> shell;
    SimpleBox b;
    auto addq=[&](std::vector<VH> loop){
        FH f=m.add_face(loop); return inward_hfh(m,f,center);
    };
    size_t R=ri.size();
    for (size_t i=0;i<R;++i) {
        size_t j=(i+1)%R;
        if (left) shell.push_back(addq({rb[i],rb[j],ri[j],ri[i]}));
        else      shell.push_back(addq({ri[i],ri[j],rb[j],rb[i]}));
    }
    auto fan=[&](VH ctr,const std::vector<VH>& r,bool interface_side){
        for (size_t i=0;i<r.size();++i) {
            std::vector<VH> loop{ctr,r[i],r[(i+1)%r.size()]};
            // flip loop where needed so inward_hfh can still pick correctly;
            // the helper chooses the right halfface regardless.
            FH f=m.add_face(loop);
            HFH h=inward_hfh(m,f,center);
            shell.push_back(h);
            if (interface_side) b.iface.push_back(h);
        }
    };
    fan(ci,ri,true);
    fan(cb,rb,false);
    b.cell=m.add_cell(shell,true);
    if (!b.cell.is_valid()) throw std::runtime_error("fixture ring cell");
    return b;
}

// Annular (holed) interface: four wedge hex cells per side around a square
// hole. The interface is four convex quads forming a ring.
struct Annulus {
    std::vector<CellHandle> cells;
    std::vector<HFH> iface;
};
Annulus make_annulus(StitchTestMesh& m, double xb, double xi, bool left) {
    // yz outer / inner squares
    const double O[4][2]={{0,0},{2,0},{2,2},{0,2}};
    const double I[4][2]={{0.75,0.75},{1.25,0.75},{1.25,1.25},{0.75,1.25}};
    auto V=[&](double x,const double yz[2]){ return m.add_vertex(P(x,yz[0],yz[1])); };
    VH vo[4], vi[4], bo[4], bi[4];
    for (int k=0;k<4;++k){ vo[k]=V(xi,O[k]); vi[k]=V(xi,I[k]);
                           bo[k]=V(xb,O[k]); bi[k]=V(xb,I[k]); }
    P center(0.5*(xb+xi),1.0,1.0);
    // shared radial walls (ray k through outer/inner corner k), 4 faces
    FH radial_f[4];
    for (int k=0;k<4;++k)
        radial_f[k]=m.add_face({bo[k],bi[k],vi[k],vo[k]});
    Annulus an;
    for (int k=0;k<4;++k) {
        int k2=(k+1)%4;
        // centroid strictly inside this wedge
        P wc(0.5*(xb+xi),
             0.25*(O[k][0]+O[k2][0]+I[k][0]+I[k2][0]),
             0.25*(O[k][1]+O[k2][1]+I[k][1]+I[k2][1]));
        std::vector<HFH> shell;
        FH fi=m.add_face({vo[k],vo[k2],vi[k2],vi[k]});
        FH fb=m.add_face({bo[k],bi[k],bi[k2],bo[k2]});
        FH fo=m.add_face({bo[k],bo[k2],vo[k2],vo[k]});
        FH fn=m.add_face({bi[k],vi[k],vi[k2],bi[k2]}); // inner hole wall
        shell.push_back(inward_hfh(m,fi,wc));
        shell.push_back(inward_hfh(m,fb,wc));
        shell.push_back(inward_hfh(m,fo,wc));
        shell.push_back(inward_hfh(m,fn,wc));
        shell.push_back(inward_hfh(m,radial_f[k],wc));
        shell.push_back(inward_hfh(m,radial_f[k2],wc));
        HFH ih=inward_hfh(m,fi,wc);
        an.iface.push_back(ih);
        CellHandle ch=m.add_cell(shell,true);
        if (!ch.is_valid()) throw std::runtime_error("annulus wedge");
        an.cells.push_back(ch);
    }
    (void)left;
    return an;
}

// --------------------------------------------------------------------------
// Verification
// --------------------------------------------------------------------------

// Closed oriented shell: every directed halfedge appears once and each edge
// has both directions present.
bool shell_closed(StitchTestMesh& m, CellHandle ch) {
    std::map<int,int> cnt;
    for (HFH hfh : m.cell_halffaces(ch))
        for (HEH heh : m.halfface_halfedges(hfh)) ++cnt[heh.idx()];
    std::set<int> seen;
    for (auto& kv : cnt) {
        HEH heh(kv.first);
        if (kv.second != 1) return false;
        EH eh = m.edge_handle(heh);
        if (!seen.insert(eh.idx()).second) continue;
        if (cnt[m.opposite_halfedge_handle(heh).idx()] != 1) return false;
    }
    return true;
}

// The cyclic halfface ring around an edge can be traversed for a full lap.
bool ring_traversable(StitchTestMesh& m, EH eh) {
    HEH h0 = m.halfedge_handle(eh,0);
    size_t n = 0;
    for (HFH hfh : m.halfedge_halffaces(h0)) {
        if (!hfh.is_valid()) return false;
        if (++n > 10000) return false;
    }
    return n >= 1;
}

int verify_records(StitchTestMesh& m,
                    const std::vector<unstable::StitchedFace>& rec,
                    const std::set<CellHandle>& cells_a,
                    const std::set<CellHandle>& cells_b)
{
    for (const auto& r : rec) {
        TASK_CHECK(r.face.is_valid() && !m.is_deleted(r.face));
        TASK_CHECK(m.face_handle(r.side_a) == r.face);
        TASK_CHECK(m.face_handle(r.side_b) == r.face);
        TASK_CHECK(m.opposite_halfface_handle(r.side_a) == r.side_b);
        TASK_CHECK(cells_a.count(m.incident_cell(r.side_a)) == 1);
        TASK_CHECK(cells_b.count(m.incident_cell(r.side_b)) == 1);
        TASK_CHECK(m.is_deleted(r.source_a));
        TASK_CHECK(m.is_deleted(r.source_b));
        for (HEH heh : m.face_halfedges(r.face))
            TASK_CHECK(ring_traversable(m, m.edge_handle(heh)));
    }
    // sorted by (source_a, source_b, face)
    for (size_t i=1;i<rec.size();++i) {
        auto k0=std::make_tuple(rec[i-1].source_a.idx(),rec[i-1].source_b.idx(),rec[i-1].face.idx());
        auto k1=std::make_tuple(rec[i].source_a.idx(),rec[i].source_b.idx(),rec[i].face.idx());
        TASK_CHECK(k0 < k1);
    }
    return 0;
}

int verify_cells(StitchTestMesh& m, const std::vector<CellHandle>& cells,
                  double expected_volume)
{
    for (CellHandle ch : cells) {
        TASK_CHECK(ch.is_valid() && !m.is_deleted(ch));
        TASK_CHECK(shell_closed(m, ch));
        TASK_CHECK(std::abs(cell_volume(m,ch) - expected_volume) <= 1e-8);
        // every halfface belongs to the cell via bottom-up incidence
        for (HFH hfh : m.cell_halffaces(ch))
            TASK_CHECK(m.incident_cell(hfh) == ch);
    }
    return 0;
}

double area_sum(StitchTestMesh& m, const std::vector<HFH>& hfs) {
    double a=0.0;
    std::set<FH> seen;
    for (HFH h : hfs) {
        FH f=m.face_handle(h);
        if (seen.insert(f).second) a += face_area3(m,f);
    }
    return a;
}

// --------------------------------------------------------------------------
// overlay group
// --------------------------------------------------------------------------

int overlay_crossing_diagonals() {
    StitchTestMesh m; new_mesh(m);
    SimpleBox A=make_cube(m,0,1, 0,1,0,1, true,false);
    SimpleBox B=make_cube(m,1,2, 0,1,0,1, false,true);
    double area_before = area_sum(m,A.iface);
    auto rec=unstable::stitch_interfaces(m,A.iface,B.iface);
    // two crossing diagonals split the square into four interface polygons
    TASK_CHECK(rec.size() == 4);
    std::set<VH> shared;
    double area_after=0.0;
    for (auto& r:rec) {
        TASK_CHECK(m.face(r.face).halfedges().size() == 3);
        for (VH v:m.face_vertices(r.face)) shared.insert(v);
        area_after += face_area3(m,r.face);
    }
    TASK_CHECK(shared.size() == 5); // four corners + one crossing vertex
    TASK_CHECK(std::abs(area_after-area_before) <= 1e-8);
    TASK_CHECK(verify_records(m,rec,{A.cell},{B.cell})==0);
    TASK_CHECK(verify_cells(m,{A.cell,B.cell},1.0)==0);
    return 0;
}

int overlay_center_fan() {
    StitchTestMesh m; new_mesh(m);
    SimpleBox A=make_ring_box(m,0,1, 0,1,0,1, true,0);
    SimpleBox B=make_cube(m,1,2, 0,1,0,1, false,false);
    TASK_CHECK(A.iface.size() == 4);
    auto rec=unstable::stitch_interfaces(m,A.iface,B.iface);
    TASK_CHECK(rec.size() >= 4);
    double area_before=area_sum(m,A.iface), area_after=0.0;
    std::set<VH> verts;
    for (auto& r:rec) {
        area_after += face_area3(m,r.face);
        for (VH v:m.face_vertices(r.face)) verts.insert(v);
    }
    TASK_CHECK(std::abs(area_after-area_before) <= 1e-8);
    TASK_CHECK(verts.size() >= 5); // center point survives as a real vertex
    TASK_CHECK(verify_records(m,rec,{A.cell},{B.cell})==0);
    TASK_CHECK(verify_cells(m,{A.cell,B.cell},1.0)==0);
    return 0;
}

int overlay_collinear_splits() {
    StitchTestMesh m; new_mesh(m);
    SimpleBox A=make_ring_box(m,0,1, 0,1,0,1, true,1);
    SimpleBox B=make_cube(m,1,2, 0,1,0,1, false,false);
    TASK_CHECK(A.iface.size() == 8);
    auto rec=unstable::stitch_interfaces(m,A.iface,B.iface);
    TASK_CHECK(!rec.empty());
    double area_before=area_sum(m,A.iface), area_after=0.0;
    for (auto& r:rec) area_after += face_area3(m,r.face);
    TASK_CHECK(std::abs(area_after-area_before) <= 1e-8);
    // side faces of A must have been rewired: a former quad now has >=5 edges
    // side faces of the coarse box B were rewired: its former quad side
    // faces now contain the split points inserted along the interface edge
    bool found_split_face=false;
    for (HFH hfh : m.cell_halffaces(B.cell)) {
        size_t nv=m.face(m.face_handle(hfh)).halfedges().size();
        if (nv >= 5)
            found_split_face=true;
    }
    TASK_CHECK(found_split_face);
    TASK_CHECK(verify_records(m,rec,{A.cell},{B.cell})==0);
    TASK_CHECK(verify_cells(m,{A.cell,B.cell},1.0)==0);
    return 0;
}

int overlay_hole_and_components() {
    StitchTestMesh m; new_mesh(m);
    // component 1: holed annulus pair sharing the plane x=1
    Annulus A=make_annulus(m,0,1,true);   // cells in [0,1], interface at x=1
    Annulus B=make_annulus(m,2,1,false);  // cells in [1,2], interface at x=1
    // component 2: distant plain cube pair, same plane, translated in y
    SimpleBox C=make_cube(m,0,1, 4,5,0,1, true,false);
    SimpleBox D=make_cube(m,1,2, 4,5,0,1, false,false);
    std::set<CellHandle> ca(A.cells.begin(),A.cells.end()); ca.insert(C.cell);
    std::set<CellHandle> cb(B.cells.begin(),B.cells.end()); cb.insert(D.cell);
    std::vector<HFH> all_a=A.iface, all_b=B.iface;
    all_a.push_back(C.iface[0]); all_a.push_back(C.iface[1]);
    all_b.push_back(D.iface[0]); all_b.push_back(D.iface[1]);
    auto rec=unstable::stitch_interfaces(m,all_a,all_b);
    TASK_CHECK(rec.size() == 6); // 4 annulus quads + 2 cube triangles
    TASK_CHECK(verify_records(m,rec,ca,cb)==0);
    std::vector<CellHandle> allc=A.cells; allc.insert(allc.end(),B.cells.begin(),B.cells.end());
    allc.push_back(C.cell); allc.push_back(D.cell);
    for (CellHandle ch : allc) TASK_CHECK(shell_closed(m,ch));
    // the hole is preserved: the inner square center lies in no interface
    // polygon (2D point-in-polygon test in the yz plane)
    P hole_center(1.0,1.0,1.0);
    auto in_polygon=[&](HFH h, const P& q){
        auto vs=m.get_halfface_vertices(h);
        bool inside=false;
        for (size_t i=0,j=vs.size()-1;i<vs.size();j=i++) {
            P a=m.vertex(vs[i]), b=m.vertex(vs[j]);
            if ((a[2]>q[2]) != (b[2]>q[2]) &&
                q[1] < (b[1]-a[1])*(q[2]-a[2])/(b[2]-a[2])+a[1])
                inside=!inside;
        }
        return inside;
    };
    for (auto& r:rec) TASK_CHECK(!in_polygon(r.side_a,hole_center));
    return 0;
}

// --------------------------------------------------------------------------
// closure group
// --------------------------------------------------------------------------

int closure_edge_rings_and_identity() {
    StitchTestMesh m; new_mesh(m);
    SimpleBox A=make_cube(m,0,1, 0,1,0,1, true,true);
    SimpleBox B=make_cube(m,1,2, 0,1,0,1, false,false);
    CellHandle ha=A.cell, hb=B.cell;
    auto rec=unstable::stitch_interfaces(m,A.iface,B.iface);
    TASK_CHECK(!rec.empty());
    // cell identity preserved
    TASK_CHECK(m.n_logical_cells() == 2 && !m.is_deleted(ha) && !m.is_deleted(hb));
    // every edge of both cells keeps a traversable, two-sided ring where internal
    for (CellHandle ch : {ha,hb}) {
        TASK_CHECK(shell_closed(m,ch));
        std::set<EH> es;
        for (HEH heh : m.cell_halfedges(ch)) es.insert(m.edge_handle(heh));
        for (EH eh : es) {
            TASK_CHECK(ring_traversable(m,eh));
            HEH h0=m.halfedge_handle(eh,0);
            size_t k=0; for (HFH h:m.halfedge_halffaces(h0)) { (void)h; ++k; }
            TASK_CHECK(k >= 1);
        }
    }
    // interface edges are shared (ring contains both cells)
    for (auto& r:rec)
        for (HEH heh : m.face_halfedges(r.face)) {
            std::set<CellHandle> cc;
            for (HFH h:m.halfedge_halffaces(heh)) {
                CellHandle x=m.incident_cell(h);
                if (x.is_valid()) cc.insert(x);
            }
            TASK_CHECK(cc.count(ha)==1 && cc.count(hb)==1);
        }
    return 0;
}

int closure_side_t_junction() {
    StitchTestMesh m; new_mesh(m);
    SimpleBox A=make_ring_box(m,0,1, 0,1,0,1, true,2);
    SimpleBox B=make_cube(m,1,2, 0,1,0,1, false,true);
    auto rec=unstable::stitch_interfaces(m,A.iface,B.iface);
    TASK_CHECK(!rec.empty());
    // every non-interface side face retained a handle and a closed loop
    for (HFH hfh : m.cell_halffaces(A.cell)) {
        if (m.is_deleted(m.face_handle(hfh))) { TASK_CHECK(false); }
        std::vector<HEH> hes;
        for (HEH h:m.halfface_halfedges(hfh)) hes.push_back(h);
        for (size_t i=0;i<hes.size();++i)
            TASK_CHECK(m.to_vertex_handle(hes[i]) ==
                       m.from_vertex_handle(hes[(i+1)%hes.size()]));
    }
    TASK_CHECK(verify_cells(m,{A.cell,B.cell},1.0)==0);
    return 0;
}

int closure_failure_retry() {
    StitchTestMesh m; new_mesh(m);
    SimpleBox A=make_cube(m,0,1, 0,1,0,1, true,false);
    SimpleBox B=make_cube(m,1,2, 0,1,0,1, false,false);
    size_t nf=m.n_faces(), nv=m.n_vertices(), ne=m.n_edges();
    bool threw=false;
    try { unstable::stitch_interfaces(m,A.iface,{}); }
    catch (const std::invalid_argument&) { threw=true; }
    TASK_CHECK(threw);
    TASK_CHECK(m.n_faces()==nf && m.n_vertices()==nv && m.n_edges()==ne);
    // deleted / invalid handle rejection
    threw=false;
    try {
        std::vector<HFH> bad=A.iface;
        m.delete_face(m.face_handle(bad[0]));
        unstable::stitch_interfaces(m,bad,B.iface);
    } catch (const std::invalid_argument&) { threw=true; }
    TASK_CHECK(threw);
    return 0;
}

int closure_roundtrip_then_stitch() {
    StitchTestMesh m; new_mesh(m);
    // two disjoint pairs in the same plane, only the first is stitched now
    SimpleBox A=make_cube(m,0,1, 0,1,0,1, true,false);
    SimpleBox B=make_cube(m,1,2, 0,1,0,1, false,true);
    SimpleBox C=make_cube(m,0,1, 4,5,0,1, true,false);
    SimpleBox D=make_cube(m,1,2, 4,5,0,1, false,false);
    auto r1=unstable::stitch_interfaces(m,A.iface,B.iface);
    TASK_CHECK(r1.size()==4);
    StatusAttrib st(m); st.garbage_collection();
    std::string path=std::string(getenv("TMPDIR"))+"/ovm_rt.ovm";
    IO::FileManager fm;
    TASK_CHECK(fm.writeFile(path,m));
    StitchTestMesh m2; new_mesh(m2);
    TASK_CHECK(fm.readFile(path,m2,true,true));
    TASK_CHECK(m2.n_logical_cells()==4);
    // locate the still-coincident second pair on the read-back mesh
    std::vector<HFH> pa,pb;
    for (size_t i=0;i<m2.n_faces();++i) {
        FH f{int(i)}; if (m2.is_deleted(f)) continue;
        HFH h=m2.halfface_handle(f,0);
        if (!m2.is_boundary(f)) continue;
        P fc=m2.barycenter(f);
        if (std::abs(fc[0]-1.0)<1e-8 && fc[1]>3.5) {
            pa.push_back(h);
        }
    }
    TASK_CHECK(pa.size()==4); // two triangles per side
    // split by incident cell
    std::set<CellHandle> cs;
    for (HFH h:pa) cs.insert(m2.incident_cell(h));
    TASK_CHECK(cs.size()==2);
    for (CellHandle c:cs) {
        std::vector<HFH> one;
        for (HFH h:pa) if (m2.incident_cell(h)==c) one.push_back(h);
        TASK_CHECK(one.size()==2);
        (void)one;
    }
    // re-group by cell
    std::vector<HFH> ga,gb;
    for (HFH h:pa) {
        P n=m2.normal(h);
        if (n[0] < 0.0) ga.push_back(h); else gb.push_back(h);
    }
    TASK_CHECK(ga.size()==2 && gb.size()==2);
    auto r2=unstable::stitch_interfaces(m2,ga,gb);
    TASK_CHECK(r2.size()==2);
    for (auto& r:r2) {
        TASK_CHECK(!m2.is_deleted(r.face));
        TASK_CHECK(m2.incident_cell(r.side_a).is_valid());
        TASK_CHECK(m2.incident_cell(r.side_b).is_valid());
    }
    return 0;
}

// --------------------------------------------------------------------------
// attributes group
// --------------------------------------------------------------------------

int attr_uv_and_custom_props() {
    StitchTestMesh m; new_mesh(m);
    SimpleBox A=make_ring_box(m,0,1, 0,1,0,1, true,1);
    SimpleBox B=make_cube(m,1,2, 0,1,0,1, false,true);
    auto mat=m.request_cell_property<int>("c:material");
    mat[A.cell]=17; mat[B.cell]=29; m.set_persistent(mat);
    auto fmark=m.request_face_property<int>("f:mark");
    for (HFH h:A.iface) fmark[m.face_handle(h)]=101; m.set_persistent(fmark);
    auto hmark=m.request_halfface_property<int>("hf:mark");
    for (HFH h:A.iface) hmark[h]=1;
    for (HFH h:B.iface) hmark[h]=2;
    m.set_persistent(hmark);
    auto uv=m.request_halfface_property<std::vector<double>>("hf:uv");
    // nontrivial UVs: scale (y,z) by factors 3 and 7, per corner, halfface order
    auto fill_uv=[&](const std::vector<HFH>& hfs){
        for (HFH h:hfs) {
            auto vs=m.get_halfface_vertices(h);
            std::vector<double> vals;
            for (VH v:vs) { P q=m.vertex(v); vals.push_back(3.0*q[1]); vals.push_back(7.0*q[2]); }
            uv[h]=vals;
        }
    };
    fill_uv(A.iface); fill_uv(B.iface);
    // side-face UVs on A (they will be rewired by the boundary split)
    std::set<FH> side;
    for (HFH h:m.cell_halffaces(A.cell))
        if (std::find(A.iface.begin(),A.iface.end(),h)==A.iface.end())
            side.insert(m.face_handle(h));
    for (FH f:side) {
        for (int slot=0;slot<2;++slot) {
            HFH h=m.halfface_handle(f,slot);
            auto vs=m.get_halfface_vertices(h);
            std::vector<double> vals;
            for (VH v:vs) { P q=m.vertex(v); vals.push_back(3.0*q[1]); vals.push_back(7.0*q[2]); }
            uv[h]=vals;
        }
    }
    m.set_persistent(uv);
    auto rec=unstable::stitch_interfaces(m,A.iface,B.iface);
    TASK_CHECK(!rec.empty());
    TASK_CHECK(mat[A.cell]==17 && mat[B.cell]==29);
    // geometric UV verification on interface
    auto uv_ok=[&](HFH src, HFH dst){
        auto sv=m.get_halfface_vertices(src), dv=m.get_halfface_vertices(dst);
        const std::vector<double>& got=uv[dst];
        if (got.size()!=2*dv.size()) return false;
        for (size_t i=0;i<dv.size();++i) {
            P q=m.vertex(dv[i]);
            // expected piecewise-affine value at this physical point
            double eu=3.0*q[1], ev=7.0*q[2];
            if (std::abs(got[2*i]-eu)>1e-6 || std::abs(got[2*i+1]-ev)>1e-6) return false;
        }
        (void)sv;
        return true;
    };
    for (auto& r:rec) {
        TASK_CHECK(fmark[r.face]==101);
        TASK_CHECK(hmark[r.side_a]==1 && hmark[r.side_b]==2);
        TASK_CHECK(uv_ok(r.source_a,r.side_a));
        TASK_CHECK(uv_ok(r.source_b,r.side_b));
    }
    // rewired side faces: lengths match corners and values stay affine
    for (FH f:side) {
        if (m.is_deleted(f)) { TASK_CHECK(false); continue; }
        for (int slot=0;slot<2;++slot) {
            HFH h=m.halfface_handle(f,slot);
            auto dv=m.get_halfface_vertices(h);
            const std::vector<double>& got=uv[h];
            TASK_CHECK(got.size()==2*dv.size());
            for (size_t i=0;i<dv.size();++i) {
                P q=m.vertex(dv[i]);
                TASK_CHECK(std::abs(got[2*i]-3.0*q[1])<=1e-6);
                TASK_CHECK(std::abs(got[2*i+1]-7.0*q[2])<=1e-6);
            }
        }
    }
    return 0;
}

int attr_uv_validation_and_flags() {
    // wrong-length UV must be rejected before any edit
    {
        StitchTestMesh m; new_mesh(m);
        SimpleBox A=make_cube(m,0,1, 0,1,0,1, true,false);
        SimpleBox B=make_cube(m,1,2, 0,1,0,1, false,false);
        auto uv=m.request_halfface_property<std::vector<double>>("hf:uv");
        uv[A.iface[0]]={1.0,2.0,3.0};
        size_t nf=m.n_faces();
        bool threw=false;
        try { unstable::stitch_interfaces(m,A.iface,B.iface); }
        catch (const std::invalid_argument&) { threw=true; }
        TASK_CHECK(threw && m.n_faces()==nf);
    }
    // non-finite UV rejected
    {
        StitchTestMesh m; new_mesh(m);
        SimpleBox A=make_cube(m,0,1, 0,1,0,1, true,false);
        SimpleBox B=make_cube(m,1,2, 0,1,0,1, false,false);
        auto uv=m.request_halfface_property<std::vector<double>>("hf:uv");
        for (HFH h:A.iface) uv[h]={0,0, 1,0, 1,std::nan(""), 0,1, 0,0};
        bool threw=false;
        try { unstable::stitch_interfaces(m,A.iface,B.iface); }
        catch (const std::invalid_argument&) { threw=true; }
        TASK_CHECK(threw);
    }
    // missing kernel preconditions -> logic_error
    {
        StitchTestMesh m;
        m.enable_deferred_deletion(true);
        m.enable_bottom_up_incidences(false);
        SimpleBox A=make_cube(m,0,1, 0,1,0,1, true,false);
        SimpleBox B=make_cube(m,1,2, 0,1,0,1, false,false);
        bool threw=false;
        try { unstable::stitch_interfaces(m,A.iface,B.iface); }
        catch (const std::logic_error&) { threw=true; }
        TASK_CHECK(threw);
        m.enable_bottom_up_incidences(true);
    }
    // both empty -> empty result, no throw
    {
        StitchTestMesh m; new_mesh(m);
        auto rec=unstable::stitch_interfaces(m,{},{});
        TASK_CHECK(rec.empty());
    }
    return 0;
}

int attr_roundtrip_preserves_props() {
    StitchTestMesh m; new_mesh(m);
    SimpleBox A=make_cube(m,0,1, 0,1,0,1, true,false);
    SimpleBox B=make_cube(m,1,2, 0,1,0,1, false,true);
    auto mat=m.request_cell_property<int>("c:material");
    mat[A.cell]=17; mat[B.cell]=29; m.set_persistent(mat);
    auto uv=m.request_halfface_property<std::vector<double>>("hf:uv");
    for (HFH h:A.iface) {
        auto vs=m.get_halfface_vertices(h);
        std::vector<double> v;
        for (VH x:vs) { P q=m.vertex(x); v.push_back(q[1]); v.push_back(q[2]); }
        uv[h]=v;
    }
    for (HFH h:B.iface) {
        auto vs=m.get_halfface_vertices(h);
        std::vector<double> v;
        for (VH x:vs) { P q=m.vertex(x); v.push_back(2.0*q[1]); v.push_back(2.0*q[2]); }
        uv[h]=v;
    }
    m.set_persistent(uv);
    auto rec=unstable::stitch_interfaces(m,A.iface,B.iface);
    TASK_CHECK(rec.size()==4);
    StatusAttrib st(m); st.garbage_collection();
    std::string path=std::string(getenv("TMPDIR"))+"/ovm_attr.ovm";
    IO::FileManager fm;
    TASK_CHECK(fm.writeFile(path,m));
    StitchTestMesh m2; new_mesh(m2);
    TASK_CHECK(fm.readFile(path,m2,true,true));
    auto mat2=m2.request_cell_property<int>("c:material");
    auto uv2=m2.request_halfface_property<std::vector<double>>("hf:uv");
    int sum=0;
    for (size_t i=0;i<m2.n_cells();++i) sum+=mat2[CellHandle(int(i))];
    TASK_CHECK(sum==46);
    size_t nonempty=0;
    for (size_t i=0;i<m2.n_halffaces();++i)
        if (!uv2[HalfFaceHandle(int(i))].empty()) ++nonempty;
    TASK_CHECK(nonempty >= 4);
    return 0;
}

} // anonymous namespace

// --------------------------------------------------------------------------
// Registration
// --------------------------------------------------------------------------

const struct task_case task_cases[] = {
    {"overlay","crossing_diagonals",overlay_crossing_diagonals},
    {"overlay","center_fan_vs_coarse",overlay_center_fan},
    {"overlay","collinear_split_points",overlay_collinear_splits},
    {"overlay","hole_and_remote_component",overlay_hole_and_components},
    {"closure","edge_rings_and_cell_identity",closure_edge_rings_and_identity},
    {"closure","side_face_t_junction",closure_side_t_junction},
    {"closure","failure_then_retry",closure_failure_retry},
    {"closure","compress_roundtrip_restitch",closure_roundtrip_then_stitch},
    {"attributes","uv_interpolation_and_props",attr_uv_and_custom_props},
    {"attributes","uv_validation_and_preconditions",attr_uv_validation_and_flags},
    {"attributes","props_survive_ascii_roundtrip",attr_roundtrip_preserves_props},
};
const size_t task_case_count = sizeof(task_cases)/sizeof(task_cases[0]);
