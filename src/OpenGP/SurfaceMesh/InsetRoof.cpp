#include <OpenGP/SurfaceMesh/InsetRoof.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <vector>

//=============================================================================
namespace OpenGP {
//=============================================================================

namespace {

using std::vector;
using P2 = Eigen::Vector2d;
using P3 = Eigen::Vector3d;

const double INF_TIME = 1e100;

static inline double cross2(const P2& a, const P2& b) {
    return a.x()*b.y() - a.y()*b.x();
}

static inline P2 left_normal(const P2& dir) {
    return P2(-dir.y(), dir.x());
}

//=============================================================================
// Straight skeleton wavefront engine (runs in unitized 2D coordinates)
//=============================================================================

struct Site {
    SurfaceMesh::Vertex   vertex;
    SurfaceMesh::Halfedge h;       // region-side boundary halfedge
    P2                    p;
};

struct WFNode {
    int    id = -1;
    P2     a, b;                   // trajectory p(t) = a + b*t
    double tbirth = 0.0;
    int    e_prev = -1;            // wavefront edge ending here
    int    e_next = -1;            // wavefront edge starting here
    int    lav = -1;
    bool   alive = false;
};

struct WFEdge {
    int    id = -1;
    int    u = -1, v = -1;         // directed u -> v
    int    site = -1;
    bool   alive = false;
    double ts = 0.0, te = INF_TIME;
    P2     n;                      // fixed unit left normal of the site line
    double c0 = 0.0;               // n . x = c0 + speed*t
    double speed = 1.0;            // +1 outer boundary, -1 hole
    bool   hole = false;
    SurfaceMesh::Halfedge h;
};

struct LAV {
    vector<int> nodes;
    bool alive = true;
    bool hole = false;
};

struct SNode { int uid; P2 a, b; };
struct SEdge {
    int u = -1, v = -1;
    int site = -1;
    P2 n; double c0 = 0.0, speed = 1.0;
    bool hole = false;
    SurfaceMesh::Halfedge h;
};
struct SRing { vector<int> edges; bool hole = false; };
struct Slab {
    double t0 = 0.0, t1 = INF_TIME;
    vector<SEdge> edges;
    vector<SNode> nodes;
    vector<SRing> rings;
};

class Skeleton {
public:
    double eps;
    vector<Site>   sites;
    vector<WFNode> nodes;
    vector<WFEdge> edges;
    vector<LAV>    lavs;
    vector<Slab>   slabs;

    explicit Skeleton(double e) : eps(e) {}

    P2 node_at(int nid, double t) const {
        return nodes[nid].a + nodes[nid].b * t;
    }

    // trajectory of a node born at birth_point, incident to edges ep/en
    void set_trajectory(WFNode& nd, double t, const P2& birth_point) {
        const WFEdge& ep = edges[nd.e_prev];
        const WFEdge& en = edges[nd.e_next];
        double det = cross2(ep.n, en.n);
        if (std::abs(det) > eps) {
            P2 rhs0(ep.c0, en.c0), rhss(ep.speed, en.speed);
            nd.a = P2((en.n.y()*rhs0.x() - ep.n.y()*rhs0.y()) / det,
                      (ep.n.x()*rhs0.y() - en.n.x()*rhs0.x()) / det);
            nd.b = P2((en.n.y()*rhss.x() - ep.n.y()*rhss.y()) / det,
                      (ep.n.x()*rhss.y() - en.n.x()*rhss.x()) / det);
        } else {
            // collinear incident sites: the subdivision vertex rides the line
            nd.b = ep.speed * ep.n;
            nd.a = birth_point - nd.b * t;
        }
    }

    int add_edge(int u, int v, int site, bool hole, const P2& n, double c0,
                 double speed, SurfaceMesh::Halfedge h, double t) {
        WFEdge e;
        e.id = (int)edges.size();
        e.u = u; e.v = v; e.site = site; e.alive = true;
        e.ts = t; e.n = n; e.c0 = c0; e.speed = speed; e.hole = hole; e.h = h;
        edges.push_back(e);
        return e.id;
    }

    void initialize(const vector<vector<int>>& loops,
                    const vector<bool>& loop_hole) {
        for (size_t k = 0; k < loops.size(); ++k) {
            const auto& loop = loops[k];
            int m = (int)loop.size();
            vector<int> enodes(m), eids(m);
            int lav_id = (int)lavs.size();
            for (int i = 0; i < m; ++i) {
                WFNode nd;
                nd.id = (int)nodes.size();
                nd.tbirth = 0.0; nd.alive = true; nd.lav = lav_id;
                nodes.push_back(nd);
                enodes[i] = nd.id;
            }
            for (int i = 0; i < m; ++i) {
                const Site& s  = sites[loop[i]];
                const Site& sn = sites[loop[(i+1) % m]];
                P2 dir = sn.p - s.p;
                dir /= dir.norm();
                P2 n = left_normal(dir);
                // For both the CCW outer loop and the CW hole loops the left
                // normal of a directed boundary edge points into the region.
                // Every edge therefore offsets toward the region at unit
                // speed; the hole expands because its edges move into it.
                double speed = 1.0;
                eids[i] = add_edge(enodes[i], enodes[(i+1) % m], loop[i],
                                   loop_hole[k], n, n.dot(s.p), speed, s.h, 0.0);
            }
            for (int i = 0; i < m; ++i) {
                WFNode& nd = nodes[enodes[i]];
                nd.e_prev = eids[(i+m-1) % m];
                nd.e_next = eids[i];
                set_trajectory(nd, 0.0, sites[loop[i]].p);
            }
            LAV lav;
            lav.alive = true;
            lav.hole = loop_hole[k];
            lav.nodes = enodes;
            lavs.push_back(lav);
        }
    }

    //-------------------------------------------------------------------------
    struct Event {
        double t;
        int    kind;          // 0 edge event, 1 split/merge event
        int    a, b;          // edge event: edge id; split: node, hit edge
        bool   cross;
    };

    // time when node nid reaches the supporting line of edge eid
    double reach_line_time(int nid, int eid, double tcur) const {
        const WFNode& nd = nodes[nid];
        const WFEdge& e  = edges[eid];
        double denom = e.n.dot(nd.b) - e.speed;
        if (std::abs(denom) <= eps) return INF_TIME;
        double t = (e.c0 - e.n.dot(nd.a)) / denom;
        if (t < tcur - 10.0*eps) return INF_TIME;
        return t;
    }

    bool on_segment(int eid, double t, const P2& p) const {
        const WFEdge& e = edges[eid];
        P2 A = node_at(e.u, t), B = node_at(e.v, t);
        P2 d = B - A;
        double len2 = d.squaredNorm();
        if (len2 <= eps*eps) return (p - A).norm() <= 50.0*eps;
        double lambda = (p - A).dot(d) / len2;
        return lambda >= -1e-6 && lambda <= 1.0 + 1e-6;
    }

    bool is_reflex(int nid, double tcur) const {
        const WFNode& nd = nodes[nid];
        const WFEdge& ep = edges[nd.e_prev];
        const WFEdge& en = edges[nd.e_next];
        P2 din  = node_at(nid, tcur) - node_at(ep.u, tcur);
        P2 dout = node_at(en.v, tcur) - node_at(nid, tcur);
        if (din.squaredNorm() <= eps*eps || dout.squaredNorm() <= eps*eps)
            return false;
        return cross2(din.normalized(), dout.normalized()) < -eps;
    }

    vector<Event> detect(double tcur) const {
        vector<Event> out;
        for (const LAV& lav : lavs) {
            if (!lav.alive) continue;
            for (int nid : lav.nodes) {
                const WFNode& nd = nodes[nid];
                if (!nd.alive) continue;
                int eid = nd.e_next;
                const WFEdge& e = edges[eid];
                if (!e.alive) continue;

                // edge event: the directed length of e shrinks to zero.
                // the edge direction stays fixed (fixed supporting line).
                P2 d = node_at(e.v, tcur) - node_at(e.u, tcur);
                double L0 = d.norm();
                if (L0 > eps) {
                    d /= L0;
                    double rate = d.dot(nodes[e.v].b - nodes[e.u].b);
                    if (rate < -eps) {
                        double t = tcur + L0 / (-rate);
                        out.push_back(Event{t, 0, eid, -1, false});
                    }
                } else {
                    out.push_back(Event{tcur, 0, eid, -1, false});
                }

                // split event: a reflex node reaches a non-incident edge
                if (is_reflex(nid, tcur)) {
                    double best = INF_TIME;
                    int best_edge = -1;
                    bool best_cross = false;
                    for (const WFEdge& k : edges) {
                        if (!k.alive) continue;
                        if (k.id == nd.e_prev || k.id == eid) continue;
                        if (k.u == nid || k.v == nid) continue;
                        double tk = reach_line_time(nid, k.id, tcur);
                        if (tk >= INF_TIME/2) continue;
                        P2 p = node_at(nid, tk);
                        if (!on_segment(k.id, tk, p)) continue;
                        if (tk < best - eps) {
                            best = tk; best_edge = k.id;
                            best_cross = nodes[k.u].lav != nd.lav;
                        }
                    }
                    if (best_edge >= 0)
                        out.push_back(Event{best, 1, nid, best_edge, best_cross});
                }
            }
        }
        return out;
    }

    //-------------------------------------------------------------------------
    void kill_edge(int eid, double t) {
        if (!edges[eid].alive) return;
        edges[eid].alive = false;
        edges[eid].te = t;
    }

    vector<int> walk_ring(int start) const {
        vector<int> out;
        int cur = start;
        do {
            out.push_back(cur);
            cur = edges[nodes[cur].e_next].v;
        } while (cur != start);
        return out;
    }

    void tag_lav(const vector<int>& ns, int lav_id) {
        for (int nid : ns) { nodes[nid].lav = lav_id; nodes[nid].alive = true; }
    }

    void apply_edge_event(int eid, double t) {
        WFEdge& e = edges[eid];
        if (!e.alive) return;
        int u = e.u, v = e.v;
        WFNode& nu = nodes[u], &nv = nodes[v];
        int lav_id = nu.lav;
        LAV& lav = lavs[lav_id];
        int ep = nu.e_prev, en = nv.e_next;

        if ((int)lav.nodes.size() <= 3) {
            // the whole ring collapses to a point
            for (int x : lav.nodes) {
                kill_edge(nodes[x].e_next, t);
                nodes[x].alive = false;
            }
            lav.alive = false;
            lav.nodes.clear();
            return;
        }

        P2 p = 0.5 * (node_at(u, t) + node_at(v, t));
        kill_edge(eid, t);
        nu.alive = false;
        nv.alive = false;

        WFNode w;
        w.id = (int)nodes.size();
        w.tbirth = t; w.alive = true; w.lav = lav_id;
        w.e_prev = ep; w.e_next = en;
        nodes.push_back(w);
        int wid = w.id;

        edges[ep].v = wid;
        edges[en].u = wid;
        set_trajectory(nodes[wid], t, p);

        lav.nodes = walk_ring(wid);
        tag_lav(lav.nodes, lav_id);
    }

    void apply_split_event(int r, int kid, double t, bool cross) {
        WFNode& nr = nodes[r];
        WFEdge& ek = edges[kid];
        int lav_r = nr.lav;
        int lav_k = nodes[ek.u].lav;
        int er = nr.e_prev;     // a -> r
        int en = nr.e_next;     // r -> b
        int a = edges[er].u;
        int b = edges[en].v;
        int u = ek.u, v = ek.v;
        P2 p = node_at(r, t);

        int site = ek.site;
        bool hole = ek.hole;
        P2 ln = ek.n; double lc0 = ek.c0, lsp = ek.speed;
        SurfaceMesh::Halfedge hh = ek.h;

        kill_edge(er, t);
        kill_edge(en, t);
        kill_edge(kid, t);
        nr.alive = false;

        int w1 = (int)nodes.size(), w2 = w1 + 1;
        WFNode q1; q1.id = w1; q1.tbirth = t; q1.alive = true; nodes.push_back(q1);
        WFNode q2; q2.id = w2; q2.tbirth = t; q2.alive = true; nodes.push_back(q2);

        int e_uw1 = add_edge(u, w1, site, hole, ln, lc0, lsp, hh, t);
        int e_w2v = add_edge(w2, v, site, hole, ln, lc0, lsp, hh, t);
        int e_w1b = add_edge(w1, b, edges[en].site, edges[en].hole,
                             edges[en].n, edges[en].c0, edges[en].speed,
                             edges[en].h, t);
        int e_aw2 = add_edge(a, w2, edges[er].site, edges[er].hole,
                             edges[er].n, edges[er].c0, edges[er].speed,
                             edges[er].h, t);

        nodes[w1].e_prev = e_uw1;
        nodes[w1].e_next = e_w1b;
        nodes[w2].e_prev = e_aw2;
        nodes[w2].e_next = e_w2v;
        set_trajectory(nodes[w1], t, p);
        set_trajectory(nodes[w2], t, p);

        // relink the four surviving outer nodes
        nodes[a].e_next = e_aw2;
        nodes[b].e_prev = e_w1b;
        nodes[u].e_next = e_uw1;
        nodes[v].e_prev = e_w2v;

        if (!cross) {
            // one LAV splits into two rings
            bool hole_flag = lavs[lav_r].hole;
            lavs[lav_r].alive = false;
            lavs[lav_r].nodes.clear();
            int lid1 = (int)lavs.size(), lid2 = lid1 + 1;
            LAV L1; L1.alive = true; L1.hole = hole_flag;
            LAV L2; L2.alive = true; L2.hole = hole_flag;
            L1.nodes = walk_ring(w1);
            L2.nodes = walk_ring(w2);
            lavs.push_back(L1);
            lavs.push_back(L2);
            tag_lav(L1.nodes, lid1);
            tag_lav(L2.nodes, lid2);
        } else {
            // two LAVs fuse into one ring
            bool hole_flag = lavs[lav_r].hole && lavs[lav_k].hole;
            lavs[lav_r].alive = false; lavs[lav_r].nodes.clear();
            lavs[lav_k].alive = false; lavs[lav_k].nodes.clear();
            int lid_new = (int)lavs.size();
            LAV L; L.alive = true; L.hole = hole_flag;
            L.nodes = walk_ring(w1);
            lavs.push_back(L);
            tag_lav(L.nodes, lid_new);
        }
    }

    //-------------------------------------------------------------------------
    void snapshot(double t0) {
        Slab s;
        s.t0 = t0;
        std::map<int,int> node_idx, edge_idx;
        for (const LAV& lav : lavs) {
            if (!lav.alive) continue;
            SRing ring;
            ring.hole = lav.hole;
            for (int nid : lav.nodes) {
                const WFNode& nd = nodes[nid];
                int eid = nd.e_next;
                const WFEdge& e = edges[eid];
                if (!node_idx.count(nd.id)) {
                    node_idx[nd.id] = (int)s.nodes.size();
                    s.nodes.push_back(SNode{nd.id, nd.a, nd.b});
                }
                if (!edge_idx.count(eid)) {
                    edge_idx[eid] = (int)s.edges.size();
                    SEdge se;
                    se.u = e.u; se.v = e.v; se.site = e.site;
                    se.n = e.n; se.c0 = e.c0; se.speed = e.speed;
                    se.hole = e.hole; se.h = e.h;
                    s.edges.push_back(se);
                }
                ring.edges.push_back(edge_idx[eid]);
            }
            s.rings.push_back(ring);
        }
        for (SEdge& se : s.edges) {
            se.u = node_idx[se.u];
            se.v = node_idx[se.v];
        }
        slabs.push_back(s);
    }

    bool any_alive() const {
        for (const LAV& l : lavs) if (l.alive) return true;
        return false;
    }

    void run(double D) {
        snapshot(0.0);
        double tcur = 0.0;
        int guard = 0;
        while (++guard < 1000000) {
            if (!any_alive()) { slabs.back().t1 = tcur; return; }

            vector<Event> ev = detect(tcur);
            if (ev.empty()) { slabs.back().t1 = D; return; }

            double tnext = INF_TIME;
            for (const Event& e : ev) tnext = std::min(tnext, e.t);
            tnext = std::max(tnext, tcur);

            if (tnext >= D - 10.0*eps) {
                slabs.back().t1 = D;           // truncation: cap at D
                return;
            }

            // process the whole simultaneous event cluster at tnext
            double ttarget = tnext;
            bool progressed = false;
            int cluster_guard = 0;
            while (++cluster_guard < 100000) {
                vector<Event> now = detect(ttarget);
                int pick = -1;
                double pick_t = INF_TIME;
                for (size_t i = 0; i < now.size(); ++i) {
                    if (now[i].t <= ttarget + 100.0*eps && now[i].t < pick_t) {
                        pick_t = now[i].t; pick = (int)i;
                    }
                }
                if (pick < 0) break;
                const Event& e = now[pick];
                if (e.kind == 0) apply_edge_event(e.a, ttarget);
                else apply_split_event(e.a, e.b, ttarget, e.cross);
                progressed = true;
            }
            if (!progressed) { slabs.back().t1 = D; return; }

            tcur = ttarget;
            slabs.back().t1 = tcur;
            snapshot(tcur);
        }
    }
};

//=============================================================================
// 2D polygon utilities used by the meshing overlay
//=============================================================================

struct Tri2 { P2 q[3]; SurfaceMesh::Face face; };

// Sutherland-Hodgman clipping of a subject polygon by a CCW triangle
static vector<P2> clip_polygon_triangle(const vector<P2>& subj, const Tri2& T,
                                        double eps) {
    vector<P2> out = subj;
    for (int k = 0; k < 3 && !out.empty(); ++k) {
        P2 A = T.q[k], B = T.q[(k+1) % 3];
        P2 d = B - A;
        vector<P2> in = out;
        out.clear();
        auto side = [&](const P2& p) { return cross2(d, p - A); };
        for (size_t i = 0; i < in.size(); ++i) {
            P2 S = in[(i + in.size() - 1) % in.size()];
            P2 E = in[i];
            double sS = side(S), sE = side(E);
            bool inS = sS >= -eps, inE = sE >= -eps;
            if (inE) {
                if (!inS) {
                    double r = sS / (sS - sE);
                    out.push_back(S + r * (E - S));
                }
                out.push_back(E);
            } else if (inS) {
                double r = sS / (sS - sE);
                out.push_back(S + r * (E - S));
            }
        }
    }
    return out;
}

static double polygon_area2(const vector<P2>& poly) {
    double a = 0.0;
    for (size_t i = 0; i < poly.size(); ++i)
        a += cross2(poly[i], poly[(i+1) % poly.size()]);
    return 0.5 * a;
}

// drop consecutive duplicate points and a duplicated closing point
static vector<P2> clean_polygon(const vector<P2>& poly, double eps) {
    vector<P2> out;
    for (const P2& p : poly) {
        if (out.empty() || (p - out.back()).norm() > eps) out.push_back(p);
    }
    if (out.size() > 1 && (out.front() - out.back()).norm() <= eps)
        out.pop_back();
    return out;
}

// enforce counter-clockwise winding
static vector<P2> make_ccw(vector<P2> poly, double eps) {
    poly = clean_polygon(poly, eps);
    if (polygon_area2(poly) < 0.0)
        std::reverse(poly.begin(), poly.end());
    return poly;
}

// ear-clipping triangulation of a simple CCW polygon
static vector<vector<P2>> ear_triangulate(const vector<P2>& poly, double eps) {
    vector<vector<P2>> tris;
    vector<int> idx(poly.size());
    for (size_t i = 0; i < idx.size(); ++i) idx[i] = (int)i;
    int guard = 0;
    while (idx.size() > 3 && ++guard < 10000) {
        bool clipped = false;
        for (size_t k = 0; k < idx.size(); ++k) {
            int i0 = idx[(k + idx.size() - 1) % idx.size()];
            int i1 = idx[k];
            int i2 = idx[(k+1) % idx.size()];
            P2 a = poly[i0], b = poly[i1], c = poly[i2];
            if (cross2(b - a, c - a) <= eps) continue;
            bool ok = true;
            for (int j : idx) {
                if (j == i0 || j == i1 || j == i2) continue;
                P2 p = poly[j];
                double s1 = cross2(b-a, p-a), s2 = cross2(c-b, p-b),
                       s3 = cross2(a-c, p-c);
                // only a point strictly inside the ear blocks it; collinear
                // or coincident bridge points are tolerated so the zero-width
                // slit of a hole bridge can be ear-clipped.
                if (s1 > eps && s2 > eps && s3 > eps) { ok = false; break; }
            }
            if (!ok) continue;
            tris.push_back({a, b, c});
            idx.erase(idx.begin() + k);
            clipped = true;
            break;
        }
        if (!clipped) break;
    }
    if (idx.size() == 3)
        tris.push_back({poly[idx[0]], poly[idx[1]], poly[idx[2]]});
    return tris;
}

// segment (a1,a2) vs (b1,b2) proper intersection
static bool segments_cross(const P2& a1, const P2& a2,
                           const P2& b1, const P2& b2, double eps) {
    double d1 = cross2(b2-b1, a1-b1), d2 = cross2(b2-b1, a2-b1);
    double d3 = cross2(a2-a1, b1-a1), d4 = cross2(a2-a1, b2-a1);
    if (((d1 > eps && d2 < -eps) || (d1 < -eps && d2 > eps)) &&
        ((d3 > eps && d4 < -eps) || (d3 < -eps && d4 > eps)))
        return true;
    return false;
}

// Triangulate a CCW outer polygon minus its holes by building a zero-width
// bridge from the rightmost vertex of each hole (kept in its original CW
// winding) to the nearest visible outer vertex, then ear-clipping the
// resulting weakly-simple polygon. Because the hole is traversed clockwise,
// its area subtracts from the outer polygon exactly.
static vector<vector<P2>>
triangulate_with_holes(vector<P2> outer, vector<vector<P2>> holes, double eps) {
    outer = make_ccw(outer, eps);
    for (auto& h : holes) h = clean_polygon(h, eps);

    for (auto& hole : holes) {
        if (hole.size() < 3) continue;
        int mi = 0;
        for (size_t i = 1; i < hole.size(); ++i)
            if (hole[i].x() > hole[mi].x() ||
               (std::abs(hole[i].x()-hole[mi].x()) <= eps &&
                hole[i].y() > hole[mi].y()))
                mi = (int)i;
        P2 M = hole[mi];

        // nearest outer vertex whose connecting segment crosses no boundary
        int bridge = -1;
        double best = std::numeric_limits<double>::max();
        for (size_t i = 0; i < outer.size(); ++i) {
            P2 V = outer[i];
            bool clear = true;
            auto crosses = [&](const vector<P2>& poly) {
                for (size_t k = 0; k < poly.size(); ++k)
                    if (segments_cross(M, V, poly[k],
                                       poly[(k+1) % poly.size()], eps))
                        return true;
                return false;
            };
            if (crosses(outer)) continue;
            for (auto& h2 : holes) if (crosses(h2)) { clear = false; break; }
            if (!clear) continue;
            double d = (V - M).squaredNorm();
            if (d < best) { best = d; bridge = (int)i; }
        }
        if (bridge < 0) continue;   // leave a degenerate hole untriangulated

        P2 V = outer[bridge];
        // keep the hole in its given (CW) winding, starting and ending at M
        vector<P2> hole_walk;
        for (size_t k = 0; k < hole.size(); ++k)
            hole_walk.push_back(hole[(mi + k) % hole.size()]);

        vector<P2> merged;
        for (int k = 0; k <= bridge; ++k) merged.push_back(outer[k]); // ... -> V
        merged.push_back(M);                       // bridge V -> M
        for (const P2& p : hole_walk) merged.push_back(p); // CW around -> M
        merged.push_back(M);                       // close the hole loop
        merged.push_back(V);                       // return bridge M -> V
        for (size_t k = bridge + 1; k < outer.size(); ++k)
            merged.push_back(outer[k]);
        outer = clean_polygon(merged, eps);
    }

    outer = make_ccw(outer, eps);
    return ear_triangulate(outer, eps);
}

// barycentric coordinates of p in triangle T
static P3 barycentric(const Tri2& T, const P2& p) {    P2 v0 = T.q[1] - T.q[0], v1 = T.q[2] - T.q[0], v2 = p - T.q[0];
    double den = cross2(v0, v1);
    double l1 = cross2(v2, v1) / den;
    double l2 = cross2(v0, v2) / den;
    return P3(1.0 - l1 - l2, l1, l2);
}

//=============================================================================
// position-based vertex welding (shared edges keep shared vertex handles)
//=============================================================================

class VertexWelder {
public:
    SurfaceMesh& mesh;
    double cell, tol;
    std::unordered_map<int64_t, vector<SurfaceMesh::Vertex>> buckets;

    VertexWelder(SurfaceMesh& m, double scale)
        : mesh(m), cell(scale * 1e-8), tol(scale * 1e-7) {}

    static int64_t zigzag(int v) {
        return (int64_t)(v >= 0 ? 2*v : -2*v - 1);
    }

    static int64_t key_of(int x, int y, int z) {
        return (zigzag(x) * 73856093) ^ (zigzag(y) * 19349663)
             ^ (zigzag(z) * 83492791);
    }

    SurfaceMesh::Vertex get(const P3& p) {
        int cx = (int)std::floor(p.x() / cell);
        int cy = (int)std::floor(p.y() / cell);
        int cz = (int)std::floor(p.z() / cell);
        for (int dx = -1; dx <= 1; ++dx)
        for (int dy = -1; dy <= 1; ++dy)
        for (int dz = -1; dz <= 1; ++dz) {
            auto it = buckets.find(key_of(cx+dx, cy+dy, cz+dz));
            if (it == buckets.end()) continue;
            for (SurfaceMesh::Vertex v : it->second) {
                P3 q(mesh.position(v).x(), mesh.position(v).y(),
                     mesh.position(v).z());
                if ((q - p).norm() <= tol) return v;
            }
        }
        SurfaceMesh::Vertex v =
            mesh.add_vertex(Vec3((Scalar)p.x(), (Scalar)p.y(), (Scalar)p.z()));
        buckets[key_of(cx, cy, cz)].push_back(v);
        return v;
    }

    void register_vertex(SurfaceMesh::Vertex v) {
        P3 p(mesh.position(v).x(), mesh.position(v).y(), mesh.position(v).z());
        int cx = (int)std::floor(p.x() / cell);
        int cy = (int)std::floor(p.y() / cell);
        int cz = (int)std::floor(p.z() / cell);
        buckets[key_of(cx, cy, cz)].push_back(v);
    }
};

//=============================================================================
// main entry point
//=============================================================================

} // anonymous namespace

HEADERONLY_INLINE void inset_roof(SurfaceMesh& mesh,
                                  const std::vector<SurfaceMesh::Face>& region,
                                  Scalar distance) {
    using Face = SurfaceMesh::Face;
    using Vertex = SurfaceMesh::Vertex;
    using Halfedge = SurfaceMesh::Halfedge;
    using Edge = SurfaceMesh::Edge;

    //--------------------------------------------------------------- validation
    if (!std::isfinite((double)distance) || distance <= 0.0f)
        throw std::invalid_argument("inset_roof: distance must be positive and finite");

    std::set<int> unique_set;
    vector<Face> faces;
    for (Face f : region) {
        if (!f.is_valid() || !mesh.is_valid(f) || mesh.is_deleted(f))
            throw std::invalid_argument("inset_roof: invalid or deleted face handle");
        if (unique_set.insert(f.idx()).second) faces.push_back(f);
    }
    if (faces.empty()) return;          // empty selection: no modification

    const double EPS = 1e-7;
    auto throw_bad = [](const char* msg) {
        throw std::invalid_argument(std::string("inset_roof: ") + msg);
    };

    for (Face f : faces)
        if (mesh.valence(f) != 3) throw_bad("region contains non-triangle faces");

    auto to3 = [&](Vertex v) {
        return P3(mesh.position(v).x(), mesh.position(v).y(),
                  mesh.position(v).z());
    };

    // planar frame from the first face
    Halfedge h0 = mesh.halfedge(faces[0]);
    P3 o = to3(mesh.to_vertex(h0));
    P3 ref_n;
    {
        P3 p0 = to3(mesh.to_vertex(h0));
        P3 p1 = to3(mesh.to_vertex(mesh.next_halfedge(h0)));
        P3 p2 = to3(mesh.to_vertex(mesh.next_halfedge(mesh.next_halfedge(h0))));
        ref_n = (p1 - p0).cross(p2 - p0);
        if (ref_n.norm() <= 1e-20) throw_bad("degenerate source triangle");
        ref_n.normalize();
    }

    double scale = 0.0;
    for (Face f : faces)
        for (Vertex v : mesh.vertices(f))
            scale = std::max(scale, (to3(v) - o).norm());
    if (!(scale > 0.0)) throw_bad("degenerate region");
    double tol3 = EPS * scale;

    std::set<int> face_ids;
    for (Face f : faces) face_ids.insert(f.idx());

    // planarity, non-degeneracy, consistent orientation
    P3 N(0, 0, 0);
    for (Face f : faces) {
        vector<P3> ps;
        for (Vertex v : mesh.vertices(f)) ps.push_back(to3(v));
        P3 fn = (ps[1]-ps[0]).cross(ps[2]-ps[0]);
        double area = fn.norm();
        if (area <= 1e-12 * scale * scale) throw_bad("degenerate source triangle");
        fn /= area;
        if (fn.dot(ref_n) < -EPS) throw_bad("inconsistent face orientation");
        for (const P3& p : ps)
            if (std::abs((p - o).dot(ref_n)) > tol3)
                throw_bad("region is not planar");
        N += fn * area;
    }
    N.normalize();

    // edge usage: manifold selection + face adjacency
    std::map<int, int> edge_face_count;
    std::map<int, vector<Face>> edge_faces;
    for (Face f : faces) {
        for (Halfedge h : mesh.halfedges(f)) {
            int eid = mesh.edge(h).idx();
            edge_face_count[eid]++;
            edge_faces[eid].push_back(f);
        }
    }
    for (auto& kv : edge_face_count)
        if (kv.second > 2) throw_bad("non-manifold region edge");

    std::map<int, std::set<int>> adj;
    for (auto& kv : edge_faces) {
        if (kv.second.size() == 2) {
            int a = kv.second[0].idx(), b = kv.second[1].idx();
            adj[a].insert(b);
            adj[b].insert(a);
        }
    }
    {
        std::set<int> seen;
        vector<int> stack{faces[0].idx()};
        while (!stack.empty()) {
            int x = stack.back(); stack.pop_back();
            if (!seen.insert(x).second) continue;
            for (int y : adj[x]) stack.push_back(y);
        }
        if ((int)seen.size() != (int)faces.size())
            throw_bad("region is not connected");
    }

    // boundary halfedges (region side) and simple boundary loops
    vector<Halfedge> bnd_halfedges;
    for (Face f : faces) {
        for (Halfedge h : mesh.halfedges(f)) {
            Halfedge oh = mesh.opposite_halfedge(h);
            Face of = mesh.face(oh);
            if (!of.is_valid() || mesh.is_deleted(of) || !face_ids.count(of.idx()))
                bnd_halfedges.push_back(h);
        }
    }
    std::map<int, Halfedge> from_map;
    for (Halfedge h : bnd_halfedges) {
        int s = mesh.from_vertex(h).idx();
        if (from_map.count(s)) throw_bad("non-manifold region boundary");
        from_map[s] = h;
    }
    vector<vector<Halfedge>> hloops;
    std::set<int> used_h;
    for (Halfedge h0 : bnd_halfedges) {
        if (used_h.count(h0.idx())) continue;
        vector<Halfedge> loop;
        Halfedge h = h0;
        do {
            if (used_h.count(h.idx())) throw_bad("non-manifold region boundary");
            used_h.insert(h.idx());
            loop.push_back(h);
            auto it = from_map.find(mesh.to_vertex(h).idx());
            if (it == from_map.end()) throw_bad("broken boundary loop");
            h = it->second;
        } while (h != h0);
        hloops.push_back(loop);
    }

    // orthonormal plane frame: e1, e2 with e1 x e2 = N
    P3 axis = std::abs(N.z()) < 0.9 ? P3(0, 0, 1) : P3(1, 0, 0);
    P3 e1 = axis.cross(N).normalized();
    P3 e2 = N.cross(e1).normalized();
    auto project = [&](const P3& p) -> P2 {
        P3 d = p - o;
        // unitized planar coordinates so the unit-speed skeleton time matches
        // the physical inset distance (lift() scales the coordinates back).
        return P2(d.dot(e1), d.dot(e2)) / scale;
    };

    // exactly one outer (CCW) loop; the others are CW holes
    vector<bool> loop_hole;
    int outer_count = 0;
    for (auto& loop : hloops) {
        double area = 0.0;
        for (Halfedge h : loop) {
            P2 a = project(to3(mesh.from_vertex(h)));
            P2 b = project(to3(mesh.to_vertex(h)));
            area += cross2(a, b);
        }
        bool hole = area < 0.0;
        if (!hole) ++outer_count;
        loop_hole.push_back(hole);
    }
    if (outer_count != 1) throw_bad("region must have exactly one outer boundary");

    //------------------------------------------------------------- build skeleton
    Skeleton skel(EPS);
    std::map<int, int> vertex_site;
    vector<vector<int>> site_loops;
    for (auto& loop : hloops) {
        vector<int> sloop;
        for (Halfedge h : loop) {
            Vertex v = mesh.to_vertex(h);
            auto it = vertex_site.find(v.idx());
            int sid;
            if (it == vertex_site.end()) {
                Site s;
                s.vertex = v;
                s.h = h;
                s.p = project(to3(v));
                sid = (int)skel.sites.size();
                skel.sites.push_back(s);
                vertex_site[v.idx()] = sid;
            } else {
                sid = it->second;
            }
            sloop.push_back(sid);
        }
        site_loops.push_back(sloop);
    }
    skel.initialize(site_loops, loop_hole);

    double D = (double)distance / scale;     // unitized truncation time
    skel.run(D);

    //--------------------------------------------- source triangles in the plane
    vector<Tri2> tris;
    std::map<int, int> face_slot;
    for (Face f : faces) {
        Tri2 T;
        T.face = f;
        int k = 0;
        for (Vertex v : mesh.vertices(f)) T.q[k++] = project(to3(v));
        face_slot[f.idx()] = (int)tris.size();
        tris.push_back(T);
    }

    auto lift = [&](const P2& p, double t) -> P3 {
        // p is unitized; scale back to physical units, time becomes height
        return o + (p.x() * scale) * e1 + (p.y() * scale) * e2
             + (t * scale) * N;
    };

    //--------------------------------------------- output property handles
    auto f_source = mesh.face_property<int>("f:source_face", -1);
    auto f_roof   = mesh.face_property<int>("f:roof_edge", -1);
    auto f_mat    = mesh.face_property<int>("f:material", 0);
    auto h_normal = mesh.halfedge_property<Vec3>("h:normal", Vec3(0,0,0));
    auto h_tex    = mesh.get_halfedge_property<Vec3>("h:texcoord");
    auto f_mat_in = mesh.get_face_property<int>("f:material");

    //--------------------------------------------- detach the selected faces,
    // keeping the region boundary edges (and both halfedge handles)
    vector<Edge> keep;
    for (Halfedge h : bnd_halfedges) keep.push_back(mesh.edge(h));
    mesh.detach_faces_keep_edges(faces, keep);

    VertexWelder welder(mesh, scale);
    for (auto& kv : vertex_site)
        welder.register_vertex(skel.sites[kv.second].vertex);

    // every output triangle is recorded first; the whole patch is then built
    // in one pass so boundary cycles and vertex fans stay globally consistent
    // (also across detached hole rings whose two halfedges are boundary).
    struct PatchTri {
        std::array<Vertex,3> v;
        Face    src;
        int     roof_id;
        P3      normal;
    };
    vector<PatchTri> patch;

    // fan-triangulate a convex planar polygon into the patch record list
    auto collect_polygon = [&](const vector<P3>& corners3, Face src, int roof_id,
                               const P3& normal) {
        vector<Vertex> verts;
        for (const P3& p : corners3) {
            Vertex v = welder.get(p);
            if (verts.empty() || verts.back() != v) verts.push_back(v);
        }
        if (verts.size() > 1 && verts.front() == verts.back()) verts.pop_back();
        if (verts.size() < 3) return;
        for (size_t k = 1; k + 1 < verts.size(); ++k)
            patch.push_back(PatchTri{{verts[0], verts[k], verts[k+1]},
                                     src, roof_id, normal});
    };

    //--------------------------------------------- roof plane slabs
    double skel_eps = EPS;
    for (const Slab& slab : skel.slabs) {
        if (slab.t1 <= slab.t0) continue;
        for (const SRing& ring : slab.rings) {
            for (int se_id : ring.edges) {
                const SEdge& se = slab.edges[se_id];
                const SNode& nu = slab.nodes[se.u];
                const SNode& nv = slab.nodes[se.v];
                P2 u0 = nu.a + nu.b * slab.t0;
                P2 v0 = nv.a + nv.b * slab.t0;
                P2 u1 = nu.a + nu.b * slab.t1;
                P2 v1 = nv.a + nv.b * slab.t1;
                vector<P2> quad = make_ccw({u0, v0, v1, u1}, skel_eps * 0.1);
                if (quad.size() < 3) continue;
                if (std::abs(polygon_area2(quad)) <= skel_eps * skel_eps)
                    continue;

                for (const Tri2& T : tris) {
                    vector<P2> piece = clip_polygon_triangle(quad, T,
                                                              skel_eps * 0.01);
                    piece = make_ccw(piece, skel_eps * 0.01);
                    if (piece.size() < 3) continue;
                    if (polygon_area2(piece) <= skel_eps * skel_eps) continue;
                    vector<P3> c3;
                    for (const P2& p : piece) {
                        double tt = (se.n.dot(p) - se.c0) / se.speed;
                        tt = std::min(std::max(tt, slab.t0), slab.t1);
                        c3.push_back(lift(p, tt));
                    }
                    P3 normal = (c3[1] - c3[0]).cross(c3[2] - c3[0]);
                    if (normal.norm() <= 1e-30) continue;
                    normal.normalize();
                    if (normal.dot(N) < 0) normal = -normal;
                    collect_polygon(c3, T.face, se.h.idx(), normal);
                }
            }
        }
    }

    //--------------------------------------------- cap at truncation height
    if (skel.slabs.back().t1 >= D - 10.0*skel_eps &&
        skel.slabs.back().t1 > skel.slabs.back().t0) {
        double tD = skel.slabs.back().t1;
        vector<P2> cap_outer;
        vector<vector<P2>> cap_holes;
        for (const SRing& ring : skel.slabs.back().rings) {
            vector<P2> poly;
            for (int se_id : ring.edges) {
                const SEdge& se = skel.slabs.back().edges[se_id];
                const SNode& nu = skel.slabs.back().nodes[se.u];
                poly.push_back(nu.a + nu.b * tD);
            }
            poly = clean_polygon(poly, skel_eps * 0.1);
            if (poly.size() < 3 ||
                std::abs(polygon_area2(poly)) <= skel_eps*skel_eps)
                continue;
            if (ring.hole) cap_holes.push_back(poly);
            else           cap_outer = make_ccw(poly, skel_eps * 0.1);
        }
        if (cap_outer.size() >= 3) {
            // triangulate the outer ring minus every expanded hole ring; the
            // bridge keeps each hole in its CW winding, so its area subtracts
            // exactly and the cap only covers the annular (non-hole) region.
            auto cap_tris = triangulate_with_holes(cap_outer, cap_holes,
                                                    skel_eps * 0.01);
            for (const auto& ct : cap_tris) {
                if (ct.size() != 3) continue;
                if (std::abs(0.5 * cross2(ct[1]-ct[0], ct[2]-ct[0]))
                    <= skel_eps*skel_eps) continue;
                for (const Tri2& T : tris) {
                    vector<P2> piece = clip_polygon_triangle(
                        vector<P2>(ct.begin(), ct.end()), T, skel_eps * 0.01);
                    piece = make_ccw(piece, skel_eps * 0.01);
                    if (piece.size() < 3) continue;
                    if (polygon_area2(piece) <= skel_eps*skel_eps) continue;
                    vector<P3> c3;
                    for (const P2& p : piece) c3.push_back(lift(p, tD));
                    collect_polygon(c3, T.face, -1, N);
                }
            }
        }
    }

    //--------------------------------------------- build the whole patch at once
    {
        // drop geometrically coincident triangles (they weld to the same three
        // vertex handles) so every edge is used by at most two faces and no
        // rejected triangle can leave an orphaned new edge.
        vector<PatchTri> unique_patch;
        std::set<std::array<int,3> > seen_tri;
        for (const PatchTri& pt : patch) {
            std::array<int,3> key{pt.v[0].idx(), pt.v[1].idx(), pt.v[2].idx()};
            std::sort(key.begin(), key.end());
            if (seen_tri.insert(key).second) unique_patch.push_back(pt);
        }

        vector<std::array<Vertex,3>> tri_defs;
        tri_defs.reserve(unique_patch.size());
        for (const PatchTri& pt : unique_patch) tri_defs.push_back(pt.v);
        vector<Face> made = mesh.build_patch_faces(tri_defs);

        for (size_t k = 0; k < unique_patch.size(); ++k) {
            Face nf = made[k];
            if (!nf.is_valid()) continue;
            const PatchTri& pt = unique_patch[k];
            int material = f_mat_in ? f_mat_in[pt.src] : 0;
            f_source[nf] = pt.src.idx();
            f_roof[nf]   = pt.roof_id;
            f_mat[nf]    = material;
            Tri2& srcT = tris[face_slot[pt.src.idx()]];
            for (Halfedge h : mesh.halfedges(nf)) {
                h_normal[h] = Vec3((Scalar)pt.normal.x(),
                                   (Scalar)pt.normal.y(),
                                   (Scalar)pt.normal.z());
                if (h_tex) {
                    Vertex tvx = mesh.to_vertex(h);
                    P2 hp = project(to3(tvx));
                    P3 lam = barycentric(srcT, hp);
                    Vec3 t0 = h_tex[mesh.halfedge(pt.src)];
                    Vec3 t1 = h_tex[mesh.next_halfedge(mesh.halfedge(pt.src))];
                    Vec3 t2 = h_tex[mesh.next_halfedge(
                                    mesh.next_halfedge(mesh.halfedge(pt.src)))];
                    h_tex[h] = t0 * (Scalar)lam.x()
                             + t1 * (Scalar)lam.y()
                             + t2 * (Scalar)lam.z();
                }
            }
        }
    }

    //--------------------------------------------- sliver repair: merge a
    // degenerate fan triangle with its same-identity neighbour and re-split
    // along the opposite diagonal (exercises merge_faces as a local primitive)
    {
        vector<Edge> work;
        for (Edge e : mesh.edges()) {
            if (mesh.is_boundary(e)) continue;
            Face f0 = mesh.face(mesh.halfedge(e, 0));
            Face f1 = mesh.face(mesh.halfedge(e, 1));
            if (!f0.is_valid() || !f1.is_valid()) continue;
            if (f_source[f0] != f_source[f1] || f_roof[f0] != f_roof[f1])
                continue;
            double amin = std::numeric_limits<double>::max();
            for (Face f : {f0, f1}) {
                vector<P3> ps;
                for (Vertex v : mesh.vertices(f)) ps.push_back(to3(v));
                amin = std::min(amin,
                                0.5 * (ps[1]-ps[0]).cross(ps[2]-ps[0]).norm());
            }
            if (amin <= scale * scale * 1e-14) work.push_back(e);
        }
        for (Edge e : work) {
            if (mesh.is_deleted(e) || mesh.is_boundary(e)) continue;
            Halfedge h = mesh.halfedge(e, 0);
            Face f0 = mesh.face(h), f1 = mesh.face(mesh.opposite_halfedge(h));
            if (!f0.is_valid() || !f1.is_valid()) continue;
            if (f_source[f0] != f_source[f1] || f_roof[f0] != f_roof[f1])
                continue;
            Vertex va = mesh.to_vertex(mesh.next_halfedge(h));
            Vertex vb = mesh.to_vertex(mesh.next_halfedge(
                                           mesh.opposite_halfedge(h)));
            if (va == vb || mesh.find_halfedge(va, vb).is_valid()) continue;
            // only flip if both new triangles stay properly oriented
            P3 pa = to3(va), pb = to3(vb);
            P3 pe0 = to3(mesh.to_vertex(h));
            P3 pe1 = to3(mesh.to_vertex(mesh.opposite_halfedge(h)));
            if ((pb-pa).cross(pe0-pa).dot(N) <= 0) continue;
            if ((pb-pa).cross(pe1-pa).dot(N) <= 0) continue;
            int src = f_source[f0], roof = f_roof[f0], mat = f_mat[f0];
            Vec3 nrm = h_normal[mesh.halfedge(f0)];
            Face merged = mesh.merge_faces(e);
            if (!merged.is_valid()) continue;
            Halfedge diag = mesh.split_triangle(merged, va, vb);
            Face nf = mesh.face(mesh.opposite_halfedge(diag));
            for (Face f : {merged, nf}) {
                f_source[f] = src;
                f_roof[f] = roof;
                f_mat[f] = mat;
                for (Halfedge hh : mesh.halfedges(f)) h_normal[hh] = nrm;
            }
        }
    }
}

//=============================================================================
} // namespace OpenGP
//=============================================================================
