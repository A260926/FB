#include "task_support/check.h"

#include <cinolib/surface_correspondence.h>

#include <array>
#include <cmath>
#include <functional>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <unordered_set>
#include <vector>

using namespace cinolib;

namespace
{

constexpr double TEST_EPS = 1e-9;

// deterministic LCG, so every run exercises exactly the same sample points
struct RNG
{
    uint64_t state;
    explicit RNG(uint64_t seed) : state(seed ? seed : 1) {}
    double next()
    {
        state = state*6364136223846793005ull + 1442695040888963407ull;
        return double((state >> 33) & 0xffffffffull) / double(1ull<<32);
    }
};

struct GridMesh
{
    std::vector<vec3d>             verts;
    std::vector<std::vector<uint>> polys;
};

// rectangular triangle grid with asymmetric coordinates
GridMesh make_grid(const uint nx, const uint ny,
                   const double sx, const double sy,
                   const std::function<vec3d(uint,uint,double,double)> & zfun)
{
    GridMesh g;
    for(uint y=0;y<ny;++y)
    for(uint x=0;x<nx;++x)
    {
        double X = sx*double(x)/double(nx-1);
        double Y = sy*double(y)/double(ny-1);
        g.verts.push_back(zfun(x,y,X,Y));
    }
    for(uint y=0;y+1<ny;++y)
    for(uint x=0;x+1<nx;++x)
    {
        uint a = x + nx*y;
        g.polys.push_back({a, a+1, a+nx+1});
        g.polys.push_back({a, a+nx+1, a+nx});
    }
    return g;
}

GridMesh flat_disk()
{
    return make_grid(7, 6, 1.3, 0.9,
                     [](uint,uint,double X,double Y){ return vec3d(X, Y, 0.0); });
}

GridMesh bent_patch()
{
    return make_grid(8, 5, 1.0, 1.0,
                     [](uint,uint,double X,double Y)
                     { return vec3d(X, Y, 0.6*std::sin(X*3.14159265358979) + 0.25*Y*Y); });
}

// flat grid with a square hole punched through the middle
GridMesh holed_patch()
{
    GridMesh g = make_grid(8, 8, 1.0, 1.0,
                           [](uint,uint,double X,double Y){ return vec3d(X,Y,0.0); });
    std::vector<std::vector<uint>> kept;
    for(const auto & t : g.polys)
    {
        double cx = 0.0, cy = 0.0;
        for(uint v : t) { cx += g.verts[v].x(); cy += g.verts[v].y(); }
        cx /= 3.0; cy /= 3.0;
        if(cx > 0.30 && cx < 0.70 && cy > 0.30 && cy < 0.70) continue;
        kept.push_back(t);
    }
    g.polys = kept;
    return g;
}

// closed, manifold latitude/longitude sphere with shared ring vertices.
// The bundled icosphere() only produces a watertight mesh at subdivision 0,
// so the closed-shell tests build their own guaranteed-closed triangulation.
Trimesh<> uv_sphere(const double radius, const uint nlon, const uint nlat,
                    const vec3d & center = vec3d(0.0,0.0,0.0))
{
    std::vector<vec3d> verts;
    std::vector<std::vector<uint>> polys;
    auto ring_vid = [nlon](uint ring, uint j)
                    { return 1 + (ring-1)*nlon + (j % nlon); };

    verts.push_back(center + vec3d(0.0,0.0,radius)); // north pole, id 0
    for(uint r=1; r<nlat; ++r)
    {
        double phi = M_PI * double(r)/double(nlat); // 0..pi
        for(uint j=0; j<nlon; ++j)
        {
            double theta = 2.0*M_PI * double(j)/double(nlon);
            vec3d p(radius*std::sin(phi)*std::cos(theta),
                    radius*std::sin(phi)*std::sin(theta),
                    radius*std::cos(phi));
            verts.push_back(center + p);
        }
    }
    uint south = uint(verts.size());
    verts.push_back(center + vec3d(0.0,0.0,-radius));

    for(uint j=0; j<nlon; ++j)
        polys.push_back({0, ring_vid(1,j), ring_vid(1,j+1)});
    for(uint r=1; r<nlat-1; ++r)
    {
        for(uint j=0; j<nlon; ++j)
        {
            uint a = ring_vid(r,j),   b = ring_vid(r,j+1);
            uint c = ring_vid(r+1,j), d = ring_vid(r+1,j+1);
            polys.push_back({a, c, d});
            polys.push_back({a, d, b});
        }
    }
    for(uint j=0; j<nlon; ++j)
        polys.push_back({south, ring_vid(nlat-1,j+1), ring_vid(nlat-1,j)});
    return Trimesh<>(verts, polys);
}

// two topologically independent shells placed very close in space
Trimesh<> near_shells(std::vector<uint> & shell0_faces)
{
    Trimesh<> a = uv_sphere(0.5, 14, 10);
    Trimesh<> base = uv_sphere(0.5, 14, 10, vec3d(0.0,0.0,0.02));
    uint nv = a.num_verts();
    uint nf = a.num_polys();

    std::vector<vec3d> all_v = a.vector_verts();
    for(uint v=0; v<base.num_verts(); ++v) all_v.push_back(base.vert(v));
    std::vector<std::vector<uint>> all_p = a.vector_polys();
    for(const auto & p : base.vector_polys())
        all_p.push_back({p[0]+nv, p[1]+nv, p[2]+nv});
    shell0_faces.clear();
    for(uint i=0;i<nf;++i) shell0_faces.push_back(i);
    return Trimesh<>(all_v, all_p);
}

Trimesh<> closed_sphere()
{
    return uv_sphere(1.0, 16, 12);
}

Trimesh<> to_trimesh(const GridMesh & g) { return Trimesh<>(g.verts, g.polys); }

struct Tri2
{
    double a[2], b[2], c[2];
};

double tri2_area(const Tri2 & t)
{
    return 0.5*((t.b[0]-t.a[0])*(t.c[1]-t.a[1]) -
                (t.b[1]-t.a[1])*(t.c[0]-t.a[0]));
}

bool bary2d(const double a[2], const double b[2], const double c[2],
            const double p[2], double w[3], double eps = 1e-12)
{
    double den = (b[0]-a[0])*(c[1]-a[1]) - (b[1]-a[1])*(c[0]-a[0]);
    if(std::fabs(den) < 1e-14) return false;
    w[0] = ((b[0]-p[0])*(c[1]-p[1]) - (b[1]-p[1])*(c[0]-p[0])) / den;
    w[1] = ((c[0]-p[0])*(a[1]-p[1]) - (c[1]-p[1])*(a[0]-p[0])) / den;
    w[2] = 1.0 - w[0] - w[1];
    return w[0] >= -eps && w[1] >= -eps && w[2] >= -eps;
}

bool segments_cross(const double a[2], const double b[2],
                    const double c[2], const double d[2])
{
    auto cross = [](const double u[2], const double v[2])
                 { return u[0]*v[1]-u[1]*v[0]; };
    double ab[2] = {b[0]-a[0], b[1]-a[1]};
    double ac[2] = {c[0]-a[0], c[1]-a[1]};
    double ad[2] = {d[0]-a[0], d[1]-a[1]};
    double cd[2] = {d[0]-c[0], d[1]-c[1]};
    double ca[2] = {a[0]-c[0], a[1]-c[1]};
    double cb[2] = {b[0]-c[0], b[1]-c[1]};
    double o1 = cross(ab,ac), o2 = cross(ab,ad);
    double o3 = cross(cd,ca), o4 = cross(cd,cb);
    auto sgn = [](double x,double y){ return (x>1e-12 && y<-1e-12)||(x<-1e-12 && y>1e-12); };
    return sgn(o1,o2) && sgn(o3,o4);
}

// A vertex counts as a genuine interior point only when it is a meaningful
// distance off every edge. Points within 1e-9 (the task's own surface
// tolerance) of an edge are boundary points shared by neighbouring patches,
// not overlaps. A real overlap would penetrate by an order-one fraction.
bool strict_inside(const Tri2 & t, const double p[2])
{
    double w[3];
    if(!bary2d(t.a,t.b,t.c,p,w,TEST_EPS)) return false;
    return w[0] > TEST_EPS && w[1] > TEST_EPS && w[2] > TEST_EPS;
}

// patches restricted to one face, expressed in that face's barycentric plane
std::vector<Tri2> face_patch_tris(const std::vector<CorrespondencePatch> & patches,
                                  const uint face, const bool source_side)
{
    std::vector<Tri2> out;
    for(const CorrespondencePatch & p : patches)
    {
        uint pf = source_side ? p.source_face : p.current_face;
        if(pf != face) continue;
        Tri2 t;
        for(uint k=0;k<3;++k)
        {
            const BarycentricVertex & bv = source_side ? p.source[k] : p.current[k];
            double * dst = (k==0)?t.a:(k==1?t.b:t.c);
            dst[0] = bv.w[0];
            dst[1] = bv.w[1];
        }
        out.push_back(t);
    }
    return out;
}

// independent per-face coverage: area sum, interior disjointness, edge cover
bool check_face_partition(const Trimesh<> & m,
                          const std::vector<CorrespondencePatch> & patches,
                          const bool source_side)
{
    for(uint face=0; face<m.num_polys(); ++face)
    {
        std::vector<Tri2> tris = face_patch_tris(patches, face, source_side);
        if(tris.empty()) return false;

        double area_sum = 0.0;
        for(const Tri2 & t : tris)
        {
            double a = tri2_area(t);
            if(a <= 1e-12) return false;           // positive area, no flips
            area_sum += a;
        }
        if(std::fabs(area_sum - 0.5) > 1e-8) return false; // no gap / overlap

        for(uint i=0;i<tris.size();++i)
        for(uint j=i+1;j<tris.size();++j)
        {
            const Tri2 & A = tris[i], & B = tris[j];
            const double * pa[3] = {A.a,A.b,A.c};
            const double * pb[3] = {B.a,B.b,B.c};
            for(uint e0=0;e0<3;++e0)
            for(uint e1=0;e1<3;++e1)
                if(segments_cross(pa[e0], pa[(e0+1)%3], pb[e1], pb[(e1+1)%3]))
                    return false;
            for(uint k=0;k<3;++k)
            {
                if(strict_inside(B, pa[k])) return false;
                if(strict_inside(A, pb[k])) return false;
            }
            double centroid[2] = {(A.a[0]+A.b[0]+A.c[0])/3.0,
                                  (A.a[1]+A.b[1]+A.c[1])/3.0};
            if(strict_inside(B, centroid)) return false;
        }

        // every edge of the face is fully covered by patch boundaries.
        // the standard barycentric triangle corners are (w0,w1) =
        // corner0 (1,0), corner1 (0,1), corner2 (0,0); edge e joins corner e
        // to corner (e+1)%3.
        const double corner_xy[3][2] = {{1.0,0.0},{0.0,1.0},{0.0,0.0}};
        for(uint e=0;e<3;++e)
        {
            const double * u0 = corner_xy[e];
            const double * u1 = corner_xy[(e+1)%3];
            for(uint s=1;s<=9;++s)
            {
                double t = double(s)/10.0;
                double q[2] = {u0[0]*(1.0-t)+u1[0]*t, u0[1]*(1.0-t)+u1[1]*t};
                bool covered = false;
                for(const Tri2 & tr : tris)
                {
                    double w[3];
                    if(bary2d(tr.a,tr.b,tr.c,q,w)) { covered = true; break; }
                }
                if(!covered) return false;
            }
        }
    }
    return true;
}

// both sides of every patch: positive area and consistent orientation
bool check_patch_orientation(const SurfaceCorrespondence & sc)
{
    const Trimesh<> & src = sc.source_mesh();
    const Trimesh<> & cur = sc.mesh();
    for(const CorrespondencePatch & p : sc.patches())
    {
        vec3d s[3], c[3];
        for(uint k=0;k<3;++k)
        {
            s[k] = src.poly_sample_at(p.source_face, p.source[k].w);
            c[k] = cur.poly_sample_at(p.current_face, p.current[k].w);
        }
        if(triangle_area(s[0],s[1],s[2]) <= 1e-14) return false;
        if(triangle_area(c[0],c[1],c[2]) <= 1e-14) return false;
        if(triangle_normal(s[0],s[1],s[2]).dot(src.poly_data(p.source_face).normal) <= 0.0)
            return false;
        if(triangle_normal(c[0],c[1],c[2]).dot(cur.poly_data(p.current_face).normal) <= 0.0)
            return false;
    }
    return true;
}

// dense current faces are all referenced, source ids stay in construction range
bool check_dense_coverage(const SurfaceCorrespondence & sc)
{
    std::vector<char> hit_cur(sc.mesh().num_polys(), false);
    std::vector<char> hit_src(sc.source_mesh().num_polys(), false);
    for(const CorrespondencePatch & p : sc.patches())
    {
        if(p.current_face >= sc.mesh().num_polys()) return false;
        if(p.source_face  >= sc.source_mesh().num_polys()) return false;
        hit_cur[p.current_face] = true;
        hit_src[p.source_face]  = true;
    }
    for(char b : hit_cur) if(!b) return false;
    for(char b : hit_src) if(!b) return false;
    return true;
}

vec3d sample_location(const Trimesh<> & m, const SurfaceLocation & loc)
{
    return m.poly_sample_at(loc.face, loc.bary);
}

// random interior samples + boundary points, round trips in both directions
bool check_round_trips(const SurfaceCorrespondence & sc, uint64_t seed)
{
    const Trimesh<> & src = sc.source_mesh();
    const Trimesh<> & cur = sc.mesh();
    RNG rng(seed);

    for(uint face=0; face<src.num_polys(); ++face)
    {
        std::vector<std::array<double,3>> queries;
        for(uint k=0;k<8;++k)
        {
            double a = rng.next(), b = rng.next(), c = rng.next();
            double s = a+b+c;
            queries.push_back({a/s,b/s,c/s});
        }
        queries.push_back({1.0,0.0,0.0});
        queries.push_back({0.0,1.0,0.0});
        queries.push_back({0.0,0.0,1.0});
        queries.push_back({0.5,0.5,0.0});
        queries.push_back({0.5,0.0,0.5});
        queries.push_back({0.0,0.5,0.5});

        for(const auto & q : queries)
        {
            vec3d p0 = src.poly_sample_at(face, q.data());
            SurfaceLocation fwd = sc.toCurrent(face, q.data());
            if(fwd.face >= cur.num_polys()) return false;
            vec3d p1 = sample_location(cur, fwd);
            SurfaceLocation back = sc.toSource(fwd.face, fwd.bary);
            vec3d p2 = sample_location(src, back);
            if((p0-p2).norm() > TEST_EPS) return false;
            SurfaceLocation fwd2 = sc.toCurrent(back.face, back.bary);
            vec3d p3 = sample_location(cur, fwd2);
            if((p1-p3).norm() > TEST_EPS) return false;
        }
    }

    // reverse direction: samples generated on current faces. The two LOD
    // meshes are geometrically different (collapses move vertices), so the
    // inverse check is done back on the CURRENT mesh: toCurrent(toSource(y))
    // must reproduce the same current surface point y.
    RNG rng2(seed ^ 0x9e3779b97f4a7c15ull);
    for(uint face=0; face<cur.num_polys(); ++face)
    {
        for(uint k=0;k<5;++k)
        {
            double a = rng2.next(), b = rng2.next(), c = rng2.next();
            double s = a+b+c;
            double q[3] = {a/s,b/s,c/s};
            vec3d p0 = cur.poly_sample_at(face, q);
            SurfaceLocation back = sc.toSource(face, q);
            if(back.face >= src.num_polys()) return false;
            SurfaceLocation fwd = sc.toCurrent(back.face, back.bary);
            vec3d p2 = sample_location(cur, fwd);
            if((p0-p2).norm() > TEST_EPS) return false;
        }
    }
    return true;
}

// edge points expressed from either incident face resolve identically
bool check_edge_canonicalization(const SurfaceCorrespondence & sc)
{
    const Trimesh<> & cur = sc.mesh();
    for(uint e=0; e<cur.num_edges(); ++e)
    {
        if(cur.edge_is_boundary(e)) continue;
        if(cur.adj_e2p(e).size() != 2) continue;
        uint f0 = cur.adj_e2p(e)[0], f1 = cur.adj_e2p(e)[1];
        uint v0 = cur.edge_vert_id(e,0), v1 = cur.edge_vert_id(e,1);

        auto edge_bary = [&](uint f)
        {
            double w[3] = {0.0,0.0,0.0};
            for(uint k=0;k<3;++k)
            {
                uint vid = cur.poly_vert_id(f,k);
                if(vid==v0) w[k] += 0.5;
                if(vid==v1) w[k] += 0.5;
            }
            return std::array<double,3>{w[0],w[1],w[2]};
        };
        auto q0 = edge_bary(f0), q1 = edge_bary(f1);
        SurfaceLocation a = sc.toSource(f0, q0.data());
        SurfaceLocation b = sc.toSource(f1, q1.data());
        if(a.face != b.face) return false;
        vec3d pa = sc.source_mesh().poly_sample_at(a.face, a.bary);
        vec3d pb = sc.source_mesh().poly_sample_at(b.face, b.bary);
        if((pa-pb).norm() > TEST_EPS) return false;
    }
    return true;
}

bool full_verification(const SurfaceCorrespondence & sc, uint64_t seed)
{
    auto patches = sc.patches();
    if(patches.empty()) return false;
    if(!check_face_partition(sc.source_mesh(), patches, true))  return false;
    if(!check_face_partition(sc.mesh(),         patches, false)) return false;
    if(!check_patch_orientation(sc)) return false;
    if(!check_dense_coverage(sc))    return false;
    if(!check_round_trips(sc, seed)) return false;
    if(!check_edge_canonicalization(sc)) return false;
    return true;
}

// run successful collapses on interior edges only, returns number performed
uint reduce(SurfaceCorrespondence & sc, uint target_steps, double lambda = 0.5)
{
    uint done = 0;
    for(uint guard=0; guard<10000 && done<target_steps; ++guard)
    {
        bool progressed = false;
        for(uint e=0; e<sc.mesh().num_edges(); ++e)
        {
            if(sc.mesh().edge_is_incident_to_boundary(e)) continue;
            uint before = sc.mesh().num_polys();
            if(sc.collapse(e, lambda))
            {
                if(sc.mesh().num_polys() != before-2) return done;
                ++done;
                progressed = true;
                break;
            }
        }
        if(!progressed) break;
    }
    return done;
}

// find at least one interior edge that the geometry/topology admission rejects
int find_rejected_edge(const SurfaceCorrespondence & sc)
{
    for(uint e=0; e<sc.mesh().num_edges(); ++e)
    {
        if(sc.mesh().edge_is_incident_to_boundary(e)) continue;
        SurfaceCorrespondence probe = sc;
        if(!probe.collapse(e, 0.5)) return int(e);
    }
    return -1;
}

//::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::
// maps group: construction and local bijection on every mesh family
//::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

int maps_flat_disk()
{
    SurfaceCorrespondence sc(to_trimesh(flat_disk()));
    TASK_CHECK(sc.num_source_faces() == sc.mesh().num_polys());
    TASK_CHECK(full_verification(sc, 11));
    TASK_CHECK(reduce(sc, 4) == 4);
    TASK_CHECK(full_verification(sc, 12));
    return 0;
}

int maps_bent_patch()
{
    SurfaceCorrespondence sc(to_trimesh(bent_patch()));
    TASK_CHECK(full_verification(sc, 21));
    TASK_CHECK(reduce(sc, 5) == 5);
    TASK_CHECK(full_verification(sc, 22));
    return 0;
}

int maps_closed_sphere()
{
    SurfaceCorrespondence sc(closed_sphere());
    TASK_CHECK(full_verification(sc, 31));
    TASK_CHECK(reduce(sc, 6) == 6);
    TASK_CHECK(full_verification(sc, 32));
    return 0;
}

int maps_holed_patch()
{
    SurfaceCorrespondence sc(to_trimesh(holed_patch()));
    TASK_CHECK(full_verification(sc, 41));
    TASK_CHECK(reduce(sc, 4) == 4);
    TASK_CHECK(full_verification(sc, 42));
    return 0;
}

int maps_near_shells_stay_independent()
{
    std::vector<uint> shell0;
    Trimesh<> m = near_shells(shell0);
    uint nf_per_shell = uint(shell0.size());
    SurfaceCorrespondence sc(m);
    TASK_CHECK(reduce(sc, 5) == 5);
    TASK_CHECK(full_verification(sc, 51));

    std::set<uint> shell0_set(shell0.begin(), shell0.end());

    // the correspondence is purely topological: a point painted on shell 0
    // must round-trip back onto a shell-0 source face, never onto shell 1,
    // even though the two shells occupy overlapping spatial regions.
    for(uint sf : shell0)
    {
        double q[3] = {0.34, 0.33, 0.33};
        SurfaceLocation fwd = sc.toCurrent(sf, q);
        SurfaceLocation back = sc.toSource(fwd.face, fwd.bary);
        TASK_CHECK(shell0_set.count(back.face) > 0);
    }

    // the two shells remain independent components: the dense current faces
    // reachable from each source shell form disjoint sets
    std::set<uint> cur_shell0, cur_shell1;
    for(const CorrespondencePatch & p : sc.patches())
    {
        if(shell0_set.count(p.source_face)) cur_shell0.insert(p.current_face);
        else                                 cur_shell1.insert(p.current_face);
    }
    uint overlap = 0;
    for(uint f : cur_shell0) if(cur_shell1.count(f)) ++overlap;
    TASK_CHECK(overlap == 0);
    TASK_CHECK(!cur_shell0.empty() && !cur_shell1.empty());
    TASK_CHECK(sc.num_source_faces() == 2*nf_per_shell);
    return 0;
}

//::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::
// composition group: repeated neighboring collapses keep growing patches
//::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

int composition_grows_local_patches()
{
    SurfaceCorrespondence sc(to_trimesh(bent_patch()));
    TASK_CHECK(full_verification(sc, 61));

    std::vector<uint> target_faces;
    for(uint e=0; e<sc.mesh().num_edges() && target_faces.size()<3; ++e)
    {
        if(sc.mesh().edge_is_incident_to_boundary(e)) continue;
        for(uint f : sc.mesh().adj_e2p(e)) target_faces.push_back(f);
    }
    std::sort(target_faces.begin(), target_faces.end());
    target_faces.erase(std::unique(target_faces.begin(), target_faces.end()),
                       target_faces.end());

    auto patch_signature = [&](uint sf)
    {
        std::ostringstream os;
        for(const CorrespondencePatch & p : sc.patches())
        {
            if(p.source_face != sf) continue;
            os << p.current_face << ";";
            for(uint k=0;k<3;++k)
                for(uint j=0;j<3;++j) os << p.source[k].w[j] << ",";
            os << "|";
        }
        return os.str();
    };

    std::vector<std::string> before;
    for(uint sf : target_faces) before.push_back(patch_signature(sf));

    TASK_CHECK(reduce(sc, 5) == 5);
    TASK_CHECK(full_verification(sc, 62));

    bool changed = false;
    for(uint i=0;i<target_faces.size();++i)
        if(patch_signature(target_faces[i]) != before[i]) changed = true;
    TASK_CHECK(changed);

    // patches are composited straight onto the original source faces
    for(const CorrespondencePatch & p : sc.patches())
        TASK_CHECK(p.source_face < sc.num_source_faces());
    return 0;
}

int composition_chain_on_flat_disk()
{
    SurfaceCorrespondence sc(to_trimesh(flat_disk()));
    uint faces0 = sc.mesh().num_polys();
    for(uint step=0; step<6; ++step)
    {
        TASK_CHECK(reduce(sc, 1) == 1);
        TASK_CHECK(full_verification(sc, 70 + step));
    }
    TASK_CHECK(sc.mesh().num_polys() == faces0 - 12);
    return 0;
}

//::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::
// compaction group: non-tail faces/verts get removed and ids stay dense
//::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

int compaction_removes_middle_ids()
{
    SurfaceCorrespondence sc(to_trimesh(flat_disk()));
    uint initial_faces = sc.mesh().num_polys();

    uint removed_middle = 0;
    for(uint step=0; step<5; ++step)
    {
        bool did = false;
        for(uint e=0; e<sc.mesh().num_edges(); ++e)
        {
            if(sc.mesh().edge_is_incident_to_boundary(e)) continue;
            // pick an edge well inside the dense id range so removal compacts
            if(uint(sc.mesh().adj_e2p(e).front()) > initial_faces/2) continue;
            if(sc.collapse(e, 0.5)) { did = true; break; }
        }
        TASK_CHECK(did);
        TASK_CHECK(full_verification(sc, 80 + step));
        ++removed_middle;
    }
    TASK_CHECK(removed_middle == 5);
    TASK_CHECK(sc.mesh().num_polys() == initial_faces - 10);

    // every dense current id is reachable and carries valid corners
    for(uint f=0; f<sc.mesh().num_polys(); ++f)
    {
        auto ids = sc.mesh().poly_verts_id(f);
        TASK_CHECK(ids.size() == 3);
        for(uint v : ids) TASK_CHECK(v < sc.mesh().num_verts());
        TASK_CHECK(sc.mesh().poly_area(f) > 0.0);
    }
    TASK_CHECK(check_dense_coverage(sc));
    return 0;
}

int compaction_matches_untracked_mesh()
{
    GridMesh g = flat_disk();
    SurfaceCorrespondence sc(to_trimesh(g));
    Trimesh<> ref(g.verts, g.polys);

    for(uint step=0; step<5; ++step)
    {
        int chosen = -1;
        for(uint e=0; e<sc.mesh().num_edges(); ++e)
        {
            if(sc.mesh().edge_is_incident_to_boundary(e)) continue;
            if(sc.collapse(e, 0.5)) { chosen = int(e); break; }
        }
        TASK_CHECK(chosen >= 0);
        TASK_CHECK(ref.edge_collapse(uint(chosen), 0.5) >= 0);
        TASK_CHECK(ref.num_polys() == sc.mesh().num_polys());
        TASK_CHECK(ref.num_verts() == sc.mesh().num_verts());
    }
    // geometry of the reduced mesh is exactly the stock collapse result
    for(uint f=0; f<ref.num_polys(); ++f)
    {
        TASK_CHECK(std::fabs(ref.poly_area(f) - sc.mesh().poly_area(f)) < 1e-12);
        auto a = ref.poly_verts_id(f), b = sc.mesh().poly_verts_id(f);
        for(uint k=0;k<3;++k)
            TASK_CHECK((ref.poly_vert(f,k) - sc.mesh().poly_vert(f,k)).norm() < 1e-12);
        (void)a; (void)b;
    }
    return 0;
}

//::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::
// rejection group: bad args throw, admissible failures leave state intact
//::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

int rejection_bad_arguments_throw()
{
    SurfaceCorrespondence sc(to_trimesh(flat_disk()));
    bool threw = false;
    try { sc.collapse(sc.mesh().num_edges(), 0.5); }
    catch(const std::invalid_argument &) { threw = true; }
    TASK_CHECK(threw);

    for(double bad : {-0.1, 1.1, std::nan("")})
    {
        threw = false;
        try { sc.collapse(0, bad); }
        catch(const std::invalid_argument &) { threw = true; }
        TASK_CHECK(threw);
    }

    double good[3] = {0.34,0.33,0.33};
    threw = false;
    try { sc.toCurrent(sc.num_source_faces(), good); }
    catch(const std::invalid_argument &) { threw = true; }
    TASK_CHECK(threw);

    threw = false;
    try { sc.toSource(sc.mesh().num_polys(), good); }
    catch(const std::invalid_argument &) { threw = true; }
    TASK_CHECK(threw);

    double bad_bary[3][3] = {{0.5,0.6,0.0}, {-0.2,0.6,0.6}, {std::nan(""),0.5,0.5}};
    for(auto & q : bad_bary)
    {
        threw = false;
        try { sc.toCurrent(0, q); }
        catch(const std::invalid_argument &) { threw = true; }
        TASK_CHECK(threw);
    }
    return 0;
}

int rejection_leaves_state_untouched()
{
    // strongly folded grid: interior collapses that would flip are rejected
    GridMesh g = make_grid(9, 9, 1.0, 1.0,
                           [](uint,uint,double X,double Y)
                           { return vec3d(X, Y, 0.8*std::sin(8.0*X)*std::sin(8.0*Y)); });
    SurfaceCorrespondence sc(to_trimesh(g));
    TASK_CHECK(full_verification(sc, 91));

    int bad_edge = find_rejected_edge(sc);
    TASK_CHECK(bad_edge >= 0);

    auto snapshot = [&]()
    {
        std::ostringstream os;
        os << sc.mesh().num_polys() << "/" << sc.mesh().num_verts() << "/";
        for(const auto & p : sc.patches())
        {
            os << p.source_face << "," << p.current_face << ";";
            for(uint k=0;k<3;++k)
                os << p.source[k].w[0] << p.current[k].w[2] << ",";
        }
        return os.str();
    };
    std::string before = snapshot();
    TASK_CHECK(!sc.collapse(uint(bad_edge), 0.5));
    TASK_CHECK(snapshot() == before);
    TASK_CHECK(full_verification(sc, 92));

    // boundary edges are always refused and never move the mesh
    uint boundary_edge = 0;
    for(uint e=0;e<sc.mesh().num_edges();++e)
        if(sc.mesh().edge_is_incident_to_boundary(e)) { boundary_edge = e; break; }
    TASK_CHECK(!sc.collapse(boundary_edge, 0.5));
    TASK_CHECK(snapshot() == before);
    return 0;
}

int rejection_then_continue_matches_control()
{
    GridMesh g = make_grid(9, 9, 1.0, 1.0,
                           [](uint,uint,double X,double Y)
                           { return vec3d(X, Y, 0.7*std::sin(9.0*X)*std::cos(8.0*Y)); });
    SurfaceCorrespondence sc(to_trimesh(g));
    SurfaceCorrespondence control(to_trimesh(g));

    int bad_edge = find_rejected_edge(sc);
    TASK_CHECK(bad_edge >= 0);
    TASK_CHECK(!sc.collapse(uint(bad_edge), 0.5));

    // same successful sequence on both sessions
    for(uint step=0; step<5; ++step)
    {
        TASK_CHECK(reduce(sc, 1) == 1);
        TASK_CHECK(reduce(control, 1) == 1);
    }
    TASK_CHECK(sc.mesh().num_polys() == control.mesh().num_polys());
    TASK_CHECK(sc.mesh().num_verts() == control.mesh().num_verts());
    TASK_CHECK(full_verification(sc, 93));
    TASK_CHECK(full_verification(control, 94));

    // identical answers for identical painted points
    RNG rng(12345);
    for(uint sf=0; sf<sc.num_source_faces(); ++sf)
    {
        double a=rng.next(), b=rng.next(), c=rng.next(), s=a+b+c;
        double q[3] = {a/s,b/s,c/s};
        SurfaceLocation la = sc.toCurrent(sf, q);
        SurfaceLocation lb = control.toCurrent(sf, q);
        vec3d pa = sc.mesh().poly_sample_at(la.face, la.bary);
        vec3d pb = control.mesh().poly_sample_at(lb.face, lb.bary);
        TASK_CHECK((pa-pb).norm() < TEST_EPS);
    }
    return 0;
}

} // anonymous namespace

// task_case entries need external linkage for the C driver, so they live
// outside the anonymous namespace while referencing the helpers above.
extern const struct task_case task_cases[] = {
    {"maps",        "flat_disk",                    maps_flat_disk},
    {"maps",        "bent_patch",                   maps_bent_patch},
    {"maps",        "closed_sphere",                maps_closed_sphere},
    {"maps",        "holed_patch",                  maps_holed_patch},
    {"maps",        "near_shells_independent",      maps_near_shells_stay_independent},
    {"composition", "patches_grow_locally",         composition_grows_local_patches},
    {"composition", "chain_of_collapses",           composition_chain_on_flat_disk},
    {"compaction",  "middle_ids_compacted",         compaction_removes_middle_ids},
    {"compaction",  "tracked_mesh_matches_stock",   compaction_matches_untracked_mesh},
    {"rejection",   "bad_arguments_throw",          rejection_bad_arguments_throw},
    {"rejection",   "failed_collapse_untouched",    rejection_leaves_state_untouched},
    {"rejection",   "continue_after_rejection",     rejection_then_continue_matches_control},
};

const size_t task_case_count = sizeof(task_cases)/sizeof(task_cases[0]);
