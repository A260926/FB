/********************************************************************************
*  This file is part of CinoLib                                                 *
*  Copyright(C) 2016: Marco Livesu                                              *
*                                                                               *
*  The MIT License                                                              *
*                                                                               *
*  Permission is hereby granted, free of charge, to any person obtaining a      *
*  copy of this software and associated documentation files (the "Software"),   *
*  to deal in the Software without restriction, including without limitation    *
*  the rights to use, copy, modify, merge, publish, distribute, sublicense,     *
*  and/or sell copies of the Software, and to permit persons to whom the        *
*  Software is furnished to do so, subject to the following conditions:         *
*                                                                               *
*  The above copyright notice and this permission notice shall be included in   *
*  all copies or substantial portions of the Software.                          *
*                                                                               *
*  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR   *
*  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,     *
*  FITNESS FOR A PARTICULAR PURPOSE AND NON INFRINGEMENT. IN NO EVENT SHALL THE *
*  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER       *
*  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING      *
*  FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS *
*  IN THE SOFTWARE.                                                             *
*********************************************************************************/
#include <cinolib/surface_correspondence.h>

#include <Eigen/Dense>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numeric>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace cinolib
{

namespace
{

constexpr double BARY_EPS    = 1e-12;
constexpr double PLANAR_EPS  = 1e-13;
constexpr double OVERLAY_EPS = 1e-12;

struct V2
{
    double x = 0.0, y = 0.0;
};

inline V2 operator+(const V2 & a, const V2 & b) { return {a.x+b.x, a.y+b.y}; }
inline V2 operator-(const V2 & a, const V2 & b) { return {a.x-b.x, a.y-b.y}; }
inline V2 operator*(const V2 & a, const double s) { return {a.x*s, a.y*s}; }

inline double cross2(const V2 & a, const V2 & b) { return a.x*b.y - a.y*b.x; }
inline double dot2  (const V2 & a, const V2 & b) { return a.x*b.x + a.y*b.y; }

inline double signed_area(const V2 & a, const V2 & b, const V2 & c)
{
    return 0.5 * cross2(b-a, c-a);
}

inline bool is_finite(const V2 & p) { return std::isfinite(p.x) && std::isfinite(p.y); }

// barycentric coords of p w.r.t. triangle (a,b,c); false if degenerate
inline bool bary2(const V2 & a, const V2 & b, const V2 & c,
                  const V2 & p, double w[3], const double eps = PLANAR_EPS)
{
    double area2 = cross2(b-a, c-a);
    if(std::fabs(area2) < PLANAR_EPS) return false;
    w[0] = cross2(b-p, c-p) / area2;
    w[1] = cross2(c-p, a-p) / area2;
    w[2] = 1.0 - w[0] - w[1];
    return w[0] >= -eps && w[1] >= -eps && w[2] >= -eps;
}

// Sutherland-Hodgman: clip subject triangle by convex CCW clip triangle
std::vector<V2> clip_triangle(const V2 s[3], const V2 c[3])
{
    std::vector<V2> out(s, s+3);
    for(int e=0; e<3 && !out.empty(); ++e)
    {
        const V2 & la = c[e];
        const V2 & lb = c[(e+1)%3];
        V2 edge = lb - la;
        std::vector<V2> in = out;
        out.clear();
        V2 prev = in.back();
        bool prev_inside = cross2(edge, prev-la) >= -OVERLAY_EPS;
        for(const V2 & cur : in)
        {
            bool cur_inside = cross2(edge, cur-la) >= -OVERLAY_EPS;
            if(cur_inside != prev_inside)
            {
                V2 d = cur - prev;
                double den = cross2(edge, d);
                // cross(edge, (prev-la) + t d) = 0  =>  t = -cross(edge,prev-la)/cross(edge,d)
                double t = (std::fabs(den) < PLANAR_EPS) ? 0.0
                                                          : -cross2(edge, prev-la) / den;
                t = std::min(1.0, std::max(0.0, t));
                out.push_back(prev + d*t);
            }
            if(cur_inside) out.push_back(cur);
            prev = cur;
            prev_inside = cur_inside;
        }
    }
    std::vector<V2> dedup;
    for(const V2 & p : out)
    {
        if(dedup.empty() || dot2(dedup.back()-p, dedup.back()-p) > OVERLAY_EPS*OVERLAY_EPS)
            dedup.push_back(p);
    }
    if(dedup.size() > 2 &&
       dot2(dedup.front()-dedup.back(), dedup.front()-dedup.back()) <= OVERLAY_EPS*OVERLAY_EPS)
        dedup.pop_back();
    return dedup;
}

inline bool bbox_overlap(const V2 a[3], const V2 b[3])
{
    double aminx = std::min({a[0].x,a[1].x,a[2].x}) - OVERLAY_EPS;
    double amaxx = std::max({a[0].x,a[1].x,a[2].x}) + OVERLAY_EPS;
    double aminy = std::min({a[0].y,a[1].y,a[2].y}) - OVERLAY_EPS;
    double amaxy = std::max({a[0].y,a[1].y,a[2].y}) + OVERLAY_EPS;
    double bminx = std::min({b[0].x,b[1].x,b[2].x});
    double bmaxx = std::max({b[0].x,b[1].x,b[2].x});
    double bminy = std::min({b[0].y,b[1].y,b[2].y});
    double bmaxy = std::max({b[0].y,b[1].y,b[2].y});
    return !(bmaxx < aminx || bminx > amaxx || bmaxy < aminy || bminy > amaxy);
}

struct PlanarMesh
{
    std::vector<V2>                xy;
    std::vector<std::array<uint,3>> tris;
};

// uniform-weight harmonic embedding into the disk. Boundary verts are fixed,
// interior verts solve the combinatorial Laplace equation (Tutte/Floater).
bool embed_disk(const std::vector<std::array<uint,3>> & local_tris,
                const std::vector<uint>               & boundary_local,
                const std::vector<V2>                 & boundary_xy,
                const uint                              n_local,
                PlanarMesh                            & out)
{
    out.xy.assign(n_local, V2{0.0,0.0});
    out.tris = local_tris;

    std::vector<char> is_boundary(n_local, false);
    for(uint i=0; i<boundary_local.size(); ++i)
    {
        is_boundary[boundary_local[i]] = true;
        out.xy[boundary_local[i]]      = boundary_xy[i];
    }

    std::vector<std::vector<uint>> adj(n_local);
    for(const auto & t : local_tris)
    {
        for(uint i=0;i<3;++i)
        for(uint j=i+1;j<3;++j)
        {
            adj[t[i]].push_back(t[j]);
            adj[t[j]].push_back(t[i]);
        }
    }
    for(auto & a : adj)
    {
        std::sort(a.begin(), a.end());
        a.erase(std::unique(a.begin(), a.end()), a.end());
    }

    std::vector<uint> interior;
    for(uint i=0;i<n_local;++i) if(!is_boundary[i]) interior.push_back(i);
    if(interior.empty()) return false;

    std::unordered_map<uint,uint> row;
    for(uint i=0;i<interior.size();++i) row[interior[i]] = i;

    uint n = uint(interior.size());
    Eigen::MatrixXd L   = Eigen::MatrixXd::Zero(n,n);
    Eigen::MatrixXd rhs = Eigen::MatrixXd::Zero(n,2);

    for(uint i=0;i<n;++i)
    {
        uint vid = interior[i];
        L(i,i) = double(adj[vid].size());
        for(uint nbr : adj[vid])
        {
            if(is_boundary[nbr])
            {
                rhs(i,0) += out.xy[nbr].x;
                rhs(i,1) += out.xy[nbr].y;
            }
            else
            {
                auto it = row.find(nbr);
                if(it == row.end()) return false;
                L(i,it->second) -= 1.0;
            }
        }
    }

    Eigen::LDLT<Eigen::MatrixXd> solver(L);
    if(solver.info() != Eigen::Success) return false;
    Eigen::MatrixXd sol = solver.solve(rhs);
    if(!sol.allFinite()) return false;

    for(uint i=0;i<n;++i)
    {
        out.xy[interior[i]] = {sol(i,0), sol(i,1)};
        if(!is_finite(out.xy[interior[i]])) return false;
    }
    return true;
}

bool segments_cross(const V2 & a, const V2 & b, const V2 & c, const V2 & d)
{
    double o1 = cross2(b-a, c-a);
    double o2 = cross2(b-a, d-a);
    double o3 = cross2(d-c, a-c);
    double o4 = cross2(d-c, b-c);
    auto strict = [](double x, double y){ return (x>PLANAR_EPS && y<-PLANAR_EPS) ||
                                                 (x<-PLANAR_EPS && y>PLANAR_EPS); };
    return strict(o1,o2) && strict(o3,o4);
}

// positive area, full disk coverage and no crossing interior edges
bool valid_planar_mesh(const PlanarMesh & pm,
                       const std::vector<uint> & boundary_local,
                       const std::vector<V2>   & boundary_xy)
{
    double tri_area = 0.0;
    for(const auto & t : pm.tris)
    {
        double a = signed_area(pm.xy[t[0]], pm.xy[t[1]], pm.xy[t[2]]);
        if(a <= PLANAR_EPS) return false;
        tri_area += a;
    }

    double poly_area = 0.0;
    for(uint i=0;i<boundary_xy.size();++i)
        poly_area += 0.5 * cross2(boundary_xy[i], boundary_xy[(i+1)%boundary_xy.size()]);
    if(poly_area <= PLANAR_EPS) return false;
    if(std::fabs(tri_area-poly_area) > 1e-9 * std::max(1.0, poly_area)) return false;

    std::unordered_set<uint> bset(boundary_local.begin(), boundary_local.end());
    std::map<std::pair<uint,uint>, uint> edge_count;
    for(const auto & t : pm.tris)
        for(uint i=0;i<3;++i)
        {
            uint a = t[i], b = t[(i+1)%3];
            edge_count[{std::min(a,b), std::max(a,b)}]++;
        }
    std::vector<std::pair<V2,V2>> segs;
    for(const auto & e : edge_count)
    {
        if(bset.count(e.first.first) && bset.count(e.first.second)) continue;
        segs.push_back({pm.xy[e.first.first], pm.xy[e.first.second]});
    }
    for(uint i=0;i<segs.size();++i)
    for(uint j=i+1;j<segs.size();++j)
        if(segments_cross(segs[i].first, segs[i].second, segs[j].first, segs[j].second))
            return false;
    return true;
}

// Replay one ordered rewrite stream. Element labels are stable identities:
// elements alive when the call starts carry labels 0..n_before-1, every ADD
// introduces the next label. Returns label -> dense slot after the call, or
// -1 when the label died.
std::vector<int> replay_events(const std::vector<MeshEditEvent> & events,
                               const uint n_before)
{
    std::vector<int> slot(n_before);
    std::iota(slot.begin(), slot.end(), 0);
    uint next_label = n_before;
    std::vector<char> dead;

    auto ensure = [&](uint s)
    {
        while(slot.size() <= s) slot.push_back(-1);
        while(dead.size() <= next_label) dead.push_back(false);
    };
    ensure(0);

    for(const MeshEditEvent & e : events)
    {
        if(e.kind == MEE_ADD)
        {
            ensure(e.to);
            slot[e.to] = int(next_label);
            dead.push_back(false);
            ++next_label;
        }
        else if(e.kind == MEE_REMOVE)
        {
            if(e.from >= slot.size() || slot[e.from] < 0) return {};
            dead[slot[e.from]] = true;
        }
        else // SWAP
        {
            ensure(std::max(e.from, e.to));
            std::swap(slot[e.from], slot[e.to]);
        }
    }

    std::vector<int> label_to_slot(next_label, -1);
    for(uint s=0; s<slot.size(); ++s)
    {
        if(slot[s] >= 0 && !dead[slot[s]]) label_to_slot[slot[s]] = int(s);
    }
    return label_to_slot;
}

void snap_bary(double w[3])
{
    for(uint k=0;k<3;++k) if(std::fabs(w[k]) <= BARY_EPS) w[k] = 0.0;
    double s = w[0]+w[1]+w[2];
    if(std::fabs(s) > 0.0) for(uint k=0;k<3;++k) w[k] /= s;
}

// overlay arithmetic leaves sub-1e-10 residuals on weights that are meant to
// be exactly zero (points resting on a patch boundary). Snap them so stored
// patch edges coincide exactly with the face's barycentric edges.
void clean_bary(double w[3])
{
    constexpr double CLEAN_EPS = 1e-10;
    for(uint k=0;k<3;++k) if(std::fabs(w[k]) <= CLEAN_EPS) w[k] = 0.0;
    double s = w[0]+w[1]+w[2];
    if(std::fabs(s) > 0.0) for(uint k=0;k<3;++k) w[k] /= s;
}

// containment inside a patch triangle expressed in the unit barycentric
// triangle. The partition is exact by construction, so a query resting on a
// patch boundary may land a few ulps outside; accept such points and snap the
// tiny negatives away. Returns the (snap-normalized) weights in `out`.
bool contain_bary(const V2 & a, const V2 & b, const V2 & c,
                  const V2 & q, double out[3])
{
    constexpr double CONTAIN_EPS = 1e-10;
    double area2 = cross2(b-a, c-a);
    if(std::fabs(area2) < PLANAR_EPS) return false;
    double w[3];
    w[0] = cross2(b-q, c-q) / area2;
    w[1] = cross2(c-q, a-q) / area2;
    w[2] = 1.0 - w[0] - w[1];
    double worst = 0.0;
    for(uint k=0;k<3;++k) worst = std::min(worst, w[k]);
    if(worst < -CONTAIN_EPS) return false;
    for(uint k=0;k<3;++k) if(w[k] < 0.0) w[k] = 0.0;
    double s = w[0]+w[1]+w[2];
    if(std::fabs(s) < PLANAR_EPS) return false;
    for(uint k=0;k<3;++k) out[k] = w[k]/s;
    return true;
}

} // anonymous namespace

//::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

SurfaceCorrespondence::SurfaceCorrespondence(const Trimesh<> & source)
{
    std::vector<vec3d>             verts = source.vector_verts();
    std::vector<std::vector<uint>> polys = source.vector_polys();

    for(const vec3d & v : verts)
    {
        if(!std::isfinite(v.x()) || !std::isfinite(v.y()) || !std::isfinite(v.z()))
            throw std::invalid_argument("SurfaceCorrespondence: non-finite coordinates");
    }
    for(const auto & p : polys)
    {
        if(p.size() != 3)
            throw std::invalid_argument("SurfaceCorrespondence: triangle mesh required");
    }

    // independent copies; later external edits of the source cannot reach them
    src_ = Trimesh<>(verts, polys);
    cur_ = Trimesh<>(verts, polys);

    for(uint pid=0; pid<cur_.num_polys(); ++pid)
    {
        if(cur_.poly_area(pid) <= 0.0)
            throw std::invalid_argument("SurfaceCorrespondence: degenerate face");
        for(uint e : cur_.adj_p2e(pid))
        {
            if(cur_.edge_valence(e) > 2)
                throw std::invalid_argument("SurfaceCorrespondence: non-manifold edge");
        }
    }

    src_face_patches_.resize(src_.num_polys());
    cur_face_patches_.resize(cur_.num_polys());
    slots_.reserve(src_.num_polys() * 4);

    for(uint pid=0; pid<src_.num_polys(); ++pid)
    {
        CorrespondencePatch p;
        p.source_face  = pid;
        p.current_face = pid;
        for(uint k=0;k<3;++k)
        {
            double ws[3] = {0.0,0.0,0.0};
            ws[k] = 1.0;
            p.source[k]  = BarycentricVertex(pid, ws[0], ws[1], ws[2]);
            p.current[k] = BarycentricVertex(pid, ws[0], ws[1], ws[2]);
        }
        uint slot = uint(slots_.size());
        slots_.push_back(Slot{p,true});
        src_face_patches_[pid].push_back(slot);
        cur_face_patches_[pid].push_back(slot);
    }
}

//::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

void SurfaceCorrespondence::validate_bary(const uint face, const double bary[3]) const
{
    (void)face;
    for(uint k=0;k<3;++k)
    {
        if(!std::isfinite(bary[k]) || bary[k] < -BARY_EPS)
            throw std::invalid_argument("invalid barycentric coordinate");
    }
    if(std::fabs(bary[0]+bary[1]+bary[2]-1.0) > BARY_EPS)
        throw std::invalid_argument("barycentric coordinates do not sum to one");
}

//::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

SurfaceLocation SurfaceCorrespondence::canonicalize_current(uint face, const double bary[3]) const
{
    vec3d p = cur_.poly_sample_at(face, bary);
    double tol = 1e-10 * std::max(1.0, cur_.bbox().diag());

    std::vector<uint> cands;
    for(uint k=0;k<3 && cands.empty();++k)
    {
        uint vid = cur_.poly_vert_id(face,k);
        if((cur_.vert(vid)-p).norm() <= tol) cands = cur_.adj_v2p(vid);
    }
    if(cands.empty())
    {
        cands.push_back(face);
        for(uint k=0;k<3;++k)
        {
            if(bary[k] <= 1e-10)
            {
                uint va = cur_.poly_vert_id(face,(k+1)%3);
                uint vb = cur_.poly_vert_id(face,(k+2)%3);
                for(uint nb : cur_.adj_p2p(face))
                    if(cur_.poly_contains_vert(nb,va) && cur_.poly_contains_vert(nb,vb))
                        cands.push_back(nb);
            }
        }
    }

    SurfaceLocation best;
    bool has_best = false;
    for(uint cf : cands)
    {
        double bc[3];
        cur_.poly_bary_coords(cf, p, bc);
        if(!std::isfinite(bc[0]) || !std::isfinite(bc[1]) || !std::isfinite(bc[2])) continue;
        if(bc[0] < -1e-9 || bc[1] < -1e-9 || bc[2] < -1e-9) continue;
        if(std::fabs(bc[0]+bc[1]+bc[2]-1.0) > 1e-9) continue;
        if(!has_best || cf < best.face)
        {
            best.face = cf;
            best.bary[0]=bc[0]; best.bary[1]=bc[1]; best.bary[2]=bc[2];
            has_best = true;
        }
    }
    if(!has_best)
    {
        best.face = face;
        best.bary[0]=bary[0]; best.bary[1]=bary[1]; best.bary[2]=bary[2];
    }
    snap_bary(best.bary);
    return best;
}

//::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

SurfaceLocation SurfaceCorrespondence::canonicalize_source(uint face, const double bary[3]) const
{
    vec3d p = src_.poly_sample_at(face, bary);
    double tol = 1e-10 * std::max(1.0, src_.bbox().diag());

    std::vector<uint> cands;
    for(uint k=0;k<3 && cands.empty();++k)
    {
        uint vid = src_.poly_vert_id(face,k);
        if((src_.vert(vid)-p).norm() <= tol) cands = src_.adj_v2p(vid);
    }
    if(cands.empty())
    {
        cands.push_back(face);
        for(uint k=0;k<3;++k)
        {
            if(bary[k] <= 1e-10)
            {
                uint va = src_.poly_vert_id(face,(k+1)%3);
                uint vb = src_.poly_vert_id(face,(k+2)%3);
                for(uint nb : src_.adj_p2p(face))
                    if(src_.poly_contains_vert(nb,va) && src_.poly_contains_vert(nb,vb))
                        cands.push_back(nb);
            }
        }
    }

    SurfaceLocation best;
    bool has_best = false;
    for(uint cf : cands)
    {
        double bc[3];
        src_.poly_bary_coords(cf, p, bc);
        if(!std::isfinite(bc[0]) || !std::isfinite(bc[1]) || !std::isfinite(bc[2])) continue;
        if(bc[0] < -1e-9 || bc[1] < -1e-9 || bc[2] < -1e-9) continue;
        if(std::fabs(bc[0]+bc[1]+bc[2]-1.0) > 1e-9) continue;
        if(!has_best || cf < best.face)
        {
            best.face = cf;
            best.bary[0]=bc[0]; best.bary[1]=bc[1]; best.bary[2]=bc[2];
            has_best = true;
        }
    }
    if(!has_best)
    {
        best.face = face;
        best.bary[0]=bary[0]; best.bary[1]=bary[1]; best.bary[2]=bary[2];
    }
    snap_bary(best.bary);
    return best;
}

//::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

SurfaceLocation SurfaceCorrespondence::toCurrent(const uint source_face, const double bary[3]) const
{
    if(source_face >= src_.num_polys()) throw std::invalid_argument("toCurrent: bad source face");
    validate_bary(source_face, bary);

    V2 q{bary[0], bary[1]};
    SurfaceLocation best;
    bool has_best = false;

    for(uint slot : src_face_patches_[source_face])
    {
        const Slot & s = slots_[slot];
        if(!s.alive) continue;
        const CorrespondencePatch & p = s.patch;
        V2 a{p.source[0].w[0], p.source[0].w[1]};
        V2 b{p.source[1].w[0], p.source[1].w[1]};
        V2 c{p.source[2].w[0], p.source[2].w[1]};
        double w[3];
        if(!contain_bary(a,b,c,q,w)) continue;
        double cb[3] = {0.0,0.0,0.0};
        for(uint k=0;k<3;++k)
        for(uint j=0;j<3;++j)
            cb[j] += w[k] * p.current[k].w[j];
        snap_bary(cb);
        SurfaceLocation loc = canonicalize_current(p.current_face, cb);
        if(!has_best || loc.face < best.face) { best = loc; has_best = true; }
    }
    if(!has_best) throw std::invalid_argument("toCurrent: point not covered by any patch");
    return best;
}

SurfaceLocation SurfaceCorrespondence::toCurrent(const uint source_face, const std::array<double,3> & bary) const
{
    return toCurrent(source_face, bary.data());
}

//::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

SurfaceLocation SurfaceCorrespondence::toSource(const uint current_face, const double bary[3]) const
{
    if(current_face >= cur_.num_polys()) throw std::invalid_argument("toSource: bad current face");
    validate_bary(current_face, bary);

    V2 q{bary[0], bary[1]};
    SurfaceLocation best;
    bool has_best = false;

    for(uint slot : cur_face_patches_[current_face])
    {
        const Slot & s = slots_[slot];
        if(!s.alive) continue;
        const CorrespondencePatch & p = s.patch;
        V2 a{p.current[0].w[0], p.current[0].w[1]};
        V2 b{p.current[1].w[0], p.current[1].w[1]};
        V2 c{p.current[2].w[0], p.current[2].w[1]};
        double w[3];
        if(!contain_bary(a,b,c,q,w)) continue;
        double sb[3] = {0.0,0.0,0.0};
        for(uint k=0;k<3;++k)
        for(uint j=0;j<3;++j)
            sb[j] += w[k] * p.source[k].w[j];
        snap_bary(sb);
        SurfaceLocation loc = canonicalize_source(p.source_face, sb);
        if(!has_best || loc.face < best.face) { best = loc; has_best = true; }
    }
    if(!has_best) throw std::invalid_argument("toSource: point not covered by any patch");
    return best;
}

SurfaceLocation SurfaceCorrespondence::toSource(const uint current_face, const std::array<double,3> & bary) const
{
    return toSource(current_face, bary.data());
}

//::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

std::vector<CorrespondencePatch> SurfaceCorrespondence::patches() const
{
    std::vector<CorrespondencePatch> out;
    out.reserve(slots_.size());
    for(const Slot & s : slots_) if(s.alive) out.push_back(s.patch);
    return out;
}

//::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::

bool SurfaceCorrespondence::collapse(const uint eid, const double lambda)
{
    if(eid >= cur_.num_edges()) throw std::invalid_argument("collapse: bad edge id");
    if(!std::isfinite(lambda) || lambda < 0.0 || lambda > 1.0)
        throw std::invalid_argument("collapse: lambda out of range");

    // edges touching a boundary vertex never contract
    if(cur_.edge_is_incident_to_boundary(eid)) return false;

    // stock link condition + geometric admission, unchanged
    if(!cur_.edge_is_collapsible(eid, lambda)) return false;

    const uint v0 = cur_.edge_vert_id(eid,0);
    const uint v1 = cur_.edge_vert_id(eid,1);
    const uint v_remove = std::max(v0,v1); // matches Trimesh::edge_collapse
    const uint v_keep   = std::min(v0,v1);

    // ---------------- pre-collapse disk: union of endpoint stars ------------
    std::vector<uint> faces_old;
    {
        std::unordered_set<uint> fset;
        for(uint f : cur_.adj_v2p(v0)) fset.insert(f);
        for(uint f : cur_.adj_v2p(v1)) fset.insert(f);
        faces_old.assign(fset.begin(), fset.end());
        std::sort(faces_old.begin(), faces_old.end());
    }
    if(faces_old.size() < 3) return false;

    std::map<std::pair<uint,uint>, uint> edge_face_count;
    for(uint f : faces_old)
        for(uint e : cur_.adj_p2e(f))
        {
            uint a = cur_.edge_vert_id(e,0), b = cur_.edge_vert_id(e,1);
            edge_face_count[{std::min(a,b),std::max(a,b)}]++;
        }
    std::vector<std::pair<uint,uint>> b_edges;
    for(const auto & ef : edge_face_count)
        if(ef.second == 1) b_edges.push_back(ef.first);
    if(b_edges.size() < 3) return false;

    // walk the boundary loop
    std::vector<uint> loop;
    {
        std::map<uint,std::vector<uint>> bv;
        for(const auto & e : b_edges)
        {
            bv[e.first].push_back(e.second);
            bv[e.second].push_back(e.first);
        }
        for(const auto & kv : bv) if(kv.second.size() != 2) return false;
        uint start = b_edges.front().first;
        uint prev = start, cur = b_edges.front().second;
        loop.push_back(start);
        do
        {
            loop.push_back(cur);
            const auto & nbrs = bv[cur];
            uint next = (nbrs[0] == prev) ? nbrs[1] : nbrs[0];
            prev = cur;
            cur = next;
        } while(cur != start && loop.size() <= b_edges.size());
        if(cur != start || loop.size() != b_edges.size()) return false;
    }

    // orient the loop CCW w.r.t. the average face normal
    vec3d n_avg(0,0,0);
    for(uint f : faces_old) n_avg += cur_.poly_data(f).normal;
    if(n_avg.norm() < 1e-14) return false;
    n_avg = n_avg * (1.0/n_avg.norm());
    {
        double wind = 0.0;
        for(uint i=0;i<loop.size();++i)
        {
            const vec3d & a = cur_.vert(loop[i]);
            const vec3d & b = cur_.vert(loop[(i+1)%loop.size()]);
            wind += a.cross(b).dot(n_avg);
        }
        if(wind < 0.0) std::reverse(loop.begin(), loop.end());
    }

    // local vertex indexing for the pre disk
    std::unordered_map<uint,uint> pre_local;
    std::vector<uint> pre_global;
    auto get_local = [&](uint vid) -> uint
    {
        auto it = pre_local.find(vid);
        if(it != pre_local.end()) return it->second;
        uint l = uint(pre_global.size());
        pre_local[vid] = l;
        pre_global.push_back(vid);
        return l;
    };
    std::vector<std::array<uint,3>> pre_tris;
    for(uint f : faces_old)
    {
        auto ids = cur_.poly_verts_id(f);
        pre_tris.push_back({get_local(ids[0]), get_local(ids[1]), get_local(ids[2])});
    }
    std::vector<uint> boundary_pre;
    for(uint vid : loop) boundary_pre.push_back(get_local(vid));

    // strictly convex common 2D boundary: unit circle, cumulative 3D edge
    // lengths fix the boundary vertices in loop order
    std::vector<V2> boundary_xy;
    {
        std::vector<double> cum(loop.size(),0.0);
        double total = 0.0;
        for(uint i=1;i<loop.size();++i)
        {
            total += (cur_.vert(loop[i]) - cur_.vert(loop[i-1])).norm();
            cum[i] = total;
        }
        total += (cur_.vert(loop.front()) - cur_.vert(loop.back())).norm();
        if(total <= 0.0) return false;
        boundary_xy.resize(loop.size());
        for(uint i=0;i<loop.size();++i)
        {
            double theta = 2.0 * M_PI * cum[i] / total;
            boundary_xy[i] = {std::cos(theta), std::sin(theta)};
        }
    }

    PlanarMesh pm0;
    if(!embed_disk(pre_tris, boundary_pre, boundary_xy, uint(pre_global.size()), pm0)) return false;
    if(!valid_planar_mesh(pm0, boundary_pre, boundary_xy)) return false;

    // ---------------- predicted post-collapse disk --------------------------
    // faces rewritten by the stock collapse: every non-edge face incident to
    // v_remove is re-added with v_remove replaced by v_keep, in this exact order
    std::vector<uint> remove_star = cur_.adj_v2p(v_remove);
    std::unordered_map<uint,uint> rewrite_label; // ancestor face -> added label
    uint n_polys_before = cur_.num_polys();
    uint add_idx = 0;
    for(uint f : remove_star)
    {
        if(cur_.poly_contains_vert(f,v0) && cur_.poly_contains_vert(f,v1)) continue;
        rewrite_label[f] = n_polys_before + add_idx;
        ++add_idx;
    }

    std::vector<std::array<uint,3>> post_tris_global;
    std::vector<uint> post_ancestor;
    for(uint f : faces_old)
    {
        auto ids = cur_.poly_verts_id(f);
        if(cur_.poly_contains_vert(f,v0) && cur_.poly_contains_vert(f,v1)) continue;
        std::array<uint,3> t{};
        for(uint k=0;k<3;++k) t[k] = (ids[k] == v_remove ? v_keep : ids[k]);
        if(t[0]==t[1] || t[1]==t[2] || t[2]==t[0]) return false;
        post_tris_global.push_back(t);
        post_ancestor.push_back(f);
    }
    if(post_tris_global.size() + 2 != faces_old.size()) return false;

    std::unordered_map<uint,uint> post_local;
    std::vector<uint> post_global;
    auto get_post_local = [&](uint vid) -> uint
    {
        auto it = post_local.find(vid);
        if(it != post_local.end()) return it->second;
        uint l = uint(post_global.size());
        post_local[vid] = l;
        post_global.push_back(vid);
        return l;
    };
    std::vector<std::array<uint,3>> post_tris;
    for(const auto & t : post_tris_global)
        post_tris.push_back({get_post_local(t[0]),get_post_local(t[1]),get_post_local(t[2])});
    std::vector<uint> boundary_post;
    for(uint vid : loop) boundary_post.push_back(get_post_local(vid));
    if(!post_local.count(v_keep)) return false;

    PlanarMesh pm1;
    if(!embed_disk(post_tris, boundary_post, boundary_xy, uint(post_global.size()), pm1)) return false;
    if(!valid_planar_mesh(pm1, boundary_post, boundary_xy)) return false;

    std::unordered_map<uint,vec3d> post_xyz;
    post_xyz[v_keep] = cur_.edge_sample_at(eid, lambda);
    for(uint vid : loop) post_xyz[vid] = cur_.vert(vid);

    // ---------------- A triangles: existing patches inside the disk ---------
    struct ATri
    {
        V2     xy[3];
        uint   source_face;
        double src_w[3][3];
    };
    std::vector<ATri> a_tris;
    std::unordered_set<uint> affected_slots;
    for(uint f : faces_old)
    {
        V2 fxy[3];
        auto ids = cur_.poly_verts_id(f);
        for(uint k=0;k<3;++k) fxy[k] = pm0.xy[pre_local.at(ids[k])];

        for(uint slot : cur_face_patches_[f])
        {
            const Slot & s = slots_[slot];
            if(!s.alive) continue;
            affected_slots.insert(slot);
            const CorrespondencePatch & p = s.patch;
            ATri at;
            at.source_face = p.source_face;
            for(uint k=0;k<3;++k)
            {
                const double * w = p.current[k].w;
                at.xy[k] = fxy[0]*w[0] + fxy[1]*w[1] + fxy[2]*w[2];
                for(uint j=0;j<3;++j) at.src_w[k][j] = p.source[k].w[j];
            }
            for(uint k=0;k<3;++k) if(!is_finite(at.xy[k])) return false;
            if(signed_area(at.xy[0],at.xy[1],at.xy[2]) <= PLANAR_EPS) return false;
            a_tris.push_back(at);
        }
    }
    if(a_tris.empty()) return false;

    // ---------------- B triangles: post faces, labeled by ancestor -----------
    struct BTri { V2 xy[3]; uint ancestor; };
    std::vector<BTri> b_tris;
    for(uint i=0;i<post_tris.size();++i)
    {
        BTri bt;
        bt.ancestor = post_ancestor[i];
        for(uint k=0;k<3;++k) bt.xy[k] = pm1.xy[post_tris[i][k]];
        if(signed_area(bt.xy[0],bt.xy[1],bt.xy[2]) <= PLANAR_EPS) return false;
        b_tris.push_back(bt);
    }

    // ---------------- planar overlay ----------------------------------------
    struct NewPatch
    {
        uint   source_face;
        uint   ancestor;
        double src_w[3][3];
        double cur_w[3][3];
    };
    std::vector<NewPatch> new_patches;
    std::vector<double>  area_a(a_tris.size(), 0.0);
    std::vector<double>  area_b(b_tris.size(), 0.0);

    for(uint ia=0; ia<a_tris.size(); ++ia)
    {
        const ATri & A = a_tris[ia];
        for(uint ib=0; ib<b_tris.size(); ++ib)
        {
            const BTri & B = b_tris[ib];
            if(!bbox_overlap(A.xy, B.xy)) continue;
            std::vector<V2> poly = clip_triangle(A.xy, B.xy);
            if(poly.size() < 3) continue;

            for(uint k=1;k+1<poly.size();++k)
            {
                const V2 & pa = poly[0];
                const V2 & pb = poly[k];
                const V2 & pc = poly[k+1];
                double fan_area = signed_area(pa,pb,pc);
                if(fan_area <= OVERLAY_EPS) continue;

                double wa[3], wb[3], wc[3];
                if(!bary2(A.xy[0],A.xy[1],A.xy[2],pa,wa) ||
                   !bary2(A.xy[0],A.xy[1],A.xy[2],pb,wb) ||
                   !bary2(A.xy[0],A.xy[1],A.xy[2],pc,wc)) continue;
                double ca[3], cb[3], cc[3];
                if(!bary2(B.xy[0],B.xy[1],B.xy[2],pa,ca) ||
                   !bary2(B.xy[0],B.xy[1],B.xy[2],pb,cb) ||
                   !bary2(B.xy[0],B.xy[1],B.xy[2],pc,cc)) continue;

                NewPatch np;
                np.source_face = A.source_face;
                np.ancestor    = B.ancestor;
                const double * aw[3] = {wa,wb,wc};
                const double * cw[3] = {ca,cb,cc};
                for(uint kk=0;kk<3;++kk)
                {
                    for(uint j=0;j<3;++j)
                    {
                        np.src_w[kk][j] = aw[kk][0]*A.src_w[0][j]
                                        + aw[kk][1]*A.src_w[1][j]
                                        + aw[kk][2]*A.src_w[2][j];
                        np.cur_w[kk][j] = cw[kk][j];
                    }
                }
                area_a[ia] += fan_area;
                area_b[ib] += fan_area;
                new_patches.push_back(np);
            }
        }
    }
    if(new_patches.empty()) return false;

    // overlay must cover each A and B triangle without gaps
    for(uint ia=0; ia<a_tris.size(); ++ia)
    {
        double ref = std::fabs(signed_area(a_tris[ia].xy[0],a_tris[ia].xy[1],a_tris[ia].xy[2]));
        if(std::fabs(area_a[ia]-ref) > 1e-9*std::max(1.0,ref)) return false;
    }
    for(uint ib=0; ib<b_tris.size(); ++ib)
    {
        double ref = std::fabs(signed_area(b_tris[ib].xy[0],b_tris[ib].xy[1],b_tris[ib].xy[2]));
        if(std::fabs(area_b[ib]-ref) > 1e-9*std::max(1.0,ref)) return false;
    }

    // weight sanity and positive oriented area on both physical surfaces
    auto good_weights = [](const double w[3][3])
    {
        for(uint k=0;k<3;++k)
        {
            double s = 0.0;
            for(uint j=0;j<3;++j)
            {
                if(!std::isfinite(w[k][j]) || w[k][j] < -1e-11) return false;
                s += w[k][j];
            }
            if(std::fabs(s-1.0) > 1e-9) return false;
        }
        return true;
    };
    for(const NewPatch & np : new_patches)
    {
        if(!good_weights(np.src_w) || !good_weights(np.cur_w)) return false;

        vec3d src_p[3];
        for(uint k=0;k<3;++k) src_p[k] = src_.poly_sample_at(np.source_face, np.src_w[k]);
        if(triangle_area(src_p[0],src_p[1],src_p[2]) <= 1e-14) return false;
        if(triangle_normal(src_p[0],src_p[1],src_p[2]).dot(src_.poly_data(np.source_face).normal) <= 0.0) return false;

        auto aids = cur_.poly_verts_id(np.ancestor);
        vec3d anc_xyz[3];
        for(uint j=0;j<3;++j)
        {
            uint gj = (aids[j] == v_remove ? v_keep : aids[j]);
            anc_xyz[j] = post_xyz.at(gj);
        }
        vec3d cur_p[3];
        for(uint k=0;k<3;++k)
        {
            cur_p[k] = anc_xyz[0]*np.cur_w[k][0]
                     + anc_xyz[1]*np.cur_w[k][1]
                     + anc_xyz[2]*np.cur_w[k][2];
        }
        if(triangle_area(cur_p[0],cur_p[1],cur_p[2]) <= 1e-14) return false;
        if(triangle_normal(cur_p[0],cur_p[1],cur_p[2]).dot(cur_.poly_data(np.ancestor).normal) <= 0.0) return false;
    }

    // ============ all geometric checks passed: mutate via stock collapse =====
    MeshEditReport report;
    int keep = cur_.edge_collapse(eid, lambda, true, true, &report);
    if(keep < 0) return false; // defensive: pre-checks had already passed

    std::vector<int> poly_label = replay_events(report.poly_events, n_polys_before);
    if(poly_label.empty()) return false;

    // ancestor pre face -> actual dense post face id
    std::unordered_map<uint,uint> ancestor_to_post;
    for(uint i=0;i<post_tris_global.size();++i)
    {
        uint f = post_ancestor[i];
        int label;
        auto it = rewrite_label.find(f);
        label = (it != rewrite_label.end()) ? int(it->second) : int(f);
        if(label >= int(poly_label.size()) || poly_label[label] < 0) return false;
        ancestor_to_post[f] = uint(poly_label[label]);
    }

    // ============ locally update the patch partition ========================
    // Only the endpoint face stars and the buckets named by the rewrite
    // report are touched; no whole-mesh index is rescanned or rebuilt.
    for(uint slot : affected_slots)
    {
        slots_[slot].alive = false;
        free_slots_.push_back(slot);
    }

    // source ids never move: drop killed slots only from the few source faces
    // they actually belonged to (new slots are appended further below).
    {
        std::unordered_set<uint> touched_src;
        for(uint slot : affected_slots)
            touched_src.insert(slots_[slot].patch.source_face);
        for(uint sf : touched_src)
        {
            auto & vec = src_face_patches_[sf];
            vec.erase(std::remove_if(vec.begin(), vec.end(),
                                     [&](uint s){ return !slots_[s].alive; }),
                      vec.end());
        }
    }

    // current ids follow the same ordered rewrite events as the mesh. First
    // strip killed slots from the pre-collapse disk buckets, then permute the
    // bucket array exactly like the mesh permutes its polygon slots.
    for(uint f : faces_old)
    {
        auto & vec = cur_face_patches_[f];
        vec.erase(std::remove_if(vec.begin(), vec.end(),
                                 [&](uint s){ return !slots_[s].alive; }),
                  vec.end());
    }
    // the collapse temporarily appends faces (ADD) before compaction pops the
    // tail, so size the buckets to the largest slot any event touches before
    // replaying, then truncate to the final dense range afterwards.
    uint max_slot = uint(cur_face_patches_.size()) - 1;
    for(const MeshEditEvent & e : report.poly_events)
        max_slot = std::max(max_slot, std::max(e.from, e.to));
    cur_face_patches_.resize(max_slot + 1);
    for(const MeshEditEvent & e : report.poly_events)
    {
        if(e.kind == MEE_SWAP)
            std::swap(cur_face_patches_[e.from], cur_face_patches_[e.to]);
        else if(e.kind == MEE_REMOVE)
            cur_face_patches_[e.from].clear();
        // MEE_ADD: the born face starts with an empty bucket
    }
    cur_face_patches_.resize(cur_.num_polys());

    // slots carried by any touched bucket now live at that bucket's new id
    {
        std::unordered_set<uint> touched;
        for(const MeshEditEvent & e : report.poly_events)
        {
            touched.insert(e.from);
            touched.insert(e.to);
        }
        for(uint bucket : touched)
        {
            if(bucket >= cur_face_patches_.size()) continue;
            for(uint slot : cur_face_patches_[bucket])
                slots_[slot].patch.current_face = bucket;
        }
    }

    for(const NewPatch & np : new_patches)
    {
        auto it = ancestor_to_post.find(np.ancestor);
        if(it == ancestor_to_post.end()) return false;

        CorrespondencePatch cp;
        cp.source_face  = np.source_face;
        cp.current_face = it->second;
        double sw[3][3], cw[3][3];
        for(uint k=0;k<3;++k)
        {
            for(uint j=0;j<3;++j)
            {
                sw[k][j] = np.src_w[k][j];
                cw[k][j] = np.cur_w[k][j];
            }
            clean_bary(sw[k]);
            clean_bary(cw[k]);
            cp.source[k]  = BarycentricVertex(np.source_face, sw[k][0],sw[k][1],sw[k][2]);
            cp.current[k] = BarycentricVertex(cp.current_face, cw[k][0],cw[k][1],cw[k][2]);
        }
        uint slot;
        if(!free_slots_.empty())
        {
            slot = free_slots_.back();
            free_slots_.pop_back();
            slots_[slot] = Slot{cp,true};
        }
        else
        {
            slot = uint(slots_.size());
            slots_.push_back(Slot{cp,true});
        }
        src_face_patches_[np.source_face].push_back(slot);
        cur_face_patches_[cp.current_face].push_back(slot);
    }

    return true;
}

}
