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
 *  invalidate any other reasons why the executable file might be            *
 *  covered by the GNU Lesser General Public License.                        *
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

#include <OpenVolumeMesh/Unstable/Topology/SheetCollapse.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <map>
#include <set>
#include <vector>

namespace OpenVolumeMesh {

namespace {


typedef GeometricHexahedralMeshV3d MeshT;
typedef Geometry::Vec3d Vec3;

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

bool finite_vec(const Vec3& _v)
{
    return std::isfinite(_v[0]) && std::isfinite(_v[1]) && std::isfinite(_v[2]);
}

// The twelve intrinsic edges of a hexahedron grouped by local axis,
// expressed in the OVM corner numbering (see HexVertexIter):
//
//      5-------6
//     /|      /|
//    3-------2 |
//    | 4-----|-7
//    |/      |/
//    0-------1
const std::array<std::array<std::pair<int, int>, 4>, 3>& local_axis_edges()
{
    using P = std::pair<int, int>;
    static const std::array<std::array<std::pair<int, int>, 4>, 3> table = {{
        {{ P(0, 1), P(3, 2), P(4, 7), P(5, 6) }}, // local X
        {{ P(0, 3), P(1, 2), P(7, 6), P(4, 5) }}, // local Y
        {{ P(0, 4), P(1, 7), P(2, 6), P(3, 5) }}  // local Z
    }};
    return table;
}

std::array<VertexHandle, 8> cell_vertices(const MeshT& _mesh, CellHandle _ch)
{
    std::array<VertexHandle, 8> result{};
    size_t i = 0;
    for (auto it = _mesh.hv_iter(_ch); it.valid() && i < 8u; ++it, ++i)
        result[i] = *it;
    return result;
}

EdgeHandle edge_in_cell(const MeshT& _mesh, CellHandle _ch,
                        VertexHandle _a, VertexHandle _b)
{
    const HalfEdgeHandle heh = _mesh.find_halfedge_in_cell(_a, _b, _ch);
    if(!heh.is_valid()) return EdgeHandle(-1);
    return _mesh.edge_handle(heh);
}

// The four edges of cell _ch parallel to local axis _dir.
bool cell_axis_edges(const MeshT& _mesh, CellHandle _ch, int _dir,
                     std::array<EdgeHandle, 4>& _out)
{
    const auto verts = cell_vertices(_mesh, _ch);
    const auto& table = local_axis_edges()[static_cast<size_t>(_dir)];
    for (size_t i = 0; i < 4u; ++i) {
        _out[i] = edge_in_cell(_mesh, _ch, verts[table[i].first],
                                          verts[table[i].second]);
        if(!_out[i].is_valid() || _mesh.is_deleted(_out[i])) return false;
    }
    return std::set<EdgeHandle>(_out.begin(), _out.end()).size() == 4u;
}

// Local axis (0,1,2) of cell _ch that contains edge _eh, or -1.
int edge_axis_in_cell(const MeshT& _mesh, CellHandle _ch, EdgeHandle _eh)
{
    for (int dir = 0; dir < 3; ++dir) {
        std::array<EdgeHandle, 4> parallel{};
        if(!cell_axis_edges(_mesh, _ch, dir, parallel)) continue;
        for (const auto e : parallel) if(e == _eh) return dir;
    }
    return -1;
}

// ---------------------------------------------------------------------------
// Interval arithmetic
// ---------------------------------------------------------------------------

struct Interval {
    double lo = 0.0;
    double hi = 0.0;
    Interval() = default;
    Interval(double _lo, double _hi) : lo(_lo), hi(_hi) {}
    explicit Interval(double _a) : lo(_a), hi(_a) {}
};

inline Interval operator+(const Interval& _a, const Interval& _b)
{ return Interval(_a.lo + _b.lo, _a.hi + _b.hi); }
inline Interval operator-(const Interval& _a, const Interval& _b)
{ return Interval(_a.lo - _b.hi, _a.hi - _b.lo); }
inline Interval operator*(const Interval& _a, const Interval& _b)
{
    const double p1 = _a.lo * _b.lo, p2 = _a.lo * _b.hi;
    const double p3 = _a.hi * _b.lo, p4 = _a.hi * _b.hi;
    return Interval(std::min(std::min(p1, p2), std::min(p3, p4)),
                    std::max(std::max(p1, p2), std::max(p3, p4)));
}
inline Interval operator*(double _s, const Interval& _a)
{ return Interval(_s) * _a; }

struct IntervalVec3 {
    Interval x[3];
    IntervalVec3() = default;
    explicit IntervalVec3(const Vec3& _v) {
        for (int k = 0; k < 3; ++k) x[k] = Interval(_v[k]);
    }
};

inline IntervalVec3 operator-(const IntervalVec3& _a, const IntervalVec3& _b)
{
    IntervalVec3 r;
    for (int k = 0; k < 3; ++k) r.x[k] = _a.x[k] - _b.x[k];
    return r;
}

// ---------------------------------------------------------------------------
// Tensor-product Bernstein polynomials over [0,1]^3 (interval coefficients).
// Coefficient layout: index = ((i * (deg[1]+1)) + j) * (deg[2]+1) + k.
// ---------------------------------------------------------------------------

struct TensorBernstein3 {
    std::array<int, 3> deg{{0, 0, 0}};
    std::vector<Interval> c;

    size_t shape(int _d) const { return static_cast<size_t>(deg[_d] + 1); }
    size_t idx(int i, int j, int k) const
    { return (static_cast<size_t>(i) * shape(1) + static_cast<size_t>(j))
             * shape(2) + static_cast<size_t>(k); }
};

double binomial(int _n, int _k)
{
    long long v = 1;
    for (int t = 0; t < _k; ++t) v = v * (_n - t) / (t + 1);
    return static_cast<double>(v);
}

// Full tensor-product Bernstein multiplication:
// B_i^m * B_j^n = C(m,i) C(n,j) / C(m+n, i+j) * B_{i+j}^{m+n},
// applied independently along all three parameter dimensions.
TensorBernstein3 multiply_tensor(const TensorBernstein3& _a,
                                 const TensorBernstein3& _b)
{
    TensorBernstein3 r;
    for (int d = 0; d < 3; ++d)
        r.deg[d] = _a.deg[d] + _b.deg[d];
    r.c.assign(r.shape(0) * r.shape(1) * r.shape(2), Interval(0.0));

    std::array<int, 3> ia{}, ib{}, ir{};
    for (ia[0] = 0; ia[0] < _a.deg[0] + 1; ++ia[0])
    for (ia[1] = 0; ia[1] < _a.deg[1] + 1; ++ia[1])
    for (ia[2] = 0; ia[2] < _a.deg[2] + 1; ++ia[2])
    for (ib[0] = 0; ib[0] < _b.deg[0] + 1; ++ib[0])
    for (ib[1] = 0; ib[1] < _b.deg[1] + 1; ++ib[1])
    for (ib[2] = 0; ib[2] < _b.deg[2] + 1; ++ib[2]) {
        double weight = 1.0;
        for (int d = 0; d < 3; ++d) {
            ir[d] = ia[d] + ib[d];
            const int nd = _a.deg[d] + _b.deg[d];
            weight *= binomial(_a.deg[d], ia[d]) * binomial(_b.deg[d], ib[d])
                      / binomial(nd, ir[d]);
        }
        r.c[r.idx(ir[0], ir[1], ir[2])] =
                r.c[r.idx(ir[0], ir[1], ir[2])]
                + weight * (_a.c[_a.idx(ia[0], ia[1], ia[2])]
                             * _b.c[_b.idx(ib[0], ib[1], ib[2])]);
    }
    return r;
}

// de Casteljau bisection along dimension _dim; returns the two children.
std::array<TensorBernstein3, 2> split_dim(int _dim, const TensorBernstein3& _a)
{
    std::array<TensorBernstein3, 2> out;
    for (int q = 0; q < 2; ++q) {
        out[q].deg = _a.deg;
        out[q].c.resize(_a.c.size());
    }
    const int n = _a.deg[_dim];
    std::array<int, 3> i{};
    for (i[0] = 0; i[0] < _a.deg[0] + 1; ++i[0])
    for (i[1] = 0; i[1] < _a.deg[1] + 1; ++i[1])
    for (i[2] = 0; i[2] < _a.deg[2] + 1; ++i[2]) {
        // Left child: de Casteljau chain on the fiber.
        std::vector<Interval> work(static_cast<size_t>(n + 1));
        for (int t = 0; t <= n; ++t) {
            auto ii = i; ii[_dim] = t;
            work[static_cast<size_t>(t)] = _a.c[_a.idx(ii[0], ii[1], ii[2])];
        }
        std::vector<Interval> left(static_cast<size_t>(n + 1));
        left[0] = work[0];
        for (int k = 1; k <= n; ++k) {
            for (int t = 0; t <= n - k; ++t)
                work[static_cast<size_t>(t)] =
                        Interval(0.5) * work[static_cast<size_t>(t)]
                        + Interval(0.5) * work[static_cast<size_t>(t + 1)];
            left[static_cast<size_t>(k)] = work[0];
        }
        for (int t = 0; t <= n; ++t) {
            auto ii = i; ii[_dim] = t;
            out[0].c[_a.idx(ii[0], ii[1], ii[2])] =
                    left[static_cast<size_t>(t)];
        }
        // Right child: same chain on the reversed fiber.
        std::vector<Interval> rev(static_cast<size_t>(n + 1));
        for (int u = 0; u <= n; ++u) {
            auto kk = i; kk[_dim] = n - u;
            rev[static_cast<size_t>(u)] = _a.c[_a.idx(kk[0], kk[1], kk[2])];
        }
        std::vector<Interval> rleft(static_cast<size_t>(n + 1));
        rleft[0] = rev[0];
        for (int k = 1; k <= n; ++k) {
            for (int u = 0; u <= n - k; ++u)
                rev[static_cast<size_t>(u)] =
                        Interval(0.5) * rev[static_cast<size_t>(u)]
                        + Interval(0.5) * rev[static_cast<size_t>(u + 1)];
            rleft[static_cast<size_t>(k)] = rev[0];
        }
        for (int t = 0; t <= n; ++t) {
            auto target = i; target[_dim] = t;
            out[1].c[_a.idx(target[0], target[1], target[2])] =
                    rleft[static_cast<size_t>(t)];
        }
    }
    return out;
}

// Vector-valued tensor Bernstein polynomial (interval box coefficients).
struct VecTensor {
    std::array<int, 3> deg{{0, 0, 0}};
    std::vector<IntervalVec3> c;
    size_t shape(int _d) const { return static_cast<size_t>(deg[_d] + 1); }
    size_t idx(int i, int j, int k) const
    { return (static_cast<size_t>(i) * shape(1) + static_cast<size_t>(j))
             * shape(2) + static_cast<size_t>(k); }
};

// OVM corner order: 0=000, 1=100, 2=110, 3=010, 4=001, 7=101, 6=111, 5=011.
VecTensor build_du(const std::array<Vec3, 8>& _p)
{
    VecTensor r;
    r.deg = {{0, 1, 1}};
    r.c.resize(4);
    const IntervalVec3 p0(_p[0]), p1(_p[1]), p2(_p[2]), p3(_p[3]);
    const IntervalVec3 p4(_p[4]), p5(_p[5]), p6(_p[6]), p7(_p[7]);
    r.c[r.idx(0, 0, 0)] = p1 - p0;
    r.c[r.idx(0, 1, 0)] = p2 - p3;
    r.c[r.idx(0, 0, 1)] = p7 - p4;
    r.c[r.idx(0, 1, 1)] = p6 - p5;
    return r;
}
VecTensor build_dv(const std::array<Vec3, 8>& _p)
{
    VecTensor r;
    r.deg = {{1, 0, 1}};
    r.c.resize(4);
    const IntervalVec3 p0(_p[0]), p1(_p[1]), p2(_p[2]), p3(_p[3]);
    const IntervalVec3 p4(_p[4]), p5(_p[5]), p6(_p[6]), p7(_p[7]);
    r.c[r.idx(0, 0, 0)] = p3 - p0;
    r.c[r.idx(1, 0, 0)] = p2 - p1;
    r.c[r.idx(0, 0, 1)] = p5 - p4;
    r.c[r.idx(1, 0, 1)] = p6 - p7;
    return r;
}
VecTensor build_dw(const std::array<Vec3, 8>& _p)
{
    VecTensor r;
    r.deg = {{1, 1, 0}};
    r.c.resize(4);
    const IntervalVec3 p0(_p[0]), p1(_p[1]), p2(_p[2]), p3(_p[3]);
    const IntervalVec3 p4(_p[4]), p5(_p[5]), p6(_p[6]), p7(_p[7]);
    r.c[r.idx(0, 0, 0)] = p4 - p0;
    r.c[r.idx(1, 0, 0)] = p7 - p1;
    r.c[r.idx(1, 1, 0)] = p6 - p2;
    r.c[r.idx(0, 1, 0)] = p5 - p3;
    return r;
}

TensorBernstein3 component(const VecTensor& _v, int _k)
{
    TensorBernstein3 r;
    r.deg = _v.deg;
    r.c.resize(_v.c.size());
    for (size_t i = 0; i < _v.c.size(); ++i) r.c[i] = _v.c[i].x[_k];
    return r;
}

// det(DX) = (du x dv) . dw as a degree (2,2,2) tensor Bernstein polynomial.
TensorBernstein3 determinant_poly(const std::array<Vec3, 8>& _p)
{
    const VecTensor du = build_du(_p);
    const VecTensor dv = build_dv(_p);
    const VecTensor dw = build_dw(_p);

    TensorBernstein3 acc;
    acc.deg = {{2, 2, 2}};
    acc.c.assign(27, Interval(0.0));

    for (int k = 0; k < 3; ++k) {
        const int i = (k + 1) % 3, j = (k + 2) % 3;
        // du x dv, component k (degree (1,1,2))
        const TensorBernstein3 a =
                multiply_tensor(component(du, i), component(dv, j));
        const TensorBernstein3 b =
                multiply_tensor(component(du, j), component(dv, i));
        TensorBernstein3 cross_k = a;
        for (size_t t = 0; t < cross_k.c.size(); ++t)
            cross_k.c[t] = a.c[t] - b.c[t];
        // contract with dw component k -> degree (2,2,2)
        const TensorBernstein3 with_w =
                multiply_tensor(cross_k, component(dw, k));
        for (size_t t = 0; t < 27; ++t) acc.c[t] = acc.c[t] + with_w.c[t];
    }
    return acc;
}

// Certified test that every value of the determinant polynomial on the unit
// cube is strictly greater than _tol.  Bernstein coefficients give an
// enclosing range directly; undecided boxes are bisected, cycling through
// the three axes, until _max_depth is reached.
bool certify_recursive(const TensorBernstein3& _det, double _tol,
                       unsigned _depth, unsigned _max_depth, int _next_dim)
{
    double lo = std::numeric_limits<double>::infinity();
    double hi = -std::numeric_limits<double>::infinity();
    for (const auto& iv : _det.c) {
        lo = std::min(lo, iv.lo);
        hi = std::max(hi, iv.hi);
    }
    if(lo > _tol) return true;          // whole sub-box certified positive
    if(hi <= _tol) return false;        // provably fails somewhere inside
    if(_depth >= _max_depth) return false; // still undecided -> conservative
    const auto children = split_dim(_next_dim, _det);
    return certify_recursive(children[0], _tol, _depth + 1, _max_depth,
                             (_next_dim + 1) % 3)
        && certify_recursive(children[1], _tol, _depth + 1, _max_depth,
                             (_next_dim + 1) % 3);
}

bool certify_hex(const std::array<Vec3, 8>& _p, double _tol, unsigned _max_depth)
{
    return certify_recursive(determinant_poly(_p), _tol, 0, _max_depth, 0);
}

} // anonymous namespace

// ===========================================================================
// Public entry point
// ===========================================================================

bool collapse_hex_sheet(GeometricHexahedralMeshV3d& _mesh,
                        EdgeHandle _seed,
                        SheetCollapseResult& _result,
                        double _min_jacobian,
                        unsigned _max_depth)
{
    // ---- parameter / environment validation --------------------------------
    if(!std::isfinite(_min_jacobian) || _min_jacobian <= 0.0) return false;
    if(_max_depth > 20u) return false;
    if(!_mesh.has_full_bottom_up_incidences()) return false;
    if(!_mesh.deferred_deletion_enabled()) return false;
    if(!_mesh.is_valid(_seed) || _mesh.is_deleted(_seed)) return false;

    std::vector<CellHandle> seed_cells;
    for (auto it = _mesh.ec_iter(_seed); it.valid(); ++it) seed_cells.push_back(*it);
    if(seed_cells.empty()) return false;

    const CellHandle first_cell = seed_cells.front();
    if(_mesh.is_deleted(first_cell)) return false;
    if(_mesh.valence(first_cell) != 6) return false;

    const int seed_dir = edge_axis_in_cell(_mesh, first_cell, _seed);
    if(seed_dir < 0) return false;

    // ---- sheet flood fill ---------------------------------------------------
    // For each visited cell: the local axis of the sheet inside that cell.
    std::map<CellHandle, int> cell_dir;
    std::set<EdgeHandle> sheet_edges;
    std::deque<CellHandle> queue;
    {
        std::array<EdgeHandle, 4> edges{};
        if(!cell_axis_edges(_mesh, first_cell, seed_dir, edges)) return false;
        cell_dir[first_cell] = seed_dir;
        for (const auto e : edges) sheet_edges.insert(e);
        queue.push_back(first_cell);
    }

    while(!queue.empty()) {
        const CellHandle ch = queue.front();
        queue.pop_front();
        const int dir = cell_dir[ch];

        std::array<EdgeHandle, 4> edges{};
        if(!cell_axis_edges(_mesh, ch, dir, edges)) return false;
        for (const auto e : edges) sheet_edges.insert(e);

        // Propagate across the quad side faces (the faces containing sheet
        // edges); cap faces are perpendicular to the sheet direction.
        for (const auto hfh : _mesh.cell(ch).halffaces()) {
            const FaceHandle fh = _mesh.face_handle(hfh);
            if(_mesh.is_deleted(fh)) return false;
            EdgeHandle shared_edge;
            for (const auto heh : _mesh.halfface_halfedges(hfh)) {
                const EdgeHandle eh = _mesh.edge_handle(heh);
                if(sheet_edges.count(eh)) { shared_edge = eh; break; }
            }
            if(!shared_edge.is_valid()) continue;   // cap face, handled later

            const HalfFaceHandle other = _mesh.opposite_halfface_handle(hfh);
            const CellHandle nb = _mesh.incident_cell(other);
            if(!nb.is_valid()) continue;             // side boundary on model boundary
            if(_mesh.is_deleted(nb)) return false;
            if(_mesh.valence(nb) != 6) return false;

            const int nb_dir = edge_axis_in_cell(_mesh, nb, shared_edge);
            if(nb_dir < 0) return false;
            const auto known = cell_dir.find(nb);
            if(known != cell_dir.end()) {
                // Same volume hit from a second local direction: reject.
                if(known->second != nb_dir) return false;
                continue;
            }
            std::array<EdgeHandle, 4> nb_edges{};
            if(!cell_axis_edges(_mesh, nb, nb_dir, nb_edges)) return false;
            cell_dir[nb] = nb_dir;
            for (const auto e : nb_edges) sheet_edges.insert(e);
            queue.push_back(nb);
        }
    }

    const std::set<CellHandle> sheet_cells = [&] {
        std::set<CellHandle> s;
        for (const auto& kv : cell_dir) s.insert(kv.first);
        return s;
    }();

    // ---- closure checks -----------------------------------------------------
    // (a) every cell incident to a sheet edge belongs to the sheet;
    // (b) every sheet cell really contributes four distinct sheet edges.
    for (const auto eh : sheet_edges) {
        std::set<CellHandle> around;
        for (const auto heh : _mesh.edge_halfedges(eh))
            for (auto it = _mesh.hec_iter(heh); it.valid(); ++it)
                around.insert(*it);
        for (const auto ch : around) {
            if(_mesh.is_deleted(ch)) return false;
            if(!sheet_cells.count(ch)) return false;
        }
    }
    for (const auto ch : sheet_cells) {
        std::array<EdgeHandle, 4> edges{};
        if(!cell_axis_edges(_mesh, ch, cell_dir[ch], edges)) return false;
        unsigned hit = 0;
        for (const auto e : edges) if(sheet_edges.count(e)) ++hit;
        if(hit != 4u) return false;
    }

    // ---- vertex equivalence classes (union, smallest handle survives) ------
    std::vector<VertexHandle> vmap(_mesh.n_vertices());
    for (size_t i = 0; i < vmap.size(); ++i)
        vmap[i] = VertexHandle(static_cast<int>(i));
    auto root_of = [&](VertexHandle _h) {
        VertexHandle r = _h;
        while(vmap[r.uidx()] != r) r = vmap[r.uidx()];
        VertexHandle x = _h;
        while(vmap[x.uidx()] != r) {
            const VertexHandle nxt = vmap[x.uidx()];
            vmap[x.uidx()] = r;
            x = nxt;
        }
        return r;
    };
    for (const auto eh : sheet_edges) {
        const auto ev = _mesh.edge_vertices(eh);
        const VertexHandle ra = root_of(ev[0]);
        const VertexHandle rb = root_of(ev[1]);
        if(ra == rb) return false;                  // self-intersecting sheet
        const VertexHandle keep = std::min(ra, rb);
        vmap[std::max(ra, rb).uidx()] = keep;
    }

    std::set<VertexHandle> sheet_vertices;
    for (const auto eh : sheet_edges) {
        const auto ev = _mesh.edge_vertices(eh);
        sheet_vertices.insert(ev[0]);
        sheet_vertices.insert(ev[1]);
    }
    for (const auto v : sheet_vertices) (void)root_of(v);

    // All coordinates in the affected neighborhood must be finite.
    std::set<CellHandle> affected_cells;
    for (const auto v : sheet_vertices) {
        if(!finite_vec(_mesh.vertex(v))) return false;
        for (auto it = _mesh.vc_iter(v); it.valid(); ++it)
            if(!_mesh.is_deleted(*it)) affected_cells.insert(*it);
    }

    // ---- face bookkeeping: side faces, interior interfaces, outer caps ------
    std::set<FaceHandle> side_faces;
    std::set<FaceHandle> interior_sheet_faces;
    // quotient corner cycle -> the outer cap faces ending in that column
    std::map<std::array<VertexHandle, 4>, std::vector<FaceHandle> > cap_columns;

    auto directed_cycle = [&](HalfFaceHandle _hfh) {
        std::vector<VertexHandle> cyc;
        for (const auto v : _mesh.halfface_vertices(_hfh)) cyc.push_back(v);
        return cyc;
    };

    for (const auto ch : sheet_cells) {
        for (const auto hfh : _mesh.cell(ch).halffaces()) {
            const FaceHandle fh = _mesh.face_handle(hfh);
            bool contains_sheet_edge = false;
            for (const auto heh : _mesh.halfface_halfedges(hfh)) {
                if(sheet_edges.count(_mesh.edge_handle(heh))) {
                    contains_sheet_edge = true;
                    break;
                }
            }
            if(contains_sheet_edge) {
                side_faces.insert(fh);
                continue;
            }
            const HalfFaceHandle outer = _mesh.opposite_halfface_handle(hfh);
            const CellHandle nb = _mesh.incident_cell(outer);
            if(!nb.is_valid() || _mesh.is_deleted(nb)) return false; // open cap
            if(sheet_cells.count(nb)) {
                interior_sheet_faces.insert(fh);
                continue;
            }
            const HalfFaceHandle hf0 = _mesh.halfface_handle(fh, 0);
            const auto cyc = directed_cycle(hf0);
            if(cyc.size() != 4u) return false;
            std::array<VertexHandle, 4> key{};
            for (size_t i = 0; i < 4u; ++i) key[i] = root_of(cyc[i]);
            // Rotation-invariant key: start at the smallest root handle.
            // A reversed (twisted) cycle canonicalizes differently and is
            // therefore kept in a column of its own and rejected below.
            const auto mit = std::min_element(key.begin(), key.end());
            std::rotate(key.begin(), mit, key.end());
            cap_columns[key].push_back(fh);
        }
    }

    // Every column needs exactly two outer caps with matching directed
    // winding; a reversed cycle is a one-sided twist and is rejected.
    std::vector<std::pair<FaceHandle, FaceHandle> > cap_pairs;
    for (const auto& kv : cap_columns) {
        const auto& faces = kv.second;
        if(faces.size() != 2u) return false;
        const FaceHandle fa = *std::min_element(faces.begin(), faces.end());
        const FaceHandle fb = *std::max_element(faces.begin(), faces.end());
        const auto ca = directed_cycle(_mesh.halfface_handle(fa, 0));
        const auto cb = directed_cycle(_mesh.halfface_handle(fb, 0));
        std::vector<VertexHandle> ra(ca.size()), rb(cb.size());
        std::transform(ca.begin(), ca.end(), ra.begin(), root_of);
        std::transform(cb.begin(), cb.end(), rb.begin(), root_of);
        bool oriented = false;
        for (size_t s = 0; s < 4u && !oriented; ++s) {
            bool ok = true;
            for (size_t i = 0; i < 4u; ++i)
                if(ra[i] != rb[(i + s) % 4u]) { ok = false; break; }
            oriented = ok;
        }
        if(!oriented) return false;
        cap_pairs.emplace_back(fb, fa);   // removed first, surviving second
    }
    if(cap_pairs.empty()) return false;

    // ---- edge quotient planning --------------------------------------------
    std::map<std::pair<VertexHandle, VertexHandle>, std::vector<EdgeHandle> > edge_groups;
    for (const auto eh : _mesh.edges()) {
        if(_mesh.is_deleted(eh) || sheet_edges.count(eh)) continue;
        const auto ev = _mesh.edge_vertices(eh);
        const VertexHandle a = root_of(ev[0]);
        const VertexHandle b = root_of(ev[1]);
        if(a == b) return false;                     // unlisted collapse
        const auto key = (a < b) ? std::make_pair(a, b)
                                 : std::make_pair(b, a);
        edge_groups[key].push_back(eh);
    }
    std::vector<std::pair<EdgeHandle, EdgeHandle> > edge_merges;
    for (const auto& kv : edge_groups) {
        std::vector<EdgeHandle> group = kv.second;
        std::sort(group.begin(), group.end());
        for (size_t i = 1; i < group.size(); ++i)
            edge_merges.emplace_back(group[i], group[0]);
    }

    // ---- planned positions: class midpoints --------------------------------
    std::map<VertexHandle, Vec3> new_positions;
    {
        std::map<VertexHandle, std::vector<Vec3> > class_points;
        for (const auto v : sheet_vertices)
            class_points[root_of(v)].push_back(_mesh.vertex(v));
        for (const auto& kv : class_points) {
            Vec3 acc(0.0, 0.0, 0.0);
            for (const auto& p : kv.second) acc += p;
            acc /= static_cast<double>(kv.second.size());
            if(!finite_vec(acc)) return false;
            new_positions[kv.first] = acc;
        }
    }

    // ---- geometry certification of every affected retained hex -------------
    std::set<CellHandle> retained_affected;
    for (const auto ch : affected_cells)
        if(!sheet_cells.count(ch)) retained_affected.insert(ch);

    for (const auto ch : retained_affected) {
        const auto old = cell_vertices(_mesh, ch);
        std::array<Vec3, 8> p{};
        for (size_t i = 0; i < 8u; ++i) {
            const VertexHandle r = root_of(old[i]);
            p[i] = new_positions.count(r) ? new_positions.at(r) : _mesh.vertex(r);
            if(!finite_vec(p[i])) return false;
        }
        double L2 = 0.0;
        for (size_t i = 0; i < 8u; ++i)
            for (size_t j = i + 1; j < 8u; ++j) {
                const Vec3 d = _mesh.vertex(old[i]) - _mesh.vertex(old[j]);
                L2 = std::max(L2, d.sqrnorm());
            }
        const double L = std::sqrt(L2);
        if(!(L > 0.0) || !std::isfinite(L)) return false;
        const double tol = _min_jacobian * L * L * L;
        if(!std::isfinite(tol)) return false;
        if(!certify_hex(p, tol, _max_depth)) return false;
    }

    // ---- optional hf:uv / hf:normal validation and planning ----------------
    auto uv_prop = _mesh.get_halfface_property<std::vector<double> >("hf:uv");
    auto n_prop  = _mesh.get_halfface_property<std::vector<double> >("hf:normal");

    if(uv_prop.has_value()) {
        for (const auto hfh : _mesh.halffaces()) {
            const auto& v = (*uv_prop)[hfh];
            if(v.empty()) continue;
            if(v.size() != 8u) return false;
            for (const double x : v) if(!std::isfinite(x)) return false;
        }
    }
    if(n_prop.has_value()) {
        for (const auto hfh : _mesh.halffaces()) {
            const auto& v = (*n_prop)[hfh];
            if(v.empty()) continue;
            if(v.size() != 12u) return false;
            for (const double x : v) if(!std::isfinite(x)) return false;
        }
    }

    std::set<FaceHandle> removed_faces = side_faces;
    removed_faces.insert(interior_sheet_faces.begin(),
                         interior_sheet_faces.end());
    for (const auto& mp : cap_pairs) removed_faces.insert(mp.first);

    // Surviving faces whose geometry actually changes (a corner moves to its
    // class midpoint), plus the sewn cap faces, need refreshed corner
    // attributes.  Faces that merely touch a moved vertex but keep the same
    // final corner positions are left untouched.
    std::set<FaceHandle> affected_faces;
    for (const auto fh : _mesh.faces()) {
        if(_mesh.is_deleted(fh) || removed_faces.count(fh)) continue;
        bool changed = false;
        for (const auto v : _mesh.face_vertices(fh)) {
            const VertexHandle r = root_of(v);
            if(new_positions.count(r)
               && !(new_positions.at(r) == _mesh.vertex(v))) {
                changed = true;
                break;
            }
        }
        if(changed) affected_faces.insert(fh);
    }
    for (const auto& mp : cap_pairs) affected_faces.insert(mp.second);

    std::map<HalfFaceHandle, std::vector<double> > planned_normals;
    if(n_prop.has_value()) {
        for (const auto fh : affected_faces) {
            for (unsigned char s = 0; s < 2; ++s) {
                const HalfFaceHandle hfh = _mesh.halfface_handle(fh, s);
                const auto cyc = directed_cycle(hfh);
                if(cyc.size() != 4u) return false;
                std::array<Vec3, 4> q{};
                for (size_t i = 0; i < 4u; ++i) {
                    const VertexHandle r = root_of(cyc[i]);
                    q[i] = new_positions.count(r) ? new_positions.at(r)
                                                  : _mesh.vertex(r);
                }
                std::vector<double> values;
                values.reserve(12);
                for (size_t corner = 0; corner < 4u; ++corner) {
                    const double u = (corner == 1 || corner == 2) ? 1.0 : 0.0;
                    const double v = (corner == 2 || corner == 3) ? 1.0 : 0.0;
                    const Vec3 tangent_u =
                            (1.0 - v) * (q[1] - q[0]) + v * (q[2] - q[3]);
                    const Vec3 tangent_v =
                            (1.0 - u) * (q[3] - q[0]) + u * (q[2] - q[1]);
                    Vec3 n = tangent_u.cross(tangent_v);
                    const double nn = n.norm();
                    if(!(nn > 0.0) || !std::isfinite(nn)) return false;
                    n /= nn;
                    for (int k = 0; k < 3; ++k) {
                        if(!std::isfinite(n[k])) return false;
                        values.push_back(n[k]);
                    }
                }
                planned_normals[hfh] = std::move(values);
            }
        }
    }

    // UVs of the sewn caps: each side inherits from the halfface of the
    // cell surviving on that side, reordered along the directed corners.
    std::map<HalfFaceHandle, std::vector<double> > planned_uv;
    if(uv_prop.has_value()) {
        for (const auto& mp : cap_pairs) {
            const FaceHandle rm_fh = mp.first;
            const FaceHandle keep_fh = mp.second;
            for (unsigned char s = 0; s < 2; ++s) {
                const HalfFaceHandle keep_hf = _mesh.halfface_handle(keep_fh, s);
                const HalfFaceHandle rm_hf   = _mesh.halfface_handle(rm_fh, s);
                const CellHandle keep_cell = _mesh.incident_cell(keep_hf);
                const CellHandle rm_cell   = _mesh.incident_cell(rm_hf);
                const bool keep_alive = keep_cell.is_valid()
                                        && !_mesh.is_deleted(keep_cell)
                                        && !sheet_cells.count(keep_cell);
                const bool rm_alive = rm_cell.is_valid()
                                      && !_mesh.is_deleted(rm_cell)
                                      && !sheet_cells.count(rm_cell);
                HalfFaceHandle source;
                if(keep_alive) source = keep_hf;
                else if(rm_alive) source = rm_hf;
                else return false;
                const auto& src_uv = (*uv_prop)[source];
                if(src_uv.empty()) continue;
                if(src_uv.size() != 8u) return false;
                const auto src_cyc = directed_cycle(source);
                const auto dst_cyc = directed_cycle(keep_hf);
                std::vector<VertexHandle> src_root(src_cyc.size()),
                                          dst_root(dst_cyc.size());
                std::transform(src_cyc.begin(), src_cyc.end(),
                               src_root.begin(), root_of);
                std::transform(dst_cyc.begin(), dst_cyc.end(),
                               dst_root.begin(), root_of);
                std::vector<double> reordered(8);
                for (size_t i = 0; i < 4u; ++i) {
                    const auto pos = std::find(src_root.begin(), src_root.end(),
                                               dst_root[i]);
                    if(pos == src_root.end()) return false;
                    const size_t j = static_cast<size_t>(
                            std::distance(src_root.begin(), pos));
                    reordered[2 * i]     = src_uv[2 * j];
                    reordered[2 * i + 1] = src_uv[2 * j + 1];
                }
                planned_uv[keep_hf] = std::move(reordered);
            }
        }
    }

    // ---- assemble the quotient plan and commit -----------------------------
    // Side faces each contain two collapsing sheet edges: their quotient
    // image degenerates onto a transverse edge, so they are removed as
    // degenerate faces and belong only to the eliminated cells.
    TopologyKernel::QuotientTopologyPlan plan;
    plan.degenerate_edges.assign(sheet_edges.begin(), sheet_edges.end());
    plan.edge_merges = edge_merges;
    plan.degenerate_faces.assign(side_faces.begin(), side_faces.end());
    plan.deleted_faces.assign(interior_sheet_faces.begin(),
                              interior_sheet_faces.end());
    plan.face_merges = cap_pairs;
    plan.removed_cells.assign(sheet_cells.begin(), sheet_cells.end());
    for (const auto v : sheet_vertices) {
        const VertexHandle r = root_of(v);
        if(r != v) plan.vertex_merges.emplace_back(v, r);
    }
    std::sort(plan.vertex_merges.begin(), plan.vertex_merges.end());
    std::sort(plan.removed_cells.begin(), plan.removed_cells.end());

    if(!_mesh.commit_quotient_topology(plan)) {
        return false;
    }

    // ---- write planned geometry and attributes -----------------------------
    for (const auto& kv : new_positions) _mesh.set_vertex(kv.first, kv.second);
    if(n_prop.has_value())
        for (const auto& kv : planned_normals) (*n_prop)[kv.first] = kv.second;
    if(uv_prop.has_value())
        for (const auto& kv : planned_uv) (*uv_prop)[kv.first] = kv.second;

    // ---- fill result --------------------------------------------------------
    SheetCollapseResult out;
    out.removed_cells = plan.removed_cells;
    out.vertex_map.reserve(sheet_vertices.size());
    for (const auto v : sheet_vertices)
        out.vertex_map.emplace_back(v, root_of(v));
    std::sort(out.vertex_map.begin(), out.vertex_map.end());
    _result = std::move(out);
    return true;
}

} // namespace OpenVolumeMesh
