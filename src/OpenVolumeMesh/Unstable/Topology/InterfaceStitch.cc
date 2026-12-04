/*===========================================================================*\
 *                                                                           *
 *                            OpenVolumeMesh                                 *
 *        Copyright (C) 2011 by Computer Graphics Group, RWTH Aachen         *
 *                        www.openvolumemesh.org                             *
 *                                                                           *
 *---------------------------------------------------------------------------*
 *  This file is part of OpenVolumeMesh.                                     *
 *                                                                           *
 *  OpenVolumeMesh is free software: you can redistribute it and/or modify   *
 *  it under the terms of the GNU Lesser General Public License as           *
 *  published by the Free Software Foundation, either version 3 of           *
 *  the License, or (at your option) any later version with the              *
 *  following exceptions:                                                    *
 *                                                                           *
 *  If other files instantiate templates or use macros                       *
 *  or inline functions from this file, or you compile this file and         *
 *  link it with other files to produce an executable, this file does        *
 *  not by itself cause the resulting executable to be covered by the        *
 *  GNU Lesser General Public License. This exception does not however       *
 *  invalidate any other reasons why the GNU Lesser General Public License   *
 *  is not applicable to this kind of file.                                  *
 *                                                                           *
 *  OpenVolumeMesh is distributed in the hope that it will be useful,        *
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of           *
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the            *
 *  GNU Lesser General Public License for more details.                      *
 *                                                                           *
 *  You should have received a copy of the GNU LesserGeneral Public          *
 *  License along with OpenVolumeMesh.  If not,                              *
 *  see <http://www.gnu.org/licenses/>.                                      *
 *                                                                           *
\*===========================================================================*/

#include <OpenVolumeMesh/Unstable/Topology/InterfaceStitch.hh>

#include <OpenVolumeMesh/Core/ResourceManager.hh>
#include <OpenVolumeMesh/Core/Entities.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>

namespace OpenVolumeMesh {
namespace unstable {

namespace {

using P3 = Geometry::Vec3d;
using P2 = std::array<double, 2>;

constexpr double EPS_PLANE      = 1e-9;  // coplanarity / coincidence tolerance
constexpr double MAX_COORD      = 100.0;
constexpr double MIN_EDGE_LEN   = 1e-4;  // original and positive-area output edges
constexpr double MIN_HEIGHT     = 1e-5;  // minimum face (triangle) altitude
constexpr double MIN_EVENT_DIST = 1e-6;  // distinct interface events
constexpr double MAX_ERR        = 1e-8;  // position / volume error budget

struct StitchFailure : std::invalid_argument {
    explicit StitchFailure(const std::string& msg)
        : std::invalid_argument("stitch_interfaces: " + msg) {}
};

static bool finite2(const P2& p) {
    return std::isfinite(p[0]) && std::isfinite(p[1]);
}
static bool finite3(const P3& p) {
    return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]);
}

static double dot2(const P2& a, const P2& b) { return a[0]*b[0] + a[1]*b[1]; }
static P2 sub2(const P2& a, const P2& b) { return {a[0]-b[0], a[1]-b[1]}; }
static P2 add2(const P2& a, const P2& b) { return {a[0]+b[0], a[1]+b[1]}; }
static P2 mul2(const P2& a, double s) { return {a[0]*s, a[1]*s}; }
static double cross2(const P2& a, const P2& b) { return a[0]*b[1] - a[1]*b[0]; }
static double norm2(const P2& a) { return std::sqrt(dot2(a,a)); }
static double dist2(const P2& a, const P2& b) { return norm2(sub2(a,b)); }

static double orient2(const P2& p, const P2& q, const P2& r) {
    return cross2(sub2(q,p), sub2(r,p));
}
static double orient_tol(const P2& p, const P2& q, const P2& r) {
    const double scale = 1.0 + norm2(sub2(q,p)) * norm2(sub2(r,p));
    return EPS_PLANE * scale;
}

/// Signed area of a simple polygon (positive for CCW loops).
static double polygon_area(const std::vector<P2>& poly) {
    double a = 0.0;
    for(size_t i = 0; i < poly.size(); ++i) {
        const P2& p = poly[i];
        const P2& q = poly[(i+1) % poly.size()];
        a += cross2(p, q);
    }
    return 0.5 * a;
}

/// Planar coordinate frame of the common interface plane.
struct PlaneFrame {
    P3 origin;
    P3 u, v, n;

    P2 to2(const P3& p) const {
        const P3 d = p - origin;
        return {d.dot(u), d.dot(v)};
    }
    P3 to3(const P2& p) const {
        return P3(origin[0] + u[0]*p[0] + v[0]*p[1],
                  origin[1] + u[1]*p[0] + v[1]*p[1],
                  origin[2] + u[2]*p[0] + v[2]*p[1]);
    }
};

/// One input source half-face with cached geometry.
struct SrcFace {
    int side = 0;                 // 0 -> a, 1 -> b
    HalfFaceHandle hfh;
    FaceHandle fh;
    CellHandle cell;
    std::vector<VertexHandle> verts;   // halfface corner order
    std::vector<P2> p2;                // planar coords, same order
    P3 normal;
    double area = 0.0;
};

/// One oriented edge of a source face (in halfface corner order).
struct SrcEdge {
    int side = 0;
    int face = -1;               // index into side's SrcFace list
    int uid = -1;                // global id across both sides
    EdgeHandle eh;
    VertexHandle v0, v1;
    P2 a, b;
    double len = 0.0;
    std::vector<std::pair<double,int>> events; // parameter t, event id
};

struct Event {
    P2 p;
    P3 p3;
    std::vector<std::pair<int,VertexHandle>> sources; // (side, vertex)
    std::vector<int> edges;                            // incident SrcEdge ids
    VertexHandle resolved;                             // set during commit
};

struct OverlayEdge {
    int a = -1, b = -1;           // event ids
    double len = 0.0;
};

struct OverlayCell {
    std::vector<int> loop;       // event ids, CCW in plane coordinates
    int fa = -1;                 // index into side-0 SrcFace array
    int fb = -1;                 // index into side-1 SrcFace array
    double area = 0.0;
};

/// Tolerance-based event repository: events closer than EPS_PLANE are the
/// same event. Merging is strictly limited to points of this interface.
class EventStore {
public:
    int get(const P2& p, const P3& p3) {
        if(!finite2(p)) throw StitchFailure("non-finite event coordinates");
        const long long cx = grid_cell(p[0]);
        const long long cy = grid_cell(p[1]);
        for(long long dx = -1; dx <= 1; ++dx) {
            for(long long dy = -1; dy <= 1; ++dy) {
                auto it = grid_.find({cx+dx, cy+dy});
                if(it == grid_.end()) continue;
                for(int id : it->second) {
                    if(dist2(events_[id].p, p) <= EPS_PLANE) return id;
                }
            }
        }
        const int id = static_cast<int>(events_.size());
        events_.push_back(Event{p, p3, {}, {}, VertexHandle(-1)});
        grid_[{cx, cy}].push_back(id);
        return id;
    }

    Event&       operator[](int i)       { return events_[i]; }
    const Event& operator[](int i) const { return events_[i]; }
    size_t size() const { return events_.size(); }

private:
    static long long grid_cell(double x) {
        return static_cast<long long>(std::floor(x / (2.0 * EPS_PLANE)));
    }
    P3 origin_{0.0, 0.0, 0.0};
    std::map<std::pair<long long,long long>, std::vector<int>> grid_;
    std::vector<Event> events_;
};

// ---------------------------------------------------------------------------
// Predicates on source edges / polygons
// ---------------------------------------------------------------------------

static bool on_segment(const P2& a, const P2& b, const P2& p) {
    if(std::abs(orient2(a,b,p)) > orient_tol(a,b,p)) return false;
    return p[0] >= std::min(a[0],b[0]) - EPS_PLANE &&
           p[0] <= std::max(a[0],b[0]) + EPS_PLANE &&
           p[1] >= std::min(a[1],b[1]) - EPS_PLANE &&
           p[1] <= std::max(a[1],b[1]) + EPS_PLANE;
}

static double edge_parameter(const SrcEdge& e, const P2& p) {
    const P2 d = sub2(e.b, e.a);
    const double ll = dot2(d,d);
    double t = dot2(sub2(p, e.a), d) / ll;
    if(t < 0.0) t = 0.0;
    if(t > 1.0) t = 1.0;
    return t;
}

/// Smallest altitude of the fan triangles (v0, vi, vi+1); degenerate
/// triangles caused by collinear boundary points are skipped.
static double min_fan_height(const std::vector<P2>& poly) {
    double h = std::numeric_limits<double>::infinity();
    const P2& o = poly[0];
    for(size_t i = 1; i + 1 < poly.size(); ++i) {
        const P2& a = poly[i];
        const P2& b = poly[i+1];
        const double area2 = std::abs(cross2(sub2(a,o), sub2(b,o)));
        if(area2 <= 0.0) continue;
        const double la = dist2(o,a), lb = dist2(o,b), lab = dist2(a,b);
        h = std::min(h, area2 / std::max(la,  1e-300));
        h = std::min(h, area2 / std::max(lb,  1e-300));
        h = std::min(h, area2 / std::max(lab, 1e-300));
    }
    return h;
}

/// Sutherland-Hodgman clipping of a convex polygon by a convex clip polygon.
/// Returns the intersection polygon (orientation of the first argument).
static std::vector<P2> clip_polygon(const std::vector<P2>& subject,
                                    const std::vector<P2>& clip,
                                    bool clip_ccw) {
    std::vector<P2> out = subject;
    const double want = clip_ccw ? 1.0 : -1.0;
    for(size_t i = 0; i < clip.size(); ++i) {
        if(out.empty()) break;
        const P2& a = clip[i];
        const P2& b = clip[(i+1) % clip.size()];
        std::vector<P2> in = std::move(out);
        out.clear();
        P2 prev = in.back();
        double prev_s = want * orient2(a,b,prev);
        for(const P2& cur : in) {
            const double cur_s = want * orient2(a,b,cur);
            const bool pin = prev_s >= -EPS_PLANE;
            const bool cin = cur_s  >= -EPS_PLANE;
            if(cin) {
                if(!pin) {
                    const P2 d  = sub2(cur,prev);
                    const double den = cross2(sub2(b,a), d);
                    if(std::abs(den) > 0.0) {
                        const double t = cross2(sub2(prev,a), sub2(b,a)) / den;
                        out.push_back(add2(prev, mul2(d, std::min(1.0,std::max(0.0,t)))));
                    }
                }
                out.push_back(cur);
            } else if(pin) {
                const P2 d  = sub2(cur,prev);
                const double den = cross2(sub2(b,a), d);
                if(std::abs(den) > 0.0) {
                    const double t = cross2(sub2(prev,a), sub2(b,a)) / den;
                    out.push_back(add2(prev, mul2(d, std::min(1.0,std::max(0.0,t)))));
                }
            }
            prev = cur;
            prev_s = cur_s;
        }
    }
    return out;
}

/// Register every intersection / contact event between two source edges of
/// opposite sides on both edge event lists.
static void register_edge_pair_events(const SrcEdge& e, const SrcEdge& f,
                                      EventStore& events,
                                      const PlaneFrame& frame) {
    const P2& p = e.a, q = e.b, r = f.a, s = f.b;
    const P2 d1 = sub2(q,p), d2 = sub2(s,r);
    const double denom = cross2(d1, d2);
    const double o_r = orient2(p,q,r);
    const double o_s = orient2(p,q,s);
    const double o_p = orient2(r,s,p);
    const double o_q = orient2(r,s,q);

    const bool r_on = on_segment(p,q,r);
    const bool s_on = on_segment(p,q,s);
    const bool p_on = on_segment(r,s,p);
    const bool q_on = on_segment(r,s,q);

    // Proper interior crossing.
    if(std::abs(denom) > EPS_PLANE * (1.0 + norm2(d1)*norm2(d2)) &&
       !r_on && !s_on && !p_on && !q_on &&
       ((o_r > 0.0 && o_s < 0.0) || (o_r < 0.0 && o_s > 0.0)) &&
       ((o_p > 0.0 && o_q < 0.0) || (o_p < 0.0 && o_q > 0.0))) {
        const double t = cross2(sub2(r,p), d2) / denom;
        const double u = cross2(sub2(r,p), d1) / denom;
        if(t > EPS_PLANE && t < 1.0-EPS_PLANE &&
           u > EPS_PLANE && u < 1.0-EPS_PLANE) {
            const P2 ip = add2(p, mul2(d1,t));
            const int id = events.get(ip, frame.to3(ip));
            const_cast<SrcEdge&>(e).events.push_back({t,id});
            const_cast<SrcEdge&>(f).events.push_back({u,id});
        }
        return;
    }

    // Collinear overlap: all contact points are among the four endpoints.
    if(std::abs(o_r) <= orient_tol(p,q,r) &&
       std::abs(o_s) <= orient_tol(p,q,s)) {
        auto add_point = [&](const P2& pt) {
            if(!on_segment(p,q,pt) || !on_segment(r,s,pt)) return;
            const int id = events.get(pt, frame.to3(pt));
            const_cast<SrcEdge&>(e).events.push_back({edge_parameter(e,pt),id});
            const_cast<SrcEdge&>(f).events.push_back({edge_parameter(f,pt),id});
        };
        add_point(r);
        add_point(s);
        add_point(p);
        add_point(q);
        return;
    }

    // Endpoint of one edge falling into the interior of the other (T-contact).
    auto endpoint_contact = [&](const P2& pt, const SrcEdge& host,
                                double host_t, const SrcEdge& guest) {
        if(host_t <= EPS_PLANE || host_t >= 1.0-EPS_PLANE) return;
        if(!on_segment(host.a, host.b, pt)) return;
        const int id = events.get(pt, frame.to3(pt));
        const_cast<SrcEdge&>(host).events.push_back({host_t,id});
        const double gt = edge_parameter(guest, pt);
        const_cast<SrcEdge&>(guest).events.push_back({gt,id});
    };
    if(r_on) endpoint_contact(r, e, edge_parameter(e,r), f);
    if(s_on) endpoint_contact(s, e, edge_parameter(e,s), f);
    if(p_on) endpoint_contact(p, f, edge_parameter(f,p), e);
    if(q_on) endpoint_contact(q, f, edge_parameter(f,q), e);
}

} // anonymous namespace

// ===========================================================================
// Narrow internal access to kernel / resource manager internals.
// ===========================================================================

struct StitchKernelAccess {
    static std::vector<HalfEdgeHandle>& outgoing(TopologyKernel& m, VertexHandle v)
    { return m.outgoing_hes_per_vertex_[v]; }

    static std::vector<HalfFaceHandle>& incident(TopologyKernel& m, HalfEdgeHandle h)
    { return m.incident_hfs_per_he_[h]; }

    static CellHandle& incident_cell(TopologyKernel& m, HalfFaceHandle h)
    { return m.incident_cell_per_hf_[h]; }

    static void mark_face_deleted(TopologyKernel& m, FaceHandle f) {
        ++m.n_deleted_faces_;
        m.face_deleted_[f] = true;
    }
    static void mark_edge_deleted(TopologyKernel& m, EdgeHandle e) {
        ++m.n_deleted_edges_;
        m.edge_deleted_[e] = true;
    }
    static void mark_vertex_deleted(TopologyKernel& m, VertexHandle v) {
        ++m.n_deleted_vertices_;
        m.vertex_deleted_[v] = true;
    }
    static std::vector<std::shared_ptr<PropertyStorageBase>>
    properties(ResourceManager& rm, EntityType t) {
        rm.prune_properties(t);
        std::vector<std::shared_ptr<PropertyStorageBase>> out;
        for(const auto& wp : rm.properties_.get(t)) {
            if(auto sp = wp.lock()) out.push_back(std::move(sp));
        }
        return out;
    }
};

namespace {

// ---------------------------------------------------------------------------
// Planning: validate input, build the planar overlay without touching mesh.
// ---------------------------------------------------------------------------

struct Plan {
    PlaneFrame frame;
    std::array<std::vector<SrcFace>, 2> faces;
    std::array<std::vector<SrcEdge>, 2> edges;
    std::vector<Event> events;
    std::vector<OverlayEdge> oedges;
    std::vector<OverlayCell> cells;
    std::set<FaceHandle> source_fhs;
    std::set<EdgeHandle> source_ehs;
    std::map<VertexHandle, VertexHandle> vertex_merges;  // welded away -> survivor
    std::array<bool, 2> ccw{{false, false}};
};

class Planner {
public:
    Planner(GeometricPolyhedralMeshV3d& mesh,
            const std::vector<HalfFaceHandle>& a_in,
            const std::vector<HalfFaceHandle>& b_in)
        : mesh_(mesh)
    {
        a_.assign(a_in.begin(), a_in.end());
        b_.assign(b_in.begin(), b_in.end());
        sort_unique(a_);
        sort_unique(b_);
    }

    std::unique_ptr<Plan> run() {
        if(a_.empty() && b_.empty()) return nullptr;
        if(a_.empty() || b_.empty())
            throw StitchFailure("one input set is empty while the other is not");

        check_kernel_flags();
        auto plan = std::make_unique<Plan>();

        build_side(0, a_, plan->faces[0], plan->ccw[0]);
        build_side(1, b_, plan->faces[1], plan->ccw[1]);

        build_frame(plan->faces[0][0], plan->frame);
        check_coplanar_and_oriented(*plan);
        if(plan->ccw[0] == plan->ccw[1])
            throw StitchFailure("the two interface sides must have opposite orientations");
        build_source_edges(*plan);
        build_events(*plan);
        check_event_separation(*plan);
        build_overlay(*plan);
        check_coverage(*plan);
        validate_uv(*plan);
        return plan;
    }

private:
    GeometricPolyhedralMeshV3d& mesh_;
    std::vector<HalfFaceHandle> a_, b_;

    static void sort_unique(std::vector<HalfFaceHandle>& v) {
        std::sort(v.begin(), v.end());
        v.erase(std::unique(v.begin(), v.end()), v.end());
    }

    void check_kernel_flags() {
        if(!mesh_.has_full_bottom_up_incidences())
            throw std::logic_error(
                "stitch_interfaces: full bottom-up incidences must be enabled");
        if(!mesh_.deferred_deletion_enabled())
            throw std::logic_error(
                "stitch_interfaces: deferred deletion must be enabled");
    }

    void validate_hfh(HalfFaceHandle hfh) {
        if(!hfh.is_valid() || !mesh_.is_valid(hfh))
            throw StitchFailure("invalid half-face handle in input");
        if(mesh_.is_deleted(hfh))
            throw StitchFailure("half-face in input is already deleted");
        if(!mesh_.is_boundary(mesh_.face_handle(hfh)))
            throw StitchFailure("input half-face must belong to a boundary face");
        if(!mesh_.incident_cell(hfh).is_valid())
            throw StitchFailure("input half-face has no incident cell");
    }

    void build_side(int side, const std::vector<HalfFaceHandle>& hfs,
                    std::vector<SrcFace>& out, bool& ccw) {
        for(HalfFaceHandle hfh : hfs) {
            validate_hfh(hfh);
            SrcFace sf;
            sf.side = side;
            sf.hfh = hfh;
            sf.fh = mesh_.face_handle(hfh);
            sf.cell = mesh_.incident_cell(hfh);
            for(VH vh : mesh_.halfface_vertices(hfh)) {
                const P3& p = mesh_.vertex(vh);
                if(!finite3(p))
                    throw StitchFailure("non-finite vertex coordinate");
                if(std::abs(p[0]) > MAX_COORD ||
                   std::abs(p[1]) > MAX_COORD ||
                   std::abs(p[2]) > MAX_COORD)
                    throw StitchFailure("vertex coordinate exceeds numerical range");
                sf.verts.push_back(vh);
            }
            if(sf.verts.size() < 3)
                throw StitchFailure("source face has fewer than three corners");

            // 3D normal of this halfface winding (Newell normal: robust
            // against collinear boundary split points)
            P3 normal(0.0, 0.0, 0.0);
            for(size_t i = 0; i < sf.verts.size(); ++i) {
                const P3& pa = mesh_.vertex(sf.verts[i]);
                const P3& pb = mesh_.vertex(sf.verts[(i+1) % sf.verts.size()]);
                normal[0] += (pa[1]-pb[1]) * (pa[2]+pb[2]);
                normal[1] += (pa[2]-pb[2]) * (pa[0]+pb[0]);
                normal[2] += (pa[0]-pb[0]) * (pa[1]+pb[1]);
            }
            if(normal.sqrnorm() <= 0.0)
                throw StitchFailure("degenerate source face");
            sf.normal = normal.normalized();

            for(size_t i = 0; i < sf.verts.size(); ++i) {
                const VH v0 = sf.verts[i];
                const VH v1 = sf.verts[(i+1) % sf.verts.size()];
                if((mesh_.vertex(v1) - mesh_.vertex(v0)).norm() < MIN_EDGE_LEN)
                    throw StitchFailure("source edge shorter than minimum edge length");
            }
            out.push_back(std::move(sf));
        }

        // Planar coordinates are filled once the frame exists; convexity and
        // a common winding are checked there too.
        (void)ccw;
    }

    void build_frame(const SrcFace& ref, PlaneFrame& frame) {
        frame.origin = mesh_.vertex(ref.verts[0]);
        frame.n = P3(0.0, 0.0, 0.0);
        // Newell normal: the first three corners may be collinear.
        for(size_t i = 0; i < ref.verts.size(); ++i) {
            const P3& pa = mesh_.vertex(ref.verts[i]);
            const P3& pb = mesh_.vertex(ref.verts[(i+1) % ref.verts.size()]);
            frame.n[0] += (pa[1]-pb[1]) * (pa[2]+pb[2]);
            frame.n[1] += (pa[2]-pb[2]) * (pa[0]+pb[0]);
            frame.n[2] += (pa[0]-pb[0]) * (pa[1]+pb[1]);
        }
        if(frame.n.sqrnorm() <= 0.0)
            throw StitchFailure("degenerate reference interface face");
        frame.n.normalize();
        // Orthonormal in-plane basis from the least-aligned coordinate axis.
        P3 axis(1.0, 0.0, 0.0);
        if(std::abs(frame.n.dot(axis)) > 0.5) axis = P3(0.0, 1.0, 0.0);
        if(std::abs(frame.n.dot(axis)) > 0.9) axis = P3(0.0, 0.0, 1.0);
        frame.u = axis - frame.n * frame.n.dot(axis);
        frame.u.normalize();
        frame.v = frame.n.cross(frame.u);
        frame.v.normalize();
    }

    void check_coplanar_and_oriented(Plan& plan) {
        const PlaneFrame& f = plan.frame;
        for(int side = 0; side < 2; ++side) {
            int sign = 0;
            for(SrcFace& sf : plan.faces[side]) {
                sf.p2.reserve(sf.verts.size());
                for(VH vh : sf.verts) {
                    const P3& p3 = mesh_.vertex(vh);
                    const double off = (p3 - f.origin).dot(f.n);
                    if(std::abs(off) > EPS_PLANE)
                        throw StitchFailure("interface faces are not coplanar");
                    sf.p2.push_back(f.to2(p3));
                    // frame round-trip accuracy
                    if((f.to3(sf.p2.back()) - p3).norm() > MAX_ERR)
                        throw StitchFailure("plane projection exceeds error budget");
                }
                const double area = polygon_area(sf.p2);
                if(std::abs(area) <= 0.0)
                    throw StitchFailure("zero-area source face");
                const int s = area > 0.0 ? 1 : -1;
                if(sign == 0) { sign = s; plan.ccw[side] = (s > 0); }
                else if(s != sign)
                    throw StitchFailure("inconsistent winding within one input set");
                sf.area = std::abs(area);

                if(!is_strictly_convex(sf.p2, s > 0))
                    throw StitchFailure("source face is not a convex polygon");
                if(min_fan_height(sf.p2) < MIN_HEIGHT)
                    throw StitchFailure("source face altitude below minimum face height");
                if(std::abs(sf.normal.dot(plan.frame.n) - (s > 0 ? 1.0 : -1.0))
                   > 1e-9)
                    throw StitchFailure("halfface normal does not match its planar winding");
            }
        }
        // Opposing normals.
        for(const SrcFace& fa : plan.faces[0])
            for(const SrcFace& fb : plan.faces[1])
                if(fa.normal.dot(fb.normal) > -1.0 + 1e-9)
                    throw StitchFailure("opposing interface half-faces are not oriented oppositely");

        // No area overlaps within each set.
        for(int side = 0; side < 2; ++side) {
            auto& fs = plan.faces[side];
            for(size_t i = 0; i < fs.size(); ++i)
                for(size_t j = i+1; j < fs.size(); ++j) {
                    auto inter = clip_polygon(fs[i].p2, fs[j].p2, plan.ccw[side]);
                    if(std::abs(polygon_area(inter)) > 1e-12)
                        throw StitchFailure("input faces of one set overlap in area");
                }
        }
    }

    /// Convex allowing collinear boundary split points; reflex corners fail.
    static bool is_strictly_convex(const std::vector<P2>& poly, bool ccw) {
        const double want = ccw ? 1.0 : -1.0;
        for(size_t i = 0; i < poly.size(); ++i) {
            const P2& a = poly[i];
            const P2& b = poly[(i+1) % poly.size()];
            const P2& c = poly[(i+2) % poly.size()];
            if(want * orient2(a,b,c) < -orient_tol(a,b,c)) return false;
        }
        return true;
    }

    void build_source_edges(Plan& plan) {
        std::set<EdgeHandle> seen[2];
        for(int side = 0; side < 2; ++side) {
            for(size_t fi = 0; fi < plan.faces[side].size(); ++fi) {
                const SrcFace& sf = plan.faces[side][fi];
                plan.source_fhs.insert(sf.fh);
                for(size_t i = 0; i < sf.verts.size(); ++i) {
                    const VH v0 = sf.verts[i];
                    const VH v1 = sf.verts[(i+1) % sf.verts.size()];
                    const HEH heh = mesh_.find_halfedge(v0, v1);
                    if(!heh.is_valid())
                        throw StitchFailure("internal error: source half-edge not found");
                    const EH eh = mesh_.edge_handle(heh);
                    plan.source_ehs.insert(eh);
                    if(!seen[side].insert(eh).second) continue;
                    SrcEdge se;
                    se.side = side;
                    se.face = static_cast<int>(fi);
                    se.uid = static_cast<int>(plan.edges[side].size());
                    se.eh = eh;
                    se.v0 = v0; se.v1 = v1;
                    se.a = sf.p2[i];
                    se.b = sf.p2[(i+1) % sf.verts.size()];
                    se.len = dist2(se.a, se.b);
                    plan.edges[side].push_back(std::move(se));
                }
            }
        }
    }

    void build_events(Plan& plan) {
        EventStore store;
        // Endpoint events first, tagged with their source vertex.
        for(int side = 0; side < 2; ++side) {
            for(SrcEdge& se : plan.edges[side]) {
                int id0 = store.get(se.a, plan.frame.to3(se.a));
                int id1 = store.get(se.b, plan.frame.to3(se.b));
                attach_source(store[id0], side, se.v0);
                attach_source(store[id1], side, se.v1);
                se.events.push_back({0.0, id0});
                se.events.push_back({1.0, id1});
            }
        }
        // All cross-side edge interactions.
        for(SrcEdge& e : plan.edges[0])
            for(SrcEdge& f : plan.edges[1])
                register_edge_pair_events(e, f, store, plan.frame);

        plan.events.reserve(store.size());
        for(size_t i = 0; i < store.size(); ++i)
            plan.events.push_back(store[i]);

        // Sort edge event lists, deduplicate and remember incident edges.
        for(int side = 0; side < 2; ++side) {
            for(SrcEdge& se : plan.edges[side]) {
                auto& ev = se.events;
                std::sort(ev.begin(), ev.end());
                ev.erase(std::unique(ev.begin(), ev.end(),
                    [](const std::pair<double,int>& x,
                       const std::pair<double,int>& y) { return x.second == y.second; }),
                    ev.end());
                for(auto pr : ev)
                    if(std::find(plan.events[pr.second].edges.begin(),
                                 plan.events[pr.second].edges.end(),
                                 se.uid) == plan.events[pr.second].edges.end())
                        plan.events[pr.second].edges.push_back(se.uid);
            }
        }
    }

    static void attach_source(Event& ev, int side, VertexHandle vh) {
        for(auto pr : ev.sources)
            if(pr.first == side && pr.second == vh) return;
        ev.sources.push_back({side, vh});
    }

    void check_event_separation(Plan& plan) {
        // Events were already merged at EPS_PLANE; distinct events must be
        // separated by at least MIN_EVENT_DIST.
        std::map<std::pair<long long,long long>, std::vector<int>> grid;
        const double cell = MIN_EVENT_DIST;
        for(size_t i = 0; i < plan.events.size(); ++i) {
            const P2& p = plan.events[i].p;
            long long cx = std::llround(std::floor(p[0] / cell));
            long long cy = std::llround(std::floor(p[1] / cell));
            for(long long dx = -1; dx <= 1; ++dx)
                for(long long dy = -1; dy <= 1; ++dy) {
                    auto it = grid.find({cx+dx, cy+dy});
                    if(it == grid.end()) continue;
                    for(int j : it->second)
                        if(dist2(plan.events[j].p, p) < MIN_EVENT_DIST)
                            throw StitchFailure(
                                "interface events closer than minimum event distance");
                }
            grid[{cx,cy}].push_back(static_cast<int>(i));
        }
    }

    void build_overlay(Plan& plan) {
        // Overlay edges from the event chains of every source edge.
        std::map<std::pair<int,int>, int> oe_index;
        for(int side = 0; side < 2; ++side) {
            for(SrcEdge& se : plan.edges[side]) {
                for(size_t k = 1; k < se.events.size(); ++k) {
                    int e0 = se.events[k-1].second;
                    int e1 = se.events[k].second;
                    const double len = dist2(plan.events[e0].p, plan.events[e1].p);
                    if(len < MIN_EDGE_LEN)
                        throw StitchFailure(
                            "output interface edge shorter than minimum edge length");
                    auto key = std::make_pair(std::min(e0,e1), std::max(e0,e1));
                    if(!oe_index.count(key)) {
                        oe_index[key] = static_cast<int>(plan.oedges.size());
                        plan.oedges.push_back(OverlayEdge{std::min(e0,e1),
                                                           std::max(e0,e1), len});
                    }
                }
            }
        }

        // Overlay cells from pairwise positive-area face intersections.
        for(size_t ia = 0; ia < plan.faces[0].size(); ++ia) {
            const SrcFace& fa = plan.faces[0][ia];
            for(size_t ib = 0; ib < plan.faces[1].size(); ++ib) {
                const SrcFace& fb = plan.faces[1][ib];
                std::vector<P2> inter = clip_polygon(fa.p2, fb.p2, plan.ccw[1]);
                if(inter.empty()) continue;
                inter = remove_collinear(inter);
                if(inter.size() < 3) continue; // collapsed to a line or point
                double area = std::abs(polygon_area(inter));
                if(area < 0.5 * MIN_EDGE_LEN * MIN_HEIGHT) continue; // zero-area contact
                if(min_fan_height(inter) < MIN_HEIGHT)
                    throw StitchFailure("output interface polygon is near-degenerate");
                for(size_t k = 0; k < inter.size(); ++k)
                    if(dist2(inter[k], inter[(k+1)%inter.size()]) < MIN_EDGE_LEN)
                        throw StitchFailure(
                            "output interface edge shorter than minimum edge length");

                OverlayCell oc;
                oc.fa = static_cast<int>(ia);
                oc.fb = static_cast<int>(ib);
                oc.area = area;
                const bool want_ccw = plan.ccw[0];
                if((polygon_area(inter) > 0.0) != want_ccw)
                    std::reverse(inter.begin(), inter.end());
                for(const P2& p : inter) oc.loop.push_back(snap_event(plan, p));
                plan.cells.push_back(std::move(oc));
            }
        }
        if(plan.cells.empty())
            throw StitchFailure("interfaces have no positive-area intersection");
    }

    static std::vector<P2> remove_collinear(std::vector<P2> poly) {
        bool changed = true;
        while(changed && poly.size() > 3) {
            changed = false;
            // 1) drop consecutive duplicates produced on shared edges
            for(size_t i = 0; i < poly.size(); ++i) {
                const P2& a = poly[i];
                const P2& b = poly[(i+1) % poly.size()];
                if(dist2(a,b) <= EPS_PLANE) {
                    poly.erase(poly.begin() + static_cast<long>((i+1) % poly.size()));
                    changed = true;
                    break;
                }
            }
            if(changed) continue;
            // 2) drop collinear middle points
            for(size_t i = 0; i < poly.size(); ++i) {
                const P2& a = poly[(i+poly.size()-1) % poly.size()];
                const P2& b = poly[i];
                const P2& c = poly[(i+1) % poly.size()];
                if(std::abs(orient2(a,b,c)) <= orient_tol(a,b,c)) {
                    poly.erase(poly.begin() + static_cast<long>(i));
                    changed = true;
                    break;
                }
            }
        }
        return poly;
    }

    int snap_event(Plan& plan, const P2& p) {
        double best = std::numeric_limits<double>::infinity();
        int best_id = -1;
        for(size_t i = 0; i < plan.events.size(); ++i) {
            const double d = dist2(plan.events[i].p, p);
            if(d < best) { best = d; best_id = static_cast<int>(i); }
        }
        if(best > EPS_PLANE)
            throw StitchFailure("internal error: intersection vertex is not an event");
        return best_id;
    }

    void check_coverage(Plan& plan) {
        double area_a = 0.0, area_b = 0.0, area_inter = 0.0;
        for(const SrcFace& sf : plan.faces[0]) area_a += sf.area;
        for(const SrcFace& sf : plan.faces[1]) area_b += sf.area;
        for(const OverlayCell& oc : plan.cells) area_inter += oc.area;
        const double tol = 1e-8 + 1e-9 * std::max(1.0, area_a);
        if(std::abs(area_a - area_b) > tol)
            throw StitchFailure("the two interface sides cover different regions");
        if(std::abs(area_inter - area_a) > tol)
            throw StitchFailure("interface intersections do not cover the source faces");
    }

    /// Validate the optional hf:uv property on every halfface that will be
    /// rewritten (source faces and incident side faces) before any edit.
    void validate_uv(Plan& plan) {
        auto prop = mesh_.get_halfface_property<std::vector<double>>("hf:uv");
        if(!prop.has_value()) return;
        auto& uv = *prop;
        std::set<FaceHandle> candidates = plan.source_fhs;
        for(EH eh : plan.source_ehs)
            for(HEH heh : mesh_.edge_halfedges(eh))
                for(HFH hfh : mesh_.halfedge_halffaces(heh))
                    candidates.insert(mesh_.face_handle(hfh));
        auto check_hfh = [&](HFH hfh) {
            const std::vector<double>& vals = uv[hfh];
            if(vals.empty()) return; // no UV data on this halfface
            const size_t n = mesh_.face(mesh_.face_handle(hfh)).halfedges().size();
            if(vals.size() != 2 * n)
                throw StitchFailure("hf:uv length does not match halfface corners");
            for(double x : vals)
                if(!std::isfinite(x))
                    throw StitchFailure("hf:uv contains non-finite values");
        };
        for(int side = 0; side < 2; ++side)
            for(const SrcFace& sf : plan.faces[side])
                check_hfh(sf.hfh);
        for(FH fh : candidates) {
            if(plan.source_fhs.count(fh)) continue;
            check_hfh(mesh_.halfface_handle(fh, 0));
            check_hfh(mesh_.halfface_handle(fh, 1));
        }
    }
};

// ---------------------------------------------------------------------------
// Commit: apply the planned overlay to the mesh locally.
// ---------------------------------------------------------------------------

class Commit {
public:
    Commit(GeometricPolyhedralMeshV3d& mesh, Plan& plan)
        : m_(mesh), p_(plan) {}

    std::vector<StitchedFace> run() {
        resolve_events();
        create_chains_and_merges();
        collect_rewire_faces();
        rewire_side_faces();
        create_interface_faces();
        rewire_cells();
        detach_and_delete_sources();
        reorder_touched_edges();
        transfer_properties();
        sort_records();
        return records_;
    }

private:
    GeometricPolyhedralMeshV3d& m_;
    Plan& p_;
    std::map<EdgeHandle, std::vector<HalfEdgeHandle>> chains_;
    std::map<EdgeHandle, EdgeHandle> edge_redirect_;
    std::set<FaceHandle> rewire_faces_;
    std::set<EdgeHandle> touched_edges_;
    std::vector<StitchedFace> records_;

    VertexHandle survivor(int event_id) { return p_.events[event_id].resolved; }

    /// Map a vertex that was welded away onto its surviving vertex.
    VH resolve(VH vh) const {
        auto it = p_.vertex_merges.find(vh);
        return it == p_.vertex_merges.end() ? vh : it->second;
    }

    void resolve_events() {
        for(Event& ev : p_.events) {
            VertexHandle best(-1);
            for(auto pr : ev.sources) {
                const VH vh = pr.second;
                if(!best.is_valid() || vh.idx() < best.idx()) best = vh;
            }
            if(best.is_valid()) {
                if((m_.vertex(best) - ev.p3).norm() > MAX_ERR)
                    throw StitchFailure("merged event position exceeds error budget");
                ev.resolved = best;
                for(auto pr : ev.sources)
                    if(pr.second != best)
                        p_.vertex_merges.emplace(pr.second, best);
            } else {
                ev.resolved = m_.add_vertex(ev.p3);
            }
        }
    }

    /// Half-edge along edge (a->b), creating the edge if it does not exist.
    HalfEdgeHandle oriented_he(VH a, VH b) {
        HEH heh = m_.find_halfedge(a, b);
        if(heh.is_valid()) return heh;
        EH eh = m_.add_edge(a, b);
        touched_edges_.insert(eh);
        return m_.halfedge_handle(eh, 0);
    }

    void create_chains_and_merges() {
        // Build the chain of new (or existing) half-edges per source edge.
        for(int side = 0; side < 2; ++side) {
            for(const SrcEdge& se : p_.edges[side]) {
                std::vector<HEH>& chain = chains_[se.eh];
                for(size_t k = 1; k < se.events.size(); ++k) {
                    VH v0 = survivor(se.events[k-1].second);
                    VH v1 = survivor(se.events[k].second);
                    if(v0 == v1) continue;
                    HEH heh = oriented_he(v0, v1);
                    touched_edges_.insert(m_.edge_handle(heh));
                    chain.push_back(heh);
                }
            }
        }

        // Weld merged-away vertices onto their survivors.
        for(const auto& pair : p_.vertex_merges) {
            const VH lv = pair.first;
            const VH sv = pair.second;
            std::vector<EH> incident;
            for(HEH heh : StitchKernelAccess::outgoing(m_, lv))
                incident.push_back(m_.edge_handle(heh));
            for(EH eh : incident) {
                if(m_.is_deleted(eh)) continue;
                VH f = m_.edge(eh).from_vertex();
                VH t = m_.edge(eh).to_vertex();
                const VH nf = (f == lv) ? sv : f;
                const VH nt = (t == lv) ? sv : t;
                HEH existing = m_.find_halfedge(nf, nt);
                if(existing.is_valid() && m_.edge_handle(existing) != eh) {
                    edge_redirect_[eh] = m_.edge_handle(existing);
                    StitchKernelAccess::mark_edge_deleted(m_, eh);
                } else {
                    m_.set_edge(eh, nf, nt);
                    touched_edges_.insert(eh);
                }
            }
            StitchKernelAccess::mark_vertex_deleted(m_, lv);
        }
    }

    void collect_rewire_faces() {
        // Every face sharing a source edge or a merged vertex must be rewired.
        for(EH eh : p_.source_ehs) {
            touched_edges_.insert(eh);
            for(HEH heh : m_.edge_halfedges(eh))
                for(HFH hfh : m_.halfedge_halffaces(heh))
                    if(!p_.source_fhs.count(m_.face_handle(hfh)))
                        rewire_faces_.insert(m_.face_handle(hfh));
        }
        for(const auto& pair : p_.vertex_merges) {
            for(HEH heh : StitchKernelAccess::outgoing(m_, pair.second)) {
                const EH eh = m_.edge_handle(heh);
                touched_edges_.insert(eh);
                for(HFH hfh : m_.halfedge_halffaces(heh))
                    if(!p_.source_fhs.count(m_.face_handle(hfh)))
                        rewire_faces_.insert(m_.face_handle(hfh));
            }
        }
    }

    /// Rebuild one face's half-edge loop, splicing edge chains and redirects.
    std::vector<HEH> rebuilt_loop(FaceHandle fh) {
        std::vector<HEH> out;
        const std::vector<HEH>& old = m_.face(fh).halfedges();
        for(HEH heh : old) {
            const EH eh = m_.edge_handle(heh);
            auto chain_it = chains_.find(eh);
            if(chain_it != chains_.end()) {
                const auto& chain = chain_it->second;
                // The chain follows the source halfface traversal direction;
                // compare via surviving vertices because the source edge's
                // endpoints may have been welded away.
                const VH logical_from = resolve(m_.from_vertex_handle(heh));
                const bool reverse = chain.empty() ? false :
                    (logical_from !=
                     m_.from_vertex_handle(chain.front()));
                if(!reverse) {
                    for(HEH h : chain) out.push_back(h);
                } else {
                    for(auto it = chain.rbegin();
                        it != chain.rend(); ++it)
                        out.push_back(m_.opposite_halfedge_handle(*it));
                }
                continue;
            }
            auto red_it = edge_redirect_.find(eh);
            if(red_it != edge_redirect_.end()) {
                const EH ne = red_it->second;
                // The old edge was deleted in a vertex merge: map its
                // original endpoints onto the surviving vertices before
                // choosing the half-edge orientation.
                const VH from = resolve(m_.from_vertex_handle(heh));
                const HEH h0 = m_.halfedge_handle(ne, 0);
                out.push_back(m_.from_vertex_handle(h0) == from
                                  ? h0
                                  : m_.opposite_halfedge_handle(h0));
                continue;
            }
            out.push_back(heh);
        }
        // Sanity: the loop is closed.
        if(out.size() >= 2) {
            for(size_t i = 0; i < out.size(); ++i) {
                const HEH cur = out[i];
                const HEH nxt = out[(i+1) % out.size()];
                if(m_.to_vertex_handle(cur) != m_.from_vertex_handle(nxt))
                    throw StitchFailure("internal error: rewired face loop is not closed");
            }
        }
        return out;
    }

    void rewire_side_faces() {
        for(FH fh : rewire_faces_) {
            if(m_.is_deleted(fh)) continue;
            // Capture UV data before changing the loop.
            auto uvprop = m_.get_halfface_property<std::vector<double>>("hf:uv");
            std::vector<double> uv0, uv1;
            const bool have_uv = uvprop.has_value() &&
                                 !(*uvprop)[m_.halfface_handle(fh, 0)].empty();
            if(have_uv) {
                uv0 = (*uvprop)[m_.halfface_handle(fh, 0)];
                uv1 = (*uvprop)[m_.halfface_handle(fh, 1)];
            }
            const std::vector<HEH> old_loop = m_.face(fh).halfedges();
            std::vector<HEH> new_loop = rebuilt_loop(fh);
            m_.set_face(fh, new_loop);
            for(HEH heh : new_loop) touched_edges_.insert(m_.edge_handle(heh));

            if(have_uv)
                interpolate_side_face_uv(fh, old_loop, new_loop, *uvprop, uv0, uv1);
        }
    }

    /// Linearly interpolate hf:uv along the original edges for inserted
    /// corners of a non-interface face.
    void interpolate_side_face_uv(FH fh, const std::vector<HEH>& old_loop,
                                  const std::vector<HEH>& new_loop,
                                  PropertyPtr<std::vector<double>, Entity::HalfFace>& uv,
                                  const std::vector<double>& uv0,
                                  const std::vector<double>& uv1) {
        std::map<VH, std::array<double,2>> corner_uv;
        for(size_t i = 0; i < old_loop.size(); ++i) {
            corner_uv[m_.from_vertex_handle(old_loop[i])] = {uv0[2*i], uv0[2*i+1]};
        }
        std::vector<double> out0;
        out0.reserve(2 * new_loop.size());
        for(size_t i = 0; i < new_loop.size(); ++i) {
            const VH v = m_.from_vertex_handle(new_loop[i]);
            auto it = corner_uv.find(v);
            if(it != corner_uv.end()) {
                out0.push_back(it->second[0]);
                out0.push_back(it->second[1]);
            } else {
                // Inserted point: locate the old edge it lies on.
                const P3& p = m_.vertex(v);
                bool done = false;
                for(HEH old_heh : old_loop) {
                    const VH a = m_.from_vertex_handle(old_heh);
                    const VH b = m_.to_vertex_handle(old_heh);
                    const P3 pa = m_.vertex(a), pb = m_.vertex(b);
                    const P3 d = pb - pa;
                    const double ll = d.dot(d);
                    if(ll <= 0.0) continue;
                    const double t = (p - pa).dot(d) / ll;
                    if(t < 0.0 || t > 1.0) continue;
                    if((pa + d * t - p).norm() > EPS_PLANE) continue;
                    auto ua = corner_uv.find(a);
                    auto ub = corner_uv.find(b);
                    if(ua == corner_uv.end() || ub == corner_uv.end()) break;
                    out0.push_back((1.0-t)*ua->second[0] + t*ub->second[0]);
                    out0.push_back((1.0-t)*ua->second[1] + t*ub->second[1]);
                    done = true;
                    break;
                }
                if(!done)
                    throw StitchFailure("could not locate inserted corner for UV interpolation");
            }
        }
        if(out0.size() != 2 * new_loop.size())
            throw StitchFailure("side face UV interpolation produced wrong length");
        uv[m_.halfface_handle(fh, 0)] = out0;
        // The opposite halfface's corner i is the loop-closure counterpart
        // of corner (n-i) mod n of halfface 0.
        const size_t n = new_loop.size();
        std::vector<double> out1(out0.size());
        for(size_t i = 0; i < n; ++i) {
            const size_t j = (n - i) % n;
            out1[2*i]     = out0[2*j];
            out1[2*i + 1] = out0[2*j + 1];
        }
        uv[m_.halfface_handle(fh, 1)] = std::move(out1);
        (void)uv1;
    }

    void create_interface_faces() {
        // Map (source face index per side) -> list of new halffaces.
        std::map<int, std::vector<HFH>> by_a, by_b;
        for(const OverlayCell& oc : p_.cells) {
            std::vector<VH> loop;
            loop.reserve(oc.loop.size());
            for(int ev : oc.loop) loop.push_back(survivor(ev));
            // OverlayCell loops follow the side-0 winding; add_face's
            // halfface 0 must match that orientation exactly.
            if(!p_.ccw[0]) std::reverse(loop.begin(), loop.end());
            FH nf = m_.add_face(loop);
            if(!nf.is_valid())
                throw StitchFailure("failed to create stitched interface face");
            for(HEH heh : m_.face(nf).halfedges())
                touched_edges_.insert(m_.edge_handle(heh));

            // add_face may flip the orientation when it reuses an existing
            // edge whose stored direction disagrees with the requested loop.
            const HFH h0 = m_.halfface_handle(nf, 0);
            HFH side_a, side_b;
            if(halfface_matches_winding(h0, p_.ccw[0])) {
                side_a = h0;
                side_b = m_.opposite_halfface_handle(h0);
            } else {
                side_b = h0;
                side_a = m_.opposite_halfface_handle(h0);
            }
            by_a[oc.fa].push_back(side_a);
            by_b[oc.fb].push_back(side_b);

            StitchedFace rec;
            rec.face = nf;
            rec.source_a = p_.faces[0][oc.fa].hfh;
            rec.source_b = p_.faces[1][oc.fb].hfh;
            rec.side_a = side_a;
            rec.side_b = side_b;
            records_.push_back(rec);
        }
        replacement_a_ = std::move(by_a);
        replacement_b_ = std::move(by_b);
    }

    bool halfface_matches_winding(HFH hfh, bool want_ccw) {
        std::vector<P2> poly;
        for(VH v : m_.halfface_vertices(hfh))
            poly.push_back(p_.frame.to2(m_.vertex(v)));
        // Signed area is robust even when the first corners are collinear.
        const bool is_ccw = polygon_area(poly) > 0.0;
        return is_ccw == want_ccw;
    }

    std::map<int, std::vector<HFH>> replacement_a_, replacement_b_;

    void rewire_cells() {
        for(int side = 0; side < 2; ++side) {
            auto& replacements = (side == 0) ? replacement_a_ : replacement_b_;
            std::set<CH> cells;
            for(size_t fi = 0; fi < p_.faces[side].size(); ++fi)
                cells.insert(p_.faces[side][fi].cell);
            for(CH ch : cells) {
                std::vector<HFH> new_hfs;
                for(HFH old_hfh : m_.cell(ch).halffaces()) {
                    const FH old_fh = m_.face_handle(old_hfh);
                    if(!p_.source_fhs.count(old_fh)) {
                        new_hfs.push_back(old_hfh);
                        continue;
                    }
                    // Find the source face index.
                    int idx = -1;
                    for(size_t fi = 0; fi < p_.faces[side].size(); ++fi)
                        if(p_.faces[side][fi].fh == old_fh) { idx = (int)fi; break; }
                    if(idx < 0)
                        throw StitchFailure("internal error: unknown source face in cell");
                    const auto& repl = replacements[idx];
                    for(HFH h : repl) new_hfs.push_back(h);
                }
                m_.set_cell(ch, new_hfs);
            }
        }
    }

    /// Remove source-face incidences from edge rings, then flag deletions.
    void detach_and_delete_sources() {
        for(FH sfh : p_.source_fhs) {
            for(HEH heh : m_.face(sfh).halfedges()) {
                const HFH hf0 = m_.halfface_handle(sfh, 0);
                const HFH hf1 = m_.halfface_handle(sfh, 1);
                auto& l0 = StitchKernelAccess::incident(m_, heh);
                l0.erase(std::remove(l0.begin(), l0.end(), hf0), l0.end());
                auto& l1 = StitchKernelAccess::incident(
                    m_, m_.opposite_halfedge_handle(heh));
                l1.erase(std::remove(l1.begin(), l1.end(), hf1), l1.end());
            }
            StitchKernelAccess::mark_face_deleted(m_, sfh);
        }
        // Source edges that were fully replaced are dead; surviving edges
        // (single-event chains reusing the old handle) stay alive.
        for(EH eh : p_.source_ehs) {
            if(m_.is_deleted(eh)) continue;
            bool referenced = false;
            for(HEH heh : m_.edge_halfedges(eh))
                for(HFH hfh : m_.halfedge_halffaces(heh))
                    if(!m_.is_deleted(hfh)) { referenced = true; break; }
            if(!referenced) StitchKernelAccess::mark_edge_deleted(m_, eh);
        }
        // Merged-away vertices were flagged during merging.
    }

    void reorder_touched_edges() {
        for(EH eh : touched_edges_) {
            if(m_.is_deleted(eh)) continue;
            m_.reorder_incident_halffaces(eh);
        }
    }

    // --- property transfer -------------------------------------------------

    void transfer_properties() {
        // Face properties: copy from the a-side source face.
        auto fprops = StitchKernelAccess::properties(m_, EntityType::Face);
        for(const StitchedFace& r : records_) {
            const FH src = m_.face_handle(r.source_a);
            for(auto& prop : fprops) prop->copy(src.uidx(), r.face.uidx());
        }

        // Half-face properties: generic copy from the respective source hfh,
        // then hf:uv is overwritten with interpolated values.
        auto hprops = StitchKernelAccess::properties(m_, EntityType::HalfFace);
        for(const StitchedFace& r : records_) {
            for(auto& prop : hprops) {
                prop->copy(r.source_a.uidx(), r.side_a.uidx());
                prop->copy(r.source_b.uidx(), r.side_b.uidx());
            }
        }
        interpolate_interface_uv();
    }

    /// Piecewise-affine fan interpolation of hf:uv onto the new corners.
    void interpolate_interface_uv() {
        auto prop = m_.get_halfface_property<std::vector<double>>("hf:uv");
        if(!prop.has_value()) return;
        auto& uv = *prop;
        for(const StitchedFace& r : records_) {
            interpolate_one_uv(r.source_a, r.side_a, uv, true);
            interpolate_one_uv(r.source_b, r.side_b, uv, false);
        }
    }

    void interpolate_one_uv(HFH src, HFH dst,
                            PropertyPtr<std::vector<double>, Entity::HalfFace>& uv,
                            bool side_a) {
        const std::vector<double>& suv = uv[src];
        if(suv.empty()) return;
        std::vector<VH> src_verts;
        for(VH v : m_.halfface_vertices(src)) src_verts.push_back(v);
        const size_t n = src_verts.size();
        std::vector<P2> sp;
        sp.reserve(n);
        for(VH v : src_verts) sp.push_back(p_.frame.to2(m_.vertex(v)));

        std::vector<VH> dst_verts;
        for(VH v : m_.halfface_vertices(dst)) dst_verts.push_back(v);

        std::vector<double> out;
        out.reserve(2 * dst_verts.size());
        for(VH v : dst_verts) {
            const P2 q = p_.frame.to2(m_.vertex(v));
            std::array<double,2> val = fan_uv(sp, suv, q);
            out.push_back(val[0]);
            out.push_back(val[1]);
        }
        if(out.size() != 2 * dst_verts.size())
            throw StitchFailure("interface UV interpolation produced wrong length");
        uv[dst] = std::move(out);
        (void)side_a;
    }

    static std::array<double,2>
    fan_uv(const std::vector<P2>& sp, const std::vector<double>& suv, const P2& q) {
        const P2& o = sp[0];
        for(size_t i = 1; i + 1 < sp.size(); ++i) {
            const P2& a = sp[i];
            const P2& b = sp[i+1];
            const double den = cross2(sub2(a,o), sub2(b,o));
            if(std::abs(den) <= 0.0) continue;
            const double l0 = cross2(sub2(a,q), sub2(b,q)) / den;
            const double l1 = cross2(sub2(b,q), sub2(o,q)) / den;
            const double l2 = cross2(sub2(o,q), sub2(a,q)) / den;
            const double eps = EPS_PLANE * 10.0;
            if(l0 >= -eps && l1 >= -eps && l2 >= -eps &&
               l0 <= 1.0+eps && l1 <= 1.0+eps && l2 <= 1.0+eps) {
                auto uv_at = [&](size_t k) {
                    return std::array<double,2>{suv[2*k], suv[2*k+1]};
                };
                const auto u0 = uv_at(0);
                const auto u1 = uv_at(i);
                const auto u2 = uv_at(i+1);
                return {l0*u0[0] + l1*u1[0] + l2*u2[0],
                        l0*u0[1] + l1*u1[1] + l2*u2[1]};
            }
        }
        // Fallback: nearest corner (point should always lie in the fan).
        size_t best = 0;
        double bd = std::numeric_limits<double>::infinity();
        for(size_t i = 0; i < sp.size(); ++i) {
            const double d = dist2(sp[i], q);
            if(d < bd) { bd = d; best = i; }
        }
        return {suv[2*best], suv[2*best+1]};
    }

    void sort_records() {
        std::sort(records_.begin(), records_.end(),
            [](const StitchedFace& x, const StitchedFace& y) {
                if(x.source_a.idx() != y.source_a.idx())
                    return x.source_a.idx() < y.source_a.idx();
                if(x.source_b.idx() != y.source_b.idx())
                    return x.source_b.idx() < y.source_b.idx();
                return x.face.idx() < y.face.idx();
            });
    }
};

} // anonymous namespace

// ===========================================================================
// Entry point
// ===========================================================================

std::vector<StitchedFace>
stitch_interfaces(GeometricPolyhedralMeshV3d& mesh,
                  const std::vector<HalfFaceHandle>& a_in,
                  const std::vector<HalfFaceHandle>& b_in)
{
    // Planning performs every geometric and topological validation before
    // the mesh is touched; returning an empty plan means both sets are empty.
    std::unique_ptr<Plan> plan = Planner(mesh, a_in, b_in).run();
    if(!plan) return {};

    Commit commit(mesh, *plan);
    return commit.run();
}

} // namespace unstable
} // namespace OpenVolumeMesh
